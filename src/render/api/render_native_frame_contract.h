// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef LIVEKIT_RENDER_NATIVE_FRAME_CONTRACT_H
#define LIVEKIT_RENDER_NATIVE_FRAME_CONTRACT_H

#include <stddef.h>
#include <stdint.h>

/*
 * Cross-platform native video frame ownership & synchronization contract.
 *
 * Strictly pure C11 (zero Win32, DX11, Metal, Android, Linux or Qt headers).
 *
 * Ownership & Synchronization Invariants (applies to LOCAL_PREVIEW,
 * ENCODE_INPUT and REMOTE_DECODE):
 * 1. Producer signals `ready_sync` (if native) before handing `native_handle`
 *    to any consumer.
 * 2. Consumer retains the underlying allocation only until it invokes
 *    `release_fn(release_owner, &retirement_sync)`. Reusing or recycling the
 *    producer slot/surface BEFORE `retirement_sync` completes is forbidden.
 * 3. If a consumer fails to provide a valid `retirement_sync` (where required
 *    for shared GPU buffers), the producer MUST retire/discard that surface
 *    rather than overwrite it in place.
 * 4. Retention is strictly bounded per path (see `lk_native_frame_budget_contract`).
 * 5. Normal paths never perform synchronous GPU readback on capture, callback,
 *    or UI/render threads. CPU mapping / readback (`ToI420`/`ToNV12`) runs
 *    only on bounded worker threads when falling back or serving CPU sinks.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define LK_NATIVE_FRAME_CONTRACT_V1 UINT32_C(1)

typedef enum lk_native_frame_kind {
    LK_NATIVE_FRAME_CPU_I420 = 1,
    LK_NATIVE_FRAME_CPU_NV12 = 2,
    LK_NATIVE_FRAME_DX11_SHARED_NV12 = 3,
    LK_NATIVE_FRAME_METAL_CVPIXELBUFFER = 4,
    LK_NATIVE_FRAME_LINUX_DMABUF = 5,
    LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER = 6,
    LK_NATIVE_FRAME_OHOS_NATIVEBUFFER = 7
} lk_native_frame_kind;

typedef enum lk_native_sync_kind {
    LK_NATIVE_SYNC_NONE = 0,
    LK_NATIVE_SYNC_DX11_FENCE = 1,
    LK_NATIVE_SYNC_METAL_SHARED_EVENT = 2,
    LK_NATIVE_SYNC_POSIX_SYNC_FD = 3,
    LK_NATIVE_SYNC_EGL_SYNC = 4
} lk_native_sync_kind;

typedef enum lk_native_frame_path {
    LK_NATIVE_PATH_LOCAL_PREVIEW = 1,
    LK_NATIVE_PATH_ENCODE_INPUT = 2,
    LK_NATIVE_PATH_REMOTE_DECODE = 3
} lk_native_frame_path;

#pragma pack(push, 8)
typedef struct lk_native_sync_token {
    uint32_t struct_size;
    uint32_t sync_kind; /* lk_native_sync_kind */
    uint64_t value;
    uintptr_t handle;
    int32_t fd;
    uint32_t reserved;
} lk_native_sync_token;

typedef struct lk_native_frame_budget_contract {
    uint32_t struct_size;
    uint32_t path; /* lk_native_frame_path */
    uint32_t max_pool_slots;
    uint32_t max_retained_per_binding;
    uint32_t max_concurrent_leases;
    uint32_t reserved;
    uint64_t max_global_retained_bytes;
    uint8_t cpu_map_on_worker_only;
    uint8_t allows_gpu_readback_on_normal_path;
    uint8_t padding[6];
} lk_native_frame_budget_contract;

typedef void (*lk_native_frame_release_fn)(
    void* owner,
    const lk_native_sync_token* retirement_sync);

typedef struct lk_native_frame_descriptor {
    uint32_t struct_size;
    uint32_t frame_kind; /* lk_native_frame_kind */
    uint32_t path;       /* lk_native_frame_path */
    uint32_t width;
    uint32_t height;
    uint32_t rotation_degrees;
    uint32_t color_matrix; /* Mirrors LK_RENDER_MATRIX_* */
    uint32_t color_range;  /* Mirrors LK_RENDER_RANGE_* */
    int64_t timestamp_us;
    uint64_t allocation_id;
    uint32_t adapter_luid_low;
    int32_t adapter_luid_high;
    uintptr_t native_handle;
    lk_native_sync_token ready_sync;
    lk_native_frame_release_fn release_fn;
    void* release_owner;
} lk_native_frame_descriptor;
#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* LIVEKIT_RENDER_NATIVE_FRAME_CONTRACT_H */
