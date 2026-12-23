// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "kernel_c/cohavora_kernel_c.h"
#include "ohos_native_image_reader.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

typedef struct OH_NativeXComponent OH_NativeXComponent;

namespace livekit::ohos {

struct XComponentRenderStats {
    bool surface_ready = false;
    uint32_t active_surfaces = 0;
    int32_t width = 0;
    int32_t height = 0;
    uint64_t frames_submitted = 0;
    uint64_t frames_rendered = 0;
    uint64_t frames_dropped = 0;
    uint64_t hw_frames = 0;
    uint64_t cpu_frames = 0;
    uint64_t completed_on_cpu = 0;
    int32_t last_frame_width = 0;
    int32_t last_frame_height = 0;
    int64_t last_render_duration_us = 0;
};

struct CohavoraVideoFrameOps {
    cohavora_video_frame* (*retain)(cohavora_video_frame* frame) = nullptr;
    void (*release_with_sync)(cohavora_video_frame* frame,
                              const lk_native_sync_token* sync) = nullptr;
    void (*notify_rendered)(const cohavora_video_frame* frame, int64_t draw_us) = nullptr;
    cohavora_status (*get_view)(const cohavora_video_frame* frame,
                                cohavora_video_frame_view* out_view) = nullptr;
    cohavora_status (*get_metadata)(const cohavora_video_frame* frame,
                                    cohavora_video_frame_metadata* out_metadata) = nullptr;
    cohavora_status (*report_presentation)(cohavora_room* room,
                                           const cohavora_frame_presentation_v1* report) = nullptr;
};

// Only the render slot owns this token. Queued callbacks must not prolong a binding.
struct XComponentFrameSizeBinding {};
using XComponentFrameSizeCallback = std::function<void(
    int32_t width, int32_t height, std::weak_ptr<XComponentFrameSizeBinding> binding)>;

// Manages OH_NativeXComponent surface lifecycles, a shared EGL/GLES render thread,
// and direct binding to native cohavora_video_frame streams (zero NAPI pixel copies).
class OhosXComponentRendererRegistry {
public:
    static OhosXComponentRendererRegistry& Instance();

    // Registers C-ABI frame ops once (from cohavora_ohos_napi_entry) so cohavora_kernel_rtc
    // maintains zero upward static link dependencies on cohavora_kernel_c.
    void SetFrameOps(const CohavoraVideoFrameOps& ops);

    // Registers an OH_NativeXComponent from ArkUI <XComponent libraryname="...">.
    // Safe to call both from napi Init() (OH_NATIVE_XCOMPONENT_OBJ) or explicit NAPI binding.
    bool RegisterNativeXComponent(OH_NativeXComponent* component);

    // Creates an owned OHNativeWindow from an ArkTS SurfaceId and attaches it to `xcomponent_id`.
    bool AttachSurfaceById(const std::string& xcomponent_id, uint64_t surface_id);

    // Detaches the surface bound to `xcomponent_id` and releases any owned OHNativeWindow.
    void DetachSurface(const std::string& xcomponent_id);

    // Explicitly detaches/cleans up an xcomponent surface binding.
    void UnregisterXComponent(const std::string& xcomponent_id);

    // Submits a native cohavora_video_frame* directly to one XComponent surface.
    bool SubmitFrame(const std::string& xcomponent_id, cohavora_video_frame* frame);

    // Submits a CPU/native view synchronously to a surface (used for local camera preview / screen preview).
    bool SubmitFrameView(const std::string& xcomponent_id, const cohavora_video_frame_view& view);

    // Submits a retained OH_NativeBuffer reader frame to a single surface (zero-copy local preview).
    bool SubmitNativeReaderFrame(const std::string& xcomponent_id,
                                 std::shared_ptr<OhosNativeImageReader::Frame> frame,
                                 uint32_t rotation_degrees);

    // Dispatches a local camera native reader frame to all surfaces bound as local camera preview.
    size_t DispatchLocalCameraFrame(std::shared_ptr<OhosNativeImageReader::Frame> frame,
                                    uint32_t rotation_degrees);

    // Dispatches a CPU frame view (ArkTS fallback camera path) to all local camera preview surfaces.
    size_t DispatchLocalCameraCpuView(const cohavora_video_frame_view& view);

    // Associates an XComponent with a (room, participant_identity, track_sid) stream.
    // Dispatches incoming on_remote_video_frame frames in C++ with ZERO NAPI crossings.
    void BindTrackTarget(const std::string& xcomponent_id,
                         const cohavora_room* room,
                         const std::string& participant_identity,
                         const std::string& track_sid,
                         bool is_local_camera = false);

    // Registers or clears a callback invoked when effective rotated rendered video size changes.
    void SetFrameSizeCallback(const std::string& xcomponent_id, XComponentFrameSizeCallback cb);

    // Removes any track binding for `xcomponent_id` and releases scratch/queued frame buffers.
    void UnbindTrackTarget(const std::string& xcomponent_id);

    // Removes all bindings associated with `room` (called before room destruction).
    void UnbindAllForRoom(const cohavora_room* room);

    // Routes an incoming remote video frame from C++ room media callback directly to matching XComponents.
    // Returns number of surfaces that consumed a retained reference.
    size_t DispatchRoomFrame(const cohavora_room* room,
                             const std::string& participant_identity,
                             const std::string& track_sid,
                             cohavora_video_frame* frame);

    void SetRenderOptions(const std::string& xcomponent_id,
                          bool mirror_horizontal,
                          bool fit_contain);

    XComponentRenderStats GetStats(const std::string& xcomponent_id) const;

private:
    OhosXComponentRendererRegistry();
    ~OhosXComponentRendererRegistry();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace livekit::ohos
