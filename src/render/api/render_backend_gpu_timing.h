// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef LIVEKIT_RENDER_BACKEND_GPU_TIMING_H
#define LIVEKIT_RENDER_BACKEND_GPU_TIMING_H

#include "render_backend_api.h"

#define LK_RENDER_EXT_GPU_TIMING UINT32_C(6)
#define LK_RENDER_GPU_TIMING_V1 UINT32_C(1)

#ifdef __cplusplus
extern "C" {
#endif

#pragma pack(push, 8)
/* Optional owner-thread asynchronous GPU execution timing extension.
 * Uses bounded ring queries and non-blocking readback; never stalls or flushes.
 * No driver or native GPU object pointers cross the module ABI boundary. */
typedef struct lk_render_gpu_timing_sample_v1 {
    uint32_t struct_size;
    uint32_t valid;          /* 1 if a completed slot was popped; 0 otherwise */
    uint32_t disjoint;       /* 1 if GPU frequency discontinuity invalidated sample */
    uint32_t reserved;
    uint64_t frame_seq;      /* Monotonic render sequence assigned by backend */
    int64_t gpu_exec_us;     /* Pure GPU draw execution time in microseconds; -1 if unavailable */
} lk_render_gpu_timing_sample_v1;

typedef struct lk_render_gpu_timing_api_v1 {
    uint32_t struct_size;
    uint32_t supported;      /* 1 if backend driver supports asynchronous GPU timestamp queries */
    lk_render_device* device;
    lk_render_result (LK_RENDER_CALL *set_enabled)(lk_render_device*, uint32_t enabled);
    lk_render_result (LK_RENDER_CALL *poll_timing)(
        lk_render_device*, lk_render_gpu_timing_sample_v1* out_sample);
} lk_render_gpu_timing_api_v1;
#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif
