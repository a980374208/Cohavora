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
 * cohavora_kernel_c ABI v1-rc (pre-freeze release candidate).
 * Retained open as v1-rc until verified by real Android JNI and iOS ObjC++
 * host integration before locking the binary v1 freeze.
 */
#define COHAVORA_KERNEL_C_ABI_VERSION UINT32_C(2)
#define COHAVORA_KERNEL_C_ABI_TAG "v1-rc"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cohavora_kernel_runtime cohavora_kernel_runtime;
typedef struct cohavora_room cohavora_room;
typedef struct cohavora_video_source cohavora_video_source;
typedef struct cohavora_audio_source cohavora_audio_source;
typedef struct cohavora_video_frame cohavora_video_frame;
typedef struct cohavora_local_data_track cohavora_local_data_track;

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

typedef enum cohavora_tls_trust_mode {
    COHAVORA_TLS_TRUST_SYSTEM_DEFAULT = 0,
    COHAVORA_TLS_TRUST_PEM_BUNDLE = 1,
    COHAVORA_TLS_TRUST_HOST_CALLBACK = 2
} cohavora_tls_trust_mode;

typedef enum cohavora_pixel_format {
    COHAVORA_PIXEL_FORMAT_I420 = 1,
    COHAVORA_PIXEL_FORMAT_NV12 = 2,
    COHAVORA_PIXEL_FORMAT_RGBA = 3,
    COHAVORA_PIXEL_FORMAT_BGRA = 4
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

typedef struct cohavora_connect_options {
    uint32_t struct_size;
    const char* url;
    const char* token;
    uint32_t connect_timeout_ms;
    uint8_t auto_subscribe;
    uint8_t allow_insecure_transport;
    uint8_t signaling_only;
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

typedef struct cohavora_video_publish_options {
    uint32_t struct_size;
    int32_t source; /* cohavora_track_source */
    const char* track_name;
    const char* video_codec; /* NULL or empty selects "vp8" default */
    uint8_t simulcast;
    uint8_t reserved[3];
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
} cohavora_room_data_callbacks;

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

typedef struct cohavora_rpc_handler_result {
    int32_t rpc_error_code; /* 0 on success; nonzero for application error */
    char* out_payload_buf;
    size_t out_payload_cap;
    size_t out_payload_len;
    char* out_error_buf;
    size_t out_error_cap;
} cohavora_rpc_handler_result;

typedef cohavora_status (*cohavora_rpc_handler_fn)(
    const cohavora_rpc_invocation* invocation,
    cohavora_rpc_handler_result* result,
    void* user_data);

typedef void (*cohavora_rpc_response_fn)(
    cohavora_status status,
    int32_t rpc_error_code,
    const char* payload,
    size_t payload_len,
    const char* safe_detail,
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

/* Global runtime capability & encoder policy */
COHAVORA_KERNEL_C_API int32_t cohavora_kernel_e2ee_backend_available(void);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_set_video_encoder_preference(
    const char* preference);
COHAVORA_KERNEL_C_API cohavora_status cohavora_kernel_get_video_encoder_preference(
    char* out_buf,
    size_t out_cap);

/* Room lifecycle and async connect/disconnect */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_create(
    cohavora_kernel_runtime* runtime,
    const cohavora_room_callbacks* callbacks,
    cohavora_room** out_room);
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
COHAVORA_KERNEL_C_API void cohavora_room_whiteboard_retire(
    cohavora_room* room);

/* Video frame ref-counting & explicit ownership release */
COHAVORA_KERNEL_C_API cohavora_status cohavora_video_frame_get_view(
    const cohavora_video_frame* frame,
    cohavora_video_frame_view* out_view);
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

COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_media_callbacks(
    cohavora_room* room,
    const cohavora_room_media_callbacks* callbacks);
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

/* Data packets, text streams, and DataTracks */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_set_data_callbacks(
    cohavora_room* room,
    const cohavora_room_data_callbacks* callbacks);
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

/* LiveKit RPC */
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_register_rpc_method(
    cohavora_room* room,
    const char* method_name,
    cohavora_rpc_handler_fn handler,
    void* user_data);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_unregister_rpc_method(
    cohavora_room* room,
    const char* method_name);
COHAVORA_KERNEL_C_API cohavora_status cohavora_room_perform_rpc_async(
    cohavora_room* room,
    const char* destination_identity,
    const char* method_name,
    const char* payload,
    size_t payload_len,
    uint32_t timeout_ms,
    cohavora_rpc_response_fn on_complete,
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

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_KERNEL_C_H */
