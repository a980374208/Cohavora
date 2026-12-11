// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_PLUGIN_API_H
#define COHAVORA_PLUGIN_API_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#define COHAVORA_PLUGIN_CALL __cdecl
#if defined(COHAVORA_PLUGIN_MODULE_BUILD)
#define COHAVORA_PLUGIN_EXPORT __declspec(dllexport)
#else
#define COHAVORA_PLUGIN_EXPORT
#endif
#else
#define COHAVORA_PLUGIN_CALL
#define COHAVORA_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define COHAVORA_PLUGIN_ABI_V1 UINT32_C(1)
#define COHAVORA_PLUGIN_ENTRY_SYMBOL "cohavora_plugin_entry_v1"

typedef enum cohavora_plugin_result {
    COHAVORA_PLUGIN_OK = 0,
    COHAVORA_PLUGIN_INVALID_ARG = 1,
    COHAVORA_PLUGIN_ABI_MISMATCH = 2,
    COHAVORA_PLUGIN_UNSUPPORTED = 3,
    COHAVORA_PLUGIN_INIT_FAILED = 4,
    COHAVORA_PLUGIN_BUSY = 5,
    COHAVORA_PLUGIN_TIMEOUT = 6,
    COHAVORA_PLUGIN_VERIFY_FAILED = 7,
    COHAVORA_PLUGIN_E2EE_BLOCKED = 8,
    COHAVORA_PLUGIN_INTERNAL_ERROR = 9
} cohavora_plugin_result;

typedef enum cohavora_plugin_log_level {
    COHAVORA_PLUGIN_LOG_DEBUG = 0,
    COHAVORA_PLUGIN_LOG_INFO = 1,
    COHAVORA_PLUGIN_LOG_WARN = 2,
    COHAVORA_PLUGIN_LOG_ERROR = 3
} cohavora_plugin_log_level;

typedef enum cohavora_inference_backend_kind {
    COHAVORA_INFERENCE_BACKEND_ORT = 0,
    COHAVORA_INFERENCE_BACKEND_LITERT = 1,
    COHAVORA_INFERENCE_BACKEND_MINDSPORE_LITE = 2,
    COHAVORA_INFERENCE_BACKEND_COREML = 3,
    COHAVORA_INFERENCE_BACKEND_VENDOR = 4
} cohavora_inference_backend_kind;

#define COHAVORA_PLUGIN_CAP_AUDIO_EFFECT       (UINT32_C(1) << 0)
#define COHAVORA_PLUGIN_CAP_VIDEO_EFFECT       (UINT32_C(1) << 1)
#define COHAVORA_PLUGIN_CAP_INFERENCE_PROVIDER (UINT32_C(1) << 2)

/* Forward tag declarations for cross-header C11 safety (no duplicate typedefs). */
struct cohavora_audio_effect_descriptor_v1;
struct cohavora_video_effect_descriptor_v1;

#pragma pack(push, 8)
typedef struct cohavora_inference_provider_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    const char* provider_id;
    uint32_t backend_kind; /* cohavora_inference_backend_kind */
    uint32_t reserved;
    int32_t (COHAVORA_PLUGIN_CALL *create_session)(
        const uint8_t* model_bytes,
        size_t model_len,
        const char* options_json,
        void** out_session);
    void (COHAVORA_PLUGIN_CALL *destroy_session)(void* session);
    int32_t (COHAVORA_PLUGIN_CALL *run_segmentation)(
        void* session,
        const uint8_t* rgb_or_nv12,
        uint32_t width,
        uint32_t height,
        uint8_t* out_mask,
        size_t mask_cap);
    int32_t (COHAVORA_PLUGIN_CALL *run_face_landmarks)(
        void* session,
        const uint8_t* rgb_or_nv12,
        uint32_t width,
        uint32_t height,
        float* out_points_xy,
        uint32_t max_points,
        uint32_t* out_point_count,
        float* out_yaw_deg);
} cohavora_inference_provider_v1;

typedef struct cohavora_plugin_host_api_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    void (COHAVORA_PLUGIN_CALL *log)(
        int32_t level,
        const char* plugin_id,
        const char* safe_message,
        void* host_ctx);
    int32_t (COHAVORA_PLUGIN_CALL *open_pack_asset)(
        const char* pack_id,
        const char* asset_rel_path,
        const uint8_t** out_bytes,
        size_t* out_len,
        void** out_lease,
        void* host_ctx);
    void (COHAVORA_PLUGIN_CALL *close_pack_asset)(
        void* lease,
        void* host_ctx);
    int32_t (COHAVORA_PLUGIN_CALL *decrypt_pack_asset)(
        const char* pack_id,
        const char* asset_rel_path,
        const uint8_t* cipher,
        size_t cipher_len,
        uint8_t* out_plain,
        size_t out_cap,
        size_t* out_len,
        void* host_ctx);
    int32_t (COHAVORA_PLUGIN_CALL *register_audio_processor)(
        const struct cohavora_audio_effect_descriptor_v1* desc,
        void* host_ctx);
    int32_t (COHAVORA_PLUGIN_CALL *register_video_processor)(
        const struct cohavora_video_effect_descriptor_v1* desc,
        void* host_ctx);
    int32_t (COHAVORA_PLUGIN_CALL *register_inference_provider)(
        const struct cohavora_inference_provider_v1* desc,
        void* host_ctx);
    void (COHAVORA_PLUGIN_CALL *report_stage_timing_us)(
        const char* plugin_id,
        const char* stage_name,
        uint64_t elapsed_us,
        void* host_ctx);
    void* host_ctx;
} cohavora_plugin_host_api_v1;

typedef struct cohavora_plugin_module_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    const char* plugin_id;
    const char* version;
    uint32_t capabilities_mask;
    uint32_t reserved;
    int32_t (COHAVORA_PLUGIN_CALL *initialize)(
        const struct cohavora_plugin_host_api_v1* host,
        void* module_ctx);
    void (COHAVORA_PLUGIN_CALL *shutdown)(void* module_ctx);
    void* module_ctx;
} cohavora_plugin_module_v1;
#pragma pack(pop)

typedef int32_t (COHAVORA_PLUGIN_CALL *cohavora_plugin_entry_v1_fn)(
    uint32_t requested_abi,
    const cohavora_plugin_host_api_v1* host,
    cohavora_plugin_module_v1* out_module);

COHAVORA_PLUGIN_EXPORT int32_t COHAVORA_PLUGIN_CALL cohavora_plugin_entry_v1(
    uint32_t requested_abi,
    const cohavora_plugin_host_api_v1* host,
    cohavora_plugin_module_v1* out_module);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_PLUGIN_API_H */
