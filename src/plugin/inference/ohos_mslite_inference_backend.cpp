// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/inference_backend.h"

#if defined(__OHOS__)

#include <dlfcn.h>
#include <mindspore/context.h>
#include <mindspore/data_type.h>
#include <mindspore/format.h>
#include <mindspore/model.h>
#include <mindspore/status.h>
#include <mindspore/tensor.h>
#include <mindspore/types.h>

#if __has_include(<CANNKit/hiai_helper.h>)
#include <CANNKit/hiai_helper.h>
#define COHAVORA_HAS_OHOS_CANNKIT 1
#else
#define COHAVORA_HAS_OHOS_CANNKIT 0
#endif

#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cohavora::plugin {
namespace {

struct MsliteApiTable {
    decltype(&::OH_AI_ContextCreate) ContextCreate = nullptr;
    decltype(&::OH_AI_ContextDestroy) ContextDestroy = nullptr;
    decltype(&::OH_AI_ContextSetThreadNum) ContextSetThreadNum = nullptr;
    decltype(&::OH_AI_ContextSetThreadAffinityMode) ContextSetThreadAffinityMode = nullptr;
    decltype(&::OH_AI_ContextAddDeviceInfo) ContextAddDeviceInfo = nullptr;
    decltype(&::OH_AI_DeviceInfoCreate) DeviceInfoCreate = nullptr;
    decltype(&::OH_AI_DeviceInfoDestroy) DeviceInfoDestroy = nullptr;
    decltype(&::OH_AI_DeviceInfoSetEnableFP16) DeviceInfoSetEnableFP16 = nullptr;

    // NNRt APIs (@since 10)
    decltype(&::OH_AI_GetAllNNRTDeviceDescs) GetAllNNRTDeviceDescs = nullptr;
    decltype(&::OH_AI_GetElementOfNNRTDeviceDescs) GetElementOfNNRTDeviceDescs = nullptr;
    decltype(&::OH_AI_DestroyAllNNRTDeviceDescs) DestroyAllNNRTDeviceDescs = nullptr;
    decltype(&::OH_AI_GetDeviceIdFromNNRTDeviceDesc) GetDeviceIdFromNNRTDeviceDesc = nullptr;
    decltype(&::OH_AI_GetNameFromNNRTDeviceDesc) GetNameFromNNRTDeviceDesc = nullptr;
    decltype(&::OH_AI_GetTypeFromNNRTDeviceDesc) GetTypeFromNNRTDeviceDesc = nullptr;
    decltype(&::OH_AI_CreateNNRTDeviceInfoByName) CreateNNRTDeviceInfoByName = nullptr;
    decltype(&::OH_AI_CreateNNRTDeviceInfoByType) CreateNNRTDeviceInfoByType = nullptr;
    decltype(&::OH_AI_DeviceInfoSetDeviceId) DeviceInfoSetDeviceId = nullptr;
    decltype(&::OH_AI_DeviceInfoSetPerformanceMode) DeviceInfoSetPerformanceMode = nullptr;
    decltype(&::OH_AI_DeviceInfoSetPriority) DeviceInfoSetPriority = nullptr;
    decltype(&::OH_AI_DeviceInfoAddExtension) DeviceInfoAddExtension = nullptr;

    // Model APIs (@since 9)
    decltype(&::OH_AI_ModelCreate) ModelCreate = nullptr;
    decltype(&::OH_AI_ModelDestroy) ModelDestroy = nullptr;
    decltype(&::OH_AI_ModelBuild) ModelBuild = nullptr;
    decltype(&::OH_AI_ModelPredict) ModelPredict = nullptr;
    decltype(&::OH_AI_ModelGetInputs) ModelGetInputs = nullptr;
    decltype(&::OH_AI_ModelGetOutputs) ModelGetOutputs = nullptr;

    // Tensor APIs (@since 9)
    decltype(&::OH_AI_TensorGetDataType) TensorGetDataType = nullptr;
    decltype(&::OH_AI_TensorGetShape) TensorGetShape = nullptr;
    decltype(&::OH_AI_TensorGetFormat) TensorGetFormat = nullptr;
    decltype(&::OH_AI_TensorGetData) TensorGetData = nullptr;
    decltype(&::OH_AI_TensorGetMutableData) TensorGetMutableData = nullptr;
    decltype(&::OH_AI_TensorGetElementNum) TensorGetElementNum = nullptr;
    decltype(&::OH_AI_TensorGetDataSize) TensorGetDataSize = nullptr;
    decltype(&::OH_AI_TensorSetUserData) TensorSetUserData = nullptr;

    // Optional CANNKit NPU availability probe (@since 11)
    const char* (*HiAIGetVersion)(void) = nullptr;

    [[nodiscard]] bool IsCoreComplete() const noexcept {
        return ContextCreate && ContextDestroy && ContextSetThreadNum &&
               ContextAddDeviceInfo && DeviceInfoCreate && DeviceInfoDestroy &&
               ModelCreate && ModelDestroy && ModelBuild && ModelPredict &&
               ModelGetInputs && ModelGetOutputs && TensorGetDataType &&
               TensorGetShape && TensorGetFormat && TensorGetData &&
               TensorGetMutableData && TensorGetElementNum && TensorGetDataSize;
    }

    [[nodiscard]] bool HasNnrt() const noexcept {
        return GetAllNNRTDeviceDescs && GetElementOfNNRTDeviceDescs &&
               DestroyAllNNRTDeviceDescs && GetDeviceIdFromNNRTDeviceDesc &&
               GetTypeFromNNRTDeviceDesc && CreateNNRTDeviceInfoByType;
    }
};

struct MsliteSharedRuntime {
    std::mutex mutex;
    bool attempted = false;
    bool loaded = false;
    bool can_use_npu = false;
    void* mslite_lib = nullptr;
    void* hiai_lib = nullptr;
    MsliteApiTable api;
    std::string version_string;

    static MsliteSharedRuntime& Instance() {
        static MsliteSharedRuntime inst;
        return inst;
    }

    template <typename Fn>
    static Fn Resolve(void* handle, const char* name) {
        return handle ? reinterpret_cast<Fn>(::dlsym(handle, name)) : nullptr;
    }

    bool EnsureLoaded() {
        std::lock_guard<std::mutex> lock(mutex);
        if (loaded) {
            return true;
        }
        if (attempted) {
            return false;
        }
        attempted = true;

        mslite_lib = ::dlopen("libmindspore_lite_ndk.so", RTLD_NOW | RTLD_LOCAL);
        if (!mslite_lib) {
            return false;
        }

        api.ContextCreate = Resolve<decltype(&::OH_AI_ContextCreate)>(mslite_lib, "OH_AI_ContextCreate");
        api.ContextDestroy = Resolve<decltype(&::OH_AI_ContextDestroy)>(mslite_lib, "OH_AI_ContextDestroy");
        api.ContextSetThreadNum = Resolve<decltype(&::OH_AI_ContextSetThreadNum)>(mslite_lib, "OH_AI_ContextSetThreadNum");
        api.ContextSetThreadAffinityMode = Resolve<decltype(&::OH_AI_ContextSetThreadAffinityMode)>(mslite_lib, "OH_AI_ContextSetThreadAffinityMode");
        api.ContextAddDeviceInfo = Resolve<decltype(&::OH_AI_ContextAddDeviceInfo)>(mslite_lib, "OH_AI_ContextAddDeviceInfo");
        api.DeviceInfoCreate = Resolve<decltype(&::OH_AI_DeviceInfoCreate)>(mslite_lib, "OH_AI_DeviceInfoCreate");
        api.DeviceInfoDestroy = Resolve<decltype(&::OH_AI_DeviceInfoDestroy)>(mslite_lib, "OH_AI_DeviceInfoDestroy");
        api.DeviceInfoSetEnableFP16 = Resolve<decltype(&::OH_AI_DeviceInfoSetEnableFP16)>(mslite_lib, "OH_AI_DeviceInfoSetEnableFP16");

        api.GetAllNNRTDeviceDescs = Resolve<decltype(&::OH_AI_GetAllNNRTDeviceDescs)>(mslite_lib, "OH_AI_GetAllNNRTDeviceDescs");
        api.GetElementOfNNRTDeviceDescs = Resolve<decltype(&::OH_AI_GetElementOfNNRTDeviceDescs)>(mslite_lib, "OH_AI_GetElementOfNNRTDeviceDescs");
        api.DestroyAllNNRTDeviceDescs = Resolve<decltype(&::OH_AI_DestroyAllNNRTDeviceDescs)>(mslite_lib, "OH_AI_DestroyAllNNRTDeviceDescs");
        api.GetDeviceIdFromNNRTDeviceDesc = Resolve<decltype(&::OH_AI_GetDeviceIdFromNNRTDeviceDesc)>(mslite_lib, "OH_AI_GetDeviceIdFromNNRTDeviceDesc");
        api.GetNameFromNNRTDeviceDesc = Resolve<decltype(&::OH_AI_GetNameFromNNRTDeviceDesc)>(mslite_lib, "OH_AI_GetNameFromNNRTDeviceDesc");
        api.GetTypeFromNNRTDeviceDesc = Resolve<decltype(&::OH_AI_GetTypeFromNNRTDeviceDesc)>(mslite_lib, "OH_AI_GetTypeFromNNRTDeviceDesc");
        api.CreateNNRTDeviceInfoByName = Resolve<decltype(&::OH_AI_CreateNNRTDeviceInfoByName)>(mslite_lib, "OH_AI_CreateNNRTDeviceInfoByName");
        api.CreateNNRTDeviceInfoByType = Resolve<decltype(&::OH_AI_CreateNNRTDeviceInfoByType)>(mslite_lib, "OH_AI_CreateNNRTDeviceInfoByType");
        api.DeviceInfoSetDeviceId = Resolve<decltype(&::OH_AI_DeviceInfoSetDeviceId)>(mslite_lib, "OH_AI_DeviceInfoSetDeviceId");
        api.DeviceInfoSetPerformanceMode = Resolve<decltype(&::OH_AI_DeviceInfoSetPerformanceMode)>(mslite_lib, "OH_AI_DeviceInfoSetPerformanceMode");
        api.DeviceInfoSetPriority = Resolve<decltype(&::OH_AI_DeviceInfoSetPriority)>(mslite_lib, "OH_AI_DeviceInfoSetPriority");
        api.DeviceInfoAddExtension = Resolve<decltype(&::OH_AI_DeviceInfoAddExtension)>(mslite_lib, "OH_AI_DeviceInfoAddExtension");

        api.ModelCreate = Resolve<decltype(&::OH_AI_ModelCreate)>(mslite_lib, "OH_AI_ModelCreate");
        api.ModelDestroy = Resolve<decltype(&::OH_AI_ModelDestroy)>(mslite_lib, "OH_AI_ModelDestroy");
        api.ModelBuild = Resolve<decltype(&::OH_AI_ModelBuild)>(mslite_lib, "OH_AI_ModelBuild");
        api.ModelPredict = Resolve<decltype(&::OH_AI_ModelPredict)>(mslite_lib, "OH_AI_ModelPredict");
        api.ModelGetInputs = Resolve<decltype(&::OH_AI_ModelGetInputs)>(mslite_lib, "OH_AI_ModelGetInputs");
        api.ModelGetOutputs = Resolve<decltype(&::OH_AI_ModelGetOutputs)>(mslite_lib, "OH_AI_ModelGetOutputs");

        api.TensorGetDataType = Resolve<decltype(&::OH_AI_TensorGetDataType)>(mslite_lib, "OH_AI_TensorGetDataType");
        api.TensorGetShape = Resolve<decltype(&::OH_AI_TensorGetShape)>(mslite_lib, "OH_AI_TensorGetShape");
        api.TensorGetFormat = Resolve<decltype(&::OH_AI_TensorGetFormat)>(mslite_lib, "OH_AI_TensorGetFormat");
        api.TensorGetData = Resolve<decltype(&::OH_AI_TensorGetData)>(mslite_lib, "OH_AI_TensorGetData");
        api.TensorGetMutableData = Resolve<decltype(&::OH_AI_TensorGetMutableData)>(mslite_lib, "OH_AI_TensorGetMutableData");
        api.TensorGetElementNum = Resolve<decltype(&::OH_AI_TensorGetElementNum)>(mslite_lib, "OH_AI_TensorGetElementNum");
        api.TensorGetDataSize = Resolve<decltype(&::OH_AI_TensorGetDataSize)>(mslite_lib, "OH_AI_TensorGetDataSize");
        api.TensorSetUserData = Resolve<decltype(&::OH_AI_TensorSetUserData)>(mslite_lib, "OH_AI_TensorSetUserData");

        if (!api.IsCoreComplete()) {
            ::dlclose(mslite_lib);
            mslite_lib = nullptr;
            api = MsliteApiTable{};
            return false;
        }

        // Probe CANNKit HiAI Foundation availability (@since 4.1.0(11)):
        // Per hiai_helper.h, if X1 in "A1A2A3.X1X2X3.Y1Y2Y3.Z1Z2Z3" != '0', NPU is supported.
        hiai_lib = ::dlopen("libhiai_foundation.so", RTLD_NOW | RTLD_LOCAL);
        if (hiai_lib) {
#if COHAVORA_HAS_OHOS_CANNKIT
            api.HiAIGetVersion = Resolve<decltype(&::HMS_HiAI_GetVersion)>(hiai_lib, "HMS_HiAI_GetVersion");
#else
            api.HiAIGetVersion = Resolve<const char* (*)(void)>(hiai_lib, "HMS_HiAI_GetVersion");
#endif
            if (api.HiAIGetVersion) {
                const char* hiai_ver = api.HiAIGetVersion();
                if (hiai_ver && *hiai_ver) {
                    version_string = hiai_ver;
                    const char* dot1 = std::strchr(hiai_ver, '.');
                    if (dot1 && dot1[1] != '\0' && dot1[1] != '0') {
                        can_use_npu = true;
                    }
                }
            }
        }

        // Also probe NNRt accelerator descriptors directly.
        if (!can_use_npu && api.HasNnrt()) {
            size_t count = 0;
            NNRTDeviceDesc* descs = api.GetAllNNRTDeviceDescs(&count);
            if (descs && count > 0) {
                for (size_t i = 0; i < count; ++i) {
                    NNRTDeviceDesc* d = api.GetElementOfNNRTDeviceDescs(descs, i);
                    if (d && api.GetTypeFromNNRTDeviceDesc(d) == OH_AI_NNRTDEVICE_ACCELERATOR) {
                        can_use_npu = true;
                        break;
                    }
                }
            }
            if (descs) {
                api.DestroyAllNNRTDeviceDescs(&descs);
            }
        }

        loaded = true;
        return true;
    }
};

uint64_t NowMicros() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

struct MsliteSessionWrapper {
    OH_AI_ModelHandle model = nullptr;
    bool using_nnrt_npu = false;
    bool using_model_cache = false;
    OH_AI_DataType input_type = OH_AI_DATATYPE_NUMBERTYPE_FLOAT32;
    detail::TensorLayout input_layout = detail::TensorLayout::NHWC;
    uint32_t input_width = 0;
    uint32_t input_height = 0;

    void Reset(const MsliteApiTable& api) noexcept {
        if (model && api.ModelDestroy) {
            api.ModelDestroy(&model);
        }
        model = nullptr;
        using_nnrt_npu = false;
        using_model_cache = false;
        input_width = 0;
        input_height = 0;
    }
};

OH_AI_ContextHandle CreateMsliteContext(const MsliteApiTable& api,
                                        const InferenceSessionOptions& opts,
                                        bool try_nnrt_npu,
                                        bool& out_has_nnrt) {
    out_has_nnrt = false;
    OH_AI_ContextHandle ctx = api.ContextCreate();
    if (!ctx) {
        return nullptr;
    }
    api.ContextSetThreadNum(ctx, static_cast<int32_t>(std::clamp<uint32_t>(opts.max_threads, 1, 4)));
    if (api.ContextSetThreadAffinityMode) {
        api.ContextSetThreadAffinityMode(ctx, 1); // big cores first
    }

    if (try_nnrt_npu && api.HasNnrt()) {
        OH_AI_DeviceInfoHandle nnrt_dev = nullptr;
        size_t count = 0;
        NNRTDeviceDesc* descs = api.GetAllNNRTDeviceDescs(&count);
        if (descs && count > 0) {
            for (size_t i = 0; i < count; ++i) {
                NNRTDeviceDesc* d = api.GetElementOfNNRTDeviceDescs(descs, i);
                if (!d) {
                    continue;
                }
                if (api.GetTypeFromNNRTDeviceDesc(d) == OH_AI_NNRTDEVICE_ACCELERATOR) {
                    const char* name = api.GetNameFromNNRTDeviceDesc
                                           ? api.GetNameFromNNRTDeviceDesc(d)
                                           : nullptr;
                    if (name && api.CreateNNRTDeviceInfoByName) {
                        nnrt_dev = api.CreateNNRTDeviceInfoByName(name);
                    }
                    if (!nnrt_dev) {
                        nnrt_dev = api.CreateNNRTDeviceInfoByType(OH_AI_NNRTDEVICE_ACCELERATOR);
                    }
                    if (nnrt_dev && api.DeviceInfoSetDeviceId) {
                        api.DeviceInfoSetDeviceId(nnrt_dev, api.GetDeviceIdFromNNRTDeviceDesc(d));
                    }
                    break;
                }
            }
        }
        if (descs) {
            api.DestroyAllNNRTDeviceDescs(&descs);
        }

        if (nnrt_dev) {
            if (api.DeviceInfoSetPerformanceMode) {
                api.DeviceInfoSetPerformanceMode(nnrt_dev, OH_AI_PERFORMANCE_HIGH);
            }
            if (api.DeviceInfoSetPriority) {
                api.DeviceInfoSetPriority(nnrt_dev, OH_AI_PRIORITY_HIGH);
            }
            if (api.DeviceInfoSetEnableFP16) {
                api.DeviceInfoSetEnableFP16(nnrt_dev, opts.allow_fp16);
            }
            if (!opts.optimized_model_cache_dir.empty() && api.DeviceInfoAddExtension) {
                api.DeviceInfoAddExtension(
                    nnrt_dev, "CachePath",
                    opts.optimized_model_cache_dir.c_str(),
                    opts.optimized_model_cache_dir.size());
            }
            api.ContextAddDeviceInfo(ctx, nnrt_dev);
            out_has_nnrt = true;
        }
    }

    // Always append CPU device info as fallback inside the same context (or sole device in CPU mode).
    OH_AI_DeviceInfoHandle cpu_dev = api.DeviceInfoCreate(OH_AI_DEVICETYPE_CPU);
    if (cpu_dev) {
        if (api.DeviceInfoSetEnableFP16) {
            api.DeviceInfoSetEnableFP16(cpu_dev, opts.allow_fp16);
        }
        api.ContextAddDeviceInfo(ctx, cpu_dev);
    }
    return ctx;
}

bool BuildMsliteSession(MsliteSharedRuntime& rt,
                        const ModelBlobView& blob,
                        const InferenceSessionOptions& opts,
                        uint32_t fallback_w,
                        uint32_t fallback_h,
                        MsliteSessionWrapper& wrap) {
    const auto& api = rt.api;
    wrap.Reset(api);
    if (!blob.IsValid()) {
        return false;
    }

    auto try_build = [&](bool try_npu) -> bool {
        bool has_nnrt = false;
        OH_AI_ContextHandle ctx = CreateMsliteContext(api, opts, try_npu, has_nnrt);
        if (!ctx) {
            return false;
        }
        if (try_npu && !has_nnrt) {
            api.ContextDestroy(&ctx);
            return false;
        }
        OH_AI_ModelHandle model = api.ModelCreate();
        if (!model) {
            api.ContextDestroy(&ctx);
            return false;
        }
        const OH_AI_Status st =
            api.ModelBuild(model, blob.data, blob.size, OH_AI_MODELTYPE_MINDIR, ctx);
        api.ContextDestroy(&ctx);
        if (st != OH_AI_STATUS_SUCCESS) {
            api.ModelDestroy(&model);
            return false;
        }
        wrap.model = model;
        wrap.using_nnrt_npu = has_nnrt;
        wrap.using_model_cache = has_nnrt && !opts.optimized_model_cache_dir.empty() &&
                                 (api.DeviceInfoAddExtension != nullptr);
        return true;
    };

    const bool want_npu =
        (opts.device_preference != InferenceDevicePreference::CpuOnly) && rt.can_use_npu;
    bool built = false;
    if (want_npu) {
        built = try_build(true);
    }
    if (!built) {
        built = try_build(false);
    }
    if (!built) {
        return false;
    }

    const OH_AI_TensorHandleArray inputs = api.ModelGetInputs(wrap.model);
    const OH_AI_TensorHandleArray outputs = api.ModelGetOutputs(wrap.model);
    if (inputs.handle_num == 0 || !inputs.handle_list || outputs.handle_num == 0 ||
        !outputs.handle_list) {
        wrap.Reset(api);
        return false;
    }

    const OH_AI_TensorHandle in_t = inputs.handle_list[0];
    wrap.input_type = api.TensorGetDataType(in_t);
    const OH_AI_Format fmt = api.TensorGetFormat(in_t);
    size_t shape_num = 0;
    const int64_t* shape = api.TensorGetShape(in_t, &shape_num);
    if (shape && shape_num == 4) {
        if (fmt == OH_AI_FORMAT_NCHW || (shape[1] == 3 && shape[3] != 3)) {
            wrap.input_layout = detail::TensorLayout::NCHW;
            wrap.input_height = shape[2] > 0 ? static_cast<uint32_t>(shape[2]) : fallback_h;
            wrap.input_width = shape[3] > 0 ? static_cast<uint32_t>(shape[3]) : fallback_w;
        } else {
            wrap.input_layout = detail::TensorLayout::NHWC;
            wrap.input_height = shape[1] > 0 ? static_cast<uint32_t>(shape[1]) : fallback_h;
            wrap.input_width = shape[2] > 0 ? static_cast<uint32_t>(shape[2]) : fallback_w;
        }
    } else {
        wrap.input_layout = detail::TensorLayout::NHWC;
        wrap.input_width = fallback_w;
        wrap.input_height = fallback_h;
    }
    return true;
}

} // namespace

class OhosMsliteInferenceBackend final : public IInferenceBackend {
public:
    ~OhosMsliteInferenceBackend() override { Shutdown(); }

    InferenceBackendInfo Info() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceBackendInfo info;
        info.backend_kind = runtime_loaded_ ? InferenceBackendKind::MindSporeLite
                                            : InferenceBackendKind::Fallback;
        if (!runtime_loaded_) {
            info.backend_name = "mslite-fallback-cpu";
        } else if (seg_session_.using_nnrt_npu || landmark_session_.using_nnrt_npu ||
                   det_session_.using_nnrt_npu) {
            info.backend_name = "mslite-nnrt-npu";
            info.hardware_accelerated = true;
        } else {
            info.backend_name = "mslite-cpu";
        }
        info.runtime_version = runtime_version_;
        info.runtime_library_loaded = runtime_loaded_;
        info.segmentation_model_ready = (seg_session_.model != nullptr);
        info.face_detector_model_ready = (det_session_.model != nullptr);
        info.face_landmark_model_ready = (landmark_session_.model != nullptr);
        info.model_cache_enabled = (seg_session_.using_model_cache ||
                                    landmark_session_.using_model_cache ||
                                    det_session_.using_model_cache);
        return info;
    }

    bool Initialize(const InferenceSessionOptions& options,
                    const InferenceModelAssets& assets,
                    std::string* error_out) override {
        std::lock_guard<std::mutex> lock(mutex_);
        ShutdownLocked();

        options_ = options;
        tracker_.Configure(options_.full_detect_interval_frames,
                           options_.confidence_redetect_threshold,
                           options_.roi_expand_ratio,
                           options_.enable_roi_tracking);
        tracker_.Reset();

        auto& rt = MsliteSharedRuntime::Instance();
        runtime_loaded_ = rt.EnsureLoaded();
        if (!runtime_loaded_) {
            if (error_out) {
                *error_out = "MindSpore Lite NDK runtime not found; lightweight CPU fallback active";
            }
            return true;
        }
        runtime_version_ = rt.version_string;

        if (assets.segmentation_model.IsValid()) {
            BuildMsliteSession(rt, assets.segmentation_model, options_,
                               options_.seg_input_width, options_.seg_input_height,
                               seg_session_);
        }
        if (assets.face_detector_model.IsValid()) {
            BuildMsliteSession(rt, assets.face_detector_model, options_,
                               options_.face_det_input_size, options_.face_det_input_size,
                               det_session_);
        }
        if (assets.face_landmark_model.IsValid()) {
            BuildMsliteSession(rt, assets.face_landmark_model, options_,
                               options_.landmark_input_size, options_.landmark_input_size,
                               landmark_session_);
        }
        return true;
    }

    void Shutdown() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        ShutdownLocked();
    }

    void ResetTracking() noexcept override {
        std::lock_guard<std::mutex> lock(mutex_);
        tracker_.Reset();
    }

    bool RunSegmentation(const InferenceFrameView& frame,
                         SegmentationResult& out_result,
                         std::string* error_out) override {
        if (!frame.IsValid()) {
            if (error_out) {
                *error_out = "Invalid input frame";
            }
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        const uint64_t t0 = NowMicros();

        if (!runtime_loaded_ || !seg_session_.model) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const auto& api = MsliteSharedRuntime::Instance().api;
        OH_AI_TensorHandleArray inputs = api.ModelGetInputs(seg_session_.model);
        OH_AI_TensorHandleArray outputs = api.ModelGetOutputs(seg_session_.model);
        const OH_AI_TensorHandle in_t = inputs.handle_list[0];
        void* in_data = api.TensorGetMutableData(in_t);
        const size_t in_bytes = api.TensorGetDataSize(in_t);

        const NormalizedRect full_roi{0.0f, 0.0f, 1.0f, 1.0f};
        bool input_ready = false;
        if (seg_session_.input_type == OH_AI_DATATYPE_NUMBERTYPE_UINT8) {
            detail::CropResizeRgbU8(frame, full_roi, seg_session_.input_width,
                                    seg_session_.input_height, seg_session_.input_layout,
                                    u8_scratch_);
            if (api.TensorSetUserData && in_bytes == u8_scratch_.size() &&
                api.TensorSetUserData(in_t, u8_scratch_.data(), u8_scratch_.size()) ==
                    OH_AI_STATUS_SUCCESS) {
                input_ready = true;
            } else if (in_data && in_bytes >= u8_scratch_.size()) {
                std::memcpy(in_data, u8_scratch_.data(), u8_scratch_.size());
                input_ready = true;
            }
        } else {
            detail::CropResizeNormalizeRgbFloat(frame, full_roi, seg_session_.input_width,
                                                seg_session_.input_height,
                                                seg_session_.input_layout, true, float_scratch_);
            const size_t bytes = float_scratch_.size() * sizeof(float);
            if (api.TensorSetUserData && in_bytes == bytes &&
                api.TensorSetUserData(in_t, float_scratch_.data(), bytes) ==
                    OH_AI_STATUS_SUCCESS) {
                input_ready = true;
            } else if (in_data && in_bytes >= bytes) {
                std::memcpy(in_data, float_scratch_.data(), bytes);
                input_ready = true;
            }
        }

        if (!input_ready ||
            api.ModelPredict(seg_session_.model, inputs, &outputs, nullptr, nullptr) !=
                OH_AI_STATUS_SUCCESS) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const OH_AI_TensorHandle out_t = outputs.handle_list[0];
        const void* out_data = api.TensorGetData(out_t);
        const int64_t out_elems = api.TensorGetElementNum(out_t);
        if (out_data && out_elems > 0 &&
            api.TensorGetDataType(out_t) == OH_AI_DATATYPE_NUMBERTYPE_FLOAT32) {
            size_t shape_num = 0;
            const int64_t* shape = api.TensorGetShape(out_t, &shape_num);
            const OH_AI_Format out_fmt = api.TensorGetFormat(out_t);
            uint32_t mh = seg_session_.input_height;
            uint32_t mw = seg_session_.input_width;
            uint32_t ch = 1;
            auto layout = detail::TensorLayout::NHWC;
            if (shape && shape_num == 4) {
                if (out_fmt == OH_AI_FORMAT_NCHW || (shape[1] <= 2 && shape[3] > 4)) {
                    layout = detail::TensorLayout::NCHW;
                    ch = static_cast<uint32_t>(std::max<int64_t>(1, shape[1]));
                    mh = static_cast<uint32_t>(std::max<int64_t>(1, shape[2]));
                    mw = static_cast<uint32_t>(std::max<int64_t>(1, shape[3]));
                } else {
                    layout = detail::TensorLayout::NHWC;
                    mh = static_cast<uint32_t>(std::max<int64_t>(1, shape[1]));
                    mw = static_cast<uint32_t>(std::max<int64_t>(1, shape[2]));
                    ch = static_cast<uint32_t>(std::max<int64_t>(1, shape[3]));
                }
            }
            if (static_cast<int64_t>(size_t{mw} * mh * ch) <= out_elems) {
                detail::ConvertMaskOutputToU8(static_cast<const float*>(out_data), mw, mh, ch,
                                              layout, out_result);
                out_result.used_hardware_ep = seg_session_.using_nnrt_npu;
                out_result.used_fallback_heuristic = false;
                out_result.inference_time_us = NowMicros() - t0;
                return true;
            }
        }

        detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                   options_.seg_input_height, out_result);
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    bool RunFaceLandmarks(const InferenceFrameView& frame,
                          FaceLandmarksResult& out_result,
                          std::string* error_out) override {
        if (!frame.IsValid()) {
            if (error_out) {
                *error_out = "Invalid input frame";
            }
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        const uint64_t t0 = NowMicros();

        if (!runtime_loaded_ || !landmark_session_.model) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const auto& api = MsliteSharedRuntime::Instance().api;
        const bool run_full = tracker_.ShouldRunFullFrame(frame.frame_index);
        NormalizedRect roi = tracker_.CurrentRoi(frame.frame_index);

        if (run_full && det_session_.model) {
            OH_AI_TensorHandleArray d_in = api.ModelGetInputs(det_session_.model);
            OH_AI_TensorHandleArray d_out = api.ModelGetOutputs(det_session_.model);
            void* d_ptr = api.TensorGetMutableData(d_in.handle_list[0]);
            const size_t d_bytes = api.TensorGetDataSize(d_in.handle_list[0]);
            detail::CropResizeNormalizeRgbFloat(frame, NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
                                                det_session_.input_width,
                                                det_session_.input_height,
                                                det_session_.input_layout, false, float_scratch_);
            if (d_ptr && d_bytes >= float_scratch_.size() * sizeof(float)) {
                std::memcpy(d_ptr, float_scratch_.data(), float_scratch_.size() * sizeof(float));
                if (api.ModelPredict(det_session_.model, d_in, &d_out, nullptr, nullptr) ==
                    OH_AI_STATUS_SUCCESS) {
                    const OH_AI_TensorHandle dt = d_out.handle_list[0];
                    const void* d_raw = api.TensorGetData(dt);
                    if (d_raw && api.TensorGetElementNum(dt) >= 4 &&
                        api.TensorGetDataType(dt) == OH_AI_DATATYPE_NUMBERTYPE_FLOAT32) {
                        const float* f = static_cast<const float*>(d_raw);
                        NormalizedRect det_box{f[0], f[1], f[2], f[3]};
                        if (det_box.IsValid()) {
                            roi = FaceRoiTracker::ExpandRect(det_box, options_.roi_expand_ratio);
                        }
                    }
                }
            }
        }

        OH_AI_TensorHandleArray lm_in = api.ModelGetInputs(landmark_session_.model);
        OH_AI_TensorHandleArray lm_out = api.ModelGetOutputs(landmark_session_.model);
        void* lm_ptr = api.TensorGetMutableData(lm_in.handle_list[0]);
        const size_t lm_bytes = api.TensorGetDataSize(lm_in.handle_list[0]);
        detail::CropResizeNormalizeRgbFloat(frame, roi, landmark_session_.input_width,
                                            landmark_session_.input_height,
                                            landmark_session_.input_layout, true, float_scratch_);
        if (!lm_ptr || lm_bytes < float_scratch_.size() * sizeof(float)) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }
        std::memcpy(lm_ptr, float_scratch_.data(), float_scratch_.size() * sizeof(float));
        if (api.ModelPredict(landmark_session_.model, lm_in, &lm_out, nullptr, nullptr) !=
            OH_AI_STATUS_SUCCESS) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const OH_AI_TensorHandle out_t = lm_out.handle_list[0];
        const void* out_raw = api.TensorGetData(out_t);
        const int64_t out_elems = api.TensorGetElementNum(out_t);
        if (out_raw && out_elems >= 6 &&
            api.TensorGetDataType(out_t) == OH_AI_DATATYPE_NUMBERTYPE_FLOAT32) {
            detail::ParseLandmarkTensor(static_cast<const float*>(out_raw),
                                        static_cast<size_t>(out_elems), roi, out_result);
            if (lm_out.handle_num > 1) {
                const OH_AI_TensorHandle conf_t = lm_out.handle_list[1];
                const void* conf_raw = api.TensorGetData(conf_t);
                if (conf_raw && api.TensorGetElementNum(conf_t) >= 1 &&
                    api.TensorGetDataType(conf_t) == OH_AI_DATATYPE_NUMBERTYPE_FLOAT32) {
                    const float raw_conf = *static_cast<const float*>(conf_raw);
                    const float prob =
                        (raw_conf >= 0.0f && raw_conf <= 1.0f)
                            ? raw_conf
                            : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                    out_result.confidence = prob;
                    out_result.detected =
                        out_result.detected && (prob >= options_.confidence_redetect_threshold);
                }
            }
            out_result.tracking_roi = roi;
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep = landmark_session_.using_nnrt_npu;
            out_result.used_fallback_heuristic = false;
            tracker_.Update(frame.frame_index, run_full, out_result.detected,
                            out_result.confidence, out_result.face_bbox);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

private:
    void ShutdownLocked() noexcept {
        const auto& api = MsliteSharedRuntime::Instance().api;
        seg_session_.Reset(api);
        det_session_.Reset(api);
        landmark_session_.Reset(api);
        runtime_loaded_ = false;
        tracker_.Reset();
        std::vector<float>{}.swap(float_scratch_);
        std::vector<uint8_t>{}.swap(u8_scratch_);
    }

    mutable std::mutex mutex_;
    InferenceSessionOptions options_;
    FaceRoiTracker tracker_;
    bool runtime_loaded_ = false;
    std::string runtime_version_;
    MsliteSessionWrapper seg_session_;
    MsliteSessionWrapper det_session_;
    MsliteSessionWrapper landmark_session_;
    std::vector<float> float_scratch_;
    std::vector<uint8_t> u8_scratch_;
};

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<OhosMsliteInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // __OHOS__
