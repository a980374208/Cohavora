// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#if defined(__APPLE__)

#import <Foundation/Foundation.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

#if __has_feature(objc_arc)
#define COHAVORA_DL_RETAIN(obj) (obj)
#define COHAVORA_DL_RELEASE(obj) \
    do {                         \
        (obj) = nil;             \
    } while (0)
#else
#define COHAVORA_DL_RETAIN(obj) [(obj) retain]
#define COHAVORA_DL_RELEASE(obj) \
    do {                         \
        if ((obj) != nil) {      \
            [(obj) release];     \
            (obj) = nil;         \
        }                        \
    } while (0)
#endif

namespace cohavora::plugin {
namespace {

constexpr uint64_t kMaxPackDownloadBytes = 32ULL * 1024ULL * 1024ULL;
constexpr int kMaxRedirects = 10;

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8.data()),
        reinterpret_cast<const char8_t*>(utf8.data() + utf8.size()));
}

struct MacPackDownloadState {
    const std::atomic<bool>* cancel_flag = nullptr;
    std::atomic<bool> aborted{false};
    std::mutex mutex;
    NSURLSessionDataTask* task = nil;
    std::string temp_path;
    int fd = -1;
    uint64_t total_written = 0;
    int redirect_count = 0;
    bool succeeded = false;
    std::string error_code;
    dispatch_semaphore_t done_sem = nullptr;

    ~MacPackDownloadState() noexcept {
        CloseFd();
        COHAVORA_DL_RELEASE(task);
#if !__has_feature(objc_arc)
        if (done_sem != nullptr) {
            dispatch_release(done_sem);
        }
#endif
        done_sem = nullptr;
    }

    void CloseFd() noexcept {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }

    [[nodiscard]] bool IsCancelled() const noexcept {
        return aborted.load(std::memory_order_acquire) ||
               (cancel_flag && cancel_flag->load(std::memory_order_acquire));
    }

    void AbortTask() noexcept {
        aborted.store(true, std::memory_order_release);
        NSURLSessionDataTask* task_to_cancel = nil;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (task != nil) {
                task_to_cancel = COHAVORA_DL_RETAIN(task);
            }
        }
        if (task_to_cancel != nil) {
            [task_to_cancel cancel];
            COHAVORA_DL_RELEASE(task_to_cancel);
        }
    }
};

std::mutex& ActiveMacDownloadsMutex() {
    static auto* const m = new std::mutex();
    return *m;
}

std::vector<std::shared_ptr<MacPackDownloadState>>& ActiveMacDownloadsList() {
    static auto* const list = new std::vector<std::shared_ptr<MacPackDownloadState>>();
    return *list;
}

void RegisterActiveMacDownload(const std::shared_ptr<MacPackDownloadState>& st) {
    std::lock_guard<std::mutex> lock(ActiveMacDownloadsMutex());
    ActiveMacDownloadsList().push_back(st);
}

void UnregisterActiveMacDownload(const std::shared_ptr<MacPackDownloadState>& st) noexcept {
    std::lock_guard<std::mutex> lock(ActiveMacDownloadsMutex());
    auto& list = ActiveMacDownloadsList();
    list.erase(std::remove(list.begin(), list.end(), st), list.end());
}

} // namespace
} // namespace cohavora::plugin

@interface CohavoraPackDownloadDelegate : NSObject <NSURLSessionDataDelegate> {
@private
    std::shared_ptr<cohavora::plugin::MacPackDownloadState> _state;
}
- (instancetype)initWithState:(std::shared_ptr<cohavora::plugin::MacPackDownloadState>)state;
@end

@implementation CohavoraPackDownloadDelegate

- (instancetype)initWithState:(std::shared_ptr<cohavora::plugin::MacPackDownloadState>)state {
    self = [super init];
    if (self != nil) {
        _state = std::move(state);
    }
    return self;
}

- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completionHandler {
    (void)session;
    (void)response;
    if (!_state || _state->IsCancelled()) {
        if (_state) {
            std::lock_guard<std::mutex> lock(_state->mutex);
            if (_state->error_code.empty()) {
                _state->error_code = "pack_download_cancelled";
            }
        }
        [task cancel];
        completionHandler(nil);
        return;
    }
    NSString* scheme = request.URL.scheme;
    if (scheme == nil || [scheme caseInsensitiveCompare:@"https"] != NSOrderedSame) {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->error_code = "https_redirect_downgrade_blocked";
        [task cancel];
        completionHandler(nil);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(_state->mutex);
        if (++_state->redirect_count > cohavora::plugin::kMaxRedirects) {
            _state->error_code = "pack_redirect_limit_exceeded";
            [task cancel];
            completionHandler(nil);
            return;
        }
    }
    completionHandler(request);
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
didReceiveResponse:(NSURLResponse*)response
 completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    (void)session;
    (void)dataTask;
    if (!_state || _state->IsCancelled()) {
        if (_state) {
            std::lock_guard<std::mutex> lock(_state->mutex);
            if (_state->error_code.empty()) {
                _state->error_code = "pack_download_cancelled";
            }
        }
        completionHandler(NSURLSessionResponseCancel);
        return;
    }

    NSString* scheme = response.URL.scheme;
    if (scheme == nil || [scheme caseInsensitiveCompare:@"https"] != NSOrderedSame) {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->error_code = "https_redirect_downgrade_blocked";
        completionHandler(NSURLSessionResponseCancel);
        return;
    }

    if (![response isKindOfClass:[NSHTTPURLResponse class]]) {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->error_code = "pack_invalid_http_response";
        completionHandler(NSURLSessionResponseCancel);
        return;
    }
    auto* http_resp = static_cast<NSHTTPURLResponse*>(response);
    if (http_resp.statusCode != 200) {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->error_code = "pack_http_status_" + std::to_string(static_cast<long>(http_resp.statusCode));
        completionHandler(NSURLSessionResponseCancel);
        return;
    }
    if (response.expectedContentLength > 0 &&
        static_cast<uint64_t>(response.expectedContentLength) >
            cohavora::plugin::kMaxPackDownloadBytes) {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->error_code = "pack_download_exceeds_limit";
        completionHandler(NSURLSessionResponseCancel);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->CloseFd();
        _state->fd = ::open(_state->temp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (_state->fd < 0) {
            _state->error_code = "pack_temp_open_failed";
            completionHandler(NSURLSessionResponseCancel);
            return;
        }
        _state->total_written = 0;
    }
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
    didReceiveData:(NSData*)data {
    (void)session;
    if (!_state || _state->IsCancelled()) {
        if (_state) {
            std::lock_guard<std::mutex> lock(_state->mutex);
            if (_state->error_code.empty()) {
                _state->error_code = "pack_download_cancelled";
            }
        }
        [dataTask cancel];
        return;
    }
    const NSUInteger len = data.length;
    if (len == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(_state->mutex);
    if (_state->fd < 0) {
        _state->error_code = "pack_temp_open_failed";
        [dataTask cancel];
        return;
    }
    if (static_cast<uint64_t>(len) > cohavora::plugin::kMaxPackDownloadBytes ||
        _state->total_written > cohavora::plugin::kMaxPackDownloadBytes - static_cast<uint64_t>(len)) {
        _state->error_code = "pack_download_exceeds_limit";
        [dataTask cancel];
        return;
    }

    const uint8_t* ptr = static_cast<const uint8_t*>(data.bytes);
    size_t remaining = static_cast<size_t>(len);
    while (remaining > 0) {
        const ssize_t written = ::write(_state->fd, ptr, remaining);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            _state->error_code = "pack_disk_write_failed";
            [dataTask cancel];
            return;
        }
        ptr += written;
        remaining -= static_cast<size_t>(written);
        _state->total_written += static_cast<uint64_t>(written);
    }
}

- (void)URLSession:(NSURLSession*)session
                    task:(NSURLSessionTask*)task
    didCompleteWithError:(NSError*)error {
    (void)session;
    (void)task;
    if (!_state) {
        return;
    }
    dispatch_semaphore_t sem = nullptr;
    {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->CloseFd();
        if (error == nil && _state->error_code.empty() && _state->total_written > 0 &&
            !_state->IsCancelled()) {
            _state->succeeded = true;
        } else if (_state->error_code.empty()) {
            if (_state->IsCancelled() || (error != nil && error.code == NSURLErrorCancelled)) {
                _state->error_code = "pack_download_cancelled";
            } else {
                _state->error_code = "nsurlsession_download_failed";
            }
        }
        sem = _state->done_sem;
    }
    if (sem != nullptr) {
        dispatch_semaphore_signal(sem);
    }
}

@end

namespace cohavora::plugin {

void AbortActivePackDownloadsMac(const std::atomic<bool>* cancel_flag) noexcept {
    std::vector<std::shared_ptr<MacPackDownloadState>> targets;
    {
        std::lock_guard<std::mutex> lock(ActiveMacDownloadsMutex());
        for (const auto& st : ActiveMacDownloadsList()) {
            if (!cancel_flag || st->cancel_flag == cancel_flag) {
                targets.push_back(st);
            }
        }
    }
    for (const auto& st : targets) {
        st->AbortTask();
    }
}

bool DownloadPackFileHttpsMac(
    const std::string& download_url,
    const std::string& dest_path,
    const std::atomic<bool>* cancel_flag,
    std::string* out_error) {
    @autoreleasepool {
        if (download_url.empty() || dest_path.empty()) {
            if (out_error) *out_error = "invalid_download_args";
            return false;
        }
        NSString* url_str = [NSString stringWithUTF8String:download_url.c_str()];
        NSURL* url = url_str ? [NSURL URLWithString:url_str] : nil;
        if (url == nil || url.scheme == nil ||
            [url.scheme caseInsensitiveCompare:@"https"] != NSOrderedSame) {
            if (out_error) *out_error = "https_required_for_model_pack";
            return false;
        }
        if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) {
            if (out_error) *out_error = "pack_download_cancelled";
            return false;
        }

        std::error_code ec;
        const auto dst_p = Utf8ToPath(dest_path);
        const std::string tmp_str = dest_path + ".downloading";
        const auto tmp_p = Utf8ToPath(tmp_str);
        if (dst_p.has_parent_path()) {
            std::filesystem::create_directories(dst_p.parent_path(), ec);
        }

        auto state = std::make_shared<MacPackDownloadState>();
        state->cancel_flag = cancel_flag;
        state->temp_path = tmp_str;
        state->done_sem = dispatch_semaphore_create(0);
        if (state->done_sem == nullptr) {
            if (out_error) *out_error = "semaphore_create_failed";
            return false;
        }

        NSURLSessionConfiguration* config =
            [NSURLSessionConfiguration ephemeralSessionConfiguration];
        config.timeoutIntervalForRequest = 15.0;
        config.timeoutIntervalForResource = 25.0;
        config.HTTPShouldSetCookies = NO;
        config.URLCache = nil;

        CohavoraPackDownloadDelegate* delegate =
            [[CohavoraPackDownloadDelegate alloc] initWithState:state];
        NSURLSession* session =
            [NSURLSession sessionWithConfiguration:config delegate:delegate delegateQueue:nil];
        COHAVORA_DL_RELEASE(delegate);

        if (session == nil) {
            if (out_error) *out_error = "nsurlsession_create_failed";
            return false;
        }

        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
        [request setHTTPMethod:@"GET"];
        [request setValue:@"CohavoraModelPack/1.0" forHTTPHeaderField:@"User-Agent"];

        NSURLSessionDataTask* task = [session dataTaskWithRequest:request];
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->task = COHAVORA_DL_RETAIN(task);
        }
        RegisterActiveMacDownload(state);

        if (state->IsCancelled()) {
            state->AbortTask();
            UnregisterActiveMacDownload(state);
            [session invalidateAndCancel];
            std::filesystem::remove(tmp_p, ec);
            if (out_error) *out_error = "pack_download_cancelled";
            return false;
        }

        [task resume];

        constexpr int64_t kPollNs = 200LL * 1000LL * 1000LL; // 200ms
        constexpr int kMaxWaitSlices = 150;                  // 30s safety cap
        bool signalled = false;
        for (int i = 0; i < kMaxWaitSlices; ++i) {
            if (dispatch_semaphore_wait(
                    state->done_sem, dispatch_time(DISPATCH_TIME_NOW, kPollNs)) == 0) {
                signalled = true;
                break;
            }
            if (state->IsCancelled()) {
                state->AbortTask();
            }
        }
        if (!signalled) {
            state->AbortTask();
            std::lock_guard<std::mutex> lock(state->mutex);
            if (state->error_code.empty()) {
                state->error_code = "pack_download_timeout";
            }
        }

        UnregisterActiveMacDownload(state);
        [session invalidateAndCancel];

        bool ok = false;
        std::string err_code;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->CloseFd();
            ok = state->succeeded;
            err_code = state->error_code;
            COHAVORA_DL_RELEASE(state->task);
        }

        if (ok) {
            std::filesystem::rename(tmp_p, dst_p, ec);
            if (ec) {
                ok = false;
                err_code = "pack_atomic_rename_failed";
            }
        }
        if (!ok) {
            std::filesystem::remove(tmp_p, ec);
            if (out_error) {
                *out_error = err_code.empty() ? "nsurlsession_download_failed" : err_code;
            }
        }
        return ok;
    }
}

} // namespace cohavora::plugin

#endif // __APPLE__
