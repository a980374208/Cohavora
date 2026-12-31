// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
#include <zlib.h>
#endif

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

void ClearPendingExc(napi_env env) {
    bool has = false;
    if (napi_is_exception_pending(env, &has) == napi_ok && has) {
        napi_value exc = nullptr;
        napi_get_and_clear_last_exception(env, &exc);
    }
}

napi_value CallSafe(napi_env env, napi_value js_fn, size_t argc, napi_value* argv) {
    if (!env || !js_fn) return nullptr;
    napi_value result = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_fn, argc, argv, &result) != napi_ok) {
        ClearPendingExc(env);
        return nullptr;
    }
    return result;
}

std::vector<const char*> ToCStrPtrs(const std::vector<std::string>& strs) {
    std::vector<const char*> ptrs;
    ptrs.reserve(strs.size());
    for (const auto& s : strs) ptrs.push_back(s.c_str());
    return ptrs;
}

// =========================================================================
// 0. ABI & Compression Helpers
// =========================================================================
napi_value NapiBusinessAbiVersion(napi_env env, napi_callback_info) {
    return MakeUint32(env, cohavora_business_abi_version());
}

napi_value NapiBusinessAbiTag(napi_env env, napi_callback_info) {
    return MakeString(env, cohavora_business_abi_tag());
}

napi_value NapiInflateZlibUtf8(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t bytes = 0;
    if (argc < 1 || !BorrowByteSpan(env, argv[0], &ptr, &bytes) || !ptr || bytes == 0) {
        return MakeString(env, "");
    }
    constexpr size_t kMaxInflatedBytes = 4 * 1024 * 1024;
    if (ptr[0] == 0x5Bu /* '[' */ || ptr[0] == 0x7Bu /* '{' */) {
        if (bytes > kMaxInflatedBytes) {
            return MakeString(env, "");
        }
        return MakeStringView(
            env, std::string_view(reinterpret_cast<const char*>(ptr), bytes));
    }

#if defined(COHAVORA_FX_HAS_ZLIB) && COHAVORA_FX_HAS_ZLIB
    constexpr size_t kChunkBytes = 16 * 1024;
    z_stream strm{};
    strm.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(ptr));
    strm.avail_in = static_cast<uInt>(bytes);
    if (static_cast<size_t>(strm.avail_in) != bytes) {
        return MakeString(env, "");
    }
    if (inflateInit(&strm) != Z_OK) {
        return MakeString(env, "");
    }

    std::string out;
    out.reserve(bytes * 4 < kMaxInflatedBytes ? bytes * 4 : kMaxInflatedBytes);
    char chunk[kChunkBytes];
    int ret = Z_OK;
    do {
        strm.next_out = reinterpret_cast<Bytef*>(chunk);
        strm.avail_out = static_cast<uInt>(sizeof(chunk));
        ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&strm);
            return MakeString(env, "");
        }
        const size_t produced = sizeof(chunk) - static_cast<size_t>(strm.avail_out);
        if (ret == Z_OK && strm.avail_in == 0 && produced == 0) {
            inflateEnd(&strm);
            return MakeString(env, "");
        }
        if (produced > 0) {
            if (out.size() + produced > kMaxInflatedBytes) {
                inflateEnd(&strm);
                return MakeString(env, "");
            }
            out.append(chunk, produced);
        }
    } while (ret != Z_STREAM_END);

    const bool has_trailing = strm.avail_in != 0;
    inflateEnd(&strm);
    if (has_trailing) {
        return MakeString(env, "");
    }
    return MakeStringView(env, out);
#else
    return MakeString(env, "");
#endif
}

// =========================================================================
// 1. Local Meeting Recorder
// =========================================================================
struct RecorderStatePayload {
    cohavora_recorder_snapshot snapshot{};
    std::string file_path;
    std::string last_error;
};

struct RecorderBox {
    cohavora_recorder* recorder = nullptr;
    std::shared_ptr<SafeRecorderBox> safe_box = std::make_shared<SafeRecorderBox>();
    std::mutex tsfn_mutex;
    napi_threadsafe_function state_tsfn = nullptr;
    std::atomic<bool> destroyed{false};

    ~RecorderBox() {
        Destroy();
    }

    void Destroy() {
        destroyed.store(true, std::memory_order_release);
        if (safe_box) {
            std::lock_guard<std::mutex> lock(safe_box->mutex);
            cohavora_recorder* rec = std::exchange(recorder, nullptr);
            safe_box->recorder = nullptr;
            if (rec) {
                cohavora_recorder_destroy(rec);
            }
        } else if (recorder) {
            cohavora_recorder_destroy(recorder);
            recorder = nullptr;
        }
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(state_tsfn);
    }
};

napi_value RecorderSnapshotToObject(napi_env env, const cohavora_recorder_snapshot& s) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "state", MakeInt32(env, s.state));
    SetProp(env, obj, "durationMs", MakeUint64Number(env, s.duration_ms));
    SetProp(env, obj, "dataBytesWritten", MakeUint64Number(env, s.data_bytes_written));
    SetProp(env, obj, "totalBytesWritten", MakeUint64Number(env, s.total_bytes_written));
    SetProp(env, obj, "droppedSamples", MakeUint64Number(env, s.dropped_samples));
    return obj;
}

void CallRecorderStateJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<RecorderStatePayload> p(static_cast<RecorderStatePayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[3] = {
        RecorderSnapshotToObject(env, p->snapshot),
        MakeString(env, p->file_path.c_str()),
        MakeString(env, p->last_error.c_str()),
    };
    CallSafe(env, js_cb, 3, argv);
}

void OnRecorderStateStatic(const cohavora_recorder_snapshot* snapshot,
                           const char* file_path,
                           const char* last_error,
                           void* user_data) {
    auto* box = static_cast<RecorderBox*>(user_data);
    if (!box || box->destroyed.load(std::memory_order_acquire) || !snapshot) return;
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->state_tsfn;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) tsfn = nullptr;
    }
    if (!tsfn) return;
    auto p = std::make_unique<RecorderStatePayload>();
    p->snapshot = *snapshot;
    p->file_path = file_path ? file_path : "";
    p->last_error = last_error ? last_error : "";
    DispatchTsfn(tsfn, std::move(p));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

cohavora_recorder* GetRecorder(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<RecorderBox>(env, val, HandleMagic::kRecorder);
    return (box && !box->destroyed.load(std::memory_order_acquire)) ? box->recorder : nullptr;
}

napi_value NapiRecorderCreate(napi_env env, napi_callback_info) {
    cohavora_recorder* rec = cohavora_recorder_create();
    if (!rec) return MakeNull(env);
    auto* box = new (std::nothrow) RecorderBox();
    if (!box) {
        cohavora_recorder_destroy(rec);
        return MakeNull(env);
    }
    box->recorder = rec;
    box->safe_box->recorder = rec;
    return WrapHandle(env, HandleMagic::kRecorder, box,
                      [](void* p) { delete static_cast<RecorderBox*>(p); });
}

napi_value NapiRecorderDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        delete static_cast<RecorderBox*>(ClearHandle(env, argv[0], HandleMagic::kRecorder));
    }
    return MakeUndefined(env);
}

napi_value NapiRecorderSetStateCallback(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* box = argc >= 1 ? UnwrapHandle<RecorderBox>(env, argv[0], HandleMagic::kRecorder) : nullptr;
    if (!box || !box->recorder) return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        ReleaseTsfn(box->state_tsfn);
    }
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, cohavora_recorder_set_state_callback(box->recorder, nullptr, nullptr));
    }
    napi_threadsafe_function tsfn = nullptr;
    if (!CreateThreadsafeCallback(env, argv[1], "cohavora_rec_state", &CallRecorderStateJs, nullptr, &tsfn)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        box->state_tsfn = tsfn;
    }
    return MakeInt32(env, cohavora_recorder_set_state_callback(
        box->recorder, &OnRecorderStateStatic, box));
}

napi_value NapiRecorderStart(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    cohavora_recorder* rec = GetRecorder(env, argv[0]);
    std::string path;
    if (!rec || !GetUtf8(env, argv[1], &path)) return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);

    cohavora_recorder_options opts{};
    opts.struct_size = sizeof(opts);
    opts.enable_background_thread = 1;
    opts.frame_ms = 20;
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        opts.enable_background_thread =
            GetPropBool(env, argv[2], "enableBackgroundThread", true) ? 1 : 0;
        opts.frame_ms = GetPropInt32(env, argv[2], "frameMs", 20);
        opts.max_source_queue_samples = static_cast<size_t>(
            GetPropUint64(env, argv[2], "maxSourceQueueSamples", 0));
        opts.max_remote_sources = static_cast<size_t>(
            GetPropUint64(env, argv[2], "maxRemoteSources", 0));
    }
    return MakeInt32(env, cohavora_recorder_start(rec, path.c_str(), &opts));
}

napi_value NapiRecorderPause(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    return MakeInt32(env, rec ? cohavora_recorder_pause(rec) : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
}

napi_value NapiRecorderResume(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    return MakeInt32(env, rec ? cohavora_recorder_resume(rec) : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
}

napi_value NapiRecorderStop(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    cohavora_recorder_snapshot snap{};
    snap.struct_size = sizeof(snap);
    char err_buf[512]{};
    const auto st = rec
        ? cohavora_recorder_stop(rec, &snap, err_buf, sizeof(err_buf))
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "snapshot", RecorderSnapshotToObject(env, snap));
    SetProp(env, obj, "error", MakeString(env, err_buf));
    return obj;
}

napi_value NapiRecorderFeedLocalPcm(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    cohavora_recorder* rec = GetRecorder(env, argv[0]);
    const uint8_t* ptr = nullptr;
    size_t bytes = 0;
    int32_t frames = 0, rate = 0, ch = 0;
    if (rec && BorrowByteSpan(env, argv[1], &ptr, &bytes) &&
        GetInt32(env, argv[2], &frames) && GetInt32(env, argv[3], &rate) &&
        GetInt32(env, argv[4], &ch) && frames >= 0 && ch > 0 &&
        bytes >= static_cast<size_t>(frames) * static_cast<size_t>(ch) * sizeof(int16_t)) {
        cohavora_recorder_feed_local_pcm(
            rec, reinterpret_cast<const int16_t*>(ptr), static_cast<size_t>(frames), rate, ch);
        return MakeInt32(env, COHAVORA_BIZ_STATUS_OK);
    }
    return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
}

napi_value NapiRecorderFeedRemotePcm(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) return MakeUndefined(env);
    cohavora_recorder* rec = GetRecorder(env, argv[0]);
    std::string key;
    const uint8_t* ptr = nullptr;
    size_t bytes = 0;
    int32_t frames = 0, rate = 0, ch = 0;
    if (rec && GetUtf8(env, argv[1], &key) && BorrowByteSpan(env, argv[2], &ptr, &bytes) &&
        GetInt32(env, argv[3], &frames) && GetInt32(env, argv[4], &rate) &&
        GetInt32(env, argv[5], &ch) && frames >= 0 && ch > 0 &&
        bytes >= static_cast<size_t>(frames) * static_cast<size_t>(ch) * sizeof(int16_t)) {
        cohavora_recorder_feed_remote_pcm(
            rec, key.c_str(), reinterpret_cast<const int16_t*>(ptr),
            static_cast<size_t>(frames), rate, ch);
    }
    return MakeUndefined(env);
}

napi_value NapiRecorderFlushPendingFrames(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    uint64_t max_frames = 0;
    if (argc >= 2) GetUint64(env, argv[1], &max_frames);
    size_t flushed = 0;
    const auto st = rec
        ? cohavora_recorder_flush_pending_frames(rec, static_cast<size_t>(max_frames), &flushed)
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "flushedFrames", MakeUint64Number(env, flushed));
    return obj;
}

napi_value NapiRecorderState(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    return MakeInt32(env, rec ? cohavora_recorder_state(rec) : COHAVORA_RECORDING_IDLE);
}

napi_value NapiRecorderIsActive(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    return MakeBool(env, rec && cohavora_recorder_is_active(rec) != 0);
}

napi_value NapiRecorderGetSnapshot(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_recorder* rec = argc >= 1 ? GetRecorder(env, argv[0]) : nullptr;
    cohavora_recorder_snapshot snap{};
    snap.struct_size = sizeof(snap);
    char path_buf[1024]{};
    char err_buf[512]{};
    const auto st = rec
        ? cohavora_recorder_get_snapshot(rec, &snap, path_buf, sizeof(path_buf), err_buf, sizeof(err_buf))
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "snapshot", RecorderSnapshotToObject(env, snap));
    SetProp(env, obj, "filePath", MakeString(env, path_buf));
    SetProp(env, obj, "lastError", MakeString(env, err_buf));
    return obj;
}

napi_value NapiRecorderBuildWavHeader(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint64_t data_bytes = 0;
    if (argc < 1 || !GetUint64(env, argv[0], &data_bytes)) return MakeNull(env);
    uint8_t header[44]{};
    if (cohavora_recorder_build_wav_header(data_bytes, header) != COHAVORA_BIZ_STATUS_OK) {
        return MakeNull(env);
    }
    return MakeUint8Array(env, header, sizeof(header));
}

napi_value NapiRecorderSanitizeMeetingId(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw;
    if (argc >= 1) GetOptionalUtf8(env, argv[0], &raw);
    char buf[512]{};
    size_t out_len = 0;
    cohavora_recorder_sanitize_meeting_id(raw.c_str(), buf, sizeof(buf), &out_len);
    return MakeStringView(env, std::string_view(buf, out_len));
}

napi_value NapiRecorderBuildDefaultFilename(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string mid, ts;
    if (argc >= 1) GetOptionalUtf8(env, argv[0], &mid);
    if (argc >= 2) GetOptionalUtf8(env, argv[1], &ts);
    char buf[512]{};
    size_t out_len = 0;
    cohavora_recorder_build_default_filename(mid.c_str(), ts.c_str(), buf, sizeof(buf), &out_len);
    return MakeStringView(env, std::string_view(buf, out_len));
}

// =========================================================================
// 2. Remote Control & Share Annotation
// =========================================================================
bool ParseRcInput(napi_env env, napi_value obj, cohavora_rc_input* out) {
    if (!out || IsNullOrUndefined(env, obj)) return false;
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->kind = GetPropInt32(env, obj, "kind", 0);
    out->x = static_cast<uint16_t>(GetPropUint32(env, obj, "x", 0));
    out->y = static_cast<uint16_t>(GetPropUint32(env, obj, "y", 0));
    out->code = GetPropInt32(env, obj, "code", 0);
    out->down = GetPropBool(env, obj, "down", false) ? 1 : 0;
    out->extended = GetPropBool(env, obj, "extended", false) ? 1 : 0;
    out->key_encoding = static_cast<uint8_t>(GetPropUint32(env, obj, "keyEncoding", 0));
    return true;
}

napi_value RcInputToObject(napi_env env, const cohavora_rc_input& in) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "kind", MakeInt32(env, in.kind));
    SetProp(env, obj, "x", MakeUint32(env, in.x));
    SetProp(env, obj, "y", MakeUint32(env, in.y));
    SetProp(env, obj, "code", MakeInt32(env, in.code));
    SetProp(env, obj, "down", MakeBool(env, in.down != 0));
    SetProp(env, obj, "extended", MakeBool(env, in.extended != 0));
    SetProp(env, obj, "keyEncoding", MakeUint32(env, in.key_encoding));
    return obj;
}

void CopyCStringFixed(char* dst, size_t cap, const std::string& src) {
    if (!dst || cap == 0) return;
    const size_t n = std::min(src.size(), cap - 1);
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

bool ParseRcMessage(napi_env env, napi_value obj, cohavora_rc_message* out) {
    if (!out || IsNullOrUndefined(env, obj)) return false;
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->kind = GetPropInt32(env, obj, "kind", 0);
    CopyCStringFixed(out->request, sizeof(out->request), GetPropString(env, obj, "request"));
    CopyCStringFixed(out->grant, sizeof(out->grant), GetPropString(env, obj, "grant"));
    CopyCStringFixed(out->track, sizeof(out->track), GetPropString(env, obj, "track"));
    CopyCStringFixed(out->share, sizeof(out->share), GetPropString(env, obj, "share"));
    out->epoch = GetPropUint64(env, obj, "epoch", 0);
    out->sequence = GetPropUint64(env, obj, "sequence", 0);
    out->challenge = GetPropUint64(env, obj, "challenge", 0);
    out->width = GetPropInt32(env, obj, "width", 0);
    out->height = GetPropInt32(env, obj, "height", 0);
    if (napi_value in_val = GetProp(env, obj, "input"); in_val && !IsNullOrUndefined(env, in_val)) {
        ParseRcInput(env, in_val, &out->input);
    } else {
        out->input.struct_size = sizeof(out->input);
    }
    out->input_epoch = GetPropUint64(env, obj, "inputEpoch", 0);
    out->paused = GetPropBool(env, obj, "paused", false) ? 1 : 0;
    return true;
}

napi_value RcMessageToObject(napi_env env, const cohavora_rc_message& m) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "kind", MakeInt32(env, m.kind));
    SetProp(env, obj, "request", MakeString(env, m.request));
    SetProp(env, obj, "grant", MakeString(env, m.grant));
    SetProp(env, obj, "track", MakeString(env, m.track));
    SetProp(env, obj, "share", MakeString(env, m.share));
    SetProp(env, obj, "epoch", MakeUint64Number(env, m.epoch));
    SetProp(env, obj, "sequence", MakeUint64Number(env, m.sequence));
    SetProp(env, obj, "challenge", MakeUint64Number(env, m.challenge));
    SetProp(env, obj, "width", MakeInt32(env, m.width));
    SetProp(env, obj, "height", MakeInt32(env, m.height));
    SetProp(env, obj, "input", RcInputToObject(env, m.input));
    SetProp(env, obj, "inputEpoch", MakeUint64Number(env, m.input_epoch));
    SetProp(env, obj, "paused", MakeBool(env, m.paused != 0));
    return obj;
}

bool ParseRcScreenBinding(napi_env env, napi_value obj, cohavora_rc_screen_binding* out) {
    if (!out || IsNullOrUndefined(env, obj)) return false;
    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->source_kind = GetPropUint32(env, obj, "sourceKind", 0);
    out->source_id = static_cast<intptr_t>(GetPropInt64(env, obj, "sourceId", 0));
    out->physical_x = GetPropInt32(env, obj, "physicalX", 0);
    out->physical_y = GetPropInt32(env, obj, "physicalY", 0);
    out->physical_width = GetPropInt32(env, obj, "physicalWidth", 0);
    out->physical_height = GetPropInt32(env, obj, "physicalHeight", 0);
    out->source_epoch = GetPropUint64(env, obj, "sourceEpoch", 0);
    CopyCStringFixed(out->share_session_id, sizeof(out->share_session_id),
                     GetPropString(env, obj, "shareSessionId"));
    return true;
}

napi_value RcProjectionToObject(napi_env env, const cohavora_rc_projection& p) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "state", MakeInt32(env, p.state));
    SetProp(env, obj, "reason", MakeInt32(env, p.reason));
    SetProp(env, obj, "peer", MakeString(env, p.peer));
    SetProp(env, obj, "request", MakeString(env, p.request));
    SetProp(env, obj, "grant", MakeString(env, p.grant));
    SetProp(env, obj, "track", MakeString(env, p.track));
    SetProp(env, obj, "width", MakeInt32(env, p.width));
    SetProp(env, obj, "height", MakeInt32(env, p.height));
    SetProp(env, obj, "inputEpoch", MakeUint64Number(env, p.input_epoch));
    SetProp(env, obj, "inputPaused", MakeBool(env, p.input_paused != 0));
    SetProp(env, obj, "controllerPaused", MakeBool(env, p.controller_paused != 0));
    SetProp(env, obj, "hosting", MakeBool(env, p.hosting != 0));
    napi_value caps = nullptr;
    napi_create_object(env, &caps);
    SetProp(env, caps, "controllerStatus", MakeInt32(env, p.capabilities.controller_status));
    SetProp(env, caps, "hostStatus", MakeInt32(env, p.capabilities.host_status));
    SetProp(env, caps, "controllerKeys", MakeInt32(env, p.capabilities.controller_keys));
    SetProp(env, obj, "capabilities", caps);
    return obj;
}

struct RcRuntimeBox {
    cohavora_rc_runtime* runtime = nullptr;
    napi_env env = nullptr;
    std::thread::id js_thread = std::this_thread::get_id();
    napi_ref send_wire_ref = nullptr;
    napi_ref peer_current_ref = nullptr;
    napi_ref query_surface_ref = nullptr;
    napi_ref new_id_ref = nullptr;
    napi_ref on_projection_ref = nullptr;
    napi_ref query_caps_ref = nullptr;
    napi_ref input_start_ref = nullptr;
    napi_ref input_submit_ref = nullptr;
    napi_ref input_pause_ref = nullptr;
    napi_ref input_status_ref = nullptr;
    napi_ref input_stop_ref = nullptr;

    ~RcRuntimeBox() {
        Destroy();
    }

    void Destroy() {
        if (runtime) {
            cohavora_rc_runtime_destroy(runtime);
            runtime = nullptr;
        }
        auto del_ref = [this](napi_ref& r) {
            if (r && env && std::this_thread::get_id() == js_thread) {
                napi_delete_reference(env, r);
            }
            r = nullptr;
        };
        del_ref(send_wire_ref);
        del_ref(peer_current_ref);
        del_ref(query_surface_ref);
        del_ref(new_id_ref);
        del_ref(on_projection_ref);
        del_ref(query_caps_ref);
        del_ref(input_start_ref);
        del_ref(input_submit_ref);
        del_ref(input_pause_ref);
        del_ref(input_status_ref);
        del_ref(input_stop_ref);
    }

    napi_value CallRef(napi_ref ref, size_t argc, napi_value* argv) const {
        if (!ref || !env || std::this_thread::get_id() != js_thread) return nullptr;
        napi_value fn = nullptr;
        if (napi_get_reference_value(env, ref, &fn) != napi_ok || !fn) return nullptr;
        return CallSafe(env, fn, argc, argv);
    }
};

uint8_t RcSendWireCb(const char* peer_id, const uint8_t* wire, size_t len, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box) return 0;
    napi_value argv[2] = {MakeString(box->env, peer_id), MakeUint8Array(box->env, wire, len)};
    napi_value res = box->CallRef(box->send_wire_ref, 2, argv);
    bool ok = false;
    return (res && GetBool(box->env, res, &ok) && ok) ? 1 : 0;
}

uint8_t RcPeerCurrentCb(const char* peer_id, uint64_t gen, uint64_t inc, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box) return 0;
    napi_value argv[3] = {
        MakeString(box->env, peer_id),
        MakeUint64Number(box->env, gen),
        MakeUint64Number(box->env, inc),
    };
    napi_value res = box->CallRef(box->peer_current_ref, 3, argv);
    bool ok = false;
    return (res && GetBool(box->env, res, &ok) && ok) ? 1 : 0;
}

uint8_t RcQuerySurfaceCb(cohavora_rc_screen_binding* out_binding,
                         char* out_track, size_t out_cap, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box || !out_binding) return 0;
    napi_value res = box->CallRef(box->query_surface_ref, 0, nullptr);
    if (!res || IsNullOrUndefined(box->env, res)) return 0;
    if (!GetPropBool(box->env, res, "ok", true)) return 0;
    napi_value b_obj = GetProp(box->env, res, "binding");
    if (b_obj) ParseRcScreenBinding(box->env, b_obj, out_binding);
    CopyCStringFixed(out_track, out_cap, GetPropString(box->env, res, "track"));
    return 1;
}

void RcNewIdCb(char* out_buf, size_t out_cap, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box) return;
    napi_value res = box->CallRef(box->new_id_ref, 0, nullptr);
    std::string id;
    if (res && GetUtf8(box->env, res, &id)) {
        CopyCStringFixed(out_buf, out_cap, id);
    }
}

void RcOnProjectionCb(const cohavora_rc_projection* proj, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box || !proj) return;
    napi_value arg = RcProjectionToObject(box->env, *proj);
    box->CallRef(box->on_projection_ref, 1, &arg);
}

void RcQueryCapsCb(cohavora_rc_capabilities* out_caps, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box || !out_caps) return;
    napi_value res = box->CallRef(box->query_caps_ref, 0, nullptr);
    if (!res || IsNullOrUndefined(box->env, res)) return;
    out_caps->struct_size = sizeof(*out_caps);
    out_caps->controller_status = GetPropInt32(box->env, res, "controllerStatus", COHAVORA_RC_CAP_AVAILABLE);
    out_caps->host_status = GetPropInt32(box->env, res, "hostStatus", COHAVORA_RC_CAP_UNSUPPORTED_PLATFORM);
    out_caps->controller_keys = GetPropInt32(box->env, res, "controllerKeys", COHAVORA_RC_KEYS_POINTER_ONLY);
}

uint8_t RcInputStartCb(const cohavora_rc_screen_binding* binding, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box || !binding) return 0;
    napi_value b = nullptr;
    napi_create_object(box->env, &b);
    SetProp(box->env, b, "sourceKind", MakeUint32(box->env, binding->source_kind));
    SetProp(box->env, b, "sourceId", MakeInt64Number(box->env, binding->source_id));
    SetProp(box->env, b, "physicalX", MakeInt32(box->env, binding->physical_x));
    SetProp(box->env, b, "physicalY", MakeInt32(box->env, binding->physical_y));
    SetProp(box->env, b, "physicalWidth", MakeInt32(box->env, binding->physical_width));
    SetProp(box->env, b, "physicalHeight", MakeInt32(box->env, binding->physical_height));
    SetProp(box->env, b, "sourceEpoch", MakeUint64Number(box->env, binding->source_epoch));
    SetProp(box->env, b, "shareSessionId", MakeString(box->env, binding->share_session_id));
    napi_value res = box->CallRef(box->input_start_ref, 1, &b);
    bool ok = false;
    return (res && GetBool(box->env, res, &ok) && ok) ? 1 : 0;
}

uint8_t RcInputSubmitCb(const cohavora_rc_input* input, uint64_t epoch, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box || !input) return 0;
    napi_value argv[2] = {RcInputToObject(box->env, *input), MakeUint64Number(box->env, epoch)};
    napi_value res = box->CallRef(box->input_submit_ref, 2, argv);
    bool ok = false;
    return (res && GetBool(box->env, res, &ok) && ok) ? 1 : 0;
}

void RcInputPauseCb(uint8_t paused, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box) return;
    napi_value arg = MakeBool(box->env, paused != 0);
    box->CallRef(box->input_pause_ref, 1, &arg);
}

void RcInputStatusCb(uint64_t* out_epoch, uint8_t* out_paused, void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (!box) return;
    napi_value res = box->CallRef(box->input_status_ref, 0, nullptr);
    if (!res || IsNullOrUndefined(box->env, res)) return;
    if (out_epoch) *out_epoch = GetPropUint64(box->env, res, "epoch", 0);
    if (out_paused) *out_paused = GetPropBool(box->env, res, "paused", false) ? 1 : 0;
}

void RcInputStopCb(void* ud) {
    auto* box = static_cast<RcRuntimeBox*>(ud);
    if (box) box->CallRef(box->input_stop_ref, 0, nullptr);
}

bool RefPropFn(napi_env env, napi_value obj, const char* key, napi_ref* out_ref) {
    *out_ref = nullptr;
    napi_value fn = GetProp(env, obj, key);
    if (!fn || IsNullOrUndefined(env, fn)) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, fn, &vt) != napi_ok || vt != napi_function) return false;
    return napi_create_reference(env, fn, 1, out_ref) == napi_ok;
}

napi_value NapiRcNowMs(napi_env env, napi_callback_info) {
    return MakeUint64Number(env, cohavora_rc_now_ms());
}

napi_value NapiRcInputValid(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_rc_input in{};
    return MakeBool(env, argc >= 1 && ParseRcInput(env, argv[0], &in) && cohavora_rc_input_valid(&in) != 0);
}

napi_value NapiRcAcceptsGrant(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_rc_message m{};
    return MakeBool(env, argc >= 1 && ParseRcMessage(env, argv[0], &m) && cohavora_rc_accepts_grant(&m) != 0);
}

napi_value NapiRcMatchesGrantedSurface(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_rc_message a{}, b{};
    return MakeBool(env, argc >= 2 && ParseRcMessage(env, argv[0], &a) &&
                    ParseRcMessage(env, argv[1], &b) &&
                    cohavora_rc_matches_granted_surface(&a, &b) != 0);
}

napi_value NapiRcClassifyInputAdmission(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint64_t ef = 0, inf = 0, pe = 0, ie = 0;
    if (argc < 4 || !GetUint64(env, argv[0], &ef) || !GetUint64(env, argv[1], &inf) ||
        !GetUint64(env, argv[2], &pe) || !GetUint64(env, argv[3], &ie)) {
        return MakeInt32(env, COHAVORA_RC_ADMISSION_IGNORE);
    }
    return MakeInt32(env, cohavora_rc_classify_input_admission(ef, inf, pe, ie));
}

napi_value NapiRcClassifySequence(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint64_t prev = 0, inc = 0;
    if (argc < 2 || !GetUint64(env, argv[0], &prev) || !GetUint64(env, argv[1], &inc)) {
        return MakeInt32(env, COHAVORA_RC_SEQ_IGNORE);
    }
    return MakeInt32(env, cohavora_rc_classify_sequence(prev, inc));
}

napi_value NapiRcEncodeMessage(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_rc_message m{};
    uint8_t buf[COHAVORA_RC_MAX_WIRE_BYTES]{};
    size_t out_len = 0;
    cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    if (argc >= 1 && ParseRcMessage(env, argv[0], &m)) {
        st = cohavora_rc_encode_message(&m, buf, sizeof(buf), &out_len);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "wire", st == COHAVORA_BIZ_STATUS_OK
        ? MakeUint8Array(env, buf, out_len) : MakeNull(env));
    return obj;
}

napi_value NapiRcDecodeMessage(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* wire = nullptr;
    size_t len = 0;
    cohavora_rc_message m{};
    m.struct_size = sizeof(m);
    cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    if (argc >= 1 && BorrowByteSpan(env, argv[0], &wire, &len)) {
        st = cohavora_rc_decode_message(wire, len, &m);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "message", st == COHAVORA_BIZ_STATUS_OK
        ? RcMessageToObject(env, m) : MakeNull(env));
    return obj;
}

napi_value NapiRcNormalizePointer(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    double x = 0, y = 0, l = 0, t = 0, w = 0, h = 0;
    int32_t ox = 0, oy = 0;
    cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    if (argc >= 6 && GetDouble(env, argv[0], &x) && GetDouble(env, argv[1], &y) &&
        GetDouble(env, argv[2], &l) && GetDouble(env, argv[3], &t) &&
        GetDouble(env, argv[4], &w) && GetDouble(env, argv[5], &h)) {
        st = cohavora_rc_normalize_pointer(x, y, l, t, w, h, &ox, &oy);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "x", MakeInt32(env, ox));
    SetProp(env, obj, "y", MakeInt32(env, oy));
    return obj;
}

napi_value NapiRcMapAbsolute(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint32_t x = 0, y = 0;
    cohavora_rc_screen_binding b{};
    int32_t vx = 0, vy = 0, vw = 0, vh = 0, ox = 0, oy = 0;
    cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    if (argc >= 7 && GetUint32(env, argv[0], &x) && GetUint32(env, argv[1], &y) &&
        ParseRcScreenBinding(env, argv[2], &b) &&
        GetInt32(env, argv[3], &vx) && GetInt32(env, argv[4], &vy) &&
        GetInt32(env, argv[5], &vw) && GetInt32(env, argv[6], &vh)) {
        st = cohavora_rc_map_absolute(static_cast<uint16_t>(x), static_cast<uint16_t>(y),
                                      &b, vx, vy, vw, vh, &ox, &oy);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "x", MakeInt32(env, ox));
    SetProp(env, obj, "y", MakeInt32(env, oy));
    return obj;
}

napi_value NapiRcRuntimeCreate(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1 || IsNullOrUndefined(env, argv[0])) return MakeNull(env);

    auto box = std::make_unique<RcRuntimeBox>();
    box->env = env;
    cohavora_rc_runtime_callbacks cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box.get();
    if (RefPropFn(env, argv[0], "sendWire", &box->send_wire_ref)) cb.send_wire = &RcSendWireCb;
    if (RefPropFn(env, argv[0], "peerCurrent", &box->peer_current_ref)) cb.peer_current = &RcPeerCurrentCb;
    if (RefPropFn(env, argv[0], "querySurface", &box->query_surface_ref)) cb.query_surface = &RcQuerySurfaceCb;
    if (RefPropFn(env, argv[0], "newId", &box->new_id_ref)) cb.new_id = &RcNewIdCb;
    if (RefPropFn(env, argv[0], "onProjection", &box->on_projection_ref)) cb.on_projection = &RcOnProjectionCb;
    if (RefPropFn(env, argv[0], "queryCapabilities", &box->query_caps_ref)) cb.query_capabilities = &RcQueryCapsCb;
    if (RefPropFn(env, argv[0], "inputStart", &box->input_start_ref)) cb.input_start = &RcInputStartCb;
    if (RefPropFn(env, argv[0], "inputSubmit", &box->input_submit_ref)) cb.input_submit = &RcInputSubmitCb;
    if (RefPropFn(env, argv[0], "inputPause", &box->input_pause_ref)) cb.input_pause = &RcInputPauseCb;
    if (RefPropFn(env, argv[0], "inputStatus", &box->input_status_ref)) cb.input_status = &RcInputStatusCb;
    if (RefPropFn(env, argv[0], "inputStop", &box->input_stop_ref)) cb.input_stop = &RcInputStopCb;

    box->runtime = cohavora_rc_runtime_create(&cb);
    if (!box->runtime) return MakeNull(env);
    return WrapHandle(env, HandleMagic::kRcRuntime, box.release(),
                      [](void* p) { delete static_cast<RcRuntimeBox*>(p); });
}

napi_value NapiRcRuntimeDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) delete static_cast<RcRuntimeBox*>(ClearHandle(env, argv[0], HandleMagic::kRcRuntime));
    return MakeUndefined(env);
}

RcRuntimeBox* GetRcBox(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<RcRuntimeBox>(env, val, HandleMagic::kRcRuntime);
    return (box && box->runtime) ? box : nullptr;
}

bool ParseRcPeer(napi_env env, napi_value obj, std::string& id_storage, cohavora_rc_peer* out) {
    if (!out || IsNullOrUndefined(env, obj)) return false;
    id_storage = GetPropString(env, obj, "identity");
    out->identity = id_storage.c_str();
    out->generation = GetPropUint64(env, obj, "generation", 0);
    out->incarnation = GetPropUint64(env, obj, "incarnation", 0);
    return true;
}

napi_value NapiRcRuntimeState(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    return MakeInt32(env, b ? cohavora_rc_runtime_state(b->runtime) : COHAVORA_RC_STATE_IDLE);
}

napi_value NapiRcRuntimeRequest(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    std::string peer_id, track;
    cohavora_rc_peer peer{};
    uint64_t now_ms = 0;
    if (!b || argc < 4 || !ParseRcPeer(env, argv[1], peer_id, &peer) ||
        !GetUtf8(env, argv[2], &track) || !GetUint64(env, argv[3], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_request(b->runtime, &peer, track.c_str(), now_ms));
}

napi_value NapiRcRuntimeConsent(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    std::string req_id;
    bool allow = false;
    uint64_t now_ms = 0;
    if (!b || argc < 4 || !GetUtf8(env, argv[1], &req_id) ||
        !GetBool(env, argv[2], &allow) || !GetUint64(env, argv[3], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_consent(b->runtime, req_id.c_str(), allow ? 1 : 0, now_ms));
}

napi_value NapiRcRuntimeActivate(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    std::string grant_id;
    uint64_t now_ms = 0;
    if (!b || argc < 3 || !GetUtf8(env, argv[1], &grant_id) || !GetUint64(env, argv[2], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_activate(b->runtime, grant_id.c_str(), now_ms));
}

napi_value NapiRcRuntimeReceive(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    cohavora_rc_message msg{};
    std::string peer_id;
    cohavora_rc_peer peer{};
    uint64_t now_ms = 0;
    if (!b || argc < 4 || !ParseRcMessage(env, argv[1], &msg) ||
        !ParseRcPeer(env, argv[2], peer_id, &peer) || !GetUint64(env, argv[3], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_receive(b->runtime, &msg, &peer, now_ms));
}

napi_value NapiRcRuntimeInput(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    cohavora_rc_input in{};
    std::string grant_id;
    uint64_t now_ms = 0, input_epoch = 0;
    if (!b || argc < 5 || !ParseRcInput(env, argv[1], &in) ||
        !GetOptionalUtf8(env, argv[2], &grant_id) ||
        !GetUint64(env, argv[3], &now_ms) || !GetUint64(env, argv[4], &input_epoch)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_input(
        b->runtime, &in, grant_id.empty() ? nullptr : grant_id.c_str(), now_ms, input_epoch));
}

napi_value NapiRcRuntimePause(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    bool paused = false;
    std::string grant_id;
    uint64_t now_ms = 0;
    if (!b || argc < 4 || !GetBool(env, argv[1], &paused) ||
        !GetOptionalUtf8(env, argv[2], &grant_id) || !GetUint64(env, argv[3], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_pause(
        b->runtime, paused ? 1 : 0, grant_id.empty() ? nullptr : grant_id.c_str(), now_ms));
}

napi_value NapiRcRuntimeTick(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    uint64_t now_ms = 0;
    if (!b || argc < 2 || !GetUint64(env, argv[1], &now_ms)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_tick(b->runtime, now_ms));
}

napi_value NapiRcRuntimeStop(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* b = argc >= 1 ? GetRcBox(env, argv[0]) : nullptr;
    int32_t reason = 0;
    if (!b || argc < 2 || !GetInt32(env, argv[1], &reason)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_rc_runtime_stop(b->runtime, reason));
}

constexpr HandleMagic kRcInputShaperMagic = static_cast<HandleMagic>(0x43524353u);
constexpr HandleMagic kChatTextDedupMagic = static_cast<HandleMagic>(0x43435444u);

napi_value MakeRcShaperBatchResult(
    napi_env env,
    cohavora_business_status st,
    const cohavora_rc_input* items,
    size_t count) {
    napi_value arr = nullptr;
    napi_create_array_with_length(env, count, &arr);
    for (size_t i = 0; i < count; ++i) {
        napi_set_element(env, arr, static_cast<uint32_t>(i), RcInputToObject(env, items[i]));
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "items", arr);
    return obj;
}

napi_value NapiRcInputShaperCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env,
        kRcInputShaperMagic,
        cohavora_rc_input_shaper_create(),
        [](void* p) {
            cohavora_rc_input_shaper_destroy(static_cast<cohavora_rc_input_shaper*>(p));
        });
}

napi_value NapiRcInputShaperDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* s = static_cast<cohavora_rc_input_shaper*>(
                ClearHandle(env, argv[0], kRcInputShaperMagic))) {
            cohavora_rc_input_shaper_destroy(s);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiRcInputShaperReset(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* s = argc >= 1
        ? UnwrapHandle<cohavora_rc_input_shaper>(env, argv[0], kRcInputShaperMagic)
        : nullptr;
    if (s) {
        cohavora_rc_input_shaper_reset(s);
    }
    return MakeUndefined(env);
}

napi_value NapiRcInputShaperOffer(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* s = argc >= 1
        ? UnwrapHandle<cohavora_rc_input_shaper>(env, argv[0], kRcInputShaperMagic)
        : nullptr;
    cohavora_rc_input in{};
    uint64_t now_ms = 0;
    bool soft_bp = false;
    if (!s || argc < 4 || !ParseRcInput(env, argv[1], &in) ||
        !GetUint64(env, argv[2], &now_ms) || !GetBool(env, argv[3], &soft_bp)) {
        return MakeRcShaperBatchResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, nullptr, 0);
    }
    cohavora_rc_input batch[4]{};
    size_t count = 0;
    const auto st = cohavora_rc_input_shaper_offer(
        s,
        &in,
        now_ms,
        soft_bp ? 1u : 0u,
        batch,
        sizeof(batch) / sizeof(batch[0]),
        &count);
    return MakeRcShaperBatchResult(env, st, batch, st == COHAVORA_BIZ_STATUS_OK ? count : 0);
}

napi_value NapiRcInputShaperFlush(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* s = argc >= 1
        ? UnwrapHandle<cohavora_rc_input_shaper>(env, argv[0], kRcInputShaperMagic)
        : nullptr;
    uint64_t now_ms = 0;
    bool soft_bp = false;
    if (!s || argc < 3 || !GetUint64(env, argv[1], &now_ms) || !GetBool(env, argv[2], &soft_bp)) {
        return MakeRcShaperBatchResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, nullptr, 0);
    }
    cohavora_rc_input batch[4]{};
    size_t count = 0;
    const auto st = cohavora_rc_input_shaper_flush(
        s,
        now_ms,
        soft_bp ? 1u : 0u,
        batch,
        sizeof(batch) / sizeof(batch[0]),
        &count);
    return MakeRcShaperBatchResult(env, st, batch, st == COHAVORA_BIZ_STATUS_OK ? count : 0);
}

napi_value NapiAnnotationValidEnvelope(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string sender, owner, track;
    uint64_t rev = 0;
    bool in_vid = false;
    if (argc < 5 || !GetOptionalUtf8(env, argv[0], &sender) || !GetOptionalUtf8(env, argv[1], &owner) ||
        !GetOptionalUtf8(env, argv[2], &track) || !GetUint64(env, argv[3], &rev) ||
        !GetBool(env, argv[4], &in_vid)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_annotation_valid_envelope(
        sender.c_str(), owner.c_str(), track.c_str(), rev, in_vid ? 1 : 0) != 0);
}

napi_value NapiAnnotationShouldProject(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string sel_o, sel_t, owner, track;
    uint64_t prev = 0, rev = 0;
    bool in_vid = false;
    if (argc < 7 || !GetOptionalUtf8(env, argv[0], &sel_o) || !GetOptionalUtf8(env, argv[1], &sel_t) ||
        !GetOptionalUtf8(env, argv[2], &owner) || !GetOptionalUtf8(env, argv[3], &track) ||
        !GetUint64(env, argv[4], &prev) || !GetUint64(env, argv[5], &rev) ||
        !GetBool(env, argv[6], &in_vid)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_annotation_should_project(
        sel_o.c_str(), sel_t.c_str(), owner.c_str(), track.c_str(), prev, rev, in_vid ? 1 : 0) != 0);
}

// =========================================================================
// 3. Chat Attachments & Chunked Transfer
// =========================================================================
struct OwnedInboundKey {
    uint64_t coordinator_session = 0;
    uint64_t native_room_generation = 0;
    uint64_t participant_incarnation = 0;
    uint64_t encryption_revision = 0;
    std::string wire_transfer_id;
};

struct OwnedStep {
    int32_t status = 0;
    int32_t failure_code = 0;
    OwnedInboundKey key{};
    OwnedInboundKey previous_key{};
    std::string ui_transfer_id;
    std::string sender_identity;
    std::string sender_name;
    std::string media_type;
    std::string file_name;
    std::string file_hash_hex;
    int64_t total_size = 0;
    int64_t seq = 0;
    int32_t progress = 0;
    bool is_private = false;
    bool started_now = false;
    bool had_active_transfer = false;
    std::string recipient_identity;
    std::vector<uint8_t> completed_bytes;
};

OwnedInboundKey CopyInboundKey(const cohavora_inbound_transfer_key& k) {
    return OwnedInboundKey{
        k.coordinator_session, k.native_room_generation, k.participant_incarnation,
        k.encryption_revision, k.wire_transfer_id ? k.wire_transfer_id : ""};
}

void RecordStepVisitor(const cohavora_attachment_step_view* v, void* ud) {
    if (!v || !ud) return;
    auto* list = static_cast<std::vector<OwnedStep>*>(ud);
    OwnedStep s{};
    s.status = v->status;
    s.failure_code = v->failure_code;
    s.key = CopyInboundKey(v->key);
    s.previous_key = CopyInboundKey(v->previous_key);
    s.ui_transfer_id = v->ui_transfer_id ? v->ui_transfer_id : "";
    s.sender_identity = v->sender_identity ? v->sender_identity : "";
    s.sender_name = v->sender_name ? v->sender_name : "";
    s.media_type = v->media_type ? v->media_type : "";
    s.file_name = v->file_name ? v->file_name : "";
    s.file_hash_hex = v->file_hash_hex ? v->file_hash_hex : "";
    s.total_size = v->total_size;
    s.seq = v->seq;
    s.progress = v->progress;
    s.is_private = v->is_private != 0;
    s.started_now = v->started_now != 0;
    s.had_active_transfer = v->had_active_transfer != 0;
    s.recipient_identity = v->recipient_identity ? v->recipient_identity : "";
    if (v->completed_bytes && v->completed_bytes_len > 0) {
        s.completed_bytes.assign(v->completed_bytes, v->completed_bytes + v->completed_bytes_len);
    }
    list->push_back(std::move(s));
}

napi_value InboundKeyToObject(napi_env env, const OwnedInboundKey& k) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "coordinatorSession", MakeUint64Number(env, k.coordinator_session));
    SetProp(env, obj, "nativeRoomGeneration", MakeUint64Number(env, k.native_room_generation));
    SetProp(env, obj, "participantIncarnation", MakeUint64Number(env, k.participant_incarnation));
    SetProp(env, obj, "encryptionRevision", MakeUint64Number(env, k.encryption_revision));
    SetProp(env, obj, "wireTransferId", MakeString(env, k.wire_transfer_id.c_str()));
    return obj;
}

napi_value StepListToResult(napi_env env, cohavora_business_status st, const std::vector<OwnedStep>& steps) {
    napi_value arr = nullptr;
    napi_create_array_with_length(env, steps.size(), &arr);
    for (size_t i = 0; i < steps.size(); ++i) {
        const auto& s = steps[i];
        napi_value item = nullptr;
        napi_create_object(env, &item);
        SetProp(env, item, "status", MakeInt32(env, s.status));
        SetProp(env, item, "failureCode", MakeInt32(env, s.failure_code));
        SetProp(env, item, "key", InboundKeyToObject(env, s.key));
        SetProp(env, item, "previousKey", InboundKeyToObject(env, s.previous_key));
        SetProp(env, item, "uiTransferId", MakeString(env, s.ui_transfer_id.c_str()));
        SetProp(env, item, "senderIdentity", MakeString(env, s.sender_identity.c_str()));
        SetProp(env, item, "senderName", MakeString(env, s.sender_name.c_str()));
        SetProp(env, item, "mediaType", MakeString(env, s.media_type.c_str()));
        SetProp(env, item, "fileName", MakeString(env, s.file_name.c_str()));
        SetProp(env, item, "fileHashHex", MakeString(env, s.file_hash_hex.c_str()));
        SetProp(env, item, "totalSize", MakeInt64Number(env, s.total_size));
        SetProp(env, item, "seq", MakeInt64Number(env, s.seq));
        SetProp(env, item, "progress", MakeInt32(env, s.progress));
        SetProp(env, item, "isPrivate", MakeBool(env, s.is_private));
        SetProp(env, item, "startedNow", MakeBool(env, s.started_now));
        SetProp(env, item, "hadActiveTransfer", MakeBool(env, s.had_active_transfer));
        SetProp(env, item, "recipientIdentity", MakeString(env, s.recipient_identity.c_str()));
        SetProp(env, item, "completedBytes", s.completed_bytes.empty()
            ? MakeNull(env)
            : MakeUint8Array(env, s.completed_bytes.data(), s.completed_bytes.size()));
        napi_set_element(env, arr, static_cast<uint32_t>(i), item);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "steps", arr);
    return obj;
}

void ParseParticipantKey(napi_env env, napi_value obj,
                         std::string& sid_buf, std::string& id_buf,
                         cohavora_participant_identity_key* out) {
    sid_buf = GetPropString(env, obj, "sid");
    id_buf = GetPropString(env, obj, "identity");
    out->native_room_generation = GetPropUint64(env, obj, "nativeRoomGeneration", 0);
    out->incarnation = GetPropUint64(env, obj, "incarnation", 0);
    out->sid = sid_buf.c_str();
    out->identity = id_buf.c_str();
}

void ParseTransferKey(napi_env env, napi_value obj, std::string& wire_id,
                      cohavora_inbound_transfer_key* out) {
    wire_id = GetPropString(env, obj, "wireTransferId");
    out->coordinator_session = GetPropUint64(env, obj, "coordinatorSession", 0);
    out->native_room_generation = GetPropUint64(env, obj, "nativeRoomGeneration", 0);
    out->participant_incarnation = GetPropUint64(env, obj, "participantIncarnation", 0);
    out->encryption_revision = GetPropUint64(env, obj, "encryptionRevision", 0);
    out->wire_transfer_id = wire_id.c_str();
}

napi_value NapiChatComputeSha256(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    if (argc < 1 || !BorrowByteSpan(env, argv[0], &ptr, &len)) return MakeNull(env);
    uint8_t digest[32]{};
    cohavora_chat_compute_sha256(ptr, len, digest);
    return MakeUint8Array(env, digest, sizeof(digest));
}

napi_value NapiChatFormatSha256HexLower(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    if (argc < 1 || !BorrowByteSpan(env, argv[0], &ptr, &len) || len != 32) return MakeString(env, "");
    char buf[65]{};
    if (cohavora_chat_format_sha256_hex_lower(ptr, buf, sizeof(buf)) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeString(env, buf);
}

napi_value NapiChatParseSha256HexStrict(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string hex;
    uint8_t digest[32]{};
    if (argc < 1 || !GetUtf8(env, argv[0], &hex) ||
        cohavora_chat_parse_sha256_hex_strict(hex.c_str(), digest) == 0) {
        return MakeNull(env);
    }
    return MakeUint8Array(env, digest, sizeof(digest));
}

struct ValidateAndHashFileRequest {
    napi_async_work work = nullptr;
    napi_deferred deferred = nullptr;
    std::string file_path;
    std::string mime_type;
    int64_t max_bytes = 0;

    bool valid = false;
    int64_t size_bytes = 0;
    std::string sha256_hex;
    std::string error_message;
};

napi_value BuildAttachmentValidationObject(napi_env env,
                                           bool valid,
                                           const std::string& mime_type,
                                           int64_t size_bytes,
                                           const std::string& sha256_hex,
                                           const std::string& error_message) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "valid", MakeBool(env, valid));
    SetProp(env, obj, "mimeType", MakeString(env, mime_type.c_str()));
    SetProp(env, obj, "sizeBytes", MakeInt64Number(env, size_bytes));
    SetProp(env, obj, "sha256Hex", MakeString(env, sha256_hex.c_str()));
    SetProp(env, obj, "base64Preview", MakeString(env, ""));
    SetProp(env, obj, "errorMessage", MakeString(env, error_message.c_str()));
    return obj;
}

void ExecuteValidateAndHashFile(napi_env, void* data) noexcept {
    auto* req = static_cast<ValidateAndHashFileRequest*>(data);
    if (!req) return;
    try {
        if (req->file_path.empty()) {
            req->error_message = "Empty file path.";
            return;
        }

        const int fd = ::open(req->file_path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            req->error_message = std::strerror(errno);
            return;
        }
        struct FdGuard {
            int fd;
            ~FdGuard() { if (fd >= 0) ::close(fd); }
        } fd_guard{fd};

        struct stat st{};
        if (::fstat(fd, &st) != 0) {
            req->error_message = std::strerror(errno);
            return;
        }
        if (!S_ISREG(st.st_mode)) {
            req->error_message = "Path is not a regular file.";
            return;
        }

        req->size_bytes = static_cast<int64_t>(st.st_size);
        if (req->size_bytes <= 0) {
            req->error_message = "Empty file.";
            return;
        }
        if (req->max_bytes <= 0 || req->size_bytes > req->max_bytes) {
            req->error_message = "File exceeds maximum allowed size.";
            return;
        }

        struct EvpMdCtxDeleter {
            void operator()(EVP_MD_CTX* ctx) const noexcept { EVP_MD_CTX_free(ctx); }
        };
        std::unique_ptr<EVP_MD_CTX, EvpMdCtxDeleter> md_ctx(EVP_MD_CTX_new());
        if (!md_ctx || EVP_DigestInit_ex(md_ctx.get(), EVP_sha256(), nullptr) != 1) {
            req->error_message = "Failed to initialize SHA-256 context.";
            return;
        }

        constexpr size_t kChunkBytes = 64u * 1024u;
        std::vector<uint8_t> chunk(kChunkBytes);
        uint64_t total_read = 0;
        for (;;) {
            const ssize_t n = ::read(fd, chunk.data(), chunk.size());
            if (n < 0) {
                if (errno == EINTR) continue;
                req->error_message = std::strerror(errno);
                return;
            }
            if (n == 0) {
                break;
            }
            total_read += static_cast<uint64_t>(n);
            if (total_read > static_cast<uint64_t>(req->max_bytes)) {
                req->size_bytes = static_cast<int64_t>(total_read);
                req->error_message = "File exceeds maximum allowed size.";
                return;
            }
            if (EVP_DigestUpdate(md_ctx.get(), chunk.data(), static_cast<size_t>(n)) != 1) {
                req->error_message = "Failed to update SHA-256 digest.";
                return;
            }
        }

        if (total_read == 0) {
            req->size_bytes = 0;
            req->error_message = "Empty file.";
            return;
        }
        req->size_bytes = static_cast<int64_t>(total_read);

        uint8_t digest[EVP_MAX_MD_SIZE]{};
        unsigned int digest_len = 0;
        if (EVP_DigestFinal_ex(md_ctx.get(), digest, &digest_len) != 1 || digest_len != 32) {
            req->error_message = "Failed to finalize SHA-256 digest.";
            return;
        }

        char hex_buf[65]{};
        if (cohavora_chat_format_sha256_hex_lower(digest, hex_buf, sizeof(hex_buf)) !=
            COHAVORA_BIZ_STATUS_OK) {
            req->error_message = "Failed to format SHA-256 digest.";
            return;
        }
        req->sha256_hex = hex_buf;
        if (req->mime_type.empty()) {
            req->mime_type = "application/octet-stream";
        }
        req->valid = (req->sha256_hex.size() == 64);
        if (!req->valid && req->error_message.empty()) {
            req->error_message = "Invalid SHA-256 digest length.";
        }
    } catch (const std::exception& e) {
        req->valid = false;
        req->error_message = e.what() ? e.what() : "Exception during async file hash.";
    } catch (...) {
        req->valid = false;
        req->error_message = "Unknown exception during async file hash.";
    }
}

void CompleteValidateAndHashFile(napi_env env, napi_status status, void* data) noexcept {
    std::unique_ptr<ValidateAndHashFileRequest> req(
        static_cast<ValidateAndHashFileRequest*>(data));
    if (!req) return;
    try {
        if (env) {
            const bool ok = (status == napi_ok && req->valid);
            const std::string err = ok ? std::string{}
                : (!req->error_message.empty() ? req->error_message : "Async file validation failed.");
            napi_value result = BuildAttachmentValidationObject(
                env, ok, req->mime_type, req->size_bytes, ok ? req->sha256_hex : std::string{}, err);
            napi_resolve_deferred(env, req->deferred, result);
        }
    } catch (...) {
        if (env) {
            bool pending = false;
            if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
                napi_value exc = nullptr;
                napi_get_and_clear_last_exception(env, &exc);
            }
        }
    }
    if (env && req->work) {
        napi_delete_async_work(env, req->work);
        req->work = nullptr;
    }
}

napi_value NapiChatValidateAndHashFileAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok || !deferred || !promise) {
        return MakeNull(env);
    }

    auto req = std::make_unique<ValidateAndHashFileRequest>();
    req->deferred = deferred;

    std::string file_path;
    std::string mime_type;
    int64_t max_bytes = 0;
    const bool has_path = (argc >= 1 && GetUtf8(env, argv[0], &file_path));
    if (argc >= 2) {
        GetOptionalUtf8(env, argv[1], &mime_type);
    }
    const bool has_max = (argc >= 3 && GetInt64(env, argv[2], &max_bytes));
    if (!has_path || !has_max) {
        napi_value err_obj = BuildAttachmentValidationObject(
            env, false, mime_type, 0, "", "Invalid arguments.");
        napi_resolve_deferred(env, deferred, err_obj);
        return promise;
    }

    req->file_path = std::move(file_path);
    req->mime_type = std::move(mime_type);
    req->max_bytes = max_bytes;

    napi_value work_name = MakeString(env, "cohavora_chat_validate_and_hash_file");
    if (napi_create_async_work(
            env, nullptr, work_name,
            &ExecuteValidateAndHashFile, &CompleteValidateAndHashFile,
            req.get(), &req->work) != napi_ok || !req->work) {
        napi_value err_obj = BuildAttachmentValidationObject(
            env, false, req->mime_type, 0, "", "Failed to create async work.");
        napi_resolve_deferred(env, deferred, err_obj);
        return promise;
    }

    if (napi_queue_async_work(env, req->work) != napi_ok) {
        napi_delete_async_work(env, req->work);
        napi_value err_obj = BuildAttachmentValidationObject(
            env, false, req->mime_type, 0, "", "Failed to queue async work.");
        napi_resolve_deferred(env, deferred, err_obj);
        return promise;
    }

    req.release();
    return promise;
}

napi_value NapiChatValidateAndHashFileSync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    std::string file_path;
    std::string mime_type;
    int64_t max_bytes = 0;
    const bool has_path = (argc >= 1 && GetUtf8(env, argv[0], &file_path));
    bool has_max = false;
    if (argc == 2) {
        has_max = GetInt64(env, argv[1], &max_bytes);
    } else if (argc >= 3) {
        GetOptionalUtf8(env, argv[1], &mime_type);
        has_max = GetInt64(env, argv[2], &max_bytes);
    }
    if (!has_path || !has_max) {
        return BuildAttachmentValidationObject(
            env, false, mime_type, 0, "", "Invalid arguments.");
    }

    ValidateAndHashFileRequest req{};
    req.file_path = std::move(file_path);
    req.mime_type = std::move(mime_type);
    req.max_bytes = max_bytes;
    ExecuteValidateAndHashFile(env, &req);
    return BuildAttachmentValidationObject(
        env, req.valid, req.mime_type, req.size_bytes,
        req.valid ? req.sha256_hex : std::string{},
        req.valid ? std::string{}
                  : (!req.error_message.empty() ? req.error_message : "Sync file validation failed."));
}

napi_value NapiChatEncodeBase64(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    if (argc < 1 || !BorrowByteSpan(env, argv[0], &ptr, &len)) return MakeString(env, "");
    const size_t cap = ((len + 2) / 3) * 4 + 4;
    std::string out(cap, '\0');
    size_t out_len = 0;
    if (cohavora_chat_encode_base64(ptr, len, out.data(), out.size(), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(out.data(), out_len));
}

napi_value NapiChatDecodeBase64Strict(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string b64;
    if (argc < 1 || !GetUtf8(env, argv[0], &b64)) return MakeNull(env);
    std::vector<uint8_t> out(b64.size() + 4);
    size_t out_len = 0;
    if (cohavora_chat_decode_base64_strict(
            b64.data(), b64.size(), out.data(), out.size(), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeNull(env);
    }
    return MakeUint8Array(env, out.data(), out_len);
}

napi_value NapiChatParsePacket(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw, local_id;
    const uint8_t* raw_bytes = nullptr;
    size_t raw_len = 0;
    if (argc < 2 || !GetUtf8(env, argv[1], &local_id)) return MakeNull(env);
    if (BorrowByteSpan(env, argv[0], &raw_bytes, &raw_len)) {
        raw.assign(reinterpret_cast<const char*>(raw_bytes), raw_len);
    } else if (!GetUtf8(env, argv[0], &raw)) {
        return MakeNull(env);
    }

    struct Capture {
        napi_env env;
        napi_value out = nullptr;
    } cap{env, MakeNull(env)};

    cohavora_chat_parse_packet(
        raw.data(), raw.size(), local_id.c_str(),
        [](const cohavora_chat_parsed_packet_view* v, void* ud) {
            auto* c = static_cast<Capture*>(ud);
            if (!v || !c) return;
            napi_value obj = nullptr;
            napi_create_object(c->env, &obj);
            SetProp(c->env, obj, "kind", MakeInt32(c->env, v->kind));
            SetProp(c->env, obj, "isPrivate", MakeBool(c->env, v->is_private != 0));
            SetProp(c->env, obj, "toIdentity", MakeString(c->env, v->to_identity));
            SetProp(c->env, obj, "messageId", MakeString(c->env, v->message_id));
            SetProp(c->env, obj, "text", MakeString(c->env, v->text));
            SetProp(c->env, obj, "seq", MakeInt64Number(c->env, v->seq));
            SetProp(c->env, obj, "transferId", MakeString(c->env, v->transfer_id));
            SetProp(c->env, obj, "mediaType", MakeString(c->env, v->media_type));
            SetProp(c->env, obj, "fileName", MakeString(c->env, v->file_name));
            SetProp(c->env, obj, "totalSize", MakeInt64Number(c->env, v->total_size));
            SetProp(c->env, obj, "totalChunks", MakeInt32(c->env, v->total_chunks));
            SetProp(c->env, obj, "chunkIndex", MakeInt32(c->env, v->chunk_index));
            SetProp(c->env, obj, "chunkData", MakeString(c->env, v->chunk_data));
            SetProp(c->env, obj, "resumeVersion", MakeInt32(c->env, v->resume_version));
            SetProp(c->env, obj, "fileHashHex", MakeString(c->env, v->file_hash_hex));
            napi_value miss = nullptr;
            napi_create_array_with_length(c->env, v->missing_chunk_count, &miss);
            for (size_t i = 0; i < v->missing_chunk_count; ++i) {
                napi_set_element(c->env, miss, static_cast<uint32_t>(i),
                                 MakeInt32(c->env, v->missing_chunks[i]));
            }
            SetProp(c->env, obj, "missingChunks", miss);
            c->out = obj;
        },
        &cap);
    return cap.out;
}

napi_value NapiChatBuildTextJson(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string msg_id, text, to_id;
    int64_t seq = 0;
    bool is_priv = false;
    if (argc < 4 || !GetUtf8(env, argv[0], &msg_id) || !GetUtf8(env, argv[1], &text) ||
        !GetInt64(env, argv[2], &seq) || !GetBool(env, argv[3], &is_priv)) {
        return MakeString(env, "");
    }
    if (argc >= 5) GetOptionalUtf8(env, argv[4], &to_id);
    std::string buf(text.size() * 2 + msg_id.size() + to_id.size() + 256, '\0');
    size_t out_len = 0;
    if (cohavora_chat_build_text_json(
            msg_id.c_str(), text.c_str(), seq, is_priv ? 1 : 0,
            to_id.empty() ? nullptr : to_id.c_str(),
            buf.data(), buf.size(), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(buf.data(), out_len));
}

napi_value NapiChatBuildRecallJson(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string msg_id, to_id;
    bool is_priv = false;
    if (argc < 2 || !GetUtf8(env, argv[0], &msg_id) || !GetBool(env, argv[1], &is_priv)) {
        return MakeString(env, "");
    }
    if (argc >= 3) GetOptionalUtf8(env, argv[2], &to_id);
    char buf[1024]{};
    size_t out_len = 0;
    if (cohavora_chat_build_recall_json(
            msg_id.c_str(), is_priv ? 1 : 0, to_id.empty() ? nullptr : to_id.c_str(),
            buf, sizeof(buf), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(buf, out_len));
}

napi_value NapiChatBuildMediaUnavailableJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string tid;
    if (argc < 1 || !GetUtf8(env, argv[0], &tid)) return MakeString(env, "");
    char buf[512]{};
    size_t out_len = 0;
    if (cohavora_chat_build_media_unavailable_json(tid.c_str(), buf, sizeof(buf), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(buf, out_len));
}

napi_value NapiChatBuildMediaResumeJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string tid;
    std::vector<int32_t> chunks;
    if (argc < 2 || !GetUtf8(env, argv[0], &tid) || !GetInt32Array(env, argv[1], &chunks)) {
        return MakeString(env, "");
    }
    std::string buf(chunks.size() * 12 + tid.size() + 256, '\0');
    size_t out_len = 0;
    if (cohavora_chat_build_media_resume_json(
            tid.c_str(), chunks.data(), chunks.size(), buf.data(), buf.size(), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(buf.data(), out_len));
}

napi_value NapiChatTextDedupCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env,
        kChatTextDedupMagic,
        cohavora_chat_text_dedup_create(),
        [](void* p) {
            cohavora_chat_text_dedup_destroy(static_cast<cohavora_chat_text_dedup*>(p));
        });
}

napi_value NapiChatTextDedupDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* d = static_cast<cohavora_chat_text_dedup*>(
                ClearHandle(env, argv[0], kChatTextDedupMagic))) {
            cohavora_chat_text_dedup_destroy(d);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiChatTextDedupClear(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* d = argc >= 1
        ? UnwrapHandle<cohavora_chat_text_dedup>(env, argv[0], kChatTextDedupMagic)
        : nullptr;
    if (d) {
        cohavora_chat_text_dedup_clear(d);
    }
    return MakeUndefined(env);
}

napi_value NapiChatTextDedupTryAdmit(napi_env env, napi_callback_info info) {
    size_t argc = 9;
    napi_value argv[9]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* d = argc >= 1
        ? UnwrapHandle<cohavora_chat_text_dedup>(env, argv[0], kChatTextDedupMagic)
        : nullptr;
    uint64_t coord_session = 0;
    uint64_t room_gen = 0;
    uint64_t inc = 0;
    uint64_t enc_rev = 0;
    std::string room_sid, sender_id, wire_msg_id;
    int64_t now_ms = 0;
    if (!d || argc < 9 ||
        !GetUint64(env, argv[1], &coord_session) ||
        !GetUint64(env, argv[2], &room_gen) ||
        !GetUint64(env, argv[3], &inc) ||
        !GetUint64(env, argv[4], &enc_rev) ||
        !GetOptionalUtf8(env, argv[5], &room_sid) ||
        !GetOptionalUtf8(env, argv[6], &sender_id) ||
        !GetOptionalUtf8(env, argv[7], &wire_msg_id) ||
        !GetInt64(env, argv[8], &now_ms)) {
        return MakeBool(env, false);
    }
    const uint8_t admitted = cohavora_chat_text_dedup_try_admit(
        d,
        coord_session,
        room_gen,
        inc,
        enc_rev,
        room_sid.c_str(),
        sender_id.c_str(),
        wire_msg_id.c_str(),
        now_ms);
    return MakeBool(env, admitted != 0);
}

napi_value NapiChatFormatRemoteUiId(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string sender_id, wire_msg_id;
    int64_t seq = 0;
    uint64_t local_counter = 0;
    if (argc < 4 ||
        !GetOptionalUtf8(env, argv[0], &sender_id) ||
        !GetOptionalUtf8(env, argv[1], &wire_msg_id) ||
        !GetInt64(env, argv[2], &seq) ||
        !GetUint64(env, argv[3], &local_counter)) {
        return MakeString(env, "");
    }
    char stack_buf[512]{};
    size_t out_len = 0;
    const auto st = cohavora_chat_format_remote_ui_id(
        sender_id.c_str(),
        wire_msg_id.c_str(),
        seq,
        local_counter,
        stack_buf,
        sizeof(stack_buf),
        &out_len);
    if (st == COHAVORA_BIZ_STATUS_OK) {
        return MakeStringView(env, std::string_view(stack_buf, out_len));
    }
    if (st == COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && out_len > 0) {
        std::string buf(out_len + 1u, '\0');
        size_t out_len2 = 0;
        if (cohavora_chat_format_remote_ui_id(
                sender_id.c_str(),
                wire_msg_id.c_str(),
                seq,
                local_counter,
                buf.data(),
                buf.size(),
                &out_len2) == COHAVORA_BIZ_STATUS_OK) {
            return MakeStringView(env, std::string_view(buf.data(), out_len2));
        }
    }
    return MakeString(env, "");
}

napi_value NapiChatCanRemoteRecall(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string actor_id, entry_sender_id;
    bool entry_is_mine = false;
    if (argc < 3 ||
        !GetOptionalUtf8(env, argv[0], &actor_id) ||
        !GetBool(env, argv[1], &entry_is_mine) ||
        !GetOptionalUtf8(env, argv[2], &entry_sender_id)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_chat_can_remote_recall(
        actor_id.c_str(),
        entry_is_mine ? 1u : 0u,
        entry_sender_id.c_str()) != 0);
}

napi_value NapiAttachmentAssemblerCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kAttachmentAssembler, cohavora_attachment_assembler_create(),
        [](void* p) { cohavora_attachment_assembler_destroy(static_cast<cohavora_attachment_assembler*>(p)); });
}

napi_value NapiAttachmentAssemblerDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* a = static_cast<cohavora_attachment_assembler*>(
                ClearHandle(env, argv[0], HandleMagic::kAttachmentAssembler))) {
            cohavora_attachment_assembler_destroy(a);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiAttachmentAssemblerActiveCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    return MakeUint64Number(env, a ? cohavora_attachment_assembler_active_count(a) : 0);
}

napi_value NapiAttachmentAssemblerTerminalCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    return MakeUint64Number(env, a ? cohavora_attachment_assembler_terminal_count(a) : 0);
}

napi_value NapiAttachmentAssemblerSetDeferCommit(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    bool defer = false;
    if (a && argc >= 2 && GetBool(env, argv[1], &defer)) {
        cohavora_attachment_assembler_set_defer_completion_commit(a, defer ? 1 : 0);
    }
    return MakeUndefined(env);
}

napi_value NapiAttachmentAssemblerOnMediaPacketRaw(napi_env env, napi_callback_info info) {
    size_t argc = 8;
    napi_value argv[8]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    uint64_t sess = 0, enc_rev = 0;
    int64_t now_ms = 0;
    std::string sid, id, sender_name, local_id, raw;
    cohavora_participant_identity_key sender{};
    if (!a || argc < 8 || !GetUint64(env, argv[1], &sess) || !GetUint64(env, argv[2], &enc_rev) ||
        IsNullOrUndefined(env, argv[3]) || !GetOptionalUtf8(env, argv[4], &sender_name) ||
        !GetUtf8(env, argv[5], &local_id) || !GetUtf8(env, argv[6], &raw) ||
        !GetInt64(env, argv[7], &now_ms)) {
        return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    ParseParticipantKey(env, argv[3], sid, id, &sender);
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_on_media_packet_raw(
        a, sess, enc_rev, &sender, sender_name.c_str(), local_id.c_str(),
        raw.data(), raw.size(), now_ms, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerOnMediaUnavailable(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    uint64_t sess = 0, enc_rev = 0;
    int64_t now_ms = 0;
    std::string sid, id, wire_tid;
    cohavora_participant_identity_key sender{};
    if (!a || argc < 6 || !GetUint64(env, argv[1], &sess) || !GetUint64(env, argv[2], &enc_rev) ||
        IsNullOrUndefined(env, argv[3]) || !GetUtf8(env, argv[4], &wire_tid) ||
        !GetInt64(env, argv[5], &now_ms)) {
        return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    ParseParticipantKey(env, argv[3], sid, id, &sender);
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_on_media_unavailable(
        a, sess, enc_rev, &sender, wire_tid.c_str(), now_ms, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerCancelTransfer(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    std::string ui_id;
    int64_t now_ms = 0;
    if (!a || argc < 3 || !GetUtf8(env, argv[1], &ui_id) || !GetInt64(env, argv[2], &now_ms)) {
        return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_cancel_transfer(
        a, ui_id.c_str(), now_ms, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerCancelParticipantTransfers(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    int64_t now_ms = 0;
    std::string sid, id;
    cohavora_participant_identity_key sender{};
    if (!a || argc < 3 || IsNullOrUndefined(env, argv[1]) || !GetInt64(env, argv[2], &now_ms)) {
        return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    ParseParticipantKey(env, argv[1], sid, id, &sender);
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_cancel_participant_transfers(
        a, &sender, now_ms, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerOnEncryptionChanged(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    if (!a) return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_on_encryption_changed(a, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerClearAll(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    if (!a) return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_clear_all(a, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerRestoreParticipantTransfers(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    int64_t now_ms = 0;
    if (!a || argc < 4 || IsNullOrUndefined(env, argv[1]) || IsNullOrUndefined(env, argv[2]) ||
        !GetInt64(env, argv[3], &now_ms)) {
        return StepListToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    std::string os, oi, ns, ni;
    cohavora_participant_identity_key old_k{}, new_k{};
    ParseParticipantKey(env, argv[1], os, oi, &old_k);
    ParseParticipantKey(env, argv[2], ns, ni, &new_k);
    std::vector<OwnedStep> steps;
    const auto st = cohavora_attachment_assembler_restore_participant_transfers(
        a, &old_k, &new_k, now_ms, &RecordStepVisitor, &steps);
    return StepListToResult(env, st, steps);
}

napi_value NapiAttachmentAssemblerCommitCompletedTransfer(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    int64_t now_ms = 0;
    std::string wire_id;
    cohavora_inbound_transfer_key key{};
    if (a && argc >= 3 && !IsNullOrUndefined(env, argv[1]) && GetInt64(env, argv[2], &now_ms)) {
        ParseTransferKey(env, argv[1], wire_id, &key);
        cohavora_attachment_assembler_commit_completed_transfer(a, &key, now_ms);
    }
    return MakeUndefined(env);
}

napi_value NapiAttachmentAssemblerResetCompletionQueued(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    std::string wire_id;
    cohavora_inbound_transfer_key key{};
    if (a && argc >= 2 && !IsNullOrUndefined(env, argv[1])) {
        ParseTransferKey(env, argv[1], wire_id, &key);
        cohavora_attachment_assembler_reset_completion_queued(a, &key);
    }
    return MakeUndefined(env);
}

napi_value NapiAttachmentAssemblerTickRecovery(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    int64_t now_ms = 0;
    bool force = false;
    std::vector<std::string> p_ids, p_sids, valid_senders;
    if (!a || argc < 6 || !GetInt64(env, argv[1], &now_ms) || !GetBool(env, argv[2], &force) ||
        !GetStringArray(env, argv[3], &p_ids) || !GetStringArray(env, argv[4], &p_sids) ||
        !GetStringArray(env, argv[5], &valid_senders) || p_ids.size() != p_sids.size()) {
        napi_value err = nullptr;
        napi_create_object(env, &err);
        SetProp(env, err, "status", MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT));
        return err;
    }

    auto pid_ptrs = ToCStrPtrs(p_ids);
    auto psid_ptrs = ToCStrPtrs(p_sids);
    auto vs_ptrs = ToCStrPtrs(valid_senders);

    struct ResumeOwned {
        OwnedInboundKey key{};
        std::string ui_transfer_id;
        std::string sender_sid;
        std::string sender_identity;
        uint64_t sender_gen = 0;
        uint64_t sender_inc = 0;
        std::string request_json;
    };
    struct RecoveryCollector {
        std::vector<OwnedStep> failures;
        std::vector<ResumeOwned> resumes;
        napi_env env = nullptr;
        napi_value is_active_fn = nullptr;
    } col{{}, {}, env, nullptr};

    size_t argc7 = 7;
    napi_value argv7[7]{};
    napi_get_cb_info(env, info, &argc7, argv7, nullptr, nullptr);
    if (argc7 >= 7 && !IsNullOrUndefined(env, argv7[6])) {
        col.is_active_fn = argv7[6];
    }

    auto is_active_cb = [](const cohavora_inbound_transfer_key* k,
                           const cohavora_participant_identity_key* sk,
                           void* ud) -> uint8_t {
        auto* c = static_cast<RecoveryCollector*>(ud);
        if (!c || !c->is_active_fn || !k || !sk) return 1;
        napi_value argv_cb[2] = {
            InboundKeyToObject(c->env, CopyInboundKey(*k)),
            nullptr,
        };
        napi_create_object(c->env, &argv_cb[1]);
        SetProp(c->env, argv_cb[1], "nativeRoomGeneration", MakeUint64Number(c->env, sk->native_room_generation));
        SetProp(c->env, argv_cb[1], "incarnation", MakeUint64Number(c->env, sk->incarnation));
        SetProp(c->env, argv_cb[1], "sid", MakeString(c->env, sk->sid));
        SetProp(c->env, argv_cb[1], "identity", MakeString(c->env, sk->identity));
        napi_value r = CallSafe(c->env, c->is_active_fn, 2, argv_cb);
        bool b = true;
        return (r && GetBool(c->env, r, &b)) ? (b ? 1 : 0) : 1;
    };

    auto fail_vis = [](const cohavora_attachment_step_view* step, void* ud) {
        RecordStepVisitor(step, &static_cast<RecoveryCollector*>(ud)->failures);
    };
    auto res_vis = [](const cohavora_attachment_resume_view* r, void* ud) {
        if (!r || !ud) return;
        auto* c = static_cast<RecoveryCollector*>(ud);
        ResumeOwned item{};
        item.key = CopyInboundKey(r->key);
        item.ui_transfer_id = r->ui_transfer_id ? r->ui_transfer_id : "";
        item.sender_gen = r->sender_key.native_room_generation;
        item.sender_inc = r->sender_key.incarnation;
        item.sender_sid = r->sender_key.sid ? r->sender_key.sid : "";
        item.sender_identity = r->sender_key.identity ? r->sender_key.identity : "";
        if (r->request_json && r->request_json_len > 0) {
            item.request_json.assign(r->request_json, r->request_json_len);
        }
        c->resumes.push_back(std::move(item));
    };

    const auto st = cohavora_attachment_assembler_tick_recovery(
        a, now_ms, force ? 1 : 0,
        pid_ptrs.data(), psid_ptrs.data(), pid_ptrs.size(),
        vs_ptrs.data(), vs_ptrs.size(),
        col.is_active_fn ? +is_active_cb : nullptr,
        &col, fail_vis, res_vis, &col);

    napi_value obj = StepListToResult(env, st, col.failures);
    napi_value res_arr = nullptr;
    napi_create_array_with_length(env, col.resumes.size(), &res_arr);
    for (size_t i = 0; i < col.resumes.size(); ++i) {
        const auto& r = col.resumes[i];
        napi_value item = nullptr;
        napi_create_object(env, &item);
        SetProp(env, item, "key", InboundKeyToObject(env, r.key));
        SetProp(env, item, "uiTransferId", MakeString(env, r.ui_transfer_id.c_str()));
        napi_value sk = nullptr;
        napi_create_object(env, &sk);
        SetProp(env, sk, "nativeRoomGeneration", MakeUint64Number(env, r.sender_gen));
        SetProp(env, sk, "incarnation", MakeUint64Number(env, r.sender_inc));
        SetProp(env, sk, "sid", MakeString(env, r.sender_sid.c_str()));
        SetProp(env, sk, "identity", MakeString(env, r.sender_identity.c_str()));
        SetProp(env, item, "senderKey", sk);
        SetProp(env, item, "requestJson", MakeStringView(env, r.request_json));
        napi_set_element(env, res_arr, static_cast<uint32_t>(i), item);
    }
    SetProp(env, obj, "resumes", res_arr);
    return obj;
}

napi_value NapiAttachmentAssemblerFindActiveKeyByUiId(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* a = argc >= 1 ? UnwrapHandle<cohavora_attachment_assembler>(env, argv[0], HandleMagic::kAttachmentAssembler) : nullptr;
    std::string ui_id;
    OwnedInboundKey k{};
    char wire_buf[256]{};
    cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    if (a && argc >= 2 && GetUtf8(env, argv[1], &ui_id)) {
        st = cohavora_attachment_assembler_find_active_key_by_ui_id(
            a, ui_id.c_str(),
            &k.coordinator_session, &k.native_room_generation,
            &k.participant_incarnation, &k.encryption_revision,
            wire_buf, sizeof(wire_buf));
        k.wire_transfer_id = wire_buf;
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "key", st == COHAVORA_BIZ_STATUS_OK ? InboundKeyToObject(env, k) : MakeNull(env));
    return obj;
}

napi_value NapiOutboundQueueCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kOutboundQueue, cohavora_outbound_queue_create(),
        [](void* p) { cohavora_outbound_queue_destroy(static_cast<cohavora_outbound_attachment_queue*>(p)); });
}

napi_value NapiOutboundQueueDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* q = static_cast<cohavora_outbound_attachment_queue*>(
                ClearHandle(env, argv[0], HandleMagic::kOutboundQueue))) {
            cohavora_outbound_queue_destroy(q);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiOutboundQueueEmpty(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    return MakeBool(env, !q || cohavora_outbound_queue_empty(q) != 0);
}

napi_value NapiOutboundQueuePendingCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    return MakeUint64Number(env, q ? cohavora_outbound_queue_pending_count(q) : 0);
}

napi_value NapiOutboundQueueCacheCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    return MakeUint64Number(env, q ? cohavora_outbound_queue_cache_count(q) : 0);
}

napi_value NapiOutboundQueueHasPendingPrimaryCommit(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    if (!q) return MakeBool(env, false);
    std::string tid;
    if (argc >= 2 && !IsNullOrUndefined(env, argv[1])) {
        if (!GetUtf8(env, argv[1], &tid)) return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_outbound_queue_has_pending_primary_commit(q, tid.c_str()) != 0);
}

napi_value NapiOutboundQueueClearPeerReplays(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    std::string recipient;
    if (q && argc >= 2 && GetUtf8(env, argv[1], &recipient)) {
        cohavora_outbound_queue_clear_peer_replays(q, recipient.c_str());
    }
    return MakeUndefined(env);
}

napi_value NapiOutboundQueueEnqueue(napi_env env, napi_callback_info info) {
    size_t argc = 9;
    napi_value argv[9]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    std::string msg_id, media_type, file_name, recipient;
    const uint8_t* data = nullptr;
    size_t size = 0;
    int64_t seq = 0, now_ms = 0;
    std::vector<std::string> auth_recips;
    if (!q || argc < 9 || !GetUtf8(env, argv[1], &msg_id) || !GetUtf8(env, argv[2], &media_type) ||
        !GetUtf8(env, argv[3], &file_name) || !BorrowByteSpan(env, argv[4], &data, &size) ||
        !GetInt64(env, argv[5], &seq) || !GetOptionalUtf8(env, argv[6], &recipient) ||
        !GetStringArray(env, argv[7], &auth_recips) || !GetInt64(env, argv[8], &now_ms)) {
        napi_value err = nullptr;
        napi_create_object(env, &err);
        SetProp(env, err, "status", MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT));
        return err;
    }
    auto auth_ptrs = ToCStrPtrs(auth_recips);

    struct Out {
        bool accepted = false;
        std::string error_code, message_id, transfer_id, file_hash_hex, start_json;
        int32_t total_chunks = 0;
        int64_t total_size = 0, seq = 0;
    } cap{};

    const auto st = cohavora_outbound_queue_enqueue(
        q, msg_id.c_str(), media_type.c_str(), file_name.c_str(), data, size, seq,
        recipient.empty() ? nullptr : recipient.c_str(),
        auth_ptrs.data(), auth_ptrs.size(), now_ms,
        [](const cohavora_outbound_enqueue_view* v, void* ud) {
            if (!v || !ud) return;
            auto* o = static_cast<Out*>(ud);
            o->accepted = v->accepted != 0;
            o->error_code = v->error_code ? v->error_code : "";
            o->message_id = v->message_id ? v->message_id : "";
            o->transfer_id = v->transfer_id ? v->transfer_id : "";
            o->file_hash_hex = v->file_hash_hex ? v->file_hash_hex : "";
            o->total_chunks = v->total_chunks;
            o->total_size = v->total_size;
            o->seq = v->seq;
            if (v->start_packet_json && v->start_packet_json_len > 0) {
                o->start_json.assign(v->start_packet_json, v->start_packet_json_len);
            }
        },
        &cap);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, cap.accepted));
    SetProp(env, obj, "errorCode", MakeString(env, cap.error_code.c_str()));
    SetProp(env, obj, "messageId", MakeString(env, cap.message_id.c_str()));
    SetProp(env, obj, "transferId", MakeString(env, cap.transfer_id.c_str()));
    SetProp(env, obj, "fileHashHex", MakeString(env, cap.file_hash_hex.c_str()));
    SetProp(env, obj, "totalChunks", MakeInt32(env, cap.total_chunks));
    SetProp(env, obj, "totalSize", MakeInt64Number(env, cap.total_size));
    SetProp(env, obj, "seq", MakeInt64Number(env, cap.seq));
    SetProp(env, obj, "startPacketJson", MakeStringView(env, cap.start_json));
    return obj;
}

napi_value NapiOutboundQueuePollNextPacket(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    int64_t now_ms = 0;
    uint64_t buffered = 0;
    std::vector<std::string> peers;
    if (!q || argc < 4 || !GetInt64(env, argv[1], &now_ms) ||
        !GetUint64(env, argv[2], &buffered) || !GetStringArray(env, argv[3], &peers)) {
        napi_value err = nullptr;
        napi_create_object(env, &err);
        SetProp(env, err, "status", MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT));
        return err;
    }
    auto peer_ptrs = ToCStrPtrs(peers);

    struct Out {
        int32_t action = 0;
        std::string message_id, transfer_id, media_type, packet_json;
        int64_t total_size = 0;
        int32_t progress = 0;
        bool completed = false;
        std::vector<std::string> destinations;
    } cap{};

    const auto st = cohavora_outbound_queue_poll_next_packet(
        q, now_ms, buffered, peer_ptrs.data(), peer_ptrs.size(),
        [](const cohavora_outbound_send_step_view* v, void* ud) {
            if (!v || !ud) return;
            auto* o = static_cast<Out*>(ud);
            o->action = v->action;
            o->message_id = v->message_id ? v->message_id : "";
            o->transfer_id = v->transfer_id ? v->transfer_id : "";
            o->media_type = v->media_type ? v->media_type : "";
            o->total_size = v->total_size;
            o->progress = v->progress;
            o->completed = v->completed != 0;
            if (v->packet_json && v->packet_json_len > 0) {
                o->packet_json.assign(v->packet_json, v->packet_json_len);
            }
            for (size_t i = 0; i < v->destination_count; ++i) {
                o->destinations.emplace_back(v->destinations[i] ? v->destinations[i] : "");
            }
        },
        &cap);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "action", MakeInt32(env, cap.action));
    SetProp(env, obj, "messageId", MakeString(env, cap.message_id.c_str()));
    SetProp(env, obj, "transferId", MakeString(env, cap.transfer_id.c_str()));
    SetProp(env, obj, "mediaType", MakeString(env, cap.media_type.c_str()));
    SetProp(env, obj, "totalSize", MakeInt64Number(env, cap.total_size));
    SetProp(env, obj, "progress", MakeInt32(env, cap.progress));
    SetProp(env, obj, "completed", MakeBool(env, cap.completed));
    SetProp(env, obj, "packetJson", MakeStringView(env, cap.packet_json));
    napi_value dests = nullptr;
    napi_create_array_with_length(env, cap.destinations.size(), &dests);
    for (size_t i = 0; i < cap.destinations.size(); ++i) {
        napi_set_element(env, dests, static_cast<uint32_t>(i),
                         MakeString(env, cap.destinations[i].c_str()));
    }
    SetProp(env, obj, "destinations", dests);
    return obj;
}

napi_value NapiOutboundQueueMarkCurrentPacketSent(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    int64_t now_ms = 0;
    if (q && argc >= 2 && GetInt64(env, argv[1], &now_ms)) {
        cohavora_outbound_queue_mark_current_packet_sent(q, now_ms);
    }
    return MakeUndefined(env);
}

napi_value NapiOutboundQueueHandleResumeRequestRaw(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    std::string sender_id, local_id, raw;
    int64_t now_ms = 0;
    if (!q || argc < 5 || !GetUtf8(env, argv[1], &sender_id) ||
        !GetUtf8(env, argv[2], &local_id) || !GetUtf8(env, argv[3], &raw) ||
        !GetInt64(env, argv[4], &now_ms)) {
        napi_value err = nullptr;
        napi_create_object(env, &err);
        SetProp(env, err, "status", MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT));
        return err;
    }

    struct Out {
        bool queued_replay = false, emit_unavailable = false;
        std::string unavailable_json, destination_identity;
    } cap{};

    const auto st = cohavora_outbound_queue_handle_resume_request_raw(
        q, sender_id.c_str(), local_id.c_str(), raw.data(), raw.size(), now_ms,
        [](const cohavora_outbound_resume_view* v, void* ud) {
            if (!v || !ud) return;
            auto* o = static_cast<Out*>(ud);
            o->queued_replay = v->queued_replay != 0;
            o->emit_unavailable = v->emit_unavailable != 0;
            o->destination_identity = v->destination_identity ? v->destination_identity : "";
            if (v->unavailable_packet_json && v->unavailable_packet_json_len > 0) {
                o->unavailable_json.assign(v->unavailable_packet_json, v->unavailable_packet_json_len);
            }
        },
        &cap);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "queuedReplay", MakeBool(env, cap.queued_replay));
    SetProp(env, obj, "emitUnavailable", MakeBool(env, cap.emit_unavailable));
    SetProp(env, obj, "unavailablePacketJson", MakeStringView(env, cap.unavailable_json));
    SetProp(env, obj, "destinationIdentity", MakeString(env, cap.destination_identity.c_str()));
    return obj;
}

napi_value BuildCancelledResult(napi_env env, cohavora_business_status st,
                                const std::vector<std::tuple<std::string, std::string, std::string, int64_t>>& items) {
    napi_value arr = nullptr;
    napi_create_array_with_length(env, items.size(), &arr);
    for (size_t i = 0; i < items.size(); ++i) {
        napi_value item = nullptr;
        napi_create_object(env, &item);
        SetProp(env, item, "messageId", MakeString(env, std::get<0>(items[i]).c_str()));
        SetProp(env, item, "transferId", MakeString(env, std::get<1>(items[i]).c_str()));
        SetProp(env, item, "mediaType", MakeString(env, std::get<2>(items[i]).c_str()));
        SetProp(env, item, "totalSize", MakeInt64Number(env, std::get<3>(items[i])));
        napi_set_element(env, arr, static_cast<uint32_t>(i), item);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "cancelled", arr);
    return obj;
}

napi_value RetireOutboundById(
    napi_env env, size_t argc, const napi_value* argv, decltype(&cohavora_outbound_queue_cancel_by_id) retire) {
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    std::string id;
    if (!q || argc < 2 || !GetUtf8(env, argv[1], &id)) {
        return BuildCancelledResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    }
    std::vector<std::tuple<std::string, std::string, std::string, int64_t>> items;
    const auto st = retire(
        q, id.c_str(),
        [](const cohavora_outbound_cancelled_view* v, void* ud) {
            if (!v || !ud) return;
            static_cast<decltype(&items)>(ud)->emplace_back(
                v->message_id ? v->message_id : "",
                v->transfer_id ? v->transfer_id : "",
                v->media_type ? v->media_type : "",
                v->total_size);
        },
        &items);
    return BuildCancelledResult(env, st, items);
}

napi_value NapiOutboundQueueCancelById(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    return RetireOutboundById(env, argc, argv, cohavora_outbound_queue_cancel_by_id);
}

napi_value NapiOutboundQueueRecallByTransferId(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    return RetireOutboundById(env, argc, argv, cohavora_outbound_queue_recall_by_transfer_id);
}

napi_value NapiOutboundQueueClearAll(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    if (!q) return BuildCancelledResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, {});
    std::vector<std::tuple<std::string, std::string, std::string, int64_t>> items;
    const auto st = cohavora_outbound_queue_clear_all(
        q,
        [](const cohavora_outbound_cancelled_view* v, void* ud) {
            if (!v || !ud) return;
            static_cast<decltype(&items)>(ud)->emplace_back(
                v->message_id ? v->message_id : "",
                v->transfer_id ? v->transfer_id : "",
                v->media_type ? v->media_type : "",
                v->total_size);
        },
        &items);
    return BuildCancelledResult(env, st, items);
}

napi_value NapiOutboundQueuePruneCache(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* q = argc >= 1 ? UnwrapHandle<cohavora_outbound_attachment_queue>(env, argv[0], HandleMagic::kOutboundQueue) : nullptr;
    int64_t now_ms = 0;
    if (q && argc >= 2 && GetInt64(env, argv[1], &now_ms)) {
        cohavora_outbound_queue_prune_cache(q, now_ms);
    }
    return MakeUndefined(env);
}

// =========================================================================
// 4. Session Lifecycle & OS Network Hint
// =========================================================================
napi_value SessionSnapshotToObject(napi_env env, const cohavora_session_lifecycle_snapshot& s) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "sessionGeneration", MakeUint64Number(env, s.session_generation));
    SetProp(env, obj, "nativeRoomGeneration", MakeUint64Number(env, s.native_room_generation));
    SetProp(env, obj, "phase", MakeInt32(env, s.phase));
    SetProp(env, obj, "startupOutcome", MakeInt32(env, s.startup_outcome));
    SetProp(env, obj, "audioState", MakeInt32(env, s.audio_state));
    SetProp(env, obj, "videoState", MakeInt32(env, s.video_state));
    SetProp(env, obj, "encryptionRequired", MakeBool(env, s.encryption_required != 0));
    SetProp(env, obj, "roomPresentable", MakeBool(env, s.room_presentable != 0));
    SetProp(env, obj, "startupCommitted", MakeBool(env, s.startup_committed != 0));
    SetProp(env, obj, "startupTerminal", MakeBool(env, s.startup_terminal != 0));
    SetProp(env, obj, "listenOnly", MakeBool(env, s.listen_only != 0));
    SetProp(env, obj, "reconnectPending", MakeBool(env, s.reconnect_pending != 0));
    SetProp(env, obj, "operationalReady", MakeBool(env, s.operational_ready != 0));
    SetProp(env, obj, "allowAutoResumeMediaAfterReconnect",
            MakeBool(env, s.allow_auto_resume_media_after_reconnect != 0));
    SetProp(env, obj, "staleEventCount", MakeUint32(env, s.stale_event_count));
    return obj;
}

napi_value SessionTransitionResult(napi_env env, cohavora_business_status st,
                                   const cohavora_session_transition_result& r) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted != 0));
    SetProp(env, obj, "actions", MakeUint32(env, r.actions));
    SetProp(env, obj, "snapshot", SessionSnapshotToObject(env, r.snapshot));
    return obj;
}

napi_value NapiSessionLifecycleCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kSessionLifecycle, cohavora_session_lifecycle_create(),
        [](void* p) { cohavora_session_lifecycle_destroy(static_cast<cohavora_session_lifecycle*>(p)); });
}

napi_value NapiSessionLifecycleDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* l = static_cast<cohavora_session_lifecycle*>(
                ClearHandle(env, argv[0], HandleMagic::kSessionLifecycle))) {
            cohavora_session_lifecycle_destroy(l);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiSessionLifecycleReset(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* l = UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle)) {
            cohavora_session_lifecycle_reset(l);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiSessionLifecycleSnapshotGet(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* l = argc >= 1 ? UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle) : nullptr;
    cohavora_session_lifecycle_snapshot snap{};
    snap.struct_size = sizeof(snap);
    const auto st = l
        ? cohavora_session_lifecycle_snapshot_get(l, &snap)
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "snapshot", SessionSnapshotToObject(env, snap));
    return obj;
}

napi_value NapiSessionLifecycleBegin(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* l = argc >= 1 ? UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle) : nullptr;
    cohavora_session_transition_result res{};
    res.struct_size = sizeof(res);
    res.snapshot.struct_size = sizeof(res.snapshot);
    if (!l || argc < 2 || IsNullOrUndefined(env, argv[1])) {
        return SessionTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, res);
    }
    cohavora_session_start_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.session_generation = GetPropUint64(env, argv[1], "sessionGeneration", 0);
    cfg.startup_mode = GetPropInt32(env, argv[1], "startupMode", 0);
    cfg.reconnect_policy = GetPropInt32(env, argv[1], "reconnectPolicy", 0);
    cfg.audio_requirement = GetPropInt32(env, argv[1], "audioRequirement", 0);
    cfg.video_requirement = GetPropInt32(env, argv[1], "videoRequirement", 0);
    cfg.encryption_required = GetPropBool(env, argv[1], "encryptionRequired", false) ? 1 : 0;
    return SessionTransitionResult(env, cohavora_session_lifecycle_begin(l, &cfg, &res), res);
}

template <cohavora_business_status (*Fn)(cohavora_session_lifecycle*, uint64_t, cohavora_session_transition_result*)>
napi_value NapiSessionGenOp(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* l = argc >= 1 ? UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle) : nullptr;
    uint64_t gen = 0;
    cohavora_session_transition_result res{};
    res.struct_size = sizeof(res);
    res.snapshot.struct_size = sizeof(res.snapshot);
    if (!l || argc < 2 || !GetUint64(env, argv[1], &gen)) {
        return SessionTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, res);
    }
    return SessionTransitionResult(env, Fn(l, gen, &res), res);
}

template <cohavora_business_status (*Fn)(cohavora_session_lifecycle*, uint64_t, uint64_t, cohavora_session_transition_result*)>
napi_value NapiSessionDualGenOp(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* l = argc >= 1 ? UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle) : nullptr;
    uint64_t sg = 0, rg = 0;
    cohavora_session_transition_result res{};
    res.struct_size = sizeof(res);
    res.snapshot.struct_size = sizeof(res.snapshot);
    if (!l || argc < 3 || !GetUint64(env, argv[1], &sg) || !GetUint64(env, argv[2], &rg)) {
        return SessionTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, res);
    }
    return SessionTransitionResult(env, Fn(l, sg, rg, &res), res);
}

napi_value NapiSessionLifecycleOnTrackStartupResult(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* l = argc >= 1 ? UnwrapHandle<cohavora_session_lifecycle>(env, argv[0], HandleMagic::kSessionLifecycle) : nullptr;
    uint64_t gen = 0;
    int32_t kind = 0, state = 0;
    bool fatal = false;
    cohavora_session_transition_result res{};
    res.struct_size = sizeof(res);
    res.snapshot.struct_size = sizeof(res.snapshot);
    if (!l || argc < 5 || !GetUint64(env, argv[1], &gen) || !GetInt32(env, argv[2], &kind) ||
        !GetInt32(env, argv[3], &state) || !GetBool(env, argv[4], &fatal)) {
        return SessionTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, res);
    }
    return SessionTransitionResult(
        env,
        cohavora_session_lifecycle_on_track_startup_result(l, gen, kind, state, fatal ? 1 : 0, &res),
        res);
}

napi_value NapiNetworkObservePath(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t prev = 0, curr = 0;
    bool diff = false;
    if (argc < 3 || !GetInt32(env, argv[0], &prev) || !GetInt32(env, argv[1], &curr) ||
        !GetBool(env, argv[2], &diff)) {
        return MakeInt32(env, COHAVORA_NET_HINT_NONE);
    }
    return MakeInt32(env, cohavora_network_observe_path(prev, curr, diff ? 1 : 0));
}

// =========================================================================
// 5. Media Intent Arbitration
// =========================================================================
napi_value MakeMediaUint64(napi_env env, uint64_t value) {
    napi_value result = nullptr;
    napi_create_bigint_uint64(env, value, &result);
    return result;
}

bool GetMediaUint64(napi_env env, napi_value value, uint64_t* out) {
    bool lossless = false;
    return napi_get_value_bigint_uint64(env, value, out, &lossless) == napi_ok && lossless;
}

napi_value MediaIntentSnapshotToObject(napi_env env, const cohavora_media_intent_snapshot& s,
                                       const cohavora_media_intent_snapshot_v2* v2 = nullptr) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    // Preserve the numeric fields of the v1 API. All v2 uint64_t values are bigint.
    const auto make64 = v2 ? MakeMediaUint64 : MakeUint64Number;
    SetProp(env, obj, "sessionGeneration", make64(env, s.session_generation));
    SetProp(env, obj, "reconnectPolicy", MakeInt32(env, s.reconnect_policy));
    SetProp(env, obj, "activeInterrupts", MakeUint32(env, s.active_interrupts));
    SetProp(env, obj, "micDesired", MakeBool(env, s.mic_desired != 0));
    SetProp(env, obj, "micEffective", MakeBool(env, s.mic_effective != 0));
    SetProp(env, obj, "micSuspendedBySystem", MakeBool(env, s.mic_suspended_by_system != 0));
    SetProp(env, obj, "micAutoResumePermitted", MakeBool(env, s.mic_auto_resume_permitted != 0));
    SetProp(env, obj, "camDesired", MakeBool(env, s.cam_desired != 0));
    SetProp(env, obj, "camEffective", MakeBool(env, s.cam_effective != 0));
    SetProp(env, obj, "camSuspendedBySystem", MakeBool(env, s.cam_suspended_by_system != 0));
    SetProp(env, obj, "camAutoResumePermitted", MakeBool(env, s.cam_auto_resume_permitted != 0));
    SetProp(env, obj, "shareActive", MakeBool(env, s.share_active != 0));
    SetProp(env, obj, "shareUserPaused", MakeBool(env, s.share_user_paused != 0));
    SetProp(env, obj, "shareSystemPaused", MakeBool(env, s.share_system_paused != 0));
    SetProp(env, obj, "shareEffectivePaused", MakeBool(env, s.share_effective_paused != 0));
    SetProp(env, obj, "shareAutoResumePermitted", MakeBool(env, s.share_auto_resume_permitted != 0));
    SetProp(env, obj, "shareQualityStatus", MakeUint32(env, s.share_quality_status));
    SetProp(env, obj, "shareQualityRevision", make64(env, s.share_quality_revision));
    SetProp(env, obj, "requestedShareQuality", MakeInt32(env, s.requested_share_quality));
    SetProp(env, obj, "effectiveShareQuality", MakeInt32(env, s.effective_share_quality));
    SetProp(env, obj, "staleEventCount", MakeUint32(env, s.stale_event_count));
    SetProp(env, obj, "preferredCameraId", MakeString(env, s.preferred_camera_id));
    SetProp(env, obj, "selectedCameraId", MakeString(env, s.selected_camera_id));
    if (v2) {
        SetProp(env, obj, "version", MakeUint32(env, v2->version));
        SetProp(env, obj, "micPrepState", MakeUint32(env, v2->mic_prep_state));
        SetProp(env, obj, "camPrepState", MakeUint32(env, v2->cam_prep_state));
        SetProp(env, obj, "micMuteRevision", make64(env, v2->mic_mute_revision));
        SetProp(env, obj, "appliedMicMuteRevision", make64(env, v2->applied_mic_mute_revision));
        SetProp(env, obj, "camMuteRevision", make64(env, v2->cam_mute_revision));
        SetProp(env, obj, "appliedCamMuteRevision", make64(env, v2->applied_cam_mute_revision));
    }
    return obj;
}

napi_value MediaIntentTransitionResult(napi_env env, cohavora_business_status st,
                                       const cohavora_media_intent_transition& t) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, t.accepted != 0));
    SetProp(env, obj, "actions", MakeUint32(env, t.actions));
    SetProp(env, obj, "snapshot", MediaIntentSnapshotToObject(env, t.snapshot));
    return obj;
}

void InitTransitionStruct(cohavora_media_intent_transition& t) {
    std::memset(&t, 0, sizeof(t));
    t.struct_size = sizeof(t);
    t.snapshot.struct_size = sizeof(t.snapshot);
}

napi_value NapiMediaIntentCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kMediaIntent, cohavora_media_intent_create(),
        [](void* p) { cohavora_media_intent_destroy(static_cast<cohavora_media_intent*>(p)); });
}

napi_value NapiMediaIntentDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* c = static_cast<cohavora_media_intent*>(
                ClearHandle(env, argv[0], HandleMagic::kMediaIntent))) {
            cohavora_media_intent_destroy(c);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiMediaIntentReset(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* c = UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent)) {
            cohavora_media_intent_reset(c);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiMediaIntentSnapshotGet(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    cohavora_media_intent_snapshot s{};
    s.struct_size = sizeof(s);
    const auto st = c ? cohavora_media_intent_snapshot_get(c, &s) : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "snapshot", MediaIntentSnapshotToObject(env, s));
    return obj;
}

napi_value NapiMediaIntentSnapshotGetV2(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    cohavora_media_intent_snapshot_v2 s{};
    s.struct_size = sizeof(s);
    const auto st = c ? cohavora_media_intent_snapshot_get_v2(c, &s) : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "snapshot", MediaIntentSnapshotToObject(env, s.base, &s));
    return obj;
}

napi_value NapiMediaIntentMarkPrepState(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    uint64_t gen = 0;
    bool video = false;
    int32_t state = 0;
    double raw_state = 0;
    if (!c || argc < 4 || !GetMediaUint64(env, argv[1], &gen) ||
        napi_get_value_bool(env, argv[2], &video) != napi_ok ||
        !GetInt32(env, argv[3], &state) || !GetDouble(env, argv[3], &raw_state) || raw_state != state) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    const auto st = cohavora_media_intent_mark_prep_state(c, gen, video ? 1 : 0, state, &tr);
    return MediaIntentTransitionResult(env, st, tr);
}

napi_value NapiMediaIntentOnMuteApplied(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    uint64_t gen = 0, revision = 0;
    bool video = false;
    if (!c || argc < 4 || !GetMediaUint64(env, argv[1], &gen) ||
        napi_get_value_bool(env, argv[2], &video) != napi_ok || !GetMediaUint64(env, argv[3], &revision)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    const auto st = cohavora_media_intent_on_mute_applied(c, gen, video ? 1 : 0, revision, &tr);
    return MediaIntentTransitionResult(env, st, tr);
}

napi_value NapiMediaIntentBeginSession(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    int32_t policy = 0;
    bool mic = false, cam = false;
    std::string pref_cam;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 6 || !GetUint64(env, argv[1], &gen) || !GetInt32(env, argv[2], &policy) ||
        !GetBool(env, argv[3], &mic) || !GetBool(env, argv[4], &cam) ||
        !GetOptionalUtf8(env, argv[5], &pref_cam)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_begin_session(c, gen, policy, mic ? 1 : 0, cam ? 1 : 0, pref_cam.c_str(), &tr),
        tr);
}

napi_value NapiMediaIntentSetUserMicDesired(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    bool desired = false;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetBool(env, argv[2], &desired)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_set_user_mic_desired(c, gen, desired ? 1 : 0, &tr), tr);
}

napi_value NapiMediaIntentSetUserCamDesired(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    bool desired = false, has_pref = false;
    std::string pref;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 5 || !GetUint64(env, argv[1], &gen) || !GetBool(env, argv[2], &desired) ||
        !GetBool(env, argv[3], &has_pref) || !GetOptionalUtf8(env, argv[4], &pref)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_set_user_cam_desired(
            c, gen, desired ? 1 : 0, has_pref ? 1 : 0, pref.c_str(), &tr),
        tr);
}

napi_value NapiMediaIntentOnPermissionDenied(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    bool is_vid = false;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetBool(env, argv[2], &is_vid)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_permission_denied(c, gen, is_vid ? 1 : 0, &tr), tr);
}

napi_value NapiMediaIntentOnSystemInterrupt(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    uint32_t reasons = 0;
    bool pause_share = false;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 4 || !GetUint64(env, argv[1], &gen) || !GetUint32(env, argv[2], &reasons) ||
        !GetBool(env, argv[3], &pause_share)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_system_interrupt(c, gen, reasons, pause_share ? 1 : 0, &tr), tr);
}

napi_value NapiMediaIntentOnSystemResume(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    uint32_t reasons = 0;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetUint32(env, argv[2], &reasons)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_system_resume(c, gen, reasons, &tr), tr);
}

napi_value NapiMediaIntentOnCameraDevicesChanged(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    std::vector<std::string> cams;
    std::string active;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 4 || !GetUint64(env, argv[1], &gen) ||
        !GetStringArray(env, argv[2], &cams) || !GetOptionalUtf8(env, argv[3], &active)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    auto ptrs = ToCStrPtrs(cams);
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_camera_devices_changed(
            c, gen, ptrs.data(), ptrs.size(), active.c_str(), &tr),
        tr);
}

napi_value NapiMediaIntentOnShareStarted(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    int32_t quality = 0;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetInt32(env, argv[2], &quality)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_share_started(c, gen, quality, &tr), tr);
}

napi_value NapiMediaIntentSetUserSharePaused(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    bool paused = false;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetBool(env, argv[2], &paused)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_set_user_share_paused(c, gen, paused ? 1 : 0, &tr), tr);
}

napi_value NapiMediaIntentRequestShareQuality(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    int32_t quality = 0;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &gen) || !GetInt32(env, argv[2], &quality)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_request_share_quality(c, gen, quality, &tr), tr);
}

napi_value NapiMediaIntentOnShareQualityResult(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0, rev = 0;
    int32_t applied = 0, qstat = 0;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 5 || !GetUint64(env, argv[1], &gen) || !GetUint64(env, argv[2], &rev) ||
        !GetInt32(env, argv[3], &applied) || !GetInt32(env, argv[4], &qstat)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(
        env, cohavora_media_intent_on_share_quality_result(c, gen, rev, applied, qstat, &tr), tr);
}

template <cohavora_business_status (*Fn)(cohavora_media_intent*, uint64_t, cohavora_media_intent_transition*)>
napi_value NapiMediaIntentGenOp(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_media_intent>(env, argv[0], HandleMagic::kMediaIntent) : nullptr;
    uint64_t gen = 0;
    cohavora_media_intent_transition tr{};
    InitTransitionStruct(tr);
    if (!c || argc < 2 || !GetUint64(env, argv[1], &gen)) {
        return MediaIntentTransitionResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, tr);
    }
    return MediaIntentTransitionResult(env, Fn(c, gen, &tr), tr);
}

// =========================================================================
// 6. Orchestration: Call Invite, Meeting Catalog, Presence Watch
// =========================================================================
struct OwnedCallSessionMeta {
    bool e2ee_required = false;
    bool encryption_policy_known = false;
    int32_t timeout_sec = 0;
    int64_t expires_at_ms = 0;
    std::string call_id, meeting_id, meeting_title, mode, media_type;
    std::string caller_user_id, caller_nickname, callee_user_id, callee_nickname, state;
};

struct OwnedCallTransition {
    bool accepted = false, ignored_stale = false, buffered = false, state_changed = false;
    int32_t phase = 0;
    uint64_t auth_generation = 0, call_generation = 0, stale_event_count = 0;
    bool start_ringtone = false, stop_ringtone = false;
    bool start_ringback = false, stop_ringback = false;
    bool arm_timeout = false, disarm_timeout = false;
    bool acquire_entry_reservation = false, release_entry_reservation = false;
    int32_t timeout_ms = 0;
    bool emit_incoming = false, emit_silent_missed = false, emit_accepted_handoff = false;
    bool matched_outgoing = false, matched_incoming = false, emit_ended = false;
    bool has_session = false, has_livekit = false;
    int32_t terminal_reason = 0;
    std::string send_cancel_call_id, send_reject_call_id, send_reject_reason, notice_code;
    OwnedCallSessionMeta session{};
    bool lk_e2ee_required = false;
    std::string lk_url, lk_token, lk_meeting_id;
};

struct ParsedSessionMeta {
    OwnedCallSessionMeta storage;
    cohavora_call_session_meta view{};
};

void ParseCallSessionMeta(napi_env env, napi_value obj, ParsedSessionMeta& out) {
    out.storage.e2ee_required = GetPropBool(env, obj, "e2eeRequired", false);
    out.storage.encryption_policy_known = GetPropBool(env, obj, "encryptionPolicyKnown", false);
    out.storage.timeout_sec = GetPropInt32(env, obj, "timeoutSec", 0);
    out.storage.expires_at_ms = GetPropInt64(env, obj, "expiresAtMs", 0);
    out.storage.call_id = GetPropString(env, obj, "callId");
    out.storage.meeting_id = GetPropString(env, obj, "meetingId");
    out.storage.meeting_title = GetPropString(env, obj, "meetingTitle");
    out.storage.mode = GetPropString(env, obj, "mode");
    out.storage.media_type = GetPropString(env, obj, "mediaType");
    out.storage.caller_user_id = GetPropString(env, obj, "callerUserId");
    out.storage.caller_nickname = GetPropString(env, obj, "callerNickname");
    out.storage.callee_user_id = GetPropString(env, obj, "calleeUserId");
    out.storage.callee_nickname = GetPropString(env, obj, "calleeNickname");
    out.storage.state = GetPropString(env, obj, "state");

    out.view.struct_size = sizeof(out.view);
    out.view.e2ee_required = out.storage.e2ee_required ? 1 : 0;
    out.view.encryption_policy_known = out.storage.encryption_policy_known ? 1 : 0;
    out.view.timeout_sec = out.storage.timeout_sec;
    out.view.expires_at_ms = out.storage.expires_at_ms;
    out.view.call_id = out.storage.call_id.c_str();
    out.view.meeting_id = out.storage.meeting_id.c_str();
    out.view.meeting_title = out.storage.meeting_title.c_str();
    out.view.mode = out.storage.mode.c_str();
    out.view.media_type = out.storage.media_type.c_str();
    out.view.caller_user_id = out.storage.caller_user_id.c_str();
    out.view.caller_nickname = out.storage.caller_nickname.c_str();
    out.view.callee_user_id = out.storage.callee_user_id.c_str();
    out.view.callee_nickname = out.storage.callee_nickname.c_str();
    out.view.state = out.storage.state.c_str();
}

struct ParsedLiveKitMeta {
    std::string url, token, meeting_id;
    cohavora_call_livekit_meta view{};
};

void ParseCallLiveKitMeta(napi_env env, napi_value obj, ParsedLiveKitMeta& out) {
    out.url = GetPropString(env, obj, "url");
    out.token = GetPropString(env, obj, "token");
    out.meeting_id = GetPropString(env, obj, "meetingId");
    out.view.struct_size = sizeof(out.view);
    out.view.e2ee_required = GetPropBool(env, obj, "e2eeRequired", false) ? 1 : 0;
    out.view.url = out.url.c_str();
    out.view.token = out.token.c_str();
    out.view.meeting_id = out.meeting_id.c_str();
}

void RecordCallTransition(const cohavora_call_transition_view* v, void* ud) {
    if (!v || !ud) return;
    auto* o = static_cast<OwnedCallTransition*>(ud);
    o->accepted = v->accepted != 0;
    o->ignored_stale = v->ignored_stale != 0;
    o->buffered = v->buffered != 0;
    o->state_changed = v->state_changed != 0;
    o->phase = v->phase;
    o->auth_generation = v->auth_generation;
    o->call_generation = v->call_generation;
    o->stale_event_count = v->stale_event_count;
    o->start_ringtone = v->start_ringtone != 0;
    o->stop_ringtone = v->stop_ringtone != 0;
    o->start_ringback = v->start_ringback != 0;
    o->stop_ringback = v->stop_ringback != 0;
    o->arm_timeout = v->arm_timeout != 0;
    o->disarm_timeout = v->disarm_timeout != 0;
    o->acquire_entry_reservation = v->acquire_entry_reservation != 0;
    o->release_entry_reservation = v->release_entry_reservation != 0;
    o->timeout_ms = v->timeout_ms;
    o->emit_incoming = v->emit_incoming != 0;
    o->emit_silent_missed = v->emit_silent_missed != 0;
    o->emit_accepted_handoff = v->emit_accepted_handoff != 0;
    o->matched_outgoing = v->matched_outgoing != 0;
    o->matched_incoming = v->matched_incoming != 0;
    o->emit_ended = v->emit_ended != 0;
    o->has_session = v->has_session != 0;
    o->has_livekit = v->has_livekit != 0;
    o->terminal_reason = v->terminal_reason;
    o->send_cancel_call_id = v->send_cancel_call_id ? v->send_cancel_call_id : "";
    o->send_reject_call_id = v->send_reject_call_id ? v->send_reject_call_id : "";
    o->send_reject_reason = v->send_reject_reason ? v->send_reject_reason : "";
    o->notice_code = v->notice_code ? v->notice_code : "";
    if (o->has_session) {
        const auto& s = v->session;
        o->session.e2ee_required = s.e2ee_required != 0;
        o->session.encryption_policy_known = s.encryption_policy_known != 0;
        o->session.timeout_sec = s.timeout_sec;
        o->session.expires_at_ms = s.expires_at_ms;
        o->session.call_id = s.call_id ? s.call_id : "";
        o->session.meeting_id = s.meeting_id ? s.meeting_id : "";
        o->session.meeting_title = s.meeting_title ? s.meeting_title : "";
        o->session.mode = s.mode ? s.mode : "";
        o->session.media_type = s.media_type ? s.media_type : "";
        o->session.caller_user_id = s.caller_user_id ? s.caller_user_id : "";
        o->session.caller_nickname = s.caller_nickname ? s.caller_nickname : "";
        o->session.callee_user_id = s.callee_user_id ? s.callee_user_id : "";
        o->session.callee_nickname = s.callee_nickname ? s.callee_nickname : "";
        o->session.state = s.state ? s.state : "";
    }
    if (o->has_livekit) {
        o->lk_e2ee_required = v->livekit.e2ee_required != 0;
        o->lk_url = v->livekit.url ? v->livekit.url : "";
        o->lk_token = v->livekit.token ? v->livekit.token : "";
        o->lk_meeting_id = v->livekit.meeting_id ? v->livekit.meeting_id : "";
    }
}

napi_value CallTransitionToResult(napi_env env, cohavora_business_status st,
                                  const OwnedCallTransition& o) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, o.accepted));
    SetProp(env, obj, "ignoredStale", MakeBool(env, o.ignored_stale));
    SetProp(env, obj, "buffered", MakeBool(env, o.buffered));
    SetProp(env, obj, "stateChanged", MakeBool(env, o.state_changed));
    SetProp(env, obj, "phase", MakeInt32(env, o.phase));
    SetProp(env, obj, "authGeneration", MakeUint64Number(env, o.auth_generation));
    SetProp(env, obj, "callGeneration", MakeUint64Number(env, o.call_generation));
    SetProp(env, obj, "staleEventCount", MakeUint64Number(env, o.stale_event_count));
    SetProp(env, obj, "startRingtone", MakeBool(env, o.start_ringtone));
    SetProp(env, obj, "stopRingtone", MakeBool(env, o.stop_ringtone));
    SetProp(env, obj, "startRingback", MakeBool(env, o.start_ringback));
    SetProp(env, obj, "stopRingback", MakeBool(env, o.stop_ringback));
    SetProp(env, obj, "armTimeout", MakeBool(env, o.arm_timeout));
    SetProp(env, obj, "disarmTimeout", MakeBool(env, o.disarm_timeout));
    SetProp(env, obj, "acquireEntryReservation", MakeBool(env, o.acquire_entry_reservation));
    SetProp(env, obj, "releaseEntryReservation", MakeBool(env, o.release_entry_reservation));
    SetProp(env, obj, "timeoutMs", MakeInt32(env, o.timeout_ms));
    SetProp(env, obj, "emitIncoming", MakeBool(env, o.emit_incoming));
    SetProp(env, obj, "emitSilentMissed", MakeBool(env, o.emit_silent_missed));
    SetProp(env, obj, "emitAcceptedHandoff", MakeBool(env, o.emit_accepted_handoff));
    SetProp(env, obj, "matchedOutgoing", MakeBool(env, o.matched_outgoing));
    SetProp(env, obj, "matchedIncoming", MakeBool(env, o.matched_incoming));
    SetProp(env, obj, "emitEnded", MakeBool(env, o.emit_ended));
    SetProp(env, obj, "hasSession", MakeBool(env, o.has_session));
    SetProp(env, obj, "hasLivekit", MakeBool(env, o.has_livekit));
    SetProp(env, obj, "terminalReason", MakeInt32(env, o.terminal_reason));
    SetProp(env, obj, "sendCancelCallId", MakeString(env, o.send_cancel_call_id.c_str()));
    SetProp(env, obj, "sendRejectCallId", MakeString(env, o.send_reject_call_id.c_str()));
    SetProp(env, obj, "sendRejectReason", MakeString(env, o.send_reject_reason.c_str()));
    SetProp(env, obj, "noticeCode", MakeString(env, o.notice_code.c_str()));

    if (o.has_session) {
        napi_value s = nullptr;
        napi_create_object(env, &s);
        SetProp(env, s, "e2eeRequired", MakeBool(env, o.session.e2ee_required));
        SetProp(env, s, "encryptionPolicyKnown", MakeBool(env, o.session.encryption_policy_known));
        SetProp(env, s, "timeoutSec", MakeInt32(env, o.session.timeout_sec));
        SetProp(env, s, "expiresAtMs", MakeInt64Number(env, o.session.expires_at_ms));
        SetProp(env, s, "callId", MakeString(env, o.session.call_id.c_str()));
        SetProp(env, s, "meetingId", MakeString(env, o.session.meeting_id.c_str()));
        SetProp(env, s, "meetingTitle", MakeString(env, o.session.meeting_title.c_str()));
        SetProp(env, s, "mode", MakeString(env, o.session.mode.c_str()));
        SetProp(env, s, "mediaType", MakeString(env, o.session.media_type.c_str()));
        SetProp(env, s, "callerUserId", MakeString(env, o.session.caller_user_id.c_str()));
        SetProp(env, s, "callerNickname", MakeString(env, o.session.caller_nickname.c_str()));
        SetProp(env, s, "calleeUserId", MakeString(env, o.session.callee_user_id.c_str()));
        SetProp(env, s, "calleeNickname", MakeString(env, o.session.callee_nickname.c_str()));
        SetProp(env, s, "state", MakeString(env, o.session.state.c_str()));
        SetProp(env, obj, "session", s);
    } else {
        SetProp(env, obj, "session", MakeNull(env));
    }

    if (o.has_livekit) {
        napi_value lk = nullptr;
        napi_create_object(env, &lk);
        SetProp(env, lk, "e2eeRequired", MakeBool(env, o.lk_e2ee_required));
        SetProp(env, lk, "url", MakeString(env, o.lk_url.c_str()));
        SetProp(env, lk, "token", MakeString(env, o.lk_token.c_str()));
        SetProp(env, lk, "meetingId", MakeString(env, o.lk_meeting_id.c_str()));
        SetProp(env, obj, "livekit", lk);
    } else {
        SetProp(env, obj, "livekit", MakeNull(env));
    }
    return obj;
}

napi_value NapiCallInviteCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kCallInvite, cohavora_call_invite_create(),
        [](void* p) { cohavora_call_invite_destroy(static_cast<cohavora_call_invite*>(p)); });
}

napi_value NapiCallInviteDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* c = static_cast<cohavora_call_invite*>(ClearHandle(env, argv[0], HandleMagic::kCallInvite))) {
            cohavora_call_invite_destroy(c);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiCallInvitePhase(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    return MakeInt32(env, c ? cohavora_call_invite_phase(c) : COHAVORA_CALL_PHASE_IDLE);
}

napi_value NapiCallInviteAuthGeneration(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    return MakeUint64Number(env, c ? cohavora_call_invite_auth_generation(c) : 0);
}

napi_value NapiCallInviteCallGeneration(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    return MakeUint64Number(env, c ? cohavora_call_invite_call_generation(c) : 0);
}

napi_value NapiCallInviteStaleEventCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    return MakeUint64Number(env, c ? cohavora_call_invite_stale_event_count(c) : 0);
}

napi_value NapiCallInviteCancelRequestedWhileStarting(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    return MakeBool(env, c && cohavora_call_invite_cancel_requested_while_starting(c) != 0);
}

napi_value NapiCallInviteComputeRingingTimeoutMs(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    ParsedSessionMeta meta{};
    int64_t now_ms = 0;
    if (argc < 2 || IsNullOrUndefined(env, argv[0]) || !GetInt64(env, argv[1], &now_ms)) {
        return MakeInt32(env, 0);
    }
    ParseCallSessionMeta(env, argv[0], meta);
    return MakeInt32(env, cohavora_call_invite_compute_ringing_timeout_ms(&meta.view, now_ms));
}

template <cohavora_business_status (*Fn)(cohavora_call_invite*, uint64_t, cohavora_call_transition_visitor_fn, void*)>
napi_value NapiCallInviteAuthGenOp(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t auth_gen = 0;
    OwnedCallTransition out{};
    if (!c || argc < 2 || !GetUint64(env, argv[1], &auth_gen)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    return CallTransitionToResult(env, Fn(c, auth_gen, &RecordCallTransition, &out), out);
}

template <cohavora_business_status (*Fn)(cohavora_call_invite*, uint64_t, uint64_t, cohavora_call_transition_visitor_fn, void*)>
napi_value NapiCallInviteDualGenOp(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0, cg = 0;
    OwnedCallTransition out{};
    if (!c || argc < 3 || !GetUint64(env, argv[1], &ag) || !GetUint64(env, argv[2], &cg)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    return CallTransitionToResult(env, Fn(c, ag, cg, &RecordCallTransition, &out), out);
}

napi_value NapiCallInviteBeginOutgoing(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0;
    std::string caller, callee;
    bool in_meeting = false;
    OwnedCallTransition out{};
    if (!c || argc < 5 || !GetUint64(env, argv[1], &ag) || !GetUtf8(env, argv[2], &caller) ||
        !GetUtf8(env, argv[3], &callee) || !GetBool(env, argv[4], &in_meeting)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    return CallTransitionToResult(
        env, cohavora_call_invite_begin_outgoing(
            c, ag, caller.c_str(), callee.c_str(), in_meeting ? 1 : 0, &RecordCallTransition, &out),
        out);
}

napi_value NapiCallInviteOnOutgoingStarted(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0, cg = 0;
    bool ok = false;
    int64_t now_ms = 0;
    std::string err;
    OwnedCallTransition out{};
    if (!c || argc < 7 || !GetUint64(env, argv[1], &ag) || !GetUint64(env, argv[2], &cg) ||
        !GetBool(env, argv[3], &ok) || !GetInt64(env, argv[5], &now_ms) ||
        !GetOptionalUtf8(env, argv[6], &err)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    ParsedSessionMeta meta{};
    const bool has_meta = !IsNullOrUndefined(env, argv[4]);
    if (has_meta) ParseCallSessionMeta(env, argv[4], meta);
    return CallTransitionToResult(
        env, cohavora_call_invite_on_outgoing_started(
            c, ag, cg, ok ? 1 : 0, has_meta ? &meta.view : nullptr, now_ms,
            err.empty() ? nullptr : err.c_str(), &RecordCallTransition, &out),
        out);
}

napi_value NapiCallInviteOnCancelOutgoingFinished(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0, cg = 0;
    bool ok = false;
    std::string err;
    OwnedCallTransition out{};
    if (!c || argc < 5 || !GetUint64(env, argv[1], &ag) || !GetUint64(env, argv[2], &cg) ||
        !GetBool(env, argv[3], &ok) || !GetOptionalUtf8(env, argv[4], &err)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    return CallTransitionToResult(
        env, cohavora_call_invite_on_cancel_outgoing_finished(
            c, ag, cg, ok ? 1 : 0, err.empty() ? nullptr : err.c_str(), &RecordCallTransition, &out),
        out);
}

napi_value NapiCallInviteOnIncomingAccepted(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0, cg = 0;
    bool ok = false;
    std::string err;
    OwnedCallTransition out{};
    if (!c || argc < 7 || !GetUint64(env, argv[1], &ag) || !GetUint64(env, argv[2], &cg) ||
        !GetBool(env, argv[3], &ok) || !GetOptionalUtf8(env, argv[6], &err)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    ParsedSessionMeta meta{};
    ParsedLiveKitMeta lk{};
    const bool has_meta = !IsNullOrUndefined(env, argv[4]);
    const bool has_lk = !IsNullOrUndefined(env, argv[5]);
    if (has_meta) ParseCallSessionMeta(env, argv[4], meta);
    if (has_lk) ParseCallLiveKitMeta(env, argv[5], lk);
    return CallTransitionToResult(
        env, cohavora_call_invite_on_incoming_accepted(
            c, ag, cg, ok ? 1 : 0, has_meta ? &meta.view : nullptr,
            has_lk ? &lk.view : nullptr, err.empty() ? nullptr : err.c_str(),
            &RecordCallTransition, &out),
        out);
}

napi_value NapiCallInviteApplyStreamEvent(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    uint64_t ag = 0;
    int32_t kind = 0;
    int64_t now_ms = 0;
    bool in_meeting = false;
    OwnedCallTransition out{};
    if (!c || argc < 7 || !GetUint64(env, argv[1], &ag) || !GetInt32(env, argv[2], &kind) ||
        !GetInt64(env, argv[5], &now_ms) || !GetBool(env, argv[6], &in_meeting)) {
        return CallTransitionToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, out);
    }
    ParsedSessionMeta meta{};
    ParsedLiveKitMeta lk{};
    const bool has_meta = !IsNullOrUndefined(env, argv[3]);
    const bool has_lk = !IsNullOrUndefined(env, argv[4]);
    if (has_meta) ParseCallSessionMeta(env, argv[3], meta);
    if (has_lk) ParseCallLiveKitMeta(env, argv[4], lk);
    return CallTransitionToResult(
        env, cohavora_call_invite_apply_stream_event(
            c, ag, kind, has_meta ? &meta.view : nullptr, has_lk ? &lk.view : nullptr,
            now_ms, in_meeting ? 1 : 0, &RecordCallTransition, &out),
        out);
}

std::string JsonStringField(const nlohmann::json& j,
                            const char* k1,
                            const char* k2 = nullptr,
                            const std::string& def_val = {}) {
    for (const char* key : {k1, k2}) {
        if (!key) continue;
        auto it = j.find(key);
        if (it != j.end() && it->is_string()) {
            return it->get<std::string>();
        }
    }
    return def_val;
}

bool JsonBoolField(const nlohmann::json& j,
                   const char* k1,
                   const char* k2 = nullptr,
                   bool def_val = false) {
    for (const char* key : {k1, k2}) {
        if (!key) continue;
        auto it = j.find(key);
        if (it != j.end()) {
            if (it->is_boolean()) return it->get<bool>();
            if (it->is_number_integer()) return it->get<int64_t>() != 0;
        }
    }
    return def_val;
}

int64_t JsonInt64Field(const nlohmann::json& j,
                       const char* k1,
                       const char* k2 = nullptr,
                       int64_t def_val = 0) {
    for (const char* key : {k1, k2}) {
        if (!key) continue;
        auto it = j.find(key);
        if (it != j.end() && it->is_number()) {
            return it->get<int64_t>();
        }
    }
    return def_val;
}

std::string SerializeCallTransitionJson(cohavora_business_status st, const OwnedCallTransition& o) {
    nlohmann::json j = {
        {"status", static_cast<int32_t>(st)},
        {"accepted", o.accepted},
        {"ignoredStale", o.ignored_stale},
        {"buffered", o.buffered},
        {"stateChanged", o.state_changed},
        {"phase", o.phase},
        {"authGeneration", o.auth_generation},
        {"callGeneration", o.call_generation},
        {"staleEventCount", o.stale_event_count},
        {"startRingtone", o.start_ringtone},
        {"stopRingtone", o.stop_ringtone},
        {"startRingback", o.start_ringback},
        {"stopRingback", o.stop_ringback},
        {"armTimeout", o.arm_timeout},
        {"disarmTimeout", o.disarm_timeout},
        {"acquireEntryReservation", o.acquire_entry_reservation},
        {"releaseEntryReservation", o.release_entry_reservation},
        {"timeoutMs", o.timeout_ms},
        {"emitIncoming", o.emit_incoming},
        {"emitSilentMissed", o.emit_silent_missed},
        {"emitAcceptedHandoff", o.emit_accepted_handoff},
        {"matchedOutgoing", o.matched_outgoing},
        {"matchedIncoming", o.matched_incoming},
        {"emitEnded", o.emit_ended},
        {"hasSession", o.has_session},
        {"hasLivekit", o.has_livekit},
        {"terminalReason", o.terminal_reason},
        {"sendCancelCallId", o.send_cancel_call_id},
        {"sendRejectCallId", o.send_reject_call_id},
        {"sendRejectReason", o.send_reject_reason},
        {"noticeCode", o.notice_code},
    };
    if (o.has_session) {
        j["session"] = {
            {"e2eeRequired", o.session.e2ee_required},
            {"encryptionPolicyKnown", o.session.encryption_policy_known},
            {"timeoutSec", o.session.timeout_sec},
            {"expiresAtMs", o.session.expires_at_ms},
            {"callId", o.session.call_id},
            {"meetingId", o.session.meeting_id},
            {"meetingTitle", o.session.meeting_title},
            {"mode", o.session.mode},
            {"mediaType", o.session.media_type},
            {"callerUserId", o.session.caller_user_id},
            {"callerNickname", o.session.caller_nickname},
            {"calleeUserId", o.session.callee_user_id},
            {"calleeNickname", o.session.callee_nickname},
            {"state", o.session.state},
        };
    } else {
        j["session"] = nullptr;
    }
    if (o.has_livekit) {
        j["livekit"] = {
            {"e2eeRequired", o.lk_e2ee_required},
            {"url", o.lk_url},
            {"token", o.lk_token},
            {"meetingId", o.lk_meeting_id},
        };
    } else {
        j["livekit"] = nullptr;
    }
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

napi_value NapiCallInviteReduceJson(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_call_invite>(env, argv[0], HandleMagic::kCallInvite) : nullptr;
    std::string event_json;
    int64_t now_ms = 0;
    if (!c || argc < 3 || !GetUtf8(env, argv[1], &event_json) || !GetInt64(env, argv[2], &now_ms)) {
        napi_value err_obj = nullptr;
        napi_create_object(env, &err_obj);
        SetProp(env, err_obj, "stateJson", MakeString(env, "{}"));
        SetProp(env, err_obj, "activeCallId", MakeString(env, ""));
        SetProp(env, err_obj, "phase", MakeString(env, "0"));
        SetProp(env, err_obj, "changed", MakeBool(env, false));
        return err_obj;
    }

    bool local_in_meeting = false;
    if (argc >= 4 && !IsNullOrUndefined(env, argv[3])) {
        GetBool(env, argv[3], &local_in_meeting);
    }

    uint64_t ag = cohavora_call_invite_auth_generation(c);
    if (ag == 0) {
        OwnedCallTransition init_tr{};
        cohavora_call_invite_set_auth_generation(c, 1, &RecordCallTransition, &init_tr);
        ag = cohavora_call_invite_auth_generation(c);
    }

    const auto j = nlohmann::json::parse(event_json, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        napi_value err_obj = nullptr;
        napi_create_object(env, &err_obj);
        SetProp(env, err_obj, "stateJson", MakeString(env, "{}"));
        SetProp(env, err_obj, "activeCallId", MakeString(env, ""));
        SetProp(env, err_obj, "phase", MakeString(env, std::to_string(cohavora_call_invite_phase(c)).c_str()));
        SetProp(env, err_obj, "changed", MakeBool(env, false));
        return err_obj;
    }

    const auto payload_it = j.find("payload");
    const nlohmann::json& body =
        (payload_it != j.end() && payload_it->is_object()) ? *payload_it : j;
    const auto session_it = body.find("session");
    const nlohmann::json& sess_j =
        (session_it != body.end() && session_it->is_object()) ? *session_it : body;

    auto str_field = [&](const char* k1,
                         const char* k2 = nullptr,
                         const std::string& def_val = {}) -> std::string {
        for (const nlohmann::json* src : {&sess_j, &body, &j}) {
            std::string val = JsonStringField(*src, k1, k2);
            if (!val.empty()) return val;
        }
        return def_val;
    };
    auto bool_field = [&](const char* k1,
                          const char* k2 = nullptr,
                          bool def_val = false) -> bool {
        for (const nlohmann::json* src : {&sess_j, &body, &j}) {
            for (const char* key : {k1, k2}) {
                if (!key) continue;
                auto it = src->find(key);
                if (it != src->end()) {
                    if (it->is_boolean()) return it->get<bool>();
                    if (it->is_number_integer()) return it->get<int64_t>() != 0;
                }
            }
        }
        return def_val;
    };
    auto int64_field = [&](const char* k1,
                           const char* k2 = nullptr,
                           int64_t def_val = 0) -> int64_t {
        for (const nlohmann::json* src : {&sess_j, &body, &j}) {
            for (const char* key : {k1, k2}) {
                if (!key) continue;
                auto it = src->find(key);
                if (it != src->end() && it->is_number()) {
                    return it->get<int64_t>();
                }
            }
        }
        return def_val;
    };
    auto ascii_lower = [](std::string s) -> std::string {
        for (char& ch : s) {
            if (ch >= 'A' && ch <= 'Z') {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        return s;
    };

    if (j.contains("localInMeeting") || body.contains("localInMeeting")) {
        local_in_meeting = bool_field("localInMeeting", nullptr, local_in_meeting);
    }
    const int64_t ag_override = JsonInt64Field(j, "authGeneration", "authGen", 0);
    if (ag_override > 0) {
        ag = static_cast<uint64_t>(ag_override);
    }

    std::string type_str = JsonStringField(j, "type", "event");
    if (type_str.empty()) {
        type_str = JsonStringField(j, "kind");
    }
    if (type_str.empty()) {
        type_str = JsonStringField(body, "type", "event");
    }
    if (type_str.empty()) {
        type_str = JsonStringField(body, "kind");
    }

    const std::string call_id = str_field("callID", "callId");
    ParsedSessionMeta meta{};
    meta.storage.e2ee_required = bool_field("e2eeRequired");
    meta.storage.encryption_policy_known = bool_field("encryptionPolicyKnown");
    meta.storage.timeout_sec = static_cast<int32_t>(int64_field("timeoutSec", "timeoutSeconds", 45));
    meta.storage.expires_at_ms = int64_field("expiresAtMs", nullptr, now_ms + 45000);
    meta.storage.call_id = call_id;
    meta.storage.meeting_id = str_field("meetingID", "meetingId", call_id);
    meta.storage.meeting_title = str_field("meetingTitle", "title");
    meta.storage.mode = str_field("mode", nullptr, "1v1");
    meta.storage.media_type = str_field("mediaType", "callType", "video");
    meta.storage.caller_user_id = str_field("callerUserID", "callerUserId");
    meta.storage.caller_nickname = str_field("callerNickname", nullptr, meta.storage.caller_user_id);
    meta.storage.callee_user_id = str_field("calleeUserID", "calleeUserId");
    meta.storage.callee_nickname = str_field("calleeNickname", nullptr, meta.storage.callee_user_id);
    meta.storage.state = str_field("state");
    meta.view.struct_size = sizeof(meta.view);
    meta.view.e2ee_required = meta.storage.e2ee_required ? 1 : 0;
    meta.view.encryption_policy_known = meta.storage.encryption_policy_known ? 1 : 0;
    meta.view.timeout_sec = meta.storage.timeout_sec;
    meta.view.expires_at_ms = meta.storage.expires_at_ms;
    meta.view.call_id = meta.storage.call_id.c_str();
    meta.view.meeting_id = meta.storage.meeting_id.c_str();
    meta.view.meeting_title = meta.storage.meeting_title.c_str();
    meta.view.mode = meta.storage.mode.c_str();
    meta.view.media_type = meta.storage.media_type.c_str();
    meta.view.caller_user_id = meta.storage.caller_user_id.c_str();
    meta.view.caller_nickname = meta.storage.caller_nickname.c_str();
    meta.view.callee_user_id = meta.storage.callee_user_id.c_str();
    meta.view.callee_nickname = meta.storage.callee_nickname.c_str();
    meta.view.state = meta.storage.state.c_str();

    ParsedLiveKitMeta lk{};
    bool has_lk = false;
    const nlohmann::json* lk_obj = nullptr;
    for (const nlohmann::json* src : {&body, &j, &sess_j}) {
        for (const char* lk_key : {"liveKit", "livekit"}) {
            auto it = src->find(lk_key);
            if (it != src->end() && it->is_object()) {
                lk_obj = &(*it);
                break;
            }
        }
        if (lk_obj) break;
    }
    if (lk_obj) {
        has_lk = true;
        lk.url = JsonStringField(*lk_obj, "url");
        lk.token = JsonStringField(*lk_obj, "token");
        lk.meeting_id = JsonStringField(*lk_obj, "meetingId", "meetingID", meta.storage.meeting_id);
        lk.view.struct_size = sizeof(lk.view);
        lk.view.e2ee_required = JsonBoolField(*lk_obj, "e2eeRequired") ? 1 : 0;
        lk.view.url = lk.url.c_str();
        lk.view.token = lk.token.c_str();
        lk.view.meeting_id = lk.meeting_id.c_str();
    }

    const int32_t cur_phase = cohavora_call_invite_phase(c);
    OwnedCallTransition out{};
    cohavora_business_status st = COHAVORA_BIZ_STATUS_OK;

    if (type_str == "call.begin_outgoing" || type_str == "begin_outgoing") {
        st = cohavora_call_invite_begin_outgoing(
            c, ag, meta.storage.caller_user_id.c_str(), meta.storage.callee_user_id.c_str(),
            local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
    } else if (type_str == "call.outgoing_started" || type_str == "outgoing_started") {
        const bool ok = JsonBoolField(j, "ok", nullptr, true);
        uint64_t cg = static_cast<uint64_t>(JsonInt64Field(j, "callGeneration", "callGen", 0));
        if (cg == 0) {
            cg = cohavora_call_invite_call_generation(c);
        }
        const std::string err_code = JsonStringField(j, "errorCode", "error");
        st = cohavora_call_invite_on_outgoing_started(
            c, ag, cg, ok ? 1 : 0, !call_id.empty() ? &meta.view : nullptr,
            now_ms, err_code.empty() ? nullptr : err_code.c_str(), &RecordCallTransition, &out);
    } else if (type_str == "call.outgoing" || type_str == "outgoing") {
        st = cohavora_call_invite_begin_outgoing(
            c, ag, meta.storage.caller_user_id.c_str(), meta.storage.callee_user_id.c_str(),
            local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
        if (st == COHAVORA_BIZ_STATUS_OK && out.accepted && !call_id.empty()) {
            const uint64_t cg = out.call_generation > 0
                ? out.call_generation
                : cohavora_call_invite_call_generation(c);
            st = cohavora_call_invite_on_outgoing_started(
                c, ag, cg, 1, &meta.view, now_ms, nullptr, &RecordCallTransition, &out);
        }
    } else if (type_str == "call.begin_accept_incoming" || type_str == "begin_accept_incoming") {
        st = cohavora_call_invite_begin_accept_incoming(c, ag, &RecordCallTransition, &out);
    } else if (type_str == "call.incoming_accepted" || type_str == "incoming_accepted") {
        const bool ok = JsonBoolField(j, "ok", nullptr, true);
        uint64_t cg = static_cast<uint64_t>(JsonInt64Field(j, "callGeneration", "callGen", 0));
        if (cg == 0) {
            cg = cohavora_call_invite_call_generation(c);
        }
        const std::string err_code = JsonStringField(j, "errorCode", "error");
        st = cohavora_call_invite_on_incoming_accepted(
            c, ag, cg, ok ? 1 : 0, &meta.view, has_lk ? &lk.view : nullptr,
            err_code.empty() ? nullptr : err_code.c_str(), &RecordCallTransition, &out);
    } else if (type_str == "call.accept_incoming" || type_str == "accept_incoming") {
        st = cohavora_call_invite_begin_accept_incoming(c, ag, &RecordCallTransition, &out);
        if (st == COHAVORA_BIZ_STATUS_OK && out.accepted && has_lk) {
            const uint64_t cg = out.call_generation > 0
                ? out.call_generation
                : cohavora_call_invite_call_generation(c);
            st = cohavora_call_invite_on_incoming_accepted(
                c, ag, cg, 1, &meta.view, &lk.view, nullptr, &RecordCallTransition, &out);
        }
    } else if (type_str == "call.reject_incoming" || type_str == "reject_incoming") {
        st = cohavora_call_invite_reject_incoming(c, ag, &RecordCallTransition, &out);
    } else if (type_str == "call.complete_handoff" || type_str == "complete_handoff" ||
               type_str == "call.handoff_complete") {
        uint64_t cg = static_cast<uint64_t>(JsonInt64Field(j, "callGeneration", "callGen", 0));
        if (cg == 0) {
            cg = cohavora_call_invite_call_generation(c);
        }
        st = cohavora_call_invite_complete_meeting_handoff(c, ag, cg, &RecordCallTransition, &out);
    } else if (type_str == "call.reset" || type_str == "reset" ||
               type_str == "call.ended" || type_str == "ended") {
        if (cur_phase == COHAVORA_CALL_PHASE_HANDING_OFF) {
            st = cohavora_call_invite_complete_meeting_handoff(
                c, ag, cohavora_call_invite_call_generation(c), &RecordCallTransition, &out);
        } else if (cur_phase != COHAVORA_CALL_PHASE_IDLE) {
            st = cohavora_call_invite_set_auth_generation(c, ag, &RecordCallTransition, &out);
        } else {
            out.accepted = true;
            out.phase = COHAVORA_CALL_PHASE_IDLE;
            out.auth_generation = ag;
            out.call_generation = cohavora_call_invite_call_generation(c);
            out.stale_event_count = cohavora_call_invite_stale_event_count(c);
        }
    } else if (type_str == "call.cancel_outgoing" || type_str == "cancel_outgoing") {
        st = cohavora_call_invite_begin_cancel_outgoing(c, ag, &RecordCallTransition, &out);
        if (st == COHAVORA_BIZ_STATUS_OK && out.phase == COHAVORA_CALL_PHASE_CANCELLING) {
            const uint64_t cg = cohavora_call_invite_call_generation(c);
            st = cohavora_call_invite_on_cancel_outgoing_finished(
                c, ag, cg, 1, nullptr, &RecordCallTransition, &out);
        }
    } else if (type_str == "call.accepted" || type_str == "accepted") {
        st = cohavora_call_invite_apply_stream_event(
            c, ag, COHAVORA_CALL_EVENT_ACCEPTED, &meta.view, has_lk ? &lk.view : nullptr,
            now_ms, local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
    } else if (type_str == "call.rejected" || type_str == "rejected") {
        if (cur_phase == COHAVORA_CALL_PHASE_INCOMING_RINGING &&
            meta.storage.state.empty() && meta.storage.caller_user_id.empty()) {
            st = cohavora_call_invite_reject_incoming(c, ag, &RecordCallTransition, &out);
        } else {
            st = cohavora_call_invite_apply_stream_event(
                c, ag, COHAVORA_CALL_EVENT_REJECTED, &meta.view, has_lk ? &lk.view : nullptr,
                now_ms, local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
        }
    } else if (type_str == "call.cancelled" || type_str == "call.canceled" ||
               type_str == "cancelled" || type_str == "canceled") {
        if ((cur_phase == COHAVORA_CALL_PHASE_OUTGOING_RINGING ||
             cur_phase == COHAVORA_CALL_PHASE_OUTGOING_STARTING) &&
            meta.storage.state.empty()) {
            st = cohavora_call_invite_begin_cancel_outgoing(c, ag, &RecordCallTransition, &out);
            if (st == COHAVORA_BIZ_STATUS_OK && out.phase == COHAVORA_CALL_PHASE_CANCELLING) {
                const uint64_t cg = cohavora_call_invite_call_generation(c);
                st = cohavora_call_invite_on_cancel_outgoing_finished(
                    c, ag, cg, 1, nullptr, &RecordCallTransition, &out);
            }
        } else {
            st = cohavora_call_invite_apply_stream_event(
                c, ag, COHAVORA_CALL_EVENT_CANCELLED, &meta.view, has_lk ? &lk.view : nullptr,
                now_ms, local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
        }
    } else if (type_str == "call.timeout" || type_str == "timeout") {
        if (cur_phase == COHAVORA_CALL_PHASE_OUTGOING_RINGING && meta.storage.state.empty()) {
            st = cohavora_call_invite_on_outgoing_timeout(
                c, ag, cohavora_call_invite_call_generation(c), &RecordCallTransition, &out);
        } else if (cur_phase == COHAVORA_CALL_PHASE_INCOMING_RINGING && meta.storage.state.empty()) {
            st = cohavora_call_invite_on_incoming_timeout(
                c, ag, cohavora_call_invite_call_generation(c), &RecordCallTransition, &out);
        } else {
            st = cohavora_call_invite_apply_stream_event(
                c, ag, COHAVORA_CALL_EVENT_TIMEOUT, &meta.view, has_lk ? &lk.view : nullptr,
                now_ms, local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
        }
    } else {
        int32_t kind = COHAVORA_CALL_EVENT_INCOMING;
        if (j.contains("kind") && j["kind"].is_number_integer()) {
            kind = j["kind"].get<int32_t>();
        } else {
            const std::string st_lower = ascii_lower(meta.storage.state);
            if (st_lower == "rejected" || st_lower == "busy") {
                kind = COHAVORA_CALL_EVENT_REJECTED;
            } else if (st_lower == "cancelled" || st_lower == "canceled") {
                kind = COHAVORA_CALL_EVENT_CANCELLED;
            } else if (st_lower == "timeout") {
                kind = COHAVORA_CALL_EVENT_TIMEOUT;
            } else if (st_lower == "accepted") {
                kind = COHAVORA_CALL_EVENT_ACCEPTED;
            }
        }
        if (kind == COHAVORA_CALL_EVENT_INCOMING && meta.storage.state.empty()) {
            meta.storage.state = "ringing";
            meta.view.state = meta.storage.state.c_str();
        }
        st = cohavora_call_invite_apply_stream_event(
            c, ag, kind, &meta.view, has_lk ? &lk.view : nullptr,
            now_ms, local_in_meeting ? 1 : 0, &RecordCallTransition, &out);
    }

    const std::string active_call_id =
        (out.phase != COHAVORA_CALL_PHASE_IDLE && out.has_session) ? out.session.call_id : "";
    napi_value res = nullptr;
    napi_create_object(env, &res);
    SetProp(env, res, "stateJson", MakeString(env, SerializeCallTransitionJson(st, out).c_str()));
    SetProp(env, res, "activeCallId", MakeString(env, active_call_id.c_str()));
    SetProp(env, res, "phase", MakeString(env, std::to_string(out.phase).c_str()));
    SetProp(env, res, "changed", MakeBool(env, out.state_changed));
    return res;
}

// Meeting Catalog Coordinator
napi_value NapiCatalogNormalizeMeetingId(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw;
    if (argc >= 1) GetOptionalUtf8(env, argv[0], &raw);
    char buf[256]{};
    size_t len = 0;
    cohavora_catalog_normalize_meeting_id(raw.c_str(), buf, sizeof(buf), &len);
    return MakeStringView(env, std::string_view(buf, len));
}

napi_value NapiCatalogMatchesActiveMeeting(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string s[6];
    for (size_t i = 0; i < 6; ++i) {
        if (argc > i) GetOptionalUtf8(env, argv[i], &s[i]);
    }
    return MakeBool(env, cohavora_catalog_matches_active_meeting(
        s[0].c_str(), s[1].c_str(), s[2].c_str(),
        s[3].c_str(), s[4].c_str(), s[5].c_str()) != 0);
}

napi_value NapiCatalogCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kCatalog, cohavora_catalog_create(),
        [](void* p) { cohavora_catalog_destroy(static_cast<cohavora_catalog*>(p)); });
}

napi_value NapiCatalogDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* c = static_cast<cohavora_catalog*>(ClearHandle(env, argv[0], HandleMagic::kCatalog))) {
            cohavora_catalog_destroy(c);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiCatalogResetForAuthGeneration(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0;
    if (c && argc >= 2 && GetUint64(env, argv[1], &ag)) cohavora_catalog_reset_for_auth_generation(c, ag);
    return MakeUndefined(env);
}

template <uint64_t (*Fn)(const cohavora_catalog*)>
napi_value NapiCatalogU64Query(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    return MakeUint64Number(env, c ? Fn(c) : 0);
}

napi_value NapiCatalogInFlightWriteCount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    return MakeUint64Number(env, c ? cohavora_catalog_in_flight_write_count(c) : 0);
}

napi_value NapiCatalogUpcomingRefreshPending(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    return MakeBool(env, c && cohavora_catalog_upcoming_refresh_pending(c) != 0);
}

napi_value CatalogBeginResultToObj(napi_env env, cohavora_business_status st,
                                   const cohavora_catalog_refresh_begin_result& r) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted != 0));
    SetProp(env, obj, "ignoredStale", MakeBool(env, r.ignored_stale != 0));
    SetProp(env, obj, "generation", MakeUint64Number(env, r.generation));
    return obj;
}

napi_value CatalogCompleteResultToObj(napi_env env, cohavora_business_status st,
                                      const cohavora_catalog_refresh_complete_result& r) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted != 0));
    SetProp(env, obj, "commitSnapshot", MakeBool(env, r.commit_snapshot != 0));
    SetProp(env, obj, "deferredDueToWrite", MakeBool(env, r.deferred_due_to_write != 0));
    SetProp(env, obj, "ignoredStale", MakeBool(env, r.ignored_stale != 0));
    SetProp(env, obj, "clearLoading", MakeBool(env, r.clear_loading != 0));
    SetProp(env, obj, "pendingRefresh", MakeBool(env, r.pending_refresh != 0));
    return obj;
}

template <cohavora_business_status (*Fn)(cohavora_catalog*, uint64_t, cohavora_catalog_refresh_begin_result*)>
napi_value NapiCatalogBeginListOp(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0;
    cohavora_catalog_refresh_begin_result r{};
    r.struct_size = sizeof(r);
    if (!c || argc < 2 || !GetUint64(env, argv[1], &ag)) {
        return CatalogBeginResultToObj(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, r);
    }
    return CatalogBeginResultToObj(env, Fn(c, ag, &r), r);
}

template <cohavora_business_status (*Fn)(cohavora_catalog*, uint64_t, uint64_t, uint8_t, cohavora_catalog_refresh_complete_result*)>
napi_value NapiCatalogCompleteListOp(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0, lg = 0;
    bool ok = false;
    cohavora_catalog_refresh_complete_result r{};
    r.struct_size = sizeof(r);
    if (!c || argc < 4 || !GetUint64(env, argv[1], &ag) || !GetUint64(env, argv[2], &lg) ||
        !GetBool(env, argv[3], &ok)) {
        return CatalogCompleteResultToObj(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, r);
    }
    return CatalogCompleteResultToObj(env, Fn(c, ag, lg, ok ? 1 : 0, &r), r);
}

napi_value NapiCatalogBeginDetailRefresh(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0;
    std::string mid;
    cohavora_catalog_refresh_begin_result r{};
    r.struct_size = sizeof(r);
    if (!c || argc < 3 || !GetUint64(env, argv[1], &ag) || !GetUtf8(env, argv[2], &mid)) {
        return CatalogBeginResultToObj(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, r);
    }
    return CatalogBeginResultToObj(env, cohavora_catalog_begin_detail_refresh(c, ag, mid.c_str(), &r), r);
}

napi_value NapiCatalogCompleteDetailRefresh(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0, dg = 0;
    std::string mid;
    bool ok = false;
    cohavora_catalog_refresh_complete_result r{};
    r.struct_size = sizeof(r);
    if (!c || argc < 5 || !GetUint64(env, argv[1], &ag) || !GetUtf8(env, argv[2], &mid) ||
        !GetUint64(env, argv[3], &dg) || !GetBool(env, argv[4], &ok)) {
        return CatalogCompleteResultToObj(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, r);
    }
    return CatalogCompleteResultToObj(
        env, cohavora_catalog_complete_detail_refresh(c, ag, mid.c_str(), dg, ok ? 1 : 0, &r), r);
}

napi_value NapiCatalogBeginWrite(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0;
    cohavora_catalog_write_begin_result r{};
    r.struct_size = sizeof(r);
    const auto st = (c && argc >= 2 && GetUint64(env, argv[1], &ag))
        ? cohavora_catalog_begin_write(c, ag, &r)
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted != 0));
    SetProp(env, obj, "ignoredStale", MakeBool(env, r.ignored_stale != 0));
    SetProp(env, obj, "writeId", MakeUint64Number(env, r.write_id));
    return obj;
}

napi_value NapiCatalogCompleteWrite(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0, wid = 0;
    bool ok = false, also_hist = false;
    cohavora_catalog_write_complete_result r{};
    r.struct_size = sizeof(r);
    const auto st = (c && argc >= 5 && GetUint64(env, argv[1], &ag) &&
                     GetUint64(env, argv[2], &wid) && GetBool(env, argv[3], &ok) &&
                     GetBool(env, argv[4], &also_hist))
        ? cohavora_catalog_complete_write(c, ag, wid, ok ? 1 : 0, also_hist ? 1 : 0, &r)
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted != 0));
    SetProp(env, obj, "ignoredStale", MakeBool(env, r.ignored_stale != 0));
    SetProp(env, obj, "shouldRefreshUpcoming", MakeBool(env, r.should_refresh_upcoming != 0));
    SetProp(env, obj, "shouldRefreshHistory", MakeBool(env, r.should_refresh_history != 0));
    return obj;
}

napi_value NapiCatalogSetActiveMeeting(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    uint64_t ag = 0;
    std::string mid, code;
    if (!c || argc < 4 || !GetUint64(env, argv[1], &ag) ||
        !GetOptionalUtf8(env, argv[2], &mid) || !GetOptionalUtf8(env, argv[3], &code)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_catalog_set_active_meeting(c, ag, mid.c_str(), code.c_str()) != 0);
}

napi_value NapiCatalogGetActiveMeeting(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* c = argc >= 1 ? UnwrapHandle<cohavora_catalog>(env, argv[0], HandleMagic::kCatalog) : nullptr;
    char id_buf[256]{};
    char code_buf[256]{};
    const auto st = c
        ? cohavora_catalog_get_active_meeting(c, id_buf, sizeof(id_buf), code_buf, sizeof(code_buf))
        : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "meetingId", MakeString(env, id_buf));
    SetProp(env, obj, "meetingCode", MakeString(env, code_buf));
    return obj;
}

// Presence Watch Coordinator
struct PresencePlan {
    bool should_send = false;
    std::vector<std::string> fixed_ids;
    std::vector<std::string> viewport_ids;
};

void RecordPresencePlan(uint8_t should_send, const char* const* fixed_ids, size_t fixed_count,
                        const char* const* vp_ids, size_t vp_count, void* ud) {
    if (!ud) return;
    auto* out = static_cast<PresencePlan*>(ud);
    out->should_send = should_send != 0;
    for (size_t i = 0; i < fixed_count; ++i) {
        out->fixed_ids.emplace_back(fixed_ids[i] ? fixed_ids[i] : "");
    }
    for (size_t i = 0; i < vp_count; ++i) {
        out->viewport_ids.emplace_back(vp_ids[i] ? vp_ids[i] : "");
    }
}

napi_value PresencePlanToResult(napi_env env, cohavora_business_status st, const PresencePlan& p) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "shouldSend", MakeBool(env, p.should_send));
    napi_value f_arr = nullptr, v_arr = nullptr;
    napi_create_array_with_length(env, p.fixed_ids.size(), &f_arr);
    for (size_t i = 0; i < p.fixed_ids.size(); ++i) {
        napi_set_element(env, f_arr, static_cast<uint32_t>(i), MakeString(env, p.fixed_ids[i].c_str()));
    }
    napi_create_array_with_length(env, p.viewport_ids.size(), &v_arr);
    for (size_t i = 0; i < p.viewport_ids.size(); ++i) {
        napi_set_element(env, v_arr, static_cast<uint32_t>(i), MakeString(env, p.viewport_ids[i].c_str()));
    }
    SetProp(env, obj, "fixedIds", f_arr);
    SetProp(env, obj, "viewportIds", v_arr);
    return obj;
}

napi_value NapiPresenceCreate(napi_env env, napi_callback_info) {
    return WrapHandle(
        env, HandleMagic::kPresence, cohavora_presence_create(),
        [](void* p) { cohavora_presence_destroy(static_cast<cohavora_presence*>(p)); });
}

napi_value NapiPresenceDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* p = static_cast<cohavora_presence*>(ClearHandle(env, argv[0], HandleMagic::kPresence))) {
            cohavora_presence_destroy(p);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiPresenceReset(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    if (p && argc >= 2 && GetUint64(env, argv[1], &ag)) cohavora_presence_reset(p, ag);
    return MakeUndefined(env);
}

napi_value NapiPresenceAuthGeneration(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    return MakeUint64Number(env, p ? cohavora_presence_auth_generation(p) : 0);
}

napi_value NapiPresenceSetFixedIds(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    std::vector<std::string> ids;
    bool conn = false;
    PresencePlan plan{};
    if (!p || argc < 4 || !GetUint64(env, argv[1], &ag) || !GetStringArray(env, argv[2], &ids) ||
        !GetBool(env, argv[3], &conn)) {
        return PresencePlanToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, plan);
    }
    auto ptrs = ToCStrPtrs(ids);
    const auto st = cohavora_presence_set_fixed_ids(
        p, ag, ptrs.data(), ptrs.size(), conn ? 1 : 0, &RecordPresencePlan, &plan);
    return PresencePlanToResult(env, st, plan);
}

napi_value NapiPresenceSetViewportIds(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    int32_t src = 0;
    std::vector<std::string> ids;
    int64_t now_ms = 0;
    if (!p || argc < 5 || !GetUint64(env, argv[1], &ag) || !GetInt32(env, argv[2], &src) ||
        !GetStringArray(env, argv[3], &ids) || !GetInt64(env, argv[4], &now_ms)) {
        return MakeInt64Number(env, -1);
    }
    auto ptrs = ToCStrPtrs(ids);
    return MakeInt64Number(env, cohavora_presence_set_viewport_ids(
        p, ag, src, ptrs.data(), ptrs.size(), now_ms));
}

napi_value NapiPresenceClearViewportSource(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    int32_t src = 0;
    int64_t now_ms = 0;
    if (!p || argc < 4 || !GetUint64(env, argv[1], &ag) || !GetInt32(env, argv[2], &src) ||
        !GetInt64(env, argv[3], &now_ms)) {
        return MakeInt64Number(env, -1);
    }
    return MakeInt64Number(env, cohavora_presence_clear_viewport_source(p, ag, src, now_ms));
}

napi_value NapiPresenceNextDueDelayMs(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    int64_t now_ms = 0;
    if (!p || argc < 2 || !GetInt64(env, argv[1], &now_ms)) return MakeInt64Number(env, -1);
    return MakeInt64Number(env, cohavora_presence_next_due_delay_ms(p, now_ms));
}

napi_value NapiPresenceFlushIfDue(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    int64_t now_ms = 0;
    bool conn = false, force = false;
    PresencePlan plan{};
    if (!p || argc < 5 || !GetUint64(env, argv[1], &ag) || !GetInt64(env, argv[2], &now_ms) ||
        !GetBool(env, argv[3], &conn) || !GetBool(env, argv[4], &force)) {
        return PresencePlanToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, plan);
    }
    const auto st = cohavora_presence_flush_if_due(
        p, ag, now_ms, conn ? 1 : 0, force ? 1 : 0, &RecordPresencePlan, &plan);
    return PresencePlanToResult(env, st, plan);
}

napi_value NapiPresenceOnStreamConnected(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    PresencePlan plan{};
    if (!p || argc < 2 || !GetUint64(env, argv[1], &ag)) {
        return PresencePlanToResult(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, plan);
    }
    const auto st = cohavora_presence_on_stream_connected(p, ag, &RecordPresencePlan, &plan);
    return PresencePlanToResult(env, st, plan);
}

napi_value NapiPresenceOnStreamDisconnected(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* p = argc >= 1 ? UnwrapHandle<cohavora_presence>(env, argv[0], HandleMagic::kPresence) : nullptr;
    uint64_t ag = 0;
    if (p && argc >= 2 && GetUint64(env, argv[1], &ag)) cohavora_presence_on_stream_disconnected(p, ag);
    return MakeUndefined(env);
}

// =========================================================================
// 7. Account Scope, Auth Request Policy & Event Retry Policy
// =========================================================================
napi_value NapiAccountServiceScope(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string endpoint, account;
    if (argc < 2 || !GetOptionalUtf8(env, argv[0], &endpoint) ||
        !GetOptionalUtf8(env, argv[1], &account)) {
        return MakeString(env, "");
    }
    char buf[512]{};
    size_t out_len = 0;
    if (cohavora_account_service_scope(endpoint.c_str(), account.c_str(),
                                       buf, sizeof(buf), &out_len) != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    return MakeStringView(env, std::string_view(buf, out_len));
}

napi_value NapiAccountEvaluateSavedSession(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool bm = false, ht = false, au = false, ala = false;
    if (argc < 4 || !GetBool(env, argv[0], &bm) || !GetBool(env, argv[1], &ht) ||
        !GetBool(env, argv[2], &au) || !GetBool(env, argv[3], &ala)) {
        return MakeInt32(env, COHAVORA_SAVED_SESSION_INVALID);
    }
    return MakeInt32(env, cohavora_account_evaluate_saved_session(
        bm ? 1 : 0, ht ? 1 : 0, au ? 1 : 0, ala ? 1 : 0));
}

napi_value NapiAuthClassifyCredentialRejection(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t code = 0;
    if (argc < 1 || !GetInt32(env, argv[0], &code)) {
        return MakeInt32(env, COHAVORA_CRED_REJECTION_NONE);
    }
    return MakeInt32(env, cohavora_auth_classify_credential_rejection(code));
}

napi_value NapiAuthCanRetryWithoutResponse(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string path;
    if (argc < 1 || !GetUtf8(env, argv[0], &path)) return MakeBool(env, false);
    return MakeBool(env, cohavora_auth_can_retry_without_response(path.c_str()) != 0);
}

napi_value NapiAuthClassifyRejectionV2(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t http_status = 0;
    int32_t business_code = 0;
    std::string reason;
    if (argc >= 1) GetInt32(env, argv[0], &http_status);
    if (argc >= 2) GetInt32(env, argv[1], &business_code);
    if (argc >= 3) GetUtf8(env, argv[2], &reason);
    return MakeInt32(env, cohavora_auth_classify_rejection_v2(
        http_status, business_code, reason.empty() ? nullptr : reason.c_str()));
}

napi_value NapiAuthCanReplayAfterRefresh(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string path;
    if (argc < 1 || !GetUtf8(env, argv[0], &path)) return MakeBool(env, false);
    return MakeBool(env, cohavora_auth_can_replay_after_refresh(path.c_str()) != 0);
}

napi_value NapiAuthNextProactiveRefreshDelayMs(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int64_t client_now_ms = 0, clock_offset_ms = 0, issued_at_ms = 0, expires_at_ms = 0;
    int32_t jitter_permille = 0;
    if (argc < 5 ||
        !GetInt64(env, argv[0], &client_now_ms) ||
        !GetInt64(env, argv[1], &clock_offset_ms) ||
        !GetInt64(env, argv[2], &issued_at_ms) ||
        !GetInt64(env, argv[3], &expires_at_ms) ||
        !GetInt32(env, argv[4], &jitter_permille)) {
        return MakeInt64Number(env, 60000);
    }
    return MakeInt64Number(env, cohavora_auth_next_proactive_refresh_delay_ms(
        client_now_ms, clock_offset_ms, issued_at_ms, expires_at_ms, jitter_permille));
}

napi_value NapiAuthDecideRecoveryAction(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t rejection_v2 = 0;
    bool refresh_failed = false;
    bool has_rt = false;
    if (argc < 3 || !GetInt32(env, argv[0], &rejection_v2) ||
        !GetBool(env, argv[1], &refresh_failed) ||
        !GetBool(env, argv[2], &has_rt)) {
        return MakeInt32(env, COHAVORA_RECOVERY_KEEP_SESSION_BACKOFF);
    }
    return MakeInt32(env, cohavora_auth_decide_recovery_action(
        rejection_v2, refresh_failed ? 1u : 0u, has_rt ? 1u : 0u));
}

napi_value NapiEventsRetryDelayMs(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int64_t init_ms = 0, max_ms = 0;
    int32_t attempt = 0, jitter = 0;
    if (argc < 4 || !GetInt64(env, argv[0], &init_ms) || !GetInt64(env, argv[1], &max_ms) ||
        !GetInt32(env, argv[2], &attempt) || !GetInt32(env, argv[3], &jitter)) {
        return MakeInt64Number(env, 0);
    }
    return MakeInt64Number(env, cohavora_events_retry_delay_ms(init_ms, max_ms, attempt, jitter));
}

napi_value MakeBiometricLogoutEffectObject(
    napi_env env,
    const cohavora_biometric_logout_effect& eff) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "shouldRevokeServerToken", MakeBool(env, eff.should_revoke_server_token != 0));
    SetProp(env, obj, "shouldClearSavedCredentials", MakeBool(env, eff.should_clear_saved_credentials != 0));
    SetProp(env, obj, "shouldClearBiometricBinding", MakeBool(env, eff.should_clear_biometric_binding != 0));
    SetProp(env, obj, "shouldSetLockedByUser", MakeBool(env, eff.should_set_locked_by_user != 0));
    SetProp(env, obj, "shouldStopEventStream", MakeBool(env, eff.should_stop_event_stream != 0));
    SetProp(env, obj, "shouldUnbindPushToken", MakeBool(env, eff.should_unbind_push_token != 0));
    return obj;
}

napi_value NapiBiometricPolicyEvaluate(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_biometric_policy_input in{};
    in.struct_size = sizeof(in);
    if (argc >= 1 && !IsNullOrUndefined(env, argv[0])) {
        in.has_saved_token = GetPropBool(env, argv[0], "hasSavedToken", false) ? 1u : 0u;
        in.biometric_protected = GetPropBool(env, argv[0], "biometricProtected", false) ? 1u : 0u;
        in.device_biometric_ready = GetPropBool(env, argv[0], "deviceBiometricReady", false) ? 1u : 0u;
        in.locked_by_user = GetPropBool(env, argv[0], "lockedByUser", false) ? 1u : 0u;
        in.exited_from_error = GetPropBool(env, argv[0], "exitedFromError", false) ? 1u : 0u;
        in.remember_account = GetPropBool(env, argv[0], "rememberAccount", false) ? 1u : 0u;
        in.enroll_prompt_dismissed = GetPropBool(env, argv[0], "enrollPromptDismissed", false) ? 1u : 0u;
        in.is_guest = GetPropBool(env, argv[0], "isGuest", false) ? 1u : 0u;
        in.is_cold_start = GetPropBool(env, argv[0], "isColdStart", false) ? 1u : 0u;
        in.biometric_prompt_active = GetPropBool(env, argv[0], "biometricPromptActive", false) ? 1u : 0u;
    }
    cohavora_biometric_policy_decision dec{};
    dec.struct_size = sizeof(dec);
    (void)cohavora_biometric_policy_evaluate(&in, &dec);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "loginMode", MakeInt32(env, dec.login_mode));
    SetProp(env, obj, "logoutMode", MakeInt32(env, dec.logout_mode));
    SetProp(env, obj, "shouldAutoPromptBiometric", MakeBool(env, dec.should_auto_prompt_biometric != 0));
    SetProp(env, obj, "shouldInvalidateBiometricBinding", MakeBool(env, dec.should_invalidate_biometric_binding != 0));
    SetProp(env, obj, "shouldShowEnrollPrompt", MakeBool(env, dec.should_show_enroll_prompt != 0));
    SetProp(env, obj, "showPasswordFormAndBiometricCardOnly", MakeBool(env, dec.show_password_form_and_biometric_card_only != 0));
    SetProp(env, obj, "shouldHideUnprotectedResume", MakeBool(env, dec.should_hide_unprotected_resume != 0));
    return obj;
}

napi_value NapiBiometricPolicyOnLogoutChoice(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool biometric_protected = false;
    int32_t choice = COHAVORA_BIO_CHOICE_WIPE_AND_REVOKE;
    if (argc >= 1) GetBool(env, argv[0], &biometric_protected);
    if (argc >= 2) GetInt32(env, argv[1], &choice);
    cohavora_biometric_logout_effect eff{};
    eff.struct_size = sizeof(eff);
    (void)cohavora_biometric_policy_on_logout_choice(
        biometric_protected ? 1u : 0u,
        choice,
        &eff);
    return MakeBiometricLogoutEffectObject(env, eff);
}

napi_value NapiBiometricPolicyOnServerRejection(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t rejection_v2 = COHAVORA_CRED_V2_NONE;
    if (argc >= 1) GetInt32(env, argv[0], &rejection_v2);
    cohavora_biometric_logout_effect eff{};
    eff.struct_size = sizeof(eff);
    (void)cohavora_biometric_policy_on_server_rejection(rejection_v2, &eff);
    return MakeBiometricLogoutEffectObject(env, eff);
}

// =========================================================================
// 8. Prejoin Device Check, Meeting Minutes Policy & Ed25519 Verification
// =========================================================================
napi_value NapiPrejoinEvaluateDeviceCheck(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t obs = 0;
    int64_t age_ms = 0;
    bool same = false, avail = false;
    if (argc < 4 || !GetInt32(env, argv[0], &obs) || !GetInt64(env, argv[1], &age_ms) ||
        !GetBool(env, argv[2], &same) || !GetBool(env, argv[3], &avail)) {
        return MakeInt32(env, COHAVORA_DEVICE_CHECK_UNCHECKED);
    }
    return MakeInt32(env, cohavora_prejoin_evaluate_device_check(
        obs, age_ms, same ? 1 : 0, avail ? 1 : 0));
}

napi_value NapiPrejoinDeviceCheckStatusName(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t s = 0;
    if (argc >= 1) GetInt32(env, argv[0], &s);
    return MakeString(env, cohavora_prejoin_device_check_status_name(s));
}

napi_value NapiMinutesExtract(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool is_arr = false;
    if (argc < 3 || napi_is_array(env, argv[0], &is_arr) != napi_ok || !is_arr) {
        napi_value err = nullptr;
        napi_create_object(env, &err);
        SetProp(env, err, "status", MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT));
        return err;
    }
    uint32_t count = 0;
    napi_get_array_length(env, argv[0], &count);
    uint32_t max_hl = 0, max_tasks = 0;
    GetUint32(env, argv[1], &max_hl);
    GetUint32(env, argv[2], &max_tasks);

    struct LineStorage {
        std::string speaker, text;
        bool final_caption = false, is_caption = false;
    };
    std::vector<LineStorage> storage(count);
    std::vector<cohavora_minutes_line> lines(count);
    for (uint32_t i = 0; i < count; ++i) {
        napi_value item = nullptr;
        napi_get_element(env, argv[0], i, &item);
        storage[i].speaker = GetPropString(env, item, "speaker");
        storage[i].text = GetPropString(env, item, "text");
        storage[i].final_caption = GetPropBool(env, item, "finalCaption", false);
        storage[i].is_caption = GetPropBool(env, item, "isCaption", false);
        lines[i].speaker = storage[i].speaker.c_str();
        lines[i].text = storage[i].text.c_str();
        lines[i].final_caption = storage[i].final_caption ? 1 : 0;
        lines[i].is_caption = storage[i].is_caption ? 1 : 0;
    }

    struct Sel {
        std::vector<size_t> highlights, decisions, tasks;
    } sel{};

    const auto st = cohavora_minutes_extract(
        lines.data(), lines.size(), max_hl, max_tasks,
        [](const size_t* hl, size_t hlc, const size_t* dec, size_t decc,
           const size_t* tsk, size_t tskc, void* ud) {
            auto* s = static_cast<Sel*>(ud);
            if (!s) return;
            if (hl && hlc) s->highlights.assign(hl, hl + hlc);
            if (dec && decc) s->decisions.assign(dec, dec + decc);
            if (tsk && tskc) s->tasks.assign(tsk, tsk + tskc);
        },
        &sel);

    auto make_idx_arr = [env](const std::vector<size_t>& v) {
        napi_value a = nullptr;
        napi_create_array_with_length(env, v.size(), &a);
        for (size_t i = 0; i < v.size(); ++i) {
            napi_set_element(env, a, static_cast<uint32_t>(i), MakeUint32(env, static_cast<uint32_t>(v[i])));
        }
        return a;
    };

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "highlights", make_idx_arr(sel.highlights));
    SetProp(env, obj, "decisions", make_idx_arr(sel.decisions));
    SetProp(env, obj, "tasks", make_idx_arr(sel.tasks));
    return obj;
}

napi_value NapiEd25519Verify(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t *payload = nullptr, *sig = nullptr, *pk = nullptr;
    size_t plen = 0, slen = 0, pklen = 0;
    if (argc < 3 || !BorrowByteSpan(env, argv[0], &payload, &plen) ||
        !BorrowByteSpan(env, argv[1], &sig, &slen) ||
        !BorrowByteSpan(env, argv[2], &pk, &pklen)) {
        return MakeInt32(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_ed25519_verify(payload, plen, sig, slen, pk, pklen));
}

napi_value NapiUpdateManifestAuthenticate(napi_env env, napi_callback_info info) {
    constexpr std::size_t kMaxEnvelope = 96 * 1024;
    constexpr std::size_t kMaxPayload = 48 * 1024;
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t *env_ptr = nullptr, *pk_ptr = nullptr;
    size_t env_len = 0, pk_len = 0;
    if (argc < 2 || !BorrowByteSpan(env, argv[0], &env_ptr, &env_len) ||
        !BorrowByteSpan(env, argv[1], &pk_ptr, &pk_len)) {
        return MakeNull(env);
    }
    if (!env_ptr || env_len == 0 || env_len > kMaxEnvelope || !pk_ptr || pk_len != 32) {
        return MakeNull(env);
    }
    std::vector<uint8_t> payload(kMaxPayload);
    size_t out_len = 0;
    const auto st = cohavora_update_authenticate_envelope(
        env_ptr, env_len, pk_ptr, pk_len, payload.data(), payload.size(), &out_len);
    if (st != COHAVORA_BIZ_STATUS_OK || out_len == 0 || out_len > kMaxPayload) {
        return MakeNull(env);
    }
    return MakeUint8Array(env, payload.data(), out_len);
}

napi_value NapiUpdateAuthenticateOhosManifest(napi_env env, napi_callback_info info) {
    constexpr std::size_t kMaxEnvelope = 96 * 1024;
    constexpr std::size_t kMaxJsonOut = 64 * 1024;
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t *env_ptr = nullptr, *pk_ptr = nullptr;
    size_t env_len = 0, pk_len = 0;
    std::string expected_bundle;
    std::string preferred_abi;
    int64_t current_version_code = 0;
    int64_t now_epoch_sec = 0;
    bool allow_debug_http = false;
    if (argc < 6 ||
        !BorrowByteSpan(env, argv[0], &env_ptr, &env_len) ||
        !BorrowByteSpan(env, argv[1], &pk_ptr, &pk_len) ||
        !GetOptionalUtf8(env, argv[2], &expected_bundle) ||
        !GetOptionalUtf8(env, argv[3], &preferred_abi) ||
        !GetInt64(env, argv[4], &current_version_code) ||
        !GetInt64(env, argv[5], &now_epoch_sec)) {
        return MakeNull(env);
    }
    if (argc >= 7 && !IsNullOrUndefined(env, argv[6])) {
        (void)GetBool(env, argv[6], &allow_debug_http);
    }
    if (!env_ptr || env_len == 0 || env_len > kMaxEnvelope || !pk_ptr || pk_len != 32) {
        return MakeNull(env);
    }
    std::string json_buf(kMaxJsonOut, '\0');
    size_t out_len = 0;
    char err_buf[256]{};
    const auto st = cohavora_update_authenticate_ohos_manifest_json(
        env_ptr,
        env_len,
        pk_ptr,
        pk_len,
        expected_bundle.c_str(),
        preferred_abi.c_str(),
        current_version_code,
        now_epoch_sec,
        allow_debug_http ? 1u : 0u,
        json_buf.data(),
        json_buf.size(),
        &out_len,
        err_buf,
        sizeof(err_buf));
    if (st != COHAVORA_BIZ_STATUS_OK || out_len == 0) {
        return MakeNull(env);
    }
    json_buf.resize(out_len);
    const auto parsed = nlohmann::json::parse(json_buf, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return MakeNull(env);
    }
    auto json_string_or = [](const nlohmann::json& j_obj,
                             const char* key,
                             const std::string& def_val = {}) -> std::string {
        return JsonStringField(j_obj, key, nullptr, def_val);
    };
    auto json_int64_or = [](const nlohmann::json& j_obj,
                            const char* key,
                            int64_t def_val = 0) -> int64_t {
        if (!key || !j_obj.is_object()) return def_val;
        const auto it = j_obj.find(key);
        if (it == j_obj.end() || it->is_null()) return def_val;
        if (it->is_number_integer()) return it->get<int64_t>();
        if (it->is_number_unsigned()) {
            const uint64_t u = it->get<uint64_t>();
            return u <= 9223372036854775807ULL ? static_cast<int64_t>(u) : def_val;
        }
        if (it->is_number_float()) {
            const double d = it->get<double>();
            if (std::isfinite(d) && d >= -9223372036854775808.0 && d < 9223372036854775808.0) {
                return static_cast<int64_t>(d);
            }
        }
        return def_val;
    };
    auto json_bool_or = [](const nlohmann::json& j_obj,
                           const char* key,
                           bool def_val = false) -> bool {
        return JsonBoolField(j_obj, key, nullptr, def_val);
    };
    auto json_string_array_or = [](const nlohmann::json& j_obj,
                                   const char* key) -> std::vector<std::string> {
        std::vector<std::string> out;
        if (!key || !j_obj.is_object()) return out;
        const auto it = j_obj.find(key);
        if (it == j_obj.end() || !it->is_array()) return out;
        out.reserve(it->size());
        for (const auto& elem : *it) {
            if (elem.is_string()) {
                out.push_back(elem.get<std::string>());
            }
        }
        return out;
    };
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "versionName", MakeString(env, json_string_or(parsed, "version").c_str()));
    SetProp(env, obj, "versionCode", MakeInt64Number(env, json_int64_or(parsed, "versionCode", 0)));
    SetProp(env, obj, "bundleName", MakeString(env, json_string_or(parsed, "bundleName").c_str()));
    SetProp(env, obj, "abi", MakeString(env, json_string_or(parsed, "abi").c_str()));
    SetProp(env, obj, "size", MakeInt64Number(env, json_int64_or(parsed, "size", 0)));
    SetProp(env, obj, "sha256Hex", MakeString(env, json_string_or(parsed, "sha256").c_str()));
    SetProp(env, obj, "signerSha256", MakeString(env, json_string_or(parsed, "signerSha256").c_str()));
    SetProp(env, obj, "releaseNotes", MakeString(env, json_string_or(parsed, "notes").c_str()));
    SetProp(env, obj, "forceUpdate", MakeBool(env, json_bool_or(parsed, "forceUpdate", false)));
    SetProp(env, obj, "publishedAtSec", MakeInt64Number(env, json_int64_or(parsed, "publishedAtSec", 0)));
    SetProp(env, obj, "expiresAtSec", MakeInt64Number(env, json_int64_or(parsed, "expiresAtSec", 0)));
    SetProp(env, obj, "updateAvailable", MakeBool(env, json_bool_or(parsed, "updateAvailable", false)));
    const auto urls = json_string_array_or(parsed, "urls");
    napi_value url_arr = nullptr;
    napi_create_array_with_length(env, urls.size(), &url_arr);
    for (size_t i = 0; i < urls.size(); ++i) {
        napi_set_element(env, url_arr, static_cast<uint32_t>(i), MakeString(env, urls[i].c_str()));
    }
    SetProp(env, obj, "urls", url_arr);
    return obj;
}

struct VerifyHapArchiveRequest {
    napi_deferred deferred = nullptr;
    napi_async_work work = nullptr;
    std::string hap_path;
    int64_t expected_size = 0;
    std::string expected_sha256;
    std::string expected_signer_sha256;
    std::string expected_bundle;
    std::string expected_ver_name;
    int64_t expected_ver_code = 0;
    int64_t min_installed_code = 0;
    std::string expected_abi;
    bool require_signing_block = true;
    bool ok = false;
    std::string bundle_name;
    int64_t version_code = 0;
    std::string version_name;
    std::string error_message;
};

napi_value BuildHapVerifyResultObject(napi_env env,
                                      bool ok,
                                      const std::string& bundle_name,
                                      int64_t version_code,
                                      const std::string& version_name,
                                      const std::string& error_message) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "ok", MakeBool(env, ok));
    SetProp(env, obj, "bundleName", MakeString(env, bundle_name.c_str()));
    SetProp(env, obj, "versionCode", MakeInt64Number(env, version_code));
    SetProp(env, obj, "versionName", MakeString(env, version_name.c_str()));
    SetProp(env, obj, "errorMessage", MakeString(env, error_message.c_str()));
    return obj;
}

void ExecuteVerifyHapArchive(napi_env, void* data) noexcept {
    auto* req = static_cast<VerifyHapArchiveRequest*>(data);
    if (!req) return;
    try {
        std::string json_buf(8192, '\0');
        size_t out_len = 0;
        char err_buf[512]{};
        const auto st = cohavora_update_verify_hap_file_with_signer_json(
            req->hap_path.c_str(),
            req->expected_size,
            req->expected_sha256.c_str(),
            req->expected_signer_sha256.empty() ? nullptr : req->expected_signer_sha256.c_str(),
            req->expected_bundle.c_str(),
            req->expected_ver_name.c_str(),
            req->expected_ver_code,
            req->min_installed_code,
            req->expected_abi.c_str(),
            req->require_signing_block ? 1u : 0u,
            json_buf.data(),
            json_buf.size(),
            &out_len,
            err_buf,
            sizeof(err_buf));
        err_buf[sizeof(err_buf) - 1] = '\0';
        if (st != COHAVORA_BIZ_STATUS_OK || out_len == 0) {
            req->ok = false;
            req->error_message = err_buf[0] != '\0' ? std::string(err_buf) : "HAP archive verification failed";
            return;
        }
        json_buf.resize(out_len);
        const auto parsed = nlohmann::json::parse(json_buf, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            req->ok = false;
            req->error_message = "Malformed HAP verification response";
            return;
        }
        req->ok = true;
        req->bundle_name = JsonStringField(parsed, "bundleName", nullptr, {});
        if (const auto it = parsed.find("versionCode"); it != parsed.end() && it->is_number_integer()) {
            req->version_code = it->get<int64_t>();
        } else {
            req->version_code = 0;
        }
        req->version_name = JsonStringField(parsed, "versionName", nullptr, {});
        req->error_message.clear();
    } catch (const std::exception& e) {
        req->ok = false;
        req->error_message = e.what() ? e.what() : "Exception during HAP verification";
    } catch (...) {
        req->ok = false;
        req->error_message = "Unknown exception during HAP verification";
    }
}

void CompleteVerifyHapArchive(napi_env env, napi_status status, void* data) noexcept {
    std::unique_ptr<VerifyHapArchiveRequest> req(
        static_cast<VerifyHapArchiveRequest*>(data));
    if (!req) return;
    try {
        if (env) {
            const bool ok = (status == napi_ok && req->ok);
            const std::string err = ok ? std::string{}
                : (!req->error_message.empty() ? req->error_message : "Async HAP verification failed");
            napi_value result = BuildHapVerifyResultObject(
                env,
                ok,
                ok ? req->bundle_name : std::string{},
                ok ? req->version_code : 0,
                ok ? req->version_name : std::string{},
                err);
            napi_resolve_deferred(env, req->deferred, result);
        }
    } catch (...) {
        if (env) {
            bool pending = false;
            if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
                napi_value exc = nullptr;
                napi_get_and_clear_last_exception(env, &exc);
            }
        }
    }
    if (env && req->work) {
        napi_delete_async_work(env, req->work);
        req->work = nullptr;
    }
}

napi_value NapiUpdateVerifyHapArchive(napi_env env, napi_callback_info info) {
    size_t argc = 10;
    napi_value argv[10]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok || !deferred || !promise) {
        return MakeNull(env);
    }

    auto req = std::make_unique<VerifyHapArchiveRequest>();
    req->deferred = deferred;
    if (argc < 9 ||
        !GetUtf8(env, argv[0], &req->hap_path) ||
        !GetInt64(env, argv[1], &req->expected_size) ||
        !GetUtf8(env, argv[2], &req->expected_sha256) ||
        !GetOptionalUtf8(env, argv[3], &req->expected_bundle) ||
        !GetOptionalUtf8(env, argv[4], &req->expected_ver_name) ||
        !GetInt64(env, argv[5], &req->expected_ver_code) ||
        !GetInt64(env, argv[6], &req->min_installed_code) ||
        !GetOptionalUtf8(env, argv[7], &req->expected_abi) ||
        !GetBool(env, argv[8], &req->require_signing_block)) {
        napi_resolve_deferred(
            env,
            deferred,
            BuildHapVerifyResultObject(env, false, "", 0, "", "Invalid HAP verification arguments"));
        return promise;
    }
    if (argc >= 10 && !IsNullOrUndefined(env, argv[9])) {
        if (!GetOptionalUtf8(env, argv[9], &req->expected_signer_sha256)) {
            napi_resolve_deferred(
                env,
                deferred,
                BuildHapVerifyResultObject(env, false, "", 0, "", "Invalid HAP verification arguments"));
            return promise;
        }
    }

    napi_value work_name = MakeString(env, "cohavora_update_verify_hap_archive");
    if (napi_create_async_work(
            env, nullptr, work_name,
            &ExecuteVerifyHapArchive, &CompleteVerifyHapArchive,
            req.get(), &req->work) != napi_ok || !req->work) {
        napi_resolve_deferred(
            env,
            deferred,
            BuildHapVerifyResultObject(env, false, "", 0, "", "Failed to create async work"));
        return promise;
    }
    if (napi_queue_async_work(env, req->work) != napi_ok) {
        napi_delete_async_work(env, req->work);
        napi_resolve_deferred(
            env,
            deferred,
            BuildHapVerifyResultObject(env, false, "", 0, "", "Failed to queue async work"));
        return promise;
    }
    req.release();
    return promise;
}

napi_value NapiModerationClassifyDisconnectJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t raw_reason_code = 0;
    std::string raw_message;
    if (argc < 2 ||
        !GetInt32(env, argv[0], &raw_reason_code) ||
        !GetOptionalUtf8(env, argv[1], &raw_message)) {
        return MakeString(env, "");
    }
    std::string out(512, '\0');
    size_t out_len = 0;
    auto st = cohavora_moderation_classify_disconnect_json(
        raw_reason_code, raw_message.c_str(), out.data(), out.size(), &out_len);
    if (st == COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && out_len > 0 && out_len <= 4096) {
        out.resize(out_len + 1);
        st = cohavora_moderation_classify_disconnect_json(
            raw_reason_code, raw_message.c_str(), out.data(), out.size(), &out_len);
    }
    if (st != COHAVORA_BIZ_STATUS_OK || out_len == 0) {
        return MakeString(env, "");
    }
    out.resize(out_len);
    return MakeString(env, out.c_str());
}

} // namespace

cohavora_recorder* ExtractRecorderFromNapiArg(napi_env env, napi_value val) {
    return GetRecorder(env, val);
}

std::shared_ptr<SafeRecorderBox> ExtractRecorderSafeBoxFromNapiArg(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<RecorderBox>(env, val, HandleMagic::kRecorder);
    if (!box || box->destroyed.load(std::memory_order_acquire)) {
        return nullptr;
    }
    return box->safe_box;
}

void RegisterBusinessCNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("businessAbiVersion", &NapiBusinessAbiVersion));
    out.push_back(MakeMethod("businessAbiTag", &NapiBusinessAbiTag));

    // 1. Recorder
    out.push_back(MakeMethod("recorderCreate", &NapiRecorderCreate));
    out.push_back(MakeMethod("recorderDestroy", &NapiRecorderDestroy));
    out.push_back(MakeMethod("recorderSetStateCallback", &NapiRecorderSetStateCallback));
    out.push_back(MakeMethod("recorderStart", &NapiRecorderStart));
    out.push_back(MakeMethod("recorderPause", &NapiRecorderPause));
    out.push_back(MakeMethod("recorderResume", &NapiRecorderResume));
    out.push_back(MakeMethod("recorderStop", &NapiRecorderStop));
    out.push_back(MakeMethod("recorderFeedLocalPcm", &NapiRecorderFeedLocalPcm));
    out.push_back(MakeMethod("recorderFeedRemotePcm", &NapiRecorderFeedRemotePcm));
    out.push_back(MakeMethod("recorderFlushPendingFrames", &NapiRecorderFlushPendingFrames));
    out.push_back(MakeMethod("recorderState", &NapiRecorderState));
    out.push_back(MakeMethod("recorderIsActive", &NapiRecorderIsActive));
    out.push_back(MakeMethod("recorderGetSnapshot", &NapiRecorderGetSnapshot));
    out.push_back(MakeMethod("recorderBuildWavHeader", &NapiRecorderBuildWavHeader));
    out.push_back(MakeMethod("recorderSanitizeMeetingId", &NapiRecorderSanitizeMeetingId));
    out.push_back(MakeMethod("recorderBuildDefaultFilename", &NapiRecorderBuildDefaultFilename));

    // 2. Remote Control & Annotation
    out.push_back(MakeMethod("rcNowMs", &NapiRcNowMs));
    out.push_back(MakeMethod("rcInputValid", &NapiRcInputValid));
    out.push_back(MakeMethod("rcAcceptsGrant", &NapiRcAcceptsGrant));
    out.push_back(MakeMethod("rcMatchesGrantedSurface", &NapiRcMatchesGrantedSurface));
    out.push_back(MakeMethod("rcClassifyInputAdmission", &NapiRcClassifyInputAdmission));
    out.push_back(MakeMethod("rcClassifySequence", &NapiRcClassifySequence));
    out.push_back(MakeMethod("rcEncodeMessage", &NapiRcEncodeMessage));
    out.push_back(MakeMethod("rcDecodeMessage", &NapiRcDecodeMessage));
    out.push_back(MakeMethod("rcNormalizePointer", &NapiRcNormalizePointer));
    out.push_back(MakeMethod("rcMapAbsolute", &NapiRcMapAbsolute));
    out.push_back(MakeMethod("rcRuntimeCreate", &NapiRcRuntimeCreate));
    out.push_back(MakeMethod("rcRuntimeDestroy", &NapiRcRuntimeDestroy));
    out.push_back(MakeMethod("rcRuntimeState", &NapiRcRuntimeState));
    out.push_back(MakeMethod("rcRuntimeRequest", &NapiRcRuntimeRequest));
    out.push_back(MakeMethod("rcRuntimeConsent", &NapiRcRuntimeConsent));
    out.push_back(MakeMethod("rcRuntimeActivate", &NapiRcRuntimeActivate));
    out.push_back(MakeMethod("rcRuntimeReceive", &NapiRcRuntimeReceive));
    out.push_back(MakeMethod("rcRuntimeInput", &NapiRcRuntimeInput));
    out.push_back(MakeMethod("rcRuntimePause", &NapiRcRuntimePause));
    out.push_back(MakeMethod("rcRuntimeTick", &NapiRcRuntimeTick));
    out.push_back(MakeMethod("rcRuntimeStop", &NapiRcRuntimeStop));
    out.push_back(MakeMethod("rcInputShaperCreate", &NapiRcInputShaperCreate));
    out.push_back(MakeMethod("rcInputShaperDestroy", &NapiRcInputShaperDestroy));
    out.push_back(MakeMethod("rcInputShaperReset", &NapiRcInputShaperReset));
    out.push_back(MakeMethod("rcInputShaperOffer", &NapiRcInputShaperOffer));
    out.push_back(MakeMethod("rcInputShaperFlush", &NapiRcInputShaperFlush));
    out.push_back(MakeMethod("annotationValidEnvelope", &NapiAnnotationValidEnvelope));
    out.push_back(MakeMethod("annotationShouldProject", &NapiAnnotationShouldProject));

    // 3. Chat Attachments & Queues
    out.push_back(MakeMethod("chatComputeSha256", &NapiChatComputeSha256));
    out.push_back(MakeMethod("chatFormatSha256HexLower", &NapiChatFormatSha256HexLower));
    out.push_back(MakeMethod("chatParseSha256HexStrict", &NapiChatParseSha256HexStrict));
    out.push_back(MakeMethod("chatValidateAndHashFileSync", &NapiChatValidateAndHashFileSync));
    out.push_back(MakeMethod("chatValidateAndHashFileAsync", &NapiChatValidateAndHashFileAsync));
    out.push_back(MakeMethod("chatEncodeBase64", &NapiChatEncodeBase64));
    out.push_back(MakeMethod("chatDecodeBase64Strict", &NapiChatDecodeBase64Strict));
    out.push_back(MakeMethod("chatParsePacket", &NapiChatParsePacket));
    out.push_back(MakeMethod("chatBuildTextJson", &NapiChatBuildTextJson));
    out.push_back(MakeMethod("chatBuildRecallJson", &NapiChatBuildRecallJson));
    out.push_back(MakeMethod("chatBuildMediaUnavailableJson", &NapiChatBuildMediaUnavailableJson));
    out.push_back(MakeMethod("chatBuildMediaResumeJson", &NapiChatBuildMediaResumeJson));
    out.push_back(MakeMethod("chatTextDedupCreate", &NapiChatTextDedupCreate));
    out.push_back(MakeMethod("chatTextDedupDestroy", &NapiChatTextDedupDestroy));
    out.push_back(MakeMethod("chatTextDedupClear", &NapiChatTextDedupClear));
    out.push_back(MakeMethod("chatTextDedupTryAdmit", &NapiChatTextDedupTryAdmit));
    out.push_back(MakeMethod("chatFormatRemoteUiId", &NapiChatFormatRemoteUiId));
    out.push_back(MakeMethod("chatCanRemoteRecall", &NapiChatCanRemoteRecall));
    out.push_back(MakeMethod("attachmentAssemblerCreate", &NapiAttachmentAssemblerCreate));
    out.push_back(MakeMethod("attachmentAssemblerDestroy", &NapiAttachmentAssemblerDestroy));
    out.push_back(MakeMethod("attachmentAssemblerActiveCount", &NapiAttachmentAssemblerActiveCount));
    out.push_back(MakeMethod("attachmentAssemblerTerminalCount", &NapiAttachmentAssemblerTerminalCount));
    out.push_back(MakeMethod("attachmentAssemblerSetDeferCommit", &NapiAttachmentAssemblerSetDeferCommit));
    out.push_back(MakeMethod("attachmentAssemblerSetDeferCompletionCommit", &NapiAttachmentAssemblerSetDeferCommit));
    out.push_back(MakeMethod("attachmentAssemblerOnMediaPacketRaw", &NapiAttachmentAssemblerOnMediaPacketRaw));
    out.push_back(MakeMethod("attachmentAssemblerOnMediaUnavailable", &NapiAttachmentAssemblerOnMediaUnavailable));
    out.push_back(MakeMethod("attachmentAssemblerCancelTransfer", &NapiAttachmentAssemblerCancelTransfer));
    out.push_back(MakeMethod("attachmentAssemblerCancelParticipantTransfers", &NapiAttachmentAssemblerCancelParticipantTransfers));
    out.push_back(MakeMethod("attachmentAssemblerOnEncryptionChanged", &NapiAttachmentAssemblerOnEncryptionChanged));
    out.push_back(MakeMethod("attachmentAssemblerClearAll", &NapiAttachmentAssemblerClearAll));
    out.push_back(MakeMethod("attachmentAssemblerRestoreParticipantTransfers", &NapiAttachmentAssemblerRestoreParticipantTransfers));
    out.push_back(MakeMethod("attachmentAssemblerCommitCompletedTransfer", &NapiAttachmentAssemblerCommitCompletedTransfer));
    out.push_back(MakeMethod("attachmentAssemblerResetCompletionQueued", &NapiAttachmentAssemblerResetCompletionQueued));
    out.push_back(MakeMethod("attachmentAssemblerTickRecovery", &NapiAttachmentAssemblerTickRecovery));
    out.push_back(MakeMethod("attachmentAssemblerFindActiveKeyByUiId", &NapiAttachmentAssemblerFindActiveKeyByUiId));
    out.push_back(MakeMethod("outboundQueueCreate", &NapiOutboundQueueCreate));
    out.push_back(MakeMethod("outboundQueueDestroy", &NapiOutboundQueueDestroy));
    out.push_back(MakeMethod("outboundQueueEmpty", &NapiOutboundQueueEmpty));
    out.push_back(MakeMethod("outboundQueuePendingCount", &NapiOutboundQueuePendingCount));
    out.push_back(MakeMethod("outboundQueueCacheCount", &NapiOutboundQueueCacheCount));
    out.push_back(MakeMethod("outboundQueueHasPendingPrimaryCommit", &NapiOutboundQueueHasPendingPrimaryCommit));
    out.push_back(MakeMethod("outboundQueueClearPeerReplays", &NapiOutboundQueueClearPeerReplays));
    out.push_back(MakeMethod("outboundQueueEnqueue", &NapiOutboundQueueEnqueue));
    out.push_back(MakeMethod("outboundQueuePollNextPacket", &NapiOutboundQueuePollNextPacket));
    out.push_back(MakeMethod("outboundQueueMarkCurrentPacketSent", &NapiOutboundQueueMarkCurrentPacketSent));
    out.push_back(MakeMethod("outboundQueueHandleResumeRequestRaw", &NapiOutboundQueueHandleResumeRequestRaw));
    out.push_back(MakeMethod("outboundQueueCancelById", &NapiOutboundQueueCancelById));
    out.push_back(MakeMethod("outboundQueueRecallByTransferId", &NapiOutboundQueueRecallByTransferId));
    out.push_back(MakeMethod("outboundQueueClearAll", &NapiOutboundQueueClearAll));
    out.push_back(MakeMethod("outboundQueuePruneCache", &NapiOutboundQueuePruneCache));

    // 4. Session Lifecycle & Network Path
    out.push_back(MakeMethod("sessionLifecycleCreate", &NapiSessionLifecycleCreate));
    out.push_back(MakeMethod("sessionLifecycleDestroy", &NapiSessionLifecycleDestroy));
    out.push_back(MakeMethod("sessionLifecycleReset", &NapiSessionLifecycleReset));
    out.push_back(MakeMethod("sessionLifecycleSnapshotGet", &NapiSessionLifecycleSnapshotGet));
    out.push_back(MakeMethod("sessionLifecycleBegin", &NapiSessionLifecycleBegin));
    out.push_back(MakeMethod("sessionLifecycleOnConnectFailed",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_connect_failed>));
    out.push_back(MakeMethod("sessionLifecycleOnRoomConnected",
                             &NapiSessionDualGenOp<cohavora_session_lifecycle_on_room_connected>));
    out.push_back(MakeMethod("sessionLifecycleOnBatchMediaPublished",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_batch_media_published>));
    out.push_back(MakeMethod("sessionLifecycleOnBatchMediaFailed",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_batch_media_failed>));
    out.push_back(MakeMethod("sessionLifecycleOnTrackStartupResult", &NapiSessionLifecycleOnTrackStartupResult));
    out.push_back(MakeMethod("sessionLifecycleOnReconnecting",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_reconnecting>));
    out.push_back(MakeMethod("sessionLifecycleOnReconnected",
                             &NapiSessionDualGenOp<cohavora_session_lifecycle_on_reconnected>));
    out.push_back(MakeMethod("sessionLifecycleOnCancelOrLeave",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_cancel_or_leave>));
    out.push_back(MakeMethod("sessionLifecycleOnDisconnected",
                             &NapiSessionGenOp<cohavora_session_lifecycle_on_disconnected>));
    out.push_back(MakeMethod("sessionLifecycleCompleteTeardown",
                             &NapiSessionGenOp<cohavora_session_lifecycle_complete_teardown>));
    out.push_back(MakeMethod("networkObservePath", &NapiNetworkObservePath));

    // 5. Media Intent
    out.push_back(MakeMethod("mediaIntentCreate", &NapiMediaIntentCreate));
    out.push_back(MakeMethod("mediaIntentDestroy", &NapiMediaIntentDestroy));
    out.push_back(MakeMethod("mediaIntentReset", &NapiMediaIntentReset));
    out.push_back(MakeMethod("mediaIntentSnapshotGet", &NapiMediaIntentSnapshotGet));
    out.push_back(MakeMethod("mediaIntentSnapshotGetV2", &NapiMediaIntentSnapshotGetV2));
    out.push_back(MakeMethod("mediaIntentMarkPrepState", &NapiMediaIntentMarkPrepState));
    out.push_back(MakeMethod("mediaIntentOnMuteApplied", &NapiMediaIntentOnMuteApplied));
    out.push_back(MakeMethod("mediaIntentBeginSession", &NapiMediaIntentBeginSession));
    out.push_back(MakeMethod("mediaIntentSetUserMicDesired", &NapiMediaIntentSetUserMicDesired));
    out.push_back(MakeMethod("mediaIntentSetUserCamDesired", &NapiMediaIntentSetUserCamDesired));
    out.push_back(MakeMethod("mediaIntentOnPermissionDenied", &NapiMediaIntentOnPermissionDenied));
    out.push_back(MakeMethod("mediaIntentOnSystemInterrupt", &NapiMediaIntentOnSystemInterrupt));
    out.push_back(MakeMethod("mediaIntentOnSystemResume", &NapiMediaIntentOnSystemResume));
    out.push_back(MakeMethod("mediaIntentOnCameraDevicesChanged", &NapiMediaIntentOnCameraDevicesChanged));
    out.push_back(MakeMethod("mediaIntentOnShareStarted", &NapiMediaIntentOnShareStarted));
    out.push_back(MakeMethod("mediaIntentOnShareStopped",
                             &NapiMediaIntentGenOp<cohavora_media_intent_on_share_stopped>));
    out.push_back(MakeMethod("mediaIntentSetUserSharePaused", &NapiMediaIntentSetUserSharePaused));
    out.push_back(MakeMethod("mediaIntentRequestShareQuality", &NapiMediaIntentRequestShareQuality));
    out.push_back(MakeMethod("mediaIntentOnShareQualityResult", &NapiMediaIntentOnShareQualityResult));
    out.push_back(MakeMethod("mediaIntentOnReconnectStarted",
                             &NapiMediaIntentGenOp<cohavora_media_intent_on_reconnect_started>));
    out.push_back(MakeMethod("mediaIntentOnReconnected",
                             &NapiMediaIntentGenOp<cohavora_media_intent_on_reconnected>));
    out.push_back(MakeMethod("mediaIntentOnReconnectCompleted",
                             &NapiMediaIntentGenOp<cohavora_media_intent_on_reconnected>));
    out.push_back(MakeMethod("mediaIntentEndSession",
                             &NapiMediaIntentGenOp<cohavora_media_intent_end_session>));

    // 6. Orchestration
    out.push_back(MakeMethod("callInviteCreate", &NapiCallInviteCreate));
    out.push_back(MakeMethod("callInviteDestroy", &NapiCallInviteDestroy));
    out.push_back(MakeMethod("callInvitePhase", &NapiCallInvitePhase));
    out.push_back(MakeMethod("callInviteAuthGeneration", &NapiCallInviteAuthGeneration));
    out.push_back(MakeMethod("callInviteCallGeneration", &NapiCallInviteCallGeneration));
    out.push_back(MakeMethod("callInviteStaleEventCount", &NapiCallInviteStaleEventCount));
    out.push_back(MakeMethod("callInviteCancelRequestedWhileStarting", &NapiCallInviteCancelRequestedWhileStarting));
    out.push_back(MakeMethod("callInviteComputeRingingTimeoutMs", &NapiCallInviteComputeRingingTimeoutMs));
    out.push_back(MakeMethod("callInviteSetAuthGeneration",
                             &NapiCallInviteAuthGenOp<cohavora_call_invite_set_auth_generation>));
    out.push_back(MakeMethod("callInviteBeginOutgoing", &NapiCallInviteBeginOutgoing));
    out.push_back(MakeMethod("callInviteOnOutgoingStarted", &NapiCallInviteOnOutgoingStarted));
    out.push_back(MakeMethod("callInviteBeginCancelOutgoing",
                             &NapiCallInviteAuthGenOp<cohavora_call_invite_begin_cancel_outgoing>));
    out.push_back(MakeMethod("callInviteOnCancelOutgoingFinished", &NapiCallInviteOnCancelOutgoingFinished));
    out.push_back(MakeMethod("callInviteOnOutgoingTimeout",
                             &NapiCallInviteDualGenOp<cohavora_call_invite_on_outgoing_timeout>));
    out.push_back(MakeMethod("callInviteBeginAcceptIncoming",
                             &NapiCallInviteAuthGenOp<cohavora_call_invite_begin_accept_incoming>));
    out.push_back(MakeMethod("callInviteOnIncomingAccepted", &NapiCallInviteOnIncomingAccepted));
    out.push_back(MakeMethod("callInviteRejectIncoming",
                             &NapiCallInviteAuthGenOp<cohavora_call_invite_reject_incoming>));
    out.push_back(MakeMethod("callInviteOnIncomingTimeout",
                             &NapiCallInviteDualGenOp<cohavora_call_invite_on_incoming_timeout>));
    out.push_back(MakeMethod("callInviteApplyStreamEvent", &NapiCallInviteApplyStreamEvent));
    out.push_back(MakeMethod("callInviteReduceJson", &NapiCallInviteReduceJson));
    out.push_back(MakeMethod("callInviteCompleteMeetingHandoff",
                             &NapiCallInviteDualGenOp<cohavora_call_invite_complete_meeting_handoff>));

    out.push_back(MakeMethod("catalogNormalizeMeetingId", &NapiCatalogNormalizeMeetingId));
    out.push_back(MakeMethod("catalogMatchesActiveMeeting", &NapiCatalogMatchesActiveMeeting));
    out.push_back(MakeMethod("catalogCreate", &NapiCatalogCreate));
    out.push_back(MakeMethod("catalogDestroy", &NapiCatalogDestroy));
    out.push_back(MakeMethod("catalogResetForAuthGeneration", &NapiCatalogResetForAuthGeneration));
    out.push_back(MakeMethod("catalogAuthGeneration",
                             &NapiCatalogU64Query<cohavora_catalog_auth_generation>));
    out.push_back(MakeMethod("catalogUpcomingGeneration",
                             &NapiCatalogU64Query<cohavora_catalog_upcoming_generation>));
    out.push_back(MakeMethod("catalogHistoryGeneration",
                             &NapiCatalogU64Query<cohavora_catalog_history_generation>));
    out.push_back(MakeMethod("catalogInFlightWriteCount", &NapiCatalogInFlightWriteCount));
    out.push_back(MakeMethod("catalogUpcomingRefreshPending", &NapiCatalogUpcomingRefreshPending));
    out.push_back(MakeMethod("catalogStaleResponseCount",
                             &NapiCatalogU64Query<cohavora_catalog_stale_response_count>));
    out.push_back(MakeMethod("catalogBeginUpcomingRefresh",
                             &NapiCatalogBeginListOp<cohavora_catalog_begin_upcoming_refresh>));
    out.push_back(MakeMethod("catalogCompleteUpcomingRefresh",
                             &NapiCatalogCompleteListOp<cohavora_catalog_complete_upcoming_refresh>));
    out.push_back(MakeMethod("catalogBeginHistoryRefresh",
                             &NapiCatalogBeginListOp<cohavora_catalog_begin_history_refresh>));
    out.push_back(MakeMethod("catalogCompleteHistoryRefresh",
                             &NapiCatalogCompleteListOp<cohavora_catalog_complete_history_refresh>));
    out.push_back(MakeMethod("catalogBeginDetailRefresh", &NapiCatalogBeginDetailRefresh));
    out.push_back(MakeMethod("catalogCompleteDetailRefresh", &NapiCatalogCompleteDetailRefresh));
    out.push_back(MakeMethod("catalogBeginWrite", &NapiCatalogBeginWrite));
    out.push_back(MakeMethod("catalogCompleteWrite", &NapiCatalogCompleteWrite));
    out.push_back(MakeMethod("catalogSetActiveMeeting", &NapiCatalogSetActiveMeeting));
    out.push_back(MakeMethod("catalogGetActiveMeeting", &NapiCatalogGetActiveMeeting));

    out.push_back(MakeMethod("presenceCreate", &NapiPresenceCreate));
    out.push_back(MakeMethod("presenceDestroy", &NapiPresenceDestroy));
    out.push_back(MakeMethod("presenceReset", &NapiPresenceReset));
    out.push_back(MakeMethod("presenceAuthGeneration", &NapiPresenceAuthGeneration));
    out.push_back(MakeMethod("presenceSetFixedIds", &NapiPresenceSetFixedIds));
    out.push_back(MakeMethod("presenceSetViewportIds", &NapiPresenceSetViewportIds));
    out.push_back(MakeMethod("presenceClearViewportSource", &NapiPresenceClearViewportSource));
    out.push_back(MakeMethod("presenceNextDueDelayMs", &NapiPresenceNextDueDelayMs));
    out.push_back(MakeMethod("presenceFlushIfDue", &NapiPresenceFlushIfDue));
    out.push_back(MakeMethod("presenceOnStreamConnected", &NapiPresenceOnStreamConnected));
    out.push_back(MakeMethod("presenceOnStreamDisconnected", &NapiPresenceOnStreamDisconnected));

    // 7. Account, Auth Policy & Retry
    out.push_back(MakeMethod("accountServiceScope", &NapiAccountServiceScope));
    out.push_back(MakeMethod("accountEvaluateSavedSession", &NapiAccountEvaluateSavedSession));
    out.push_back(MakeMethod("authClassifyCredentialRejection", &NapiAuthClassifyCredentialRejection));
    out.push_back(MakeMethod("authCanRetryWithoutResponse", &NapiAuthCanRetryWithoutResponse));
    out.push_back(MakeMethod("authClassifyRejectionV2", &NapiAuthClassifyRejectionV2));
    out.push_back(MakeMethod("authCanReplayAfterRefresh", &NapiAuthCanReplayAfterRefresh));
    out.push_back(MakeMethod("authNextProactiveRefreshDelayMs", &NapiAuthNextProactiveRefreshDelayMs));
    out.push_back(MakeMethod("authDecideRecoveryAction", &NapiAuthDecideRecoveryAction));
    out.push_back(MakeMethod("eventsRetryDelayMs", &NapiEventsRetryDelayMs));
    out.push_back(MakeMethod("biometricPolicyEvaluate", &NapiBiometricPolicyEvaluate));
    out.push_back(MakeMethod("biometricPolicyOnLogoutChoice", &NapiBiometricPolicyOnLogoutChoice));
    out.push_back(MakeMethod("biometricPolicyOnServerRejection", &NapiBiometricPolicyOnServerRejection));

    // 8. Prejoin, Minutes & Ed25519
    out.push_back(MakeMethod("prejoinEvaluateDeviceCheck", &NapiPrejoinEvaluateDeviceCheck));
    out.push_back(MakeMethod("prejoinDeviceCheckStatusName", &NapiPrejoinDeviceCheckStatusName));
    out.push_back(MakeMethod("minutesExtract", &NapiMinutesExtract));
    out.push_back(MakeMethod("ed25519Verify", &NapiEd25519Verify));
    out.push_back(MakeMethod("updateManifestAuthenticate", &NapiUpdateManifestAuthenticate));
    out.push_back(MakeMethod("updateAuthenticateOhosManifest", &NapiUpdateAuthenticateOhosManifest));
    out.push_back(MakeMethod("updateVerifyHapArchive", &NapiUpdateVerifyHapArchive));
    out.push_back(MakeMethod("moderationClassifyDisconnectJson", &NapiModerationClassifyDisconnectJson));
    out.push_back(MakeMethod("inflateZlibUtf8", &NapiInflateZlibUtf8));
}

} // namespace cohavora::ohos_napi
