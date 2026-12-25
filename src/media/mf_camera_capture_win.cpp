// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "media/mf_camera_capture_win.h"
#include "camera_device_path_win.h"
#include "media/dshow_enumerator.h"

#include "media/d3d11_nv12_frame_buffer.h"
#include "platform/win/shared_d3d11_device_manager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include <d3d11.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include "api/video/nv12_buffer.h"

namespace livekit {
namespace {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), needed);
    out.pop_back();
    return out;
}

std::string WideToUtf8(const wchar_t* wstr) {
    if (!wstr || !*wstr) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed, nullptr, nullptr);
    out.pop_back();
    return out;
}

bool ContainsCaseInsensitive(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    auto it = std::search(
        hay.begin(), hay.end(), needle.begin(), needle.end(),
        [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); });
    return it != hay.end();
}

struct OpenedCameraSource {
    Microsoft::WRL::ComPtr<IMFMediaSource> source;
    Microsoft::WRL::ComPtr<IMFActivate> activate;

    void Close() noexcept {
        if (source) {
            (void)source->Shutdown();
            source.Reset();
        }
        if (activate) {
            (void)activate->ShutdownObject();
            activate.Reset();
        }
    }
};

UINT32 FindMatchingCameraIndex(
    IMFActivate** devices,
    UINT32 count,
    const std::string& requested_path,
    bool* out_matched) {
    const std::wstring wanted_w = Utf8ToWide(requested_path);
    const bool exact = !win::CameraInterfacePath(requested_path).empty();
    UINT32 chosen_idx = 0;
    bool matched = requested_path.empty();
    for (UINT32 i = 0; i < count && !matched; ++i) {
        if (!devices[i]) continue;
        LPWSTR sym = nullptr;
        UINT32 sym_len = 0;
        if (SUCCEEDED(devices[i]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &sym, &sym_len)) && sym) {
            if (exact ? win::SameCameraInterface(requested_path, WideToUtf8(sym))
                      : ContainsCaseInsensitive(std::wstring(sym), wanted_w) ||
                            ContainsCaseInsensitive(wanted_w, std::wstring(sym))) {
                chosen_idx = i;
                matched = true;
            }
            CoTaskMemFree(sym);
        }
        if (!matched && !exact) {
            LPWSTR friendly = nullptr;
            UINT32 flen = 0;
            if (SUCCEEDED(devices[i]->GetAllocatedString(
                    MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &friendly, &flen)) && friendly) {
                if (ContainsCaseInsensitive(std::wstring(friendly), wanted_w)) {
                    chosen_idx = i;
                    matched = true;
                }
                CoTaskMemFree(friendly);
            }
        }
    }
    if (out_matched) *out_matched = matched;
    return chosen_idx;
}

bool EnumerateCameraDevices(IMFActivate*** out_devices, UINT32* out_count) {
    if (!out_devices || !out_count) return false;
    *out_devices = nullptr;
    *out_count = 0;
    Microsoft::WRL::ComPtr<IMFAttributes> enum_attrs;
    if (FAILED(MFCreateAttributes(&enum_attrs, 1)) || !enum_attrs) return false;
    if (FAILED(enum_attrs->SetGUID(
            MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
            MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID))) {
        return false;
    }
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFEnumDeviceSources(enum_attrs.Get(), &devices, &count)) || !devices || count == 0) {
        if (devices) CoTaskMemFree(devices);
        return false;
    }
    *out_devices = devices;
    *out_count = count;
    return true;
}

bool ResolveCameraDevicePath(
    const std::string& requested_path,
    std::string* out_resolved_path) {
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (!EnumerateCameraDevices(&devices, &count)) return false;

    bool matched = false;
    const UINT32 chosen_idx = FindMatchingCameraIndex(devices, count, requested_path, &matched);
    if (matched && devices[chosen_idx] && out_resolved_path) {
        LPWSTR sym = nullptr;
        UINT32 sym_len = 0;
        if (SUCCEEDED(devices[chosen_idx]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &sym, &sym_len)) && sym) {
            *out_resolved_path = WideToUtf8(sym);
            CoTaskMemFree(sym);
        }
    }
    for (UINT32 i = 0; i < count; ++i) {
        if (devices[i]) devices[i]->Release();
    }
    CoTaskMemFree(devices);
    return matched;
}

OpenedCameraSource OpenCameraMediaSource(
    const std::string& requested_path,
    std::string* out_resolved_path) {
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (!EnumerateCameraDevices(&devices, &count)) return {};

    bool matched = false;
    const UINT32 chosen_idx = FindMatchingCameraIndex(devices, count, requested_path, &matched);
    OpenedCameraSource opened;
    if (matched && devices[chosen_idx]) {
        if (out_resolved_path) {
            LPWSTR sym = nullptr;
            UINT32 sym_len = 0;
            if (SUCCEEDED(devices[chosen_idx]->GetAllocatedString(
                    MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &sym, &sym_len)) && sym) {
                *out_resolved_path = WideToUtf8(sym);
                CoTaskMemFree(sym);
            }
        }
        opened.activate = devices[chosen_idx];
        if (FAILED(opened.activate->ActivateObject(IID_PPV_ARGS(&opened.source))) || !opened.source) {
            opened.source.Reset();
            opened.activate.Reset();
        }
    }

    for (UINT32 i = 0; i < count; ++i) {
        if (devices[i]) devices[i]->Release();
    }
    CoTaskMemFree(devices);
    return opened;
}

bool ConfigureReaderNv12(
    IMFSourceReader* reader,
    const CameraCaptureConfig& cfg,
    int* out_width,
    int* out_height) {
    if (!reader || !out_width || !out_height) return false;
    const int target_w = cfg.width > 0 ? cfg.width : 1280;
    const int target_h = cfg.height > 0 ? cfg.height : 720;
    const int target_fps = cfg.fps > 0 ? cfg.fps : 30;

    Microsoft::WRL::ComPtr<IMFMediaType> best_type;
    int64_t best_score = (std::numeric_limits<int64_t>::max)();
    int best_w = target_w;
    int best_h = target_h;

    for (DWORD idx = 0;; ++idx) {
        Microsoft::WRL::ComPtr<IMFMediaType> type;
        const HRESULT hr = reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, idx, &type);
        if (hr == MF_E_NO_MORE_TYPES) break;
        if (FAILED(hr)) return false;
        if (!type) continue;

        UINT32 w = 0, h = 0;
        if (FAILED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0) {
            continue;
        }
        UINT32 fps_num = 30, fps_den = 1;
        (void)MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &fps_num, &fps_den);
        const int fps = (fps_den > 0) ? static_cast<int>(fps_num / fps_den) : 30;
        GUID subtype{};
        (void)type->GetGUID(MF_MT_SUBTYPE, &subtype);

        const int64_t dim_err = std::abs(static_cast<int64_t>(w) - target_w) +
                                std::abs(static_cast<int64_t>(h) - target_h);
        const int64_t fps_err = std::abs(fps - target_fps) * 16;
        const int64_t fmt_penalty = (subtype == MFVideoFormat_NV12) ? 0 : 256;
        const int64_t score = dim_err + fps_err + fmt_penalty;
        if (score < best_score) {
            best_score = score;
            best_type = type;
            best_w = static_cast<int>(w);
            best_h = static_cast<int>(h);
        }
    }

    if (best_type) {
        (void)reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, best_type.Get());
    }

    Microsoft::WRL::ComPtr<IMFMediaType> nv12_type;
    if (FAILED(MFCreateMediaType(&nv12_type)) || !nv12_type) return false;
    (void)nv12_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    (void)nv12_type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    (void)MFSetAttributeSize(nv12_type.Get(), MF_MT_FRAME_SIZE,
                             static_cast<UINT32>(best_w), static_cast<UINT32>(best_h));
    if (FAILED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, nv12_type.Get()))) {
        return false;
    }

    Microsoft::WRL::ComPtr<IMFMediaType> actual;
    if (SUCCEEDED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &actual)) && actual) {
        UINT32 aw = 0, ah = 0;
        if (SUCCEEDED(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &aw, &ah)) && aw > 0 && ah > 0) {
            best_w = static_cast<int>(aw);
            best_h = static_cast<int>(ah);
        }
    }
    *out_width = best_w;
    *out_height = best_h;
    return true;
}

} // namespace

MfDxgiCameraCapturer::MfDxgiCameraCapturer()
    : fallback_factory_([] { return std::make_shared<DShowCameraCapturer>(); }) {}

MfDxgiCameraCapturer::~MfDxgiCameraCapturer() {
    Stop();
}

bool MfDxgiCameraCapturer::Init(const CameraCaptureConfig& config, std::shared_ptr<VideoSource> video_source) {
    if (!video_source) return false;
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    StopLocked();
    std::lock_guard<std::mutex> lock(state_mutex_);
    config_ = config;
    video_source_ = std::move(video_source);
    active_device_path_ = config.device_path;
    return true;
}

bool MfDxgiCameraCapturer::Start() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    std::thread stale_worker;
    CameraCaptureConfig cfg;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (running_.load(std::memory_order_acquire)) return true;
        if (!video_source_) return false;
        if (worker_.joinable()) {
            stale_worker = std::move(worker_);
        }
        cfg = config_;
    }
    if (stale_worker.joinable()) {
        if (stale_worker.get_id() == std::this_thread::get_id()) {
            std::lock_guard<std::mutex> lock(state_mutex_);
            worker_ = std::move(stale_worker);
            return false;
        }
        stale_worker.join();
    }

    const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool co_init_here = SUCCEEDED(hr_co);
    const HRESULT hr_mf = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr_mf)) {
        if (co_init_here) CoUninitialize();
        return false;
    }

    std::string resolved;
    const bool found = ResolveCameraDevicePath(cfg.device_path, &resolved);
    (void)MFShutdown();
    if (co_init_here) CoUninitialize();
    if (!found) {
        return false;
    }

    std::lock_guard<std::mutex> lock(state_mutex_);
    active_device_path_ = resolved.empty() ? cfg.device_path : resolved;
    stop_requested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    try {
        worker_ = std::thread(&MfDxgiCameraCapturer::CaptureLoop, this, std::move(resolved));
    } catch (...) {
        running_.store(false, std::memory_order_release);
        return false;
    }
    return true;
}

void MfDxgiCameraCapturer::Stop() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    StopLocked();
}

void MfDxgiCameraCapturer::StopLocked() {
    stop_requested_.store(true, std::memory_order_release);
    std::thread worker_to_join;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (worker_.joinable()) {
            worker_to_join = std::move(worker_);
        }
    }
    if (worker_to_join.joinable()) {
        if (worker_to_join.get_id() != std::this_thread::get_id()) {
            worker_to_join.join();
        } else {
            std::lock_guard<std::mutex> lock(state_mutex_);
            worker_ = std::move(worker_to_join);
        }
    }
    if (auto fallback = std::move(fallback_)) {
        fallback->Stop();
    }
    running_.store(false, std::memory_order_release);
}

CameraCaptureConfig MfDxgiCameraCapturer::GetConfig() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return config_;
}

std::string MfDxgiCameraCapturer::GetDevicePath() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return active_device_path_.empty() ? config_.device_path : active_device_path_;
}

void MfDxgiCameraCapturer::CaptureLoop(std::string resolved_path) {
    const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool co_init = SUCCEEDED(hr_co);
    const bool mf_init = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));

    CameraCaptureConfig cfg;
    std::shared_ptr<VideoSource> sink;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        cfg = config_;
        sink = video_source_;
    }

    std::shared_ptr<win::SharedD3d11DeviceEntry> shared_dev;
    std::shared_ptr<D3d11Nv12TexturePool> texture_pool;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> dxgi_manager;
    OpenedCameraSource opened_source;
    Microsoft::WRL::ComPtr<IMFSourceReader> reader;

    if (mf_init && sink) {
        shared_dev = win::SharedD3d11DeviceManager::Instance().AcquireDefaultDevice();
        if (shared_dev && shared_dev->device) {
            UINT reset_token = 0;
            if (SUCCEEDED(MFCreateDXGIDeviceManager(&reset_token, &dxgi_manager)) && dxgi_manager) {
                if (SUCCEEDED(dxgi_manager->ResetDevice(shared_dev->device.Get(), reset_token))) {
                    texture_pool = std::make_shared<D3d11Nv12TexturePool>(
                        shared_dev->device,
                        shared_dev->adapter_luid,
                        shared_dev->context_mutex,
                        shared_dev);
                } else {
                    dxgi_manager.Reset();
                }
            }
        }

        std::string resolved;
        const bool pinned = !win::CameraInterfacePath(resolved_path).empty();
        opened_source = OpenCameraMediaSource(pinned ? resolved_path : cfg.device_path, &resolved);
        if (!pinned) resolved_path = std::move(resolved);
        if (opened_source.source) {
            Microsoft::WRL::ComPtr<IMFAttributes> reader_attrs;
            if (SUCCEEDED(MFCreateAttributes(&reader_attrs, 3)) && reader_attrs) {
                if (dxgi_manager) {
                    (void)reader_attrs->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, dxgi_manager.Get());
                }
                (void)reader_attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
                (void)reader_attrs->SetUINT32(MF_LOW_LATENCY, TRUE);
                (void)MFCreateSourceReaderFromMediaSource(opened_source.source.Get(), reader_attrs.Get(), &reader);
                DShowEnumerator::PinLoadedKswdmcapModule();
            }
        }
    }

    int frame_w = 0;
    int frame_h = 0;
    const bool ready = reader && ConfigureReaderNv12(reader.Get(), cfg, &frame_w, &frame_h);

    while (ready && !stop_requested_.load(std::memory_order_acquire)) {
        DWORD stream_idx = 0;
        DWORD flags = 0;
        LONGLONG ts_100ns = 0;
        Microsoft::WRL::ComPtr<IMFSample> sample;
        const HRESULT hr = reader->ReadSample(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM,
            0,
            &stream_idx,
            &flags,
            &ts_100ns,
            &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            if (shared_dev && shared_dev->device &&
                FAILED(shared_dev->device->GetDeviceRemovedReason())) {
                win::SharedD3d11DeviceManager::Instance().ReportDeviceRemoved(
                    shared_dev->adapter_luid, shared_dev->generation);
            }
            break;
        }
        if (!sample || (flags & MF_SOURCE_READERF_STREAMTICK)) {
            continue;
        }

        Microsoft::WRL::ComPtr<IMFMediaBuffer> buf;
        if (FAILED(sample->GetBufferByIndex(0, &buf)) || !buf) {
            continue;
        }

        VideoCaptureOptions opts;
        opts.timestamp_us = ts_100ns / 10;

        Microsoft::WRL::ComPtr<IMFDXGIBuffer> dxgi_buf;
        if (SUCCEEDED(buf.As(&dxgi_buf)) && dxgi_buf && texture_pool && shared_dev && shared_dev->context) {
            Microsoft::WRL::ComPtr<ID3D11Texture2D> src_tex;
            UINT sub_idx = 0;
            if (SUCCEEDED(dxgi_buf->GetResource(IID_PPV_ARGS(&src_tex))) && src_tex &&
                SUCCEEDED(dxgi_buf->GetSubresourceIndex(&sub_idx))) {
                D3D11_TEXTURE2D_DESC desc{};
                src_tex->GetDesc(&desc);
                const int w = (std::min)(frame_w, static_cast<int>(desc.Width));
                const int h = (std::min)(frame_h, static_cast<int>(desc.Height));
                if (auto pooled = texture_pool->Acquire(w, h)) {
                    D3D11_BOX box{0, 0, 0, static_cast<UINT>(w), static_cast<UINT>(h), 1};
                    {
                        std::lock_guard<std::mutex> ctx_lock(*shared_dev->context_mutex);
                        shared_dev->context->CopySubresourceRegion(
                            pooled->texture(), 0, 0, 0, 0, src_tex.Get(), sub_idx, &box);
                        shared_dev->context->Flush();
                    }
                    VideoFrame gpu_frame(
                        webrtc::scoped_refptr<webrtc::VideoFrameBuffer>(pooled.get()),
                        VideoBufferType::NV12);
                    sink->captureFrame(gpu_frame, opts);
                    continue;
                }
            }
        }

        // Direct CPU NV12 path when camera driver returns a system-memory buffer.
        if (frame_w > 0 && frame_h > 0) {
            auto nv12 = webrtc::NV12Buffer::Create(frame_w, frame_h);
            if (!nv12) continue;
            Microsoft::WRL::ComPtr<IMF2DBuffer> buf2d;
            bool copied = false;
            if (SUCCEEDED(buf.As(&buf2d)) && buf2d) {
                BYTE* scan0 = nullptr;
                LONG pitch = 0;
                if (SUCCEEDED(buf2d->Lock2D(&scan0, &pitch))) {
                    struct ScopedUnlock2D {
                        IMF2DBuffer* b;
                        ~ScopedUnlock2D() { if (b) (void)b->Unlock2D(); }
                    } unlock_guard{buf2d.Get()};
                    const int uv_h = (frame_h + 1) / 2;
                    const size_t y_row_bytes = static_cast<size_t>(frame_w);
                    const size_t uv_row_bytes = static_cast<size_t>((frame_w + 1) / 2) * 2u;
                    if (scan0 && pitch > 0 &&
                        static_cast<size_t>(pitch) >= y_row_bytes &&
                        static_cast<size_t>(pitch) >= uv_row_bytes &&
                        static_cast<size_t>(nv12->StrideY()) >= y_row_bytes &&
                        static_cast<size_t>(nv12->StrideUV()) >= uv_row_bytes) {
                        const size_t stride = static_cast<size_t>(pitch);
                        for (int row = 0; row < frame_h; ++row) {
                            std::memcpy(nv12->MutableDataY() + static_cast<size_t>(row) * nv12->StrideY(),
                                        scan0 + static_cast<size_t>(row) * stride,
                                        y_row_bytes);
                        }
                        const BYTE* uv_src = scan0 + static_cast<size_t>(frame_h) * stride;
                        for (int row = 0; row < uv_h; ++row) {
                            std::memcpy(nv12->MutableDataUV() + static_cast<size_t>(row) * nv12->StrideUV(),
                                        uv_src + static_cast<size_t>(row) * stride,
                                        uv_row_bytes);
                        }
                        copied = true;
                    }
                }
            } else {
                BYTE* raw = nullptr;
                DWORD cur_len = 0;
                if (SUCCEEDED(buf->Lock(&raw, nullptr, &cur_len))) {
                    struct ScopedUnlock {
                        IMFMediaBuffer* b;
                        ~ScopedUnlock() { if (b) (void)b->Unlock(); }
                    } unlock_guard{buf.Get()};
                    const int uv_h = (frame_h + 1) / 2;
                    const size_t y_row_bytes = static_cast<size_t>(frame_w);
                    const size_t uv_row_bytes = static_cast<size_t>((frame_w + 1) / 2) * 2u;
                    const size_t y_bytes = y_row_bytes * static_cast<size_t>(frame_h);
                    const size_t uv_bytes = uv_row_bytes * static_cast<size_t>(uv_h);
                    if (raw && cur_len >= y_bytes + uv_bytes &&
                        static_cast<size_t>(nv12->StrideY()) >= y_row_bytes &&
                        static_cast<size_t>(nv12->StrideUV()) >= uv_row_bytes) {
                        for (int row = 0; row < frame_h; ++row) {
                            std::memcpy(nv12->MutableDataY() + static_cast<size_t>(row) * nv12->StrideY(),
                                        raw + static_cast<size_t>(row) * y_row_bytes,
                                        y_row_bytes);
                        }
                        const BYTE* uv_src = raw + y_bytes;
                        for (int row = 0; row < uv_h; ++row) {
                            std::memcpy(nv12->MutableDataUV() + static_cast<size_t>(row) * nv12->StrideUV(),
                                        uv_src + static_cast<size_t>(row) * uv_row_bytes,
                                        uv_row_bytes);
                        }
                        copied = true;
                    }
                }
            }
            if (copied) {
                sink->captureFrame(VideoFrame::fromPooledNV12(std::move(nv12)), opts);
            }
        }
    }

    reader.Reset();
    opened_source.Close();
    if (texture_pool) {
        texture_pool->Clear();
        texture_pool.reset();
    }
    dxgi_manager.Reset();
    shared_dev.reset();
    if (mf_init) (void)MFShutdown();
    if (co_init) CoUninitialize();

    // Start() only schedules this worker. If opening the device, creating the
    // reader or negotiating NV12 failed, release MF before trying the same
    // request on DirectShow. Never switch backends after capture has begun.
    if (!ready && sink && !win::CameraInterfacePath(resolved_path).empty() &&
        !stop_requested_.load(std::memory_order_acquire)) {
        try {
            cfg.device_path = std::move(resolved_path);
            auto fallback = fallback_factory_();
            if (fallback && fallback->Init(cfg, sink) &&
                !stop_requested_.load(std::memory_order_acquire) && fallback->Start()) {
                fallback_ = std::move(fallback);
                return;
            }
            if (fallback) fallback->Stop();
        } catch (...) {
            // A graph owner can fail to start its thread. Do not let an
            // exception escape the capture worker.
        }
    }
    running_.store(false, std::memory_order_release);
}

} // namespace livekit
