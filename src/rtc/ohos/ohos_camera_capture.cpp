// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_camera_capture.h"

#include "ohos_avcodec_video_encoder.h"
#include "ohos_log.h"
#include "ohos_native_image_reader.h"
#include "ohos_xcomponent_renderer.h"
#include "platform/memory_trim.h"
#include "render/native_video_frame_contract.h"

#include <info/application_target_sdk_version.h>
#include <ohcamera/camera.h>
#include <ohcamera/camera_device.h>
#include <ohcamera/camera_input.h>
#include <ohcamera/camera_manager.h>
#include <ohcamera/capture_session.h>
#include <ohcamera/preview_output.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>

namespace livekit::ohos {
namespace {

struct CapturedCameraLeaseOwner {
    std::shared_ptr<OhosNativeImageReader::Frame> frame;
};

void ReleaseCapturedCameraLease(void* owner, const lk_native_sync_token* sync) noexcept {
    auto* holder = static_cast<CapturedCameraLeaseOwner*>(owner);
    if (!holder) return;
    if (holder->frame) {
        holder->frame->AccumulateRetirementFence(sync);
    }
    delete holder;
}

} // namespace

struct OhosCameraCapture::Impl : public std::enable_shared_from_this<OhosCameraCapture::Impl> {
    OhosCameraCaptureConfig config;
    OhosCameraVideoFrameCallback on_video;
    OhosCameraStateCallback on_state;

    std::mutex mutex_;
    std::mutex frame_mutex_;
    Camera_Manager* camera_manager_ = nullptr;
    Camera_Input* camera_input_ = nullptr;
    Camera_PreviewOutput* preview_output_ = nullptr;
    Camera_CaptureSession* session_ = nullptr;
    std::unique_ptr<OhosNativeImageReader> reader_;
    std::atomic<bool> running_{false};
    std::atomic<bool> released_{false};
    std::atomic<int32_t> display_rotation_deg_{0};
    std::atomic<uint32_t> sensor_orientation_deg_{270};
    std::atomic<uint32_t> resolved_rotation_deg_{0};
    std::atomic<bool> has_official_rotation_{false};
    std::atomic<bool> system_pressure_cb_registered_{false};
    std::atomic<bool> auto_switch_cb_registered_{false};
    std::atomic<bool> front_camera_{true};
    std::atomic<bool> logged_preview_start_{false};
    std::atomic<bool> logged_first_surface_frame_{false};

    ~Impl() {
        ReleaseAll();
    }

    static std::mutex& CallbackMapMutex() {
        static auto* const m = new std::mutex();
        return *m;
    }

    static std::unordered_map<const void*, std::weak_ptr<Impl>>& CallbackImplMap() {
        static auto* const m = new std::unordered_map<const void*, std::weak_ptr<Impl>>();
        return *m;
    }

    static void RegisterImplRef(const void* key, const std::shared_ptr<Impl>& self) {
        if (!key || !self) return;
        std::lock_guard<std::mutex> lock(CallbackMapMutex());
        CallbackImplMap()[key] = self;
    }

    static void UnregisterImplRef(const void* key) {
        if (!key) return;
        std::lock_guard<std::mutex> lock(CallbackMapMutex());
        CallbackImplMap().erase(key);
    }

    static std::shared_ptr<Impl> LookupImplRef(const void* key) {
        if (!key) return {};
        std::lock_guard<std::mutex> lock(CallbackMapMutex());
        auto& m = CallbackImplMap();
        auto it = m.find(key);
        return it != m.end() ? it->second.lock() : nullptr;
    }

    static void OnCameraInputError(const Camera_Input* input, Camera_ErrorCode error_code) {
        if (auto self = LookupImplRef(input)) {
            self->HandleNativeError("CameraInput", error_code);
        }
    }

    static void OnPreviewFrameStart(Camera_PreviewOutput* output) {
        if (auto self = LookupImplRef(output)) {
            if (!self->logged_preview_start_.exchange(true, std::memory_order_acq_rel)) {
                COHAVORA_OHOS_LOGI("OhosCameraCapture first OnPreviewFrameStart");
            }
        }
    }
    static void OnPreviewFrameEnd(Camera_PreviewOutput*, int32_t) {}
    static void OnPreviewError(Camera_PreviewOutput* output, Camera_ErrorCode error_code) {
        if (auto self = LookupImplRef(output)) {
            self->HandleNativeError("PreviewOutput", error_code);
        }
    }

    static void OnSessionFocusStateChange(Camera_CaptureSession*, Camera_FocusState) {}
    static void OnSystemPressureLevelChange(Camera_CaptureSession* session,
                                            Camera_SystemPressureLevel level) {
        if (auto self = LookupImplRef(session)) {
            COHAVORA_OHOS_LOGW("Camera system pressure level changed: %{public}d", static_cast<int>(level));
            std::unique_lock<std::mutex> lock(self->mutex_, std::try_to_lock);
            if (!lock.owns_lock() || self->released_.load(std::memory_order_acquire)) return;
            if (level >= SYSTEM_PRESSURE_SEVERE) {
                self->ApplyTargetFpsLocked(15);
            } else if (level == SYSTEM_PRESSURE_NORMAL && self->config.fps > 0) {
                self->ApplyTargetFpsLocked(self->config.fps);
            }
        }
    }

    static void OnAutoDeviceSwitchStatusChange(Camera_CaptureSession* session,
                                               Camera_AutoDeviceSwitchStatusInfo* info) {
        if (auto self = LookupImplRef(session)) {
            COHAVORA_OHOS_LOGI(
                "Camera auto device switch: switched=%{public}d, capChanged=%{public}d",
                info && info->isDeviceSwitched ? 1 : 0,
                info && info->isDeviceCapabilityChanged ? 1 : 0);
            std::unique_lock<std::mutex> lock(self->mutex_, std::try_to_lock);
            if (!lock.owns_lock() || self->released_.load(std::memory_order_acquire)) return;
            self->RefreshPreviewRotationLocked();
        }
    }

    static void OnSessionError(Camera_CaptureSession* session, Camera_ErrorCode error_code) {
        if (auto self = LookupImplRef(session)) {
            self->HandleNativeError("CaptureSession", error_code);
        }
    }

    static CameraInput_Callbacks& InputCallbacks() {
        static CameraInput_Callbacks cb{&Impl::OnCameraInputError};
        return cb;
    }

    static PreviewOutput_Callbacks& PreviewCallbacks() {
        static PreviewOutput_Callbacks cb{
            &Impl::OnPreviewFrameStart,
            &Impl::OnPreviewFrameEnd,
            &Impl::OnPreviewError,
        };
        return cb;
    }

    static CaptureSession_Callbacks& SessionCallbacks() {
        static CaptureSession_Callbacks cb{
            &Impl::OnSessionFocusStateChange,
            &Impl::OnSessionError,
        };
        return cb;
    }

    void HandleNativeError(const char* stage, Camera_ErrorCode error_code) {
        if (released_.load(std::memory_order_acquire)) return;
        COHAVORA_OHOS_LOGE("OhosCameraCapture %{public}s error: %{public}d",
                           stage, static_cast<int>(error_code));
        running_.store(false, std::memory_order_release);
        if (on_state) {
            on_state(-1, static_cast<int32_t>(error_code));
        }
    }

    static uint32_t NormalizeQuarterTurn(int32_t deg) noexcept {
        const int32_t norm = ((deg % 360) + 360) % 360;
        switch (norm) {
        case 90:
        case 180:
        case 270:
            return static_cast<uint32_t>(norm);
        default:
            return 0u;
        }
    }

    void RefreshPreviewRotationLocked() noexcept {
        if (!preview_output_) return;
        Camera_ImageRotation img_rot = IAMGE_ROTATION_0;
        Camera_ErrorCode rc = CAMERA_INVALID_ARGUMENT;
        if (APIAVAILABLE(23, 0, 0)) {
            rc = OH_PreviewOutput_GetPreviewRotationWithoutDisplayRotation(
                preview_output_, &img_rot);
        } else {
            const int disp = ((display_rotation_deg_.load(std::memory_order_acquire) % 360) + 360) % 360;
            rc = OH_PreviewOutput_GetPreviewRotation(preview_output_, disp, &img_rot);
        }
        if (rc == CAMERA_OK) {
            resolved_rotation_deg_.store(
                NormalizeQuarterTurn(static_cast<int32_t>(img_rot)), std::memory_order_release);
            has_official_rotation_.store(true, std::memory_order_release);
        }
    }

    void ApplyTargetFpsLocked(int32_t desired_fps) noexcept {
        if (!preview_output_ || desired_fps <= 0) return;
        Camera_FrameRateRange* ranges = nullptr;
        uint32_t range_count = 0;
        if (OH_PreviewOutput_GetSupportedFrameRates(preview_output_, &ranges, &range_count) == CAMERA_OK &&
            ranges && range_count > 0) {
            const uint32_t target_fps = static_cast<uint32_t>(std::clamp(desired_fps, 1, 60));
            int32_t best_min = static_cast<int32_t>(ranges[0].min);
            int32_t best_max = static_cast<int32_t>(ranges[0].max);
            uint32_t best_dist = std::numeric_limits<uint32_t>::max();
            for (uint32_t i = 0; i < range_count; ++i) {
                const uint32_t rmin = ranges[i].min;
                const uint32_t rmax = ranges[i].max;
                if (target_fps >= rmin && target_fps <= rmax) {
                    best_min = static_cast<int32_t>(rmin);
                    best_max = static_cast<int32_t>(rmax);
                    break;
                }
                const uint32_t dist = target_fps < rmin ? (rmin - target_fps) : (target_fps - rmax);
                if (dist < best_dist) {
                    best_dist = dist;
                    best_min = static_cast<int32_t>(rmin);
                    best_max = static_cast<int32_t>(rmax);
                }
            }
            OH_PreviewOutput_SetFrameRate(preview_output_, best_min, best_max);
            OH_PreviewOutput_DeleteFrameRates(preview_output_, ranges);
        }
    }

    uint32_t ComputeFrameRotationDegrees() const noexcept {
        if (has_official_rotation_.load(std::memory_order_acquire)) {
            return resolved_rotation_deg_.load(std::memory_order_acquire);
        }
        const int32_t disp = ((display_rotation_deg_.load(std::memory_order_acquire) % 360) + 360) % 360;
        const uint32_t sensor = sensor_orientation_deg_.load(std::memory_order_acquire) % 360u;
        const bool is_front = front_camera_.load(std::memory_order_acquire);
        const uint32_t raw = is_front
            ? ((sensor + static_cast<uint32_t>(disp)) % 360u)
            : ((sensor + 360u - static_cast<uint32_t>(disp)) % 360u);
        return NormalizeQuarterTurn(static_cast<int32_t>(raw));
    }

    void OnSurfaceFrameAvailable(std::shared_ptr<OhosNativeImageReader::Frame> frame) {
        if (!running_.load(std::memory_order_acquire) || !on_video || !frame) return;

        const uint32_t rot = ComputeFrameRotationDegrees();
        if (!logged_first_surface_frame_.exchange(true, std::memory_order_acq_rel)) {
            const auto& d = frame->descriptor();
            COHAVORA_OHOS_LOGI(
                "OhosCameraCapture first surface frame: %{public}ux%{public}u rot=%{public}u ts=%{public}lld",
                d.width, d.height, rot, static_cast<long long>(d.timestamp_us));
        }
        livekit::ohos::OhosXComponentRendererRegistry::Instance().DispatchLocalCameraFrame(frame, rot);

        lk_native_frame_descriptor desc = frame->descriptor();
        desc.rotation_degrees = rot;
        if (desc.timestamp_us <= 0) {
            desc.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        auto* owner = new (std::nothrow) CapturedCameraLeaseOwner{std::move(frame)};
        if (!owner) return;
        desc.release_owner = owner;
        desc.release_fn = &ReleaseCapturedCameraLease;
        on_video(desc);
    }

    bool SetupPipelineLocked() {
        if (session_) {
            return true;
        }
        logged_preview_start_.store(false, std::memory_order_release);
        logged_first_surface_frame_.store(false, std::memory_order_release);
        if (config.width <= 0 || config.height <= 0 ||
            config.width > 4096 || config.height > 4096) {
            return false;
        }

        const auto enc_cat = ProbeOhosEncoderCatalog();
        const bool need_cpu_read = (!enc_cat.h264_hw && !enc_cat.h265_hw);
        auto local_reader = OhosNativeImageReader::Create(
            config.width, config.height, LK_NATIVE_PATH_LOCAL_PREVIEW, /*cpu_readable=*/need_cpu_read);
        if (!local_reader || !local_reader->window() || local_reader->surface_id() == 0) {
            COHAVORA_OHOS_LOGE("OhosCameraCapture failed to create OhosNativeImageReader/surfaceId");
            return false;
        }
        const std::string surface_id_str = std::to_string(local_reader->surface_id());
        {
            std::lock_guard<std::mutex> flock(frame_mutex_);
            reader_ = std::move(local_reader);
        }

        if (OH_Camera_GetCameraManager(&camera_manager_) != CAMERA_OK || !camera_manager_) {
            COHAVORA_OHOS_LOGE("OH_Camera_GetCameraManager failed");
            TeardownPipelineLocked();
            return false;
        }

        Camera_Device* cameras = nullptr;
        uint32_t camera_count = 0;
        const Camera_ErrorCode cam_err = OH_CameraManager_GetSupportedCameras(
            camera_manager_, &cameras, &camera_count);
        if (cam_err != CAMERA_OK || !cameras || camera_count == 0) {
            COHAVORA_OHOS_LOGW("OH_CameraManager_GetSupportedCameras unavailable: err=%{public}d, count=%{public}u",
                               static_cast<int>(cam_err), camera_count);
            if (cameras) {
                OH_CameraManager_DeleteSupportedCameras(camera_manager_, cameras, camera_count);
            }
            TeardownPipelineLocked();
            return false;
        }

        const Camera_Position desired_pos = config.front_camera
            ? CAMERA_POSITION_FRONT : CAMERA_POSITION_BACK;
        uint32_t chosen_idx = 0;
        bool found_pos = false;
        for (uint32_t i = 0; i < camera_count; ++i) {
            if (cameras[i].cameraPosition == desired_pos) {
                if (!found_pos || cameras[i].connectionType == CAMERA_CONNECTION_BUILT_IN) {
                    chosen_idx = i;
                    found_pos = true;
                }
            }
        }

        uint32_t sensor_deg = config.front_camera ? 270u : 90u;
        if (OH_CameraDevice_GetCameraOrientation(&cameras[chosen_idx], &sensor_deg) == CAMERA_OK &&
            (sensor_deg == 0u || sensor_deg == 90u || sensor_deg == 180u || sensor_deg == 270u)) {
            sensor_orientation_deg_.store(sensor_deg, std::memory_order_release);
        } else {
            sensor_orientation_deg_.store(config.front_camera ? 270u : 90u, std::memory_order_release);
        }
        front_camera_.store(config.front_camera, std::memory_order_release);

        Camera_OutputCapability* capability = nullptr;
        Camera_ErrorCode cap_err = OH_CameraManager_GetSupportedCameraOutputCapabilityWithSceneMode(
            camera_manager_, &cameras[chosen_idx], NORMAL_VIDEO, &capability);
        if (cap_err != CAMERA_OK || !capability || capability->previewProfilesSize == 0) {
            if (capability) {
                OH_CameraManager_DeleteSupportedCameraOutputCapability(camera_manager_, capability);
                capability = nullptr;
            }
            cap_err = OH_CameraManager_GetSupportedCameraOutputCapability(
                camera_manager_, &cameras[chosen_idx], &capability);
        }

        if (cap_err != CAMERA_OK || !capability || !capability->previewProfiles ||
            capability->previewProfilesSize == 0) {
            COHAVORA_OHOS_LOGE("OH_CameraManager_GetSupportedCameraOutputCapability failed: %{public}d",
                               static_cast<int>(cap_err));
            if (capability) {
                OH_CameraManager_DeleteSupportedCameraOutputCapability(camera_manager_, capability);
            }
            OH_CameraManager_DeleteSupportedCameras(camera_manager_, cameras, camera_count);
            TeardownPipelineLocked();
            return false;
        }

        const Camera_Profile* best_yuv = nullptr;
        int64_t best_yuv_score = std::numeric_limits<int64_t>::max();
        const Camera_Profile* best_any = nullptr;
        int64_t best_any_score = std::numeric_limits<int64_t>::max();
        for (uint32_t i = 0; i < capability->previewProfilesSize; ++i) {
            const Camera_Profile* p = capability->previewProfiles[i];
            if (!p || p->size.width == 0 || p->size.height == 0) continue;
            const int64_t score =
                std::abs(static_cast<int64_t>(p->size.width) - config.width) +
                std::abs(static_cast<int64_t>(p->size.height) - config.height);
            if (p->format == CAMERA_FORMAT_YUV_420_SP && score < best_yuv_score) {
                best_yuv_score = score;
                best_yuv = p;
            }
            if (score < best_any_score) {
                best_any_score = score;
                best_any = p;
            }
        }
        const Camera_Profile* selected_ptr = best_yuv ? best_yuv : best_any;
        if (!selected_ptr) {
            OH_CameraManager_DeleteSupportedCameraOutputCapability(camera_manager_, capability);
            OH_CameraManager_DeleteSupportedCameras(camera_manager_, cameras, camera_count);
            TeardownPipelineLocked();
            return false;
        }
        const Camera_Profile chosen_profile = *selected_ptr;
        OH_CameraManager_DeleteSupportedCameraOutputCapability(camera_manager_, capability);
        capability = nullptr;

        {
            std::lock_guard<std::mutex> flock(frame_mutex_);
            if (reader_ && reader_->window()) {
                OH_NativeWindow_NativeWindowHandleOpt(
                    reader_->window(),
                    SET_BUFFER_GEOMETRY,
                    static_cast<int32_t>(chosen_profile.size.width),
                    static_cast<int32_t>(chosen_profile.size.height));
            }
        }

        const Camera_ErrorCode input_create_err = OH_CameraManager_CreateCameraInput(
            camera_manager_, &cameras[chosen_idx], &camera_input_);
        OH_CameraManager_DeleteSupportedCameras(camera_manager_, cameras, camera_count);
        cameras = nullptr;

        if (input_create_err != CAMERA_OK || !camera_input_) {
            COHAVORA_OHOS_LOGE("OH_CameraManager_CreateCameraInput failed: %{public}d",
                               static_cast<int>(input_create_err));
            TeardownPipelineLocked();
            return false;
        }
        auto self = shared_from_this();
        RegisterImplRef(camera_input_, self);
        OH_CameraInput_RegisterCallback(camera_input_, &InputCallbacks());

        const Camera_ErrorCode open_err = OH_CameraInput_Open(camera_input_);
        if (open_err != CAMERA_OK) {
            COHAVORA_OHOS_LOGE("OH_CameraInput_Open failed: %{public}d", static_cast<int>(open_err));
            TeardownPipelineLocked();
            return false;
        }
        if (APIAVAILABLE(22, 0, 0)) {
            bool phys_orient_var = false;
            if (OH_CameraInput_IsPhysicalCameraOrientationVariable(
                    camera_input_, &phys_orient_var) == CAMERA_OK && phys_orient_var) {
                OH_CameraInput_UsePhysicalCameraOrientation(camera_input_, true);
            }
        }

        const Camera_ErrorCode preview_err = OH_CameraManager_CreatePreviewOutput(
            camera_manager_, &chosen_profile, surface_id_str.c_str(), &preview_output_);
        if (preview_err != CAMERA_OK || !preview_output_) {
            COHAVORA_OHOS_LOGE("OH_CameraManager_CreatePreviewOutput failed: %{public}d",
                               static_cast<int>(preview_err));
            TeardownPipelineLocked();
            return false;
        }
        RegisterImplRef(preview_output_, self);
        OH_PreviewOutput_RegisterCallback(preview_output_, &PreviewCallbacks());

        const Camera_ErrorCode sess_err = OH_CameraManager_CreateCaptureSession(
            camera_manager_, &session_);
        if (sess_err != CAMERA_OK || !session_) {
            COHAVORA_OHOS_LOGE("OH_CameraManager_CreateCaptureSession failed: %{public}d",
                               static_cast<int>(sess_err));
            TeardownPipelineLocked();
            return false;
        }
        RegisterImplRef(session_, self);
        OH_CaptureSession_RegisterCallback(session_, &SessionCallbacks());

        const Camera_ErrorCode mode_err = OH_CaptureSession_SetSessionMode(session_, NORMAL_VIDEO);
        if (mode_err != CAMERA_OK) {
            COHAVORA_OHOS_LOGW("OH_CaptureSession_SetSessionMode(NORMAL_VIDEO) returned %{public}d",
                               static_cast<int>(mode_err));
        }

        if (OH_CaptureSession_BeginConfig(session_) != CAMERA_OK ||
            OH_CaptureSession_AddInput(session_, camera_input_) != CAMERA_OK ||
            OH_CaptureSession_AddPreviewOutput(session_, preview_output_) != CAMERA_OK) {
            COHAVORA_OHOS_LOGE("OH_CaptureSession BeginConfig/AddInput/AddPreviewOutput failed");
            TeardownPipelineLocked();
            return false;
        }
        if (!need_cpu_read) {
            if (APIAVAILABLE(23, 0, 0)) {
                bool bwc_supported = false;
                if (OH_PreviewOutput_IsBandwidthCompressionSupported(
                        preview_output_, &bwc_supported) == CAMERA_OK && bwc_supported) {
                    OH_PreviewOutput_EnableBandwidthCompression(preview_output_, true);
                }
            }
        }
        if (OH_CaptureSession_CommitConfig(session_) != CAMERA_OK) {
            COHAVORA_OHOS_LOGE("OH_CaptureSession CommitConfig failed");
            TeardownPipelineLocked();
            return false;
        }

        RefreshPreviewRotationLocked();

        bool supported = false;
        if (OH_CaptureSession_IsFocusModeSupported(
                session_, FOCUS_MODE_CONTINUOUS_AUTO, &supported) == CAMERA_OK && supported) {
            OH_CaptureSession_SetFocusMode(session_, FOCUS_MODE_CONTINUOUS_AUTO);
        }
        supported = false;
        if (OH_CaptureSession_IsExposureModeSupported(
                session_, EXPOSURE_MODE_CONTINUOUS_AUTO, &supported) == CAMERA_OK && supported) {
            OH_CaptureSession_SetExposureMode(session_, EXPOSURE_MODE_CONTINUOUS_AUTO);
        }
        supported = false;
        if (OH_CaptureSession_IsWhiteBalanceModeSupported(
                session_, CAMERA_WHITE_BALANCE_MODE_AUTO, &supported) == CAMERA_OK && supported) {
            OH_CaptureSession_SetWhiteBalanceMode(session_, CAMERA_WHITE_BALANCE_MODE_AUTO);
        }
        supported = false;
        if (OH_CaptureSession_IsVideoStabilizationModeSupported(
                session_, STABILIZATION_MODE_AUTO, &supported) == CAMERA_OK && supported) {
            OH_CaptureSession_SetVideoStabilizationMode(session_, STABILIZATION_MODE_AUTO);
        }
        OH_CaptureSession_SetQualityPrioritization(session_, POWER_BALANCE);
        supported = false;
        if (OH_CaptureSession_IsAutoDeviceSwitchSupported(session_, &supported) == CAMERA_OK && supported) {
            if (OH_CaptureSession_EnableAutoDeviceSwitch(session_, true) == CAMERA_OK) {
                if (OH_CaptureSession_RegisterAutoDeviceSwitchStatusCallback(
                        session_, &Impl::OnAutoDeviceSwitchStatusChange) == CAMERA_OK) {
                    auto_switch_cb_registered_.store(true, std::memory_order_release);
                }
            }
        }
        if (OH_CaptureSession_RegisterSystemPressureLevelChangeCallback(
                session_, &Impl::OnSystemPressureLevelChange) == CAMERA_OK) {
            system_pressure_cb_registered_.store(true, std::memory_order_release);
        }

        ApplyTargetFpsLocked(config.fps);

        std::weak_ptr<Impl> weak_self = self;
        {
            std::lock_guard<std::mutex> flock(frame_mutex_);
            if (reader_) {
                reader_->StartFrameDelivery([weak_self](std::shared_ptr<OhosNativeImageReader::Frame> frame) {
                    if (auto locked = weak_self.lock()) {
                        locked->OnSurfaceFrameAvailable(std::move(frame));
                    }
                });
            }
        }

        COHAVORA_OHOS_LOGI(
            "OhosCameraCapture configured (front=%{public}d, profile=%{public}ux%{public}u, fmt=%{public}d, cpu_read=%{public}d)",
            config.front_camera ? 1 : 0,
            chosen_profile.size.width,
            chosen_profile.size.height,
            static_cast<int>(chosen_profile.format),
            need_cpu_read ? 1 : 0);
        return true;
    }

    void TeardownPipelineLocked() {
        running_.store(false, std::memory_order_release);

        if (session_) {
            if (system_pressure_cb_registered_.exchange(false, std::memory_order_acq_rel)) {
                OH_CaptureSession_UnregisterSystemPressureLevelChangeCallback(
                    session_, &Impl::OnSystemPressureLevelChange);
            }
            if (auto_switch_cb_registered_.exchange(false, std::memory_order_acq_rel)) {
                OH_CaptureSession_UnregisterAutoDeviceSwitchStatusCallback(
                    session_, &Impl::OnAutoDeviceSwitchStatusChange);
            }
            UnregisterImplRef(session_);
            OH_CaptureSession_UnregisterCallback(session_, &SessionCallbacks());
            (void)OH_CaptureSession_Stop(session_);
            if (OH_CaptureSession_BeginConfig(session_) == CAMERA_OK) {
                if (preview_output_) {
                    (void)OH_CaptureSession_RemovePreviewOutput(session_, preview_output_);
                }
                if (camera_input_) {
                    (void)OH_CaptureSession_RemoveInput(session_, camera_input_);
                }
                (void)OH_CaptureSession_CommitConfig(session_);
            }
        }
        has_official_rotation_.store(false, std::memory_order_release);
        if (preview_output_) {
            UnregisterImplRef(preview_output_);
            OH_PreviewOutput_UnregisterCallback(preview_output_, &PreviewCallbacks());
            (void)OH_PreviewOutput_Stop(preview_output_);
            (void)OH_PreviewOutput_Release(preview_output_);
            preview_output_ = nullptr;
        }
        if (camera_input_) {
            UnregisterImplRef(camera_input_);
            OH_CameraInput_UnregisterCallback(camera_input_, &InputCallbacks());
            // SDK contract: call either OH_CameraInput_Close OR OH_CameraInput_Release, not both.
            (void)OH_CameraInput_Release(camera_input_);
            camera_input_ = nullptr;
        }
        if (session_) {
            (void)OH_CaptureSession_Release(session_);
            session_ = nullptr;
        }
        if (camera_manager_) {
            OH_Camera_DeleteCameraManager(camera_manager_);
            camera_manager_ = nullptr;
        }
        {
            std::lock_guard<std::mutex> flock(frame_mutex_);
            if (reader_) {
                reader_->Retire();
                const auto rstats = reader_->stats();
                if (rstats.held > 0) {
                    COHAVORA_OHOS_LOGW(
                        "OhosCameraCapture teardown residual reader held=%{public}u acq=%{public}llu rel=%{public}llu",
                        static_cast<unsigned>(rstats.held),
                        static_cast<unsigned long long>(rstats.acquired),
                        static_cast<unsigned long long>(rstats.released));
                }
                reader_.reset();
            }
        }
        cohavora::platform::TrimProcessHeap();
    }

    bool StopCapture() {
        bool was_running = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            was_running = running_.load(std::memory_order_acquire);
            TeardownPipelineLocked();
        }
        return was_running;
    }

    void ReleaseAll() {
        if (released_.exchange(true, std::memory_order_acq_rel)) return;
        std::lock_guard<std::mutex> lock(mutex_);
        TeardownPipelineLocked();
    }
};

std::unique_ptr<OhosCameraCapture> OhosCameraCapture::Create(
    const OhosCameraCaptureConfig& config,
    OhosCameraVideoFrameCallback on_video,
    OhosCameraStateCallback on_state) {
    if (config.width <= 0 || config.height <= 0 ||
        config.width > 4096 || config.height > 4096) {
        return {};
    }

    auto impl = std::make_shared<Impl>();
    impl->config = config;
    impl->front_camera_.store(config.front_camera, std::memory_order_release);
    impl->sensor_orientation_deg_.store(config.front_camera ? 270u : 90u, std::memory_order_release);
    impl->on_video = std::move(on_video);
    impl->on_state = std::move(on_state);

    {
        std::lock_guard<std::mutex> lock(impl->mutex_);
        if (!impl->SetupPipelineLocked()) {
            return {};
        }
    }

    return std::unique_ptr<OhosCameraCapture>(new OhosCameraCapture(std::move(impl)));
}

OhosCameraCapture::OhosCameraCapture(std::shared_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

OhosCameraCapture::~OhosCameraCapture() {
    if (impl_) {
        impl_->ReleaseAll();
    }
}

bool OhosCameraCapture::Start() {
    if (!impl_ || impl_->released_.load(std::memory_order_acquire)) return false;
    int32_t err_code = 0;
    bool started_now = false;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        if (impl_->released_.load(std::memory_order_acquire)) return false;
        if (impl_->running_.load(std::memory_order_acquire)) return true;
        if (!impl_->session_ && !impl_->SetupPipelineLocked()) {
            err_code = -1;
        } else {
            impl_->running_.store(true, std::memory_order_release);
            const Camera_ErrorCode res = OH_CaptureSession_Start(impl_->session_);
            if (res != CAMERA_OK) {
                COHAVORA_OHOS_LOGE("OH_CaptureSession_Start failed: %{public}d", static_cast<int>(res));
                impl_->running_.store(false, std::memory_order_release);
                err_code = static_cast<int32_t>(res);
            } else {
                started_now = true;
            }
        }
    }
    if (!started_now) {
        if (impl_->on_state) {
            impl_->on_state(-1, err_code);
        }
        return false;
    }
    COHAVORA_OHOS_LOGI("OhosCameraCapture started (%{public}dx%{public}d, front=%{public}d)",
                       impl_->config.width, impl_->config.height,
                       impl_->config.front_camera ? 1 : 0);
    if (impl_->on_state) {
        impl_->on_state(1, 0);
    }
    return true;
}

void OhosCameraCapture::Stop() {
    if (!impl_) return;
    const bool was_running = impl_->StopCapture();
    if (was_running && !impl_->released_.load(std::memory_order_acquire) && impl_->on_state) {
        impl_->on_state(0, 0);
    }
}

bool OhosCameraCapture::IsRunning() const noexcept {
    return impl_ && impl_->running_.load(std::memory_order_acquire);
}

void OhosCameraCapture::SetDisplayRotation(int32_t display_rotation_degrees) {
    if (!impl_) return;
    int32_t norm = ((display_rotation_degrees % 360) + 360) % 360;
    if (norm != 0 && norm != 90 && norm != 180 && norm != 270) {
        norm = ((norm + 45) / 90 * 90) % 360;
    }
    impl_->display_rotation_deg_.store(norm, std::memory_order_release);
    std::lock_guard<std::mutex> lock(impl_->mutex_);
    impl_->RefreshPreviewRotationLocked();
}

bool OhosCameraCapture::SwitchFacing(bool front_camera) {
    if (!impl_ || impl_->released_.load(std::memory_order_acquire)) return false;
    bool was_running = false;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex_);
        if (impl_->released_.load(std::memory_order_acquire)) return false;
        was_running = impl_->running_.load(std::memory_order_acquire);
        impl_->TeardownPipelineLocked();
        impl_->config.front_camera = front_camera;
        impl_->front_camera_.store(front_camera, std::memory_order_release);
        ok = impl_->SetupPipelineLocked();
        if (ok && was_running && impl_->session_) {
            impl_->running_.store(true, std::memory_order_release);
            if (OH_CaptureSession_Start(impl_->session_) != CAMERA_OK) {
                impl_->running_.store(false, std::memory_order_release);
                ok = false;
            }
        }
    }
    if (!ok && impl_->on_state) {
        impl_->on_state(-1, -1);
    } else if (ok && was_running && impl_->on_state) {
        impl_->on_state(1, 0);
    }
    return ok;
}

} // namespace livekit::ohos
