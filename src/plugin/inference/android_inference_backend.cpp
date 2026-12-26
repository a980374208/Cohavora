// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/inference_backend.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/render/api/render_native_frame_contract.h"

#if defined(__ANDROID__)

#include <android/hardware_buffer.h>
#include <android/log.h>
#include <dlfcn.h>
#include <poll.h>
#include <sys/stat.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <utility>

namespace cohavora::plugin {
namespace {

bool WaitSyncFenceReadOnly(int fd, int timeout_ms) noexcept {
    if (fd < 0) {
        return false;
    }
    pollfd pfd{fd, POLLIN, 0};
    int rc = 0;
    do {
        rc = ::poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);
    return rc > 0 && (pfd.revents & (POLLERR | POLLNVAL)) == 0 && (pfd.revents & POLLIN) != 0;
}

// Opaque LiteRT / TensorFlow Lite C API handles and enums.
struct TfLiteModel;
struct TfLiteInterpreterOptions;
struct TfLiteInterpreter;
struct TfLiteTensor;
struct TfLiteDelegate;
struct TfLiteOperator;
struct TfLiteOpaqueContext;
struct TfLiteOpaqueNode;
struct TfLiteOpaqueTensor;

struct TfLiteIntArray {
    int size;
    int data[1];
};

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

// ABI-matched Qualcomm QNN LiteRT Delegate C API (qnn-litert-delegate 2.34.0, arm64-v8a).
enum TfLiteQnnDelegateBackendType : int32_t {
    kQnnUndefinedBackend = 0,
    kQnnGpuBackend = 1,
    kQnnHtpBackend = 2,
    kQnnDspBackend = 3,
    kQnnIrBackend = 4,
};

enum TfLiteQnnDelegateGpuPrecision : int32_t {
    kQnnGpuUserProvided = 0,
    kQnnGpuFp32 = 1,
    kQnnGpuFp16 = 2,
    kQnnGpuHybrid = 3,
};

enum TfLiteQnnDelegateHtpPrecision : int32_t {
    kQnnHtpQuantized = 0,
    kQnnHtpFp16 = 1,
};

struct TfLiteQnnDelegateGpuBackendOptions {
    int32_t precision;
    int32_t performance_mode;
    const char* kernel_repo_dir;
};

struct TfLiteQnnDelegateHtpBackendOptions {
    int32_t performance_mode;
    int32_t perf_ctrl_strategy;
    int32_t precision;
    int32_t pd_session;
    int32_t optimization_strategy;
    bool useConvHmx;
    bool useFoldRelu;
    uint32_t vtcm_size;
    uint32_t num_hvx_threads;
    uint32_t device_id;
};

struct TfLiteQnnDelegateDspBackendOptions {
    int32_t performance_mode;
    int32_t perf_ctrl_strategy;
    int32_t pd_session;
    int32_t encoding;
};

struct TfLiteQnnDelegateIrBackendOptions {
    const char* output_path;
};

struct TfLiteQnnDelegateOpPackageOptions {
    int32_t num_op_package_infos;
    void* op_package_infos;
};

struct TfLiteQnnDelegateSkipOption {
    const int32_t* skip_delegate_ops;
    uint32_t skip_delegate_ops_nr;
    const int32_t* skip_delegate_node_ids;
    uint32_t skip_delegate_node_ids_nr;
};

struct TfLiteQnnDelegateOptions {
    TfLiteQnnDelegateBackendType backend_type;
    const char* library_path;
    const char* skel_library_dir;
    TfLiteQnnDelegateGpuBackendOptions gpu_options;
    TfLiteQnnDelegateHtpBackendOptions htp_options;
    TfLiteQnnDelegateDspBackendOptions dsp_options;
    TfLiteQnnDelegateIrBackendOptions ir_options;
    int32_t log_level;
    int32_t profiling;
    TfLiteQnnDelegateOpPackageOptions op_package_options;
    const char* tensor_dump_output_path;
    const char* cache_dir;
    const char* model_token;
    TfLiteQnnDelegateSkipOption skip_options;
    int32_t graph_priority;
};

#if defined(__aarch64__) || defined(__LP64__)
static_assert(sizeof(TfLiteQnnDelegateOptions) == 192,
              "TfLiteQnnDelegateOptions ABI size mismatch for qnn-litert-delegate 2.34.0");
static_assert(offsetof(TfLiteQnnDelegateOptions, library_path) == 8,
              "library_path offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, skel_library_dir) == 16,
              "skel_library_dir offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, gpu_options) == 24,
              "gpu_options offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, htp_options) == 40,
              "htp_options offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, htp_options) +
                  offsetof(TfLiteQnnDelegateHtpBackendOptions, precision) == 48,
              "htp_options.precision offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, htp_options) +
                  offsetof(TfLiteQnnDelegateHtpBackendOptions, useConvHmx) == 60,
              "htp_options.useConvHmx offset mismatch");
static_assert(offsetof(TfLiteQnnDelegateOptions, graph_priority) == 184,
              "graph_priority offset mismatch");
#endif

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
    const char* (*TensorName)(const TfLiteTensor* tensor) = nullptr;
    void* (*TensorData)(const TfLiteTensor* tensor) = nullptr;
    TfLiteStatus (*TensorCopyFromBuffer)(TfLiteTensor* tensor,
                                         const void* input_data,
                                         size_t input_data_size) = nullptr;
    TfLiteStatus (*TensorCopyToBuffer)(const TfLiteTensor* output_tensor,
                                       void* output_data,
                                       size_t output_data_size) = nullptr;

    // Optional QNN NPU/GPU, LiteRT GPUv2, NNAPI & XNNPACK delegates.
    TfLiteQnnDelegateOptions (*QnnDelegateOptionsDefault)(void) = nullptr;
    TfLiteDelegate* (*QnnDelegateCreate)(const TfLiteQnnDelegateOptions* options) = nullptr;
    void (*QnnDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*GpuDelegateCreate)(const void* options) = nullptr;
    void (*GpuDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*NnapiDelegateCreate)(const void* options) = nullptr;
    void (*NnapiDelegateDelete)(TfLiteDelegate* delegate) = nullptr;
    TfLiteDelegate* (*XnnpackDelegateCreate)(const void* options) = nullptr;
    void (*XnnpackDelegateDelete)(TfLiteDelegate* delegate) = nullptr;

    // Optional ABI-stable Opaque Custom Operator C API (for MediaPipe Convolution2DTransposeBias).
    TfLiteOperator* (*OperatorCreate)(int32_t builtin_code,
                                      const char* custom_name,
                                      int version,
                                      void* user_data) = nullptr;
    void (*OperatorDelete)(TfLiteOperator* registration) = nullptr;
    void (*OperatorSetPrepare)(TfLiteOperator* registration,
                               TfLiteStatus (*prepare)(TfLiteOpaqueContext*, TfLiteOpaqueNode*)) = nullptr;
    void (*OperatorSetInvoke)(TfLiteOperator* registration,
                              TfLiteStatus (*invoke)(TfLiteOpaqueContext*, TfLiteOpaqueNode*)) = nullptr;
    void (*OptionsAddOperator)(TfLiteInterpreterOptions* options,
                               TfLiteOperator* registration) = nullptr;
    TfLiteStatus (*OpaqueNodeGetCustomInitialData)(const TfLiteOpaqueNode* opaque_node,
                                                   const void** init_data,
                                                   int* size) = nullptr;
    const TfLiteOpaqueTensor* (*OpaqueNodeGetInput)(const TfLiteOpaqueContext* opaque_context,
                                                    const TfLiteOpaqueNode* opaque_node,
                                                    int index) = nullptr;
    TfLiteOpaqueTensor* (*OpaqueNodeGetOutput)(const TfLiteOpaqueContext* opaque_context,
                                               const TfLiteOpaqueNode* opaque_node,
                                               int index) = nullptr;
    int (*OpaqueNodeNumberOfInputs)(const TfLiteOpaqueNode* opaque_node) = nullptr;
    int (*OpaqueNodeNumberOfOutputs)(const TfLiteOpaqueNode* opaque_node) = nullptr;
    void* (*OpaqueTensorData)(const TfLiteOpaqueTensor* opaque_tensor) = nullptr;
    int32_t (*OpaqueTensorDim)(const TfLiteOpaqueTensor* opaque_tensor, int32_t dim_index) = nullptr;
    int32_t (*OpaqueTensorNumDims)(const TfLiteOpaqueTensor* opaque_tensor) = nullptr;
    TfLiteType (*OpaqueTensorType)(const TfLiteOpaqueTensor* opaque_tensor) = nullptr;
    TfLiteStatus (*OpaqueContextResizeTensor)(TfLiteOpaqueContext* context,
                                              TfLiteOpaqueTensor* tensor,
                                              TfLiteIntArray* new_size) = nullptr;
    TfLiteIntArray* (*IntArrayCreate)(int size) = nullptr;

    [[nodiscard]] bool HasOpaqueCustomOpApi() const noexcept {
        return OperatorCreate && OperatorDelete && OperatorSetPrepare && OperatorSetInvoke &&
               OptionsAddOperator && OpaqueNodeGetCustomInitialData && OpaqueNodeGetInput &&
               OpaqueNodeGetOutput && OpaqueNodeNumberOfInputs && OpaqueNodeNumberOfOutputs &&
               OpaqueTensorData && OpaqueTensorDim && OpaqueTensorNumDims && OpaqueTensorType &&
               OpaqueContextResizeTensor && IntArrayCreate;
    }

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
    std::string last_search_dirs;
    void* core_lib = nullptr;
    void* gpu_lib = nullptr;
    void* qnn_lib = nullptr;
    TfLiteApiTable api;
    TfLiteOperator* conv2d_transpose_bias_op = nullptr;
    std::string version_string;

    static LiteRtSharedRuntime& Instance() {
        static LiteRtSharedRuntime inst;
        return inst;
    }

    static TfLiteStatus Conv2dTransposeBiasPrepare(TfLiteOpaqueContext* ctx,
                                                   TfLiteOpaqueNode* node) {
        const auto& a = Instance().api;
        if (!a.HasOpaqueCustomOpApi() || a.OpaqueNodeNumberOfInputs(node) < 2 ||
            a.OpaqueNodeNumberOfOutputs(node) < 1) {
            return kTfLiteError;
        }
        const void* raw_init = nullptr;
        int init_size = 0;
        if (a.OpaqueNodeGetCustomInitialData(node, &raw_init, &init_size) != kTfLiteOk ||
            !raw_init || init_size < 12) {
            return kTfLiteError;
        }
        int32_t params[3]{1, 2, 2};
        std::memcpy(params, raw_init, sizeof(params));
        const int32_t padding = params[0]; // MediaPipe: 1=SAME, 0=VALID
        const int32_t stride_w = std::max(1, params[1]);
        const int32_t stride_h = std::max(1, params[2]);

        const TfLiteOpaqueTensor* in_t = a.OpaqueNodeGetInput(ctx, node, 0);
        const TfLiteOpaqueTensor* w_t = a.OpaqueNodeGetInput(ctx, node, 1);
        TfLiteOpaqueTensor* out_t = a.OpaqueNodeGetOutput(ctx, node, 0);
        if (!in_t || !w_t || !out_t || a.OpaqueTensorNumDims(in_t) != 4 ||
            a.OpaqueTensorNumDims(w_t) != 4) {
            return kTfLiteError;
        }
        const int32_t n = a.OpaqueTensorDim(in_t, 0);
        const int32_t h_in = a.OpaqueTensorDim(in_t, 1);
        const int32_t w_in = a.OpaqueTensorDim(in_t, 2);
        const int32_t c_in = a.OpaqueTensorDim(in_t, 3);
        const int32_t c_out = a.OpaqueTensorDim(w_t, 0);
        const int32_t kh = a.OpaqueTensorDim(w_t, 1);
        const int32_t kw = a.OpaqueTensorDim(w_t, 2);
        const int32_t w_c_in = a.OpaqueTensorDim(w_t, 3);
        if (n <= 0 || h_in <= 0 || w_in <= 0 || c_in <= 0 || c_out <= 0 || kh <= 0 ||
            kw <= 0 || w_c_in != c_in) {
            return kTfLiteError;
        }
        const int32_t h_out = (padding == 1) ? (h_in * stride_h) : ((h_in - 1) * stride_h + kh);
        const int32_t w_out = (padding == 1) ? (w_in * stride_w) : ((w_in - 1) * stride_w + kw);
        if (h_out <= 0 || w_out <= 0) {
            return kTfLiteError;
        }
        TfLiteIntArray* dims = a.IntArrayCreate(4);
        if (!dims) {
            return kTfLiteError;
        }
        dims->data[0] = n;
        dims->data[1] = h_out;
        dims->data[2] = w_out;
        dims->data[3] = c_out;
        return a.OpaqueContextResizeTensor(ctx, out_t, dims);
    }

    static TfLiteStatus Conv2dTransposeBiasInvoke(TfLiteOpaqueContext* ctx,
                                                  TfLiteOpaqueNode* node) {
        const auto& a = Instance().api;
        if (!a.HasOpaqueCustomOpApi()) {
            return kTfLiteError;
        }
        const void* raw_init = nullptr;
        int init_size = 0;
        if (a.OpaqueNodeGetCustomInitialData(node, &raw_init, &init_size) != kTfLiteOk ||
            !raw_init || init_size < 12) {
            return kTfLiteError;
        }
        int32_t params[3]{1, 2, 2};
        std::memcpy(params, raw_init, sizeof(params));
        const int32_t padding = params[0];
        const int32_t stride_w = std::max(1, params[1]);
        const int32_t stride_h = std::max(1, params[2]);

        const TfLiteOpaqueTensor* in_t = a.OpaqueNodeGetInput(ctx, node, 0);
        const TfLiteOpaqueTensor* w_t = a.OpaqueNodeGetInput(ctx, node, 1);
        const TfLiteOpaqueTensor* b_t =
            (a.OpaqueNodeNumberOfInputs(node) >= 3) ? a.OpaqueNodeGetInput(ctx, node, 2) : nullptr;
        TfLiteOpaqueTensor* out_t = a.OpaqueNodeGetOutput(ctx, node, 0);
        if (!in_t || !w_t || !out_t || a.OpaqueTensorNumDims(in_t) != 4 ||
            a.OpaqueTensorNumDims(w_t) != 4 || a.OpaqueTensorNumDims(out_t) != 4 ||
            a.OpaqueTensorType(in_t) != kTfLiteFloat32 ||
            a.OpaqueTensorType(w_t) != kTfLiteFloat32 ||
            a.OpaqueTensorType(out_t) != kTfLiteFloat32) {
            return kTfLiteError;
        }
        const auto* in_data = static_cast<const float*>(a.OpaqueTensorData(in_t));
        const auto* w_data = static_cast<const float*>(a.OpaqueTensorData(w_t));
        const auto* b_data =
            (b_t && a.OpaqueTensorType(b_t) == kTfLiteFloat32)
                ? static_cast<const float*>(a.OpaqueTensorData(b_t))
                : nullptr;
        auto* out_data = static_cast<float*>(a.OpaqueTensorData(out_t));
        if (!in_data || !w_data || !out_data) {
            return kTfLiteError;
        }
        const int32_t batches = a.OpaqueTensorDim(in_t, 0);
        const int32_t h_in = a.OpaqueTensorDim(in_t, 1);
        const int32_t w_in = a.OpaqueTensorDim(in_t, 2);
        const int32_t c_in = a.OpaqueTensorDim(in_t, 3);
        const int32_t c_out = a.OpaqueTensorDim(w_t, 0);
        const int32_t kh = a.OpaqueTensorDim(w_t, 1);
        const int32_t kw = a.OpaqueTensorDim(w_t, 2);
        const int32_t h_out = a.OpaqueTensorDim(out_t, 1);
        const int32_t w_out = a.OpaqueTensorDim(out_t, 2);
        if (batches <= 0 || h_in <= 0 || w_in <= 0 || c_in <= 0 || c_out <= 0 || kh <= 0 ||
            kw <= 0 || h_out <= 0 || w_out <= 0 ||
            a.OpaqueTensorDim(w_t, 3) != c_in ||
            a.OpaqueTensorDim(out_t, 0) != batches ||
            a.OpaqueTensorDim(out_t, 3) != c_out) {
            return kTfLiteError;
        }
        if (b_data) {
            const int32_t b_ndims = a.OpaqueTensorNumDims(b_t);
            int64_t b_elems = (b_ndims > 0) ? 1 : 0;
            for (int32_t d = 0; d < b_ndims; ++d) {
                const int32_t dv = a.OpaqueTensorDim(b_t, d);
                if (dv <= 0) {
                    b_elems = 0;
                    break;
                }
                b_elems *= dv;
            }
            if (b_elems < static_cast<int64_t>(c_out)) {
                return kTfLiteError;
            }
        }

        const int32_t pad_h =
            (padding == 1) ? std::max<int32_t>(0, (h_in - 1) * stride_h + kh - h_out) : 0;
        const int32_t pad_w =
            (padding == 1) ? std::max<int32_t>(0, (w_in - 1) * stride_w + kw - w_out) : 0;
        const int32_t pad_top = pad_h / 2;
        const int32_t pad_left = pad_w / 2;

        const size_t total_px = static_cast<size_t>(batches) * h_out * w_out;
        if (b_data) {
            for (size_t p = 0; p < total_px; ++p) {
                for (int32_t oc = 0; oc < c_out; ++oc) {
                    out_data[p * static_cast<size_t>(c_out) + static_cast<size_t>(oc)] = b_data[oc];
                }
            }
        } else {
            std::fill_n(out_data, total_px * static_cast<size_t>(c_out), 0.0f);
        }

        for (int32_t n = 0; n < batches; ++n) {
            for (int32_t iy = 0; iy < h_in; ++iy) {
                for (int32_t ix = 0; ix < w_in; ++ix) {
                    const float* in_px =
                        in_data +
                        ((static_cast<size_t>(n) * h_in + static_cast<size_t>(iy)) * w_in +
                         static_cast<size_t>(ix)) *
                            static_cast<size_t>(c_in);
                    for (int32_t ky = 0; ky < kh; ++ky) {
                        const int32_t oy = iy * stride_h + ky - pad_top;
                        if (oy < 0 || oy >= h_out) continue;
                        for (int32_t kx = 0; kx < kw; ++kx) {
                            const int32_t ox = ix * stride_w + kx - pad_left;
                            if (ox < 0 || ox >= w_out) continue;
                            float* out_px =
                                out_data +
                                ((static_cast<size_t>(n) * h_out + static_cast<size_t>(oy)) *
                                     w_out +
                                 static_cast<size_t>(ox)) *
                                    static_cast<size_t>(c_out);
                            for (int32_t oc = 0; oc < c_out; ++oc) {
                                const float* w_row =
                                    w_data +
                                    ((static_cast<size_t>(oc) * kh + static_cast<size_t>(ky)) *
                                         kw +
                                     static_cast<size_t>(kx)) *
                                        static_cast<size_t>(c_in);
                                float acc = out_px[oc];
                                for (int32_t ic = 0; ic < c_in; ++ic) {
                                    acc += in_px[ic] * w_row[ic];
                                }
                                out_px[oc] = acc;
                            }
                        }
                    }
                }
            }
        }
        return kTfLiteOk;
    }

    template <typename Fn>
    static Fn Resolve(void* handle, const char* name) {
        return handle ? reinterpret_cast<Fn>(::dlsym(handle, name)) : nullptr;
    }

    static std::vector<std::filesystem::path> ParseSearchDirs(const std::string& raw) {
        std::vector<std::filesystem::path> dirs;
        size_t start = 0;
        while (start <= raw.size()) {
            const size_t sep = raw.find(':', start);
            const size_t end = (sep == std::string::npos) ? raw.size() : sep;
            if (end > start) {
                std::error_code ec;
                const auto dir = std::filesystem::weakly_canonical(
                    std::filesystem::path(raw.substr(start, end - start)), ec);
                if (!ec && std::filesystem::is_directory(dir, ec)) {
                    dirs.push_back(dir);
                }
            }
            if (sep == std::string::npos) {
                break;
            }
            start = sep + 1;
        }
        return dirs;
    }

    static bool IsRegularAbsoluteFile(const std::filesystem::path& path) {
        struct stat st{};
        return path.is_absolute() && ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
    }

    void ProbeGpuDelegateLocked(const std::vector<std::filesystem::path>& dirs) {
        if (api.GpuDelegateCreate && api.GpuDelegateDelete) {
            return;
        }
        constexpr const char* kGpuNames[] = {
            "libtensorflowlite_gpu_delegate.so",
            "libtensorflowlite_gpu_jni.so",
        };
        for (const auto& dir : dirs) {
            for (const char* soname : kGpuNames) {
                const auto gpu_path = dir / soname;
                if (!IsRegularAbsoluteFile(gpu_path)) {
                    continue;
                }
                gpu_lib = ::dlopen(gpu_path.c_str(), RTLD_NOW | RTLD_LOCAL);
                if (gpu_lib) {
                    break;
                }
            }
            if (gpu_lib) {
                break;
            }
        }
        if (!gpu_lib) {
            for (const char* soname : kGpuNames) {
                gpu_lib = ::dlopen(soname, RTLD_NOW | RTLD_LOCAL);
                if (gpu_lib) {
                    break;
                }
            }
        }
        if (gpu_lib) {
            api.GpuDelegateCreate =
                Resolve<TfLiteDelegate* (*)(const void*)>(gpu_lib, "TfLiteGpuDelegateV2Create");
            api.GpuDelegateDelete =
                Resolve<void (*)(TfLiteDelegate*)>(gpu_lib, "TfLiteGpuDelegateV2Delete");
        }
    }

    bool ProbeQnnDelegateLocked(const std::vector<std::filesystem::path>& dirs) {
        if (qnn_lib) {
            return false;
        }
        std::filesystem::path matched_dir;
        for (const auto& dir : dirs) {
            const auto qnn_path = dir / "libQnnTFLiteDelegate.so";
            if (!IsRegularAbsoluteFile(qnn_path)) {
                continue;
            }
            qnn_lib = ::dlopen(qnn_path.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (qnn_lib) {
                matched_dir = dir;
                break;
            }
        }
        if (!qnn_lib) {
            qnn_lib = ::dlopen("libQnnTFLiteDelegate.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (!qnn_lib) {
            return false;
        }
        api.QnnDelegateOptionsDefault =
            Resolve<TfLiteQnnDelegateOptions (*)(void)>(qnn_lib, "TfLiteQnnDelegateOptionsDefault");
        api.QnnDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const TfLiteQnnDelegateOptions*)>(
                qnn_lib, "TfLiteQnnDelegateCreate");
        api.QnnDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(qnn_lib, "TfLiteQnnDelegateDelete");
        if (api.QnnDelegateCreate) {
            Dl_info dli{};
            if (::dladdr(reinterpret_cast<const void*>(api.QnnDelegateCreate), &dli) != 0 &&
                dli.dli_fname != nullptr) {
                const std::filesystem::path lib_path(dli.dli_fname);
                if (lib_path.is_absolute() && lib_path.has_parent_path()) {
                    qnn_native_lib_dir = lib_path.parent_path().string();
                }
            }
        }
        if (qnn_native_lib_dir.empty() && !matched_dir.empty()) {
            qnn_native_lib_dir = matched_dir.string();
        }
        return api.QnnDelegateCreate && api.QnnDelegateDelete;
    }

    bool EnsureLoaded(const std::string& search_dir) {
        std::lock_guard<std::mutex> lock(mutex);
        const bool new_dirs = !search_dir.empty() && search_dir != last_search_dirs;
        if (loaded) {
            if (new_dirs && (!qnn_lib || !(api.GpuDelegateCreate && api.GpuDelegateDelete))) {
                const auto dirs = ParseSearchDirs(search_dir);
                ProbeGpuDelegateLocked(dirs);
                ProbeQnnDelegateLocked(dirs);
                last_search_dirs = search_dir;
            }
            return true;
        }
        if (attempted && (search_dir.empty() || search_dir == last_search_dirs)) {
            return false;
        }
        attempted = true;
        last_search_dirs = search_dir;

        const auto dirs = ParseSearchDirs(search_dir);
        constexpr const char* kDefaultNames[] = {
            "libtensorflowlite_c.so",
            "liblitert_c.so",
            "libtensorflowlite_jni.so",
        };
        for (const auto& dir : dirs) {
            for (const char* lib_name : kDefaultNames) {
                const auto candidate = dir / lib_name;
                if (!IsRegularAbsoluteFile(candidate)) {
                    continue;
                }
                core_lib = ::dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL);
                if (core_lib) {
                    break;
                }
            }
            if (core_lib) {
                break;
            }
        }
        if (!core_lib) {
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
        api.TensorName =
            Resolve<const char* (*)(const TfLiteTensor*)>(core_lib, "TfLiteTensorName");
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

        // Probe GPU delegate inside core_lib or companion runtime search dirs.
        api.GpuDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteGpuDelegateV2Create");
        api.GpuDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteGpuDelegateV2Delete");
        ProbeGpuDelegateLocked(dirs);

        // Probe Qualcomm QNN delegate (libQnnTFLiteDelegate.so) when bundled or provided by plugin.
        ProbeQnnDelegateLocked(dirs);

        api.NnapiDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteNnapiDelegateCreate");
        api.NnapiDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteNnapiDelegateDelete");

        api.XnnpackDelegateCreate =
            Resolve<TfLiteDelegate* (*)(const void*)>(core_lib, "TfLiteXNNPackDelegateCreate");
        api.XnnpackDelegateDelete =
            Resolve<void (*)(TfLiteDelegate*)>(core_lib, "TfLiteXNNPackDelegateDelete");

        api.OperatorCreate = Resolve<TfLiteOperator* (*)(int32_t, const char*, int, void*)>(
            core_lib, "TfLiteOperatorCreate");
        api.OperatorDelete =
            Resolve<void (*)(TfLiteOperator*)>(core_lib, "TfLiteOperatorDelete");
        api.OperatorSetPrepare = Resolve<void (*)(
            TfLiteOperator*, TfLiteStatus (*)(TfLiteOpaqueContext*, TfLiteOpaqueNode*))>(
            core_lib, "TfLiteOperatorSetPrepare");
        api.OperatorSetInvoke = Resolve<void (*)(
            TfLiteOperator*, TfLiteStatus (*)(TfLiteOpaqueContext*, TfLiteOpaqueNode*))>(
            core_lib, "TfLiteOperatorSetInvoke");
        api.OptionsAddOperator = Resolve<void (*)(TfLiteInterpreterOptions*, TfLiteOperator*)>(
            core_lib, "TfLiteInterpreterOptionsAddOperator");
        api.OpaqueNodeGetCustomInitialData =
            Resolve<TfLiteStatus (*)(const TfLiteOpaqueNode*, const void**, int*)>(
                core_lib, "TfLiteOpaqueNodeGetCustomInitialData");
        api.OpaqueNodeGetInput = Resolve<const TfLiteOpaqueTensor* (*)(
            const TfLiteOpaqueContext*, const TfLiteOpaqueNode*, int)>(
            core_lib, "TfLiteOpaqueNodeGetInput");
        api.OpaqueNodeGetOutput = Resolve<TfLiteOpaqueTensor* (*)(
            const TfLiteOpaqueContext*, const TfLiteOpaqueNode*, int)>(
            core_lib, "TfLiteOpaqueNodeGetOutput");
        api.OpaqueNodeNumberOfInputs =
            Resolve<int (*)(const TfLiteOpaqueNode*)>(core_lib, "TfLiteOpaqueNodeNumberOfInputs");
        api.OpaqueNodeNumberOfOutputs =
            Resolve<int (*)(const TfLiteOpaqueNode*)>(core_lib, "TfLiteOpaqueNodeNumberOfOutputs");
        api.OpaqueTensorData =
            Resolve<void* (*)(const TfLiteOpaqueTensor*)>(core_lib, "TfLiteOpaqueTensorData");
        api.OpaqueTensorDim = Resolve<int32_t (*)(const TfLiteOpaqueTensor*, int32_t)>(
            core_lib, "TfLiteOpaqueTensorDim");
        api.OpaqueTensorNumDims =
            Resolve<int32_t (*)(const TfLiteOpaqueTensor*)>(core_lib, "TfLiteOpaqueTensorNumDims");
        api.OpaqueTensorType = Resolve<TfLiteType (*)(const TfLiteOpaqueTensor*)>(
            core_lib, "TfLiteOpaqueTensorType");
        api.OpaqueContextResizeTensor =
            Resolve<TfLiteStatus (*)(TfLiteOpaqueContext*, TfLiteOpaqueTensor*, TfLiteIntArray*)>(
                core_lib, "TfLiteOpaqueContextResizeTensor");
        api.IntArrayCreate =
            Resolve<TfLiteIntArray* (*)(int)>(core_lib, "TfLiteIntArrayCreate");

        if (api.HasOpaqueCustomOpApi()) {
            // kTfLiteBuiltinCustom = 32
            conv2d_transpose_bias_op =
                api.OperatorCreate(32, "Convolution2DTransposeBias", 1, nullptr);
            if (conv2d_transpose_bias_op) {
                api.OperatorSetPrepare(conv2d_transpose_bias_op, &Conv2dTransposeBiasPrepare);
                api.OperatorSetInvoke(conv2d_transpose_bias_op, &Conv2dTransposeBiasInvoke);
            }
        }

        if (api.Version) {
            const char* ver = api.Version();
            version_string = ver ? ver : "";
        }
        __android_log_print(
            ANDROID_LOG_INFO,
            "CohavoraInference",
            "runtime_loaded=1 ver=%s gpu_delegate=%d qnn_delegate=%d qnn_defaults=%d qnn_dir_ready=%d nnapi=%d xnnpack=%d",
            version_string.c_str(),
            (api.GpuDelegateCreate && api.GpuDelegateDelete) ? 1 : 0,
            (api.QnnDelegateCreate && api.QnnDelegateDelete) ? 1 : 0,
            api.QnnDelegateOptionsDefault ? 1 : 0,
            qnn_native_lib_dir.empty() ? 0 : 1,
            (api.NnapiDelegateCreate && api.NnapiDelegateDelete) ? 1 : 0,
            (api.XnnpackDelegateCreate && api.XnnpackDelegateDelete) ? 1 : 0);
        loaded = true;
        return true;
    }

    TfLiteApiTable GetApiSnapshot() {
        std::lock_guard<std::mutex> lock(mutex);
        return api;
    }

    std::string GetQnnNativeLibDir() {
        std::lock_guard<std::mutex> lock(mutex);
        return qnn_native_lib_dir;
    }

    std::string qnn_native_lib_dir;
};

uint64_t NowMicros() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

void SyncFallbackFaceSlots(const InferenceFrameView& frame, FaceLandmarksResult& out_result) {
    for (auto& f : out_result.faces) {
        f.detected = false;
        f.points.clear();
    }
    if (out_result.detected && !out_result.points.empty()) {
        auto& f0 = out_result.faces[0];
        f0.detected = true;
        f0.confidence = out_result.confidence;
        f0.yaw_deg = out_result.yaw_deg;
        f0.pitch_deg = out_result.pitch_deg;
        f0.roll_deg = out_result.roll_deg;
        f0.face_id = 1;
        f0.face_bbox = out_result.face_bbox;
        f0.tracking_roi = detail::ComputeAlignedRoiFromBoxAndRoll(
            out_result.face_bbox, 0.0f, frame.width, frame.height, 1.45f);
        f0.points = out_result.points;
        out_result.face_count = 1u;
    } else {
        out_result.face_count = 0u;
    }
}

struct LiteRtSessionWrapper {
    // TfLiteModelCreate requires model_data to outlive TfLiteInterpreter.
    // Prefer pinning the ModelPackManager lease directly (zero heap copy); fall back to
    // retained_model_bytes only for non-pack raw buffers (e.g. unit test fixtures).
    PackAssetLeaseHandle* asset_lease = nullptr;
    std::vector<uint8_t> retained_model_bytes;
    TfLiteModel* model = nullptr;
    TfLiteInterpreter* interpreter = nullptr;
    TfLiteDelegate* delegate = nullptr;
    bool using_qnn = false;
    bool using_qnn_gpu = false;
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
        if (asset_lease) {
            ModelPackManager::Instance().CloseAsset(asset_lease);
            asset_lease = nullptr;
        }
        using_qnn = false;
        using_qnn_gpu = false;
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
    wrap.asset_lease = ModelPackManager::Instance().RetainLeaseForBuffer(blob.data, blob.size);
    if (wrap.asset_lease) {
        wrap.model = api.ModelCreate(blob.data, blob.size);
    } else {
        wrap.retained_model_bytes.assign(blob.data, blob.data + blob.size);
        wrap.model = api.ModelCreate(
            wrap.retained_model_bytes.data(), wrap.retained_model_bytes.size());
    }
    if (!wrap.model) {
        wrap.Reset(api);
        return false;
    }

    const int32_t threads = static_cast<int32_t>(std::clamp<uint32_t>(opts.max_threads, 1, 4));
    const std::string qnn_dir = LiteRtSharedRuntime::Instance().GetQnnNativeLibDir();
    auto resolve_qnn_backend_lib = [&](const char* soname) -> std::string {
        if (qnn_dir.empty()) {
            return {};
        }
        const auto candidate = std::filesystem::path(qnn_dir) / soname;
        struct stat st{};
        if (candidate.is_absolute() && ::stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            return candidate.string();
        }
        return {};
    };
    auto mode_name = [](int mode) -> const char* {
        switch (mode) {
            case 0: return "litert-qnn-npu";
            case 1: return "litert-gpu";
            case 2: return "litert-qnn-gpu";
            case 3: return "litert-nnapi";
            case 4: return "litert-xnnpack";
            default: return "litert-cpu";
        }
    };
    auto try_build = [&](int mode) -> bool {
        TfLiteInterpreterOptions* io = api.OptionsCreate();
        if (!io) {
            return false;
        }
        api.OptionsSetNumThreads(io, threads);
        if (api.OptionsAddOperator && LiteRtSharedRuntime::Instance().conv2d_transpose_bias_op) {
            api.OptionsAddOperator(io, LiteRtSharedRuntime::Instance().conv2d_transpose_bias_op);
        }
        TfLiteDelegate* del = nullptr;
        bool is_qnn = false;
        bool is_qnn_gpu = false;
        bool is_gpu = false;
        bool is_nnapi = false;
        bool is_xnn = false;
        std::string qnn_lib_path_buf;
        if ((mode == 0 || mode == 2) && api.OptionsAddDelegate &&
            api.QnnDelegateOptionsDefault && api.QnnDelegateCreate && api.QnnDelegateDelete) {
            TfLiteQnnDelegateOptions qnn_opts = api.QnnDelegateOptionsDefault();
            if (mode == 0) {
                qnn_opts.backend_type = kQnnHtpBackend;
                qnn_opts.htp_options.precision = kQnnHtpFp16;
                if (!qnn_dir.empty()) {
                    qnn_opts.skel_library_dir = qnn_dir.c_str();
                }
                qnn_lib_path_buf = resolve_qnn_backend_lib("libQnnHtp.so");
                if (!qnn_lib_path_buf.empty()) {
                    qnn_opts.library_path = qnn_lib_path_buf.c_str();
                }
            } else {
                qnn_opts.backend_type = kQnnGpuBackend;
                qnn_opts.gpu_options.precision = kQnnGpuFp16;
                qnn_lib_path_buf = resolve_qnn_backend_lib("libQnnGpu.so");
                if (!qnn_lib_path_buf.empty()) {
                    qnn_opts.library_path = qnn_lib_path_buf.c_str();
                }
                is_qnn_gpu = true;
            }
            del = api.QnnDelegateCreate(&qnn_opts);
            if (!del) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraInference",
                                    "session_try ep=%s status=delegate_create_failed",
                                    mode_name(mode));
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_qnn = true;
        } else if (mode == 1 && api.OptionsAddDelegate && api.GpuDelegateCreate && api.GpuDelegateDelete) {
            del = api.GpuDelegateCreate(nullptr);
            if (!del) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraInference",
                                    "session_try ep=%s status=delegate_create_failed",
                                    mode_name(mode));
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_gpu = true;
        } else if (mode == 3 && api.OptionsAddDelegate && api.NnapiDelegateCreate && api.NnapiDelegateDelete) {
            del = api.NnapiDelegateCreate(nullptr);
            if (!del) {
                api.OptionsDelete(io);
                return false;
            }
            api.OptionsAddDelegate(io, del);
            is_nnapi = true;
        } else if (mode == 4 && api.OptionsAddDelegate && api.XnnpackDelegateCreate &&
                   api.XnnpackDelegateDelete) {
            del = api.XnnpackDelegateCreate(nullptr);
            if (del) {
                api.OptionsAddDelegate(io, del);
                is_xnn = true;
            }
        } else if (mode != 5) {
            api.OptionsDelete(io);
            return false;
        }

        TfLiteInterpreter* interp = api.InterpreterCreate(wrap.model, io);
        api.OptionsDelete(io);
        if (!interp || api.AllocateTensors(interp) != kTfLiteOk ||
            api.GetInputTensorCount(interp) <= 0 || api.GetOutputTensorCount(interp) <= 0) {
            __android_log_print(ANDROID_LOG_INFO, "CohavoraInference",
                                "session_try ep=%s status=%s",
                                mode_name(mode),
                                interp ? "allocate_failed" : "interpreter_create_failed");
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
        wrap.using_qnn_gpu = is_qnn_gpu;
        wrap.using_gpu = is_gpu;
        wrap.using_nnapi = is_nnapi;
        wrap.using_xnnpack = is_xnn;
        __android_log_print(ANDROID_LOG_INFO, "CohavoraInference",
                            "session_ready ep=%s hw=%d threads=%d fallback=%ux%u",
                            mode_name(mode), (is_qnn || is_gpu || is_nnapi) ? 1 : 0,
                            threads, fallback_w, fallback_h);
        return true;
    };

    const bool want_hw = (opts.device_preference != InferenceDevicePreference::CpuOnly);
    bool built = false;
    if (want_hw) {
        // QNN HTP NPU -> LiteRT GPUv2 -> QNN GPU -> NNAPI
        built = try_build(0) || try_build(1) || try_build(2) || try_build(3);
    }
    if (!built) {
        built = try_build(4); // XNNPACK delegate
    }
    if (!built) {
        built = try_build(5); // Plain CPU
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
        const bool has_real_model =
            runtime_loaded_ &&
            (seg_session_.interpreter != nullptr ||
             det_session_.interpreter != nullptr ||
             landmark_session_.interpreter != nullptr);
        info.backend_kind = runtime_loaded_ ? InferenceBackendKind::LiteRt
                                            : InferenceBackendKind::Fallback;
        info.activation_mode = has_real_model
            ? InferenceActivationMode::RealModel
            : InferenceActivationMode::HeuristicFallback;
        if (!runtime_loaded_) {
            info.backend_name = "litert-cpu-lite";
        } else if (seg_session_.using_qnn || landmark_session_.using_qnn ||
                   det_session_.using_qnn) {
            const bool any_htp = (seg_session_.using_qnn && !seg_session_.using_qnn_gpu) ||
                                 (landmark_session_.using_qnn && !landmark_session_.using_qnn_gpu) ||
                                 (det_session_.using_qnn && !det_session_.using_qnn_gpu);
            info.backend_name = any_htp ? "litert-qnn-npu" : "litert-qnn-gpu";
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
        const TfLiteApiTable api_snap = rt.GetApiSnapshot();

        if (assets.segmentation_model.IsValid()) {
            seg_zero_to_one_ = assets.segmentation_zero_to_one;
            seg_bottom_replicate_pad_ = assets.segmentation_bottom_replicate_pad;
            BuildLiteRtSession(api_snap, assets.segmentation_model, options_,
                               options_.seg_input_width, options_.seg_input_height,
                               seg_session_);
        }
        if (assets.face_detector_model.IsValid()) {
            BuildLiteRtSession(api_snap, assets.face_detector_model, options_,
                               options_.face_det_input_size, options_.face_det_input_size,
                               det_session_);
        }
        if (assets.face_landmark_model.IsValid()) {
            BuildLiteRtSession(api_snap, assets.face_landmark_model, options_,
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
        const auto seg_lb = detail::ComputeSegmentationLetterbox(
            frame.width, frame.height, seg_session_.input_width, seg_session_.input_height,
            detail::kSegmentationMaxAspectStretch, seg_bottom_replicate_pad_);
        const bool use_seg_lb = !detail::IsIdentityLetterbox(seg_lb);
        TfLiteStatus copy_st = kTfLiteError;

        if (seg_session_.input_type == kTfLiteUInt8) {
            if (use_seg_lb) {
                detail::LetterboxResizeRgbU8WithTransform(
                    frame, seg_session_.input_width, seg_session_.input_height,
                    detail::TensorLayout::NHWC, seg_lb, u8_scratch_);
            } else {
                detail::CropResizeRgbU8(frame, full_roi, seg_session_.input_width,
                                        seg_session_.input_height, detail::TensorLayout::NHWC,
                                        u8_scratch_);
            }
            if (in_tensor && api.TensorByteSize(in_tensor) >= u8_scratch_.size()) {
                copy_st = api.TensorCopyFromBuffer(in_tensor, u8_scratch_.data(),
                                                   u8_scratch_.size());
            }
        } else {
            if (use_seg_lb) {
                detail::LetterboxResizeNormalizeRgbFloatWithTransform(
                    frame, seg_session_.input_width, seg_session_.input_height,
                    detail::TensorLayout::NHWC, seg_zero_to_one_, seg_lb, float_scratch_);
            } else {
                detail::CropResizeNormalizeRgbFloat(frame, full_roi, seg_session_.input_width,
                                                    seg_session_.input_height,
                                                    detail::TensorLayout::NHWC, seg_zero_to_one_,
                                                    float_scratch_);
            }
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
                detail::FinalizeSegmentationMaskOutput(float_scratch_.data(), mw, mh, ch,
                                                       detail::TensorLayout::NHWC, seg_lb,
                                                       seg_post_scratch_, out_result);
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
            SyncFallbackFaceSlots(frame, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const auto& api = LiteRtSharedRuntime::Instance().api;
        const uint32_t max_faces = std::clamp<uint32_t>(options_.max_faces, 1u, 2u);
        const bool run_full =
            tracker_.ShouldRunFullFrame(frame.frame_index) || (tracker_.TrackedFaceCount() == 0);

        std::array<OrientedFaceRoi, 2> target_rois{};
        uint32_t target_count = 0;

        if (run_full) {
            if (det_session_.interpreter) {
                const NormalizedRect full_roi{0.0f, 0.0f, 1.0f, 1.0f};
                detail::LetterboxTransform det_lb{};
                const bool use_letterbox =
                    (det_session_.input_type != kTfLiteUInt8) && (frame.width != frame.height);
                TfLiteTensor* det_in = api.GetInputTensor(det_session_.interpreter, 0);
                TfLiteStatus copy_st = kTfLiteError;
                if (det_session_.input_type == kTfLiteUInt8) {
                    detail::CropResizeRgbU8(frame, full_roi, det_session_.input_width,
                                            det_session_.input_height, detail::TensorLayout::NHWC,
                                            u8_scratch_);
                    if (det_in && api.TensorByteSize(det_in) >= u8_scratch_.size()) {
                        copy_st = api.TensorCopyFromBuffer(det_in, u8_scratch_.data(),
                                                           u8_scratch_.size());
                    }
                } else {
                    if (use_letterbox) {
                        det_lb = detail::LetterboxResizeNormalizeRgbFloat(
                            frame, det_session_.input_width, det_session_.input_height,
                            detail::TensorLayout::NHWC, false, float_scratch_);
                    } else {
                        detail::CropResizeNormalizeRgbFloat(frame, full_roi,
                                                            det_session_.input_width,
                                                            det_session_.input_height,
                                                            detail::TensorLayout::NHWC, false,
                                                            float_scratch_);
                    }
                    const size_t det_bytes = float_scratch_.size() * sizeof(float);
                    if (det_in && api.TensorByteSize(det_in) >= det_bytes) {
                        copy_st = api.TensorCopyFromBuffer(det_in, float_scratch_.data(), det_bytes);
                    }
                }

                if (copy_st == kTfLiteOk && api.Invoke(det_session_.interpreter) == kTfLiteOk) {
                    const int32_t out_cnt = api.GetOutputTensorCount(det_session_.interpreter);
                    const TfLiteTensor* t0_out =
                        (out_cnt > 0) ? api.GetOutputTensor(det_session_.interpreter, 0) : nullptr;
                    const TfLiteTensor* t1_out =
                        (out_cnt > 1) ? api.GetOutputTensor(det_session_.interpreter, 1) : nullptr;
                    const size_t b0 = (t0_out && api.TensorType(t0_out) == kTfLiteFloat32)
                                          ? api.TensorByteSize(t0_out)
                                          : 0;
                    const size_t b1 = (t1_out && api.TensorType(t1_out) == kTfLiteFloat32)
                                          ? api.TensorByteSize(t1_out)
                                          : 0;

                    const float* p0 = nullptr;
                    size_t e0 = 0;
                    const float* p1 = nullptr;
                    size_t e1 = 0;
                    if (b0 >= sizeof(float)) {
                        float_scratch_.resize(b0 / sizeof(float));
                        if (api.TensorCopyToBuffer(t0_out, float_scratch_.data(), b0) == kTfLiteOk) {
                            p0 = float_scratch_.data();
                            e0 = float_scratch_.size();
                        }
                    }
                    if (b1 >= sizeof(float)) {
                        aux_float_scratch_.resize(b1 / sizeof(float));
                        if (api.TensorCopyToBuffer(t1_out, aux_float_scratch_.data(), b1) ==
                            kTfLiteOk) {
                            p1 = aux_float_scratch_.data();
                            e1 = aux_float_scratch_.size();
                        }
                    }

                    const float* reg_ptr = p0;
                    size_t reg_elems = e0;
                    const float* score_ptr = p1;
                    size_t score_elems = e1;
                    if (p1 && e1 >= 896u * 16u && p0 && e0 >= 896u && e0 < 896u * 16u) {
                        reg_ptr = p1;
                        reg_elems = e1;
                        score_ptr = p0;
                        score_elems = e0;
                    }
                    const bool decoded_full_896 =
                        (reg_ptr != nullptr && reg_elems >= 896u * 16u &&
                         score_ptr != nullptr && score_elems >= 896u);

                    std::array<BlazeFaceDetection, 2> dets{};
                    uint32_t det_count = 0;
                    if (reg_ptr && detail::DecodeBlazeFaceShortRange896(
                                       reg_ptr, reg_elems, score_ptr, score_elems,
                                       frame.width, frame.height,
                                       options_.confidence_redetect_threshold, 0.30f,
                                       dets, det_count)) {
                        for (uint32_t i = 0; i < det_count && target_count < max_faces; ++i) {
                            if (use_letterbox && reg_elems >= 896u * 16u &&
                                !detail::UnletterboxDetection(dets[i], det_lb, frame.width,
                                                              frame.height)) {
                                continue;
                            }
                            target_rois[target_count++] = dets[i].aligned_roi;
                        }
                    }
                    if (decoded_full_896 && target_count == 0) {
                        for (auto& f : out_result.faces) {
                            f.detected = false;
                            f.points.clear();
                        }
                        out_result.face_count = 0;
                        out_result.SyncPrimaryFromFaces();
                        out_result.tracking_roi = full_roi;
                        out_result.ran_full_frame_detection = true;
                        out_result.used_hardware_ep =
                            det_session_.using_qnn || det_session_.using_gpu ||
                            det_session_.using_nnapi;
                        out_result.used_fallback_heuristic = false;
                        tracker_.Reset();
                        out_result.inference_time_us = NowMicros() - t0;
                        return true;
                    }
                }
            }
            if (target_count == 0) {
                target_rois[0] = OrientedFaceRoi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};
                target_count = 1;
            }
        } else {
            const uint32_t tracked = std::min<uint32_t>(tracker_.TrackedFaceCount(), max_faces);
            for (uint32_t k = 0; k < tracked; ++k) {
                target_rois[target_count++] = tracker_.CurrentOrientedRoi(frame.frame_index, k);
            }
            if (target_count == 0) {
                target_rois[0] = OrientedFaceRoi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};
                target_count = 1;
            }
        }

        for (auto& f : out_result.faces) {
            f.detected = false;
            f.points.clear();
        }
        std::array<OrientedFaceRoi, 2> next_rois{};
        std::array<float, 2> next_confs{0.0f, 0.0f};
        uint32_t valid_count = 0;
        bool any_lm_ran = false;

        for (uint32_t k = 0; k < target_count; ++k) {
            detail::CropRotateNormalizeRgbFloat(
                frame, target_rois[k], landmark_session_.input_width,
                landmark_session_.input_height, detail::TensorLayout::NHWC, true, float_scratch_);
            TfLiteTensor* lm_in = api.GetInputTensor(landmark_session_.interpreter, 0);
            const size_t lm_bytes = float_scratch_.size() * sizeof(float);
            if (!lm_in || api.TensorByteSize(lm_in) < lm_bytes ||
                api.TensorCopyFromBuffer(lm_in, float_scratch_.data(), lm_bytes) != kTfLiteOk ||
                api.Invoke(landmark_session_.interpreter) != kTfLiteOk) {
                continue;
            }

            const int32_t out_cnt = api.GetOutputTensorCount(landmark_session_.interpreter);
            const TfLiteTensor* best_lm_t = nullptr;
            size_t best_lm_bytes = 0;
            int32_t best_lm_idx = -1;
            for (int32_t oi = 0; oi < out_cnt; ++oi) {
                const TfLiteTensor* ot = api.GetOutputTensor(landmark_session_.interpreter, oi);
                if (!ot || api.TensorType(ot) != kTfLiteFloat32) continue;
                const size_t ob = api.TensorByteSize(ot);
                if (ob >= 6u * sizeof(float) && ob > best_lm_bytes) {
                    best_lm_t = ot;
                    best_lm_bytes = ob;
                    best_lm_idx = oi;
                }
            }
            if (!best_lm_t) {
                continue;
            }
            float_scratch_.resize(best_lm_bytes / sizeof(float));
            if (api.TensorCopyToBuffer(best_lm_t, float_scratch_.data(), best_lm_bytes) !=
                kTfLiteOk) {
                continue;
            }

            any_lm_ran = true;
            SingleFaceLandmarks face{};
            detail::ParseAndUnrotateLandmarksV2(
                float_scratch_.data(), float_scratch_.size(),
                landmark_session_.input_width, landmark_session_.input_height,
                target_rois[k], frame.width, frame.height, face);

            bool has_conf = false;
            float best_prob = 0.0f;
            // Official MediaPipe FaceLandmarker V2 3-output TFLite:
            // Prefer explicit "face_flag" / "Identity_1" tensor name, then slot [1] when [0] is landmarks.
            int32_t preferred_conf_idx = -1;
            if (api.TensorName) {
                for (int32_t oi = 0; oi < out_cnt; ++oi) {
                    if (oi == best_lm_idx) continue;
                    const TfLiteTensor* ot = api.GetOutputTensor(landmark_session_.interpreter, oi);
                    const char* tname = ot ? api.TensorName(ot) : nullptr;
                    if (tname && (std::strcmp(tname, "face_flag") == 0 ||
                                  std::strcmp(tname, "Identity_1") == 0)) {
                        preferred_conf_idx = oi;
                        break;
                    }
                }
            }
            if (preferred_conf_idx < 0 && out_cnt >= 3 && best_lm_idx == 0) {
                const TfLiteTensor* t1 = api.GetOutputTensor(landmark_session_.interpreter, 1);
                const size_t cb1 = t1 ? api.TensorByteSize(t1) : 0;
                if (t1 && api.TensorType(t1) == kTfLiteFloat32 &&
                    cb1 >= sizeof(float) && cb1 <= 4u * sizeof(float)) {
                    preferred_conf_idx = 1;
                }
            }
            for (int32_t oi = 0; oi < out_cnt; ++oi) {
                if (oi == best_lm_idx) continue;
                if (preferred_conf_idx >= 0 && oi != preferred_conf_idx) continue;
                const TfLiteTensor* conf_t = api.GetOutputTensor(landmark_session_.interpreter, oi);
                if (!conf_t || api.TensorType(conf_t) != kTfLiteFloat32) continue;
                const size_t cb = api.TensorByteSize(conf_t);
                if (cb >= sizeof(float) && cb <= 4u * sizeof(float)) {
                    float conf_buf[4]{};
                    if (api.TensorCopyToBuffer(conf_t, conf_buf, cb) == kTfLiteOk) {
                        const float raw_conf = conf_buf[0];
                        const float prob =
                            (raw_conf >= 0.0f && raw_conf <= 1.0f)
                                ? raw_conf
                                : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                        best_prob = prob;
                        has_conf = true;
                        if (preferred_conf_idx >= 0) break;
                    }
                }
            }
            if (has_conf) {
                face.confidence = best_prob;
                face.detected =
                    face.detected && (best_prob >= options_.confidence_redetect_threshold);
            }

            face.face_id = static_cast<uint64_t>(k + 1u);
            if (face.detected && !face.points.empty() && valid_count < 2u) {
                out_result.faces[valid_count] = std::move(face);
                next_rois[valid_count] = out_result.faces[valid_count].tracking_roi;
                next_confs[valid_count] = out_result.faces[valid_count].confidence;
                ++valid_count;
            }
        }

        if (any_lm_ran) {
            out_result.face_count = valid_count;
            out_result.SyncPrimaryFromFaces();
            if (valid_count == 0) {
                out_result.tracking_roi = target_rois[0].ToAxisAlignedRect();
            }
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep =
                landmark_session_.using_qnn || landmark_session_.using_gpu ||
                landmark_session_.using_nnapi;
            out_result.used_fallback_heuristic = false;
            tracker_.UpdateMultiFace(frame.frame_index, run_full, next_rois, next_confs, valid_count);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
        SyncFallbackFaceSlots(frame, out_result);
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override {
        if (__builtin_available(android 26, *)) {
            return frame_kind == LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
        }
        return false;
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
            native_frame.frame_kind != LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER ||
            native_frame.native_handle == 0) {
            return false;
        }
        if (__builtin_available(android 26, *)) {
            auto* ahb = reinterpret_cast<AHardwareBuffer*>(native_frame.native_handle);
            AHardwareBuffer_Desc desc{};
            AHardwareBuffer_describe(ahb, &desc);
            constexpr uint64_t kCpuReadUsageMask =
                AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
            if (desc.format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM ||
                desc.width == 0 || desc.height == 0 ||
                desc.layers != 1 || desc.stride < desc.width ||
                (desc.usage & kCpuReadUsageMask) == 0) {
                return false;
            }
            if (native_frame.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD) {
                if (native_frame.ready_sync.fd < 0 ||
                    !WaitSyncFenceReadOnly(native_frame.ready_sync.fd, 50)) {
                    return false;
                }
            } else if (native_frame.ready_sync.sync_kind != LK_NATIVE_SYNC_NONE) {
                return false;
            }
            const uint64_t lock_usage =
                (desc.usage & AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN) != 0
                    ? AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN
                    : AHARDWAREBUFFER_USAGE_CPU_READ_RARELY;
            void* mapped = nullptr;
            if (AHardwareBuffer_lock(ahb, lock_usage, -1, nullptr, &mapped) != 0 || !mapped) {
                return false;
            }
            InferenceFrameView view{};
            view.data[0] = static_cast<const uint8_t*>(mapped);
            view.stride_bytes[0] = desc.stride * 4u;
            view.width = desc.width;
            view.height = desc.height;
            view.format = InferencePixelFormat::Rgba32;
            view.timestamp_us = native_frame.timestamp_us;
            view.frame_index = ++native_frame_counter_;
            const bool ok = fn(view);
            AHardwareBuffer_unlock(ahb, nullptr);
            return ok;
        }
        return false;
    }
    void ShutdownLocked() noexcept {
        const auto& api = LiteRtSharedRuntime::Instance().api;
        seg_session_.Reset(api);
        det_session_.Reset(api);
        landmark_session_.Reset(api);
        runtime_loaded_ = false;
        seg_zero_to_one_ = true;
        seg_bottom_replicate_pad_ = 0u;
        tracker_.Reset();
        std::vector<float>{}.swap(float_scratch_);
        std::vector<float>{}.swap(aux_float_scratch_);
        std::vector<uint8_t>{}.swap(u8_scratch_);
        seg_post_scratch_.Release();
    }

    mutable std::mutex mutex_;
    InferenceSessionOptions options_;
    uint64_t native_frame_counter_ = 0;
    FaceRoiTracker tracker_;
    bool runtime_loaded_ = false;
    std::string runtime_version_;
    LiteRtSessionWrapper seg_session_;
    bool seg_zero_to_one_ = true;
    uint32_t seg_bottom_replicate_pad_ = 0u;
    LiteRtSessionWrapper det_session_;
    LiteRtSessionWrapper landmark_session_;
    std::vector<float> float_scratch_;
    std::vector<float> aux_float_scratch_;
    std::vector<uint8_t> u8_scratch_;
    detail::SegmentationPostProcessScratch seg_post_scratch_;
};

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<AndroidInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // __ANDROID__
