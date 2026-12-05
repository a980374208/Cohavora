// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_BUSINESS_C_H
#define COHAVORA_BUSINESS_C_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
#if defined(COHAVORA_BUSINESS_C_SHARED)
#if defined(COHAVORA_BUSINESS_C_EXPORTS)
#define COHAVORA_BUSINESS_C_API __declspec(dllexport)
#else
#define COHAVORA_BUSINESS_C_API __declspec(dllimport)
#endif
#else
#define COHAVORA_BUSINESS_C_API
#endif
#elif defined(__GNUC__) && __GNUC__ >= 4
#define COHAVORA_BUSINESS_C_API __attribute__((visibility("default")))
#else
#define COHAVORA_BUSINESS_C_API
#endif

/*
 * cohavora_business_c ABI v1-rc (pre-freeze release candidate).
 * Pure C11 interface exposing cohavora_business_core without Qt, WebRTC,
 * Protobuf, or ASIO dependencies.
 */
#define COHAVORA_BUSINESS_C_ABI_VERSION UINT32_C(1)
#define COHAVORA_BUSINESS_C_ABI_TAG "v1-rc"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cohavora_business_status {
    COHAVORA_BIZ_STATUS_OK = 0,
    COHAVORA_BIZ_STATUS_INVALID_ARGUMENT = 1,
    COHAVORA_BIZ_STATUS_INVALID_STATE = 2,
    COHAVORA_BIZ_STATUS_INIT_FAILED = 3,
    COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL = 8,
    COHAVORA_BIZ_STATUS_INTERNAL_ERROR = 9,
    COHAVORA_BIZ_STATUS_UNSUPPORTED = 13,
    COHAVORA_BIZ_STATUS_NOT_FOUND = 15,
    COHAVORA_BIZ_STATUS_VERIFY_FAILED = 17
} cohavora_business_status;

COHAVORA_BUSINESS_C_API uint32_t cohavora_business_abi_version(void);
COHAVORA_BUSINESS_C_API const char* cohavora_business_abi_tag(void);

/* =========================================================================
 * 1. Local Meeting Recorder (hot-path PCM16 mixer + WAV sink)
 * ========================================================================= */

typedef struct cohavora_recorder cohavora_recorder;

typedef enum cohavora_recording_state {
    COHAVORA_RECORDING_IDLE = 0,
    COHAVORA_RECORDING_ACTIVE = 1,
    COHAVORA_RECORDING_PAUSED = 2,
    COHAVORA_RECORDING_COMPLETED = 3,
    COHAVORA_RECORDING_ERROR = 4
} cohavora_recording_state;

typedef struct cohavora_recorder_options {
    uint32_t struct_size;
    uint8_t enable_background_thread;
    uint8_t reserved[3];
    int32_t frame_ms;
    size_t max_source_queue_samples;
    size_t max_remote_sources;
} cohavora_recorder_options;

typedef struct cohavora_recorder_snapshot {
    uint32_t struct_size;
    int32_t state; /* cohavora_recording_state */
    uint64_t duration_ms;
    uint64_t data_bytes_written;
    uint64_t total_bytes_written;
    uint64_t dropped_samples;
} cohavora_recorder_snapshot;

typedef void (*cohavora_recorder_state_fn)(
    const cohavora_recorder_snapshot* snapshot,
    const char* file_path,
    const char* last_error,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_recorder* cohavora_recorder_create(void);
COHAVORA_BUSINESS_C_API void cohavora_recorder_destroy(cohavora_recorder* recorder);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_set_state_callback(
    cohavora_recorder* recorder,
    cohavora_recorder_state_fn callback,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_start(
    cohavora_recorder* recorder,
    const char* output_path,
    const cohavora_recorder_options* options);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_pause(
    cohavora_recorder* recorder);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_resume(
    cohavora_recorder* recorder);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_stop(
    cohavora_recorder* recorder,
    cohavora_recorder_snapshot* out_snapshot,
    char* out_error_buf,
    size_t out_error_cap);
COHAVORA_BUSINESS_C_API void cohavora_recorder_feed_local_pcm(
    cohavora_recorder* recorder,
    const int16_t* interleaved_pcm,
    size_t frames_per_channel,
    int32_t sample_rate,
    int32_t channels);
COHAVORA_BUSINESS_C_API void cohavora_recorder_feed_remote_pcm(
    cohavora_recorder* recorder,
    const char* source_key,
    const int16_t* interleaved_pcm,
    size_t frames_per_channel,
    int32_t sample_rate,
    int32_t channels);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_flush_pending_frames(
    cohavora_recorder* recorder,
    size_t max_frames,
    size_t* out_flushed_frames);
COHAVORA_BUSINESS_C_API int32_t cohavora_recorder_state(const cohavora_recorder* recorder);
COHAVORA_BUSINESS_C_API uint8_t cohavora_recorder_is_active(const cohavora_recorder* recorder);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_get_snapshot(
    const cohavora_recorder* recorder,
    cohavora_recorder_snapshot* out_snapshot,
    char* out_path_buf,
    size_t out_path_cap,
    char* out_error_buf,
    size_t out_error_cap);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_build_wav_header(
    uint64_t data_bytes,
    uint8_t out_header[44]);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_sanitize_meeting_id(
    const char* meeting_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_recorder_build_default_filename(
    const char* meeting_id,
    const char* timestamp_token,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

/* =========================================================================
 * 2. Remote Control & Share Annotation (hot-path input + protocol)
 * ========================================================================= */

typedef struct cohavora_rc_runtime cohavora_rc_runtime;

#define COHAVORA_RC_MAX_WIRE_BYTES 2048
#define COHAVORA_RC_MAX_STR_BUF    129
#define COHAVORA_ANNOTATION_MAX_PACKET_BYTES (64 * 1024)

typedef enum cohavora_rc_state {
    COHAVORA_RC_STATE_IDLE = 0,
    COHAVORA_RC_STATE_REQUESTING = 1,
    COHAVORA_RC_STATE_AWAITING_CONSENT = 2,
    COHAVORA_RC_STATE_AWAITING_READY = 3,
    COHAVORA_RC_STATE_CONTROLLING = 4,
    COHAVORA_RC_STATE_CONTROLLED = 5,
    COHAVORA_RC_STATE_AWAITING_ACTIVATION = 6
} cohavora_rc_state;

typedef enum cohavora_rc_reason {
    COHAVORA_RC_REASON_NONE = 0,
    COHAVORA_RC_REASON_DECLINED = 1,
    COHAVORA_RC_REASON_CANCELLED = 2,
    COHAVORA_RC_REASON_TIMEOUT = 3,
    COHAVORA_RC_REASON_UNAVAILABLE = 4,
    COHAVORA_RC_REASON_PEER_CHANGED = 5,
    COHAVORA_RC_REASON_INPUT_STOPPED = 6,
    COHAVORA_RC_REASON_TRANSPORT = 7,
    COHAVORA_RC_REASON_PROTOCOL = 8,
    COHAVORA_RC_REASON_BUSY = 9
} cohavora_rc_reason;

typedef enum cohavora_rc_capability_status {
    COHAVORA_RC_CAP_AVAILABLE = 0,
    COHAVORA_RC_CAP_UNSUPPORTED_PLATFORM = 1,
    COHAVORA_RC_CAP_UNSUPPORTED_WINDOW_SYSTEM = 2,
    COHAVORA_RC_CAP_UNSUPPORTED_KEYBOARD_MAPPING = 3,
    COHAVORA_RC_CAP_HOST_SAFETY_UNAVAILABLE = 4
} cohavora_rc_capability_status;

typedef enum cohavora_rc_key_encoding {
    COHAVORA_RC_KEYS_UNAVAILABLE = 0,
    COHAVORA_RC_KEYS_WINDOWS_SET1 = 1,
    COHAVORA_RC_KEYS_LINUX_EVDEV_OFFSET8 = 2,
    COHAVORA_RC_KEYS_POINTER_ONLY = 3
} cohavora_rc_key_encoding;

typedef enum cohavora_rc_input_kind {
    COHAVORA_RC_INPUT_MOVE = 0,
    COHAVORA_RC_INPUT_BUTTON = 1,
    COHAVORA_RC_INPUT_WHEEL = 2,
    COHAVORA_RC_INPUT_KEY = 3
} cohavora_rc_input_kind;

typedef enum cohavora_rc_message_kind {
    COHAVORA_RC_MSG_REQUEST = 0,
    COHAVORA_RC_MSG_GRANT = 1,
    COHAVORA_RC_MSG_READY = 2,
    COHAVORA_RC_MSG_INPUT = 3,
    COHAVORA_RC_MSG_PING = 4,
    COHAVORA_RC_MSG_PONG = 5,
    COHAVORA_RC_MSG_END = 6,
    COHAVORA_RC_MSG_DENY = 7,
    COHAVORA_RC_MSG_PAUSE = 8,
    COHAVORA_RC_MSG_RESUME = 9,
    COHAVORA_RC_MSG_INPUT_STATE = 10
} cohavora_rc_message_kind;

typedef enum cohavora_rc_input_admission {
    COHAVORA_RC_ADMISSION_IGNORE = 0,
    COHAVORA_RC_ADMISSION_APPLY = 1,
    COHAVORA_RC_ADMISSION_REVOKE = 2
} cohavora_rc_input_admission;

typedef enum cohavora_rc_sequence_result {
    COHAVORA_RC_SEQ_IGNORE = 0,
    COHAVORA_RC_SEQ_ACCEPT = 1,
    COHAVORA_RC_SEQ_GAP = 2
} cohavora_rc_sequence_result;

typedef struct cohavora_rc_input {
    uint32_t struct_size;
    int32_t kind; /* cohavora_rc_input_kind */
    uint16_t x;
    uint16_t y;
    int32_t code;
    uint8_t down;
    uint8_t extended;
    uint8_t reserved[2];
} cohavora_rc_input;

typedef struct cohavora_rc_message {
    uint32_t struct_size;
    int32_t kind; /* cohavora_rc_message_kind */
    char request[COHAVORA_RC_MAX_STR_BUF];
    char grant[COHAVORA_RC_MAX_STR_BUF];
    char track[COHAVORA_RC_MAX_STR_BUF];
    char share[COHAVORA_RC_MAX_STR_BUF];
    uint64_t epoch;
    uint64_t sequence;
    uint64_t challenge;
    int32_t width;
    int32_t height;
    cohavora_rc_input input;
    uint64_t input_epoch;
    uint8_t paused;
    uint8_t reserved[7];
} cohavora_rc_message;

typedef struct cohavora_rc_capabilities {
    uint32_t struct_size;
    int32_t controller_status; /* cohavora_rc_capability_status */
    int32_t host_status;       /* cohavora_rc_capability_status */
    int32_t controller_keys;   /* cohavora_rc_key_encoding */
} cohavora_rc_capabilities;

typedef struct cohavora_rc_projection {
    uint32_t struct_size;
    int32_t state;  /* cohavora_rc_state */
    int32_t reason; /* cohavora_rc_reason */
    char peer[COHAVORA_RC_MAX_STR_BUF];
    char request[COHAVORA_RC_MAX_STR_BUF];
    char grant[COHAVORA_RC_MAX_STR_BUF];
    char track[COHAVORA_RC_MAX_STR_BUF];
    int32_t width;
    int32_t height;
    uint64_t input_epoch;
    uint8_t input_paused;
    uint8_t controller_paused;
    uint8_t hosting;
    uint8_t reserved;
    cohavora_rc_capabilities capabilities;
} cohavora_rc_projection;

typedef struct cohavora_rc_peer {
    const char* identity;
    uint64_t generation;
    uint64_t incarnation;
} cohavora_rc_peer;

typedef struct cohavora_rc_screen_binding {
    uint32_t struct_size;
    uint32_t source_kind; /* 0 = screen, 1 = window */
    intptr_t source_id;
    int32_t physical_x;
    int32_t physical_y;
    int32_t physical_width;
    int32_t physical_height;
    uint64_t source_epoch;
    char share_session_id[COHAVORA_RC_MAX_STR_BUF];
} cohavora_rc_screen_binding;

typedef struct cohavora_rc_runtime_callbacks {
    uint32_t struct_size;
    void* user_data;
    uint8_t (*send_wire)(const char* peer_identity, const uint8_t* wire, size_t wire_len, void* user_data);
    uint8_t (*peer_current)(const char* peer_identity, uint64_t generation, uint64_t incarnation, void* user_data);
    uint8_t (*query_surface)(
        cohavora_rc_screen_binding* out_binding,
        char* out_track_buf,
        size_t out_track_cap,
        void* user_data);
    void (*new_id)(char* out_buf, size_t out_cap, void* user_data);
    void (*on_projection)(const cohavora_rc_projection* projection, void* user_data);
    void (*query_capabilities)(cohavora_rc_capabilities* out_caps, void* user_data);
    uint8_t (*input_start)(const cohavora_rc_screen_binding* binding, void* user_data);
    uint8_t (*input_submit)(const cohavora_rc_input* input, uint64_t input_epoch, void* user_data);
    void (*input_pause)(uint8_t paused, void* user_data);
    void (*input_status)(uint64_t* out_epoch, uint8_t* out_paused, void* user_data);
    void (*input_stop)(void* user_data);
} cohavora_rc_runtime_callbacks;

COHAVORA_BUSINESS_C_API uint64_t cohavora_rc_now_ms(void);
COHAVORA_BUSINESS_C_API uint8_t cohavora_rc_input_valid(const cohavora_rc_input* input);
COHAVORA_BUSINESS_C_API uint8_t cohavora_rc_accepts_grant(const cohavora_rc_message* grant);
COHAVORA_BUSINESS_C_API uint8_t cohavora_rc_matches_granted_surface(
    const cohavora_rc_message* scope,
    const cohavora_rc_message* incoming);
COHAVORA_BUSINESS_C_API int32_t cohavora_rc_classify_input_admission(
    uint64_t expected_focus,
    uint64_t incoming_focus,
    uint64_t previous_epoch,
    uint64_t incoming_epoch);
COHAVORA_BUSINESS_C_API int32_t cohavora_rc_classify_sequence(
    uint64_t previous,
    uint64_t incoming);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_encode_message(
    const cohavora_rc_message* message,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_decode_message(
    const uint8_t* wire,
    size_t wire_len,
    cohavora_rc_message* out_message);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_normalize_pointer(
    double x,
    double y,
    double left,
    double top,
    double width,
    double height,
    int32_t* out_x,
    int32_t* out_y);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_map_absolute(
    uint16_t x,
    uint16_t y,
    const cohavora_rc_screen_binding* binding,
    int32_t virtual_x,
    int32_t virtual_y,
    int32_t virtual_width,
    int32_t virtual_height,
    int32_t* out_x,
    int32_t* out_y);

COHAVORA_BUSINESS_C_API cohavora_rc_runtime* cohavora_rc_runtime_create(
    const cohavora_rc_runtime_callbacks* callbacks);
COHAVORA_BUSINESS_C_API void cohavora_rc_runtime_destroy(cohavora_rc_runtime* runtime);
COHAVORA_BUSINESS_C_API int32_t cohavora_rc_runtime_state(const cohavora_rc_runtime* runtime);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_request(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_peer* peer,
    const char* track,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_consent(
    cohavora_rc_runtime* runtime,
    const char* request_id,
    uint8_t allow,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_activate(
    cohavora_rc_runtime* runtime,
    const char* grant_id,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_receive(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_message* message,
    const cohavora_rc_peer* peer,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_input(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_input* input,
    const char* grant_id,
    uint64_t now_ms,
    uint64_t input_epoch);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_pause(
    cohavora_rc_runtime* runtime,
    uint8_t paused,
    const char* grant_id,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_tick(
    cohavora_rc_runtime* runtime,
    uint64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_runtime_stop(
    cohavora_rc_runtime* runtime,
    int32_t reason);

COHAVORA_BUSINESS_C_API uint8_t cohavora_annotation_valid_envelope(
    const char* sender,
    const char* owner,
    const char* track,
    uint64_t revision,
    uint8_t in_video);
COHAVORA_BUSINESS_C_API uint8_t cohavora_annotation_should_project(
    const char* selected_owner,
    const char* selected_track,
    const char* owner,
    const char* track,
    uint64_t previous,
    uint64_t revision,
    uint8_t in_video);

/* =========================================================================
 * 3. Chat Attachments & Chunked Transfer (hot-path binary + assemblers)
 * ========================================================================= */

typedef struct cohavora_attachment_assembler cohavora_attachment_assembler;
typedef struct cohavora_outbound_attachment_queue cohavora_outbound_attachment_queue;

typedef enum cohavora_chat_packet_kind {
    COHAVORA_CHAT_PACKET_PLAIN_TEXT = 0,
    COHAVORA_CHAT_PACKET_TEXT = 1,
    COHAVORA_CHAT_PACKET_RECALL = 2,
    COHAVORA_CHAT_PACKET_MEDIA_START = 3,
    COHAVORA_CHAT_PACKET_MEDIA_CHUNK = 4,
    COHAVORA_CHAT_PACKET_MEDIA_RESUME = 5,
    COHAVORA_CHAT_PACKET_MEDIA_UNAVAILABLE = 6,
    COHAVORA_CHAT_PACKET_IGNORE = 7
} cohavora_chat_packet_kind;

typedef enum cohavora_inbound_status {
    COHAVORA_INBOUND_IGNORED = 0,
    COHAVORA_INBOUND_STARTED = 1,
    COHAVORA_INBOUND_PROGRESS = 2,
    COHAVORA_INBOUND_COMPLETED = 3,
    COHAVORA_INBOUND_FAILED = 4
} cohavora_inbound_status;

typedef enum cohavora_inbound_failure_code {
    COHAVORA_INBOUND_FAIL_NONE = 0,
    COHAVORA_INBOUND_FAIL_INVALID_PACKET = 1,
    COHAVORA_INBOUND_FAIL_MISSING_OR_INVALID_HASH = 2,
    COHAVORA_INBOUND_FAIL_HASH_MISMATCH = 3,
    COHAVORA_INBOUND_FAIL_SIZE_MISMATCH = 4,
    COHAVORA_INBOUND_FAIL_UNAVAILABLE = 5,
    COHAVORA_INBOUND_FAIL_TIMEOUT = 6,
    COHAVORA_INBOUND_FAIL_SENDER_LEFT = 7,
    COHAVORA_INBOUND_FAIL_CANCELLED = 8,
    COHAVORA_INBOUND_FAIL_ENCRYPTION_CHANGED = 9,
    COHAVORA_INBOUND_FAIL_DECODE_ERROR = 10
} cohavora_inbound_failure_code;

typedef enum cohavora_outbound_action {
    COHAVORA_OUTBOUND_IDLE = 0,
    COHAVORA_OUTBOUND_WAIT_BACKPRESSURE = 1,
    COHAVORA_OUTBOUND_SEND_REPLAY_PACKET = 2,
    COHAVORA_OUTBOUND_SEND_PRIMARY_PACKET = 3
} cohavora_outbound_action;

/* Strings and slices are borrowed only for the duration of the visitor callback. */
typedef struct cohavora_chat_parsed_packet_view {
    uint32_t struct_size;
    int32_t kind; /* cohavora_chat_packet_kind */
    uint8_t is_private;
    uint8_t reserved[3];
    const char* to_identity;
    const char* message_id;
    const char* text;
    int64_t seq;
    const char* transfer_id;
    const char* media_type;
    const char* file_name;
    int64_t total_size;
    int32_t total_chunks;
    int32_t chunk_index;
    const char* chunk_data;
    int32_t resume_version;
    const char* file_hash_hex;
    const int32_t* missing_chunks;
    size_t missing_chunk_count;
} cohavora_chat_parsed_packet_view;

typedef void (*cohavora_chat_parsed_packet_visitor_fn)(
    const cohavora_chat_parsed_packet_view* view,
    void* user_data);

typedef struct cohavora_participant_identity_key {
    uint64_t native_room_generation;
    uint64_t incarnation;
    const char* sid;
    const char* identity;
} cohavora_participant_identity_key;

typedef struct cohavora_inbound_transfer_key {
    uint64_t coordinator_session;
    uint64_t native_room_generation;
    uint64_t participant_incarnation;
    uint64_t encryption_revision;
    const char* wire_transfer_id;
} cohavora_inbound_transfer_key;

/* Pointers inside cohavora_attachment_step_view are borrowed for the callback only. */
typedef struct cohavora_attachment_step_view {
    uint32_t struct_size;
    int32_t status;       /* cohavora_inbound_status */
    int32_t failure_code; /* cohavora_inbound_failure_code */
    cohavora_inbound_transfer_key key;
    cohavora_inbound_transfer_key previous_key;
    const char* ui_transfer_id;
    const char* sender_identity;
    const char* sender_name;
    const char* media_type;
    const char* file_name;
    const char* file_hash_hex;
    int64_t total_size;
    int64_t seq;
    int32_t progress;
    uint8_t is_private;
    uint8_t started_now;
    uint8_t had_active_transfer;
    uint8_t reserved;
    const char* recipient_identity;
    const uint8_t* completed_bytes;
    size_t completed_bytes_len;
} cohavora_attachment_step_view;

typedef struct cohavora_attachment_resume_view {
    uint32_t struct_size;
    cohavora_inbound_transfer_key key;
    const char* ui_transfer_id;
    cohavora_participant_identity_key sender_key;
    const char* request_json;
    size_t request_json_len;
} cohavora_attachment_resume_view;

typedef void (*cohavora_attachment_step_visitor_fn)(
    const cohavora_attachment_step_view* step,
    void* user_data);

typedef void (*cohavora_attachment_resume_visitor_fn)(
    const cohavora_attachment_resume_view* resume,
    void* user_data);

typedef uint8_t (*cohavora_attachment_is_active_fn)(
    const cohavora_inbound_transfer_key* key,
    const cohavora_participant_identity_key* sender_key,
    void* user_data);

typedef struct cohavora_outbound_enqueue_view {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t reserved[3];
    const char* error_code;
    const char* message_id;
    const char* transfer_id;
    const char* file_hash_hex;
    int32_t total_chunks;
    int64_t total_size;
    int64_t seq;
    const char* start_packet_json;
    size_t start_packet_json_len;
} cohavora_outbound_enqueue_view;

typedef struct cohavora_outbound_send_step_view {
    uint32_t struct_size;
    int32_t action; /* cohavora_outbound_action */
    const char* message_id;
    const char* transfer_id;
    const char* media_type;
    int64_t total_size;
    int32_t progress;
    uint8_t completed;
    uint8_t reserved[3];
    const char* const* destinations;
    size_t destination_count;
    const char* packet_json;
    size_t packet_json_len;
} cohavora_outbound_send_step_view;

typedef struct cohavora_outbound_cancelled_view {
    uint32_t struct_size;
    const char* message_id;
    const char* transfer_id;
    const char* media_type;
    int64_t total_size;
} cohavora_outbound_cancelled_view;

typedef struct cohavora_outbound_resume_view {
    uint32_t struct_size;
    uint8_t queued_replay;
    uint8_t emit_unavailable;
    uint8_t reserved[6];
    const char* unavailable_packet_json;
    size_t unavailable_packet_json_len;
    const char* destination_identity;
} cohavora_outbound_resume_view;

typedef void (*cohavora_outbound_enqueue_visitor_fn)(
    const cohavora_outbound_enqueue_view* result,
    void* user_data);
typedef void (*cohavora_outbound_send_step_visitor_fn)(
    const cohavora_outbound_send_step_view* step,
    void* user_data);
typedef void (*cohavora_outbound_cancelled_visitor_fn)(
    const cohavora_outbound_cancelled_view* item,
    void* user_data);
typedef void (*cohavora_outbound_resume_visitor_fn)(
    const cohavora_outbound_resume_view* result,
    void* user_data);

COHAVORA_BUSINESS_C_API void cohavora_chat_compute_sha256(
    const uint8_t* data,
    size_t size,
    uint8_t out_digest[32]);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_format_sha256_hex_lower(
    const uint8_t digest[32],
    char* out_buf,
    size_t out_cap);
COHAVORA_BUSINESS_C_API uint8_t cohavora_chat_parse_sha256_hex_strict(
    const char* hex,
    uint8_t out_digest[32]);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_encode_base64(
    const uint8_t* data,
    size_t size,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_decode_base64_strict(
    const char* input,
    size_t input_len,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_parse_packet(
    const char* raw_bytes,
    size_t raw_len,
    const char* local_identity,
    cohavora_chat_parsed_packet_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_build_text_json(
    const char* message_id,
    const char* text,
    int64_t seq,
    uint8_t is_private,
    const char* to_identity,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_build_recall_json(
    const char* message_id,
    uint8_t is_private,
    const char* to_identity,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_build_media_unavailable_json(
    const char* transfer_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_build_media_resume_json(
    const char* transfer_id,
    const int32_t* missing_chunks,
    size_t missing_chunk_count,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_attachment_assembler* cohavora_attachment_assembler_create(void);
COHAVORA_BUSINESS_C_API void cohavora_attachment_assembler_destroy(
    cohavora_attachment_assembler* assembler);
COHAVORA_BUSINESS_C_API size_t cohavora_attachment_assembler_active_count(
    const cohavora_attachment_assembler* assembler);
COHAVORA_BUSINESS_C_API size_t cohavora_attachment_assembler_terminal_count(
    const cohavora_attachment_assembler* assembler);
COHAVORA_BUSINESS_C_API void cohavora_attachment_assembler_set_defer_completion_commit(
    cohavora_attachment_assembler* assembler,
    uint8_t defer);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_on_media_packet_raw(
    cohavora_attachment_assembler* assembler,
    uint64_t coordinator_session,
    uint64_t encryption_revision,
    const cohavora_participant_identity_key* sender,
    const char* sender_name,
    const char* local_identity,
    const char* raw_bytes,
    size_t raw_len,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_on_media_unavailable(
    cohavora_attachment_assembler* assembler,
    uint64_t coordinator_session,
    uint64_t encryption_revision,
    const cohavora_participant_identity_key* sender,
    const char* wire_transfer_id,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_cancel_transfer(
    cohavora_attachment_assembler* assembler,
    const char* ui_transfer_id,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_cancel_participant_transfers(
    cohavora_attachment_assembler* assembler,
    const cohavora_participant_identity_key* sender,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_on_encryption_changed(
    cohavora_attachment_assembler* assembler,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_clear_all(
    cohavora_attachment_assembler* assembler,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_restore_participant_transfers(
    cohavora_attachment_assembler* assembler,
    const cohavora_participant_identity_key* old_sender,
    const cohavora_participant_identity_key* new_sender,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API void cohavora_attachment_assembler_commit_completed_transfer(
    cohavora_attachment_assembler* assembler,
    const cohavora_inbound_transfer_key* key,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API void cohavora_attachment_assembler_reset_completion_queued(
    cohavora_attachment_assembler* assembler,
    const cohavora_inbound_transfer_key* key);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_tick_recovery(
    cohavora_attachment_assembler* assembler,
    int64_t now_ms,
    uint8_t force,
    const char* const* peer_identities,
    const char* const* peer_sids,
    size_t peer_count,
    const char* const* valid_sender_identities,
    size_t valid_sender_count,
    cohavora_attachment_is_active_fn is_active_fn,
    void* is_active_user_data,
    cohavora_attachment_step_visitor_fn failure_visitor,
    cohavora_attachment_resume_visitor_fn resume_visitor,
    void* visitor_user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_attachment_assembler_find_active_key_by_ui_id(
    const cohavora_attachment_assembler* assembler,
    const char* ui_id,
    uint64_t* out_coordinator_session,
    uint64_t* out_native_room_generation,
    uint64_t* out_participant_incarnation,
    uint64_t* out_encryption_revision,
    char* out_wire_transfer_id_buf,
    size_t out_wire_transfer_id_cap);

COHAVORA_BUSINESS_C_API cohavora_outbound_attachment_queue* cohavora_outbound_queue_create(void);
COHAVORA_BUSINESS_C_API void cohavora_outbound_queue_destroy(
    cohavora_outbound_attachment_queue* queue);
COHAVORA_BUSINESS_C_API uint8_t cohavora_outbound_queue_empty(
    const cohavora_outbound_attachment_queue* queue);
COHAVORA_BUSINESS_C_API size_t cohavora_outbound_queue_pending_count(
    const cohavora_outbound_attachment_queue* queue);
COHAVORA_BUSINESS_C_API size_t cohavora_outbound_queue_cache_count(
    const cohavora_outbound_attachment_queue* queue);
COHAVORA_BUSINESS_C_API uint8_t cohavora_outbound_queue_has_pending_primary_commit(
    const cohavora_outbound_attachment_queue* queue,
    const char* transfer_id);
COHAVORA_BUSINESS_C_API void cohavora_outbound_queue_clear_peer_replays(
    cohavora_outbound_attachment_queue* queue,
    const char* recipient_identity);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_enqueue(
    cohavora_outbound_attachment_queue* queue,
    const char* message_id,
    const char* media_type,
    const char* file_name,
    const uint8_t* data,
    size_t size,
    int64_t seq,
    const char* recipient_identity,
    const char* const* authorized_recipients,
    size_t authorized_count,
    int64_t now_ms,
    cohavora_outbound_enqueue_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_poll_next_packet(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms,
    uint64_t sctp_buffered_bytes,
    const char* const* active_peers,
    size_t active_peer_count,
    cohavora_outbound_send_step_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API void cohavora_outbound_queue_mark_current_packet_sent(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_handle_resume_request_raw(
    cohavora_outbound_attachment_queue* queue,
    const char* sender_identity,
    const char* local_identity,
    const char* raw_bytes,
    size_t raw_len,
    int64_t now_ms,
    cohavora_outbound_resume_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_cancel_by_id(
    cohavora_outbound_attachment_queue* queue,
    const char* message_or_transfer_id,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_clear_all(
    cohavora_outbound_attachment_queue* queue,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API void cohavora_outbound_queue_prune_cache(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms);

/* =========================================================================
 * 4. Session Lifecycle & OS Network Hint
 * ========================================================================= */

typedef struct cohavora_session_lifecycle cohavora_session_lifecycle;

typedef enum cohavora_startup_mode {
    COHAVORA_STARTUP_BATCH_ALL_OR_NOTHING = 0,
    COHAVORA_STARTUP_PER_TRACK_INDEPENDENT = 1
} cohavora_startup_mode;

typedef enum cohavora_reconnect_media_policy {
    COHAVORA_RECONNECT_PRESERVE_INTENT = 0,
    COHAVORA_RECONNECT_MUTE_ON_RECONNECT = 1
} cohavora_reconnect_media_policy;

typedef enum cohavora_track_startup_requirement {
    COHAVORA_TRACK_REQ_NOT_REQUESTED = 0,
    COHAVORA_TRACK_REQ_OPTIONAL = 1,
    COHAVORA_TRACK_REQ_REQUIRED = 2
} cohavora_track_startup_requirement;

typedef enum cohavora_track_startup_state {
    COHAVORA_TRACK_STATE_SKIPPED = 0,
    COHAVORA_TRACK_STATE_PENDING = 1,
    COHAVORA_TRACK_STATE_READY = 2,
    COHAVORA_TRACK_STATE_PERMISSION_DENIED = 3,
    COHAVORA_TRACK_STATE_FAILED = 4,
    COHAVORA_TRACK_STATE_CANCELLED = 5
} cohavora_track_startup_state;

typedef enum cohavora_session_phase {
    COHAVORA_SESSION_PHASE_IDLE = 0,
    COHAVORA_SESSION_PHASE_CONNECTING_ROOM = 1,
    COHAVORA_SESSION_PHASE_ROOM_CONNECTED = 2,
    COHAVORA_SESSION_PHASE_STARTING_LOCAL_MEDIA = 3,
    COHAVORA_SESSION_PHASE_IN_MEETING = 4,
    COHAVORA_SESSION_PHASE_RECONNECTING = 5,
    COHAVORA_SESSION_PHASE_ROLLING_BACK = 6,
    COHAVORA_SESSION_PHASE_LEAVING = 7,
    COHAVORA_SESSION_PHASE_FAILED = 8
} cohavora_session_phase;

typedef enum cohavora_startup_outcome {
    COHAVORA_STARTUP_OUTCOME_PENDING = 0,
    COHAVORA_STARTUP_OUTCOME_COMMITTED = 1,
    COHAVORA_STARTUP_OUTCOME_DEGRADED_PARTIAL = 2,
    COHAVORA_STARTUP_OUTCOME_DEGRADED_LISTEN_ONLY = 3,
    COHAVORA_STARTUP_OUTCOME_FAILED = 4,
    COHAVORA_STARTUP_OUTCOME_CANCELLED = 5
} cohavora_startup_outcome;

typedef enum cohavora_lifecycle_track_kind {
    COHAVORA_LIFECYCLE_TRACK_AUDIO = 0,
    COHAVORA_LIFECYCLE_TRACK_VIDEO = 1
} cohavora_lifecycle_track_kind;

#define COHAVORA_SESSION_ACTION_NONE                     UINT32_C(0)
#define COHAVORA_SESSION_ACTION_PRESENT_ROOM             (UINT32_C(1) << 0)
#define COHAVORA_SESSION_ACTION_START_LOCAL_MEDIA        (UINT32_C(1) << 1)
#define COHAVORA_SESSION_ACTION_NOTIFY_OPERATIONAL_READY (UINT32_C(1) << 2)
#define COHAVORA_SESSION_ACTION_NOTIFY_DEGRADED          (UINT32_C(1) << 3)
#define COHAVORA_SESSION_ACTION_ROLLBACK_ROOM            (UINT32_C(1) << 4)
#define COHAVORA_SESSION_ACTION_TEARDOWN_SESSION         (UINT32_C(1) << 5)
#define COHAVORA_SESSION_ACTION_STOP_AND_MUTE_MEDIA      (UINT32_C(1) << 6)
#define COHAVORA_SESSION_ACTION_CLEANUP_LATE_TRACK       (UINT32_C(1) << 7)
#define COHAVORA_SESSION_ACTION_NOTIFY_SESSION_ENDED     (UINT32_C(1) << 8)

typedef struct cohavora_session_start_config {
    uint32_t struct_size;
    uint64_t session_generation;
    int32_t startup_mode;       /* cohavora_startup_mode */
    int32_t reconnect_policy;   /* cohavora_reconnect_media_policy */
    int32_t audio_requirement;  /* cohavora_track_startup_requirement */
    int32_t video_requirement;  /* cohavora_track_startup_requirement */
    uint8_t encryption_required;
    uint8_t reserved[7];
} cohavora_session_start_config;

typedef struct cohavora_session_lifecycle_snapshot {
    uint32_t struct_size;
    uint64_t session_generation;
    uint64_t native_room_generation;
    int32_t phase;            /* cohavora_session_phase */
    int32_t startup_outcome;  /* cohavora_startup_outcome */
    int32_t audio_state;      /* cohavora_track_startup_state */
    int32_t video_state;      /* cohavora_track_startup_state */
    uint8_t encryption_required;
    uint8_t room_presentable;
    uint8_t startup_committed;
    uint8_t startup_terminal;
    uint8_t listen_only;
    uint8_t reconnect_pending;
    uint8_t operational_ready;
    uint8_t allow_auto_resume_media_after_reconnect;
    uint32_t stale_event_count;
    uint32_t reserved;
} cohavora_session_lifecycle_snapshot;

typedef struct cohavora_session_transition_result {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t reserved[3];
    uint32_t actions;
    cohavora_session_lifecycle_snapshot snapshot;
} cohavora_session_transition_result;

typedef enum cohavora_network_path_presence {
    COHAVORA_NET_PATH_UNKNOWN = 0,
    COHAVORA_NET_PATH_MISSING = 1,
    COHAVORA_NET_PATH_PRESENT = 2
} cohavora_network_path_presence;

typedef enum cohavora_network_path_hint {
    COHAVORA_NET_HINT_NONE = 0,
    COHAVORA_NET_HINT_MISSING = 1,
    COHAVORA_NET_HINT_CHANGED = 2,
    COHAVORA_NET_HINT_AVAILABLE_AGAIN = 3
} cohavora_network_path_hint;

COHAVORA_BUSINESS_C_API cohavora_session_lifecycle* cohavora_session_lifecycle_create(void);
COHAVORA_BUSINESS_C_API void cohavora_session_lifecycle_destroy(
    cohavora_session_lifecycle* lifecycle);
COHAVORA_BUSINESS_C_API void cohavora_session_lifecycle_reset(
    cohavora_session_lifecycle* lifecycle);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_snapshot_get(
    const cohavora_session_lifecycle* lifecycle,
    cohavora_session_lifecycle_snapshot* out_snapshot);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_begin(
    cohavora_session_lifecycle* lifecycle,
    const cohavora_session_start_config* config,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_connect_failed(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_room_connected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    uint64_t native_room_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_batch_media_published(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_batch_media_failed(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_track_startup_result(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    int32_t track_kind,
    int32_t track_state,
    uint8_t fatal_encryption_error,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_reconnecting(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_reconnected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    uint64_t native_room_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_cancel_or_leave(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_on_disconnected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_session_lifecycle_complete_teardown(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result);
COHAVORA_BUSINESS_C_API int32_t cohavora_network_observe_path(
    int32_t previous_presence,
    int32_t current_presence,
    uint8_t different_path);

/* =========================================================================
 * 5. Media Intent Arbitration
 * ========================================================================= */

typedef struct cohavora_media_intent cohavora_media_intent;

#define COHAVORA_INTERRUPT_NONE                  UINT32_C(0)
#define COHAVORA_INTERRUPT_SYSTEM_SUSPEND        (UINT32_C(1) << 0)
#define COHAVORA_INTERRUPT_SCREEN_LOCK           (UINT32_C(1) << 1)
#define COHAVORA_INTERRUPT_APP_BACKGROUND        (UINT32_C(1) << 2)
#define COHAVORA_INTERRUPT_AUDIO_FOCUS_TRANSIENT (UINT32_C(1) << 3)
#define COHAVORA_INTERRUPT_AUDIO_FOCUS_PERMANENT (UINT32_C(1) << 4)
#define COHAVORA_INTERRUPT_SYSTEM_CALL           (UINT32_C(1) << 5)
#define COHAVORA_INTERRUPT_CAMERA_UNAVAILABLE    (UINT32_C(1) << 6)
#define COHAVORA_INTERRUPT_MIC_UNAVAILABLE       (UINT32_C(1) << 7)
#define COHAVORA_INTERRUPT_NETWORK_RECONNECT     (UINT32_C(1) << 8)

#define COHAVORA_MEDIA_ACTION_NONE                   UINT32_C(0)
#define COHAVORA_MEDIA_ACTION_SUSPEND_MIC            (UINT32_C(1) << 0)
#define COHAVORA_MEDIA_ACTION_RESUME_MIC             (UINT32_C(1) << 1)
#define COHAVORA_MEDIA_ACTION_SUSPEND_CAM            (UINT32_C(1) << 2)
#define COHAVORA_MEDIA_ACTION_RESUME_CAM             (UINT32_C(1) << 3)
#define COHAVORA_MEDIA_ACTION_RECOVER_CAMERA         (UINT32_C(1) << 4)
#define COHAVORA_MEDIA_ACTION_PAUSE_SHARE            (UINT32_C(1) << 5)
#define COHAVORA_MEDIA_ACTION_RESUME_SHARE           (UINT32_C(1) << 6)
#define COHAVORA_MEDIA_ACTION_APPLY_SHARE_QUALITY    (UINT32_C(1) << 7)
#define COHAVORA_MEDIA_ACTION_ROLLBACK_SHARE_QUALITY (UINT32_C(1) << 8)

typedef enum cohavora_share_quality_status {
    COHAVORA_SHARE_QUALITY_IDLE = 0,
    COHAVORA_SHARE_QUALITY_PENDING = 1,
    COHAVORA_SHARE_QUALITY_APPLIED = 2,
    COHAVORA_SHARE_QUALITY_FALLBACK = 3,
    COHAVORA_SHARE_QUALITY_REJECTED = 4
} cohavora_share_quality_status;

typedef struct cohavora_media_intent_snapshot {
    uint32_t struct_size;
    uint64_t session_generation;
    int32_t reconnect_policy; /* cohavora_reconnect_media_policy */
    uint32_t active_interrupts;
    uint8_t mic_desired;
    uint8_t mic_effective;
    uint8_t mic_suspended_by_system;
    uint8_t mic_auto_resume_permitted;
    uint8_t cam_desired;
    uint8_t cam_effective;
    uint8_t cam_suspended_by_system;
    uint8_t cam_auto_resume_permitted;
    uint8_t share_active;
    uint8_t share_user_paused;
    uint8_t share_system_paused;
    uint8_t share_effective_paused;
    uint8_t share_auto_resume_permitted;
    uint8_t share_quality_status; /* cohavora_share_quality_status */
    uint8_t reserved[2];
    uint64_t share_quality_revision;
    int32_t requested_share_quality;
    int32_t effective_share_quality;
    uint32_t stale_event_count;
    uint32_t reserved2;
    char preferred_camera_id[256];
    char selected_camera_id[256];
} cohavora_media_intent_snapshot;

typedef struct cohavora_media_intent_transition {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t reserved[3];
    uint32_t actions;
    cohavora_media_intent_snapshot snapshot;
} cohavora_media_intent_transition;

COHAVORA_BUSINESS_C_API cohavora_media_intent* cohavora_media_intent_create(void);
COHAVORA_BUSINESS_C_API void cohavora_media_intent_destroy(cohavora_media_intent* controller);
COHAVORA_BUSINESS_C_API void cohavora_media_intent_reset(cohavora_media_intent* controller);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_snapshot_get(
    const cohavora_media_intent* controller,
    cohavora_media_intent_snapshot* out_snapshot);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_begin_session(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t reconnect_policy,
    uint8_t initial_mic_desired,
    uint8_t initial_cam_desired,
    const char* preferred_camera_id,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_set_user_mic_desired(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t desired,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_set_user_cam_desired(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t desired,
    uint8_t has_preferred_camera_id,
    const char* preferred_camera_id,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_permission_denied(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_system_interrupt(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint32_t reasons,
    uint8_t pause_share_on_interrupt,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_system_resume(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint32_t reasons,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_camera_devices_changed(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    const char* const* available_camera_ids,
    size_t available_camera_count,
    const char* active_camera_id,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_share_started(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t initial_quality_code,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_share_stopped(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_set_user_share_paused(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t paused,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_request_share_quality(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t quality_code,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_share_quality_result(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint64_t revision,
    int32_t applied_quality_code,
    int32_t quality_status,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_reconnect_started(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_reconnected(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_end_session(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition);

/* =========================================================================
 * 6. Orchestration: Call Invite, Meeting Catalog, Presence Watch
 * ========================================================================= */

typedef struct cohavora_call_invite cohavora_call_invite;
typedef struct cohavora_catalog cohavora_catalog;
typedef struct cohavora_presence cohavora_presence;

typedef enum cohavora_call_phase {
    COHAVORA_CALL_PHASE_IDLE = 0,
    COHAVORA_CALL_PHASE_OUTGOING_STARTING = 1,
    COHAVORA_CALL_PHASE_OUTGOING_RINGING = 2,
    COHAVORA_CALL_PHASE_CANCELLING = 3,
    COHAVORA_CALL_PHASE_INCOMING_RINGING = 4,
    COHAVORA_CALL_PHASE_ACCEPTING = 5,
    COHAVORA_CALL_PHASE_HANDING_OFF = 6
} cohavora_call_phase;

typedef enum cohavora_call_stream_event_kind {
    COHAVORA_CALL_EVENT_INCOMING = 0,
    COHAVORA_CALL_EVENT_ACCEPTED = 1,
    COHAVORA_CALL_EVENT_REJECTED = 2,
    COHAVORA_CALL_EVENT_CANCELLED = 3,
    COHAVORA_CALL_EVENT_TIMEOUT = 4
} cohavora_call_stream_event_kind;

typedef enum cohavora_call_terminal_reason {
    COHAVORA_CALL_TERM_NONE = 0,
    COHAVORA_CALL_TERM_REJECTED = 1,
    COHAVORA_CALL_TERM_CANCELLED = 2,
    COHAVORA_CALL_TERM_TIMEOUT = 3,
    COHAVORA_CALL_TERM_FAILED = 4
} cohavora_call_terminal_reason;

typedef struct cohavora_call_session_meta {
    uint32_t struct_size;
    uint8_t e2ee_required;
    uint8_t encryption_policy_known;
    uint8_t reserved[2];
    int32_t timeout_sec;
    int64_t expires_at_ms;
    const char* call_id;
    const char* meeting_id;
    const char* meeting_title;
    const char* mode;
    const char* media_type;
    const char* caller_user_id;
    const char* caller_nickname;
    const char* callee_user_id;
    const char* callee_nickname;
    const char* state;
} cohavora_call_session_meta;

typedef struct cohavora_call_livekit_meta {
    uint32_t struct_size;
    uint8_t e2ee_required;
    uint8_t reserved[3];
    const char* url;
    const char* token;
    const char* meeting_id;
} cohavora_call_livekit_meta;

/* Pointers inside cohavora_call_transition_view are borrowed for the callback only. */
typedef struct cohavora_call_transition_view {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t ignored_stale;
    uint8_t buffered;
    uint8_t state_changed;
    int32_t phase; /* cohavora_call_phase */
    uint64_t auth_generation;
    uint64_t call_generation;
    uint64_t stale_event_count;
    uint8_t start_ringtone;
    uint8_t stop_ringtone;
    uint8_t start_ringback;
    uint8_t stop_ringback;
    uint8_t arm_timeout;
    uint8_t disarm_timeout;
    uint8_t acquire_entry_reservation;
    uint8_t release_entry_reservation;
    int32_t timeout_ms;
    uint8_t emit_incoming;
    uint8_t emit_silent_missed;
    uint8_t emit_accepted_handoff;
    uint8_t matched_outgoing;
    uint8_t matched_incoming;
    uint8_t emit_ended;
    uint8_t has_session;
    uint8_t has_livekit;
    int32_t terminal_reason; /* cohavora_call_terminal_reason */
    const char* send_cancel_call_id;
    const char* send_reject_call_id;
    const char* send_reject_reason;
    const char* notice_code;
    cohavora_call_session_meta session;
    cohavora_call_livekit_meta livekit;
} cohavora_call_transition_view;

typedef void (*cohavora_call_transition_visitor_fn)(
    const cohavora_call_transition_view* result,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_call_invite* cohavora_call_invite_create(void);
COHAVORA_BUSINESS_C_API void cohavora_call_invite_destroy(cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API int32_t cohavora_call_invite_phase(const cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_call_invite_auth_generation(const cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_call_invite_call_generation(const cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_call_invite_stale_event_count(const cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API uint8_t cohavora_call_invite_cancel_requested_while_starting(
    const cohavora_call_invite* coord);
COHAVORA_BUSINESS_C_API int32_t cohavora_call_invite_compute_ringing_timeout_ms(
    const cohavora_call_session_meta* session,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_set_auth_generation(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_begin_outgoing(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    const char* caller_user_id,
    const char* callee_user_id,
    uint8_t local_in_meeting,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_on_outgoing_started(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const cohavora_call_session_meta* session,
    int64_t now_ms,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_begin_cancel_outgoing(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_on_cancel_outgoing_finished(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_on_outgoing_timeout(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_begin_accept_incoming(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_on_incoming_accepted(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    uint8_t ok,
    const cohavora_call_session_meta* session,
    const cohavora_call_livekit_meta* livekit,
    const char* error_code,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_reject_incoming(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_on_incoming_timeout(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_apply_stream_event(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    int32_t event_kind,
    const cohavora_call_session_meta* session,
    const cohavora_call_livekit_meta* livekit,
    int64_t now_ms,
    uint8_t local_in_meeting,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_call_invite_complete_meeting_handoff(
    cohavora_call_invite* coord,
    uint64_t auth_gen,
    uint64_t call_gen,
    cohavora_call_transition_visitor_fn visitor,
    void* user_data);

/* Meeting Catalog Coordinator */
typedef struct cohavora_catalog_refresh_begin_result {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t ignored_stale;
    uint8_t reserved[2];
    uint64_t generation;
} cohavora_catalog_refresh_begin_result;

typedef struct cohavora_catalog_refresh_complete_result {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t commit_snapshot;
    uint8_t deferred_due_to_write;
    uint8_t ignored_stale;
    uint8_t clear_loading;
    uint8_t pending_refresh;
    uint8_t reserved[2];
} cohavora_catalog_refresh_complete_result;

typedef struct cohavora_catalog_write_begin_result {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t ignored_stale;
    uint8_t reserved[2];
    uint64_t write_id;
} cohavora_catalog_write_begin_result;

typedef struct cohavora_catalog_write_complete_result {
    uint32_t struct_size;
    uint8_t accepted;
    uint8_t ignored_stale;
    uint8_t should_refresh_upcoming;
    uint8_t should_refresh_history;
} cohavora_catalog_write_complete_result;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_normalize_meeting_id(
    const char* raw,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API uint8_t cohavora_catalog_matches_active_meeting(
    const char* session_active_id,
    const char* session_active_code,
    const char* engine_active_id,
    const char* engine_active_code,
    const char* candidate_id,
    const char* candidate_code);

COHAVORA_BUSINESS_C_API cohavora_catalog* cohavora_catalog_create(void);
COHAVORA_BUSINESS_C_API void cohavora_catalog_destroy(cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API void cohavora_catalog_reset_for_auth_generation(
    cohavora_catalog* coord,
    uint64_t auth_gen);
COHAVORA_BUSINESS_C_API uint64_t cohavora_catalog_auth_generation(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_catalog_upcoming_generation(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_catalog_history_generation(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API size_t cohavora_catalog_in_flight_write_count(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API uint8_t cohavora_catalog_upcoming_refresh_pending(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API uint64_t cohavora_catalog_stale_response_count(const cohavora_catalog* coord);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_begin_upcoming_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_refresh_begin_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_complete_upcoming_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t list_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_begin_history_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_refresh_begin_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_complete_history_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t list_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_begin_detail_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    cohavora_catalog_refresh_begin_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_complete_detail_refresh(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    uint64_t detail_gen,
    uint8_t ok,
    cohavora_catalog_refresh_complete_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_begin_write(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    cohavora_catalog_write_begin_result* out_result);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_complete_write(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    uint64_t write_id,
    uint8_t ok,
    uint8_t also_refresh_history,
    cohavora_catalog_write_complete_result* out_result);
COHAVORA_BUSINESS_C_API uint8_t cohavora_catalog_set_active_meeting(
    cohavora_catalog* coord,
    uint64_t auth_gen,
    const char* meeting_id,
    const char* meeting_code);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_catalog_get_active_meeting(
    const cohavora_catalog* coord,
    char* out_id_buf,
    size_t out_id_cap,
    char* out_code_buf,
    size_t out_code_cap);

/* Presence Watch Coordinator */
typedef enum cohavora_presence_viewport_source {
    COHAVORA_PRESENCE_SOURCE_PAGE = 0,
    COHAVORA_PRESENCE_SOURCE_PICKER = 1
} cohavora_presence_viewport_source;

typedef void (*cohavora_presence_plan_visitor_fn)(
    uint8_t should_send,
    const char* const* fixed_ids,
    size_t fixed_count,
    const char* const* viewport_ids,
    size_t viewport_count,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_presence* cohavora_presence_create(void);
COHAVORA_BUSINESS_C_API void cohavora_presence_destroy(cohavora_presence* coord);
COHAVORA_BUSINESS_C_API void cohavora_presence_reset(
    cohavora_presence* coord,
    uint64_t auth_gen);
COHAVORA_BUSINESS_C_API uint64_t cohavora_presence_auth_generation(const cohavora_presence* coord);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_presence_set_fixed_ids(
    cohavora_presence* coord,
    uint64_t auth_gen,
    const char* const* ids,
    size_t id_count,
    uint8_t stream_connected,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API int64_t cohavora_presence_set_viewport_ids(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int32_t source,
    const char* const* ids,
    size_t id_count,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API int64_t cohavora_presence_clear_viewport_source(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int32_t source,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API int64_t cohavora_presence_next_due_delay_ms(
    const cohavora_presence* coord,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_presence_flush_if_due(
    cohavora_presence* coord,
    uint64_t auth_gen,
    int64_t now_ms,
    uint8_t stream_connected,
    uint8_t force,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_presence_on_stream_connected(
    cohavora_presence* coord,
    uint64_t auth_gen,
    cohavora_presence_plan_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API void cohavora_presence_on_stream_disconnected(
    cohavora_presence* coord,
    uint64_t auth_gen);

/* =========================================================================
 * 7. Account Scope, Auth Request Policy & Event Retry Policy
 * ========================================================================= */

typedef enum cohavora_saved_session_decision {
    COHAVORA_SAVED_SESSION_INVALID = 0,
    COHAVORA_SAVED_SESSION_MANUAL_ONLY = 1,
    COHAVORA_SAVED_SESSION_RESTORE = 2
} cohavora_saved_session_decision;

typedef enum cohavora_credential_rejection {
    COHAVORA_CRED_REJECTION_NONE = 0,
    COHAVORA_CRED_REJECTION_EXPIRED = 1,
    COHAVORA_CRED_REJECTION_INVALID = 2,
    COHAVORA_CRED_REJECTION_REPLACED = 3
} cohavora_credential_rejection;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_account_service_scope(
    const char* endpoint,
    const char* account,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API int32_t cohavora_account_evaluate_saved_session(
    uint8_t binding_matches,
    uint8_t has_token,
    uint8_t automatic,
    uint8_t auto_login_allowed);
COHAVORA_BUSINESS_C_API int32_t cohavora_auth_classify_credential_rejection(
    int32_t business_code);
COHAVORA_BUSINESS_C_API uint8_t cohavora_auth_can_retry_without_response(
    const char* path);
COHAVORA_BUSINESS_C_API int64_t cohavora_events_retry_delay_ms(
    int64_t initial_ms,
    int64_t maximum_ms,
    int32_t attempt,
    int32_t jitter_permille);

/* =========================================================================
 * 8. Prejoin Device Check, Meeting Minutes Policy & Ed25519 Verification
 * ========================================================================= */

typedef enum cohavora_device_check_status {
    COHAVORA_DEVICE_CHECK_UNCHECKED = 0,
    COHAVORA_DEVICE_CHECK_VERIFIED = 1,
    COHAVORA_DEVICE_CHECK_FAILED = 2,
    COHAVORA_DEVICE_CHECK_STALE = 3,
    COHAVORA_DEVICE_CHECK_UNAVAILABLE = 4
} cohavora_device_check_status;

typedef struct cohavora_minutes_line {
    const char* speaker;
    const char* text;
    uint8_t final_caption;
    uint8_t is_caption;
} cohavora_minutes_line;

typedef void (*cohavora_minutes_selection_visitor_fn)(
    const size_t* highlights,
    size_t highlight_count,
    const size_t* decisions,
    size_t decision_count,
    const size_t* tasks,
    size_t task_count,
    void* user_data);

COHAVORA_BUSINESS_C_API int32_t cohavora_prejoin_evaluate_device_check(
    int32_t observed_status,
    int64_t age_ms,
    uint8_t same_device,
    uint8_t available);
COHAVORA_BUSINESS_C_API const char* cohavora_prejoin_device_check_status_name(
    int32_t status);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_minutes_extract(
    const cohavora_minutes_line* lines,
    size_t line_count,
    size_t max_highlights,
    size_t max_tasks,
    cohavora_minutes_selection_visitor_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ed25519_verify(
    const uint8_t* payload,
    size_t payload_len,
    const uint8_t* signature,
    size_t signature_len,
    const uint8_t* public_key,
    size_t public_key_len);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_BUSINESS_C_H */
