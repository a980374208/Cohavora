// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_DANMAKU_POLL_C_H
#define COHAVORA_DANMAKU_POLL_C_H

#include <stddef.h>
#include <stdint.h>

#include "cohavora_kernel_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COHAVORA_DANMAKU_FIRE_TOPIC    "cohavora.danmaku.v1.fire"
#define COHAVORA_DANMAKU_POLICY_TOPIC  "cohavora.danmaku.v1.policy"
#define COHAVORA_POLL_CAST_RPC         "cohavora.poll.v1.cast"
#define COHAVORA_POLL_MANAGE_RPC       "cohavora.poll.v1.manage"
#define COHAVORA_POLL_SYNC_RPC         "cohavora.poll.v1.sync"
#define COHAVORA_POLL_STATE_TOPIC      "cohavora.poll.v1.state"
#define COHAVORA_POLL_DISCOVER_TOPIC   "cohavora.poll.v1.discover"

typedef enum cohavora_danmaku_style {
    COHAVORA_DANMAKU_STYLE_SCROLL = 0,
    COHAVORA_DANMAKU_STYLE_TOP_PINNED = 1
} cohavora_danmaku_style;

typedef enum cohavora_danmaku_size_tier {
    COHAVORA_DANMAKU_SIZE_NORMAL = 0,
    COHAVORA_DANMAKU_SIZE_LARGE = 1
} cohavora_danmaku_size_tier;

typedef enum cohavora_poll_export_format {
    COHAVORA_POLL_EXPORT_JSON = 0,
    COHAVORA_POLL_EXPORT_CSV = 1
} cohavora_poll_export_format;

typedef enum cohavora_poll_manage_action {
    COHAVORA_POLL_ACTION_CLOSE = 0,
    COHAVORA_POLL_ACTION_PUBLISH = 1,
    COHAVORA_POLL_ACTION_UNPUBLISH = 2,
    COHAVORA_POLL_ACTION_CANCEL = 3,
    COHAVORA_POLL_ACTION_ARCHIVE = 4
} cohavora_poll_manage_action;

#pragma pack(push, 8)
typedef struct cohavora_danmaku_config {
    uint32_t struct_size;
    uint8_t local_is_host;
    uint8_t local_is_cohost;
    uint8_t local_visible;
    uint8_t reserved;
    const char* local_identity;
    const char* local_display_name;
    const char* host_identity;
} cohavora_danmaku_config;

typedef struct cohavora_danmaku_viewport {
    uint32_t struct_size;
    uint32_t width_px;
    uint32_t height_px;
    uint32_t track_count;
    uint32_t safe_top_inset_px;
    uint32_t duration_ms;
} cohavora_danmaku_viewport;

typedef struct cohavora_danmaku_send_input {
    uint32_t struct_size;
    int32_t style; /* cohavora_danmaku_style */
    int32_t color_index;
    int32_t size_tier; /* cohavora_danmaku_size_tier */
    const char* text;
} cohavora_danmaku_send_input;

typedef struct cohavora_danmaku_launched_item {
    uint32_t struct_size;
    int32_t track_index;
    int64_t start_time_ms;
    uint32_t duration_ms;
    float speed_px_per_sec;
    float estimated_width_px;
    int32_t color_index;
    int32_t size_tier; /* cohavora_danmaku_size_tier */
    int32_t style; /* cohavora_danmaku_style */
    uint8_t is_local;
    uint8_t reserved[7];
    const char* id;
    const char* sender_identity;
    const char* sender_name;
    const char* text;
} cohavora_danmaku_launched_item;

typedef struct cohavora_danmaku_callbacks {
    uint32_t struct_size;
    uint32_t reserved;
    void* user_data;
    void (*on_item_launched)(
        const cohavora_danmaku_launched_item* item,
        void* user_data);
    void (*on_policy_changed)(
        uint8_t enabled,
        uint8_t host_only,
        uint64_t epoch,
        uint64_t revision,
        void* user_data);
} cohavora_danmaku_callbacks;

typedef struct cohavora_poll_config {
    uint32_t struct_size;
    uint8_t local_is_host;
    uint8_t local_is_cohost;
    uint8_t reserved[2];
    const char* room_sid;
    const char* local_identity;
    const char* host_identity;
} cohavora_poll_config;

typedef struct cohavora_poll_callbacks {
    uint32_t struct_size;
    uint32_t reserved;
    void* user_data;
    void (*on_state_json)(
        const char* state_json,
        uint64_t revision,
        void* user_data);
    void (*on_authority_changed)(
        const char* host_identity,
        uint8_t local_is_authority,
        void* user_data);
} cohavora_poll_callbacks;
#pragma pack(pop)

typedef void (*cohavora_poll_action_done_fn)(
    cohavora_status status,
    const char* poll_id,
    const char* safe_detail,
    void* user_data);

typedef void (*cohavora_poll_detail_done_fn)(
    cohavora_status status,
    const char* poll_id,
    const char* detail_json,
    const char* safe_detail,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_configure(
    cohavora_room* room,
    const cohavora_danmaku_config* config,
    const cohavora_danmaku_callbacks* callbacks);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_update_viewport(
    cohavora_room* room,
    const cohavora_danmaku_viewport* viewport);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_send(
    cohavora_room* room,
    const cohavora_danmaku_send_input* input,
    int32_t* out_retry_after_ms);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_set_policy(
    cohavora_room* room,
    uint8_t enabled,
    uint8_t host_only);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_set_local_visible(
    cohavora_room* room,
    uint8_t visible);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_on_local_chat(
    cohavora_room* room,
    const char* message_id,
    const char* text);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_danmaku_set_authority(
    cohavora_room* room,
    const char* host_identity,
    uint8_t local_is_cohost);

COHAVORA_KERNEL_C_API void cohavora_room_danmaku_retire(
    cohavora_room* room);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_configure(
    cohavora_room* room,
    const cohavora_poll_config* config,
    const cohavora_poll_callbacks* callbacks);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_set_authority(
    cohavora_room* room,
    const char* host_identity,
    uint8_t local_is_cohost);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_create_async(
    cohavora_room* room,
    const char* create_json,
    cohavora_poll_action_done_fn on_done,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_cast_vote_async(
    cohavora_room* room,
    const char* poll_id,
    const int32_t* option_indices,
    size_t count,
    cohavora_poll_action_done_fn on_done,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_manage_async(
    cohavora_room* room,
    const char* poll_id,
    int32_t action_kind, /* cohavora_poll_manage_action */
    cohavora_poll_action_done_fn on_done,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_request_detail_async(
    cohavora_room* room,
    const char* poll_id,
    cohavora_poll_detail_done_fn on_done,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_request_detail_page_async(
    cohavora_room* room,
    const char* poll_id,
    uint32_t offset, /* 0 for the first page, then detail_next_offset from the previous response */
    cohavora_poll_detail_done_fn on_done,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_poll_export_snapshot(
    cohavora_room* room,
    const char* poll_id,
    int32_t format, /* cohavora_poll_export_format */
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_KERNEL_C_API void cohavora_room_poll_retire(
    cohavora_room* room);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_DANMAKU_POLL_C_H */
