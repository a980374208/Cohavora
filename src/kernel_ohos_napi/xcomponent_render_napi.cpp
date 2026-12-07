// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"
#include "kernel_c/cohavora_kernel_c.h"
#include "rtc/ohos/audio_device_ohos.h"
#include "rtc/ohos/ohos_camera_capture.h"
#include "rtc/ohos/ohos_log.h"
#include "rtc/ohos/ohos_screen_capture.h"
#include "rtc/ohos/ohos_xcomponent_renderer.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {

// Declared in kernel_c_napi.cpp so we safely validate and extract cohavora_room* from Room boxes.
cohavora_room* ExtractRoomFromNapiArg(napi_env env, napi_value val);

namespace {

struct ScreenCaptureStatePayload {
    int32_t state_code = 0;
    int32_t error_code = 0;
};

struct ScreenCaptureBox {
    std::unique_ptr<livekit::ohos::OhosScreenCapture> capture;
    cohavora_video_source* video_source = nullptr;
    cohavora_audio_source* audio_source = nullptr;
    std::string preview_xcomponent_id;
    std::mutex tsfn_mutex;
    napi_threadsafe_function state_tsfn = nullptr;
    std::atomic<bool> active{true};

    ~ScreenCaptureBox() {
        Shutdown();
    }

    void Shutdown() {
        active.store(false, std::memory_order_release);
        if (capture) {
            capture->Stop();
            capture.reset();
        }
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(state_tsfn);
    }
};

struct FrameSizeTsfnBox {
    std::mutex mutex;
    napi_threadsafe_function tsfn = nullptr;
    std::atomic<bool> active{true};

    ~FrameSizeTsfnBox() {
        active.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(mutex);
        ReleaseTsfn(tsfn);
    }
};

struct FrameSizePayload {
    int32_t width = 0;
    int32_t height = 0;
};

void CallFrameSizeJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<FrameSizePayload> p(static_cast<FrameSizePayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[2] = {MakeInt32(env, p->width), MakeInt32(env, p->height)};
    napi_value ret = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_cb, 2, argv, &ret) != napi_ok) {
        bool has_exc = false;
        napi_is_exception_pending(env, &has_exc);
        if (has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
    }
}

void CallScreenCaptureStateJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<ScreenCaptureStatePayload> payload(
        static_cast<ScreenCaptureStatePayload*>(data));
    if (!env || !js_cb || !payload) return;
    napi_value argv[2] = {
        MakeInt32(env, payload->state_code),
        MakeInt32(env, payload->error_code),
    };
    napi_value ret = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_cb, 2, argv, &ret) != napi_ok) {
        bool has_exc = false;
        napi_is_exception_pending(env, &has_exc);
        if (has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
    }
}

napi_value NapiXComponentBindTrackTarget(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeUndefined(env);

    std::string xcomponent_id;
    std::string participant_identity;
    std::string track_sid;
    bool is_local_camera = false;
    if (argc >= 5 && !IsNullOrUndefined(env, argv[4])) {
        GetBool(env, argv[4], &is_local_camera);
    }
    cohavora_room* room = IsNullOrUndefined(env, argv[1]) ? nullptr : ExtractRoomFromNapiArg(env, argv[1]);
    if (!GetUtf8(env, argv[0], &xcomponent_id) || (!room && !is_local_camera)) {
        return MakeUndefined(env);
    }
    GetOptionalUtf8(env, argv[2], &participant_identity);
    GetOptionalUtf8(env, argv[3], &track_sid);

    livekit::ohos::OhosXComponentRendererRegistry::Instance().BindTrackTarget(
        xcomponent_id, room, participant_identity, track_sid, is_local_camera);
    return MakeUndefined(env);
}

napi_value NapiXComponentUnbindTrackTarget(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    std::string xcomponent_id;
    if (GetUtf8(env, argv[0], &xcomponent_id)) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().UnbindTrackTarget(xcomponent_id);
    }
    return MakeUndefined(env);
}

napi_value NapiXComponentUnbindAllForRoom(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    if (room) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().UnbindAllForRoom(room);
    }
    return MakeUndefined(env);
}

napi_value NapiXComponentUnregister(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    std::string xcomponent_id;
    if (GetUtf8(env, argv[0], &xcomponent_id)) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SetFrameSizeCallback(xcomponent_id, nullptr);
        livekit::ohos::OhosXComponentRendererRegistry::Instance().UnregisterXComponent(xcomponent_id);
    }
    return MakeUndefined(env);
}

napi_value NapiXComponentSetFrameSizeCallback(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    std::string xcomponent_id;
    if (!GetUtf8(env, argv[0], &xcomponent_id) || xcomponent_id.empty()) {
        return MakeUndefined(env);
    }
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SetFrameSizeCallback(xcomponent_id, nullptr);
        return MakeUndefined(env);
    }
    auto box = std::make_shared<FrameSizeTsfnBox>();
    if (!CreateThreadsafeCallback(env, argv[1], "cohavora_xc_size", &CallFrameSizeJs, nullptr, &box->tsfn)) {
        return MakeUndefined(env);
    }
    livekit::ohos::OhosXComponentRendererRegistry::Instance().SetFrameSizeCallback(
        xcomponent_id,
        [box](int32_t width, int32_t height) {
            if (!box || !box->active.load(std::memory_order_acquire)) return;
            napi_threadsafe_function tsfn = nullptr;
            {
                std::lock_guard<std::mutex> lock(box->mutex);
                tsfn = box->tsfn;
                if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
                    tsfn = nullptr;
                }
            }
            if (tsfn) {
                auto payload = std::make_unique<FrameSizePayload>();
                payload->width = width;
                payload->height = height;
                DispatchTsfn(tsfn, std::move(payload));
                napi_release_threadsafe_function(tsfn, napi_tsfn_release);
            }
        });
    return MakeUndefined(env);
}

napi_value NapiXComponentSetRenderOptions(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeUndefined(env);
    std::string xcomponent_id;
    bool mirror = false;
    bool fit_contain = true;
    if (GetUtf8(env, argv[0], &xcomponent_id)) {
        GetBool(env, argv[1], &mirror);
        GetBool(env, argv[2], &fit_contain);
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SetRenderOptions(
            xcomponent_id, mirror, fit_contain);
    }
    return MakeUndefined(env);
}

napi_value NapiXComponentSubmitVideoFrame(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeBool(env, false);

    std::string xcomponent_id;
    auto* frame = UnwrapHandle<cohavora_video_frame>(env, argv[1], HandleMagic::kVideoFrame);
    if (!GetUtf8(env, argv[0], &xcomponent_id) || !frame) {
        return MakeBool(env, false);
    }
    return MakeBool(
        env,
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SubmitFrame(xcomponent_id, frame));
}

napi_value NapiXComponentSubmitCpuFrame(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeBool(env, false);

    std::string xcomponent_id;
    if (!GetUtf8(env, argv[0], &xcomponent_id) || IsNullOrUndefined(env, argv[1])) {
        return MakeBool(env, false);
    }

    napi_value desc_obj = argv[1];
    cohavora_video_frame_view view{};
    view.struct_size = sizeof(view);
    view.pixel_format = GetPropUint32(env, desc_obj, "pixelFormat", COHAVORA_PIXEL_FORMAT_I420);
    view.width = GetPropUint32(env, desc_obj, "width", 0);
    view.height = GetPropUint32(env, desc_obj, "height", 0);
    view.rotation_degrees = GetPropUint32(env, desc_obj, "rotationDegrees", 0);
    view.color_matrix = GetPropUint32(env, desc_obj, "colorMatrix", 0);
    view.color_range = GetPropUint32(env, desc_obj, "colorRange", 0);
    view.timestamp_us = GetPropInt64(env, desc_obj, "timestampUs", 0);

    napi_value planes_val = GetProp(env, desc_obj, "planes");
    bool is_arr = false;
    if (!planes_val || napi_is_array(env, planes_val, &is_arr) != napi_ok || !is_arr) {
        return MakeBool(env, false);
    }
    uint32_t plane_count = 0;
    napi_get_array_length(env, planes_val, &plane_count);
    if (plane_count == 0 || plane_count > 3) {
        return MakeBool(env, false);
    }
    view.plane_count = plane_count;
    for (uint32_t i = 0; i < plane_count; ++i) {
        napi_value p_obj = nullptr;
        if (napi_get_element(env, planes_val, i, &p_obj) != napi_ok || !p_obj) {
            return MakeBool(env, false);
        }
        napi_value data_val = GetProp(env, p_obj, "data");
        const uint8_t* ptr = nullptr;
        size_t len = 0;
        if (!BorrowByteSpan(env, data_val, &ptr, &len)) {
            return MakeBool(env, false);
        }
        view.planes[i].data = ptr;
        view.planes[i].byte_count = static_cast<uint32_t>(len);
        view.planes[i].stride_bytes = GetPropUint32(env, p_obj, "strideBytes", 0);
        view.planes[i].width_samples = GetPropUint32(env, p_obj, "widthSamples", 0);
        view.planes[i].height_samples = GetPropUint32(env, p_obj, "heightSamples", 0);
    }

    return MakeBool(
        env,
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SubmitFrameView(xcomponent_id, view));
}

napi_value NapiXComponentSubmitLocalCameraCpuFrame(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1 || IsNullOrUndefined(env, argv[0])) {
        return MakeBool(env, false);
    }
    napi_value desc_obj = argv[0];
    cohavora_video_frame_view view{};
    view.struct_size = sizeof(view);
    view.pixel_format = GetPropUint32(env, desc_obj, "pixelFormat", COHAVORA_PIXEL_FORMAT_I420);
    view.width = GetPropUint32(env, desc_obj, "width", 0);
    view.height = GetPropUint32(env, desc_obj, "height", 0);
    view.rotation_degrees = GetPropUint32(env, desc_obj, "rotationDegrees", 0);
    view.color_matrix = GetPropUint32(env, desc_obj, "colorMatrix", 0);
    view.color_range = GetPropUint32(env, desc_obj, "colorRange", 0);
    view.timestamp_us = GetPropInt64(env, desc_obj, "timestampUs", 0);

    napi_value planes_val = GetProp(env, desc_obj, "planes");
    bool is_arr = false;
    if (!planes_val || napi_is_array(env, planes_val, &is_arr) != napi_ok || !is_arr) {
        return MakeBool(env, false);
    }
    uint32_t plane_count = 0;
    napi_get_array_length(env, planes_val, &plane_count);
    if (plane_count == 0 || plane_count > 3) {
        return MakeBool(env, false);
    }
    view.plane_count = plane_count;
    for (uint32_t i = 0; i < plane_count; ++i) {
        napi_value p_obj = nullptr;
        if (napi_get_element(env, planes_val, i, &p_obj) != napi_ok || !p_obj) {
            return MakeBool(env, false);
        }
        napi_value data_val = GetProp(env, p_obj, "data");
        const uint8_t* ptr = nullptr;
        size_t len = 0;
        if (!BorrowByteSpan(env, data_val, &ptr, &len)) {
            return MakeBool(env, false);
        }
        view.planes[i].data = ptr;
        view.planes[i].byte_count = static_cast<uint32_t>(len);
        view.planes[i].stride_bytes = GetPropUint32(env, p_obj, "strideBytes", 0);
        view.planes[i].width_samples = GetPropUint32(env, p_obj, "widthSamples", 0);
        view.planes[i].height_samples = GetPropUint32(env, p_obj, "heightSamples", 0);
    }
    return MakeBool(
        env,
        livekit::ohos::OhosXComponentRendererRegistry::Instance().DispatchLocalCameraCpuView(view) > 0);
}

napi_value NapiXComponentGetStats(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string xcomponent_id;
    if (argc >= 1) {
        GetUtf8(env, argv[0], &xcomponent_id);
    }
    const auto st = livekit::ohos::OhosXComponentRendererRegistry::Instance().GetStats(xcomponent_id);
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "surfaceReady", MakeBool(env, st.surface_ready));
    SetProp(env, obj, "width", MakeInt32(env, st.width));
    SetProp(env, obj, "height", MakeInt32(env, st.height));
    SetProp(env, obj, "framesSubmitted", MakeUint64Number(env, st.frames_submitted));
    SetProp(env, obj, "framesRendered", MakeUint64Number(env, st.frames_rendered));
    SetProp(env, obj, "framesDropped", MakeUint64Number(env, st.frames_dropped));
    SetProp(env, obj, "hwFrames", MakeUint64Number(env, st.hw_frames));
    SetProp(env, obj, "cpuFrames", MakeUint64Number(env, st.cpu_frames));
    SetProp(env, obj, "completedOnCpu", MakeUint64Number(env, st.completed_on_cpu));
    SetProp(env, obj, "lastFrameWidth", MakeInt32(env, st.last_frame_width));
    SetProp(env, obj, "lastFrameHeight", MakeInt32(env, st.last_frame_height));
    SetProp(env, obj, "lastRenderDurationUs", MakeInt64Number(env, st.last_render_duration_us));
    return obj;
}

napi_value NapiScreenCaptureCreate(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeNull(env);

    livekit::ohos::OhosScreenCaptureConfig cfg{};
    if (!IsNullOrUndefined(env, argv[0])) {
        cfg.width = GetPropInt32(env, argv[0], "width", 1280);
        cfg.height = GetPropInt32(env, argv[0], "height", 720);
        cfg.fps = GetPropInt32(env, argv[0], "fps", 30);
        cfg.capture_system_audio = GetPropBool(env, argv[0], "captureSystemAudio", false);
        cfg.audio_sample_rate = GetPropInt32(env, argv[0], "audioSampleRate", 48000);
        cfg.audio_channels = GetPropInt32(env, argv[0], "audioChannels", 2);
        cfg.display_id = GetPropUint64(env, argv[0], "displayId", 0);
        napi_value excl_val = GetProp(env, argv[0], "excludeWindowIds");
        if (excl_val && !IsNullOrUndefined(env, excl_val)) {
            bool is_arr = false;
            if (napi_is_array(env, excl_val, &is_arr) == napi_ok && is_arr) {
                uint32_t len = 0;
                if (napi_get_array_length(env, excl_val, &len) == napi_ok) {
                    cfg.exclude_window_ids.reserve(len);
                    for (uint32_t i = 0; i < len; ++i) {
                        napi_value elem = nullptr;
                        int32_t wid = 0;
                        if (napi_get_element(env, excl_val, i, &elem) == napi_ok &&
                            GetInt32(env, elem, &wid)) {
                            cfg.exclude_window_ids.push_back(wid);
                        }
                    }
                }
            }
        }
    }

    std::string preview_id;
    if (argc >= 4) {
        GetOptionalUtf8(env, argv[3], &preview_id);
    }
    cfg.preview_xcomponent_id = preview_id;

    auto* video_source = IsNullOrUndefined(env, argv[1])
        ? nullptr
        : UnwrapHandle<cohavora_video_source>(env, argv[1], HandleMagic::kVideoSource);
    std::shared_ptr<SafeAudioSourceBox> audio_box = (argc >= 3 && !IsNullOrUndefined(env, argv[2]))
        ? ExtractAudioSourceBox(env, argv[2])
        : nullptr;
    cohavora_audio_source* audio_source = audio_box ? audio_box->source : nullptr;

    auto box = std::make_unique<ScreenCaptureBox>();
    box->video_source = video_source;
    box->audio_source = audio_source;
    box->preview_xcomponent_id = std::move(preview_id);

    if (argc >= 5 && !IsNullOrUndefined(env, argv[4]) &&
        !CreateThreadsafeCallback(env, argv[4], "cohavora_screen_capture_state",
                                  &CallScreenCaptureStateJs, nullptr, &box->state_tsfn)) {
        return MakeNull(env);
    }

    ScreenCaptureBox* raw_box = box.get();
    auto on_video = [raw_box](const lk_native_frame_descriptor& desc) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire)) {
            if (desc.release_fn) desc.release_fn(desc.release_owner, nullptr);
            return;
        }
        cohavora_video_frame_view view{};
        view.struct_size = sizeof(view);
        view.pixel_format = COHAVORA_PIXEL_FORMAT_NATIVE;
        view.width = desc.width;
        view.height = desc.height;
        view.rotation_degrees = desc.rotation_degrees;
        view.color_matrix = desc.color_matrix;
        view.color_range = desc.color_range;
        view.timestamp_us = desc.timestamp_us;
        view.has_native_descriptor = 1;
        view.native_descriptor = desc;

        if (raw_box->video_source) {
            const cohavora_status st =
                cohavora_video_source_push_frame(raw_box->video_source, &view);
            if (st != COHAVORA_STATUS_OK && desc.release_fn) {
                desc.release_fn(desc.release_owner, nullptr);
            }
        } else if (desc.release_fn) {
            desc.release_fn(desc.release_owner, nullptr);
        }
    };

    std::weak_ptr<SafeAudioSourceBox> weak_audio = audio_box;
    auto on_audio = [raw_box, weak_audio](const int16_t* samples,
                                          size_t samples_per_channel,
                                          int32_t sample_rate,
                                          int32_t channels,
                                          int64_t /*timestamp_us*/) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire) ||
            !samples || samples_per_channel == 0) {
            return;
        }
        auto a_box = weak_audio.lock();
        if (!a_box) return;
        std::lock_guard<std::mutex> lock(a_box->mutex);
        if (!a_box->source) return;
        cohavora_audio_frame_view af{};
        af.struct_size = sizeof(af);
        af.samples = samples;
        af.samples_per_channel = samples_per_channel;
        af.sample_rate = sample_rate;
        af.num_channels = channels;
        cohavora_audio_source_push_pcm(a_box->source, &af, 0);
    };

    auto on_state = [raw_box](int32_t state_code, int32_t error_code) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire)) return;
        napi_threadsafe_function tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(raw_box->tsfn_mutex);
            tsfn = raw_box->state_tsfn;
            if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
                tsfn = nullptr;
            }
        }
        if (tsfn) {
            auto payload = std::make_unique<ScreenCaptureStatePayload>();
            payload->state_code = state_code;
            payload->error_code = error_code;
            DispatchTsfn(tsfn, std::move(payload));
            napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        }
    };

    box->capture = livekit::ohos::OhosScreenCapture::Create(
        cfg, std::move(on_video),
        audio_source ? std::move(on_audio) : livekit::ohos::OhosScreenAudioPcmCallback{},
        std::move(on_state));
    if (!box->capture) {
        return MakeNull(env);
    }

    return WrapHandle(
        env, HandleMagic::kScreenCapture, box.release(),
        [](void* p) { delete static_cast<ScreenCaptureBox*>(p); });
}

napi_value NapiScreenCaptureStart(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    return MakeBool(env, box && box->capture && box->capture->Start());
}

napi_value NapiScreenCaptureStop(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    if (box && box->capture) {
        box->capture->Stop();
    }
    return MakeUndefined(env);
}

napi_value NapiScreenCaptureIsRunning(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    return MakeBool(env, box && box->capture && box->capture->IsRunning());
}

napi_value NapiScreenCaptureDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = static_cast<ScreenCaptureBox*>(
        ClearHandle(env, argv[0], HandleMagic::kScreenCapture));
    delete box;
    return MakeUndefined(env);
}

napi_value NapiScreenCaptureSetPaused(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeUndefined(env);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    bool paused = false;
    GetBool(env, argv[1], &paused);
    if (box && box->capture) {
        box->capture->SetPaused(paused);
    }
    return MakeUndefined(env);
}

napi_value NapiScreenCapturePresentPicker(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    return MakeBool(env, box && box->capture && box->capture->PresentPicker());
}

napi_value NapiScreenCaptureUpdateVideoSpec(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeBool(env, false);
    auto* box = UnwrapHandle<ScreenCaptureBox>(env, argv[0], HandleMagic::kScreenCapture);
    int32_t width = 0;
    int32_t height = 0;
    int32_t fps = 0;
    if (!box || !box->capture ||
        !GetInt32(env, argv[1], &width) ||
        !GetInt32(env, argv[2], &height) ||
        !GetInt32(env, argv[3], &fps)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, box->capture->UpdateVideoSpec(width, height, fps));
}

napi_value NapiAttachXComponentSurface(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string component_id;
    std::string surface_id_str;
    if (argc < 2 || !GetUtf8(env, argv[0], &component_id) ||
        !GetUtf8(env, argv[1], &surface_id_str) ||
        component_id.empty() || surface_id_str.empty()) {
        return MakeBool(env, false);
    }
    char* end_ptr = nullptr;
    errno = 0;
    const unsigned long long parsed =
        std::strtoull(surface_id_str.c_str(), &end_ptr, 10);
    if (errno != 0 || end_ptr == surface_id_str.c_str() ||
        (end_ptr && *end_ptr != '\0') || parsed == 0ULL) {
        return MakeBool(env, false);
    }
    return MakeBool(
        env,
        livekit::ohos::OhosXComponentRendererRegistry::Instance().AttachSurfaceById(
            component_id, static_cast<uint64_t>(parsed)));
}

napi_value NapiDetachXComponentSurface(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string component_id;
    if (argc >= 1 && GetUtf8(env, argv[0], &component_id) && !component_id.empty()) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().DetachSurface(component_id);
    }
    return MakeUndefined(env);
}

struct CameraCaptureBox {
    std::unique_ptr<livekit::ohos::OhosCameraCapture> capture;
    cohavora_video_source* video_source = nullptr;
    std::mutex tsfn_mutex;
    napi_threadsafe_function state_tsfn = nullptr;
    std::atomic<bool> active{true};
    std::atomic<bool> logged_first_push{false};
    std::atomic<uint64_t> push_err_count{0};

    ~CameraCaptureBox() {
        Shutdown();
    }

    void Shutdown() {
        active.store(false, std::memory_order_release);
        if (capture) {
            capture->Stop();
            capture.reset();
        }
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(state_tsfn);
    }
};

napi_value NapiCameraCaptureCreate(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeNull(env);

    livekit::ohos::OhosCameraCaptureConfig cfg{};
    if (!IsNullOrUndefined(env, argv[0])) {
        cfg.width = GetPropInt32(env, argv[0], "width", 1280);
        cfg.height = GetPropInt32(env, argv[0], "height", 720);
        cfg.fps = GetPropInt32(env, argv[0], "fps", 30);
        cfg.front_camera = GetPropBool(env, argv[0], "frontCamera", true);
    }

    cohavora_video_source* video_source = nullptr;
    if (argc >= 2 && !IsNullOrUndefined(env, argv[1])) {
        video_source = UnwrapHandle<cohavora_video_source>(
            env, argv[1], HandleMagic::kVideoSource);
        if (!video_source) {
            return MakeNull(env);
        }
    }

    auto box = std::make_unique<CameraCaptureBox>();
    box->video_source = video_source;

    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        CreateThreadsafeCallback(
            env, argv[2], "cohavora_camera_capture_state",
            &CallScreenCaptureStateJs, nullptr, &box->state_tsfn);
    }

    CameraCaptureBox* raw_box = box.get();
    auto on_video = [raw_box](const lk_native_frame_descriptor& desc) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire)) {
            if (desc.release_fn) desc.release_fn(desc.release_owner, nullptr);
            return;
        }
        cohavora_video_frame_view view{};
        view.struct_size = sizeof(view);
        view.pixel_format = COHAVORA_PIXEL_FORMAT_NATIVE;
        view.width = desc.width;
        view.height = desc.height;
        view.rotation_degrees = desc.rotation_degrees;
        view.color_matrix = desc.color_matrix;
        view.color_range = desc.color_range;
        view.timestamp_us = desc.timestamp_us;
        view.has_native_descriptor = 1;
        view.native_descriptor = desc;

        if (raw_box->video_source) {
            const cohavora_status st = cohavora_video_source_push_frame(
                raw_box->video_source, &view);
            if (!raw_box->logged_first_push.exchange(true, std::memory_order_acq_rel)) {
                OH_LOG_INFO(LOG_APP,
                    "Camera push_frame first: st=%{public}d %{public}ux%{public}u",
                    static_cast<int>(st), view.width, view.height);
            }
            if (st != COHAVORA_STATUS_OK) {
                const uint64_t en = raw_box->push_err_count.fetch_add(1, std::memory_order_relaxed);
                if ((en % 60ULL) == 0ULL) {
                    OH_LOG_WARN(LOG_APP,
                        "Camera push_frame error: st=%{public}d count=%{public}llu",
                        static_cast<int>(st), static_cast<unsigned long long>(en + 1ULL));
                }
            }
            if ((st == COHAVORA_STATUS_INVALID_ARGUMENT || st == COHAVORA_STATUS_UNSUPPORTED) &&
                desc.release_fn) {
                desc.release_fn(desc.release_owner, nullptr);
            }
        } else if (desc.release_fn) {
            desc.release_fn(desc.release_owner, nullptr);
        }
    };

    auto on_state = [raw_box](int32_t state_code, int32_t error_code) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire)) return;
        napi_threadsafe_function tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(raw_box->tsfn_mutex);
            tsfn = raw_box->state_tsfn;
            if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
                tsfn = nullptr;
            }
        }
        if (tsfn) {
            auto payload = std::make_unique<ScreenCaptureStatePayload>();
            payload->state_code = state_code;
            payload->error_code = error_code;
            DispatchTsfn(tsfn, std::move(payload));
            napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        }
    };

    box->capture = livekit::ohos::OhosCameraCapture::Create(
        cfg, std::move(on_video), std::move(on_state));
    if (!box->capture) {
        return MakeNull(env);
    }

    return WrapHandle(
        env, HandleMagic::kCameraCapture, box.release(),
        [](void* p) { delete static_cast<CameraCaptureBox*>(p); });
}

napi_value NapiCameraCaptureStart(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<CameraCaptureBox>(env, argv[0], HandleMagic::kCameraCapture);
    return MakeBool(env, box && box->capture && box->capture->Start());
}

napi_value NapiCameraCaptureStop(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<CameraCaptureBox>(env, argv[0], HandleMagic::kCameraCapture);
    if (box && box->capture) {
        box->capture->Stop();
    }
    return MakeUndefined(env);
}

napi_value NapiCameraCaptureIsRunning(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<CameraCaptureBox>(env, argv[0], HandleMagic::kCameraCapture);
    return MakeBool(env, box && box->capture && box->capture->IsRunning());
}

napi_value NapiCameraCaptureDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = static_cast<CameraCaptureBox*>(
        ClearHandle(env, argv[0], HandleMagic::kCameraCapture));
    delete box;
    return MakeUndefined(env);
}

napi_value NapiCameraCaptureSetDisplayRotation(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeUndefined(env);
    auto* box = UnwrapHandle<CameraCaptureBox>(env, argv[0], HandleMagic::kCameraCapture);
    int32_t deg = 0;
    GetInt32(env, argv[1], &deg);
    if (box && box->capture) {
        box->capture->SetDisplayRotation(deg);
    }
    return MakeUndefined(env);
}

napi_value NapiCameraCaptureSwitchFacing(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeBool(env, false);
    auto* box = UnwrapHandle<CameraCaptureBox>(env, argv[0], HandleMagic::kCameraCapture);
    bool front = true;
    GetBool(env, argv[1], &front);
    return MakeBool(env, box && box->capture && box->capture->SwitchFacing(front));
}

struct MicPcm16kPayload {
    std::vector<int16_t> samples;
};

void CallMicPcm16kJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<MicPcm16kPayload> payload(static_cast<MicPcm16kPayload*>(data));
    if (!env || !js_cb || !payload) return;
    const size_t byte_len = payload->samples.size() * sizeof(int16_t);
    void* ab_data = nullptr;
    napi_value ab = nullptr;
    if (napi_create_arraybuffer(env, byte_len, &ab_data, &ab) != napi_ok || !ab) {
        return;
    }
    if (byte_len > 0 && ab_data) {
        std::memcpy(ab_data, payload->samples.data(), byte_len);
    }
    napi_value argv[1] = {ab};
    napi_value ret = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_cb, 1, argv, &ret) != napi_ok) {
        bool has_exc = false;
        napi_is_exception_pending(env, &has_exc);
        if (has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
    }
}

struct MicCaptureBox {
    std::unique_ptr<livekit::ohos::OhosMicCapture> capture;
    std::mutex state_tsfn_mutex;
    napi_threadsafe_function state_tsfn = nullptr;
    std::mutex pcm16k_tsfn_mutex;
    napi_threadsafe_function pcm16k_tsfn = nullptr;
    std::atomic<bool> active{true};

    ~MicCaptureBox() {
        Shutdown();
    }

    void Shutdown() {
        active.store(false, std::memory_order_release);
        if (capture) {
            capture->SetWebRtcAudioSink(nullptr);
            capture->SetRecorderSink(nullptr);
            capture->SetOfflineAsrSink(nullptr);
            capture->SetPcm16kSink(nullptr);
            capture->Stop();
            capture.reset();
        }
        {
            std::lock_guard<std::mutex> lock(state_tsfn_mutex);
            ReleaseTsfn(state_tsfn);
        }
        {
            std::lock_guard<std::mutex> lock(pcm16k_tsfn_mutex);
            ReleaseTsfn(pcm16k_tsfn);
        }
    }
};

napi_value NapiMicCaptureCreate(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeNull(env);

    livekit::ohos::OhosMicCaptureConfig cfg{};
    if (!IsNullOrUndefined(env, argv[0])) {
        cfg.sample_rate = GetPropInt32(env, argv[0], "sampleRate", 48000);
        cfg.channels = GetPropInt32(env, argv[0], "channels", 1);
        cfg.initial_muted = GetPropBool(env, argv[0], "initialMuted", false);
        cfg.enable_hardware_3a = GetPropBool(env, argv[0], "enableHardware3A", true);
    }

    std::shared_ptr<SafeAudioSourceBox> audio_box;
    if (!IsNullOrUndefined(env, argv[1])) {
        audio_box = ExtractAudioSourceBox(env, argv[1]);
        if (!audio_box) {
            return MakeNull(env);
        }
    }

    auto box = std::make_unique<MicCaptureBox>();
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2]) &&
        !CreateThreadsafeCallback(env, argv[2], "cohavora_mic_state",
                                  &CallScreenCaptureStateJs, nullptr, &box->state_tsfn)) {
        return MakeNull(env);
    }

    MicCaptureBox* raw_box = box.get();
    auto on_state = [raw_box](int32_t state_code, int32_t detail_code) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire)) return;
        napi_threadsafe_function tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(raw_box->state_tsfn_mutex);
            tsfn = raw_box->state_tsfn;
            if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
                tsfn = nullptr;
            }
        }
        if (tsfn) {
            auto payload = std::make_unique<ScreenCaptureStatePayload>();
            payload->state_code = state_code;
            payload->error_code = detail_code;
            DispatchTsfn(tsfn, std::move(payload));
            napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        }
    };

    box->capture = livekit::ohos::OhosMicCapture::Create(cfg, std::move(on_state));
    if (!box->capture) {
        return MakeNull(env);
    }

    if (audio_box) {
        std::weak_ptr<SafeAudioSourceBox> weak_audio = audio_box;
        box->capture->SetWebRtcAudioSink([weak_audio](const int16_t* pcm,
                                                      size_t frames,
                                                      int32_t sample_rate,
                                                      int32_t channels) {
            auto a_box = weak_audio.lock();
            if (!a_box || !pcm || frames == 0) return;
            std::lock_guard<std::mutex> lock(a_box->mutex);
            if (!a_box->source) return;
            cohavora_audio_frame_view af{};
            af.struct_size = sizeof(af);
            af.samples = pcm;
            af.samples_per_channel = frames;
            af.sample_rate = sample_rate;
            af.num_channels = channels;
            cohavora_audio_source_push_pcm(a_box->source, &af, 0);
        });
    }

    return WrapHandle(
        env, HandleMagic::kMicCapture, box.release(),
        [](void* p) { delete static_cast<MicCaptureBox*>(p); });
}

napi_value NapiMicCaptureStart(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    return MakeBool(env, box && box->capture && box->capture->Start());
}

napi_value NapiMicCaptureStop(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
        if (box && box->capture) {
            box->capture->Stop();
        }
    }
    return MakeUndefined(env);
}

napi_value NapiMicCaptureDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = static_cast<MicCaptureBox*>(
            ClearHandle(env, argv[0], HandleMagic::kMicCapture));
        delete box;
    }
    return MakeUndefined(env);
}

napi_value NapiMicCaptureIsRunning(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeBool(env, false);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    return MakeBool(env, box && box->capture && box->capture->IsRunning());
}

napi_value NapiMicCaptureSetMuted(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 2) {
        auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
        bool muted = false;
        if (box && box->capture && GetBool(env, argv[1], &muted)) {
            box->capture->SetMuted(muted);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiMicCaptureSetHardware3A(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeBool(env, false);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    bool enabled = true;
    if (!box || !box->capture || !GetBool(env, argv[1], &enabled)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, box->capture->SetHardware3A(enabled));
}

napi_value NapiMicCaptureGetAudioLevel(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeDouble(env, 0.0);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    return MakeDouble(env, (box && box->capture) ? box->capture->GetAudioLevel() : 0.0);
}

napi_value NapiMicCaptureAttachRecorder(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    if (!box || !box->capture) return MakeUndefined(env);

    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        box->capture->SetRecorderSink(nullptr);
        return MakeUndefined(env);
    }
    auto rec_box = ExtractRecorderSafeBoxFromNapiArg(env, argv[1]);
    if (!rec_box) {
        box->capture->SetRecorderSink(nullptr);
        return MakeUndefined(env);
    }
    std::weak_ptr<SafeRecorderBox> weak_rec = rec_box;
    box->capture->SetRecorderSink([weak_rec](const int16_t* pcm,
                                             size_t frames,
                                             int32_t sample_rate,
                                             int32_t channels) {
        auto r_box = weak_rec.lock();
        if (!r_box || !pcm || frames == 0) return;
        std::lock_guard<std::mutex> lock(r_box->mutex);
        if (!r_box->recorder) return;
        cohavora_recorder_feed_local_pcm(
            r_box->recorder, pcm, frames, sample_rate, channels);
    });
    return MakeUndefined(env);
}

napi_value NapiMicCaptureAttachOfflineAsr(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    if (!box || !box->capture) return MakeUndefined(env);

    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        box->capture->SetOfflineAsrSink(nullptr);
        return MakeUndefined(env);
    }
    std::string speaker;
    std::string track_epoch;
    if (argc >= 3) GetOptionalUtf8(env, argv[2], &speaker);
    if (argc >= 4) GetOptionalUtf8(env, argv[3], &track_epoch);

    livekit::ohos::OhosMicPcmSinkFn sink;
    if (CreateOfflineAsrNativeSink(
            env, argv[1], std::move(speaker), std::move(track_epoch), &sink)) {
        box->capture->SetOfflineAsrSink(std::move(sink));
    } else {
        box->capture->SetOfflineAsrSink(nullptr);
    }
    return MakeUndefined(env);
}

napi_value NapiMicCaptureSetPcm16kCallback(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<MicCaptureBox>(env, argv[0], HandleMagic::kMicCapture);
    if (!box || !box->capture) return MakeUndefined(env);

    box->capture->SetPcm16kSink(nullptr);
    {
        std::lock_guard<std::mutex> lock(box->pcm16k_tsfn_mutex);
        ReleaseTsfn(box->pcm16k_tsfn);
    }
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        return MakeUndefined(env);
    }

    napi_threadsafe_function tsfn = nullptr;
    if (!CreateThreadsafeCallback(env, argv[1], "cohavora_mic_pcm16k",
                                  &CallMicPcm16kJs, nullptr, &tsfn, 8)) {
        return MakeUndefined(env);
    }
    {
        std::lock_guard<std::mutex> lock(box->pcm16k_tsfn_mutex);
        box->pcm16k_tsfn = tsfn;
    }

    MicCaptureBox* raw_box = box;
    box->capture->SetPcm16kSink([raw_box](const int16_t* pcm,
                                          size_t frames,
                                          int32_t /*sample_rate*/,
                                          int32_t channels) {
        if (!raw_box || !raw_box->active.load(std::memory_order_acquire) ||
            !pcm || frames == 0) {
            return;
        }
        napi_threadsafe_function fn = nullptr;
        {
            std::lock_guard<std::mutex> lock(raw_box->pcm16k_tsfn_mutex);
            fn = raw_box->pcm16k_tsfn;
            if (fn && napi_acquire_threadsafe_function(fn) != napi_ok) {
                fn = nullptr;
            }
        }
        if (!fn) return;
        const size_t total = frames * static_cast<size_t>(std::max<int32_t>(1, channels));
        auto payload = std::make_unique<MicPcm16kPayload>();
        payload->samples.assign(pcm, pcm + total);
        DispatchTsfn(fn, std::move(payload));
        napi_release_threadsafe_function(fn, napi_tsfn_release);
    });
    return MakeUndefined(env);
}

} // namespace

void RegisterXComponentRenderNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("xcomponentBindTrackTarget", &NapiXComponentBindTrackTarget));
    out.push_back(MakeMethod("xcomponentUnbindTrackTarget", &NapiXComponentUnbindTrackTarget));
    out.push_back(MakeMethod("xcomponentUnbindAllForRoom", &NapiXComponentUnbindAllForRoom));
    out.push_back(MakeMethod("xcomponentUnregister", &NapiXComponentUnregister));
    out.push_back(MakeMethod("xcomponentSetRenderOptions", &NapiXComponentSetRenderOptions));
    out.push_back(MakeMethod("xcomponentSetFrameSizeCallback", &NapiXComponentSetFrameSizeCallback));
    out.push_back(MakeMethod("attachXComponentSurface", &NapiAttachXComponentSurface));
    out.push_back(MakeMethod("detachXComponentSurface", &NapiDetachXComponentSurface));
    out.push_back(MakeMethod("xcomponentSubmitVideoFrame", &NapiXComponentSubmitVideoFrame));
    out.push_back(MakeMethod("xcomponentSubmitCpuFrame", &NapiXComponentSubmitCpuFrame));
    out.push_back(MakeMethod("xcomponentSubmitLocalCameraCpuFrame", &NapiXComponentSubmitLocalCameraCpuFrame));
    out.push_back(MakeMethod("xcomponentGetStats", &NapiXComponentGetStats));
    out.push_back(MakeMethod("screenCaptureCreate", &NapiScreenCaptureCreate));
    out.push_back(MakeMethod("screenCaptureStart", &NapiScreenCaptureStart));
    out.push_back(MakeMethod("screenCaptureStop", &NapiScreenCaptureStop));
    out.push_back(MakeMethod("screenCaptureIsRunning", &NapiScreenCaptureIsRunning));
    out.push_back(MakeMethod("screenCaptureSetPaused", &NapiScreenCaptureSetPaused));
    out.push_back(MakeMethod("screenCapturePresentPicker", &NapiScreenCapturePresentPicker));
    out.push_back(MakeMethod("screenCaptureUpdateVideoSpec", &NapiScreenCaptureUpdateVideoSpec));
    out.push_back(MakeMethod("screenCaptureDestroy", &NapiScreenCaptureDestroy));
    out.push_back(MakeMethod("micCaptureCreate", &NapiMicCaptureCreate));
    out.push_back(MakeMethod("micCaptureStart", &NapiMicCaptureStart));
    out.push_back(MakeMethod("micCaptureStop", &NapiMicCaptureStop));
    out.push_back(MakeMethod("micCaptureDestroy", &NapiMicCaptureDestroy));
    out.push_back(MakeMethod("micCaptureIsRunning", &NapiMicCaptureIsRunning));
    out.push_back(MakeMethod("micCaptureSetMuted", &NapiMicCaptureSetMuted));
    out.push_back(MakeMethod("micCaptureSetHardware3A", &NapiMicCaptureSetHardware3A));
    out.push_back(MakeMethod("micCaptureGetAudioLevel", &NapiMicCaptureGetAudioLevel));
    out.push_back(MakeMethod("micCaptureAttachRecorder", &NapiMicCaptureAttachRecorder));
    out.push_back(MakeMethod("micCaptureAttachOfflineAsr", &NapiMicCaptureAttachOfflineAsr));
    out.push_back(MakeMethod("micCaptureSetPcm16kCallback", &NapiMicCaptureSetPcm16kCallback));
    out.push_back(MakeMethod("cameraCaptureCreate", &NapiCameraCaptureCreate));
    out.push_back(MakeMethod("cameraCaptureStart", &NapiCameraCaptureStart));
    out.push_back(MakeMethod("cameraCaptureStop", &NapiCameraCaptureStop));
    out.push_back(MakeMethod("cameraCaptureIsRunning", &NapiCameraCaptureIsRunning));
    out.push_back(MakeMethod("cameraCaptureSetDisplayRotation", &NapiCameraCaptureSetDisplayRotation));
    out.push_back(MakeMethod("cameraCaptureSwitchFacing", &NapiCameraCaptureSwitchFacing));
    out.push_back(MakeMethod("cameraCaptureDestroy", &NapiCameraCaptureDestroy));
}

} // namespace cohavora::ohos_napi
