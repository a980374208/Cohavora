// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_MEDIA_EFFECT_C_H
#define COHAVORA_MEDIA_EFFECT_C_H

#include <stddef.h>
#include <stdint.h>

#include "cohavora_kernel_c.h"
#include "../plugin/api/cohavora_audio_effect_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cohavora_audio_ns_mode {
    COHAVORA_AUDIO_NS_OFF = 0,
    COHAVORA_AUDIO_NS_STANDARD = 1,
    COHAVORA_AUDIO_NS_AI_ENHANCED = 2
} cohavora_audio_ns_mode;

typedef enum cohavora_audio_ns_backend {
    COHAVORA_AUDIO_NS_BACKEND_DISABLED = 0,
    COHAVORA_AUDIO_NS_BACKEND_WEBRTC_HIGH = 1,
    COHAVORA_AUDIO_NS_BACKEND_WEBRTC_FALLBACK = 2,
    COHAVORA_AUDIO_NS_BACKEND_AI_PLUGIN = 3
} cohavora_audio_ns_backend;

#pragma pack(push, 8)
typedef struct cohavora_audio_uplink_diagnostics {
    uint32_t struct_size;
    int32_t active_ns_backend; /* cohavora_audio_ns_backend */
    uint64_t frames_processed;
    uint64_t frames_failed;
    uint64_t frames_bypassed;
    uint64_t lock_wait_p50_us;
    uint64_t lock_wait_p99_us;
    uint64_t lock_wait_max_us;
    uint64_t frame_time_p50_us;
    uint64_t frame_time_p99_us;
    uint64_t frame_time_max_us;
    uint64_t aux_sink_p50_us;
    uint64_t aux_sink_p99_us;
    uint64_t aux_sink_max_us;
    uint64_t plugin_errors;
    uint8_t plugin_faulted;
    uint8_t reserved[7];
} cohavora_audio_uplink_diagnostics;
#pragma pack(pop)

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_register_pack_dir(
    cohavora_kernel_runtime* runtime,
    const char* dir_path);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_import_chvpack(
    cohavora_kernel_runtime* runtime,
    const char* chvpack_path,
    uint8_t require_e2ee_signature,
    char* out_pack_id,
    size_t out_cap);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_list_catalog_json(
    cohavora_kernel_runtime* runtime,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_get_schema_json(
    cohavora_kernel_runtime* runtime,
    const char* plugin_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_set_active(
    cohavora_kernel_runtime* runtime,
    const char* plugin_id,
    uint8_t active,
    uint8_t e2ee_required);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_set_e2ee_required(
    cohavora_kernel_runtime* runtime,
    uint8_t e2ee_required);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_set_inference_runtime_dirs(
    cohavora_kernel_runtime* runtime,
    const char* search_dirs);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_set_config_json(
    cohavora_kernel_runtime* runtime,
    const char* config_json);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_get_config_json(
    cohavora_kernel_runtime* runtime,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_attach_source(
    cohavora_kernel_runtime* runtime,
    cohavora_video_source* source);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_detach_source(
    cohavora_kernel_runtime* runtime,
    cohavora_video_source* source);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_configure_pack_download(
    cohavora_kernel_runtime* runtime,
    const char* pack_id,
    const char* download_url,
    const char* dest_chvpack_path);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_trigger_pack_download(
    cohavora_kernel_runtime* runtime,
    const char* pack_id);

typedef int32_t (*cohavora_pack_download_cancel_check_fn)(void* cancel_ctx);
typedef int32_t (*cohavora_pack_download_handler_fn)(
    const char* download_url,
    const char* dest_path,
    cohavora_pack_download_cancel_check_fn is_cancelled,
    void* cancel_ctx,
    char* err_buf,
    size_t err_cap,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_media_plugin_set_pack_download_handler(
    cohavora_pack_download_handler_fn handler,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_set_background_rgba(
    cohavora_kernel_runtime* runtime,
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes,
    const char* source_key);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_set_lut_rgba(
    cohavora_kernel_runtime* runtime,
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_effect_get_diagnostics_json(
    cohavora_kernel_runtime* runtime,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_KERNEL_C_API cohavora_status cohavora_audio_denoise_set_mode(
    cohavora_audio_source* source,
    int32_t mode, /* cohavora_audio_ns_mode */
    const char* plugin_id,
    const char* options_json);

COHAVORA_KERNEL_C_API cohavora_status cohavora_audio_denoise_get_3a_directive(
    const cohavora_audio_source* source,
    cohavora_platform_3a_directive* out_directive);

COHAVORA_KERNEL_C_API cohavora_status cohavora_audio_source_get_diagnostics(
    const cohavora_audio_source* source,
    cohavora_audio_uplink_diagnostics* out_diag);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_MEDIA_EFFECT_C_H */
