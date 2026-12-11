// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/inference_backend.h"

#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))

#include <chrono>
#include <filesystem>
#include <mutex>
#include <optional>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define COHAVORA_ORT_CALL __stdcall
#else
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
#define COHAVORA_ORT_CALL
#endif

namespace cohavora::plugin {
namespace {

// Self-contained ONNX Runtime C ABI (slots 1..101, binary-compatible from ORT_API_VERSION 1+).
// Avoids static import libraries and CRT mismatches on /MT builds.
struct OrtEnv;
struct OrtStatus;
struct OrtMemoryInfo;
struct OrtIoBinding;
struct OrtSession;
struct OrtValue;
struct OrtRunOptions;
struct OrtTypeInfo;
struct OrtTensorTypeAndShapeInfo;
struct OrtMapTypeInfo;
struct OrtSequenceTypeInfo;
struct OrtSessionOptions;
struct OrtCustomOpDomain;
struct OrtCustomOp;
struct OrtModelMetadata;
struct OrtKernelInfo;
struct OrtKernelContext;

enum OrtLoggingLevel : int32_t {
    ORT_LOGGING_LEVEL_VERBOSE = 0,
    ORT_LOGGING_LEVEL_INFO = 1,
    ORT_LOGGING_LEVEL_WARNING = 2,
    ORT_LOGGING_LEVEL_ERROR = 3,
    ORT_LOGGING_LEVEL_FATAL = 4,
};

enum OrtErrorCode : int32_t {
    ORT_OK = 0,
};

enum ONNXTensorElementDataType : int32_t {
    ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED = 0,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT = 1,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8 = 2,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_INT8 = 3,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT16 = 4,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_INT16 = 5,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32 = 6,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64 = 7,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_STRING = 8,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL = 9,
    ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16 = 10,
};

enum ONNXType : int32_t {
    ONNX_TYPE_UNKNOWN = 0,
    ONNX_TYPE_TENSOR = 1,
};

enum GraphOptimizationLevel : int32_t {
    ORT_DISABLE_ALL = 0,
    ORT_ENABLE_BASIC = 1,
    ORT_ENABLE_EXTENDED = 2,
    ORT_ENABLE_ALL = 99,
};

enum ExecutionMode : int32_t {
    ORT_SEQUENTIAL = 0,
    ORT_PARALLEL = 1,
};

enum OrtAllocatorType : int32_t {
    OrtInvalidAllocator = -1,
    OrtDeviceAllocator = 0,
    OrtArenaAllocator = 1,
};

enum OrtMemType : int32_t {
    OrtMemTypeCPUInput = -2,
    OrtMemTypeCPUOutput = -1,
    OrtMemTypeCPU = OrtMemTypeCPUOutput,
    OrtMemTypeDefault = 0,
};

struct OrtAllocator {
    uint32_t version;
    void*(COHAVORA_ORT_CALL* Alloc)(OrtAllocator* this_, size_t size);
    void(COHAVORA_ORT_CALL* Free)(OrtAllocator* this_, void* p);
    const OrtMemoryInfo*(COHAVORA_ORT_CALL* Info)(const OrtAllocator* this_);
};

using OrtLoggingFunction = void(COHAVORA_ORT_CALL*)(void* param,
                                                    OrtLoggingLevel severity,
                                                    const char* category,
                                                    const char* logid,
                                                    const char* code_location,
                                                    const char* message);

#if defined(_WIN32)
using OrtPathChar = wchar_t;
#else
using OrtPathChar = char;
#endif

struct OrtApi {
    OrtStatus*(COHAVORA_ORT_CALL* CreateStatus)(OrtErrorCode code, const char* msg);
    OrtErrorCode(COHAVORA_ORT_CALL* GetErrorCode)(const OrtStatus* status);
    const char*(COHAVORA_ORT_CALL* GetErrorMessage)(const OrtStatus* status);

    OrtStatus*(COHAVORA_ORT_CALL* CreateEnv)(OrtLoggingLevel log_severity_level,
                                             const char* logid,
                                             OrtEnv** out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateEnvWithCustomLogger)(OrtLoggingFunction logging_function,
                                                             void* logger_param,
                                                             OrtLoggingLevel log_severity_level,
                                                             const char* logid,
                                                             OrtEnv** out);
    OrtStatus*(COHAVORA_ORT_CALL* EnableTelemetryEvents)(const OrtEnv* env);
    OrtStatus*(COHAVORA_ORT_CALL* DisableTelemetryEvents)(const OrtEnv* env);

    OrtStatus*(COHAVORA_ORT_CALL* CreateSession)(const OrtEnv* env,
                                                 const OrtPathChar* model_path,
                                                 const OrtSessionOptions* options,
                                                 OrtSession** out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateSessionFromArray)(const OrtEnv* env,
                                                          const void* model_data,
                                                          size_t model_data_length,
                                                          const OrtSessionOptions* options,
                                                          OrtSession** out);
    OrtStatus*(COHAVORA_ORT_CALL* Run)(OrtSession* session,
                                       const OrtRunOptions* run_options,
                                       const char* const* input_names,
                                       const OrtValue* const* inputs,
                                       size_t input_len,
                                       const char* const* output_names,
                                       size_t output_names_len,
                                       OrtValue** outputs);

    OrtStatus*(COHAVORA_ORT_CALL* CreateSessionOptions)(OrtSessionOptions** options);
    OrtStatus*(COHAVORA_ORT_CALL* SetOptimizedModelFilePath)(OrtSessionOptions* options,
                                                             const OrtPathChar* optimized_model_filepath);
    OrtStatus*(COHAVORA_ORT_CALL* CloneSessionOptions)(const OrtSessionOptions* in_options,
                                                       OrtSessionOptions** out_options);
    OrtStatus*(COHAVORA_ORT_CALL* SetSessionExecutionMode)(OrtSessionOptions* options,
                                                           ExecutionMode execution_mode);
    OrtStatus*(COHAVORA_ORT_CALL* EnableProfiling)(OrtSessionOptions* options,
                                                   const OrtPathChar* profile_file_prefix);
    OrtStatus*(COHAVORA_ORT_CALL* DisableProfiling)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* EnableMemPattern)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* DisableMemPattern)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* EnableCpuMemArena)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* DisableCpuMemArena)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* SetSessionLogId)(OrtSessionOptions* options, const char* logid);
    OrtStatus*(COHAVORA_ORT_CALL* SetSessionLogVerbosityLevel)(OrtSessionOptions* options,
                                                               int session_log_verbosity_level);
    OrtStatus*(COHAVORA_ORT_CALL* SetSessionLogSeverityLevel)(OrtSessionOptions* options,
                                                            int session_log_severity_level);
    OrtStatus*(COHAVORA_ORT_CALL* SetSessionGraphOptimizationLevel)(OrtSessionOptions* options,
                                                                    GraphOptimizationLevel level);
    OrtStatus*(COHAVORA_ORT_CALL* SetIntraOpNumThreads)(OrtSessionOptions* options,
                                                        int intra_op_num_threads);
    OrtStatus*(COHAVORA_ORT_CALL* SetInterOpNumThreads)(OrtSessionOptions* options,
                                                        int inter_op_num_threads);

    OrtStatus*(COHAVORA_ORT_CALL* CreateCustomOpDomain)(const char* domain,
                                                        OrtCustomOpDomain** out);
    OrtStatus*(COHAVORA_ORT_CALL* CustomOpDomain_Add)(OrtCustomOpDomain* custom_op_domain,
                                                      const OrtCustomOp* op);
    OrtStatus*(COHAVORA_ORT_CALL* AddCustomOpDomain)(OrtSessionOptions* options,
                                                     OrtCustomOpDomain* custom_op_domain);
    OrtStatus*(COHAVORA_ORT_CALL* RegisterCustomOpsLibrary)(OrtSessionOptions* options,
                                                            const char* library_path,
                                                            void** library_handle);

    OrtStatus*(COHAVORA_ORT_CALL* SessionGetInputCount)(const OrtSession* session, size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOutputCount)(const OrtSession* session, size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOverridableInitializerCount)(const OrtSession* session,
                                                                         size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetInputTypeInfo)(const OrtSession* session,
                                                           size_t index,
                                                           OrtTypeInfo** type_info);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOutputTypeInfo)(const OrtSession* session,
                                                            size_t index,
                                                            OrtTypeInfo** type_info);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOverridableInitializerTypeInfo)(const OrtSession* session,
                                                                            size_t index,
                                                                            OrtTypeInfo** type_info);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetInputName)(const OrtSession* session,
                                                       size_t index,
                                                       OrtAllocator* allocator,
                                                       char** value);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOutputName)(const OrtSession* session,
                                                        size_t index,
                                                        OrtAllocator* allocator,
                                                        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetOverridableInitializerName)(const OrtSession* session,
                                                                        size_t index,
                                                                        OrtAllocator* allocator,
                                                                        char** value);

    OrtStatus*(COHAVORA_ORT_CALL* CreateRunOptions)(OrtRunOptions** out);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsSetRunLogVerbosityLevel)(OrtRunOptions* options,
                                                                      int log_verbosity_level);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsSetRunLogSeverityLevel)(OrtRunOptions* options,
                                                                    int log_severity_level);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsSetRunTag)(OrtRunOptions* options, const char* run_tag);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsGetRunLogVerbosityLevel)(const OrtRunOptions* options,
                                                                      int* log_verbosity_level);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsGetRunLogSeverityLevel)(const OrtRunOptions* options,
                                                                    int* log_severity_level);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsGetRunTag)(const OrtRunOptions* options,
                                                      const char** run_tag);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsSetTerminate)(OrtRunOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* RunOptionsUnsetTerminate)(OrtRunOptions* options);

    OrtStatus*(COHAVORA_ORT_CALL* CreateTensorAsOrtValue)(OrtAllocator* allocator,
                                                          const int64_t* shape,
                                                          size_t shape_len,
                                                          ONNXTensorElementDataType type,
                                                          OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateTensorWithDataAsOrtValue)(const OrtMemoryInfo* info,
                                                                  void* p_data,
                                                                  size_t p_data_len,
                                                                  const int64_t* shape,
                                                                  size_t shape_len,
                                                                  ONNXTensorElementDataType type,
                                                                  OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* IsTensor)(const OrtValue* value, int* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetTensorMutableData)(OrtValue* value, void** out);
    OrtStatus*(COHAVORA_ORT_CALL* FillStringTensor)(OrtValue* value,
                                                    const char* const* s,
                                                    size_t s_len);
    OrtStatus*(COHAVORA_ORT_CALL* GetStringTensorDataLength)(const OrtValue* value, size_t* len);
    OrtStatus*(COHAVORA_ORT_CALL* GetStringTensorContent)(const OrtValue* value,
                                                          void* s,
                                                          size_t s_len,
                                                          size_t* offsets,
                                                          size_t offsets_len);

    OrtStatus*(COHAVORA_ORT_CALL* CastTypeInfoToTensorInfo)(const OrtTypeInfo* type_info,
                                                            const OrtTensorTypeAndShapeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetOnnxTypeFromTypeInfo)(const OrtTypeInfo* type_info,
                                                           ONNXType* out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateTensorTypeAndShapeInfo)(OrtTensorTypeAndShapeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* SetTensorElementType)(OrtTensorTypeAndShapeInfo* info,
                                                        ONNXTensorElementDataType type);
    OrtStatus*(COHAVORA_ORT_CALL* SetDimensions)(OrtTensorTypeAndShapeInfo* info,
                                                 const int64_t* dim_values,
                                                 size_t dim_count);
    OrtStatus*(COHAVORA_ORT_CALL* GetTensorElementType)(const OrtTensorTypeAndShapeInfo* info,
                                                        ONNXTensorElementDataType* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetDimensionsCount)(const OrtTensorTypeAndShapeInfo* info,
                                                      size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetDimensions)(const OrtTensorTypeAndShapeInfo* info,
                                                 int64_t* dim_values,
                                                 size_t dim_values_length);
    OrtStatus*(COHAVORA_ORT_CALL* GetSymbolicDimensions)(const OrtTensorTypeAndShapeInfo* info,
                                                         const char* dim_params[],
                                                         size_t dim_params_length);
    OrtStatus*(COHAVORA_ORT_CALL* GetTensorShapeElementCount)(const OrtTensorTypeAndShapeInfo* info,
                                                              size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetTensorTypeAndShape)(const OrtValue* value,
                                                         OrtTensorTypeAndShapeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetTypeInfo)(const OrtValue* value, OrtTypeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetValueType)(const OrtValue* value, ONNXType* out);

    OrtStatus*(COHAVORA_ORT_CALL* CreateMemoryInfo)(const char* name,
                                                    OrtAllocatorType type,
                                                    int id,
                                                    OrtMemType mem_type,
                                                    OrtMemoryInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateCpuMemoryInfo)(OrtAllocatorType type,
                                                       OrtMemType mem_type,
                                                       OrtMemoryInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* CompareMemoryInfo)(const OrtMemoryInfo* info1,
                                                     const OrtMemoryInfo* info2,
                                                     int* out);
    OrtStatus*(COHAVORA_ORT_CALL* MemoryInfoGetName)(const OrtMemoryInfo* ptr, const char** out);
    OrtStatus*(COHAVORA_ORT_CALL* MemoryInfoGetId)(const OrtMemoryInfo* ptr, int* out);
    OrtStatus*(COHAVORA_ORT_CALL* MemoryInfoGetMemType)(const OrtMemoryInfo* ptr,
                                                        OrtMemType* out);
    OrtStatus*(COHAVORA_ORT_CALL* MemoryInfoGetType)(const OrtMemoryInfo* ptr,
                                                     OrtAllocatorType* out);

    OrtStatus*(COHAVORA_ORT_CALL* AllocatorAlloc)(OrtAllocator* ort_allocator,
                                                  size_t size,
                                                  void** out);
    OrtStatus*(COHAVORA_ORT_CALL* AllocatorFree)(OrtAllocator* ort_allocator, void* p);
    OrtStatus*(COHAVORA_ORT_CALL* AllocatorGetInfo)(const OrtAllocator* ort_allocator,
                                                    const OrtMemoryInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetAllocatorWithDefaultOptions)(OrtAllocator** out);

    OrtStatus*(COHAVORA_ORT_CALL* AddFreeDimensionOverride)(OrtSessionOptions* options,
                                                            const char* dim_denotation,
                                                            int64_t dim_value);

    OrtStatus*(COHAVORA_ORT_CALL* GetValue)(const OrtValue* value,
                                            int index,
                                            OrtAllocator* allocator,
                                            OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetValueCount)(const OrtValue* value, size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateValue)(const OrtValue* const* in,
                                               size_t num_values,
                                               ONNXType value_type,
                                               OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* CreateOpaqueValue)(const char* domain_name,
                                                     const char* type_name,
                                                     const void* data_container,
                                                     size_t data_container_size,
                                                     OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetOpaqueValue)(const char* domain_name,
                                                  const char* type_name,
                                                  const OrtValue* in,
                                                  void* data_container,
                                                  size_t data_container_size);

    OrtStatus*(COHAVORA_ORT_CALL* KernelInfoGetAttribute_float)(const OrtKernelInfo* info,
                                                                const char* name,
                                                                float* out);
    OrtStatus*(COHAVORA_ORT_CALL* KernelInfoGetAttribute_int64)(const OrtKernelInfo* info,
                                                                const char* name,
                                                                int64_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* KernelInfoGetAttribute_string)(const OrtKernelInfo* info,
                                                                 const char* name,
                                                                 char* out,
                                                                 size_t* size);
    OrtStatus*(COHAVORA_ORT_CALL* KernelContext_GetInputCount)(const OrtKernelContext* context,
                                                               size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* KernelContext_GetOutputCount)(const OrtKernelContext* context,
                                                                size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* KernelContext_GetInput)(const OrtKernelContext* context,
                                                          size_t index,
                                                          const OrtValue** out);
    OrtStatus*(COHAVORA_ORT_CALL* KernelContext_GetOutput)(OrtKernelContext* context,
                                                           size_t index,
                                                           const int64_t* dim_values,
                                                           size_t dim_count,
                                                           OrtValue** out);

    void(COHAVORA_ORT_CALL* ReleaseEnv)(OrtEnv* input);
    void(COHAVORA_ORT_CALL* ReleaseStatus)(OrtStatus* input);
    void(COHAVORA_ORT_CALL* ReleaseMemoryInfo)(OrtMemoryInfo* input);
    void(COHAVORA_ORT_CALL* ReleaseSession)(OrtSession* input);
    void(COHAVORA_ORT_CALL* ReleaseValue)(OrtValue* input);
    void(COHAVORA_ORT_CALL* ReleaseRunOptions)(OrtRunOptions* input);
    void(COHAVORA_ORT_CALL* ReleaseTypeInfo)(OrtTypeInfo* input);
    void(COHAVORA_ORT_CALL* ReleaseTensorTypeAndShapeInfo)(OrtTensorTypeAndShapeInfo* input);
    void(COHAVORA_ORT_CALL* ReleaseSessionOptions)(OrtSessionOptions* input);
};

struct OrtApiBase {
    const OrtApi*(COHAVORA_ORT_CALL* GetApi)(uint32_t version);
    const char*(COHAVORA_ORT_CALL* GetVersionString)();
};

using OrtGetApiBaseFn = const OrtApiBase*(COHAVORA_ORT_CALL*)();
using OrtAppendDmlEpFn = OrtStatus*(COHAVORA_ORT_CALL*)(OrtSessionOptions* options, int device_id);

uint64_t NowMicros() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

std::filesystem::path ExecutableDir() {
#if defined(_WIN32)
    std::wstring buf(32768, L'\0');
    const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0 || len >= buf.size()) {
        return {};
    }
    buf.resize(len);
    return std::filesystem::path(buf).parent_path();
#else
    std::string buf(4096, '\0');
    const ssize_t len = ::readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len <= 0) {
        return {};
    }
    buf.resize(static_cast<size_t>(len));
    return std::filesystem::path(buf).parent_path();
#endif
}

#if defined(_WIN32)
bool VerifyLoadedModuleMatchesPath(HMODULE mod, const std::filesystem::path& expected) {
    std::wstring actual(32768, L'\0');
    const DWORD len = GetModuleFileNameW(mod, actual.data(), static_cast<DWORD>(actual.size()));
    if (len == 0 || len >= actual.size()) {
        return false;
    }
    actual.resize(len);
    std::error_code ec;
    return std::filesystem::equivalent(std::filesystem::path(actual), expected, ec) && !ec;
}
#endif

// Keeps the loaded ORT dynamic library and process-wide OrtEnv alive safely.
struct OrtSharedRuntime {
    std::mutex mutex;
    bool attempted = false;
    bool loaded = false;
#if defined(_WIN32)
    HMODULE module = nullptr;
#else
    void* module = nullptr;
#endif
    const OrtApiBase* api_base = nullptr;
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    OrtAppendDmlEpFn append_dml_ep = nullptr;
    std::string version_string;

    static OrtSharedRuntime& Instance() {
        static OrtSharedRuntime inst;
        return inst;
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
#if defined(_WIN32)
                candidates.push_back(dir / L"onnxruntime.dll");
#else
                candidates.push_back(dir / "libonnxruntime.so");
#endif
            }
        }
        const auto exe_dir = ExecutableDir();
        if (!exe_dir.empty()) {
#if defined(_WIN32)
            candidates.push_back(exe_dir / L"onnxruntime" / L"onnxruntime.dll");
            candidates.push_back(exe_dir / L"plugins" / L"onnxruntime" / L"onnxruntime.dll");
            candidates.push_back(exe_dir / L"onnxruntime.dll");
#else
            candidates.push_back(exe_dir / "onnxruntime" / "libonnxruntime.so");
            candidates.push_back(exe_dir / "plugins" / "onnxruntime" / "libonnxruntime.so");
            candidates.push_back(exe_dir / "libonnxruntime.so");
#endif
        }

#if defined(_WIN32)
        constexpr DWORD kLoadFlags =
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
        for (const auto& candidate : candidates) {
            std::error_code ec;
            if (!candidate.is_absolute() || !std::filesystem::is_regular_file(candidate, ec) || ec) {
                continue;
            }
            HMODULE mod = LoadLibraryExW(candidate.c_str(), nullptr, kLoadFlags);
            if (!mod) {
                continue;
            }
            if (!VerifyLoadedModuleMatchesPath(mod, candidate)) {
                FreeLibrary(mod);
                continue;
            }
            module = mod;
            break;
        }
        if (!module) {
            return false;
        }
        auto get_api_base =
            reinterpret_cast<OrtGetApiBaseFn>(GetProcAddress(module, "OrtGetApiBase"));
        append_dml_ep = reinterpret_cast<OrtAppendDmlEpFn>(
            GetProcAddress(module, "OrtSessionOptionsAppendExecutionProvider_DML"));
#else
        for (const auto& candidate : candidates) {
            struct stat st{};
            if (!candidate.is_absolute() || ::stat(candidate.c_str(), &st) != 0 ||
                !S_ISREG(st.st_mode)) {
                continue;
            }
            void* mod = ::dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (mod) {
                module = mod;
                break;
            }
        }
        if (!module) {
            // Allow system-installed libonnxruntime.so on Linux (e.g., /usr/lib).
            module = ::dlopen("libonnxruntime.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (!module) {
            return false;
        }
        auto get_api_base =
            reinterpret_cast<OrtGetApiBaseFn>(::dlsym(module, "OrtGetApiBase"));
#endif

        if (!get_api_base) {
            UnloadModuleLocked();
            return false;
        }
        api_base = get_api_base();
        if (!api_base || !api_base->GetApi || !api_base->GetVersionString) {
            UnloadModuleLocked();
            return false;
        }
        const char* ver = api_base->GetVersionString();
        version_string = ver ? ver : "";

        // Probe highest compatible C API version down to 1 (slots 1..101 are stable across 1+).
        constexpr uint32_t kVersions[] = {16, 14, 12, 10, 8, 4, 1};
        for (uint32_t v : kVersions) {
            api = api_base->GetApi(v);
            if (api) {
                break;
            }
        }
        if (!api || !api->CreateEnv || !api->CreateSessionFromArray || !api->Run ||
            !api->CreateSessionOptions || !api->CreateCpuMemoryInfo ||
            !api->GetAllocatorWithDefaultOptions) {
            UnloadModuleLocked();
            return false;
        }

        OrtStatus* st = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "CohavoraInfer", &env);
        if (st) {
            api->ReleaseStatus(st);
            UnloadModuleLocked();
            return false;
        }
        if (api->DisableTelemetryEvents) {
            if (OrtStatus* tst = api->DisableTelemetryEvents(env)) {
                api->ReleaseStatus(tst);
            }
        }
        loaded = true;
        return true;
    }

    void UnloadModuleLocked() {
        if (api && env && api->ReleaseEnv) {
            api->ReleaseEnv(env);
        }
        env = nullptr;
        api = nullptr;
        api_base = nullptr;
        append_dml_ep = nullptr;
        if (module) {
#if defined(_WIN32)
            FreeLibrary(module);
#else
            ::dlclose(module);
#endif
            module = nullptr;
        }
    }
};

struct OrtSessionWrapper {
    OrtSession* session = nullptr;
    std::string input_name;
    std::vector<std::string> output_names;
    std::vector<int64_t> input_dims;
    ONNXTensorElementDataType input_type = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
    detail::TensorLayout input_layout = detail::TensorLayout::NCHW;
    uint32_t input_width = 0;
    uint32_t input_height = 0;
    bool using_dml = false;

    void Reset(const OrtApi* api) noexcept {
        if (api && session && api->ReleaseSession) {
            api->ReleaseSession(session);
        }
        session = nullptr;
        input_name.clear();
        output_names.clear();
        input_dims.clear();
        input_width = 0;
        input_height = 0;
        using_dml = false;
    }
};

bool ConsumeStatus(const OrtApi* api, OrtStatus* status, std::string* error_out) {
    if (!status) {
        return true;
    }
    if (error_out && api && api->GetErrorMessage) {
        const char* msg = api->GetErrorMessage(status);
        *error_out = msg ? msg : "ONNX Runtime error";
    }
    if (api && api->ReleaseStatus) {
        api->ReleaseStatus(status);
    }
    return false;
}

bool CreateWrappedSession(OrtSharedRuntime& rt,
                          const ModelBlobView& blob,
                          const InferenceSessionOptions& opts,
                          uint32_t fallback_w,
                          uint32_t fallback_h,
                          OrtSessionWrapper& out_wrap,
                          std::string* error_out) {
    out_wrap.Reset(rt.api);
    if (!blob.IsValid()) {
        return false;
    }

    const OrtApi* api = rt.api;
    auto build_with_ep = [&](bool try_dml, OrtSession** out_session) -> bool {
        OrtSessionOptions* so = nullptr;
        if (!ConsumeStatus(api, api->CreateSessionOptions(&so), error_out)) {
            return false;
        }
        const int threads = static_cast<int>(std::clamp<uint32_t>(opts.max_threads, 1, 8));
        ConsumeStatus(api, api->SetIntraOpNumThreads(so, threads), nullptr);
        ConsumeStatus(api, api->SetInterOpNumThreads(so, 1), nullptr);
        ConsumeStatus(api, api->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL), nullptr);

        bool dml_added = false;
        if (try_dml && rt.append_dml_ep) {
            // DirectML requires sequential execution and disabled mem pattern.
            ConsumeStatus(api, api->SetSessionExecutionMode(so, ORT_SEQUENTIAL), nullptr);
            ConsumeStatus(api, api->DisableMemPattern(so), nullptr);
            if (ConsumeStatus(api, rt.append_dml_ep(so, 0), nullptr)) {
                dml_added = true;
            }
        }
        if (!dml_added) {
            ConsumeStatus(api, api->EnableMemPattern(so), nullptr);
            ConsumeStatus(api, api->EnableCpuMemArena(so), nullptr);
        }

        const bool ok = ConsumeStatus(
            api, api->CreateSessionFromArray(rt.env, blob.data, blob.size, so, out_session),
            error_out);
        api->ReleaseSessionOptions(so);
        if (!ok && *out_session) {
            api->ReleaseSession(*out_session);
            *out_session = nullptr;
        }
        return ok && *out_session != nullptr;
    };

    const bool want_dml =
        (opts.device_preference != InferenceDevicePreference::CpuOnly) && (rt.append_dml_ep != nullptr);
    if (want_dml && build_with_ep(true, &out_wrap.session)) {
        out_wrap.using_dml = true;
    } else if (!build_with_ep(false, &out_wrap.session)) {
        return false;
    }

    OrtAllocator* alloc = nullptr;
    if (!ConsumeStatus(api, api->GetAllocatorWithDefaultOptions(&alloc), error_out) || !alloc) {
        out_wrap.Reset(api);
        return false;
    }

    size_t in_count = 0;
    size_t out_count = 0;
    if (!ConsumeStatus(api, api->SessionGetInputCount(out_wrap.session, &in_count), error_out) ||
        !ConsumeStatus(api, api->SessionGetOutputCount(out_wrap.session, &out_count), error_out) ||
        in_count == 0 || out_count == 0) {
        out_wrap.Reset(api);
        return false;
    }

    char* raw_in_name = nullptr;
    if (!ConsumeStatus(api, api->SessionGetInputName(out_wrap.session, 0, alloc, &raw_in_name),
                       error_out) ||
        !raw_in_name) {
        out_wrap.Reset(api);
        return false;
    }
    out_wrap.input_name = raw_in_name;
    alloc->Free(alloc, raw_in_name);

    out_wrap.output_names.reserve(out_count);
    for (size_t i = 0; i < out_count; ++i) {
        char* raw_out = nullptr;
        if (ConsumeStatus(api, api->SessionGetOutputName(out_wrap.session, i, alloc, &raw_out),
                          error_out) &&
            raw_out) {
            out_wrap.output_names.emplace_back(raw_out);
            alloc->Free(alloc, raw_out);
        }
    }
    if (out_wrap.output_names.empty()) {
        out_wrap.Reset(api);
        return false;
    }

    OrtTypeInfo* type_info = nullptr;
    if (ConsumeStatus(api, api->SessionGetInputTypeInfo(out_wrap.session, 0, &type_info), nullptr) &&
        type_info) {
        const OrtTensorTypeAndShapeInfo* tensor_info = nullptr;
        if (ConsumeStatus(api, api->CastTypeInfoToTensorInfo(type_info, &tensor_info), nullptr) &&
            tensor_info) {
            ConsumeStatus(api, api->GetTensorElementType(tensor_info, &out_wrap.input_type), nullptr);
            size_t dim_count = 0;
            if (ConsumeStatus(api, api->GetDimensionsCount(tensor_info, &dim_count), nullptr) &&
                dim_count > 0) {
                out_wrap.input_dims.resize(dim_count);
                ConsumeStatus(api,
                              api->GetDimensions(tensor_info, out_wrap.input_dims.data(), dim_count),
                              nullptr);
            }
        }
        api->ReleaseTypeInfo(type_info);
    }

    if (out_wrap.input_dims.size() == 4) {
        if (out_wrap.input_dims[0] <= 0) {
            out_wrap.input_dims[0] = 1;
        }
        if (out_wrap.input_dims[3] == 3) {
            out_wrap.input_layout = detail::TensorLayout::NHWC;
            out_wrap.input_height = out_wrap.input_dims[1] > 0
                                        ? static_cast<uint32_t>(out_wrap.input_dims[1])
                                        : fallback_h;
            out_wrap.input_width = out_wrap.input_dims[2] > 0
                                       ? static_cast<uint32_t>(out_wrap.input_dims[2])
                                       : fallback_w;
            out_wrap.input_dims[1] = out_wrap.input_height;
            out_wrap.input_dims[2] = out_wrap.input_width;
        } else {
            out_wrap.input_layout = detail::TensorLayout::NCHW;
            if (out_wrap.input_dims[1] <= 0) {
                out_wrap.input_dims[1] = 3;
            }
            out_wrap.input_height = out_wrap.input_dims[2] > 0
                                        ? static_cast<uint32_t>(out_wrap.input_dims[2])
                                        : fallback_h;
            out_wrap.input_width = out_wrap.input_dims[3] > 0
                                       ? static_cast<uint32_t>(out_wrap.input_dims[3])
                                       : fallback_w;
            out_wrap.input_dims[2] = out_wrap.input_height;
            out_wrap.input_dims[3] = out_wrap.input_width;
        }
    } else {
        out_wrap.input_layout = detail::TensorLayout::NCHW;
        out_wrap.input_width = fallback_w;
        out_wrap.input_height = fallback_h;
        out_wrap.input_dims = {1, 3, fallback_h, fallback_w};
    }

    return true;
}

} // namespace

class OrtInferenceBackend final : public IInferenceBackend {
public:
    ~OrtInferenceBackend() override { Shutdown(); }

    InferenceBackendInfo Info() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceBackendInfo info;
        info.backend_kind = runtime_loaded_ ? InferenceBackendKind::Ort
                                            : InferenceBackendKind::Fallback;
        if (!runtime_loaded_) {
            info.backend_name = "ort-fallback-cpu";
        } else if (seg_session_.using_dml || landmark_session_.using_dml ||
                   det_session_.using_dml) {
            info.backend_name = "ort-directml";
            info.hardware_accelerated = true;
        } else {
            info.backend_name = "ort-cpu-avx2";
        }
        info.runtime_version = runtime_version_;
        info.runtime_library_loaded = runtime_loaded_;
        info.segmentation_model_ready = (seg_session_.session != nullptr);
        info.face_detector_model_ready = (det_session_.session != nullptr);
        info.face_landmark_model_ready = (landmark_session_.session != nullptr);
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

        auto& rt = OrtSharedRuntime::Instance();
        runtime_loaded_ = rt.EnsureLoaded(options_.runtime_search_dir);
        if (!runtime_loaded_) {
            if (error_out) {
                *error_out = "onnxruntime shared library not found; lightweight CPU fallback active";
            }
            return true;
        }
        runtime_version_ = rt.version_string;

        if (!ConsumeStatus(rt.api,
                           rt.api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault,
                                                       &cpu_mem_info_),
                           error_out)) {
            cpu_mem_info_ = nullptr;
            runtime_loaded_ = false;
            return true;
        }

        if (assets.segmentation_model.IsValid()) {
            CreateWrappedSession(rt, assets.segmentation_model, options_,
                                 options_.seg_input_width, options_.seg_input_height,
                                 seg_session_, error_out);
        }
        if (assets.face_detector_model.IsValid()) {
            CreateWrappedSession(rt, assets.face_detector_model, options_,
                                 options_.face_det_input_size, options_.face_det_input_size,
                                 det_session_, error_out);
        }
        if (assets.face_landmark_model.IsValid()) {
            CreateWrappedSession(rt, assets.face_landmark_model, options_,
                                 options_.landmark_input_size, options_.landmark_input_size,
                                 landmark_session_, error_out);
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

        if (!runtime_loaded_ || !seg_session_.session) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        auto& rt = OrtSharedRuntime::Instance();
        const OrtApi* api = rt.api;
        OrtValue* input_tensor = nullptr;
        const NormalizedRect full_roi{0.0f, 0.0f, 1.0f, 1.0f};

        if (seg_session_.input_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
            detail::CropResizeRgbU8(frame, full_roi, seg_session_.input_width,
                                    seg_session_.input_height, seg_session_.input_layout,
                                    u8_scratch_);
            ConsumeStatus(api,
                          api->CreateTensorWithDataAsOrtValue(
                              cpu_mem_info_, u8_scratch_.data(), u8_scratch_.size(),
                              seg_session_.input_dims.data(), seg_session_.input_dims.size(),
                              ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8, &input_tensor),
                          error_out);
        } else {
            detail::CropResizeNormalizeRgbFloat(frame, full_roi, seg_session_.input_width,
                                                seg_session_.input_height,
                                                seg_session_.input_layout, true, float_scratch_);
            ConsumeStatus(api,
                          api->CreateTensorWithDataAsOrtValue(
                              cpu_mem_info_, float_scratch_.data(),
                              float_scratch_.size() * sizeof(float),
                              seg_session_.input_dims.data(), seg_session_.input_dims.size(),
                              ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input_tensor),
                          error_out);
        }

        if (!input_tensor) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const char* in_names[1] = {seg_session_.input_name.c_str()};
        const char* out_names[1] = {seg_session_.output_names[0].c_str()};
        OrtValue* output_tensor = nullptr;
        const bool ran = ConsumeStatus(
            api,
            api->Run(seg_session_.session, nullptr, in_names, &input_tensor, 1, out_names, 1,
                     &output_tensor),
            error_out);
        api->ReleaseValue(input_tensor);

        if (!ran || !output_tensor) {
            if (output_tensor) {
                api->ReleaseValue(output_tensor);
            }
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        bool parsed = false;
        OrtTensorTypeAndShapeInfo* out_info = nullptr;
        if (ConsumeStatus(api, api->GetTensorTypeAndShape(output_tensor, &out_info), nullptr) &&
            out_info) {
            ONNXTensorElementDataType out_elem = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
            size_t out_dims_count = 0;
            size_t out_elem_count = 0;
            ConsumeStatus(api, api->GetTensorElementType(out_info, &out_elem), nullptr);
            ConsumeStatus(api, api->GetDimensionsCount(out_info, &out_dims_count), nullptr);
            ConsumeStatus(api, api->GetTensorShapeElementCount(out_info, &out_elem_count), nullptr);
            std::vector<int64_t> out_dims(out_dims_count, 0);
            if (out_dims_count > 0) {
                ConsumeStatus(api, api->GetDimensions(out_info, out_dims.data(), out_dims_count),
                              nullptr);
            }
            api->ReleaseTensorTypeAndShapeInfo(out_info);

            void* raw_out = nullptr;
            if (out_elem == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && out_elem_count > 0 &&
                ConsumeStatus(api, api->GetTensorMutableData(output_tensor, &raw_out), nullptr) &&
                raw_out) {
                uint32_t mh = seg_session_.input_height;
                uint32_t mw = seg_session_.input_width;
                uint32_t ch = 1;
                auto layout = detail::TensorLayout::NCHW;
                if (out_dims.size() == 4) {
                    if (out_dims[3] <= 2 && out_dims[1] > 4 && out_dims[2] > 4) {
                        layout = detail::TensorLayout::NHWC;
                        mh = static_cast<uint32_t>(out_dims[1]);
                        mw = static_cast<uint32_t>(out_dims[2]);
                        ch = static_cast<uint32_t>(std::max<int64_t>(1, out_dims[3]));
                    } else {
                        layout = detail::TensorLayout::NCHW;
                        ch = static_cast<uint32_t>(std::max<int64_t>(1, out_dims[1]));
                        mh = static_cast<uint32_t>(std::max<int64_t>(1, out_dims[2]));
                        mw = static_cast<uint32_t>(std::max<int64_t>(1, out_dims[3]));
                    }
                }
                if (size_t{mw} * mh * ch <= out_elem_count) {
                    detail::ConvertMaskOutputToU8(static_cast<const float*>(raw_out), mw, mh, ch,
                                                  layout, out_result);
                    out_result.used_hardware_ep = seg_session_.using_dml;
                    out_result.used_fallback_heuristic = false;
                    parsed = true;
                }
            }
        }
        api->ReleaseValue(output_tensor);

        if (!parsed) {
            detail::RunLightweightFallbackSegmentation(frame, options_.seg_input_width,
                                                       options_.seg_input_height, out_result);
        }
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

        if (!runtime_loaded_ || !landmark_session_.session) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const bool run_full = tracker_.ShouldRunFullFrame(frame.frame_index);
        NormalizedRect roi = tracker_.CurrentRoi(frame.frame_index);
        auto& rt = OrtSharedRuntime::Instance();
        const OrtApi* api = rt.api;

        // If a BlazeFace-style detector model is loaded and full-frame detection is due, run it first.
        if (run_full && det_session_.session) {
            detail::CropResizeNormalizeRgbFloat(frame, NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
                                                det_session_.input_width,
                                                det_session_.input_height,
                                                det_session_.input_layout, false, float_scratch_);
            OrtValue* det_in = nullptr;
            if (ConsumeStatus(api,
                              api->CreateTensorWithDataAsOrtValue(
                                  cpu_mem_info_, float_scratch_.data(),
                                  float_scratch_.size() * sizeof(float),
                                  det_session_.input_dims.data(), det_session_.input_dims.size(),
                                  ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &det_in),
                              nullptr) &&
                det_in) {
                const char* in_names[1] = {det_session_.input_name.c_str()};
                const char* out_names[1] = {det_session_.output_names[0].c_str()};
                OrtValue* det_out = nullptr;
                if (ConsumeStatus(api,
                                  api->Run(det_session_.session, nullptr, in_names, &det_in, 1,
                                           out_names, 1, &det_out),
                                  nullptr) &&
                    det_out) {
                    OrtTensorTypeAndShapeInfo* dinfo = nullptr;
                    size_t elems = 0;
                    void* dptr = nullptr;
                    if (ConsumeStatus(api, api->GetTensorTypeAndShape(det_out, &dinfo), nullptr) &&
                        dinfo) {
                        ConsumeStatus(api, api->GetTensorShapeElementCount(dinfo, &elems), nullptr);
                        api->ReleaseTensorTypeAndShapeInfo(dinfo);
                    }
                    if (elems >= 5 &&
                        ConsumeStatus(api, api->GetTensorMutableData(det_out, &dptr), nullptr) &&
                        dptr) {
                        const float* f = static_cast<const float*>(dptr);
                        NormalizedRect det_box{f[0], f[1], f[2], f[3]};
                        if (det_box.IsValid()) {
                            roi = FaceRoiTracker::ExpandRect(det_box, options_.roi_expand_ratio);
                        }
                    }
                    api->ReleaseValue(det_out);
                }
                api->ReleaseValue(det_in);
            }
        }

        detail::CropResizeNormalizeRgbFloat(frame, roi, landmark_session_.input_width,
                                            landmark_session_.input_height,
                                            landmark_session_.input_layout, true, float_scratch_);
        OrtValue* lm_in = nullptr;
        if (!ConsumeStatus(api,
                           api->CreateTensorWithDataAsOrtValue(
                               cpu_mem_info_, float_scratch_.data(),
                               float_scratch_.size() * sizeof(float),
                               landmark_session_.input_dims.data(),
                               landmark_session_.input_dims.size(),
                               ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &lm_in),
                           error_out) ||
            !lm_in) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        std::vector<const char*> out_names;
        out_names.reserve(landmark_session_.output_names.size());
        for (const auto& s : landmark_session_.output_names) {
            out_names.push_back(s.c_str());
        }
        std::vector<OrtValue*> lm_outs(out_names.size(), nullptr);
        const char* in_names[1] = {landmark_session_.input_name.c_str()};
        const bool ran = ConsumeStatus(
            api,
            api->Run(landmark_session_.session, nullptr, in_names, &lm_in, 1, out_names.data(),
                     out_names.size(), lm_outs.data()),
            error_out);
        api->ReleaseValue(lm_in);

        bool parsed = false;
        if (ran && !lm_outs.empty() && lm_outs[0]) {
            OrtTensorTypeAndShapeInfo* linfo = nullptr;
            size_t elems = 0;
            void* lptr = nullptr;
            if (ConsumeStatus(api, api->GetTensorTypeAndShape(lm_outs[0], &linfo), nullptr) &&
                linfo) {
                ConsumeStatus(api, api->GetTensorShapeElementCount(linfo, &elems), nullptr);
                api->ReleaseTensorTypeAndShapeInfo(linfo);
            }
            if (elems >= 6 &&
                ConsumeStatus(api, api->GetTensorMutableData(lm_outs[0], &lptr), nullptr) &&
                lptr) {
                detail::ParseLandmarkTensor(static_cast<const float*>(lptr), elems, roi,
                                            out_result);
                if (lm_outs.size() > 1 && lm_outs[1]) {
                    void* cptr = nullptr;
                    if (ConsumeStatus(api, api->GetTensorMutableData(lm_outs[1], &cptr), nullptr) &&
                        cptr) {
                        const float raw_conf = *static_cast<const float*>(cptr);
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
                out_result.used_hardware_ep = landmark_session_.using_dml;
                out_result.used_fallback_heuristic = false;
                tracker_.Update(frame.frame_index, run_full, out_result.detected,
                                out_result.confidence, out_result.face_bbox);
                parsed = true;
            }
        }

        for (OrtValue* v : lm_outs) {
            if (v) {
                api->ReleaseValue(v);
            }
        }

        if (!parsed) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
        }
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

private:
    void ShutdownLocked() noexcept {
        auto& rt = OrtSharedRuntime::Instance();
        const OrtApi* api = rt.api;
        seg_session_.Reset(api);
        det_session_.Reset(api);
        landmark_session_.Reset(api);
        if (api && cpu_mem_info_ && api->ReleaseMemoryInfo) {
            api->ReleaseMemoryInfo(cpu_mem_info_);
        }
        cpu_mem_info_ = nullptr;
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
    OrtMemoryInfo* cpu_mem_info_ = nullptr;
    OrtSessionWrapper seg_session_;
    OrtSessionWrapper det_session_;
    OrtSessionWrapper landmark_session_;
    std::vector<float> float_scratch_;
    std::vector<uint8_t> u8_scratch_;
};

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<OrtInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // _WIN32 || (__linux__ && !__ANDROID__ && !__OHOS__)
