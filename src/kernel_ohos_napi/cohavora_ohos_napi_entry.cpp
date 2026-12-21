// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "kernel_c/cohavora_kernel_c.h"
#include "rtc/ohos/audio_device_ohos.h"
#include "rtc/ohos/ohos_avcodec_video_encoder.h"
#include "rtc/ohos/ohos_log.h"
#include "rtc/ohos/ohos_native_image_reader.h"
#include "rtc/ohos/ohos_tls_bridge.h"
#include "rtc/ohos/ohos_xcomponent_renderer.h"

#include <ace/xcomponent/native_interface_xcomponent.h>
#include <napi/native_api.h>

#include <atomic>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <vector>

namespace {

std::once_flag g_platform_hooks_once;

void EnsureOhosPlatformHooksRegistered() {
    std::call_once(g_platform_hooks_once, []() {
        livekit::ohos::RegisterOhosAudioDeviceHooks();
        livekit::ohos::RegisterOhosVideoCodecHooks();
        livekit::ohos::RegisterOhosNativeVideoFrameHooks();
        livekit::ohos::RegisterOhosTlsTrustBridge();

        livekit::ohos::CohavoraVideoFrameOps ops{};
        ops.retain = &cohavora_video_frame_retain;
        ops.release_with_sync = &cohavora_video_frame_release_with_sync;
        ops.get_view = &cohavora_video_frame_get_view;
        ops.notify_rendered = &cohavora_video_frame_notify_rendered_v1;
        ops.get_metadata = &cohavora_video_frame_get_metadata;
        ops.report_presentation = &cohavora_room_report_frame_presentation_v1;
        livekit::ohos::OhosXComponentRendererRegistry::Instance().SetFrameOps(ops);

        COHAVORA_OHOS_LOGI("Cohavora OHOS platform hooks initialized");
    });
}

void MaybeRegisterXComponentFromExports(napi_env env, napi_value exports) {
    if (!env || !exports) return;
    bool has_prop = false;
    if (napi_has_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &has_prop) != napi_ok ||
        !has_prop) {
        return;
    }
    napi_value export_instance = nullptr;
    if (napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &export_instance) != napi_ok ||
        !export_instance) {
        return;
    }
    OH_NativeXComponent* xcomponent = nullptr;
    if (napi_unwrap(env, export_instance, reinterpret_cast<void**>(&xcomponent)) == napi_ok &&
        xcomponent) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().RegisterNativeXComponent(xcomponent);
    }
}

void OnOhosNapiEnvCleanup(void* data) {
    cohavora::ohos_napi::MarkEnvDestroying(static_cast<napi_env>(data));
}

napi_value NapiInitOhosBridge(napi_env env, napi_value exports) {
    cohavora::ohos_napi::SetJsMainThreadId();
    cohavora::ohos_napi::MarkEnvInitialized(env);
    napi_add_env_cleanup_hook(env, &OnOhosNapiEnvCleanup, env);

    EnsureOhosPlatformHooksRegistered();
    MaybeRegisterXComponentFromExports(env, exports);

    std::vector<napi_property_descriptor> props;
    props.reserve(260);
    cohavora::ohos_napi::RegisterKernelCNapiMethods(props);
    cohavora::ohos_napi::RegisterBusinessCNapiMethods(props);
    cohavora::ohos_napi::RegisterAutomationWsNapiMethods(props);
    cohavora::ohos_napi::RegisterXComponentRenderNapiMethods(props);
    cohavora::ohos_napi::RegisterVisualEffects(props);
    cohavora::ohos_napi::RegisterOfflineAsrNapiMethods(props);
    cohavora::ohos_napi::RegisterProtocolBridgeNapiMethods(props);
    cohavora::ohos_napi::RegisterDanmakuPollNapiMethods(props);
    cohavora::ohos_napi::RegisterMediaPluginNapiMethods(props);

    if (!props.empty() && exports) {
        napi_define_properties(env, exports, props.size(), props.data());
    }
    return exports;
}

napi_module g_cohavora_ohos_napi_module = {
    NAPI_MODULE_VERSION,
    0,
    nullptr,
    &NapiInitOhosBridge,
    "cohavora_ohos_napi",
    nullptr,
    {nullptr, nullptr, nullptr, nullptr},
};

} // namespace

extern "C" {

int __real_clock_gettime(clockid_t clk_id, struct timespec* tp);

// Clamp CLOCK_MONOTONIC inside libcohavora_ohos_napi.so so direct POSIX clock
// callers in libwebrtc.a (e.g. webrtc::SystemTimeNanos) never regress.
int __wrap_clock_gettime(clockid_t clk_id, struct timespec* tp) {
    const int rc = __real_clock_gettime(clk_id, tp);
    if (rc == 0 && tp != nullptr && clk_id == CLOCK_MONOTONIC) {
        constexpr int64_t kNanosPerSec = 1'000'000'000LL;
        const int64_t raw_ns =
            static_cast<int64_t>(tp->tv_sec) * kNanosPerSec +
            static_cast<int64_t>(tp->tv_nsec);
        static std::atomic<int64_t> last_ns{0};
        int64_t prev = last_ns.load(std::memory_order_acquire);
        while (raw_ns > prev) {
            if (last_ns.compare_exchange_weak(
                    prev, raw_ns, std::memory_order_acq_rel, std::memory_order_acquire)) {
                return 0;
            }
        }
        if (prev > 0) {
            tp->tv_sec = static_cast<time_t>(prev / kNanosPerSec);
            tp->tv_nsec = static_cast<long>(prev % kNanosPerSec);
        }
    }
    return rc;
}

} // extern "C"

extern "C" __attribute__((constructor)) void RegisterCohavoraOhosNapiModule(void) {
    napi_module_register(&g_cohavora_ohos_napi_module);
}
