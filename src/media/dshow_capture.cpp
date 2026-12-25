// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "dshow_capture.h"
#include "camera_device_path_win.h"
#include "dshow_graph_owner.h"
#include "dshow_enumerator.h"
#include "media_converters.h"
#include "libyuv/convert_argb.h"
#include "libyuv/convert_from_argb.h"
#include "libyuv/planar_functions.h"
#include "rtc_base/ref_counted_object.h"
#include <windows.h>
#include <dvdmedia.h>
#include <wrl/implements.h>
#include <spdlog/spdlog.h>
#include <chrono>
#include <iostream>
#include <atomic>
#include <algorithm>
#include <limits>
#include <tuple>

using Microsoft::WRL::ComPtr;

namespace livekit {

#ifndef __ISampleGrabberCB_INTERFACE_DEFINED__
#define __ISampleGrabberCB_INTERFACE_DEFINED__
MIDL_INTERFACE("0579154A-2B53-4994-B0D0-E773148EFF85")
ISampleGrabberCB : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE SampleCB(double SampleTime, IMediaSample* pSample) = 0;
    virtual HRESULT STDMETHODCALLTYPE BufferCB(double SampleTime, BYTE* pBuffer, long BufferLen) = 0;
};
#endif

#ifndef __ISampleGrabber_INTERFACE_DEFINED__
#define __ISampleGrabber_INTERFACE_DEFINED__
MIDL_INTERFACE("6B652FFF-11FE-4fce-92AD-0266B5D7C78F")
ISampleGrabber : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL OneShot) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE* pType) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE* pType) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL BufferThem) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long* pBufferSize, long* pBuffer) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample** ppSample) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetCallback(ISampleGrabberCB* pCallback, long WhichMethodToCallback) = 0;
};
#endif

static const CLSID CLSID_SampleGrabber_Local =
    { 0xC1F400A0, 0x3F08, 0x11d3, { 0x9F, 0x0B, 0x00, 0x60, 0x08, 0x03, 0x9E, 0x37 } };
static const CLSID CLSID_NullRenderer_Local =
    { 0xC1F400A4, 0x3F08, 0x11d3, { 0x9F, 0x0B, 0x00, 0x60, 0x08, 0x03, 0x9E, 0x37 } };

class DShowSampleGrabberCallback : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    ISampleGrabberCB>
{
public:
    explicit DShowSampleGrabberCallback(std::weak_ptr<DShowVideoCapture> parent)
        : parent_(parent) {}

    STDMETHODIMP SampleCB(double /*SampleTime*/, IMediaSample* /*pSample*/) override {
        return S_OK;
    }

    STDMETHODIMP BufferCB(double SampleTime, BYTE* pBuffer, long BufferLen) override {
        if (auto p = parent_.lock()) {
            p->OnRawFrameReceived(SampleTime, pBuffer, BufferLen);
        }
        return S_OK;
    }

private:
    std::weak_ptr<DShowVideoCapture> parent_;
};

static void FreeMediaType(AM_MEDIA_TYPE& mt) {
    if (mt.cbFormat != 0) {
        CoTaskMemFree(mt.pbFormat);
        mt.cbFormat = 0;
        mt.pbFormat = nullptr;
    }
    if (mt.pUnk != nullptr) {
        mt.pUnk->Release();
        mt.pUnk = nullptr;
    }
}

namespace {
struct MediaTypeDeleter {
    void operator()(AM_MEDIA_TYPE* type) const {
        if (!type) return;
        FreeMediaType(*type);
        CoTaskMemFree(type);
    }
};
using OwnedMediaType = std::unique_ptr<AM_MEDIA_TYPE, MediaTypeDeleter>;

BITMAPINFOHEADER* BitmapHeader(const AM_MEDIA_TYPE& type) {
    if (!type.pbFormat || type.majortype != MEDIATYPE_Video) return nullptr;
    if (type.formattype == FORMAT_VideoInfo && type.cbFormat >= sizeof(VIDEOINFOHEADER))
        return &reinterpret_cast<VIDEOINFOHEADER*>(type.pbFormat)->bmiHeader;
    if (type.formattype == FORMAT_VideoInfo2 && type.cbFormat >= sizeof(VIDEOINFOHEADER2))
        return &reinterpret_cast<VIDEOINFOHEADER2*>(type.pbFormat)->bmiHeader;
    return nullptr;
}

REFERENCE_TIME* FrameInterval(const AM_MEDIA_TYPE& type) {
    if (!BitmapHeader(type)) return nullptr;
    if (type.formattype == FORMAT_VideoInfo)
        return &reinterpret_cast<VIDEOINFOHEADER*>(type.pbFormat)->AvgTimePerFrame;
    return &reinterpret_cast<VIDEOINFOHEADER2*>(type.pbFormat)->AvgTimePerFrame;
}

bool ValidDimensions(const BITMAPINFOHEADER* bitmap) {
    return bitmap && bitmap->biWidth > 0 && bitmap->biHeight != 0 &&
        bitmap->biHeight != (std::numeric_limits<LONG>::min)() &&
        int64_t(bitmap->biWidth) * std::abs(int64_t(bitmap->biHeight)) <=
            (std::numeric_limits<int>::max)() / 4;
}
} // namespace

DShowPixelFormat DShowVideoCapture::ConfigureCaptureFormat(IAMStreamConfig* stream_config) {
    int count = 0, size = 0;
    if (FAILED(stream_config->GetNumberOfCapabilities(&count, &size)) ||
        size < int(sizeof(VIDEO_STREAM_CONFIG_CAPS))) return DShowPixelFormat::Unknown;

    struct Candidate {
        OwnedMediaType type;
        std::tuple<int64_t, bool, int64_t> rank;
    };
    std::vector<Candidate> candidates;
    std::vector<BYTE> caps_buffer(size);
    for (int i = 0; i < count; ++i) {
        AM_MEDIA_TYPE* raw = nullptr;
        const auto hr = stream_config->GetStreamCaps(i, &raw, caps_buffer.data());
        OwnedMediaType type(raw);
        if (FAILED(hr) || !type) continue;
        const auto* bitmap = BitmapHeader(*type);
        if (!ValidDimensions(bitmap)) continue;
        const auto* caps = reinterpret_cast<const VIDEO_STREAM_CONFIG_CAPS*>(caps_buffer.data());
        auto* interval = FrameInterval(*type);
        const auto requested_interval = config_.fps > 0 ? 10000000LL / config_.fps : *interval;
        if (caps->MinFrameInterval > 0 && caps->MaxFrameInterval >= caps->MinFrameInterval)
            *interval = std::clamp<REFERENCE_TIME>(requested_interval, caps->MinFrameInterval, caps->MaxFrameInterval);
        const auto distance = std::abs(int64_t(bitmap->biWidth) - config_.width) +
            std::abs(std::abs(int64_t(bitmap->biHeight)) - config_.height);
        const bool different_format = config_.preferred_format != DShowPixelFormat::Unknown &&
            MediaConverters::SubtypeToPixelFormat(type->subtype) != config_.preferred_format;
        candidates.push_back({std::move(type), {distance, different_format, std::abs(*interval - requested_interval)}});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.rank < b.rank; });
    for (const auto& candidate : candidates) {
        // Use the device's complete media type. Rewriting only width/height or
        // subtype can make virtual cameras stretch pixels into an invented mode.
        const auto hr = stream_config->SetFormat(candidate.type.get());
        if (SUCCEEDED(hr)) {
            const auto* bitmap = BitmapHeader(*candidate.type);
            spdlog::info("[DShowVideoCapture] Requested {}x{}, selected supported {}x{} ({})",
                config_.width, config_.height, bitmap->biWidth, std::abs(bitmap->biHeight),
                MediaConverters::PixelFormatToString(MediaConverters::SubtypeToPixelFormat(candidate.type->subtype)));
            return MediaConverters::SubtypeToPixelFormat(candidate.type->subtype);
        }
        spdlog::warn("[DShowVideoCapture] Supported format rejected, hr=0x{:08x}", static_cast<uint32_t>(hr));
    }
    // Leave the driver default intact when none of its advertised modes works.
    return DShowPixelFormat::Unknown;
}

GUID DShowVideoCapture::CaptureSinkSubtype(DShowPixelFormat source, DShowPixelFormat preferred) {
    const auto supported = [](DShowPixelFormat format) {
        return format == DShowPixelFormat::NV12 || format == DShowPixelFormat::YUY2 ||
            format == DShowPixelFormat::RGB24 || format == DShowPixelFormat::ARGB32;
    };
    // preferred_format ranks camera modes; it is not a required decoder output.
    // In particular, the Windows MJPEG decoder cannot satisfy an NV12-only sink.
    // RGB24 lets intelligent connect insert a decoder for compressed sources.
    const auto sink = supported(source) ? source :
        (source == DShowPixelFormat::Unknown && supported(preferred)
            ? preferred : DShowPixelFormat::RGB24);
    return MediaConverters::PixelFormatToSubtype(sink);
}

bool DShowVideoCapture::ApplyConnectedFormat(const AM_MEDIA_TYPE& type) {
    const auto* bitmap = BitmapHeader(type);
    if (!ValidDimensions(bitmap)) return false;
    const auto format = MediaConverters::SubtypeToPixelFormat(type.subtype);
    if (format != DShowPixelFormat::NV12 && format != DShowPixelFormat::YUY2 &&
        format != DShowPixelFormat::RGB24 && format != DShowPixelFormat::ARGB32) return false;
    const int width = bitmap->biWidth, height = std::abs(bitmap->biHeight);
    if ((format == DShowPixelFormat::NV12 || format == DShowPixelFormat::YUY2 ||
         config_.output_format == VideoBufferType::NV12) && ((width & 1) || (height & 1))) return false;
    actual_width_ = width;
    actual_height_ = height;
    negotiated_format_ = format;
    // YUV formats are top-down regardless of the sign of biHeight.
    const bool rgb = format == DShowPixelFormat::RGB24 || format == DShowPixelFormat::ARGB32;
    flip_vertically_ = (rgb && bitmap->biHeight > 0) ^ config_.flip_vertically;
    return true;
}

std::shared_ptr<DShowVideoCapture> DShowVideoCapture::Create() {
    return std::make_shared<DShowVideoCapture>();
}

DShowVideoCapture::DShowVideoCapture()
    : graph_owner_(std::make_unique<DShowGraphOwner>([this] {
          StopOnGraphThread();
      })) {}

DShowVideoCapture::~DShowVideoCapture() {
    // The owner's finalizer releases every COM member on its creating thread,
    // including partially built graphs left by an exceptional Start operation.
    graph_owner_.reset();
}

double DShowVideoCapture::GetActualFps() const noexcept {
    auto frames = captured_frames_count_.load();
    if (frames == 0) return 0.0;
    auto now = std::chrono::steady_clock::now();
    auto elapsed_sec = std::chrono::duration_cast<std::chrono::duration<double>>(now - start_time_).count();
    return elapsed_sec > 0.001 ? (frames / elapsed_sec) : 0.0;
}

DShowCaptureConfig DShowVideoCapture::GetConfig() const {
    std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(state_mutex_));
    return config_;
}

bool DShowVideoCapture::Init(const DShowCaptureConfig& config, std::shared_ptr<VideoSource> video_source) {
    return graph_owner_->Invoke([this, config, video_source = std::move(video_source)] {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (is_running_.load()) {
            spdlog::warn("[DShowVideoCapture] Cannot Init while running. Call Stop() first.");
            return false;
        }
        config_ = config;
        video_source_ = video_source;
        actual_width_ = 0;
        actual_height_ = 0;
        flip_vertically_ = config.flip_vertically;
        return true;
    });
}

static ComPtr<IPin> GetFilterPin(IBaseFilter* filter, PIN_DIRECTION dir) {
    if (!filter) return nullptr;
    ComPtr<IEnumPins> enum_pins;
    if (FAILED(filter->EnumPins(&enum_pins)) || !enum_pins) return nullptr;
    ComPtr<IPin> pin;
    while (enum_pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_DIRECTION cur_dir;
        if (SUCCEEDED(pin->QueryDirection(&cur_dir)) && cur_dir == dir) {
            return pin;
        }
        pin.Reset();
    }
    return nullptr;
}

bool DShowVideoCapture::BuildFilterGraph() {
    TeardownFilterGraph();

    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&graph_builder_));
    if (FAILED(hr) || !graph_builder_) {
        spdlog::error("[DShowVideoCapture] Failed to create FilterGraph, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = CoCreateInstance(CLSID_CaptureGraphBuilder2, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&capture_graph_builder_));
    if (FAILED(hr) || !capture_graph_builder_) {
        spdlog::error("[DShowVideoCapture] Failed to create CaptureGraphBuilder2, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = capture_graph_builder_->SetFiltergraph(graph_builder_.Get());
    if (FAILED(hr)) return false;

    // Locate the target video input device Filter
    ComPtr<ICreateDevEnum> dev_enum;
    hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&dev_enum));
    if (FAILED(hr) || !dev_enum) return false;

    ComPtr<IEnumMoniker> enum_moniker;
    hr = dev_enum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enum_moniker, 0);
    if (hr != S_OK || !enum_moniker) {
        spdlog::warn("[DShowVideoCapture] No video capture devices found.");
        return false;
    }

    ComPtr<IMoniker> moniker;
    while (enum_moniker->Next(1, &moniker, nullptr) == S_OK) {
        ComPtr<IPropertyBag> prop_bag;
        if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&prop_bag))) && prop_bag) {
            VARIANT var_name, var_path;
            VariantInit(&var_name);
            VariantInit(&var_path);

            std::string cur_name, cur_path;
            if (SUCCEEDED(prop_bag->Read(L"FriendlyName", &var_name, nullptr)) && var_name.vt == VT_BSTR) {
                int len = WideCharToMultiByte(CP_UTF8, 0, var_name.bstrVal, -1, nullptr, 0, nullptr, nullptr);
                cur_name.resize(len - 1);
                WideCharToMultiByte(CP_UTF8, 0, var_name.bstrVal, -1, &cur_name[0], len, nullptr, nullptr);
                VariantClear(&var_name);
            }
            if (SUCCEEDED(prop_bag->Read(L"DevicePath", &var_path, nullptr)) && var_path.vt == VT_BSTR) {
                int len = WideCharToMultiByte(CP_UTF8, 0, var_path.bstrVal, -1, nullptr, 0, nullptr, nullptr);
                cur_path.resize(len - 1);
                WideCharToMultiByte(CP_UTF8, 0, var_path.bstrVal, -1, &cur_path[0], len, nullptr, nullptr);
                VariantClear(&var_path);
            }

            if (cur_path.empty()) {
                LPOLESTR display_name = nullptr;
                if (SUCCEEDED(moniker->GetDisplayName(nullptr, nullptr, &display_name)) && display_name) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, display_name, -1, nullptr, 0, nullptr, nullptr);
                    cur_path.resize(len - 1);
                    WideCharToMultiByte(CP_UTF8, 0, display_name, -1, &cur_path[0], len, nullptr, nullptr);
                    CoTaskMemFree(display_name);
                }
            }

            const bool matches = !win::CameraInterfacePath(config_.device_path).empty()
                ? win::SameCameraInterface(cur_path, config_.device_path)
                : config_.device_path.empty() || cur_path == config_.device_path || cur_name == config_.device_path;
            if (matches) {
                hr = moniker->BindToObject(nullptr, nullptr, IID_PPV_ARGS(&source_filter_));
                moniker.Reset();
                break;
            }
        }
        moniker.Reset();
    }

    if (!source_filter_) {
        spdlog::error("[DShowVideoCapture] Device not found (device={})",
                      config_.device_path.empty() ? "default" : "selected");
        return false;
    }

    hr = graph_builder_->AddFilter(source_filter_.Get(), L"Video Capture Source");
    if (FAILED(hr)) return false;

    // Try configuring the requested resolution and frame rate on the Source Filter's output Pin
    ComPtr<IAMStreamConfig> stream_config;
    hr = capture_graph_builder_->FindInterface(&PIN_CATEGORY_CAPTURE, &MEDIATYPE_Video,
                                               source_filter_.Get(), IID_PPV_ARGS(&stream_config));
    if (FAILED(hr) || !stream_config) {
        capture_graph_builder_->FindInterface(&PIN_CATEGORY_PREVIEW, &MEDIATYPE_Video,
                                              source_filter_.Get(), IID_PPV_ARGS(&stream_config));
    }
    if (!stream_config) {
        auto src_out_pin = GetFilterPin(source_filter_.Get(), PINDIR_OUTPUT);
        if (src_out_pin) {
            src_out_pin.As(&stream_config);
        }
    }

    const auto source_format = stream_config ? ConfigureCaptureFormat(stream_config.Get())
                                            : DShowPixelFormat::Unknown;

    DShowEnumerator::PinLoadedKswdmcapModule();

    // Create the SampleGrabber Filter
    hr = CoCreateInstance(CLSID_SampleGrabber_Local, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&grabber_filter_));
    if (FAILED(hr) || !grabber_filter_) {
        spdlog::error("[DShowVideoCapture] Failed to create SampleGrabber, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = graph_builder_->AddFilter(grabber_filter_.Get(), L"Sample Grabber");
    if (FAILED(hr)) return false;

    ComPtr<ISampleGrabber> sample_grabber;
    hr = grabber_filter_.As(&sample_grabber);
    if (FAILED(hr) || !sample_grabber) return false;

    AM_MEDIA_TYPE grabber_mt;
    ZeroMemory(&grabber_mt, sizeof(AM_MEDIA_TYPE));
    grabber_mt.majortype = MEDIATYPE_Video;
    grabber_mt.subtype = CaptureSinkSubtype(source_format, config_.preferred_format);
    grabber_mt.formattype = GUID_NULL;

    hr = sample_grabber->SetMediaType(&grabber_mt);
    if (FAILED(hr)) {
        spdlog::error("[DShowVideoCapture] SampleGrabber media type rejected, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }
    sample_grabber->SetBufferSamples(FALSE);
    sample_grabber->SetOneShot(FALSE);

    grabber_callback_ = Microsoft::WRL::Make<DShowSampleGrabberCallback>(weak_from_this());
    sample_grabber->SetCallback(grabber_callback_.Get(), 1); // 1 = BufferCB

    // Create the NullRenderer Filter
    hr = CoCreateInstance(CLSID_NullRenderer_Local, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&null_renderer_));
    if (FAILED(hr) || !null_renderer_) {
        spdlog::error("[DShowVideoCapture] Failed to create NullRenderer, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = graph_builder_->AddFilter(null_renderer_.Get(), L"Null Renderer");
    if (FAILED(hr)) return false;

    // Intelligently connect the Filter graph pipeline:
    // Option 1: Try standard RenderStream (PIN_CATEGORY_CAPTURE)
    hr = capture_graph_builder_->RenderStream(
        &PIN_CATEGORY_CAPTURE,
        &MEDIATYPE_Video,
        source_filter_.Get(),
        grabber_filter_.Get(),
        null_renderer_.Get()
    );

    // Option 2: Try standard RenderStream (PIN_CATEGORY_PREVIEW)
    if (FAILED(hr)) {
        hr = capture_graph_builder_->RenderStream(
            &PIN_CATEGORY_PREVIEW,
            &MEDIATYPE_Video,
            source_filter_.Get(),
            grabber_filter_.Get(),
            null_renderer_.Get()
        );
    }

    // Option 3: Try RenderStream without a category
    if (FAILED(hr)) {
        hr = capture_graph_builder_->RenderStream(
            nullptr,
            &MEDIATYPE_Video,
            source_filter_.Get(),
            grabber_filter_.Get(),
            null_renderer_.Get()
        );
    }

    // Option 4: Direct intelligent Pin connection via IGraphBuilder::Connect (for virtual drivers such as OBS Virtual Camera)
    if (FAILED(hr)) {
        auto src_out = GetFilterPin(source_filter_.Get(), PINDIR_OUTPUT);
        auto grab_in = GetFilterPin(grabber_filter_.Get(), PINDIR_INPUT);
        auto grab_out = GetFilterPin(grabber_filter_.Get(), PINDIR_OUTPUT);
        auto null_in = GetFilterPin(null_renderer_.Get(), PINDIR_INPUT);

        if (src_out && grab_in && grab_out && null_in) {
            hr = graph_builder_->Connect(src_out.Get(), grab_in.Get());
            if (SUCCEEDED(hr)) {
                hr = graph_builder_->Connect(grab_out.Get(), null_in.Get());
            }
        }
    }

    if (FAILED(hr)) {
        spdlog::error("[DShowVideoCapture] RenderStream & Direct Connect failed, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    // Query the actual negotiated format and resolution
    AM_MEDIA_TYPE connected_mt;
    ZeroMemory(&connected_mt, sizeof(AM_MEDIA_TYPE));
    hr = sample_grabber->GetConnectedMediaType(&connected_mt);
    const bool valid_format = SUCCEEDED(hr) && ApplyConnectedFormat(connected_mt);
    FreeMediaType(connected_mt);
    if (!valid_format) {
        spdlog::error("[DShowVideoCapture] Invalid or unsupported connected media type");
        return false;
    }
    spdlog::info("[DShowVideoCapture] Connected {}x{} ({})", actual_width_, actual_height_,
        MediaConverters::PixelFormatToString(negotiated_format_));

    graph_builder_.As(&media_control_);
    graph_builder_.As(&media_event_);

    // Critical fix: disable the reference clock (SetSyncSource(nullptr))
    // Virtual cameras (OBS Virtual Camera) and live capture sources timestamp frames from system uptime (e.g., 200,000+ seconds).
    // With the default DirectShow clock enabled, NullRenderer waits for the clock to catch up to the timestamp, hanging permanently after frame 1!
    ComPtr<IMediaFilter> media_filter;
    if (SUCCEEDED(graph_builder_.As(&media_filter)) && media_filter) {
        media_filter->SetSyncSource(nullptr);
    }

    return true;
}

void DShowVideoCapture::TeardownFilterGraph() {
    if (media_control_) {
        media_control_->Stop();
    }
    media_control_.Reset();
    media_event_.Reset();
    null_renderer_.Reset();
    grabber_filter_.Reset();
    source_filter_.Reset();
    graph_builder_.Reset();
    capture_graph_builder_.Reset();
    grabber_callback_.Reset();
    for (auto& slot : nv12_pool_) {
        slot = nullptr;
    }
}

bool DShowVideoCapture::Start() {
    return graph_owner_->Invoke([this] {
        try {
            return StartOnGraphThread();
        } catch (...) {
            StopOnGraphThread();
            throw;
        }
    });
}

bool DShowVideoCapture::StartOnGraphThread() {
    if (is_running_.load()) return true;
    if (FAILED(graph_owner_->comResult())) {
        spdlog::error("[DShowVideoCapture] Graph owner COM initialization failed.");
        return false;
    }

    if (!BuildFilterGraph()) {
        spdlog::error("[DShowVideoCapture] BuildFilterGraph failed.");
        TeardownFilterGraph();
        return false;
    }

    if (media_control_) {
        // Ensure the reference clock is completely disabled before Run
        ComPtr<IMediaFilter> media_filter;
        if (SUCCEEDED(graph_builder_.As(&media_filter)) && media_filter) {
            media_filter->SetSyncSource(nullptr);
        }
        HRESULT hr = media_control_->Run();
        if (FAILED(hr)) {
            spdlog::error("[DShowVideoCapture] MediaControl->Run() failed, hr=0x{:08x}", static_cast<uint32_t>(hr));
            TeardownFilterGraph();
            return false;
        }
    }

    start_time_ = std::chrono::steady_clock::now();
    captured_frames_count_.store(0);
    is_running_.store(true);
    return true;
}

void DShowVideoCapture::Stop() {
    graph_owner_->Invoke([this] { StopOnGraphThread(); });
}

void DShowVideoCapture::StopOnGraphThread() {
    TeardownFilterGraph();
    is_running_.store(false);
}

void DShowVideoCapture::OnRawFrameReceived(double sample_time, const uint8_t* buffer, long buffer_len) {
    if (!buffer || buffer_len <= 0 || !video_source_) return;

    int w = actual_width_;
    int h = actual_height_;
    if (w <= 0 || h <= 0) return;

    size_t row_bytes = 0, stride = 0, required = 0;
    switch (negotiated_format_) {
        case DShowPixelFormat::NV12:
            required = size_t(w) * size_t(h) +
                       ((size_t(w) + 1u) / 2u) * 2u * ((size_t(h) + 1u) / 2u);
            break;
        case DShowPixelFormat::YUY2:
            row_bytes = stride = ((size_t(w) + 1u) / 2u) * 4u;
            break;
        case DShowPixelFormat::RGB24: row_bytes = size_t(w) * 3; stride = (row_bytes + 3) & ~size_t(3); break;
        case DShowPixelFormat::ARGB32: row_bytes = stride = size_t(w) * 4; break;
        default: return;
    }
    if (stride) required = stride * h;
    if (size_t(buffer_len) < required) return;
    if (config_.output_format != VideoBufferType::RGBA && config_.output_format != VideoBufferType::NV12) return;
    // RGB DIB rows may include padding; the converters consume packed rows.
    std::vector<uint8_t> packed;
    if (stride != row_bytes) {
        packed.resize(row_bytes * h);
        for (int y = 0; y < h; ++y)
            std::memcpy(packed.data() + y * row_bytes, buffer + y * stride, row_bytes);
        buffer = packed.data();
    }

    // Output target VideoFrame
    VideoFrame frame;
    if (config_.output_format == VideoBufferType::RGBA) {
        frame = VideoFrame::createUninit(w, h, VideoBufferType::RGBA);
        uint8_t* dst_rgba = frame.data();

        switch (negotiated_format_) {
            case DShowPixelFormat::YUY2:
                MediaConverters::ConvertYUY2ToRGBA(buffer, dst_rgba, w, h, flip_vertically_);
                break;
            case DShowPixelFormat::NV12:
                MediaConverters::ConvertNV12ToRGBA(buffer, dst_rgba, w, h, flip_vertically_);
                break;
            case DShowPixelFormat::RGB24:
                MediaConverters::ConvertRGB24ToRGBA(buffer, dst_rgba, w, h, flip_vertically_);
                break;
            case DShowPixelFormat::ARGB32:
                MediaConverters::ConvertARGB32ToRGBA(buffer, dst_rgba, w, h, flip_vertically_);
                break;
            default:
                return;
        }
    } else if (config_.output_format == VideoBufferType::NV12) {
        webrtc::scoped_refptr<webrtc::NV12Buffer> nv12_buffer;
        for (auto& slot : nv12_pool_) {
            if (slot && slot->width() == w && slot->height() == h &&
                static_cast<const webrtc::RefCountedObject<webrtc::NV12Buffer>*>(slot.get())->HasOneRef()) {
                nv12_buffer = slot;
                break;
            }
        }
        if (!nv12_buffer) {
            nv12_buffer = webrtc::NV12Buffer::Create(w, h);
            for (auto& slot : nv12_pool_) {
                if (!slot || slot->width() != w || slot->height() != h ||
                    static_cast<const webrtc::RefCountedObject<webrtc::NV12Buffer>*>(slot.get())->HasOneRef()) {
                    slot = nv12_buffer;
                    break;
                }
            }
        }
        uint8_t* dst_y = nv12_buffer->MutableDataY();
        uint8_t* dst_uv = nv12_buffer->MutableDataUV();
        const int y_stride = nv12_buffer->StrideY();
        const int uv_stride = nv12_buffer->StrideUV();

        if (negotiated_format_ == DShowPixelFormat::NV12) {
            const int src_uv_stride = ((w + 1) / 2) * 2;
            libyuv::NV12Copy(buffer, w, buffer + static_cast<size_t>(w) * static_cast<size_t>(h), src_uv_stride,
                             dst_y, y_stride, dst_uv, uv_stride, w, h);
        } else if (negotiated_format_ == DShowPixelFormat::YUY2) {
            const int src_yuy2_stride = ((w + 1) / 2) * 4;
            libyuv::YUY2ToNV12(buffer, src_yuy2_stride, dst_y, y_stride, dst_uv, uv_stride, w, h);
        } else if (negotiated_format_ == DShowPixelFormat::ARGB32) {
            const int src_height = flip_vertically_ ? -h : h;
            libyuv::ARGBToNV12(buffer, w * 4, dst_y, y_stride, dst_uv, uv_stride, w, src_height);
        } else if (negotiated_format_ == DShowPixelFormat::RGB24) {
            std::vector<uint8_t> temp_argb(static_cast<size_t>(w) * h * 4);
            const int src_height = flip_vertically_ ? -h : h;
            libyuv::RGB24ToARGB(buffer, w * 3, temp_argb.data(), w * 4, w, src_height);
            libyuv::ARGBToNV12(temp_argb.data(), w * 4, dst_y, y_stride, dst_uv, uv_stride, w, h);
        } else {
            return;
        }
        frame = VideoFrame::fromPooledNV12(std::move(nv12_buffer));
    }

    VideoCaptureOptions options;
    options.timestamp_us = static_cast<int64_t>(sample_time * 1000000.0);
    if (options.timestamp_us <= 0) {
        options.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    options.rotation = VideoRotation::VIDEO_ROTATION_0;

    captured_frames_count_.fetch_add(1);
    video_source_->captureFrame(frame, options);
}

} // namespace livekit
