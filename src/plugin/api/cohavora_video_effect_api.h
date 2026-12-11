// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_VIDEO_EFFECT_API_H
#define COHAVORA_VIDEO_EFFECT_API_H

#include <stddef.h>
#include <stdint.h>

#include "cohavora_plugin_api.h"
#include "../../render/api/render_native_frame_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COHAVORA_VIDEO_EFFECT_CAP_CPU_I420      (UINT32_C(1) << 0)
#define COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12      (UINT32_C(1) << 1)
#define COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA      (UINT32_C(1) << 2)
#define COHAVORA_VIDEO_EFFECT_CAP_DX11_NATIVE   (UINT32_C(1) << 3)
#define COHAVORA_VIDEO_EFFECT_CAP_GLES3_NATIVE  (UINT32_C(1) << 4)
#define COHAVORA_VIDEO_EFFECT_CAP_DMABUF_NATIVE (UINT32_C(1) << 5)
#define COHAVORA_VIDEO_EFFECT_CAP_METAL_NATIVE  (UINT32_C(1) << 6)

#pragma pack(push, 8)
typedef struct cohavora_video_cpu_plane_v1 {
    uint8_t* data;
    uint32_t stride_bytes;
    uint32_t width_samples;
    uint32_t height_samples;
    uint32_t reserved;
} cohavora_video_cpu_plane_v1;

typedef struct cohavora_video_cpu_frame_v1 {
    uint32_t struct_size;
    uint32_t format_cap; /* COHAVORA_VIDEO_EFFECT_CAP_CPU_* */
    uint32_t width;
    uint32_t height;
    uint32_t rotation_degrees;
    uint32_t plane_count;
    int64_t timestamp_us;
    cohavora_video_cpu_plane_v1 planes[3];
} cohavora_video_cpu_frame_v1;

typedef struct cohavora_video_effect_descriptor_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    const char* plugin_id;
    uint32_t supported_frame_caps;
    uint32_t reserved;
    void* descriptor_ctx;
    int32_t (COHAVORA_PLUGIN_CALL *create_instance)(
        const char* options_json,
        void** out_instance,
        void* descriptor_ctx);
    void (COHAVORA_PLUGIN_CALL *destroy_instance)(void* instance);
    int32_t (COHAVORA_PLUGIN_CALL *activate)(void* instance);
    void (COHAVORA_PLUGIN_CALL *deactivate)(void* instance);
    int32_t (COHAVORA_PLUGIN_CALL *process_native_frame)(
        void* instance,
        const lk_native_frame_descriptor* in_frame,
        lk_native_frame_descriptor* out_frame);
    int32_t (COHAVORA_PLUGIN_CALL *process_cpu_frame)(
        void* instance,
        const cohavora_video_cpu_frame_v1* in_frame,
        cohavora_video_cpu_frame_v1* out_frame);
    int32_t (COHAVORA_PLUGIN_CALL *get_parameters_schema_json)(
        void* instance,
        char* out_buf,
        size_t out_cap,
        size_t* out_len);
    int32_t (COHAVORA_PLUGIN_CALL *update_parameters_json)(
        void* instance,
        const char* params_json);
    void (COHAVORA_PLUGIN_CALL *reset)(void* instance);
} cohavora_video_effect_descriptor_v1;
#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_VIDEO_EFFECT_API_H */
