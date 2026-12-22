// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/win/d3d11va_video_decoder.h"

#include "media/d3d11_nv12_frame_buffer.h"
#include "platform/win/shared_d3d11_device_manager.h"
#include "rtc/svc_decoder_fallback.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>

#include <codecapi.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mftransform.h>
#include <wrl/client.h>

#include "api/video/nv12_buffer.h"
#include "api/video/video_frame.h"
#include "modules/video_coding/include/video_error_codes.h"

namespace livekit::win {
namespace {

// Matches WebRTC's software-rescue error code (-13) for decoder wrappers.
constexpr int32_t kSoftwareRescueCode = -13;

std::atomic<std::uint64_t> g_instances_created{0};
std::atomic<std::uint64_t> g_frames_decoded_gpu{0};
std::atomic<std::uint64_t> g_software_rescues{0};
std::atomic<std::uint64_t> g_tdr_recoveries{0};

bool EqualsIgnoreCase(const char* a, const char* b) noexcept {
    if (!a || !b) return false;
    return _stricmp(a, b) == 0;
}

bool FormatToMfSubtype(const webrtc::SdpVideoFormat& format, GUID* out_subtype) noexcept {
    if (!out_subtype) return false;
    if (EqualsIgnoreCase(format.name.c_str(), "H264")) {
        *out_subtype = MFVideoFormat_H264;
        return true;
    }
    if (EqualsIgnoreCase(format.name.c_str(), "H265")) {
        *out_subtype = MFVideoFormat_HEVC;
        return true;
    }
    if (EqualsIgnoreCase(format.name.c_str(), "VP9")) {
        *out_subtype = MFVideoFormat_VP90;
        return true;
    }
    if (EqualsIgnoreCase(format.name.c_str(), "AV1")) {
        *out_subtype = MFVideoFormat_AV1;
        return true;
    }
    return false;
}

bool EnsureMfStarted() noexcept {
    static const bool started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    return started;
}

struct ActivatedHardwareMft {
    Microsoft::WRL::ComPtr<IMFTransform> mft;
    Microsoft::WRL::ComPtr<IMFActivate> activate;
};

void ShutdownHardwareMft(
    Microsoft::WRL::ComPtr<IMFTransform>& mft,
    Microsoft::WRL::ComPtr<IMFActivate>& activate) noexcept {
    if (mft) {
        (void)mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        (void)mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        (void)mft->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, 0);
        Microsoft::WRL::ComPtr<IMFShutdown> shutdown;
        if (SUCCEEDED(mft.As(&shutdown)) && shutdown) {
            (void)shutdown->Shutdown();
        }
        mft.Reset();
    }
    if (activate) {
        (void)activate->ShutdownObject();
        activate.Reset();
    }
}

ActivatedHardwareMft ActivateHardwareMft(const GUID& input_subtype) {
    if (!EnsureMfStarted()) return {};
    MFT_REGISTER_TYPE_INFO in_info{MFMediaType_Video, input_subtype};
    MFT_REGISTER_TYPE_INFO out_info{MFMediaType_Video, MFVideoFormat_NV12};
    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    const HRESULT hr = MFTEnumEx(
        MFT_CATEGORY_VIDEO_DECODER,
        MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
        &in_info,
        &out_info,
        &activates,
        &count);
    if (FAILED(hr) || !activates || count == 0) {
        if (activates) CoTaskMemFree(activates);
        return {};
    }

    ActivatedHardwareMft result;
    for (UINT32 i = 0; i < count; ++i) {
        if (!result.mft && activates[i]) {
            Microsoft::WRL::ComPtr<IMFTransform> candidate;
            if (SUCCEEDED(activates[i]->ActivateObject(IID_PPV_ARGS(&candidate))) && candidate) {
                result.mft = std::move(candidate);
                result.activate = activates[i];
            }
        }
        if (activates[i]) {
            activates[i]->Release();
        }
    }
    CoTaskMemFree(activates);
    return result;
}

class D3d11VaVideoDecoder final : public webrtc::VideoDecoder {
public:
    D3d11VaVideoDecoder(webrtc::SdpVideoFormat format, GUID input_subtype)
        : format_(std::move(format)), input_subtype_(input_subtype) {
        g_instances_created.fetch_add(1, std::memory_order_relaxed);
    }

    ~D3d11VaVideoDecoder() override {
        Release();
    }

    bool Configure(const Settings& settings) override {
        std::lock_guard<std::mutex> lock(mutex_);
        ResetInternalLocked();

        if (!EnsureMfStarted()) {
            return false;
        }
        shared_dev_ = SharedD3d11DeviceManager::Instance().AcquireDefaultDevice();
        if (!shared_dev_ || !shared_dev_->device || !shared_dev_->context) {
            return false;
        }

        // Verify D3D11 video decoding interface on the shared device.
        Microsoft::WRL::ComPtr<ID3D11VideoDevice> video_dev;
        if (FAILED(shared_dev_->device.As(&video_dev)) || !video_dev) {
            return false;
        }

        auto activated = ActivateHardwareMft(input_subtype_);
        mft_ = std::move(activated.mft);
        mft_activate_ = std::move(activated.activate);
        if (!mft_) {
            ShutdownHardwareMft(mft_, mft_activate_);
            return false;
        }

        UINT reset_token = 0;
        if (FAILED(MFCreateDXGIDeviceManager(&reset_token, &dxgi_manager_)) || !dxgi_manager_) {
            ResetInternalLocked();
            return false;
        }
        if (FAILED(dxgi_manager_->ResetDevice(shared_dev_->device.Get(), reset_token))) {
            ResetInternalLocked();
            return false;
        }

        // Check D3D11 awareness before binding the shared DXGI device manager.
        Microsoft::WRL::ComPtr<IMFAttributes> mft_attrs;
        if (SUCCEEDED(mft_->GetAttributes(&mft_attrs)) && mft_attrs) {
            UINT32 d3d11_aware = 0;
            if (FAILED(mft_attrs->GetUINT32(MF_SA_D3D11_AWARE, &d3d11_aware)) || d3d11_aware == 0) {
                ResetInternalLocked();
                return false;
            }
            (void)mft_attrs->SetUINT32(CODECAPI_AVLowLatencyMode, TRUE);
        }

        if (FAILED(mft_->ProcessMessage(
                MFT_MESSAGE_SET_D3D_MANAGER,
                reinterpret_cast<ULONG_PTR>(dxgi_manager_.Get())))) {
            ResetInternalLocked();
            return false;
        }

        const auto res = settings.max_render_resolution();
        width_ = (res.Valid() && res.Width() > 0) ? res.Width() : 1280;
        height_ = (res.Valid() && res.Height() > 0) ? res.Height() : 720;

        if (!ConfigureTypesLocked(width_, height_)) {
            ResetInternalLocked();
            return false;
        }

        if (FAILED(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0)) ||
            FAILED(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0))) {
            ResetInternalLocked();
            return false;
        }

        texture_pool_ = std::make_shared<D3d11Nv12TexturePool>(
            shared_dev_->device,
            shared_dev_->adapter_luid,
            shared_dev_->context_mutex);
        configured_ = true;
        return true;
    }

    int32_t Decode(const webrtc::EncodedImage& input_image, int64_t render_time_ms) override {
        (void)render_time_ms;
        std::lock_guard<std::mutex> lock(mutex_);
        if (!configured_ || !mft_ || !callback_ || !shared_dev_ || !shared_dev_->device) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }
        if (!input_image.data() || input_image.size() == 0) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }

        if (rtc::IsMultiSpatialLayerSvcFrame(CodecType(), input_image)) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            ResetInternalLocked();
            return kSoftwareRescueCode;
        }

        if (FAILED(shared_dev_->device->GetDeviceRemovedReason())) {
            SharedD3d11DeviceManager::Instance().ReportDeviceRemoved(
                shared_dev_->adapter_luid, shared_dev_->generation);
            g_tdr_recoveries.fetch_add(1, std::memory_order_relaxed);
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            ResetInternalLocked();
            return kSoftwareRescueCode;
        }

        Microsoft::WRL::ComPtr<IMFSample> in_sample;
        Microsoft::WRL::ComPtr<IMFMediaBuffer> in_buf;
        if (FAILED(MFCreateSample(&in_sample)) ||
            FAILED(MFCreateMemoryBuffer(static_cast<DWORD>(input_image.size()), &in_buf))) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            return kSoftwareRescueCode;
        }

        BYTE* dst = nullptr;
        DWORD max_len = 0;
        if (FAILED(in_buf->Lock(&dst, &max_len, nullptr)) || !dst || max_len < input_image.size()) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            return kSoftwareRescueCode;
        }
        std::memcpy(dst, input_image.data(), input_image.size());
        (void)in_buf->Unlock();
        (void)in_buf->SetCurrentLength(static_cast<DWORD>(input_image.size()));
        (void)in_sample->AddBuffer(in_buf.Get());
        if (next_sample_id_ <= 0 || next_sample_id_ > (std::numeric_limits<LONGLONG>::max)() / kSampleTimeStepHns) {
            next_sample_id_ = 1;
        }
        const LONGLONG sample_id = next_sample_id_ * kSampleTimeStepHns;
        ++next_sample_id_;
        if (FAILED(in_sample->SetSampleTime(sample_id))) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            return kSoftwareRescueCode;
        }
        if (input_image._frameType == webrtc::VideoFrameType::kVideoFrameKey) {
            (void)in_sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
        }

        HRESULT hr = mft_->ProcessInput(0, in_sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            if (!DrainOutputsLocked(input_image)) {
                g_software_rescues.fetch_add(1, std::memory_order_relaxed);
                return kSoftwareRescueCode;
            }
            hr = mft_->ProcessInput(0, in_sample.Get(), 0);
        }
        if (FAILED(hr)) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            return kSoftwareRescueCode;
        }
        PushPendingMetaLocked(sample_id, input_image);

        if (!DrainOutputsLocked(input_image)) {
            g_software_rescues.fetch_add(1, std::memory_order_relaxed);
            return kSoftwareRescueCode;
        }
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        std::lock_guard<std::mutex> lock(mutex_);
        callback_ = callback;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        std::lock_guard<std::mutex> lock(mutex_);
        ResetInternalLocked();
        return WEBRTC_VIDEO_CODEC_OK;
    }

    DecoderInfo GetDecoderInfo() const override {
        DecoderInfo info;
        info.implementation_name = "CohavoraD3D11VA_" + format_.name;
        info.is_hardware_accelerated = true;
        return info;
    }

private:
    webrtc::VideoCodecType CodecType() const noexcept {
        if (input_subtype_ == MFVideoFormat_VP90) return webrtc::kVideoCodecVP9;
        if (input_subtype_ == MFVideoFormat_AV1) return webrtc::kVideoCodecAV1;
        if (input_subtype_ == MFVideoFormat_H264) return webrtc::kVideoCodecH264;
        if (input_subtype_ == MFVideoFormat_HEVC) return webrtc::kVideoCodecH265;
        return webrtc::kVideoCodecGeneric;
    }

    bool ConfigureTypesLocked(int width, int height) {
        Microsoft::WRL::ComPtr<IMFMediaType> in_type;
        if (FAILED(MFCreateMediaType(&in_type)) || !in_type) return false;
        if (FAILED(in_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
            FAILED(in_type->SetGUID(MF_MT_SUBTYPE, input_subtype_)) ||
            FAILED(MFSetAttributeSize(in_type.Get(), MF_MT_FRAME_SIZE,
                                      static_cast<UINT32>(width), static_cast<UINT32>(height)))) {
            return false;
        }
        if (FAILED(mft_->SetInputType(0, in_type.Get(), 0))) {
            return false;
        }
        return SelectNv12OutputTypeLocked();
    }

    bool SelectNv12OutputTypeLocked() {
        for (DWORD idx = 0;; ++idx) {
            Microsoft::WRL::ComPtr<IMFMediaType> out_type;
            const HRESULT hr = mft_->GetOutputAvailableType(0, idx, &out_type);
            if (hr == MF_E_NO_MORE_TYPES) break;
            if (FAILED(hr) || !out_type) continue;
            GUID subtype{};
            if (SUCCEEDED(out_type->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == MFVideoFormat_NV12) {
                if (SUCCEEDED(mft_->SetOutputType(0, out_type.Get(), 0))) {
                    UINT32 w = 0, h = 0;
                    if (SUCCEEDED(MFGetAttributeSize(out_type.Get(), MF_MT_FRAME_SIZE, &w, &h)) && w > 0 && h > 0) {
                        crop_x_ = 0;
                        crop_y_ = 0;
                        width_ = static_cast<int>(w);
                        height_ = static_cast<int>(h);
                        MFVideoArea area{};
                        UINT32 cb = 0;
                        bool has_aperture =
                            SUCCEEDED(out_type->GetBlob(
                                MF_MT_MINIMUM_DISPLAY_APERTURE,
                                reinterpret_cast<UINT8*>(&area),
                                sizeof(area),
                                &cb)) &&
                            cb == sizeof(MFVideoArea);
                        if (!has_aperture) {
                            cb = 0;
                            has_aperture =
                                SUCCEEDED(out_type->GetBlob(
                                    MF_MT_GEOMETRIC_APERTURE,
                                    reinterpret_cast<UINT8*>(&area),
                                    sizeof(area),
                                    &cb)) &&
                                cb == sizeof(MFVideoArea);
                        }
                        if (has_aperture &&
                            area.Area.cx > 0 &&
                            area.Area.cy > 0 &&
                            area.OffsetX.value >= 0 &&
                            area.OffsetY.value >= 0 &&
                            area.OffsetX.value + area.Area.cx <= static_cast<LONG>(w) &&
                            area.OffsetY.value + area.Area.cy <= static_cast<LONG>(h)) {
                            crop_x_ = static_cast<int>(area.OffsetX.value) & ~1;
                            crop_y_ = static_cast<int>(area.OffsetY.value) & ~1;
                            width_ = static_cast<int>(area.Area.cx);
                            height_ = static_cast<int>(area.Area.cy);
                        }
                    }
                    return true;
                }
            }
        }
        return false;
    }

    bool DrainOutputsLocked(const webrtc::EncodedImage& meta_image) {
        for (int iter = 0; iter < 16; ++iter) {
            MFT_OUTPUT_DATA_BUFFER out_buf{};
            out_buf.dwStreamID = 0;
            DWORD status = 0;
            const HRESULT hr = mft_->ProcessOutput(0, 1, &out_buf, &status);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
                return true;
            }
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                if (!SelectNv12OutputTypeLocked()) return false;
                continue;
            }
            if (FAILED(hr) || !out_buf.pSample) {
                if (out_buf.pEvents) out_buf.pEvents->Release();
                return false;
            }
            Microsoft::WRL::ComPtr<IMFSample> sample;
            sample.Attach(out_buf.pSample);
            if (out_buf.pEvents) out_buf.pEvents->Release();
            const PendingFrameMeta meta = TakePendingMetaLocked(sample.Get(), meta_image);

            Microsoft::WRL::ComPtr<IMFMediaBuffer> media_buf;
            if (FAILED(sample->GetBufferByIndex(0, &media_buf)) || !media_buf) {
                continue;
            }

            webrtc::scoped_refptr<webrtc::VideoFrameBuffer> out_frame_buf;
            Microsoft::WRL::ComPtr<IMFDXGIBuffer> dxgi_buf;
            if (SUCCEEDED(media_buf.As(&dxgi_buf)) && dxgi_buf && texture_pool_) {
                Microsoft::WRL::ComPtr<ID3D11Texture2D> src_tex;
                UINT subresource_idx = 0;
                if (SUCCEEDED(dxgi_buf->GetResource(IID_PPV_ARGS(&src_tex))) && src_tex &&
                    SUCCEEDED(dxgi_buf->GetSubresourceIndex(&subresource_idx))) {
                    D3D11_TEXTURE2D_DESC desc{};
                    src_tex->GetDesc(&desc);
                    const int avail_w = (std::max)(0, static_cast<int>(desc.Width) - crop_x_);
                    const int avail_h = (std::max)(0, static_cast<int>(desc.Height) - crop_y_);
                    const int copy_w = (std::min)(width_, avail_w);
                    const int copy_h = (std::min)(height_, avail_h);
                    if (copy_w > 0 && copy_h > 0) {
                        if (auto pooled = texture_pool_->Acquire(copy_w, copy_h)) {
                            D3D11_BOX box{
                                static_cast<UINT>(crop_x_),
                                static_cast<UINT>(crop_y_),
                                0,
                                static_cast<UINT>(crop_x_ + copy_w),
                                static_cast<UINT>(crop_y_ + copy_h),
                                1};
                            {
                                std::lock_guard<std::mutex> ctx_lock(*shared_dev_->context_mutex);
                                shared_dev_->context->CopySubresourceRegion(
                                    pooled->texture(), 0, 0, 0, 0, src_tex.Get(), subresource_idx, &box);
                                shared_dev_->context->Flush();
                            }
                            out_frame_buf = std::move(pooled);
                            g_frames_decoded_gpu.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            }

            if (out_frame_buf && callback_) {
                webrtc::VideoFrame decoded = webrtc::VideoFrame::Builder()
                    .set_video_frame_buffer(std::move(out_frame_buf))
                    .set_rtp_timestamp(meta.rtp_timestamp)
                    .set_rotation(meta.rotation)
                    .set_ntp_time_ms(meta.ntp_time_ms)
                    .set_packet_infos(meta.packet_infos)
                    .build();
                callback_->Decoded(decoded);
            }
        }
        return true;
    }

    static constexpr std::size_t kMaxPendingMeta = 64;
    static constexpr LONGLONG kSampleTimeStepHns = 10000; // 1ms per monotonic sample id

    struct PendingFrameMeta {
        LONGLONG sample_id = 0;
        std::uint32_t rtp_timestamp = 0;
        webrtc::VideoRotation rotation = webrtc::kVideoRotation_0;
        std::int64_t ntp_time_ms = 0;
        webrtc::RtpPacketInfos packet_infos;
    };

    void PushPendingMetaLocked(LONGLONG sample_id, const webrtc::EncodedImage& image) {
        std::size_t target_idx = kMaxPendingMeta;
        std::size_t oldest_idx = 0;
        LONGLONG oldest_id = (std::numeric_limits<LONGLONG>::max)();
        for (std::size_t i = 0; i < kMaxPendingMeta; ++i) {
            if (pending_meta_[i].sample_id == 0) {
                if (target_idx == kMaxPendingMeta) {
                    target_idx = i;
                }
            } else if (pending_meta_[i].sample_id < oldest_id) {
                oldest_id = pending_meta_[i].sample_id;
                oldest_idx = i;
            }
        }
        if (target_idx == kMaxPendingMeta) {
            target_idx = oldest_idx;
        } else {
            ++pending_meta_count_;
        }
        pending_meta_[target_idx] = PendingFrameMeta{
            sample_id,
            image.RtpTimestamp(),
            image.rotation_,
            image.ntp_time_ms_,
            image.PacketInfos(),
        };
    }

    PendingFrameMeta TakePendingMetaLocked(
        IMFSample* sample,
        const webrtc::EncodedImage& fallback_image) {
        PendingFrameMeta fallback{
            0,
            fallback_image.RtpTimestamp(),
            fallback_image.rotation_,
            fallback_image.ntp_time_ms_,
            fallback_image.PacketInfos(),
        };
        if (!sample || pending_meta_count_ == 0) {
            return fallback;
        }
        LONGLONG out_ts = 0;
        const bool has_ts = SUCCEEDED(sample->GetSampleTime(&out_ts)) && out_ts > 0;
        if (has_ts) {
            for (std::size_t i = 0; i < kMaxPendingMeta; ++i) {
                if (pending_meta_[i].sample_id == out_ts) {
                    PendingFrameMeta matched = std::move(pending_meta_[i]);
                    pending_meta_[i] = {};
                    --pending_meta_count_;
                    return matched;
                }
            }
            return fallback;
        }
        // Driver omitted sample timestamp: only FIFO-pop when unambiguous.
        if (pending_meta_count_ == 1) {
            for (std::size_t i = 0; i < kMaxPendingMeta; ++i) {
                if (pending_meta_[i].sample_id != 0) {
                    PendingFrameMeta matched = std::move(pending_meta_[i]);
                    pending_meta_[i] = {};
                    pending_meta_count_ = 0;
                    return matched;
                }
            }
        }
        return fallback;
    }

    void ClearPendingMetaLocked() noexcept {
        for (auto& slot : pending_meta_) {
            slot = {};
        }
        pending_meta_count_ = 0;
    }

    void ResetInternalLocked() {
        configured_ = false;
        crop_x_ = 0;
        crop_y_ = 0;
        ClearPendingMetaLocked();
        ShutdownHardwareMft(mft_, mft_activate_);
        if (texture_pool_) {
            texture_pool_->Clear();
            texture_pool_.reset();
        }
        dxgi_manager_.Reset();
        shared_dev_.reset();
    }

    std::mutex mutex_;
    webrtc::SdpVideoFormat format_;
    GUID input_subtype_{};
    webrtc::DecodedImageCallback* callback_ = nullptr;
    std::shared_ptr<SharedD3d11DeviceEntry> shared_dev_;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> dxgi_manager_;
    Microsoft::WRL::ComPtr<IMFTransform> mft_;
    Microsoft::WRL::ComPtr<IMFActivate> mft_activate_;
    std::shared_ptr<D3d11Nv12TexturePool> texture_pool_;
    std::array<PendingFrameMeta, kMaxPendingMeta> pending_meta_{};
    std::size_t pending_meta_count_ = 0;
    LONGLONG next_sample_id_ = 1;
    int crop_x_ = 0;
    int crop_y_ = 0;
    int width_ = 0;
    int height_ = 0;
    bool configured_ = false;
};

} // namespace

bool IsD3d11VaHardwareDecoderAvailable(const webrtc::SdpVideoFormat& format) noexcept {
    GUID subtype{};
    if (!FormatToMfSubtype(format, &subtype)) return false;
    auto shared = SharedD3d11DeviceManager::Instance().AcquireDefaultDevice();
    if (!shared || !shared->device) return false;
    Microsoft::WRL::ComPtr<ID3D11VideoDevice> video_dev;
    if (FAILED(shared->device.As(&video_dev)) || !video_dev) return false;
    auto activated = ActivateHardwareMft(subtype);
    const bool ok = activated.mft != nullptr;
    ShutdownHardwareMft(activated.mft, activated.activate);
    return ok;
}

std::unique_ptr<webrtc::VideoDecoder> CreateD3d11VaHardwareDecoder(
    const webrtc::Environment&,
    const webrtc::SdpVideoFormat& format) {
    GUID subtype{};
    if (!FormatToMfSubtype(format, &subtype)) return nullptr;
    if (!IsD3d11VaHardwareDecoderAvailable(format)) return nullptr;
    return std::make_unique<D3d11VaVideoDecoder>(format, subtype);
}

D3d11VaDecoderDiagnostics GetD3d11VaDecoderDiagnostics() noexcept {
    return D3d11VaDecoderDiagnostics{
        g_instances_created.load(std::memory_order_relaxed),
        g_frames_decoded_gpu.load(std::memory_order_relaxed),
        g_software_rescues.load(std::memory_order_relaxed),
        g_tdr_recoveries.load(std::memory_order_relaxed),
    };
}

} // namespace livekit::win
