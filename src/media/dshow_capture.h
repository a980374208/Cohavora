// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <memory>
#include <array>
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>
#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#include "dshow_types.h"
#include "video_source.h"

namespace livekit {

class DShowSampleGrabberCallback;
class DShowGraphOwner;

class DShowVideoCapture : public std::enable_shared_from_this<DShowVideoCapture> {
public:
    static std::shared_ptr<DShowVideoCapture> Create();

    DShowVideoCapture();
    ~DShowVideoCapture();

    DShowVideoCapture(const DShowVideoCapture&) = delete;
    DShowVideoCapture& operator=(const DShowVideoCapture&) = delete;

    // Initialize video capture configuration
    bool Init(const DShowCaptureConfig& config, std::shared_ptr<VideoSource> video_source);

    // Start camera capture
    bool Start();

    // Stop video capture
    void Stop();

    // Check running state
    bool IsRunning() const noexcept { return is_running_.load(); }

    // Frame rate and captured frame statistics
    uint64_t GetCapturedFramesCount() const noexcept { return captured_frames_count_.load(); }
    double GetActualFps() const noexcept;

    // Get actual negotiated resolution and pixel format
    int GetNegotiatedWidth() const noexcept { return actual_width_; }
    int GetNegotiatedHeight() const noexcept { return actual_height_; }
    DShowPixelFormat GetNegotiatedFormat() const noexcept { return negotiated_format_; }

    // Deliver raw buffer frames from the SampleGrabber callback
    void OnRawFrameReceived(double sample_time, const uint8_t* buffer, long buffer_len);

    DShowCaptureConfig GetConfig() const;

private:
    friend class DShowCaptureInspectionAccess;
    DShowPixelFormat ConfigureCaptureFormat(IAMStreamConfig* stream_config);
    static GUID CaptureSinkSubtype(DShowPixelFormat source, DShowPixelFormat preferred);
    bool ApplyConnectedFormat(const AM_MEDIA_TYPE& media_type);
    bool BuildFilterGraph();
    void TeardownFilterGraph();
    bool StartOnGraphThread();
    void StopOnGraphThread();

    DShowCaptureConfig config_;
    std::shared_ptr<VideoSource> video_source_;

    std::atomic<bool> is_running_{false};
    std::atomic<uint64_t> captured_frames_count_{0};
    std::chrono::steady_clock::time_point start_time_;

    std::mutex state_mutex_;

    // DirectShow COM interfaces
    Microsoft::WRL::ComPtr<ICaptureGraphBuilder2> capture_graph_builder_;
    Microsoft::WRL::ComPtr<IGraphBuilder> graph_builder_;
    Microsoft::WRL::ComPtr<IMediaControl> media_control_;
    Microsoft::WRL::ComPtr<IMediaEventEx> media_event_;
    Microsoft::WRL::ComPtr<IBaseFilter> source_filter_;
    Microsoft::WRL::ComPtr<IBaseFilter> grabber_filter_;
    Microsoft::WRL::ComPtr<IBaseFilter> null_renderer_;

    // Actual negotiated video parameters
    int actual_width_{0};
    int actual_height_{0};
    bool flip_vertically_{false};
    DShowPixelFormat negotiated_format_{DShowPixelFormat::RGB24};
    std::array<webrtc::scoped_refptr<webrtc::NV12Buffer>, 4> nv12_pool_;

    Microsoft::WRL::ComPtr<DShowSampleGrabberCallback> grabber_callback_;

    // Explicitly reset in the destructor while all graph members still live.
    std::unique_ptr<DShowGraphOwner> graph_owner_;
};

} // namespace livekit
