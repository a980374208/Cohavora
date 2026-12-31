// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_KERNEL_C_H
#define COHAVORA_KERNEL_C_H

#include <stddef.h>
#include <stdint.h>

#include "render/api/render_native_frame_contract.h"

#if defined(COHAVORA_KERNEL_C_SHARED)
#if defined(_WIN32) || defined(__CYGWIN__)
#if defined(COHAVORA_KERNEL_C_EXPORTS)
#define COHAVORA_KERNEL_C_API __declspec(dllexport)
#else
#define COHAVORA_KERNEL_C_API __declspec(dllimport)
#endif
#else
#define COHAVORA_KERNEL_C_API __attribute__((visibility("default")))
#endif
#else
#define COHAVORA_KERNEL_C_API
#endif

/*
 * cohavora_kernel_c ABI v4 (tag "v4").
 * Adds #pragma pack(push, 8) zero-copy Direct Buffer hot-stream views
 * (telemetry, audio-level slots, whiteboard cursor) and FlatBuffers composite events.
 * Verified across desktop, Android JNI, OHOS NAPI, and dual LLP64/LP64 static layout assertions.
 */
#define COHAVORA_KERNEL_C_ABI_VERSION UINT32_C(4)
#define COHAVORA_KERNEL_C_ABI_TAG "v4"

#define COHAVORA_CAP_E2EE_CONTROLLED_RECOVERY (UINT64_C(1) << 0)
#define COHAVORA_CAP_VIEWPORT_MEDIA_PLAN      (UINT64_C(1) << 1)
#define COHAVORA_CAP_WHITEBOARD_V1            (UINT64_C(1) << 2)
#define COHAVORA_CAP_CHAT_ATTACHMENTS         (UINT64_C(1) << 3)
#define COHAVORA_CAP_NATIVE_VIDEO_PUSH        (UINT64_C(1) << 4)
#define COHAVORA_CAP_HW_VIDEOTOOLBOX          (UINT64_C(1) << 5)
#define COHAVORA_CAP_HW_OHOS_AVCODEC          (UINT64_C(1) << 6)
#define COHAVORA_CAP_SAMPLED_FRAME_TRACE_V1   (UINT64_C(1) << 7)
#define COHAVORA_CAP_DIRECT_BUFFER_V4         (UINT64_C(1) << 8)
#define COHAVORA_CAP_FLATBUFFERS_EVENTS_V4    (UINT64_C(1) << 9)

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cohavora_kernel_runtime cohavora_kernel_runtime;
typedef struct cohavora_room cohavora_room;
typedef struct cohavora_video_source cohavora_video_source;
typedef struct cohavora_audio_source cohavora_audio_source;
typedef struct cohavora_video_frame cohavora_video_frame;
typedef struct cohavora_local_data_track cohavora_local_data_track;
typedef struct cohavora_remote_data_track_stream cohavora_remote_data_track_stream;
typedef struct cohavora_token_source cohavora_token_source;
typedef struct cohavora_automation_ws_server cohavora_automation_ws_server;
typedef struct cohavora_automation_ws_request cohavora_automation_ws_request;
struct cohavora_recorder;

typedef enum cohavora_status {
    COHAVORA_STATUS_OK = 0,
    COHAVORA_STATUS_INVALID_ARGUMENT = 1,
    COHAVORA_STATUS_INVALID_STATE = 2,
    COHAVORA_STATUS_INIT_FAILED = 3,
    COHAVORA_STATUS_TLS_POLICY_INVALID = 4,
    COHAVORA_STATUS_CONNECT_FAILED = 5,
    COHAVORA_STATUS_DISCONNECTED = 6,
    COHAVORA_STATUS_CANCELLED = 7,
    COHAVORA_STATUS_BUFFER_TOO_SMALL = 8,
    COHAVORA_STATUS_INTERNAL_ERROR = 9,
    COHAVORA_STATUS_E2EE_UNAVAILABLE = 10,
    COHAVORA_STATUS_E2EE_FAILED = 11,
    COHAVORA_STATUS_TIMEOUT = 12,
    COHAVORA_STATUS_UNSUPPORTED = 13,
    COHAVORA_STATUS_QUEUE_FULL = 14,
    COHAVORA_STATUS_NOT_FOUND = 15,
    COHAVORA_STATUS_RPC_ERROR = 16
} cohavora_status;

typedef enum cohavora_connection_state {
    COHAVORA_CONNECTION_DISCONNECTED = 0,
    COHAVORA_CONNECTION_CONNECTING = 1,
    COHAVORA_CONNECTION_CONNECTED = 2,
    COHAVORA_CONNECTION_RECONNECTING = 3
} cohavora_connection_state;

typedef enum cohavora_whiteboard_state {
    COHAVORA_WHITEBOARD_SYNCHRONIZING = 0,
    COHAVORA_WHITEBOARD_READY = 1,
    COHAVORA_WHITEBOARD_READ_ONLY = 2,
    COHAVORA_WHITEBOARD_FROZEN = 3,
    COHAVORA_WHITEBOARD_RETIRED = 4
} cohavora_whiteboard_state;

typedef enum cohavora_whiteboard_object_kind {
    COHAVORA_WB_OBJECT_PEN = 0,
    COHAVORA_WB_OBJECT_HIGHLIGHTER = 1,
    COHAVORA_WB_OBJECT_LINE = 2,
    COHAVORA_WB_OBJECT_RECTANGLE = 3,
    COHAVORA_WB_OBJECT_ELLIPSE = 4,
    COHAVORA_WB_OBJECT_ARROW = 5,
    COHAVORA_WB_OBJECT_TEXT = 6
} cohavora_whiteboard_object_kind;

typedef enum cohavora_whiteboard_command_kind {
    COHAVORA_WB_CMD_ADD = 0,
    COHAVORA_WB_CMD_ERASE = 1,
    COHAVORA_WB_CMD_UNDO = 2,
    COHAVORA_WB_CMD_REDO = 3,
    COHAVORA_WB_CMD_CLEAR = 4,
    COHAVORA_WB_CMD_ADD_PAGE = 5,
    COHAVORA_WB_CMD_SELECT_PAGE = 6
} cohavora_whiteboard_command_kind;

typedef enum cohavora_tls_trust_mode {
    COHAVORA_TLS_TRUST_SYSTEM_DEFAULT = 0,
    COHAVORA_TLS_TRUST_PEM_BUNDLE = 1,
    COHAVORA_TLS_TRUST_HOST_CALLBACK = 2
} cohavora_tls_trust_mode;

typedef enum cohavora_pixel_format {
    COHAVORA_PIXEL_FORMAT_I420 = 1,
    COHAVORA_PIXEL_FORMAT_NV12 = 2,
    COHAVORA_PIXEL_FORMAT_RGBA = 3,
    COHAVORA_PIXEL_FORMAT_BGRA = 4,
    COHAVORA_PIXEL_FORMAT_NATIVE = 5
} cohavora_pixel_format;

typedef enum cohavora_track_kind {
    COHAVORA_TRACK_KIND_UNKNOWN = 0,
    COHAVORA_TRACK_KIND_AUDIO = 1,
    COHAVORA_TRACK_KIND_VIDEO = 2
} cohavora_track_kind;

typedef enum cohavora_track_source {
    COHAVORA_TRACK_SOURCE_UNKNOWN = 0,
    COHAVORA_TRACK_SOURCE_CAMERA = 1,
    COHAVORA_TRACK_SOURCE_MICROPHONE = 2,
    COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO = 3,
    COHAVORA_TRACK_SOURCE_SCREEN_SHARE_AUDIO = 4
} cohavora_track_source;

typedef enum cohavora_e2ee_encryption_type {
    COHAVORA_E2EE_ENCRYPTION_NONE = 0,
    COHAVORA_E2EE_ENCRYPTION_GCM = 1,
    COHAVORA_E2EE_ENCRYPTION_CUSTOM = 2
} cohavora_e2ee_encryption_type;

typedef enum cohavora_e2ee_state {
    COHAVORA_E2EE_STATE_NEW = 0,
    COHAVORA_E2EE_STATE_OK = 1,
    COHAVORA_E2EE_STATE_ENCRYPTION_FAILED = 2,
    COHAVORA_E2EE_STATE_DECRYPTION_FAILED = 3,
    COHAVORA_E2EE_STATE_MISSING_KEY = 4,
    COHAVORA_E2EE_STATE_INTERNAL_ERROR = 5,
    COHAVORA_E2EE_STATE_KEY_RATCHETED = 6
} cohavora_e2ee_state;

typedef enum cohavora_video_layout_mode {
    COHAVORA_VIDEO_LAYOUT_AUTO = 0,
    COHAVORA_VIDEO_LAYOUT_GRID = 1,
    COHAVORA_VIDEO_LAYOUT_SPEAKER = 2,
    COHAVORA_VIDEO_LAYOUT_PIP = 3
} cohavora_video_layout_mode;

typedef enum cohavora_speaker_layout {
    COHAVORA_SPEAKER_LAYOUT_RIGHT = 0,
    COHAVORA_SPEAKER_LAYOUT_TOP = 1,
    COHAVORA_SPEAKER_LAYOUT_TOP_LEFT = 2,
    COHAVORA_SPEAKER_LAYOUT_BOTTOM_LEFT = 3,
    COHAVORA_SPEAKER_LAYOUT_FLOATING = 4
} cohavora_speaker_layout;

typedef enum cohavora_stage_content {
    COHAVORA_STAGE_CONTENT_VIDEO = 0,
    COHAVORA_STAGE_CONTENT_WHITEBOARD = 1
} cohavora_stage_content;

typedef enum cohavora_local_video_target {
    COHAVORA_LOCAL_VIDEO_NONE = 0,
    COHAVORA_LOCAL_VIDEO_CAMERA = 1,
    COHAVORA_LOCAL_VIDEO_SCREEN_SHARE = 2
} cohavora_local_video_target;

typedef enum cohavora_video_quality_tier {
    COHAVORA_VIDEO_QUALITY_NONE = 0,
    COHAVORA_VIDEO_QUALITY_P180 = 1,
    COHAVORA_VIDEO_QUALITY_P360 = 2,
    COHAVORA_VIDEO_QUALITY_P720 = 3,
    COHAVORA_VIDEO_QUALITY_P1080 = 4,
    COHAVORA_VIDEO_QUALITY_P1440 = 5,
    COHAVORA_VIDEO_QUALITY_P2160 = 6
} cohavora_video_quality_tier;

typedef enum cohavora_video_seat_role {
    COHAVORA_VIDEO_SEAT_GRID = 0,
    COHAVORA_VIDEO_SEAT_MAIN = 1,
    COHAVORA_VIDEO_SEAT_SIDEBAR = 2,
    COHAVORA_VIDEO_SEAT_PIP = 3
} cohavora_video_seat_role;

typedef enum cohavora_control_rejection_reason {
    COHAVORA_CONTROL_REJECTION_NONE = 0,
    COHAVORA_CONTROL_REJECTION_STALE_SESSION = 1,
    COHAVORA_CONTROL_REJECTION_STALE_ROOM_GENERATION = 2,
    COHAVORA_CONTROL_REJECTION_STALE_CATALOG = 3,
    COHAVORA_CONTROL_REJECTION_STALE_POLICY = 4,
    COHAVORA_CONTROL_REJECTION_MISSING_PUBLICATION = 5,
    COHAVORA_CONTROL_REJECTION_PERMISSION_DENIED = 6,
    COHAVORA_CONTROL_REJECTION_RETIRED = 7,
    COHAVORA_CONTROL_REJECTION_INVALID_DEMAND = 8,
    COHAVORA_CONTROL_REJECTION_STALE_RECOVERY = 9
} cohavora_control_rejection_reason;

typedef enum cohavora_participant_kind {
    COHAVORA_PARTICIPANT_KIND_UNKNOWN = -1,
    COHAVORA_PARTICIPANT_KIND_STANDARD = 0,
    COHAVORA_PARTICIPANT_KIND_INGRESS = 1,
    COHAVORA_PARTICIPANT_KIND_EGRESS = 2,
    COHAVORA_PARTICIPANT_KIND_SIP = 3,
    COHAVORA_PARTICIPANT_KIND_AGENT = 4,
    COHAVORA_PARTICIPANT_KIND_CONNECTOR = 7,
    COHAVORA_PARTICIPANT_KIND_BRIDGE = 8
} cohavora_participant_kind;

typedef struct cohavora_track_target {
    const char* participant_identity;
    const char* publication_sid;
    int32_t preferred_source; /* cohavora_track_source */
} cohavora_track_target;

typedef struct cohavora_detached_share_viewport {
    uint8_t active;
    uint8_t visible;
    uint8_t minimized;
    int32_t width;
    int32_t height;
    double device_pixel_ratio;
    cohavora_track_target track;
} cohavora_detached_share_viewport;

typedef struct cohavora_remote_media_plan_config {
    uint32_t struct_size;
    uint32_t video_budget;
    uint32_t default_grid_page_size;
    uint32_t sidebar_limit;
    uint32_t coalesce_window_ms;
} cohavora_remote_media_plan_config;

typedef struct cohavora_viewport_intent {
    uint32_t struct_size;
    uint64_t view_revision;
    int32_t layout_mode;          /* cohavora_video_layout_mode */
    int32_t speaker_layout;       /* cohavora_speaker_layout */
    int32_t stage_content;        /* cohavora_stage_content */
    uint32_t page;
    uint32_t page_size;
    int32_t stage_width;
    int32_t stage_height;
    double device_pixel_ratio;
    uint8_t remote_video_enabled;
    uint8_t window_visible;
    uint8_t minimized;
    uint8_t speaking_only;
    uint8_t local_participant_present;
    uint8_t local_screen_share_present;
    int32_t pinned_local_target;  /* cohavora_local_video_target */
    cohavora_track_target pinned;
    cohavora_track_target selected_share;
    cohavora_detached_share_viewport detached_share;
} cohavora_viewport_intent;

typedef struct cohavora_planned_video_track {
    const char* participant_identity;
    const char* publication_sid;
    int32_t source;               /* cohavora_track_source */
    int32_t role;                 /* cohavora_video_seat_role */
    uint32_t width;
    uint32_t height;
    int32_t quality;              /* cohavora_video_quality_tier */
    uint32_t max_fps;
    uint32_t priority;
} cohavora_planned_video_track;

/*
 * Pointers inside cohavora_remote_media_plan_result / cohavora_remote_publication_view
 * are borrowed for the duration of the callback only.
 */
typedef struct cohavora_remote_media_plan_result {
    uint32_t struct_size;
    uint64_t native_room_generation;
    uint64_t catalog_revision;
    uint64_t policy_revision;
    uint64_t view_revision;
    uint32_t page;
    uint32_t page_count;
    int32_t effective_mode;       /* cohavora_video_layout_mode */
    uint8_t accepted;
    uint8_t pending_reconnect;
    uint8_t pending_send;
    int32_t rejection_reason;     /* cohavora_control_rejection_reason */
    const cohavora_planned_video_track* selected_video;
    size_t selected_video_count;
    size_t selected_audio_count;
} cohavora_remote_media_plan_result;

typedef struct cohavora_remote_publication_view {
    const char* participant_identity;
    const char* participant_name;
    const char* publication_sid;
    int32_t kind;                 /* cohavora_track_kind */
    int32_t source;               /* cohavora_track_source */
    uint8_t muted;
    uint8_t subscription_allowed;
    uint8_t media_available;
    uint32_t source_width;
    uint32_t source_height;
} cohavora_remote_publication_view;

typedef struct cohavora_remote_media_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_plan_applied)(
        const cohavora_remote_media_plan_result* result,
        void* user_data);
    void (*on_catalog_changed)(
        uint64_t native_room_generation,
        uint64_t catalog_revision,
        const cohavora_remote_publication_view* publications,
        size_t publication_count,
        void* user_data);
} cohavora_remote_media_callbacks;

/* Catalog v2 binds each publication to its original participant instance.
 * All views and strings are borrowed until on_catalog_changed returns. */
typedef struct cohavora_remote_publication_view_v2 {
    cohavora_remote_publication_view common;
    const char* participant_sid;
} cohavora_remote_publication_view_v2;

typedef struct cohavora_remote_media_callbacks_v2 {
    uint32_t struct_size;
    void* user_data;
    void (*on_plan_applied)(
        const cohavora_remote_media_plan_result* result,
        void* user_data);
    void (*on_catalog_changed)(
        uint64_t native_room_generation,
        uint64_t catalog_revision,
        const cohavora_remote_publication_view_v2* publications,
        size_t publication_count,
        void* user_data);
} cohavora_remote_media_callbacks_v2;

typedef struct cohavora_platform_identity {
    const char* os;
    const char* os_version;
    const char* device_model;
} cohavora_platform_identity;

/*
 * Host certificate-chain trust hook shared by WSS signaling and HTTPS discovery.
 * OpenSSL still verifies certificate validity windows and hostname/IP SAN matching
 * before invoking this callback. Returning 1 marks the chain trusted; any other
 * value fails closed.
 */
typedef int32_t (*cohavora_tls_verify_fn)(
    const char* hostname,
    const uint8_t* const* cert_ders,
    const size_t* cert_lens,
    size_t cert_count,
    void* user_data);

typedef struct cohavora_tls_trust_config {
    uint32_t struct_size;
    int32_t mode; /* cohavora_tls_trust_mode */
    const char* ca_pem;
    size_t ca_pem_len;
    cohavora_tls_verify_fn verify_fn;
    void* verify_user_data;
} cohavora_tls_trust_config;

typedef struct cohavora_kernel_config {
    uint32_t struct_size;
    cohavora_platform_identity platform_identity;
    cohavora_tls_trust_config tls_trust;
    uint8_t disable_webrtc_init;
} cohavora_kernel_config;

typedef void (*cohavora_completion_fn)(
    cohavora_status status,
    const char* safe_detail,
    void* user_data);

/* Participant strings are borrowed for the duration of the callback. */
typedef void (*cohavora_participant_visitor_v3_fn)(
    const char* identity, const char* name, uint8_t is_local,
    int32_t kind /* cohavora_participant_kind */,
    const char* sid, void* user_data);

typedef enum cohavora_ice_transport_type {
    COHAVORA_ICE_TRANSPORT_ALL = 0,
    COHAVORA_ICE_TRANSPORT_RELAY = 1,
    COHAVORA_ICE_TRANSPORT_NO_HOST = 2
} cohavora_ice_transport_type;

typedef enum cohavora_continual_gathering_policy {
    COHAVORA_GATHER_ONCE = 0,
    COHAVORA_GATHER_CONTINUALLY = 1
} cohavora_continual_gathering_policy;

typedef struct cohavora_ice_server {
    uint32_t struct_size;
    uint32_t url_count;
    const char* const* urls;
    const char* username;
    const char* credential;
} cohavora_ice_server;

typedef struct cohavora_rtc_config {
    uint32_t struct_size;
    uint32_t ice_server_count;
    const cohavora_ice_server* ice_servers;
    int32_t ice_transport_type;        /* cohavora_ice_transport_type */
    int32_t continual_gathering_policy; /* cohavora_continual_gathering_policy */
    uint8_t force_relay;
    uint8_t reserved[7];
} cohavora_rtc_config;

typedef struct cohavora_connect_options {
    uint32_t struct_size;
    const char* url;
    const char* token;
    uint32_t connect_timeout_ms;
    uint8_t auto_subscribe;
    uint8_t allow_insecure_transport;
    uint8_t signaling_only;
    uint8_t reserved_v1_pad; /* Explicit 4-byte alignment padding before extended flags */
    /* Extended fields (offset >= 32) */
    uint8_t adaptive_stream;
    uint8_t auto_subscribe_data_track;
    uint8_t has_extended_options;
    uint8_t enable_packet_trailer;
    uint8_t has_adaptive_stream;
    uint8_t has_auto_subscribe_data_track;
    uint8_t has_enable_packet_trailer;
    uint8_t reserved_ext[1];
    const cohavora_rtc_config* rtc_config;
} cohavora_connect_options;

typedef struct cohavora_room_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_connection_state_changed)(cohavora_connection_state state, void* user_data);
    void (*on_connected)(void* user_data);
    void (*on_disconnected)(int32_t reason_code, const char* safe_detail, void* user_data);
    void (*on_reconnecting)(void* user_data);
    void (*on_reconnected)(void* user_data);
    void (*on_error)(cohavora_status status, const char* safe_detail, void* user_data);
} cohavora_room_callbacks;

typedef struct cohavora_whiteboard_point {
    double x;
    double y;
} cohavora_whiteboard_point;

typedef struct cohavora_whiteboard_stroke {
    uint32_t struct_size;
    const char* command_id;
    const char* object_id;
    const char* page_id;
    uint64_t page_epoch;
    uint64_t interaction_epoch;
    /* Lower 24 bits hold 0xRRGGBB; upper alpha byte is ignored by the model. */
    uint32_t color_argb;
    double width;
    const cohavora_whiteboard_point* points;
    size_t point_count;
} cohavora_whiteboard_stroke;

/*
 * Pointers inside cohavora_whiteboard_projection are valid only for the duration
 * of the on_projection callback. Callers that retain values must copy them.
 */
typedef struct cohavora_whiteboard_projection {
    uint32_t struct_size;
    uint64_t sequence;
    int32_t state; /* cohavora_whiteboard_state */
    uint8_t can_edit;
    uint8_t can_admin;
    uint8_t has_content;
    const char* document_id;
    const char* local_identity;
    const char* authority_identity;
    const char* active_page_id;
    uint64_t active_page_epoch;
    uint64_t interaction_epoch;
    const char* snapshot_json;
    size_t snapshot_json_len;
    uint8_t locked;
    uint8_t writers_open;
} cohavora_whiteboard_projection;

typedef struct cohavora_whiteboard_config {
    uint32_t struct_size;
    const char* document_id;
    const char* local_identity;
    const char* authority_identity;
    uint32_t tick_interval_ms;
} cohavora_whiteboard_config;

typedef struct cohavora_whiteboard_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_projection)(const cohavora_whiteboard_projection* projection, void* user_data);
    void (*on_command_rejected)(const char* command_id, void* user_data);
} cohavora_whiteboard_callbacks;

typedef struct cohavora_whiteboard_command {
    uint32_t struct_size;
    int32_t command_kind; /* cohavora_whiteboard_command_kind */
    const char* command_id;
    const char* page_id;
    uint64_t page_epoch;
    uint64_t interaction_epoch;
    const char* target_id;
    const char* object_id;
    int32_t object_kind; /* cohavora_whiteboard_object_kind */
    uint32_t color_argb;
    double width;
    double font_size;
    const char* text;
    const cohavora_whiteboard_point* points;
    size_t point_count;
} cohavora_whiteboard_command;

typedef struct cohavora_room_stats_snapshot {
    uint32_t struct_size;
    int64_t timestamp_ms;
    double rtt_ms;
    double jitter_ms;
    double packet_loss_percent;
    uint64_t total_bytes_sent;
    uint64_t total_bytes_received;
    double available_outgoing_bitrate_bps;
    uint64_t inbound_packets_received;
    int64_t inbound_packets_lost;
    uint64_t outbound_packets_sent;
    uint64_t retransmitted_packets_sent;
    uint32_t video_send_width;
    uint32_t video_send_height;
    double video_send_fps;
    uint32_t video_recv_width;
    uint32_t video_recv_height;
    double video_recv_fps;
    uint32_t video_freeze_count;
    uint32_t video_frames_dropped;
    double audio_jitter_buffer_delay_ms;
    uint64_t audio_concealed_samples;
    uint64_t audio_total_samples;
    uint8_t power_efficient_encoder;
    uint8_t power_efficient_decoder;
    uint8_t reserved[2];
    uint32_t peer_connection_count;
    uint32_t successful_peer_connection_count;
    char video_encoder_impl[64];
    char video_decoder_impl[64];
    char video_send_codec[32];
    char video_recv_codec[32];
    char audio_codec[32];
    char quality_limitation_reason[32];
    char transport_protocol[16];
} cohavora_room_stats_snapshot;

typedef enum cohavora_qos_tier {
    COHAVORA_QOS_TIER_EXCELLENT = 0,
    COHAVORA_QOS_TIER_GOOD = 1,
    COHAVORA_QOS_TIER_FAIR = 2,
    COHAVORA_QOS_TIER_POOR = 3,
    COHAVORA_QOS_TIER_CRITICAL = 4,
    COHAVORA_QOS_TIER_UNKNOWN = 255
} cohavora_qos_tier;

/* Incremental v2 room stats snapshot with C++ single-source windowed deltas, full codec impl names, and native clock metadata. */
typedef struct cohavora_room_stats_snapshot_v2 {
    uint32_t struct_size;
    cohavora_room_stats_snapshot base;
    int64_t native_timestamp_ms;
    int64_t monotonic_sampled_ms;
    uint8_t stats_cached_report;
    uint8_t window_ready;
    uint8_t quality_tier;
    uint8_t reserved_v2[5];
    double uplink_kbps;
    double downlink_kbps;
    double window_packet_loss_percent;
    double window_audio_jitter_buffer_delay_ms;
    double window_audio_concealment_percent;
    char video_encoder_impl[256];
    char video_decoder_impl[256];
} cohavora_room_stats_snapshot_v2;

/* Media sources, tracks, and frame views */
typedef struct cohavora_video_plane_view {
    const uint8_t* data;
    uint32_t stride_bytes;
    uint32_t width_samples;
    uint32_t height_samples;
    uint32_t byte_count;
} cohavora_video_plane_view;

/*
 * Plane pointers stay valid while the owning cohavora_video_frame* reference is
 * held (for remote frames) or for the duration of push_frame() (for capture).
 * Native remote frames use COHAVORA_PIXEL_FORMAT_NATIVE, zero CPU planes,
 * and a borrowed descriptor. Keep the frame handle alive throughout use
 * and pass each consumer's retirement fence to release_with_sync().
 */
typedef struct cohavora_video_frame_view {
    uint32_t struct_size;
    uint32_t pixel_format; /* cohavora_pixel_format */
    uint32_t width;
    uint32_t height;
    uint32_t rotation_degrees; /* 0, 90, 180, 270 */
    uint32_t plane_count;
    uint32_t color_matrix; /* Mirrors LK_RENDER_MATRIX_* */
    uint32_t color_range;  /* Mirrors LK_RENDER_RANGE_* */
    int64_t timestamp_us;
    cohavora_video_plane_view planes[3];
    uint8_t has_native_descriptor;
    uint8_t reserved[7];
    lk_native_frame_descriptor native_descriptor;
} cohavora_video_frame_view;

typedef struct cohavora_audio_frame_view {
    uint32_t struct_size;
    const int16_t* samples;
    size_t samples_per_channel;
    int32_t sample_rate;
    int32_t num_channels;
} cohavora_audio_frame_view;

enum {
    COHAVORA_FRAME_META_USER_TIMESTAMP = 1u << 0,
    COHAVORA_FRAME_META_FRAME_ID = 1u << 1,
    COHAVORA_FRAME_META_USER_DATA = 1u << 2
};

typedef enum cohavora_video_encoder_backend {
    COHAVORA_VIDEO_ENCODER_BACKEND_DEFAULT = 0,
    COHAVORA_VIDEO_ENCODER_BACKEND_PRE_ENCODED = 1
} cohavora_video_encoder_backend;

typedef struct cohavora_video_frame_metadata {
    uint32_t struct_size;
    uint8_t has_user_timestamp_us;
    uint8_t has_frame_id;
    uint8_t reserved[2];
    uint64_t user_timestamp_us;
    uint32_t frame_id;
    uint32_t user_data_len; /* <= 232 bytes */
    const uint8_t* user_data;
} cohavora_video_frame_metadata;

typedef struct cohavora_encoded_video_packet {
    uint32_t struct_size;
    uint32_t rtp_timestamp; /* 90kHz; 0 derives from timestamp_us */
    const uint8_t* data;
    uint32_t data_len;
    int32_t encoded_width;  /* 0 reuses source width */
    int64_t timestamp_us;
    int32_t encoded_height; /* 0 reuses source height */
    uint32_t rotation_degrees;
    uint8_t is_key_frame;
    uint8_t reserved[7];
    const cohavora_video_frame_metadata* metadata;
} cohavora_encoded_video_packet;

typedef struct cohavora_encoded_video_feedback {
    uint32_t struct_size;
    uint8_t request_key_frame;
    uint8_t has_target_bitrate_bps;
    uint8_t has_target_fps;
    uint8_t reserved;
    uint32_t target_bitrate_bps;
    uint32_t reserved2;
    double target_fps;
} cohavora_encoded_video_feedback;

typedef struct cohavora_video_publish_options {
    uint32_t struct_size;
    int32_t source; /* cohavora_track_source */
    const char* track_name;
    const char* video_codec; /* NULL or empty selects "vp8" default */
    uint8_t simulcast;
    uint8_t frame_metadata_flags; /* Bitmask of COHAVORA_FRAME_META_* */
    uint8_t encoder_backend;      /* cohavora_video_encoder_backend */
    uint8_t reserved;
} cohavora_video_publish_options;

typedef struct cohavora_audio_publish_options {
    uint32_t struct_size;
    int32_t source; /* cohavora_track_source */
    const char* track_name;
    const char* codec; /* NULL or empty selects "opus" */
    int32_t max_bitrate_bps;
    uint8_t dtx;
    uint8_t red;
    uint8_t reserved[2];
} cohavora_audio_publish_options;

typedef void (*cohavora_track_publish_fn)(
    cohavora_status status,
    const char* track_sid,
    const char* safe_detail,
    void* user_data);

/*
 * Media callbacks:
 * - on_remote_video_frame transfers ownership of one ref-counted frame handle
 *   to the host callback. The host MUST release every delivered handle with
 *   cohavora_video_frame_release() (or release_with_sync()) after retaining or
 *   consuming it.
 * - on_remote_audio_frame borrows cohavora_audio_frame_view* only during the callback.
 */
typedef struct cohavora_room_media_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_remote_track_subscribed)(
        const char* participant_identity,
        const char* track_sid,
        int32_t kind,   /* cohavora_track_kind */
        int32_t source, /* cohavora_track_source */
        void* user_data);
    void (*on_remote_track_unsubscribed)(
        const char* participant_identity,
        const char* track_sid,
        int32_t kind, /* cohavora_track_kind */
        void* user_data);
    void (*on_remote_video_frame)(
        const char* participant_identity,
        const char* track_sid,
        cohavora_video_frame* frame,
        void* user_data);
    void (*on_remote_audio_frame)(
        const char* participant_identity,
        const char* track_sid,
        const cohavora_audio_frame_view* frame,
        void* user_data);
} cohavora_room_media_callbacks;

/* Same frame ownership as v1. All strings are borrowed until return.
 * participant_sid comes from the subscription and never changes in flight. */
typedef struct cohavora_room_media_callbacks_v2 {
    uint32_t struct_size;
    void* user_data;
    void (*on_remote_track_subscribed)(
        const char* participant_identity, const char* participant_sid,
        const char* track_sid, int32_t kind, int32_t source, void* user_data);
    void (*on_remote_track_unsubscribed)(
        const char* participant_identity, const char* participant_sid,
        const char* track_sid, int32_t kind, void* user_data);
    void (*on_remote_video_frame)(
        const char* participant_identity, const char* participant_sid,
        const char* track_sid, cohavora_video_frame* frame, void* user_data);
    void (*on_remote_audio_frame)(
        const char* participant_identity, const char* participant_sid,
        const char* track_sid, const cohavora_audio_frame_view* frame, void* user_data);
} cohavora_room_media_callbacks_v2;

/* Data packets, text streams, and independent DataTracks */
typedef struct cohavora_data_publish_options {
    uint32_t struct_size;
    const char* topic;
    const char* const* destination_identities;
    size_t destination_count;
    uint8_t reliable;
    uint8_t reserved[7];
} cohavora_data_publish_options;

typedef struct cohavora_data_track_publish_options {
    uint32_t struct_size;
    const char* name;
} cohavora_data_track_publish_options;

typedef void (*cohavora_data_track_publish_fn)(
    cohavora_status status,
    cohavora_local_data_track* track,
    const char* safe_detail,
    void* user_data);

typedef struct cohavora_data_track_subscribe_options {
    uint32_t struct_size;
    uint32_t buffer_size;        /* 0 uses kernel default (16) */
    uint8_t has_target_fps;
    uint8_t reserved[3];
    uint32_t max_partial_frames; /* 0 keeps track default */
    double target_fps;
} cohavora_data_track_subscribe_options;

typedef void (*cohavora_remote_data_track_subscribe_fn)(
    cohavora_status status,
    cohavora_remote_data_track_stream* stream,
    const char* safe_detail,
    void* user_data);

typedef void (*cohavora_remote_data_track_frame_fn)(
    const char* participant_identity,
    const char* track_sid,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t has_user_timestamp,
    uint64_t user_timestamp,
    void* user_data);

typedef void (*cohavora_remote_data_track_closed_fn)(
    const char* track_sid,
    cohavora_status status,
    const char* safe_detail,
    void* user_data);

/* Borrowed callback values. subscription_id is nonzero and identifies a single
 * subscription, including when different streams use the same track SID. */
typedef void (*cohavora_remote_data_track_frame_v2_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* track_sid, uint64_t subscription_id,
    const uint8_t* payload, size_t payload_len,
    uint8_t has_user_timestamp, uint64_t user_timestamp, void* user_data);

typedef void (*cohavora_remote_data_track_closed_v2_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* track_sid, uint64_t subscription_id,
    cohavora_status status, const char* safe_detail, void* user_data);

typedef struct cohavora_room_data_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_data_received)(
        const char* participant_identity,
        const char* topic,
        const uint8_t* payload,
        size_t payload_len,
        void* user_data);
    void (*on_remote_data_track_published)(
        const char* participant_identity,
        const char* track_sid,
        const char* track_name,
        uint8_t uses_e2ee,
        void* user_data);
    void (*on_remote_data_track_unpublished)(
        const char* participant_identity,
        const char* track_sid,
        void* user_data);
    void (*on_text_stream_received)(
        const char* participant_identity,
        const char* topic,
        const char* stream_id,
        const char* text,
        size_t text_len,
        void* user_data);
    void (*on_transcription_segment)(
        const char* speaker_identity,
        const char* segment_id,
        const char* text,
        const char* source_text,
        const char* language,
        int64_t timestamp_ms,
        uint8_t is_final,
        uint8_t is_translated,
        void* user_data);
    void (*on_sip_dtmf_received)(
        const char* participant_identity,
        uint32_t code,
        const char* digit,
        void* user_data);
} cohavora_room_data_callbacks;

/* Stable wire values, independent of the internal C++ enum. Unknown never grants authority. */
enum {
    COHAVORA_SENDER_UNKNOWN = 0,
    COHAVORA_SENDER_SERVER = 1,
    COHAVORA_SENDER_REMOTE = 2,
    COHAVORA_SENDER_LOCAL = 3,
    COHAVORA_SENDER_UNRESOLVED = 4
};

/* All buffers are borrowed until return. Text lengths are UTF-8 byte counts. */
typedef void (*cohavora_data_received_v2_fn)(
    uint32_t origin, const char* identity, size_t identity_len,
    const char* topic, size_t topic_len, const uint8_t* payload, size_t payload_len,
    void* user_data);

typedef struct cohavora_room_data_callbacks_v2 {
    uint32_t struct_size;
    /* Common callbacks and user_data. Set common.struct_size and leave
       common.on_data_received NULL. Both sizes must match exactly. */
    cohavora_room_data_callbacks common;
    cohavora_data_received_v2_fn on_data_received;
} cohavora_room_data_callbacks_v2;

/* Same lifetimes and lengths as v2. The SID is the instance bound by Room
 * at receipt. Server packets have an empty SID. Unresolved senders confer
 * no authority, even if the transport supplied a non-empty SID. */
typedef void (*cohavora_data_received_v3_fn)(
    uint32_t origin, const char* identity, size_t identity_len,
    const char* participant_sid, size_t participant_sid_len,
    const char* topic, size_t topic_len, const uint8_t* payload, size_t payload_len,
    void* user_data);

typedef void (*cohavora_text_stream_received_v3_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* topic, const char* stream_id, const char* text, size_t text_len, void* user_data);

/* speaker_sid identifies the transcribed speaker, not the publishing agent.
 * System or unbound speech may have no participant SID. */
typedef void (*cohavora_transcription_segment_v3_fn)(
    const char* speaker_identity, const char* speaker_sid,
    const char* segment_id, const char* text, const char* source_text, const char* language,
    int64_t timestamp_ms, uint8_t is_final, uint8_t is_translated, void* user_data);

typedef void (*cohavora_remote_data_track_published_v3_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* track_sid, const char* track_name, uint8_t uses_e2ee, void* user_data);

typedef void (*cohavora_remote_data_track_unpublished_v3_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* track_sid, void* user_data);

typedef struct cohavora_room_data_callbacks_v3 {
    uint32_t struct_size;
    cohavora_room_data_callbacks common; /* Same initialization rules as v2. */
    cohavora_data_received_v3_fn on_data_received;
    /* Leave the corresponding common callbacks NULL for each v3 opt-in. */
    cohavora_text_stream_received_v3_fn on_text_stream_received;
    cohavora_transcription_segment_v3_fn on_transcription_segment;
    cohavora_remote_data_track_published_v3_fn on_remote_data_track_published;
    cohavora_remote_data_track_unpublished_v3_fn on_remote_data_track_unpublished;
} cohavora_room_data_callbacks_v3;

/* LiveKit RPC */
typedef struct cohavora_rpc_invocation {
    uint32_t struct_size;
    const char* request_id;
    const char* caller_identity;
    const char* method;
    const char* payload;
    size_t payload_len;
    uint32_t response_timeout_ms;
    uint32_t reserved;
} cohavora_rpc_invocation;

typedef struct cohavora_rpc_handler_result_v2 {
    uint32_t struct_size;
    int32_t rpc_error_code; /* 0 on success; nonzero for application error */
    char* out_payload_buf;
    size_t out_payload_cap;
    size_t out_payload_len;
    char* out_error_buf;
    size_t out_error_cap;
    char* out_error_data_buf;
    size_t out_error_data_cap;
    size_t out_error_data_len;
} cohavora_rpc_handler_result_v2;

typedef cohavora_status (*cohavora_rpc_handler_v2_fn)(
    const cohavora_rpc_invocation* invocation,
    cohavora_rpc_handler_result_v2* result,
    void* user_data);

typedef void (*cohavora_rpc_response_v2_fn)(
    cohavora_status status,
    int32_t rpc_error_code,
    const char* payload,
    size_t payload_len,
    const char* safe_detail,
    const char* error_data,
    size_t error_data_len,
    void* user_data);

/* End-to-End Encryption (E2EE) */
typedef struct cohavora_e2ee_options {
    uint32_t struct_size;
    int32_t encryption_type; /* cohavora_e2ee_encryption_type */
    const uint8_t* shared_key;
    size_t shared_key_len;
    int32_t key_index;
    int32_t key_ring_size;
    uint8_t shared_key_mode;
    uint8_t reserved[3];
} cohavora_e2ee_options;

typedef struct cohavora_e2ee_status {
    uint32_t struct_size;
    uint8_t backend_available;
    uint8_t enabled;
    uint8_t reserved[2];
    int32_t encryption_type; /* cohavora_e2ee_encryption_type */
    uint64_t policy_revision;
    uint64_t install_epoch;
    uint32_t active_track_count;
    uint32_t protected_track_count;
} cohavora_e2ee_status;

typedef struct cohavora_room_e2ee_callbacks {
    uint32_t struct_size;
    void* user_data;
    void (*on_e2ee_state_changed)(
        const char* participant_identity,
        const char* track_sid,
        int32_t state, /* cohavora_e2ee_state */
        void* user_data);
} cohavora_room_e2ee_callbacks;

/* ABI version and tag */
COHAVORA_KERNEL_C_API uint32_t cohavora_kernel_abi_version(void);
COHAVORA_KERNEL_C_API const char* cohavora_kernel_abi_tag(void);

/* Kernel runtime lifecycle */
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_init(
    const cohavora_kernel_config* config,
    cohavora_kernel_runtime** out_runtime);
COHAVORA_KERNEL_C_API void cohavora_kernel_shutdown(
    cohavora_kernel_runtime* runtime);
/* Bidirectional host audio session activation gate (e.g. iOS CallKit didActivate/didDeactivate).
 * When active == 0 on os_managed_routing platforms, ADM caches playout/recording intent without
 * starting hardware; when active == 1, hardware is atomically resumed (fail-closed on failure). */
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_set_audio_session_active(
    cohavora_kernel_runtime* runtime,
    uint8_t active);

typedef struct cohavora_video_encoder_capabilities {
    uint32_t struct_size;
    uint8_t ready;
    uint8_t amf_h264;
    uint8_t amf_h265;
    uint8_t nvenc_h264;
    uint8_t nvenc_h265;
    uint8_t qsv_h264;
    uint8_t qsv_h265;
    uint8_t vaapi_h264;
    uint8_t videotoolbox_h264;
    uint8_t videotoolbox_h265;
    uint8_t ohos_avcodec_h264;
    uint8_t ohos_avcodec_h265;
    uint8_t reserved[4];
} cohavora_video_encoder_capabilities;

typedef struct cohavora_frame_budget_snapshot {
    uint32_t struct_size;
    uint32_t reserved;
    uint64_t active_video_frames;
    uint64_t peak_video_frames;
    uint64_t total_video_frames_created;
    uint64_t total_video_frames_released;
    uint64_t active_native_leases;
    uint64_t peak_native_leases;
    uint64_t total_native_leases;
    uint64_t total_sync_retirements;
    uint64_t active_estimated_bytes;
    uint64_t peak_estimated_bytes;
} cohavora_frame_budget_snapshot;

/* Global runtime capability, encoder policy & frame budget telemetry */
COHAVORA_KERNEL_C_API uint64_t cohavora_kernel_capabilities(void);
COHAVORA_KERNEL_C_API int32_t cohavora_kernel_e2ee_backend_available(void);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_set_video_encoder_preference(
    const char* preference);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_get_video_encoder_preference(
    char* out_buf,
    size_t out_cap);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_get_video_encoder_capabilities(
    cohavora_video_encoder_capabilities* out_caps);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_invalidate_video_encoder_capabilities(
    void);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_probe_video_encoder_capabilities(
    void);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_get_frame_budget_snapshot(
    cohavora_frame_budget_snapshot* out_snapshot);

/* ABI evolution (D4): struct_size must equal sizeof the exact declared type,
 * including nested versioned records. Reject both shorter and longer records.
 * Freeze published layouts. Add fields only in a new versioned type and entry point. */

/* Room lifecycle and async connect/disconnect */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_create(
    cohavora_kernel_runtime* runtime,
    const cohavora_room_callbacks* callbacks,
    cohavora_room** out_room);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_prepare_caption_agent(cohavora_room* room);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_agent_caption_ex(
    cohavora_room* room, const char* speaker, const char* track, const char* segment,
    const char* text, const char* language, uint8_t is_final,
    uint8_t is_translated, const char* source_text, const char* source_language);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_connect_async(
    cohavora_room* room,
    const cohavora_connect_options* options,
    cohavora_completion_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_disconnect_async(
    cohavora_room* room,
    cohavora_completion_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_connection_state cohavora_room_connection_state(
    const cohavora_room* room);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_visit_participants_v3(
    const cohavora_room* room, cohavora_participant_visitor_v3_fn visit, void* user_data);
/* Instantaneous exact match for a queued remote event. Returns 0 on error. */
COHAVORA_KERNEL_C_API uint8_t cohavora_room_has_remote_participant_v1(
    const cohavora_room* room, const char* participant_identity, const char* participant_sid);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_sid(
    const cohavora_room* room,
    char* out_buf,
    size_t out_cap);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_metadata(
    const cohavora_room* room,
    char* out_buf,
    size_t out_cap);
/* Returns active connected native room session generation, or 0 when disconnected/retired. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_session_generation(
    const cohavora_room* room,
    uint64_t* out_generation);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_resolve_local_track_sid(
    const cohavora_room* room,
    const char* track_sid,
    char* out_buf,
    size_t out_cap);
/* From a room callback, destruction finishes after the callback returns.
 * Use the completion variant to release host callback storage after drain. */
COHAVORA_KERNEL_C_API void cohavora_room_destroy_with_completion(
    cohavora_room* room, void (*closed)(void*), void* context);
COHAVORA_KERNEL_C_API void cohavora_room_destroy(
    cohavora_room* room);

/* Whiteboard session binding */
COHAVORA_KERNEL_C_API cohavora_status cohavora_whiteboard_derive_document_id(
    const char* meeting_id,
    const char* room_sid,
    char* out_buf,
    size_t out_cap);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_configure(
    cohavora_room* room,
    const cohavora_whiteboard_config* config,
    const cohavora_whiteboard_callbacks* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_submit_stroke(
    cohavora_room* room,
    const cohavora_whiteboard_stroke* stroke);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_submit_command(
    cohavora_room* room,
    const cohavora_whiteboard_command* command);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_set_locked(
    cohavora_room* room,
    int32_t locked);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_set_writers_open(
    cohavora_room* room,
    int32_t open);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_whiteboard_get_policy(
    const cohavora_room* room,
    uint8_t* out_locked,
    uint8_t* out_writers_open);
COHAVORA_KERNEL_C_API void cohavora_room_whiteboard_retire(
    cohavora_room* room);

/* Controlled viewport-driven remote media subscription plan (auto_subscribe = 0) */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_configure_remote_media_plan(
    cohavora_room* room,
    const cohavora_remote_media_plan_config* config,
    const cohavora_remote_media_callbacks* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_configure_remote_media_plan_v2(
    cohavora_room* room,
    const cohavora_remote_media_plan_config* config,
    const cohavora_remote_media_callbacks_v2* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_update_remote_media_plan_budget(
    cohavora_room* room,
    uint32_t video_budget,
    uint32_t default_grid_page_size,
    uint32_t sidebar_limit);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_submit_viewport_intent(
    cohavora_room* room,
    const cohavora_viewport_intent* intent);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_remote_media_plan_status(
    const cohavora_room* room,
    cohavora_remote_media_plan_result* out_result);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_reliable_buffered_amount(cohavora_room* room, uint64_t* bytes);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_stats_snapshot_v2(
    const cohavora_room* room,
    cohavora_room_stats_snapshot_v2* out_stats);

/* Structured v2 pipeline samples (anonymized trackIndex, per-stage reason/availability/count/resolutionUs).
 * Writes needed byte count (including NUL) to *out_required_bytes when non-NULL. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_pipeline_latency_snapshot_v2(
    const cohavora_room* room,
    char* out_json,
    size_t out_capacity,
    size_t* out_required_bytes);

typedef enum cohavora_frame_trace_mode {
    COHAVORA_FRAME_TRACE_OFF = 0,
    COHAVORA_FRAME_TRACE_NORMAL = 1,
    COHAVORA_FRAME_TRACE_DIAGNOSTIC = 2
} cohavora_frame_trace_mode;

typedef enum cohavora_presentation_status {
    COHAVORA_PRESENTATION_PENDING = 0,
    COHAVORA_PRESENTATION_CONFIRMED = 1,
    COHAVORA_PRESENTATION_SUPERSEDED = 2,
    COHAVORA_PRESENTATION_DISJOINT = 3,
    COHAVORA_PRESENTATION_OCCLUDED = 4,
    COHAVORA_PRESENTATION_TIMEOUT = 5,
    COHAVORA_PRESENTATION_UNSUPPORTED = 6,
    COHAVORA_PRESENTATION_RESET = 7
} cohavora_presentation_status;

typedef enum cohavora_presentation_source {
    COHAVORA_PRESENTATION_SRC_NONE = 0,
    COHAVORA_PRESENTATION_SRC_DXGI_FRAME_STATS = 1,
    COHAVORA_PRESENTATION_SRC_WAYLAND = 2,
    COHAVORA_PRESENTATION_SRC_METAL = 3,
    COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE = 4
} cohavora_presentation_source;

typedef struct cohavora_frame_trace_config_v1 {
    uint32_t struct_size;
    int32_t mode;                        /* cohavora_frame_trace_mode */
    uint32_t sample_interval_ms;         /* 0 uses mode default (1000 normal, 200 diagnostic) */
    uint32_t diagnostic_duration_ms;     /* 0 uses default (30000 ms) */
    uint32_t max_bytes_per_sec;          /* 0 uses default (2048 B/s) */
    uint8_t sfu_trailer_strip_verified;  /* non-zero allows mixed-client publishing when SFU strips trailers */
    uint8_t target_track_count;          /* 0..2 borrowed track SIDs */
    uint8_t reserved[10];
    const char* const* target_track_sids;
} cohavora_frame_trace_config_v1;

typedef struct cohavora_frame_presentation_v1 {
    uint32_t struct_size;
    uint32_t frame_id;
    int32_t status;                      /* cohavora_presentation_status */
    int32_t source;                      /* cohavora_presentation_source */
    uint32_t present_id;
    uint32_t present_refresh_count;
    uint32_t sync_refresh_count;
    uint32_t reserved;
    int64_t presented_at_steady_us;      /* Must share the exact std::chrono::steady_clock microsecond epoch used by
                                          * sampled::Now(); Linux Wayland (CLOCK_MONOTONIC) and Apple Metal
                                          * (MTLDrawable.presentedTime) callers may populate this only when their
                                          * presentation clock matches or is strictly converted from the same monotonic
                                          * source, otherwise report COHAVORA_PRESENTATION_UNSUPPORTED. */
    const char* track_sid;               /* optional borrowed UTF-8 track SID */
} cohavora_frame_presentation_v1;

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_frame_trace_config_v1(
    cohavora_room* room,
    const cohavora_frame_trace_config_v1* config);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_get_frame_trace_snapshot_v1(
    const cohavora_room* room,
    char* out_json,
    size_t out_capacity,
    size_t* out_required_bytes);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_report_frame_presentation_v1(
    cohavora_room* room,
    const cohavora_frame_presentation_v1* report);

/* Submit timing on a live retained frame, after a successful renderer submit. */
COHAVORA_KERNEL_C_API void cohavora_video_frame_notify_rendered_v1(
    const cohavora_video_frame* frame, int64_t draw_us);

COHAVORA_KERNEL_C_API cohavora_status cohavora_video_frame_get_view(
    const cohavora_video_frame* frame,
    cohavora_video_frame_view* out_view);
/* Returns COHAVORA_STATUS_NOT_FOUND when frame carries no RTP trailer metadata.
 * out_metadata->user_data borrows storage inside the frame handle until release(). */
COHAVORA_KERNEL_C_API cohavora_status cohavora_video_frame_get_metadata(
    const cohavora_video_frame* frame,
    cohavora_video_frame_metadata* out_metadata);
/* Returns an owned CPU frame reference, or NULL on conversion failure. */
COHAVORA_KERNEL_C_API cohavora_video_frame* cohavora_video_frame_copy_i420(cohavora_video_frame* frame);
COHAVORA_KERNEL_C_API cohavora_video_frame* cohavora_video_frame_retain(
    cohavora_video_frame* frame);
COHAVORA_KERNEL_C_API void cohavora_video_frame_release(
    cohavora_video_frame* frame);
COHAVORA_KERNEL_C_API void cohavora_video_frame_release_with_sync(
    cohavora_video_frame* frame,
    const lk_native_sync_token* retirement_sync);

/* Media sources & track publishing */
COHAVORA_KERNEL_C_API cohavora_status cohavora_video_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t width,
    int32_t height,
    cohavora_video_source** out_source);
COHAVORA_KERNEL_C_API cohavora_status cohavora_video_source_push_frame(
    cohavora_video_source* source,
    const cohavora_video_frame_view* frame);
COHAVORA_KERNEL_C_API cohavora_status cohavora_video_source_push_frame_with_metadata(
    cohavora_video_source* source,
    const cohavora_video_frame_view* frame,
    const cohavora_video_frame_metadata* metadata);
COHAVORA_KERNEL_C_API cohavora_status cohavora_encoded_video_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t width,
    int32_t height,
    const char* codec,
    cohavora_video_source** out_source);
/* OK is local admission only. QUEUE_FULL or INVALID_STATE means the
 * subscribed RTC path needs a fresh key frame. Poll encoder feedback. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_encoded_video_source_push(
    cohavora_video_source* source,
    const cohavora_encoded_video_packet* packet);
/* Returns COHAVORA_STATUS_NOT_FOUND when no feedback item is queued. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_encoded_video_source_take_feedback(
    cohavora_video_source* source,
    cohavora_encoded_video_feedback* out_feedback);
COHAVORA_KERNEL_C_API void cohavora_video_source_destroy(
    cohavora_video_source* source);

COHAVORA_KERNEL_C_API cohavora_status cohavora_audio_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t sample_rate,
    int32_t num_channels,
    int32_t queue_size_ms,
    cohavora_audio_source** out_source);
COHAVORA_KERNEL_C_API cohavora_status cohavora_audio_source_push_pcm(
    cohavora_audio_source* source,
    const cohavora_audio_frame_view* frame,
    int32_t timeout_ms);
COHAVORA_KERNEL_C_API void cohavora_audio_source_destroy(
    cohavora_audio_source* source);
/* Call before publishing. Opted-in tracks restart muted on room reconnect. */
COHAVORA_KERNEL_C_API void cohavora_audio_source_mute_on_reconnect(
    cohavora_audio_source* source);
COHAVORA_KERNEL_C_API void cohavora_video_source_mute_on_reconnect(
    cohavora_video_source* source);

typedef void (*cohavora_remote_voice_activity_fn)(
    const char* participant_identity,
    const char* track_sid,
    uint8_t speaking,
    void* user_data);

typedef void (*cohavora_remote_voice_activity_v2_fn)(
    const char* participant_identity, const char* participant_sid,
    const char* track_sid, uint8_t speaking, void* user_data);

/* Setting either version replaces the other. NULL clears both versions. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_media_callbacks(
    cohavora_room* room,
    const cohavora_room_media_callbacks* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_media_callbacks_v2(
    cohavora_room* room,
    const cohavora_room_media_callbacks_v2* callbacks);
/* Gates per-frame on_remote_audio_frame PCM delivery in C++ core. Defaults to 1
 * (enabled) for backward compatibility; mobile hosts disable during ordinary
 * playback and enable on demand when transcription or JVM recording is active. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_remote_audio_pcm_enabled(
    cohavora_room* room,
    uint8_t enabled);
/* Optional C++ native remote voice-activity callback (throttled activity notifications
 * computed directly on borrowed WebRTC PCM without per-frame heap/FFI copies). */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_remote_voice_activity_callback(
    cohavora_room* room,
    cohavora_remote_voice_activity_fn on_voice_activity,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_remote_voice_activity_callback_v2(
    cohavora_room* room,
    cohavora_remote_voice_activity_v2_fn on_voice_activity,
    void* user_data);
/* Attaches a cohavora_recorder handle directly to remote room audio tracks so PCM
 * frames are fed in C++ without crossing FFI/Swift. Pass NULL to detach. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_attach_recorder(
    cohavora_room* room,
    struct cohavora_recorder* recorder);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_video_track_async(
    cohavora_room* room,
    cohavora_video_source* source,
    const cohavora_video_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_audio_track_async(
    cohavora_room* room,
    cohavora_audio_source* source,
    const cohavora_audio_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_unpublish_track_async(
    cohavora_room* room,
    const char* track_sid,
    cohavora_completion_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_local_track_muted_async(
    cohavora_room* room, const char* track_sid, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_local_audio_muted_async(
    cohavora_room* room, cohavora_audio_source* source, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_local_video_muted_async(
    cohavora_room* room, cohavora_video_source* source, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_audio_output_muted(
    cohavora_room* room, uint8_t muted);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_is_audio_output_muted(
    cohavora_room* room, uint8_t* out_muted);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_participant_volume(
    cohavora_room* room, const char* participant_identity, double volume);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_participant_muted(
    cohavora_room* room, const char* participant_identity, uint8_t muted);

/* Data packets, text streams, and DataTracks */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_data_callbacks(
    cohavora_room* room,
    const cohavora_room_data_callbacks* callbacks);
/* Replaces any data registration atomically. NULL clears all versions. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_data_callbacks_v2(
    cohavora_room* room, const cohavora_room_data_callbacks_v2* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_data_callbacks_v3(
    cohavora_room* room, const cohavora_room_data_callbacks_v3* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_data(
    cohavora_room* room,
    const cohavora_data_publish_options* options,
    const uint8_t* payload,
    size_t payload_len);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_send_text(
    cohavora_room* room,
    const char* topic,
    const char* text,
    size_t text_len);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_dtmf(
    cohavora_room* room,
    uint32_t code,
    const char* digit,
    const char* const* destination_identities,
    size_t destination_count);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_publish_data_track_async(
    cohavora_room* room,
    const cohavora_data_track_publish_options* options,
    cohavora_data_track_publish_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_data_track_try_push(
    cohavora_local_data_track* track,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t has_user_timestamp,
    uint64_t user_timestamp);
COHAVORA_KERNEL_C_API cohavora_status cohavora_data_track_sid(
    const cohavora_local_data_track* track,
    char* out_buf,
    size_t out_cap);
COHAVORA_KERNEL_C_API void cohavora_data_track_unpublish(
    cohavora_local_data_track* track);
COHAVORA_KERNEL_C_API void cohavora_data_track_destroy(
    cohavora_local_data_track* track);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_subscribe_data_track_async(
    cohavora_room* room,
    const char* track_sid,
    const cohavora_data_track_subscribe_options* options,
    cohavora_remote_data_track_frame_fn on_frame,
    cohavora_remote_data_track_closed_fn on_closed,
    void* stream_user_data,
    cohavora_remote_data_track_subscribe_fn on_complete,
    void* complete_user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_subscribe_data_track_async_v2(
    cohavora_room* room,
    const char* track_sid,
    const cohavora_data_track_subscribe_options* options,
    cohavora_remote_data_track_frame_v2_fn on_frame,
    cohavora_remote_data_track_closed_v2_fn on_closed,
    void* stream_user_data,
    cohavora_remote_data_track_subscribe_fn on_complete,
    void* complete_user_data);
/* Call while holding the live stream handle. A closed or superseded stream is
 * not current. Do not retain the handle after destroy. */
COHAVORA_KERNEL_C_API uint64_t cohavora_remote_data_track_subscription_id_v1(
    const cohavora_remote_data_track_stream* stream);
COHAVORA_KERNEL_C_API uint8_t cohavora_remote_data_track_is_current_v1(
    const cohavora_remote_data_track_stream* stream);
COHAVORA_KERNEL_C_API cohavora_status cohavora_remote_data_track_set_pipeline_options(
    cohavora_remote_data_track_stream* stream,
    uint32_t max_partial_frames);
COHAVORA_KERNEL_C_API void cohavora_remote_data_track_close(
    cohavora_remote_data_track_stream* stream);
COHAVORA_KERNEL_C_API void cohavora_remote_data_track_destroy(
    cohavora_remote_data_track_stream* stream);

/* LiveKit RPC */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_register_rpc_method_v2(
    cohavora_room* room,
    const char* method_name,
    cohavora_rpc_handler_v2_fn handler,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_unregister_rpc_method(
    cohavora_room* room,
    const char* method_name);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_perform_rpc_v2_async(
    cohavora_room* room,
    const char* destination_identity,
    const char* method_name,
    const char* payload,
    size_t payload_len,
    uint32_t timeout_ms,
    cohavora_rpc_response_v2_fn on_complete,
    void* user_data);

/* End-to-End Encryption (E2EE) */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_e2ee_callbacks(
    cohavora_room* room,
    const cohavora_room_e2ee_callbacks* callbacks);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_e2ee_enable(
    cohavora_room* room,
    const cohavora_e2ee_options* options);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_e2ee_set_shared_key(
    cohavora_room* room,
    const uint8_t* key,
    size_t key_len,
    int32_t key_index);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_e2ee_ratchet_shared_key(
    cohavora_room* room,
    int32_t key_index,
    uint8_t* out_key_buf,
    size_t out_key_cap,
    size_t* out_key_len);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_e2ee_get_status(
    cohavora_room* room,
    cohavora_e2ee_status* out_status);
/* Controlled E2EE shared-key recovery bound to the active connected Room generation. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_e2ee_recover_shared_key(
    cohavora_room* room,
    const uint8_t* key,
    size_t key_len,
    uint64_t expected_generation);

/* Standardized TokenSource (EndpointTokenSource + optional CachingTokenSource) */
typedef struct cohavora_token_endpoint_options {
    uint32_t struct_size;
    uint32_t timeout_ms;
    const char* url;
    const char* method;       /* NULL or empty defaults to "POST" */
    const char* headers_json; /* Optional JSON object of header string pairs */
    uint32_t cache_refresh_margin_s; /* 0 disables caching; >0 wraps CachingTokenSource */
    uint8_t allow_insecure_transport;
    uint8_t reserved[3];
} cohavora_token_endpoint_options;

typedef void (*cohavora_token_fetch_fn)(
    cohavora_status status,
    int32_t http_status,
    const char* server_url,
    const char* participant_token,
    const char* participant_name,
    const char* room_name,
    const char* safe_detail,
    void* user_data);

COHAVORA_KERNEL_C_API cohavora_status cohavora_token_source_create_endpoint(
    cohavora_kernel_runtime* runtime,
    const cohavora_token_endpoint_options* options,
    cohavora_token_source** out_source);
COHAVORA_KERNEL_C_API cohavora_status cohavora_token_source_fetch_async(
    cohavora_token_source* source,
    const char* request_options_json,
    cohavora_token_fetch_fn on_complete,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_token_source_invalidate(
    cohavora_token_source* source);
COHAVORA_KERNEL_C_API void cohavora_token_source_destroy(
    cohavora_token_source* source);

/* Optional loopback Automation WebSocket server (compiled in only when COHAVORA_ENABLE_AUTOMATION_WS=ON). */
typedef void (*cohavora_automation_ws_request_fn)(
    cohavora_automation_ws_request* request,
    const char* request_type,
    const char* request_data_json,
    void* user_data);

COHAVORA_KERNEL_C_API uint8_t cohavora_automation_ws_is_supported(void);
COHAVORA_KERNEL_C_API cohavora_automation_ws_server* cohavora_automation_ws_create(void);
COHAVORA_KERNEL_C_API cohavora_status cohavora_automation_ws_start(
    cohavora_automation_ws_server* server,
    uint16_t port,
    const char* secret,
    const char* ready_file_path,
    cohavora_automation_ws_request_fn request_cb,
    void* user_data);
/* Completes an async request and always consumes/releases the request handle. */
COHAVORA_KERNEL_C_API cohavora_status cohavora_automation_ws_complete_request(
    cohavora_automation_ws_request* request,
    uint8_t ok,
    int32_t status_code,
    const char* comment,
    const char* response_data_json);
COHAVORA_KERNEL_C_API uint16_t cohavora_automation_ws_bound_port(
    const cohavora_automation_ws_server* server);
COHAVORA_KERNEL_C_API cohavora_status cohavora_automation_ws_publish_event(
    cohavora_automation_ws_server* server,
    uint32_t subscription_bit,
    const char* event_type,
    const char* event_data_json);
COHAVORA_KERNEL_C_API void cohavora_automation_ws_stop(
    cohavora_automation_ws_server* server);
COHAVORA_KERNEL_C_API void cohavora_automation_ws_destroy(
    cohavora_automation_ws_server* server);

/* =========================================================================
 * ABI v4 Fixed-Size Direct-Buffer Hot-Stream Views (#pragma pack(push, 8))
 * Zero pointers; identical binary layout across LLP64 (Win64) and LP64.
 * ========================================================================= */
#pragma pack(push, 8)
typedef struct cohavora_direct_telemetry_view_v4 {
    uint32_t struct_size;
    uint32_t flags;               /* bit0=connected, bit1=window_ready */
    uint64_t sequence;
    uint64_t room_generation;
    int64_t monotonic_ms;
    float rtt_ms;
    float jitter_ms;
    float tx_kbps;
    float rx_kbps;
    uint32_t packet_loss_ppm;
    uint32_t cpu_permille;
    uint32_t fps_x100;
    uint32_t audio_concealed_ppm;
} cohavora_direct_telemetry_view_v4;

typedef struct cohavora_direct_audio_level_slot_v4 {
    uint64_t participant_hash;    /* FNV-1a 64-bit hash of identity */
    uint16_t audio_level_q15;     /* 0..32767 */
    uint8_t speaking;
    uint8_t muted;
    uint8_t is_local;
    uint8_t reserved[3];
} cohavora_direct_audio_level_slot_v4;

typedef struct cohavora_direct_cursor_view_v4 {
    uint64_t participant_hash;
    uint64_t page_epoch;
    float norm_x;
    float norm_y;
    uint32_t tool_kind;
    uint32_t flags;
} cohavora_direct_cursor_view_v4;
#pragma pack(pop)

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_fill_direct_telemetry_v4(
    const cohavora_room* room,
    cohavora_direct_telemetry_view_v4* out_view);

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_fill_direct_audio_levels_v4(
    const cohavora_room* room,
    cohavora_direct_audio_level_slot_v4* out_slots,
    size_t max_slots,
    size_t* out_count);

/* Pure additive helper (does not alter ABI v4 structs).
 * flags bitmask: bit 0 = run_cpu, bit 1 = run_gpu, bit 2 = run_media (0 defaults to all). */
COHAVORA_KERNEL_C_API cohavora_status cohavora_run_perf_calibration_json(
    uint32_t flags,
    char* out_json,
    size_t out_capacity,
    size_t* out_written);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_KERNEL_C_H */
