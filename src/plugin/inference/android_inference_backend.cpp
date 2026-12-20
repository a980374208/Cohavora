// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/inference_backend.h"
#include "src/render/api/render_native_frame_contract.h"

#if defined(__ANDROID__)

#include <android/hardware_buffer.h>
#include <dlfcn.h>
#include <sys/stat.h>

#include <chrono>
#include <filesystem>
#include <mutex>
#include <utility>

namespace cohavora::plugin {
namespace {

// Opaque LiteRT / TensorFlow Lite C API handles and enums.
struct TfLiteModel;
struct TfLiteInterpreterOptions;
struct TfLiteInterpreter;
struct TfLiteTensor;
struct TfLiteDelegate;

enum TfLiteStatus : int32_t {
    kTfLiteOk = 0,
    kTfLiteError = 1,
    kTfLiteDelegateError = 2,
};

enum TfLiteType : int32_t {
    kTfLiteNoType = 0,
    kTfLiteFloat32 = 1,
    kTfLiteInt32 = 2,
    kTfLiteUInt8 = 3,
    kTfLiteInt64 = 4,
    kTfLiteString = 5,
    kTfLiteBool = 6,
    kTfLiteInt16 = 7,
    kTfLiteComplex64 = 8,
    kTfLiteInt8 = 9,
    kTfLiteFloat16 = 10,
};

struct TfLiteApiTable {
    const char* (*Version)(void) = nullptr;
    TfLiteModel* (*ModelCreate)(const void* model_data, size_t model_size) = nullptr;
    void (*ModelDelete)(TfLiteModel* model) = nullptr;
    TfLiteInterpreterOptions* (*OptionsCreate)(void) = nullptr;
    void (*OptionsDelete)(TfLiteInterpreterOptions* options) = nullptr;
    void (*OptionsSetNumThreads)(TfLiteInterpreterOptions* options, int32_t num_threads) = nullptr;
    void (*OptionsAddDelegate)(TfLiteInterpreterOptions* options, TfLiteDelegate* delegate) = nullptr;
    TfLiteInterpreter* (*InterpreterCreate)(const TfLiteModel* model,
                                            const TfLiteInterpreterOptions* options) = nullptr;
    void (*InterpreterDelete)(TfLiteInterpreter* interpreter) = nullptr;
    int32_t (*GetInputTensorCount)(const TfLiteInterpreter* interpreter) = nullptr;
    TfLiteTensor* (*GetInputTensor)(const TfLiteInterpreter* interpreter,
                                    int32_t input_index) = nullptr;
    TfLiteStatus (*AllocateTensors)(TfLiteInterpreter* interpreter) = nullptr;
    TfLiteStatus (*Invoke)(TfLiteInterpreter* interpreter) = nullptr;
    int32_t (*GetOutputTensorCount)(const TfLiteInterpreter* interpreter) = nullptr;
    const TfLiteTensor* (*GetOutputTensor)(const TfLiteInterpreter* interpreter,
                                           int32_t output_index) = nullptr;
    TfLiteType (*TensorType)(const TfLiteTensor* tensor) = nullptr;
    int32_t (*TensorNumDims)(const TfLiteTensor* tensor) = nullptr;
    int32_t (*TensorDim)(const TfLiteTensor* tensor, int32_t dim_index) = nullptr;
    size_t (*TensorByteSize)(const TfLiteTensor* tensor) = nullptr;
    void* (*TensorData)(const TfLiteTensor* tensor) = nullptr;
    TfLiteStatus (*TensorCopyFromBuffer)(TfLiteTensor* tensor,
                                         const void* input_data,
                                         size_t input_data_size) = nullptr;
    TfLiteStatus (*TensorCopyToBuffer)(const TfLiteTensor* output_tensor,
                                       void* output_data,
                                       size_t output_data_size) = nullptr;

    // Optional QNN NPU, GPU, NNAPI & XNNPACK delegates (nullptr options = ABI-safe defaults).
    TfLiteDelegate* (*QnnDelegateCreate)(const void* options) = nullptr;
    void (*QnnDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*GpuDelegateCreate)(const void* options) = nullptr;
    void (*GpuDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*NnapiDelegateCreate)(const void* options) = nullptr;
    void (*NnapiDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*XnnpackDelegateCreate)(const void* options) = nullptr;
    void (*XnnpackDelegateDelete)(TfLiteDelegate* delegate) = nullptr;

    [[nodiscard]] bool IsCoreComplete() const noexcept {
        return ModelCreate && ModelDelete && OptionsCreate && OptionsDelete &&
               OptionsSetNumThreads && InterpreterCreate && InterpreterDelete &&
               GetInputTensorCount && GetInputTensor && AllocateTensors && Invoke &&
               GetOutputTensorCount && GetOutputTensor && TensorType && TensorNumDims &&
               TensorDim && TensorByteSize && TensorCopyFromBuffer && TensorCopyToBuffer;
    }
};

struct LiteRtSharedRuntime {
    std::mutex mutex;
    bool attempted = false;
    bool loaded = false;
    void* core_lib = nullptr;
    void* gpu_lib = nullptr;
    void* qnn_lib = nullptr;
    TfLiteApiTable api;
    std::string version_string;

    static LiteRtSharedRuntime& Instance() {
        static LiteRtSharedRuntime inst;
        return inst;
    }

    template <typename Fn>
    static Fn Resolve(void* handle, const char* name) {
        return handle ? reinterpret_cast<Fn>(::dlsym(handle, name)) : nullptr;
    }

    bool EnsureLoaded(const std::string& search_dir) {
        std::lock_guard<std::mutex> lock(mutex);
        if (loaded) {
            return true;
        }
        if (attempted && search_dir.empty()) {
            return false;
        }
        attempted = true;

        std::vector<std::filesystem::path> candidates;
        if (!search_dir.empty()) {
            std::error_code ec;
            const auto dir = std::filesystem::weakly_canonical(std::filesystem::path(search_dir), ec);
            if (!ec && std::filesystem::is_directory(dir, ec)) {
                candidates.push_back(dir / "libtensorflowlite_c.so");
                candidates.push_back(dir / "liblitert_c.so");
                candidates.push_back(dir / "libtensorflowlite_jni.so");
            }
        }
        for (const auto& candidate : candidates) {
            struct stat st{};
            if (!candidate.is_absolute() || ::stat(candidate.c_str(), &st) != 0 ||
                !S_ISREG(st.st_mode)) {
                continue;
            }
            core_lib = ::dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (core_lib) {
                break;
            }
        }
        if (!core_lib) {
            constexpr const char* kDefaultNames[] = {
                "libtensorflowlite_c.so",
                "liblitert_c.so",
                "libtensorflowlite_jni.so",
            };
            for (const char* lib_name : kDefaultNames) {
                core_lib = ::dlopen(lib_name, RTLD_NOW | RTLD_LOCAL);
                if (core_lib) {
                    break;
                }
            }
        }
        if (!core_lib) {
            return false;
        }

        api.Version = Resolve<const char* (*)(void)>(core_lib, "TfLiteVersion");
        api.ModelCreate = Resolve<TfLiteModel* (*)(const void*, size_t)>(core_lib, "TfLiteModelCreate");
        api.ModelDelete = Resolve<void (*)(TfLiteModel*)>(core_lib, "TfLiteModelDelete");
        api.OptionsCreate =
            Resolve<TfLiteInterpreterOptions* (*)(void)>(core_lib, "TfLiteInterpreterOptionsCreate");
        api.OptionsDelete =
            Resolve<void (*)(TfLiteInterpreterOptions*)>(core_lib, "TfLiteInterpreterOptionsDelete");
        api.OptionsSetNumThreads = Resolve<void (*)(TfLiteInterpreterOptions*, int32_t)>(
            core_lib, "TfLiteInterpreterOptionsSetNumThreads");
        api.OptionsAddDelegate = Resolve<void (*)(TfLiteInterpreterOptions*, TfLiteDelegate*)>(
            core_lib, "TfLiteInterpreterOptionsAddDelegate");
        api.InterpreterCreate =
            Resolve<TfLiteInterpreter* (*)(const TfLiteModel*, const TfLiteInterpreterOptions*)>(
                core_lib, "TfLiteInterpreterCreate");
        api.InterpreterDelete =
            Resolve<void (*)(TfLiteInterpreter*)>(core_lib, "TfLiteInterpreterDelete");
        api.GetInputTensorCount =
            Resolve<int32_t (*)(const TfLiteInterpreter*)>(core_lib, "TfLiteInterpreterGetInputTensorCount");
        api.GetInputTensor = Resolve<TfLiteTensor* (*)(const TfLiteInterpreter*, int32_t)>(
            core_lib, "TfLiteInterpreterGetInputTensor");
        api.AllocateTensors =
            Resolve<TfLiteStatus (*)(TfLiteInterpreter*)>(core_lib, "TfLiteInterpreterAllocateTensors");
        api.Invoke = Resolve<TfLiteStatus (*)(TfLiteInterpreter*)>(core_lib, "TfLiteInterpreterInvoke");
        api.GetOutputTensorCount = Resolve<int32_t (*)(const TfLiteInterpreter*)>(
            core_lib, "TfLiteInterpreterGetOutputTensorCount");
        api.GetOutputTensor = Resolve<const TfLiteTensor* (*)(const TfLiteInterpreter*, int32_t)>(
            core_lib, "TfLiteInterpreterGetOutputTensor");
        api.TensorType = Resolve<TfLiteType (*)(const TfLiteTensor*)>(core_lib, "TfLiteTensorType");
        api.TensorNumDims =
            Resolve<int32_t (*)(const TfLiteTensor*)>(core_lib, "TfLiteTensorNumDims");
        api.TensorDim =
            Resolve<int32_t (*)(const TfLiteTensor*, int32_t)>(core_lib, "TfLiteTensorDim");
        api.TensorByteSize =
            Resolve<size_t (*)(const TfLiteTensor*)>(core_lib, "TfLiteTensorByteSize");
        api.TensorData = Resolve<void* (*)(const TfLiteTensor*)>(core_lib, "TfLiteTensorData");
        api.TensorCopyFromBuffer =
            Resolve<TfLiteStatus (*)(TfLiteTensor*, const void*, size_t)>(
                core_lib, "TfLiteTensorCopyFromBuffer");
        api.TensorCopyToBuffer =
            Resolve<TfLiteStatus (*)(const TfLiteTensor*, void*, size_t)>(
                core_lib, "TfLiteTensorCopyToBuffer");

        if (!api.IsCoreComplete()) {
            ::dlclose(core_lib);
            core_lib = nullptr;
            api = TfLiteApiTable{};
            return false;
        }

        // Probe GPU delegate inside core_lib or companion libtensorflowlite_gpu_delegate.so.
        api.GpuDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteGpuDelegateV2Create");
        api.GpuDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteGpuDelegateV2Delete");
        if (!api.GpuDelegateCreate || !api.GpuDelegateDelete) {
            if (!search_dir.empty()) {
                const auto gpu_path = std::filesystem::path(search_dir) / "libtensorflowlite_gpu_delegate.so";
                struct stat st{};
                if (gpu_path.is_absolute() && ::stat(gpu_path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                    gpu_lib = ::dlopen(gpu_path.c_str(), RTLD_NOW | RTLD_LOCAL);
                }
            }
            if (!gpu_lib) {
                gpu_lib = ::dlopen("libtensorflowlite_gpu_delegate.so", RTLD_NOW | RTLD_LOCAL);
            }
            if (!gpu_lib) {
                gpu_lib = ::dlopen("libtensorflowlite_gpu_jni.so", RTLD_NOW | RTLD_LOCAL);
            }
            if (gpu_lib) {
                api.GpuDelegateCreate =
                    Resolve<TfLiteDelegate* (*)(const void*)>(gpu_lib, "TfLiteGpuDelegateV2Create");
                api.GpuDelegateDelete =
                    Resolve<void (*)(TfLiteDelegate*)>(gpu_lib, "TfLiteGpuDelegateV2Delete");
            }
        }

        // Probe Qualcomm QNN NPU delegate (libQnnTFLiteDelegate.so) when bundled.
        if (!search_dir.empty()) {
            const auto qnn_path = std::filesystem::path(search_dir) / "libQnnTFLiteDelegate.so";
            struct stat st{};
            if (qnn_path.is_absolute() && ::stat(qnn_path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                qnn_lib = ::dlopen(qnn_path.c_str(), RTLD_NOW | RTLD_LOCAL);
            }
        }
        if (!qnn_lib) {
            qnn_lib = ::dlopen("libQnnTFLiteDelegate.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (qnn_lib) {
            api.QnnDelegateCreate =
                Resolve<TfLiteDelegate* (*)(const void*)>(qnn_lib, "TfLiteQnnDelegateCreate");
            api.QnnDelegateDelete =
                Resolve<void (*)(TfLiteDelegate*)>(qnn_lib, "TfLiteQnnDelegateDelete");
        }

        api.NnapiDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteNnapiDelegateCreate");
        api.NnapiDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteNnapiDelegateDelete");

        api.XnnpackDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteXNNPackDelegateCreate");
        api.XnnpackDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteXNNPackDelegateDelete");

        if (api.Version) {
            const char* ver = api.Version();
            version_string = ver ? ver : "";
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

struct LiteRtSessionWrapper {
    // TfLiteModelCreate requires model_data to outlive TfLiteInterpreter.
    std::vector<uint8_t> retained_model_bytes;
    TfLiteModel* model = nullptr;
    TfLiteInterpreter* interpreter = nullptr;
    TfLiteDelegate* delegate = nullptr;
    bool using_qnn = false;
    bool using_gpu = false;
    bool using_nnapi = false;
    bool using_xnnpack = false;
    TfLiteType input_type = kTfLiteFloat32;
    uint32_t input_width = 0;
    uint32_t input_height = 0;

    void Reset(const TfLiteApiTable& api) noexcept {
        if (interpreter && api.InterpreterDelete) {
            api.InterpreterDelete(interpreter);
        }
        interpreter = nullptr;
        if (delegate) {
            if (using_qnn && api.QnnDelegateDelete) {
                api.QnnDelegateDelete(delegate);
            } else if (using_gpu && api.GpuDelegateDelete) {
                api.GpuDelegateDelete(delegate);
            } else if (using_nnapi && api.NnapiDelegateDelete) {
                api.NnapiDelegateDelete(delegate);
            } else if (using_xnnpack && api.XnnpackDelegateDelete) {
                api.XnnpackDelegateDelete(delegate);
            }
        }
        delegate = nullptr;
        if (model && api.ModelDelete) {
            api.ModelDelete(model);
        }
        model = nullptr;
        using_qnn = false;
        using_gpu = false;
        using_nnapi = false;
        using_xnnpack = false;
        input_width = 0;
        input_height = 0;
        std::vector<uint8_t>{}.swap(retained_model_bytes);
    }
};

bool BuildLiteRtSession(const TfLiteApiTable& api,
                        const ModelBlobView& blob,
                        const InferenceSessionOptions& opts,
                        uint32_t fallback_w,
                        uint32_t fallback_h,
                        LiteRtSessionWrapper& wrap) {
    wrap.Reset(api);
    if (!blob.IsValid()) {
        return false;
    }
    wrap.retained_model_bytes.assign(blob.data, blob.data + blob.size);
    wrap.model = api.ModelCreate(wrap.retained_model_bytes.data(), wrap.retained_model_bytes.size());
    if (!wrap.model) {
        wrap.Reset(api);
        return false;
    }

    const int32_t threads = static_cast<int32_t>(std::clamp<uint32_t>(opts.max_threads, 1, 4));
    auto try_build = [&](int mode) -> bool {
        TfLiteInterpreterOptions* io = api.OptionsCreate();
        if (!io) {
            return false;
        }
        api.OptionsSetNumThreads(io, threads);
        TfLiteDelegate* del = nullptr;
        bool is_qnn = false;
        bool is_gpu = false;
        bool is_nnapi = false;
        bool is_xnn = false;
        if (mode == 0 && api.OptionsAddDelegate && api.QnnDelegateCreate && api.QnnDelegateDelete) {
            del = api.QnnDelegateCreate(nullptr);
            if (!del) {
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_qnn = true;
        } else if (mode == 1 && api.OptionsAddDelegate && api.GpuDelegateCreate && api.GpuDelegateDelete) {
            del = api.GpuDelegateCreate(nullptr);
            if (!del) {
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_gpu = true;
        } else if (mode == 2 && api.OptionsAddDelegate && api.NnapiDelegateCreate && api.NnapiDelegateDelete) {
            del = api.NnapiDelegateCreate(nullptr);
            if (!del) {
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_nnapi = true;
        } else if (mode == 3 && api.OptionsAddDelegate && api.XnnpackDelegateCreate &&
                   api.XnnpackDelegateDelete) {
            del = api.XnnpackDelegateCreate(nullptr);
            if (del) {
                api.OptionsAddDelegate(io, del);
                is_xnn = true;
            }
        }

        TfLiteInterpreter* interp = api.InterpreterCreate(wrap.model, io);
        api.OptionsDelete(io);
        if (!interp || api.AllocateTensors(interp) != kTfLiteOk ||
            api.GetInputTensorCount(interp) <= 0 || api.GetOutputTensorCount(interp) <= 0) {
            if (interp) {
                api.InterpreterDelete(interp);
            }
            if (del) {
                if (is_qnn) {
                    api.QnnDelegateDelete(del);
                } else if (is_gpu) {
                    api.GpuDelegateDelete(del);
                } else if (is_nnapi) {
                    api.NnapiDelegateDelete(del);
                } else if (is_xnn) {
                    api.XnnpackDelegateDelete(del);
                }
            }
            return false;
        }
        wrap.interpreter = interp;
        wrap.delegate = del;
        wrap.using_qnn = is_qnn;
        wrap.using_gpu = is_gpu;
        wrap.using_nnapi = is_nnapi;
        wrap.using_xnnpack = is_xnn;
        return true;
    };

    const bool want_hw = (opts.device_preference != InferenceDevicePreference::CpuOnly);
    bool built = false;
    if (want_hw) {
        built = try_build(0) || try_build(1) || try_build(2); // QNN NPU -> GPUv2 -> NNAPI
    }
    if (!built) {
        built = try_build(3); // XNNPACK delegate
    }
    if (!built) {
        built = try_build(4); // Plain CPU
    }
    if (!built) {
        wrap.Reset(api);
        return false;
    }

    const TfLiteTensor* in_tensor = api.GetInputTensor(wrap.interpreter, 0);
    wrap.input_type = in_tensor ? api.TensorType(in_tensor) : kTfLiteFloat32;
    const int32_t ndims = in_tensor ? api.TensorNumDims(in_tensor) : 0;
    if (ndims == 4) {
        const int32_t h = api.TensorDim(in_tensor, 1);
        const int32_t w = api.TensorDim(in_tensor, 2);
        wrap.input_height = h > 0 ? static_cast<uint32_t>(h) : fallback_h;
        wrap.input_width = w > 0 ? static_cast<uint32_t>(w) : fallback_w;
    } else {
        wrap.input_width = fallback_w;
        wrap.input_height = fallback_h;
    }
    return true;
}

} // namespace

class AndroidInferenceBackend final : public IInferenceBackend {
public:
    ~AndroidInferenceBackend() override { Shutdown(); }

    InferenceBackendInfo Info() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceBackendInfo info;
        info.backend_kind = runtime_loaded_ ? InferenceBackendKind::LiteRt
                                            : InferenceBackendKind::Fallback;
        if (!runtime_loaded_) {
            info.backend_name = "litert-cpu-lite";
        } else if (seg_session_.using_qnn || landmark_session_.using_qnn ||
                   det_session_.using_qnn) {
            info.backend_name = "litert-qnn-npu";
            info.hardware_accelerated = true;
        } else if (seg_session_.using_gpu || landmark_session_.using_gpu ||
                   det_session_.using_gpu) {
            info.backend_name = "litert-gpu";
            info.hardware_accelerated = true;
        } else if (seg_session_.using_nnapi || landmark_session_.using_nnapi ||
                   det_session_.using_nnapi) {
            info.backend_name = "litert-nnapi";
            info.hardware_accelerated = true;
        } else {
            info.backend_name = "litert-xnnpack";
        }
        info.runtime_version = runtime_version_;
        info.runtime_library_loaded = runtime_loaded_;
        info.segmentation_model_ready = (seg_session_.interpreter != nullptr);
        info.face_detector_model_ready = (det_session_.interpreter != nullptr);
        info.face_landmark_model_ready = (landmark_session_.interpreter != nullptr);
        info.native_frame_inference_supported = true;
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

        auto& rt = LiteRtSharedRuntime::Instance();
        runtime_loaded_ = rt.EnsureLoaded(options_.runtime_search_dir);
        if (!runtime_loaded_) {
            if (error_out) {
                *error_out = "LiteRT/TFLite C runtime not found; lightweight CPU fallback active";
            }
            return true;
        }
        runtime_version_ = rt.version_string;

        if (assets.segmentation_model.IsValid()) {
            BuildLiteRtSession(rt.api, assets.segmentation_model, options_,
                               options_.seg_input_width, options_.seg_input_height,
                               seg_session_);
        }
        if (assets.face_detector_model.IsValid()) {
            BuildLiteRtSession(rt.api, assets.face_detector_model, options_,
                               options_.face_det_input_size, options_.face_det_input_size,
                               det_session_);
        }
        if (assets.face_landmark_model.IsValid()) {
            BuildLiteRtSession(rt.api, assets.face_landmark_model, options_,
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

        if (!runtime_loaded_ || !seg_session_.interpreter) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const auto& api = LiteRtSharedRuntime::Instance().api;
        TfLiteTensor* in_tensor = api.GetInputTensor(seg_session_.interpreter, 0);
        const NormalizedRect full_roi{0.0f, 0.0f, 1.0f, 1.0f};
        TfLiteStatus copy_st = kTfLiteError;

        if (seg_session_.input_type == kTfLiteUInt8) {
            detail::CropResizeRgbU8(frame, full_roi, seg_session_.input_width,
                                    seg_session_.input_height, detail::TensorLayout::NHWC,
                                    u8_scratch_);
            if (in_tensor && api.TensorByteSize(in_tensor) >= u8_scratch_.size()) {
                copy_st = api.TensorCopyFromBuffer(in_tensor, u8_scratch_.data(),
                                                   u8_scratch_.size());
            }
        } else {
            detail::CropResizeNormalizeRgbFloat(frame, full_roi, seg_session_.input_width,
                                                seg_session_.input_height,
                                                detail::TensorLayout::NHWC, true, float_scratch_);
            const size_t bytes = float_scratch_.size() * sizeof(float);
            if (in_tensor && api.TensorByteSize(in_tensor) >= bytes) {
                copy_st = api.TensorCopyFromBuffer(in_tensor, float_scratch_.data(), bytes);
            }
        }

        if (copy_st != kTfLiteOk || api.Invoke(seg_session_.interpreter) != kTfLiteOk) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const TfLiteTensor* out_tensor = api.GetOutputTensor(seg_session_.interpreter, 0);
        const size_t out_bytes = out_tensor ? api.TensorByteSize(out_tensor) : 0;
        if (out_tensor && api.TensorType(out_tensor) == kTfLiteFloat32 &&
            out_bytes >= sizeof(float)) {
            const int32_t ndims = api.TensorNumDims(out_tensor);
            uint32_t mh = seg_session_.input_height;
            uint32_t mw = seg_session_.input_width;
            uint32_t ch = 1;
            if (ndims == 4) {
                mh = static_cast<uint32_t>(std::max(1, api.TensorDim(out_tensor, 1)));
                mw = static_cast<uint32_t>(std::max(1, api.TensorDim(out_tensor, 2)));
                ch = static_cast<uint32_t>(std::max(1, api.TensorDim(out_tensor, 3)));
            }
            float_scratch_.resize(out_bytes / sizeof(float));
            if (api.TensorCopyToBuffer(out_tensor, float_scratch_.data(), out_bytes) == kTfLiteOk &&
                size_t{mw} * mh * ch <= float_scratch_.size()) {
                detail::ConvertMaskOutputToU8(float_scratch_.data(), mw, mh, ch,
                                              detail::TensorLayout::NHWC, out_result);
                out_result.used_hardware_ep =
                    seg_session_.using_qnn || seg_session_.using_gpu || seg_session_.using_nnapi;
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

        if (!runtime_loaded_ || !landmark_session_.interpreter) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const auto& api = LiteRtSharedRuntime::Instance().api;
        const bool run_full = tracker_.ShouldRunFullFrame(frame.frame_index);
        NormalizedRect roi = tracker_.CurrentRoi(frame.frame_index);

        if (run_full && det_session_.interpreter) {
            detail::CropResizeNormalizeRgbFloat(frame, NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
                                                det_session_.input_width,
                                                det_session_.input_height,
                                                detail::TensorLayout::NHWC, false, float_scratch_);
            TfLiteTensor* det_in = api.GetInputTensor(det_session_.interpreter, 0);
            const size_t det_bytes = float_scratch_.size() * sizeof(float);
            if (det_in && api.TensorByteSize(det_in) >= det_bytes &&
                api.TensorCopyFromBuffer(det_in, float_scratch_.data(), det_bytes) == kTfLiteOk &&
                api.Invoke(det_session_.interpreter) == kTfLiteOk) {
                const TfLiteTensor* det_out = api.GetOutputTensor(det_session_.interpreter, 0);
                const size_t out_bytes = det_out ? api.TensorByteSize(det_out) : 0;
                if (det_out && api.TensorType(det_out) == kTfLiteFloat32 &&
                    out_bytes >= 4 * sizeof(float)) {
                    float_scratch_.resize(out_bytes / sizeof(float));
                    if (api.TensorCopyToBuffer(det_out, float_scratch_.data(), out_bytes) ==
                        kTfLiteOk) {
                        NormalizedRect det_box{float_scratch_[0], float_scratch_[1],
                                               float_scratch_[2], float_scratch_[3]};
                        if (det_box.IsValid()) {
                            roi = FaceRoiTracker::ExpandRect(det_box, options_.roi_expand_ratio);
                        }
                    }
                }
            }
        }

        detail::CropResizeNormalizeRgbFloat(frame, roi, landmark_session_.input_width,
                                            landmark_session_.input_height,
                                            detail::TensorLayout::NHWC, true, float_scratch_);
        TfLiteTensor* lm_in = api.GetInputTensor(landmark_session_.interpreter, 0);
        const size_t lm_bytes = float_scratch_.size() * sizeof(float);
        if (!lm_in || api.TensorByteSize(lm_in) < lm_bytes ||
            api.TensorCopyFromBuffer(lm_in, float_scratch_.data(), lm_bytes) != kTfLiteOk ||
            api.Invoke(landmark_session_.interpreter) != kTfLiteOk) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const TfLiteTensor* lm_out = api.GetOutputTensor(landmark_session_.interpreter, 0);
        const size_t out_bytes = lm_out ? api.TensorByteSize(lm_out) : 0;
        if (lm_out && api.TensorType(lm_out) == kTfLiteFloat32 &&
            out_bytes >= 6 * sizeof(float)) {
            float_scratch_.resize(out_bytes / sizeof(float));
            if (api.TensorCopyToBuffer(lm_out, float_scratch_.data(), out_bytes) == kTfLiteOk) {
                detail::ParseLandmarkTensor(float_scratch_.data(), float_scratch_.size(), roi,
                                            out_result);
                if (api.GetOutputTensorCount(landmark_session_.interpreter) > 1) {
                    const TfLiteTensor* conf_t = api.GetOutputTensor(landmark_session_.interpreter, 1);
                    if (conf_t && api.TensorType(conf_t) == kTfLiteFloat32 &&
                        api.TensorByteSize(conf_t) >= sizeof(float)) {
                        float raw_conf = 0.0f;
                        if (api.TensorCopyToBuffer(conf_t, &raw_conf, sizeof(float)) == kTfLiteOk) {
                            const float prob =
                                (raw_conf >= 0.0f && raw_conf <= 1.0f)
                                    ? raw_conf
                                    : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                            out_result.confidence = prob;
                            out_result.detected =
                                out_result.detected &&
                                (prob >= options_.confidence_redetect_threshold);
                        }
                    }
                }
                out_result.tracking_roi = roi;
                out_result.ran_full_frame_detection = run_full;
                out_result.used_hardware_ep =
                    landmark_session_.using_qnn || landmark_session_.using_gpu ||
                    landmark_session_.using_nnapi;
                out_result.used_fallback_heuristic = false;
                tracker_.Update(frame.frame_index, run_full, out_result.detected,
                                out_result.confidence, out_result.face_bbox);
                out_result.inference_time_us = NowMicros() - t0;
                return true;
            }
        }

        detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override {
        return frame_kind == LK_NATIVE_FRAME_AHARDWAREBUFFER;
    }

    bool RunSegmentationNative(const ::lk_native_frame_descriptor& native_frame,
                               SegmentationResult& out_result,
                               std::string* error_out) override {
        return DispatchAhbNative(native_frame, [&](const InferenceFrameView& v) {
            return RunSegmentation(v, out_result, error_out);
        });
    }

    bool RunFaceLandmarksNative(const ::lk_native_frame_descriptor& native_frame,
                                FaceLandmarksResult& out_result,
                                std::string* error_out) override {
        return DispatchAhbNative(native_frame, [&](const InferenceFrameView& v) {
            return RunFaceLandmarks(v, out_result, error_out);
        });
    }

private:
    template <typename Fn>
    bool DispatchAhbNative(const ::lk_native_frame_descriptor& native_frame, Fn&& fn) {
        if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
            native_frame.frame_kind != LK_NATIVE_FRAME_AHARDWAREBUFFER ||
            native_frame.native_handle == 0) {
            return false;
        }
        auto* ahb = reinterpret_cast<AHardwareBuffer*>(native_frame.native_handle);
        AHardwareBuffer_Desc desc{};
        AHardwareBuffer_describe(ahb, &desc);
        if (desc.format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM || desc.width == 0 || desc.height == 0) {
            return false;
        }
        void* mapped = nullptr;
        const int fence_fd = (native_frame.ready_sync.sync_kind == LK_NATIVE_SYNC_FD)
                                 ? native_frame.ready_sync.fd
                                 : -1;
        if (AHardwareBuffer_lock(ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, fence_fd, nullptr,
                                 &mapped) != 0 ||
            !mapped) {
            return false;
        }
        InferenceFrameView view{};
        view.data[0] = static_cast<const uint8_t*>(mapped);
        view.stride_bytes[0] = desc.stride * 4u;
        view.width = desc.width;
        view.height = desc.height;
        view.format = InferencePixelFormat::Rgba32;
        view.timestamp_us = native_frame.timestamp_us;
        const bool ok = fn(view);
        AHardwareBuffer_unlock(ahb, nullptr);
        return ok;
    }
    void ShutdownLocked() noexcept {
        const auto& api = LiteRtSharedRuntime::Instance().api;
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
    LiteRtSessionWrapper seg_session_;
    LiteRtSessionWrapper det_session_;
    LiteRtSessionWrapper landmark_session_;
    std::vector<float> float_scratch_;
    std::vector<uint8_t> u8_scratch_;
};

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<AndroidInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // __ANDROID__
