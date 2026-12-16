// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef LIVEKIT_RENDER_BACKEND_DX11_PRESENTATION_H
#define LIVEKIT_RENDER_BACKEND_DX11_PRESENTATION_H

#include "render_backend_api.h"

#define LK_RENDER_EXT_DX11_PRESENTATION UINT32_C(5)
#define LK_RENDER_DX11_PRESENTATION_V1 UINT32_C(1)

#define LK_RENDER_DX11_SWAP_DISCARD UINT32_C(0)
#define LK_RENDER_DX11_SWAP_FLIP_DISCARD UINT32_C(1)
#define LK_RENDER_DX11_SWAP_FLIP_SEQUENTIAL UINT32_C(2)

#ifdef __cplusplus
extern "C" {
#endif

#pragma pack(push, 8)
/* Optional owner-thread presentation telemetry extension.
 * Never exposes IDXGISwapChain* across the module ABI boundary. */
typedef struct lk_render_dx11_present_info_v1 {
    uint32_t struct_size;
    uint32_t present_count;    /* 0 if occluded or unavailable */
    int32_t present_hr;        /* HRESULT returned by IDXGISwapChain::Present */
    uint32_t reserved;
    int64_t draw_submit_us;    /* -1 if unavailable */
    int64_t present_block_us;  /* -1 if unavailable */
} lk_render_dx11_present_info_v1;

typedef struct lk_render_dx11_frame_stats_v1 {
    uint32_t struct_size;
    uint32_t present_count;
    uint32_t present_refresh_count;
    uint32_t sync_refresh_count;
    int32_t query_hr;          /* HRESULT returned by GetFrameStatistics */
    uint32_t reserved;
    int64_t sync_us;           /* QPC converted to steady_clock us; 0 if query_hr != S_OK */
} lk_render_dx11_frame_stats_v1;

typedef struct lk_render_dx11_presentation_api_v1 {
    uint32_t struct_size;
    uint32_t swap_model;                /* Active LK_RENDER_DX11_SWAP_* */
    uint32_t requested_swap_model;      /* Requested LK_RENDER_DX11_SWAP_* */
    uint32_t supports_frame_statistics; /* 1 for FLIP_*, 0 for DISCARD */
    lk_render_device* device;
    lk_render_result (LK_RENDER_CALL *get_last_present)(
        lk_render_device*, lk_render_dx11_present_info_v1*);
    lk_render_result (LK_RENDER_CALL *poll_frame_statistics)(
        lk_render_device*, lk_render_dx11_frame_stats_v1*);
} lk_render_dx11_presentation_api_v1;
#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif
