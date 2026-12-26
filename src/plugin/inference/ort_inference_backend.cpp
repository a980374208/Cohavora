// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/inference_backend.h"
#include "src/render/api/render_native_frame_contract.h"

#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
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
#include <d3d11_4.h>
#include <wrl/client.h>
#include "src/platform/win/shared_d3d11_device_manager.h"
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
struct OrtThreadingOptions;
struct OrtArenaCfg;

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
    void(COHAVORA_ORT_CALL* ReleaseCustomOpDomain)(OrtCustomOpDomain* input);

    // Slots 103..143 (ORT API v2..v4+, verified against onnxruntime_c_api.h).
    OrtStatus*(COHAVORA_ORT_CALL* GetDenotationFromTypeInfo)(const OrtTypeInfo* type_info,
                                                             const char** const denotation,
                                                             size_t* len);
    OrtStatus*(COHAVORA_ORT_CALL* CastTypeInfoToMapTypeInfo)(const OrtTypeInfo* type_info,
                                                             const OrtMapTypeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* CastTypeInfoToSequenceTypeInfo)(const OrtTypeInfo* type_info,
                                                                  const OrtSequenceTypeInfo** out);
    OrtStatus*(COHAVORA_ORT_CALL* GetMapKeyType)(const OrtMapTypeInfo* map_type_info,
                                                 ONNXTensorElementDataType* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetMapValueType)(const OrtMapTypeInfo* map_type_info,
                                                   OrtTypeInfo** type_info);
    OrtStatus*(COHAVORA_ORT_CALL* GetSequenceElementType)(
        const OrtSequenceTypeInfo* sequence_type_info,
        OrtTypeInfo** type_info);
    void(COHAVORA_ORT_CALL* ReleaseMapTypeInfo)(OrtMapTypeInfo* input);
    void(COHAVORA_ORT_CALL* ReleaseSequenceTypeInfo)(OrtSequenceTypeInfo* input);

    OrtStatus*(COHAVORA_ORT_CALL* SessionEndProfiling)(OrtSession* session,
                                                       OrtAllocator* allocator,
                                                       char** out);
    OrtStatus*(COHAVORA_ORT_CALL* SessionGetModelMetadata)(const OrtSession* session,
                                                           OrtModelMetadata** out);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetProducerName)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetGraphName)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetDomain)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetDescription)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataLookupCustomMetadataMap)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        const char* key,
        char** value);
    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetVersion)(
        const OrtModelMetadata* model_metadata,
        int64_t* value);
    void(COHAVORA_ORT_CALL* ReleaseModelMetadata)(OrtModelMetadata* input);

    OrtStatus*(COHAVORA_ORT_CALL* CreateEnvWithGlobalThreadPools)(
        OrtLoggingLevel log_severity_level,
        const char* logid,
        const OrtThreadingOptions* tp_options,
        OrtEnv** out);
    OrtStatus*(COHAVORA_ORT_CALL* DisablePerSessionThreads)(OrtSessionOptions* options);
    OrtStatus*(COHAVORA_ORT_CALL* CreateThreadingOptions)(OrtThreadingOptions** out);
    void(COHAVORA_ORT_CALL* ReleaseThreadingOptions)(OrtThreadingOptions* input);

    OrtStatus*(COHAVORA_ORT_CALL* ModelMetadataGetCustomMetadataMapKeys)(
        const OrtModelMetadata* model_metadata,
        OrtAllocator* allocator,
        char*** keys,
        int64_t* num_keys);
    OrtStatus*(COHAVORA_ORT_CALL* AddFreeDimensionOverrideByName)(OrtSessionOptions* options,
                                                                  const char* dim_name,
                                                                  int64_t dim_value);
    OrtStatus*(COHAVORA_ORT_CALL* GetAvailableProviders)(char*** out_ptr, int* provider_length);
    OrtStatus*(COHAVORA_ORT_CALL* ReleaseAvailableProviders)(char** ptr, int providers_length);
    OrtStatus*(COHAVORA_ORT_CALL* GetStringTensorElementLength)(const OrtValue* value,
                                                                size_t index,
                                                                size_t* out);
    OrtStatus*(COHAVORA_ORT_CALL* GetStringTensorElement)(const OrtValue* value,
                                                          size_t s_len,
                                                          size_t index,
                                                          void* s);
    OrtStatus*(COHAVORA_ORT_CALL* FillStringTensorElement)(OrtValue* value,
                                                           const char* s,
                                                           size_t index);
    OrtStatus*(COHAVORA_ORT_CALL* AddSessionConfigEntry)(OrtSessionOptions* options,
                                                         const char* config_key,
                                                         const char* config_value);
    OrtStatus*(COHAVORA_ORT_CALL* CreateAllocator)(const OrtSession* session,
                                                   const OrtMemoryInfo* mem_info,
                                                   OrtAllocator** out);
    void(COHAVORA_ORT_CALL* ReleaseAllocator)(OrtAllocator* input);

    OrtStatus*(COHAVORA_ORT_CALL* RunWithBinding)(OrtSession* session,
                                                  const OrtRunOptions* run_options,
                                                  const OrtIoBinding* binding_ptr);
    OrtStatus*(COHAVORA_ORT_CALL* CreateIoBinding)(OrtSession* session, OrtIoBinding** out);
    void(COHAVORA_ORT_CALL* ReleaseIoBinding)(OrtIoBinding* input);
    OrtStatus*(COHAVORA_ORT_CALL* BindInput)(OrtIoBinding* binding_ptr,
                                             const char* name,
                                             const OrtValue* val_ptr);
    OrtStatus*(COHAVORA_ORT_CALL* BindOutput)(OrtIoBinding* binding_ptr,
                                              const char* name,
                                              const OrtValue* val_ptr);
    OrtStatus*(COHAVORA_ORT_CALL* BindOutputToDevice)(OrtIoBinding* binding_ptr,
                                                      const char* name,
                                                      const OrtMemoryInfo* mem_info_ptr);
    OrtStatus*(COHAVORA_ORT_CALL* GetBoundOutputNames)(const OrtIoBinding* binding_ptr,
                                                       OrtAllocator* allocator,
                                                       char** buffer,
                                                       size_t** lengths,
                                                       size_t* count);
    OrtStatus*(COHAVORA_ORT_CALL* GetBoundOutputValues)(const OrtIoBinding* binding_ptr,
                                                        OrtAllocator* allocator,
                                                        OrtValue*** output,
                                                        size_t* output_count);
    void(COHAVORA_ORT_CALL* ClearBoundInputs)(OrtIoBinding* binding_ptr);
    void(COHAVORA_ORT_CALL* ClearBoundOutputs)(OrtIoBinding* binding_ptr);
};

struct OrtApiBase {
    const OrtApi*(COHAVORA_ORT_CALL* GetApi)(uint32_t version);
    const char*(COHAVORA_ORT_CALL* GetVersionString)();
};

using OrtGetApiBaseFn = const OrtApiBase*(COHAVORA_ORT_CALL*)();
using OrtAppendDeviceEpFn = OrtStatus*(COHAVORA_ORT_CALL*)(OrtSessionOptions* options, int device_id);
using OrtAppendNamedEpFn = OrtStatus*(COHAVORA_ORT_CALL*)(OrtSessionOptions* options,
                                                          const char* device_type);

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

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8.data()),
        reinterpret_cast<const char8_t*>(utf8.data() + utf8.size()));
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
    uint32_t api_version = 0;
    OrtEnv* env = nullptr;
    OrtAppendDeviceEpFn append_dml_ep = nullptr;
    OrtAppendDeviceEpFn append_trt_ep = nullptr;
    OrtAppendDeviceEpFn append_cuda_ep = nullptr;
    OrtAppendNamedEpFn append_openvino_ep = nullptr;
    OrtAppendDeviceEpFn append_migraphx_ep = nullptr;
    std::string version_string;

    [[nodiscard]] bool SupportsIoBinding() const noexcept {
        return api_version >= 4 && api && api->CreateIoBinding && api->ReleaseIoBinding &&
               api->BindInput && api->BindOutputToDevice && api->RunWithBinding &&
               api->GetBoundOutputValues && api->ClearBoundInputs && api->ClearBoundOutputs;
    }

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
            const auto dir = std::filesystem::weakly_canonical(Utf8ToPath(search_dir), ec);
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
        append_dml_ep = reinterpret_cast<OrtAppendDeviceEpFn>(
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
        append_trt_ep = reinterpret_cast<OrtAppendDeviceEpFn>(
            ::dlsym(module, "OrtSessionOptionsAppendExecutionProvider_TensorRT"));
        append_cuda_ep = reinterpret_cast<OrtAppendDeviceEpFn>(
            ::dlsym(module, "OrtSessionOptionsAppendExecutionProvider_CUDA"));
        append_openvino_ep = reinterpret_cast<OrtAppendNamedEpFn>(
            ::dlsym(module, "OrtSessionOptionsAppendExecutionProvider_OpenVINO"));
        append_migraphx_ep = reinterpret_cast<OrtAppendDeviceEpFn>(
            ::dlsym(module, "OrtSessionOptionsAppendExecutionProvider_MIGraphX"));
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
                api_version = v;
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
        api_version = 0;
        api_base = nullptr;
        append_dml_ep = nullptr;
        append_trt_ep = nullptr;
        append_cuda_ep = nullptr;
        append_openvino_ep = nullptr;
        append_migraphx_ep = nullptr;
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
    OrtIoBinding* io_binding = nullptr;
    std::string input_name;
    std::vector<std::string> output_names;
    std::vector<int64_t> input_dims;
    ONNXTensorElementDataType input_type = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
    detail::TensorLayout input_layout = detail::TensorLayout::NCHW;
    uint32_t input_width = 0;
    uint32_t input_height = 0;
    bool using_hw_ep = false;
    bool using_model_cache = false;
    std::string ep_name;

    void Reset(const OrtApi* api, uint32_t api_ver = 0) noexcept {
        if (api && io_binding && api_ver >= 4 && api->ReleaseIoBinding) {
            api->ReleaseIoBinding(io_binding);
        }
        io_binding = nullptr;
        if (api && session && api->ReleaseSession) {
            api->ReleaseSession(session);
        }
        session = nullptr;
        input_name.clear();
        output_names.clear();
        input_dims.clear();
        input_width = 0;
        input_height = 0;
        using_hw_ep = false;
        using_model_cache = false;
        ep_name.clear();
    }
};

uint64_t HashModelBlobFnv1a(const ModelBlobView& blob, const char* ep_tag) noexcept {
    uint64_t h = 14695981039346656037ULL;
    const size_t step = blob.size > 65536 ? (blob.size / 16384) : 1;
    for (size_t i = 0; i < blob.size; i += step) {
        h ^= static_cast<uint64_t>(blob.data[i]);
        h *= 1099511628211ULL;
    }
    h ^= static_cast<uint64_t>(blob.size);
    h *= 1099511628211ULL;
    if (ep_tag) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(ep_tag); *p; ++p) {
            h ^= static_cast<uint64_t>(*p);
            h *= 1099511628211ULL;
        }
    }
    return h;
}

std::filesystem::path BuildOptimizedCachePath(const ModelBlobView& blob,
                                              const std::string& cache_dir,
                                              const char* ep_tag) {
    if (cache_dir.empty() || !blob.IsValid()) {
        return {};
    }
    std::error_code ec;
    const std::filesystem::path dir = Utf8ToPath(cache_dir);
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        return {};
    }
    char name_buf[96]{};
    const uint64_t h = HashModelBlobFnv1a(blob, ep_tag);
    std::snprintf(name_buf, sizeof(name_buf), "cohavora_%016llx_%s.ort",
                  static_cast<unsigned long long>(h), ep_tag ? ep_tag : "cpu");
    return dir / name_buf;
}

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
                          uint32_t default_w,
                          uint32_t default_h,
                          OrtSessionWrapper& out_wrap,
                          std::string* error_out) {
    out_wrap.Reset(rt.api, rt.api_version);
    if (!blob.IsValid()) {
        return false;
    }

    const OrtApi* api = rt.api;
    enum class EpChoice : uint8_t {
        Cpu = 0,
        DirectMl = 1,
        TensorRt = 2,
        Cuda = 3,
        OpenVino = 4,
        MiGraphX = 5,
    };

    auto ep_tag_of = [](EpChoice ep) -> const char* {
        switch (ep) {
            case EpChoice::DirectMl: return "directml";
            case EpChoice::TensorRt: return "tensorrt";
            case EpChoice::Cuda: return "cuda";
            case EpChoice::OpenVino: return "openvino";
            case EpChoice::MiGraphX: return "migraphx";
            case EpChoice::Cpu:
            default: return "cpu";
        }
    };

    auto build_with_ep = [&](EpChoice ep,
                             OrtSession** out_session,
                             bool& out_used_cache) -> bool {
        out_used_cache = false;
        const auto cache_path =
            BuildOptimizedCachePath(blob, opts.optimized_model_cache_dir, ep_tag_of(ep));
        std::error_code ec;
        const bool has_cached_file =
            !cache_path.empty() &&
            std::filesystem::is_regular_file(cache_path, ec) && !ec &&
            std::filesystem::file_size(cache_path, ec) > 0 && !ec;

        auto configure_options = [&](bool load_from_cache,
                                     const std::filesystem::path& opt_write_path,
                                     OrtSessionOptions*& so) -> bool {
            if (!ConsumeStatus(api, api->CreateSessionOptions(&so), error_out)) {
                return false;
            }
            const int threads = static_cast<int>(std::clamp<uint32_t>(opts.max_threads, 1, 8));
            ConsumeStatus(api, api->SetIntraOpNumThreads(so, threads), nullptr);
            ConsumeStatus(api, api->SetInterOpNumThreads(so, 1), nullptr);
            ConsumeStatus(
                api,
                api->SetSessionGraphOptimizationLevel(
                    so, load_from_cache ? ORT_DISABLE_ALL : ORT_ENABLE_ALL),
                nullptr);

            if (!load_from_cache && !opt_write_path.empty() && api->SetOptimizedModelFilePath) {
#if defined(_WIN32)
                const std::wstring wpath = opt_write_path.wstring();
                if (ConsumeStatus(api, api->SetOptimizedModelFilePath(so, wpath.c_str()), nullptr)) {
                    out_used_cache = true;
                }
#else
                const std::string spath = opt_write_path.string();
                if (ConsumeStatus(api, api->SetOptimizedModelFilePath(so, spath.c_str()), nullptr)) {
                    out_used_cache = true;
                }
#endif
            }

            bool hw_added = false;
            switch (ep) {
                case EpChoice::DirectMl:
                    if (rt.append_dml_ep) {
                        ConsumeStatus(api, api->SetSessionExecutionMode(so, ORT_SEQUENTIAL), nullptr);
                        ConsumeStatus(api, api->DisableMemPattern(so), nullptr);
                        hw_added = ConsumeStatus(api, rt.append_dml_ep(so, 0), nullptr);
                    }
                    break;
                case EpChoice::TensorRt:
                    if (rt.append_trt_ep) {
                        hw_added = ConsumeStatus(api, rt.append_trt_ep(so, 0), nullptr);
                    }
                    break;
                case EpChoice::Cuda:
                    if (rt.append_cuda_ep) {
                        hw_added = ConsumeStatus(api, rt.append_cuda_ep(so, 0), nullptr);
                    }
                    break;
                case EpChoice::OpenVino:
                    if (rt.append_openvino_ep) {
                        const char* dev = opts.allow_fp16 ? "GPU_FP16" : "GPU_FP32";
                        hw_added = ConsumeStatus(api, rt.append_openvino_ep(so, dev), nullptr);
                    }
                    break;
                case EpChoice::MiGraphX:
                    if (rt.append_migraphx_ep) {
                        hw_added = ConsumeStatus(api, rt.append_migraphx_ep(so, 0), nullptr);
                    }
                    break;
                case EpChoice::Cpu:
                default:
                    break;
            }
            if (ep != EpChoice::Cpu && !hw_added) {
                api->ReleaseSessionOptions(so);
                so = nullptr;
                return false;
            }
            if (ep != EpChoice::DirectMl) {
                ConsumeStatus(api, api->EnableMemPattern(so), nullptr);
                ConsumeStatus(api, api->EnableCpuMemArena(so), nullptr);
            }
            return true;
        };

        if (has_cached_file && api->CreateSession) {
            OrtSessionOptions* so = nullptr;
            if (configure_options(true, {}, so)) {
#if defined(_WIN32)
                const std::wstring wpath = cache_path.wstring();
                const bool ok_cached = ConsumeStatus(
                    api, api->CreateSession(rt.env, wpath.c_str(), so, out_session), nullptr);
#else
                const std::string spath = cache_path.string();
                const bool ok_cached = ConsumeStatus(
                    api, api->CreateSession(rt.env, spath.c_str(), so, out_session), nullptr);
#endif
                api->ReleaseSessionOptions(so);
                if (ok_cached && *out_session) {
                    out_used_cache = true;
                    return true;
                }
                if (*out_session) {
                    api->ReleaseSession(*out_session);
                    *out_session = nullptr;
                }
            }
        }

        // Write optimized .ort cache to a unique temp file and atomically rename into place.
        std::filesystem::path tmp_cache_path;
        if (!cache_path.empty() && api->SetOptimizedModelFilePath) {
            static std::atomic<uint64_t> s_cache_tmp_seq{0};
            const uint64_t seq = s_cache_tmp_seq.fetch_add(1u, std::memory_order_relaxed);
#if defined(_WIN32)
            const std::wstring suffix =
                L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(seq) + L".tmp";
#else
            const std::string suffix =
                "." + std::to_string(::getpid()) + "." + std::to_string(seq) + ".tmp";
#endif
            tmp_cache_path = cache_path.parent_path() / (cache_path.filename().native() + suffix);
        }

        OrtSessionOptions* so = nullptr;
        if (!configure_options(false, tmp_cache_path, so)) {
            return false;
        }
        const bool ok = ConsumeStatus(
            api, api->CreateSessionFromArray(rt.env, blob.data, blob.size, so, out_session),
            error_out);
        api->ReleaseSessionOptions(so);
        if (!ok && *out_session) {
            api->ReleaseSession(*out_session);
            *out_session = nullptr;
        }
        const bool session_ok = (ok && *out_session != nullptr);
        if (!tmp_cache_path.empty()) {
            std::error_code tmp_ec;
            if (session_ok && out_used_cache &&
                std::filesystem::is_regular_file(tmp_cache_path, tmp_ec) && !tmp_ec &&
                std::filesystem::file_size(tmp_cache_path, tmp_ec) > 0 && !tmp_ec) {
                std::error_code ren_ec;
                std::filesystem::rename(tmp_cache_path, cache_path, ren_ec);
                if (ren_ec) {
                    std::error_code rm_ec;
                    std::filesystem::remove(tmp_cache_path, rm_ec);
                    out_used_cache = false;
                }
            } else {
                std::error_code rm_ec;
                std::filesystem::remove(tmp_cache_path, rm_ec);
                out_used_cache = false;
            }
        }
        return session_ok;
    };

    const bool want_hw = (opts.device_preference != InferenceDevicePreference::CpuOnly);
    bool built = false;
    bool used_cache = false;
    EpChoice chosen_ep = EpChoice::Cpu;
    if (want_hw) {
        const EpChoice hw_order[] = {
            EpChoice::DirectMl,
            EpChoice::TensorRt,
            EpChoice::Cuda,
            EpChoice::OpenVino,
            EpChoice::MiGraphX,
        };
        for (EpChoice ep : hw_order) {
            if (build_with_ep(ep, &out_wrap.session, used_cache)) {
                built = true;
                chosen_ep = ep;
                break;
            }
        }
    }
    if (!built) {
        if (!build_with_ep(EpChoice::Cpu, &out_wrap.session, used_cache)) {
            return false;
        }
        chosen_ep = EpChoice::Cpu;
    }
    out_wrap.using_hw_ep = (chosen_ep != EpChoice::Cpu);
    out_wrap.using_model_cache = used_cache;
    out_wrap.ep_name = std::string("ort-") + ep_tag_of(chosen_ep);

    if (rt.SupportsIoBinding()) {
        if (!ConsumeStatus(api, api->CreateIoBinding(out_wrap.session, &out_wrap.io_binding), nullptr)) {
            out_wrap.io_binding = nullptr;
        }
    }

    OrtAllocator* alloc = nullptr;
    if (!ConsumeStatus(api, api->GetAllocatorWithDefaultOptions(&alloc), error_out) || !alloc) {
        out_wrap.Reset(api, rt.api_version);
        return false;
    }

    size_t in_count = 0;
    size_t out_count = 0;
    if (!ConsumeStatus(api, api->SessionGetInputCount(out_wrap.session, &in_count), error_out) ||
        !ConsumeStatus(api, api->SessionGetOutputCount(out_wrap.session, &out_count), error_out) ||
        in_count == 0 || out_count == 0) {
        out_wrap.Reset(api, rt.api_version);
        return false;
    }

    char* raw_in_name = nullptr;
    if (!ConsumeStatus(api, api->SessionGetInputName(out_wrap.session, 0, alloc, &raw_in_name),
                       error_out) ||
        !raw_in_name) {
        out_wrap.Reset(api, rt.api_version);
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
        out_wrap.Reset(api, rt.api_version);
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
                                        : default_h;
            out_wrap.input_width = out_wrap.input_dims[2] > 0
                                       ? static_cast<uint32_t>(out_wrap.input_dims[2])
                                       : default_w;
            out_wrap.input_dims[1] = out_wrap.input_height;
            out_wrap.input_dims[2] = out_wrap.input_width;
        } else {
            out_wrap.input_layout = detail::TensorLayout::NCHW;
            if (out_wrap.input_dims[1] <= 0) {
                out_wrap.input_dims[1] = 3;
            }
            out_wrap.input_height = out_wrap.input_dims[2] > 0
                                        ? static_cast<uint32_t>(out_wrap.input_dims[2])
                                        : default_h;
            out_wrap.input_width = out_wrap.input_dims[3] > 0
                                       ? static_cast<uint32_t>(out_wrap.input_dims[3])
                                       : default_w;
            out_wrap.input_dims[2] = out_wrap.input_height;
            out_wrap.input_dims[3] = out_wrap.input_width;
        }
    } else {
        out_wrap.input_layout = detail::TensorLayout::NCHW;
        out_wrap.input_width = default_w;
        out_wrap.input_height = default_h;
        out_wrap.input_dims = {1, 3, default_h, default_w};
    }

    return true;
}

bool RunWrappedSession(const OrtSharedRuntime& rt,
                       const OrtSessionWrapper& wrap,
                       const OrtMemoryInfo* output_mem_info,
                       const OrtValue* input_tensor,
                       const char* const* output_names,
                       size_t output_count,
                       std::vector<OrtValue*>& out_values,
                       std::string* error_out) {
    const OrtApi* api = rt.api;
    out_values.assign(output_count, nullptr);
    if (!api || !wrap.session || !input_tensor || output_count == 0) {
        return false;
    }

    if (wrap.io_binding && rt.SupportsIoBinding() && output_mem_info) {
        api->ClearBoundInputs(wrap.io_binding);
        api->ClearBoundOutputs(wrap.io_binding);
        bool bound = ConsumeStatus(
            api, api->BindInput(wrap.io_binding, wrap.input_name.c_str(), input_tensor), error_out);
        for (size_t i = 0; bound && i < output_count; ++i) {
            bound = ConsumeStatus(
                api, api->BindOutputToDevice(wrap.io_binding, output_names[i], output_mem_info),
                error_out);
        }
        if (bound &&
            ConsumeStatus(api, api->RunWithBinding(wrap.session, nullptr, wrap.io_binding),
                          error_out)) {
            OrtAllocator* alloc = nullptr;
            OrtValue** raw_outputs = nullptr;
            size_t raw_count = 0;
            if (ConsumeStatus(api, api->GetAllocatorWithDefaultOptions(&alloc), nullptr) &&
                alloc &&
                ConsumeStatus(
                    api,
                    api->GetBoundOutputValues(wrap.io_binding, alloc, &raw_outputs, &raw_count),
                    error_out)) {
                const size_t n = std::min(output_count, raw_count);
                for (size_t i = 0; i < n; ++i) {
                    out_values[i] = raw_outputs[i];
                }
                for (size_t i = n; i < raw_count; ++i) {
                    if (raw_outputs[i]) {
                        api->ReleaseValue(raw_outputs[i]);
                    }
                }
                if (raw_outputs) {
                    alloc->Free(alloc, raw_outputs);
                }
                api->ClearBoundInputs(wrap.io_binding);
                api->ClearBoundOutputs(wrap.io_binding);
                return n > 0;
            }
        }
        api->ClearBoundInputs(wrap.io_binding);
        api->ClearBoundOutputs(wrap.io_binding);
    }

    const char* in_names[1] = {wrap.input_name.c_str()};
    return ConsumeStatus(
        api,
        api->Run(wrap.session, nullptr, in_names, &input_tensor, 1, output_names, output_count,
                 out_values.data()),
        error_out);
}

} // namespace

class OrtInferenceBackend final : public IInferenceBackend {
public:
    ~OrtInferenceBackend() override { Shutdown(); }

    InferenceBackendInfo Info() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceBackendInfo info;
        const bool has_real_model =
            runtime_loaded_ &&
            (seg_session_.session != nullptr ||
             det_session_.session != nullptr ||
             landmark_session_.session != nullptr);
        info.backend_kind = runtime_loaded_ ? InferenceBackendKind::Ort
                                            : InferenceBackendKind::Fallback;
        info.activation_mode = has_real_model
            ? InferenceActivationMode::RealModel
            : InferenceActivationMode::HeuristicFallback;
        if (!runtime_loaded_) {
            info.backend_name = "ort-cpu-lite";
        } else if (seg_session_.using_hw_ep || landmark_session_.using_hw_ep ||
                   det_session_.using_hw_ep) {
            if (!seg_session_.ep_name.empty()) {
                info.backend_name = seg_session_.ep_name;
            } else if (!landmark_session_.ep_name.empty()) {
                info.backend_name = landmark_session_.ep_name;
            } else if (!det_session_.ep_name.empty()) {
                info.backend_name = det_session_.ep_name;
            } else {
                info.backend_name = "ort-directml";
            }
            info.hardware_accelerated = true;
        } else {
            info.backend_name = "ort-cpu-avx2";
        }
        info.runtime_version = runtime_version_;
        info.runtime_library_loaded = runtime_loaded_;
        info.segmentation_model_ready = (seg_session_.session != nullptr);
        info.face_detector_model_ready = (det_session_.session != nullptr);
        info.face_landmark_model_ready = (landmark_session_.session != nullptr);
        info.io_binding_active = (seg_session_.io_binding != nullptr ||
                                  landmark_session_.io_binding != nullptr ||
                                  det_session_.io_binding != nullptr);
        info.model_cache_enabled = (seg_session_.using_model_cache ||
                                    landmark_session_.using_model_cache ||
                                    det_session_.using_model_cache);
#if defined(_WIN32)
        info.native_frame_inference_supported = true;
#endif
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
            seg_zero_to_one_ = assets.segmentation_zero_to_one;
            seg_bottom_replicate_pad_ = assets.segmentation_bottom_replicate_pad;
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
        return RunSegmentationLocked(frame, out_result, error_out);
    }

    bool RunSegmentationLocked(const InferenceFrameView& frame,
                               SegmentationResult& out_result,
                               std::string* error_out) {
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
        const auto seg_lb = detail::ComputeSegmentationLetterbox(
            frame.width, frame.height, seg_session_.input_width, seg_session_.input_height,
            detail::kSegmentationMaxAspectStretch, seg_bottom_replicate_pad_);
        const bool use_seg_lb = !detail::IsIdentityLetterbox(seg_lb);

        if (seg_session_.input_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
            if (use_seg_lb) {
                detail::LetterboxResizeRgbU8WithTransform(
                    frame, seg_session_.input_width, seg_session_.input_height,
                    seg_session_.input_layout, seg_lb, u8_scratch_);
            } else {
                detail::CropResizeRgbU8(frame, full_roi, seg_session_.input_width,
                                        seg_session_.input_height, seg_session_.input_layout,
                                        u8_scratch_);
            }
            ConsumeStatus(api,
                          api->CreateTensorWithDataAsOrtValue(
                              cpu_mem_info_, u8_scratch_.data(), u8_scratch_.size(),
                              seg_session_.input_dims.data(), seg_session_.input_dims.size(),
                              ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8, &input_tensor),
                          error_out);
        } else {
            if (use_seg_lb) {
                detail::LetterboxResizeNormalizeRgbFloatWithTransform(
                    frame, seg_session_.input_width, seg_session_.input_height,
                    seg_session_.input_layout, seg_zero_to_one_, seg_lb, float_scratch_);
            } else {
                detail::CropResizeNormalizeRgbFloat(frame, full_roi, seg_session_.input_width,
                                                    seg_session_.input_height,
                                                    seg_session_.input_layout, seg_zero_to_one_,
                                                    float_scratch_);
            }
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

        const char* out_names[1] = {seg_session_.output_names[0].c_str()};
        std::vector<OrtValue*> seg_outs;
        const bool ran = RunWrappedSession(
            rt, seg_session_, cpu_mem_info_, input_tensor, out_names, 1, seg_outs, error_out);
        api->ReleaseValue(input_tensor);
        OrtValue* output_tensor = (!seg_outs.empty()) ? seg_outs[0] : nullptr;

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
                    detail::FinalizeSegmentationMaskOutput(static_cast<const float*>(raw_out),
                                                           mw, mh, ch, layout, seg_lb,
                                                           seg_post_scratch_, out_result);
                    out_result.used_hardware_ep = seg_session_.using_hw_ep;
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
        return RunFaceLandmarksLocked(frame, out_result, error_out);
    }

    bool RunFaceLandmarksLocked(const InferenceFrameView& frame,
                                FaceLandmarksResult& out_result,
                                std::string* error_out) {
        const uint64_t t0 = NowMicros();

        if (!runtime_loaded_ || !landmark_session_.session) {
            detail::RunLightweightFallbackLandmarks(frame, tracker_, out_result);
            SyncFallbackFaceSlots(frame, out_result);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }

        const uint32_t max_faces = std::clamp<uint32_t>(options_.max_faces, 1u, 2u);
        const bool run_full =
            tracker_.ShouldRunFullFrame(frame.frame_index) || (tracker_.TrackedFaceCount() == 0);
        auto& rt = OrtSharedRuntime::Instance();
        const OrtApi* api = rt.api;

        std::array<OrientedFaceRoi, 2> target_rois{};
        uint32_t target_count = 0;

        if (run_full) {
            if (det_session_.session) {
                OrtValue* det_in = nullptr;
                const NormalizedRect full_roi{0.0f, 0.0f, 1.0f, 1.0f};
                detail::LetterboxTransform det_lb{};
                const bool use_letterbox = (det_session_.input_type != ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) &&
                                           (frame.width != frame.height);
                if (det_session_.input_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
                    detail::CropResizeRgbU8(frame, full_roi, det_session_.input_width,
                                            det_session_.input_height, det_session_.input_layout,
                                            u8_scratch_);
                    ConsumeStatus(api,
                                  api->CreateTensorWithDataAsOrtValue(
                                      cpu_mem_info_, u8_scratch_.data(), u8_scratch_.size(),
                                      det_session_.input_dims.data(), det_session_.input_dims.size(),
                                      ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8, &det_in),
                                  nullptr);
                } else {
                    if (use_letterbox) {
                        det_lb = detail::LetterboxResizeNormalizeRgbFloat(
                            frame, det_session_.input_width, det_session_.input_height,
                            det_session_.input_layout, false, float_scratch_);
                    } else {
                        detail::CropResizeNormalizeRgbFloat(frame, full_roi, det_session_.input_width,
                                                            det_session_.input_height,
                                                            det_session_.input_layout, false,
                                                            float_scratch_);
                    }
                    ConsumeStatus(api,
                                  api->CreateTensorWithDataAsOrtValue(
                                      cpu_mem_info_, float_scratch_.data(),
                                      float_scratch_.size() * sizeof(float),
                                      det_session_.input_dims.data(), det_session_.input_dims.size(),
                                      ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &det_in),
                                  nullptr);
                }
                if (det_in) {
                    std::vector<const char*> det_out_names;
                    det_out_names.reserve(det_session_.output_names.size());
                    for (const auto& s : det_session_.output_names) {
                        det_out_names.push_back(s.c_str());
                    }
                    std::vector<OrtValue*> det_outs;
                    const bool det_ran = RunWrappedSession(
                        rt, det_session_, cpu_mem_info_, det_in, det_out_names.data(),
                        det_out_names.size(), det_outs, nullptr);
                    api->ReleaseValue(det_in);

                    bool decoded_full_896 = false;
                    if (det_ran && !det_outs.empty()) {
                        std::array<const float*, 2> ptrs{nullptr, nullptr};
                        std::array<size_t, 2> elems{0, 0};
                        const size_t inspect_n = std::min<size_t>(det_outs.size(), 2u);
                        for (size_t i = 0; i < inspect_n; ++i) {
                            if (!det_outs[i]) continue;
                            OrtTensorTypeAndShapeInfo* dinfo = nullptr;
                            ONNXTensorElementDataType dt = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
                            size_t cnt = 0;
                            if (ConsumeStatus(api, api->GetTensorTypeAndShape(det_outs[i], &dinfo), nullptr) &&
                                dinfo) {
                                ConsumeStatus(api, api->GetTensorElementType(dinfo, &dt), nullptr);
                                ConsumeStatus(api, api->GetTensorShapeElementCount(dinfo, &cnt), nullptr);
                                api->ReleaseTensorTypeAndShapeInfo(dinfo);
                            }
                            void* dptr = nullptr;
                            if (dt == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && cnt > 0 &&
                                ConsumeStatus(api, api->GetTensorMutableData(det_outs[i], &dptr), nullptr) &&
                                dptr) {
                                ptrs[i] = static_cast<const float*>(dptr);
                                elems[i] = cnt;
                            }
                        }

                        const float* reg_ptr = ptrs[0];
                        size_t reg_elems = elems[0];
                        const float* score_ptr = ptrs[1];
                        size_t score_elems = elems[1];
                        if (ptrs[1] && elems[1] >= 896u * 16u && ptrs[0] && elems[0] >= 896u &&
                            elems[0] < 896u * 16u) {
                            reg_ptr = ptrs[1];
                            reg_elems = elems[1];
                            score_ptr = ptrs[0];
                            score_elems = elems[0];
                        }
                        decoded_full_896 = (reg_ptr != nullptr && reg_elems >= 896u * 16u &&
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
                                    !detail::UnletterboxDetection(dets[i], det_lb, frame.width, frame.height)) {
                                    continue;
                                }
                                target_rois[target_count++] = dets[i].aligned_roi;
                            }
                        }
                    }
                    for (OrtValue* v : det_outs) {
                        if (v) api->ReleaseValue(v);
                    }
                    if (decoded_full_896 && target_count == 0) {
                        for (auto& f : out_result.faces) {
                            f.detected = false;
                            f.points.clear();
                        }
                        out_result.face_count = 0;
                        out_result.SyncPrimaryFromFaces();
                        out_result.tracking_roi = NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
                        out_result.ran_full_frame_detection = true;
                        out_result.used_hardware_ep = det_session_.using_hw_ep;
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

        std::vector<const char*> lm_out_names;
        lm_out_names.reserve(landmark_session_.output_names.size());
        for (const auto& s : landmark_session_.output_names) {
            lm_out_names.push_back(s.c_str());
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
                landmark_session_.input_height, landmark_session_.input_layout, true,
                float_scratch_);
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
                continue;
            }

            std::vector<OrtValue*> lm_outs;
            const bool ran = RunWrappedSession(
                rt, landmark_session_, cpu_mem_info_, lm_in, lm_out_names.data(),
                lm_out_names.size(), lm_outs, error_out);
            api->ReleaseValue(lm_in);

            if (ran && !lm_outs.empty()) {
                const float* lm_ptr = nullptr;
                size_t lm_elems = 0;
                size_t lm_idx = lm_outs.size();
                bool has_conf = false;
                float best_prob = 0.0f;

                for (size_t i = 0; i < lm_outs.size(); ++i) {
                    if (!lm_outs[i]) continue;
                    OrtTensorTypeAndShapeInfo* linfo = nullptr;
                    ONNXTensorElementDataType dt = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
                    size_t elems = 0;
                    if (ConsumeStatus(api, api->GetTensorTypeAndShape(lm_outs[i], &linfo), nullptr) &&
                        linfo) {
                        ConsumeStatus(api, api->GetTensorElementType(linfo, &dt), nullptr);
                        ConsumeStatus(api, api->GetTensorShapeElementCount(linfo, &elems), nullptr);
                        api->ReleaseTensorTypeAndShapeInfo(linfo);
                    }
                    void* ptr = nullptr;
                    if (dt != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || elems == 0 ||
                        !ConsumeStatus(api, api->GetTensorMutableData(lm_outs[i], &ptr), nullptr) ||
                        !ptr) {
                        continue;
                    }
                    if (elems >= 6u && elems > lm_elems) {
                        lm_ptr = static_cast<const float*>(ptr);
                        lm_elems = elems;
                        lm_idx = i;
                    }
                }
                size_t preferred_conf_idx = lm_outs.size();
                for (size_t i = 0; i < landmark_session_.output_names.size() && i < lm_outs.size(); ++i) {
                    if (i == lm_idx) continue;
                    const auto& name = landmark_session_.output_names[i];
                    if (name == "face_flag" || name == "Identity_1") {
                        preferred_conf_idx = i;
                        break;
                    }
                }
                for (size_t i = 0; i < lm_outs.size(); ++i) {
                    if (i == lm_idx || !lm_outs[i]) continue;
                    if (preferred_conf_idx < lm_outs.size() && i != preferred_conf_idx) continue;
                    OrtTensorTypeAndShapeInfo* cinfo = nullptr;
                    ONNXTensorElementDataType dt = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
                    size_t elems = 0;
                    if (ConsumeStatus(api, api->GetTensorTypeAndShape(lm_outs[i], &cinfo), nullptr) &&
                        cinfo) {
                        ConsumeStatus(api, api->GetTensorElementType(cinfo, &dt), nullptr);
                        ConsumeStatus(api, api->GetTensorShapeElementCount(cinfo, &elems), nullptr);
                        api->ReleaseTensorTypeAndShapeInfo(cinfo);
                    }
                    void* cptr = nullptr;
                    if (dt == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && elems >= 1u && elems <= 4u &&
                        ConsumeStatus(api, api->GetTensorMutableData(lm_outs[i], &cptr), nullptr) &&
                        cptr) {
                        const float raw_conf = *static_cast<const float*>(cptr);
                        const float prob =
                            (raw_conf >= 0.0f && raw_conf <= 1.0f)
                                ? raw_conf
                                : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                        best_prob = prob;
                        has_conf = true;
                        if (preferred_conf_idx < lm_outs.size()) break;
                    }
                }

                if (lm_ptr && lm_elems >= 6u) {
                    any_lm_ran = true;
                    SingleFaceLandmarks face{};
                    detail::ParseAndUnrotateLandmarksV2(
                        lm_ptr, lm_elems, landmark_session_.input_width,
                        landmark_session_.input_height, target_rois[k],
                        frame.width, frame.height, face);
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
            }

            for (OrtValue* v : lm_outs) {
                if (v) {
                    api->ReleaseValue(v);
                }
            }
        }

        if (any_lm_ran) {
            out_result.face_count = valid_count;
            out_result.SyncPrimaryFromFaces();
            if (valid_count == 0) {
                out_result.tracking_roi = target_rois[0].ToAxisAlignedRect();
            }
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep = landmark_session_.using_hw_ep;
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
#if defined(_WIN32)
        return frame_kind == LK_NATIVE_FRAME_DX11_SHARED_NV12;
#else
        (void)frame_kind;
        return false;
#endif
    }

    bool RunSegmentationNative(const ::lk_native_frame_descriptor& native_frame,
                               SegmentationResult& out_result,
                               std::string* error_out) override {
#if defined(_WIN32)
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceFrameView view{};
        const uint32_t src_w = std::max<uint32_t>(16u, native_frame.width);
        const uint32_t src_h = std::max<uint32_t>(16u, native_frame.height);
        const uint32_t target_w = std::max<uint32_t>(
            16u, seg_session_.session ? seg_session_.input_width : options_.seg_input_width);
        const uint32_t target_h = std::max<uint32_t>(
            16u, seg_session_.session ? seg_session_.input_height : options_.seg_input_height);
        const float scale_w = static_cast<float>(target_w) / static_cast<float>(src_w);
        const float scale_h = static_cast<float>(target_h) / static_cast<float>(src_h);
        const float scale = std::min(1.0f, std::max(scale_w, scale_h));
        const uint32_t dst_w = std::clamp<uint32_t>(
            static_cast<uint32_t>(std::lround(static_cast<float>(src_w) * scale)) & ~1u,
            16u, std::min<uint32_t>(src_w, 384u));
        const uint32_t dst_h = std::clamp<uint32_t>(
            static_cast<uint32_t>(std::lround(static_cast<float>(src_h) * scale)) & ~1u,
            16u, std::min<uint32_t>(src_h, 384u));
        if (!DownscaleDx11NativeToRgb24(seg_scaler_slot_,
                                        native_frame,
                                        std::max<uint32_t>(16u, dst_w),
                                        std::max<uint32_t>(16u, dst_h),
                                        view, error_out)) {
            return false;
        }
        return RunSegmentationLocked(view, out_result, error_out);
#else
        (void)native_frame;
        (void)out_result;
        if (error_out) *error_out = "Native frame inference unsupported on this platform";
        return false;
#endif
    }

    bool RunFaceLandmarksNative(const ::lk_native_frame_descriptor& native_frame,
                                FaceLandmarksResult& out_result,
                                std::string* error_out) override {
#if defined(_WIN32)
        std::lock_guard<std::mutex> lock(mutex_);
        InferenceFrameView view{};
        const uint32_t src_w = std::max<uint32_t>(16u, native_frame.width);
        const uint32_t src_h = std::max<uint32_t>(16u, native_frame.height);
        constexpr uint32_t kMaxEdge = 640u;
        uint32_t dst_w = src_w;
        uint32_t dst_h = src_h;
        if (src_w >= src_h && src_w > kMaxEdge) {
            dst_w = kMaxEdge;
            dst_h = std::max<uint32_t>(16u, ((src_h * kMaxEdge) / src_w) & ~1u);
        } else if (src_h > src_w && src_h > kMaxEdge) {
            dst_h = kMaxEdge;
            dst_w = std::max<uint32_t>(16u, ((src_w * kMaxEdge) / src_h) & ~1u);
        }
        if (!DownscaleDx11NativeToRgb24(lm_scaler_slot_, native_frame, dst_w, dst_h, view, error_out)) {
            return false;
        }
        return RunFaceLandmarksLocked(view, out_result, error_out);
#else
        (void)native_frame;
        (void)out_result;
        if (error_out) *error_out = "Native frame inference unsupported on this platform";
        return false;
#endif
    }

private:
#if defined(_WIN32)
    struct NativeDx11ScalerSlot {
        std::shared_ptr<livekit::win::SharedD3d11DeviceEntry> shared_dev_entry;
        Microsoft::WRL::ComPtr<ID3D11VideoProcessorEnumerator> vp_enum;
        Microsoft::WRL::ComPtr<ID3D11VideoProcessor> vp_proc;
        Microsoft::WRL::ComPtr<ID3D11VideoProcessorOutputView> vp_out_view;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> vp_bgra_rt;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> vp_staging;
        Microsoft::WRL::ComPtr<ID3D11Fence> done_fence;
        HANDLE done_event = nullptr;
        uint64_t done_seq = 0;
        uint32_t src_w = 0;
        uint32_t src_h = 0;
        uint32_t dst_w = 0;
        uint32_t dst_h = 0;
        uint64_t device_gen = 0;
        std::vector<uint8_t> bgra_copy;
        std::vector<uint8_t> rgb24_scratch;

        void Reset() noexcept {
            if (done_event) {
                CloseHandle(done_event);
                done_event = nullptr;
            }
            done_fence.Reset();
            done_seq = 0;
            vp_out_view.Reset();
            vp_staging.Reset();
            vp_bgra_rt.Reset();
            vp_proc.Reset();
            vp_enum.Reset();
            shared_dev_entry.reset();
            src_w = 0;
            src_h = 0;
            dst_w = 0;
            dst_h = 0;
            device_gen = 0;
        }

        void ResetAndReleaseScratch() noexcept {
            Reset();
            std::vector<uint8_t>{}.swap(bgra_copy);
            std::vector<uint8_t>{}.swap(rgb24_scratch);
        }
    };

    bool DownscaleDx11NativeToRgb24(NativeDx11ScalerSlot& slot,
                                    const ::lk_native_frame_descriptor& native_frame,
                                    uint32_t dst_w,
                                    uint32_t dst_h,
                                    InferenceFrameView& out_view,
                                    std::string* error_out) {
        if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
            native_frame.frame_kind != LK_NATIVE_FRAME_DX11_SHARED_NV12 ||
            native_frame.native_handle == 0 ||
            native_frame.width < 2u || native_frame.height < 2u) {
            if (error_out) *error_out = "Invalid DX11_SHARED_NV12 descriptor";
            return false;
        }

        std::lock_guard<std::mutex> d3d_lock(native_d3d_mutex_);
        auto& mgr = livekit::win::SharedD3d11DeviceManager::Instance();
        LUID req_luid{};
        req_luid.LowPart = native_frame.adapter_luid_low;
        req_luid.HighPart = native_frame.adapter_luid_high;
        auto dev_entry = (req_luid.LowPart != 0 || req_luid.HighPart != 0)
                             ? mgr.AcquireForAdapter(req_luid)
                             : mgr.AcquireDefaultDevice();
        if (!dev_entry || !dev_entry->device || !dev_entry->context) {
            if (error_out) *error_out = "SharedD3d11DeviceManager unavailable";
            return false;
        }

        using Microsoft::WRL::ComPtr;
        ComPtr<ID3D11VideoDevice> video_dev;
        ComPtr<ID3D11VideoContext> video_ctx;
        if (FAILED(dev_entry->device.As(&video_dev)) ||
            FAILED(dev_entry->context.As(&video_ctx)) ||
            !video_dev || !video_ctx) {
            if (error_out) *error_out = "ID3D11VideoDevice unavailable";
            return false;
        }

        // Perform thread-safe ID3D11Device object creation/open outside global context_mutex.
        ComPtr<ID3D11Texture2D> shared_nv12;
        const HANDLE h_tex = reinterpret_cast<HANDLE>(native_frame.native_handle);
        HRESULT hr = dev_entry->device->OpenSharedResource(h_tex, IID_PPV_ARGS(&shared_nv12));
        if (FAILED(hr)) {
            ComPtr<ID3D11Device1> dev1;
            if (SUCCEEDED(dev_entry->device.As(&dev1)) && dev1) {
                hr = dev1->OpenSharedResource1(h_tex, IID_PPV_ARGS(&shared_nv12));
            }
        }
        if (FAILED(hr) || !shared_nv12) {
            if (error_out) *error_out = "OpenSharedResource failed for native inference";
            return false;
        }

        ComPtr<ID3D11Fence> input_ready_fence;
        if (native_frame.ready_sync.sync_kind == LK_NATIVE_SYNC_DX11_FENCE &&
            native_frame.ready_sync.handle != 0 &&
            native_frame.ready_sync.value != 0 &&
            dev_entry->device5 && dev_entry->context4) {
            dev_entry->device5->OpenSharedFence(
                reinterpret_cast<HANDLE>(native_frame.ready_sync.handle),
                IID_PPV_ARGS(&input_ready_fence));
        }

        const bool recreate =
            !slot.vp_bgra_rt || !slot.vp_staging || !slot.vp_proc ||
            !slot.vp_enum || !slot.vp_out_view ||
            slot.shared_dev_entry != dev_entry ||
            slot.src_w != native_frame.width || slot.src_h != native_frame.height ||
            slot.dst_w != dst_w || slot.dst_h != dst_h ||
            slot.device_gen != dev_entry->generation;

        if (recreate) {
            slot.Reset();
            D3D11_VIDEO_PROCESSOR_CONTENT_DESC cdesc{};
            cdesc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
            cdesc.InputWidth = native_frame.width;
            cdesc.InputHeight = native_frame.height;
            cdesc.OutputWidth = dst_w;
            cdesc.OutputHeight = dst_h;
            cdesc.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
            if (FAILED(video_dev->CreateVideoProcessorEnumerator(&cdesc, &slot.vp_enum)) ||
                FAILED(video_dev->CreateVideoProcessor(slot.vp_enum.Get(), 0, &slot.vp_proc))) {
                slot.Reset();
                return false;
            }

            D3D11_TEXTURE2D_DESC rtd{};
            rtd.Width = dst_w;
            rtd.Height = dst_h;
            rtd.MipLevels = 1;
            rtd.ArraySize = 1;
            rtd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            rtd.SampleDesc.Count = 1;
            rtd.Usage = D3D11_USAGE_DEFAULT;
            rtd.BindFlags = D3D11_BIND_RENDER_TARGET;
            if (FAILED(dev_entry->device->CreateTexture2D(&rtd, nullptr, &slot.vp_bgra_rt))) {
                slot.Reset();
                return false;
            }

            D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd{};
            ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
            if (FAILED(video_dev->CreateVideoProcessorOutputView(
                    slot.vp_bgra_rt.Get(), slot.vp_enum.Get(), &ovd, &slot.vp_out_view))) {
                slot.Reset();
                return false;
            }

            rtd.Usage = D3D11_USAGE_STAGING;
            rtd.BindFlags = 0;
            rtd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(dev_entry->device->CreateTexture2D(&rtd, nullptr, &slot.vp_staging))) {
                slot.Reset();
                return false;
            }
            if (dev_entry->device5) {
                if (SUCCEEDED(dev_entry->device5->CreateFence(
                        0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&slot.done_fence))) &&
                    slot.done_fence) {
                    slot.done_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    if (!slot.done_event) {
                        slot.done_fence.Reset();
                    }
                }
            }
            slot.shared_dev_entry = dev_entry;
            slot.src_w = native_frame.width;
            slot.src_h = native_frame.height;
            slot.dst_w = dst_w;
            slot.dst_h = dst_h;
            slot.device_gen = dev_entry->generation;
        }

        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd{};
        ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorInputView> in_view;
        if (FAILED(video_dev->CreateVideoProcessorInputView(
                shared_nv12.Get(), slot.vp_enum.Get(), &ivd, &in_view))) {
            return false;
        }

        const size_t bgra_row_bytes = size_t{dst_w} * 4u;
        slot.bgra_copy.resize(bgra_row_bytes * dst_h);

        bool use_async_fence = (dev_entry->context4 && slot.done_fence && slot.done_event);
        uint64_t wait_seq = 0;

        {
            std::unique_lock<std::mutex> ctx_lock;
            if (dev_entry->context_mutex) {
                ctx_lock = std::unique_lock<std::mutex>(*dev_entry->context_mutex);
            }
            if (input_ready_fence && dev_entry->context4) {
                dev_entry->context4->Wait(input_ready_fence.Get(), native_frame.ready_sync.value);
            }
            D3D11_VIDEO_PROCESSOR_STREAM stream{};
            stream.Enable = TRUE;
            stream.pInputSurface = in_view.Get();
            if (FAILED(video_ctx->VideoProcessorBlt(
                    slot.vp_proc.Get(), slot.vp_out_view.Get(), 0, 1, &stream))) {
                return false;
            }
            dev_entry->context->CopyResource(slot.vp_staging.Get(), slot.vp_bgra_rt.Get());

            if (use_async_fence) {
                wait_seq = ++slot.done_seq;
                if (SUCCEEDED(dev_entry->context4->Signal(slot.done_fence.Get(), wait_seq))) {
                    dev_entry->context->Flush();
                } else {
                    use_async_fence = false;
                }
            }
            if (!use_async_fence) {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(dev_entry->context->Map(slot.vp_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) ||
                    !mapped.pData) {
                    return false;
                }
                const auto* src_base = static_cast<const uint8_t*>(mapped.pData);
                for (uint32_t y = 0; y < dst_h; ++y) {
                    std::memcpy(
                        slot.bgra_copy.data() + size_t{y} * bgra_row_bytes,
                        src_base + size_t{y} * mapped.RowPitch,
                        bgra_row_bytes);
                }
                dev_entry->context->Unmap(slot.vp_staging.Get(), 0);
            }
        }

        if (use_async_fence) {
            // Wait for GPU completion outside the global D3D11 context_mutex.
            if (slot.done_fence->GetCompletedValue() < wait_seq) {
                ResetEvent(slot.done_event);
                if (FAILED(slot.done_fence->SetEventOnCompletion(wait_seq, slot.done_event))) {
                    return false;
                }
                if (WaitForSingleObject(slot.done_event, 200) != WAIT_OBJECT_0) {
                    return false;
                }
            }
            std::unique_lock<std::mutex> ctx_lock;
            if (dev_entry->context_mutex) {
                ctx_lock = std::unique_lock<std::mutex>(*dev_entry->context_mutex);
            }
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(dev_entry->context->Map(slot.vp_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) ||
                !mapped.pData) {
                return false;
            }
            const auto* src_base = static_cast<const uint8_t*>(mapped.pData);
            for (uint32_t y = 0; y < dst_h; ++y) {
                std::memcpy(
                    slot.bgra_copy.data() + size_t{y} * bgra_row_bytes,
                    src_base + size_t{y} * mapped.RowPitch,
                    bgra_row_bytes);
            }
            dev_entry->context->Unmap(slot.vp_staging.Get(), 0);
        }

        // Convert BGRA -> RGB24 entirely outside context_mutex.
        slot.rgb24_scratch.resize(size_t{dst_w} * dst_h * 3u);
        for (uint32_t y = 0; y < dst_h; ++y) {
            const uint8_t* srow = slot.bgra_copy.data() + size_t{y} * bgra_row_bytes;
            uint8_t* drow = slot.rgb24_scratch.data() + size_t{y} * dst_w * 3u;
            for (uint32_t x = 0; x < dst_w; ++x) {
                drow[size_t{x} * 3u + 0u] = srow[size_t{x} * 4u + 2u];
                drow[size_t{x} * 3u + 1u] = srow[size_t{x} * 4u + 1u];
                drow[size_t{x} * 3u + 2u] = srow[size_t{x} * 4u + 0u];
            }
        }

        out_view.data[0] = slot.rgb24_scratch.data();
        out_view.stride_bytes[0] = dst_w * 3u;
        out_view.width = dst_w;
        out_view.height = dst_h;
        out_view.format = InferencePixelFormat::Rgb24;
        out_view.timestamp_us = native_frame.timestamp_us;
        out_view.frame_index = ++native_frame_counter_;
        return true;
    }
#endif

    void ShutdownLocked() noexcept {
        auto& rt = OrtSharedRuntime::Instance();
        const OrtApi* api = rt.api;
        seg_session_.Reset(api, rt.api_version);
        det_session_.Reset(api, rt.api_version);
        landmark_session_.Reset(api, rt.api_version);
        if (api && cpu_mem_info_ && api->ReleaseMemoryInfo) {
            api->ReleaseMemoryInfo(cpu_mem_info_);
        }
        cpu_mem_info_ = nullptr;
        runtime_loaded_ = false;
        seg_zero_to_one_ = true;
        seg_bottom_replicate_pad_ = 0u;
        tracker_.Reset();
        std::vector<float>{}.swap(float_scratch_);
        std::vector<uint8_t>{}.swap(u8_scratch_);
        seg_post_scratch_.Release();
#if defined(_WIN32)
        {
            std::lock_guard<std::mutex> d3d_lock(native_d3d_mutex_);
            seg_scaler_slot_.ResetAndReleaseScratch();
            lm_scaler_slot_.ResetAndReleaseScratch();
        }
#endif
    }

    mutable std::mutex mutex_;
    InferenceSessionOptions options_;
    FaceRoiTracker tracker_;
    bool runtime_loaded_ = false;
    std::string runtime_version_;
    OrtMemoryInfo* cpu_mem_info_ = nullptr;
    OrtSessionWrapper seg_session_;
    bool seg_zero_to_one_ = true;
    uint32_t seg_bottom_replicate_pad_ = 0u;
    OrtSessionWrapper det_session_;
    OrtSessionWrapper landmark_session_;
    std::vector<float> float_scratch_;
    std::vector<uint8_t> u8_scratch_;
    detail::SegmentationPostProcessScratch seg_post_scratch_;
#if defined(_WIN32)
    std::mutex native_d3d_mutex_;
    NativeDx11ScalerSlot seg_scaler_slot_;
    NativeDx11ScalerSlot lm_scaler_slot_;
    uint64_t native_frame_counter_ = 0;
#endif
};

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<OrtInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // _WIN32 || (__linux__ && !__ANDROID__ && !__OHOS__)
