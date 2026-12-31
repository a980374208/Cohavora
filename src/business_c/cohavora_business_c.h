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
 * cohavora_business_c ABI v1 (frozen stable release).
 * Pure C11 interface exposing cohavora_business_core without Qt, WebRTC,
 * Protobuf, or ASIO dependencies.
 */
#define COHAVORA_BUSINESS_C_ABI_VERSION UINT32_C(1)
#define COHAVORA_BUSINESS_C_ABI_TAG "v1"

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
    COHAVORA_RC_KEYS_POINTER_ONLY = 3,
    COHAVORA_RC_KEYS_USB_HID = 4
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
    uint8_t key_encoding; /* cohavora_rc_key_encoding */
    uint8_t reserved;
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
    uint8_t negotiated_keys; /* cohavora_rc_key_encoding */
    uint8_t reserved[6];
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
COHAVORA_BUSINESS_C_API uint8_t cohavora_rc_is_valid_usb_hid_usage(uint16_t hid_usage);
COHAVORA_BUSINESS_C_API uint16_t cohavora_rc_win_set1_to_usb_hid(
    uint8_t scan_code,
    uint8_t extended);
COHAVORA_BUSINESS_C_API uint8_t cohavora_rc_usb_hid_to_win_set1(
    uint16_t hid_usage,
    uint8_t* out_scan_code,
    uint8_t* out_extended);
COHAVORA_BUSINESS_C_API uint16_t cohavora_rc_linux_evdev_to_usb_hid(uint32_t evdev_code);
COHAVORA_BUSINESS_C_API uint32_t cohavora_rc_usb_hid_to_linux_evdev(uint16_t hid_usage);
COHAVORA_BUSINESS_C_API uint16_t cohavora_rc_macos_cgkeycode_to_usb_hid(uint16_t cg_keycode);
COHAVORA_BUSINESS_C_API int32_t cohavora_rc_usb_hid_to_macos_cgkeycode(uint16_t hid_usage);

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
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_build_attachment_cache_filename(
    const char* scope_id,
    const char* raw_file_name,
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
/* After authorizing recall, retire exactly the original wire transfer, including cached replays. */
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_outbound_queue_recall_by_transfer_id(
    cohavora_outbound_attachment_queue* queue,
    const char* transfer_id,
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

typedef enum cohavora_media_prep_state {
    COHAVORA_MEDIA_PREP_NOT_STARTED = 0,
    COHAVORA_MEDIA_PREP_SKIPPED_BY_INTENT = 1,
    COHAVORA_MEDIA_PREP_ATTEMPTED = 2
} cohavora_media_prep_state;

#define COHAVORA_MEDIA_INTENT_SNAPSHOT_VERSION_V2 UINT32_C(2)

/*
 * Set only the outer struct_size before snapshot_get_v2. The returned base
 * and extensions describe the same controller state. Attempted does not imply
 * device readiness. A zero revision means no request or no acknowledgement,
 * respectively. A nonzero request is confirmed only when its applied revision
 * matches within the same session_generation.
 */
typedef struct cohavora_media_intent_snapshot_v2 {
    uint32_t struct_size;
    uint32_t version;
    cohavora_media_intent_snapshot base;
    uint8_t mic_prep_state; /* cohavora_media_prep_state */
    uint8_t cam_prep_state; /* cohavora_media_prep_state */
    uint8_t reserved[6];
    uint64_t mic_mute_revision;
    uint64_t applied_mic_mute_revision;
    uint64_t cam_mute_revision;
    uint64_t applied_cam_mute_revision;
} cohavora_media_intent_snapshot_v2;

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
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_snapshot_get_v2(
    const cohavora_media_intent* controller,
    cohavora_media_intent_snapshot_v2* out_snapshot);
/*
 * Serialize calls on the controller. Use is_video=0 for mic, 1 for camera.
 * Report prep attempts in order. For mute completion pass the generation and
 * revision captured when issuing the operation. Stale events return OK with
 * accepted=0 in the optional v1 transition.
 */
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_mark_prep_state(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    int32_t state, /* cohavora_media_prep_state */
    cohavora_media_intent_transition* out_transition);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_media_intent_on_mute_applied(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    uint64_t revision,
    cohavora_media_intent_transition* out_transition);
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

typedef enum cohavora_credential_rejection_v2 {
    COHAVORA_CRED_V2_NONE = 0,
    COHAVORA_CRED_V2_RECOVERABLE_ACCESS_EXPIRED = 1,
    COHAVORA_CRED_V2_TERMINAL_DUPLICATED_LOGIN = 2,
    COHAVORA_CRED_V2_TERMINAL_PASSWORD_CHANGED = 3,
    COHAVORA_CRED_V2_TERMINAL_ACCOUNT_DISABLED = 4,
    COHAVORA_CRED_V2_TERMINAL_SESSION_REVOKED = 5,
    COHAVORA_CRED_V2_TERMINAL_REFRESH_EXPIRED = 6,
    COHAVORA_CRED_V2_TRANSIENT_BACKEND_UNAVAILABLE = 7
} cohavora_credential_rejection_v2;

typedef enum cohavora_session_recovery_action {
    COHAVORA_RECOVERY_IGNORE = 0,
    COHAVORA_RECOVERY_SILENT_REFRESH_REPLAY = 1,
    COHAVORA_RECOVERY_KEEP_SESSION_BACKOFF = 2,
    COHAVORA_RECOVERY_FORCE_LOGOUT = 3
} cohavora_session_recovery_action;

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
COHAVORA_BUSINESS_C_API int32_t cohavora_auth_classify_rejection_v2(
    int32_t http_status,
    int32_t business_code,
    const char* ws_or_header_reason);
COHAVORA_BUSINESS_C_API uint8_t cohavora_auth_can_replay_after_refresh(
    const char* path);
COHAVORA_BUSINESS_C_API int64_t cohavora_auth_next_proactive_refresh_delay_ms(
    int64_t client_now_ms,
    int64_t server_clock_offset_ms,
    int64_t access_issued_at_ms,
    int64_t access_expires_at_ms,
    int32_t jitter_permille);
COHAVORA_BUSINESS_C_API int32_t cohavora_auth_decide_recovery_action(
    int32_t rejection_v2,
    uint8_t refresh_transport_failed,
    uint8_t has_refresh_token);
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

/* =========================================================================
 * 9. Offline Speech Recognition (dynamic Vosk / Sherpa backend)
 * ========================================================================= */

typedef struct cohavora_offline_asr cohavora_offline_asr;

typedef struct cohavora_offline_asr_options {
    uint32_t struct_size;
    uint32_t reserved;
    int64_t partial_throttle_ms; /* <= 0 defaults to 350 ms */
    const char* model_path;
    const char* language;        /* NULL or empty defaults to "zh" */
} cohavora_offline_asr_options;

typedef struct cohavora_offline_asr_caption {
    uint32_t struct_size;
    uint8_t is_final;
    uint8_t reserved[3];
    const char* speaker;
    const char* track;
    const char* segment_id;
    const char* text;
    const char* language;
} cohavora_offline_asr_caption;

typedef void (*cohavora_offline_asr_caption_fn)(
    const cohavora_offline_asr_caption* caption,
    void* user_data);

COHAVORA_BUSINESS_C_API void cohavora_offline_asr_set_runtime_search_dir(
    const char* dir);
COHAVORA_BUSINESS_C_API uint8_t cohavora_offline_asr_is_backend_available(void);
COHAVORA_BUSINESS_C_API uint8_t cohavora_offline_asr_is_sherpa_available(void);
COHAVORA_BUSINESS_C_API cohavora_offline_asr* cohavora_offline_asr_create(
    const cohavora_offline_asr_options* options,
    cohavora_offline_asr_caption_fn callback,
    void* user_data);
COHAVORA_BUSINESS_C_API uint8_t cohavora_offline_asr_offer_pcm(
    cohavora_offline_asr* asr,
    const char* speaker,
    const char* track,
    const int16_t* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels);
COHAVORA_BUSINESS_C_API void cohavora_offline_asr_stop(
    cohavora_offline_asr* asr);
COHAVORA_BUSINESS_C_API void cohavora_offline_asr_destroy(
    cohavora_offline_asr* asr);

/* =========================================================================
 * 10. Collaboration Codecs (Share Annotation, Moderation, Live Transcript)
 * ========================================================================= */

#define COHAVORA_ANNOTATION_V2_TOPIC "cohavora.annotation.v2"
#define COHAVORA_ANNOTATION_MAX_POINTS 512
#define COHAVORA_MODERATION_HAND_TOPIC "cohavora.control"
#define COHAVORA_MODERATION_JSON_TOPIC "cohavora.moderation"
#define COHAVORA_MODERATION_MAX_BYTES 16384
#define COHAVORA_MODERATION_MAX_TARGETS 200

typedef enum cohavora_annotation_action {
    COHAVORA_ANNOTATION_ACTION_ADD = 0,
    COHAVORA_ANNOTATION_ACTION_UNDO = 1,
    COHAVORA_ANNOTATION_ACTION_CLEAR = 2,
    COHAVORA_ANNOTATION_ACTION_CLEAR_AUTHOR = 3,
    COHAVORA_ANNOTATION_ACTION_LASER = 4
} cohavora_annotation_action;

typedef enum cohavora_annotation_tool {
    COHAVORA_ANNOTATION_TOOL_PEN = 0,
    COHAVORA_ANNOTATION_TOOL_HIGHLIGHTER = 1,
    COHAVORA_ANNOTATION_TOOL_LINE = 2,
    COHAVORA_ANNOTATION_TOOL_RECTANGLE = 3,
    COHAVORA_ANNOTATION_TOOL_ELLIPSE = 4,
    COHAVORA_ANNOTATION_TOOL_ARROW = 5,
    COHAVORA_ANNOTATION_TOOL_TEXT = 6,
    COHAVORA_ANNOTATION_TOOL_ERASER = 7,
    COHAVORA_ANNOTATION_TOOL_LASER = 8,
    COHAVORA_ANNOTATION_TOOL_PAN = 9
} cohavora_annotation_tool;

typedef struct cohavora_annotation_point {
    float x;
    float y;
} cohavora_annotation_point;

typedef struct cohavora_annotation_packet_input {
    uint32_t struct_size;
    int32_t action; /* cohavora_annotation_action */
    int32_t tool;   /* cohavora_annotation_tool */
    uint32_t color_argb;
    double width;
    uint64_t revision;
    const char* share_owner;
    const char* share_track_sid;
    const char* author_id;
    const char* stroke_id;
    const char* text;
    const cohavora_annotation_point* points;
    size_t point_count;
    cohavora_annotation_point start;
    cohavora_annotation_point end;
    cohavora_annotation_point laser_point;
    uint8_t in_video;
    uint8_t has_stroke;
    uint8_t has_start;
    uint8_t has_end;
    uint8_t has_laser_point;
    uint8_t reserved[3];
} cohavora_annotation_packet_input;

typedef struct cohavora_annotation_packet_view {
    uint32_t struct_size;
    int32_t action; /* cohavora_annotation_action */
    int32_t tool;   /* cohavora_annotation_tool */
    uint32_t color_argb;
    double width;
    uint64_t revision;
    const char* sender_identity;
    const char* share_owner;
    const char* share_track_sid;
    const char* author_id;
    const char* stroke_id;
    const char* text;
    const cohavora_annotation_point* points;
    size_t point_count;
    cohavora_annotation_point start;
    cohavora_annotation_point end;
    cohavora_annotation_point laser_point;
    uint8_t in_video;
    uint8_t has_stroke;
    uint8_t has_start;
    uint8_t has_end;
    uint8_t has_laser_point;
    uint8_t reserved[3];
} cohavora_annotation_packet_view;

typedef void (*cohavora_annotation_packet_fn)(
    const cohavora_annotation_packet_view* view,
    void* user_data);

typedef struct cohavora_annotation_tracker cohavora_annotation_tracker;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_annotation_packet_encode_json(
    const cohavora_annotation_packet_input* input,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_annotation_packet_decode_json(
    const char* sender_identity,
    const char* raw_json,
    cohavora_annotation_packet_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_annotation_tracker* cohavora_annotation_tracker_create(void);
COHAVORA_BUSINESS_C_API void cohavora_annotation_tracker_destroy(
    cohavora_annotation_tracker* tracker);
COHAVORA_BUSINESS_C_API void cohavora_annotation_tracker_clear(
    cohavora_annotation_tracker* tracker);
COHAVORA_BUSINESS_C_API size_t cohavora_annotation_tracker_size(
    const cohavora_annotation_tracker* tracker);
COHAVORA_BUSINESS_C_API uint8_t cohavora_annotation_tracker_check_and_project(
    cohavora_annotation_tracker* tracker,
    const char* selected_owner,
    const char* selected_track,
    const char* sender_identity,
    const char* raw_json,
    cohavora_annotation_packet_fn visitor,
    void* user_data);

typedef enum cohavora_moderation_notify_type {
    COHAVORA_MODERATION_NOTIFY_UNKNOWN = 0,
    COHAVORA_MODERATION_NOTIFY_STREAM_OPERATE = 1,
    COHAVORA_MODERATION_NOTIFY_MEETING_HOST = 2,
    COHAVORA_MODERATION_NOTIFY_KICK_OFF = 3
} cohavora_moderation_notify_type;

typedef enum cohavora_moderation_json_command {
    COHAVORA_MODERATION_CMD_MUTE_ALL = 0,
    COHAVORA_MODERATION_CMD_UNMUTE_ALL = 1,
    COHAVORA_MODERATION_CMD_MUTE_PARTICIPANT = 2,
    COHAVORA_MODERATION_CMD_REMOVE_PARTICIPANT = 3,
    COHAVORA_MODERATION_CMD_END_MEETING_FOR_ALL = 4,
    COHAVORA_MODERATION_CMD_RAISE_HAND = 5,
    COHAVORA_MODERATION_CMD_LOWER_HAND = 6,
    COHAVORA_MODERATION_CMD_SPOTLIGHT = 7
} cohavora_moderation_json_command;

typedef struct cohavora_moderation_stream_op_item {
    const char* user_id;
    uint8_t has_camera_on_entry;
    uint8_t camera_on_entry;
    uint8_t has_microphone_on_entry;
    uint8_t microphone_on_entry;
    uint8_t reserved[4];
} cohavora_moderation_stream_op_item;

typedef struct cohavora_moderation_notify_view {
    uint32_t struct_size;
    int32_t message_type; /* cohavora_moderation_notify_type */
    const char* operator_user_id;
    const cohavora_moderation_stream_op_item* stream_operations;
    size_t stream_operation_count;
    const char* target_user_id;
    const char* nickname;
    const char* host_type;
    int32_t reason_code;
    uint32_t reserved;
    const char* reason;
} cohavora_moderation_notify_view;

typedef void (*cohavora_moderation_notify_fn)(
    const cohavora_moderation_notify_view* view,
    void* user_data);

typedef struct cohavora_moderation_local_stream_operate {
    uint32_t struct_size;
    uint8_t has_camera_on_entry;
    uint8_t camera_on_entry;
    uint8_t has_microphone_on_entry;
    uint8_t microphone_on_entry;
} cohavora_moderation_local_stream_operate;

typedef struct cohavora_moderation_json_packet {
    uint32_t struct_size;
    int32_t command; /* cohavora_moderation_json_command */
    uint8_t value_bool;
    uint8_t reserved[7];
    int64_t timestamp_ms;
    const char* sender_identity;
    const char* target_identity;
} cohavora_moderation_json_packet;

typedef void (*cohavora_moderation_json_fn)(
    const cohavora_moderation_json_packet* packet,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_encode_stream_operate(
    const char* operator_user_id,
    const char* const* target_user_ids,
    size_t target_count,
    uint8_t has_camera_on_entry,
    uint8_t camera_on_entry,
    uint8_t has_microphone_on_entry,
    uint8_t microphone_on_entry,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_encode_kick_off(
    const char* operator_user_id,
    const char* target_user_id,
    const char* nickname,
    int32_t reason_code,
    const char* reason,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_encode_meeting_host(
    const char* operator_user_id,
    const char* operator_nickname,
    const char* target_user_id,
    const char* host_type,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_decode_notify_pb(
    const uint8_t* data,
    size_t len,
    cohavora_moderation_notify_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_decode_stream_operate_local(
    const uint8_t* data,
    size_t len,
    const char* local_user_id,
    cohavora_moderation_local_stream_operate* out_event,
    char* out_operator_buf,
    size_t out_operator_cap);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_encode_hand_json(
    uint8_t raised,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_decode_hand_json(
    const char* raw_json,
    uint8_t* out_raised);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_encode_json(
    const cohavora_moderation_json_packet* packet,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_decode_json(
    const char* raw_json,
    int64_t fallback_timestamp_ms,
    cohavora_moderation_json_fn visitor,
    void* user_data);

typedef struct cohavora_transcript_aggregator cohavora_transcript_aggregator;

typedef struct cohavora_transcript_segment_view {
    uint32_t struct_size;
    uint32_t reserved0;
    int64_t timestamp_ms;
    int64_t end_time_ms;
    const char* segment_id;
    const char* speaker_identity;
    const char* speaker_name;
    const char* track_sid;
    const char* text;
    const char* translated_text;
    const char* source_language;
    const char* language;
    uint8_t is_final;
    uint8_t is_local_speaker;
    uint8_t is_translated;
    uint8_t is_agent_generated;
    uint8_t reserved1[4];
} cohavora_transcript_segment_view;

typedef void (*cohavora_transcript_segment_fn)(
    const cohavora_transcript_segment_view* segment,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_transcript_aggregator* cohavora_transcript_aggregator_create(
    size_t max_entries);
COHAVORA_BUSINESS_C_API void cohavora_transcript_aggregator_destroy(
    cohavora_transcript_aggregator* agg);
COHAVORA_BUSINESS_C_API void cohavora_transcript_aggregator_clear(
    cohavora_transcript_aggregator* agg);
COHAVORA_BUSINESS_C_API size_t cohavora_transcript_aggregator_count(
    const cohavora_transcript_aggregator* agg);
COHAVORA_BUSINESS_C_API uint8_t cohavora_transcript_aggregator_ingest_native(
    cohavora_transcript_aggregator* agg,
    const char* speaker_identity,
    const char* segment_id,
    const char* text,
    const char* source_text,
    const char* source_language,
    const char* language,
    const char* track_sid,
    int64_t timestamp_ms,
    int64_t end_time_ms,
    uint8_t is_final,
    uint8_t is_translated,
    uint8_t is_local_speaker,
    uint8_t is_agent_generated,
    const char* resolved_speaker_name);
COHAVORA_BUSINESS_C_API uint8_t cohavora_transcript_aggregator_ingest_raw(
    cohavora_transcript_aggregator* agg,
    const char* participant_identity,
    const char* default_segment_id,
    const char* raw_payload,
    size_t raw_len,
    uint8_t is_local_speaker,
    int64_t now_ms,
    const char* resolved_speaker_name);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_transcript_aggregator_for_each(
    const cohavora_transcript_aggregator* agg,
    cohavora_transcript_segment_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_transcript_aggregator_export_markdown(
    const cohavora_transcript_aggregator* agg,
    const char* meeting_title,
    const char* meeting_code,
    int64_t generated_at_ms,
    uint8_t is_ai_generated,
    const char* overview,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

/* =========================================================================
 * 11. Business Network Protocol & WebSocket Event Stream (Option B Hooks)
 * ========================================================================= */

#define COHAVORA_OM_MAX_HTTP_RESPONSE_BYTES (4u * 1024u * 1024u)
#define COHAVORA_OM_WS_CLOSE_SESSION_KICKED 4001u

typedef enum cohavora_endpoint_status {
    COHAVORA_ENDPOINT_UNCONFIGURED = 0,
    COHAVORA_ENDPOINT_INVALID_URL = 1,
    COHAVORA_ENDPOINT_HTTPS_ALLOWED = 2,
    COHAVORA_ENDPOINT_DEBUG_HTTP_ALLOWED = 3,
    COHAVORA_ENDPOINT_INSECURE_BLOCKED = 4
} cohavora_endpoint_status;

typedef enum cohavora_http_failure_layer {
    COHAVORA_HTTP_LAYER_NONE = 0,
    COHAVORA_HTTP_LAYER_POLICY = 1,
    COHAVORA_HTTP_LAYER_HTTP = 2,
    COHAVORA_HTTP_LAYER_NETWORK = 3,
    COHAVORA_HTTP_LAYER_BUSINESS = 4,
    COHAVORA_HTTP_LAYER_PARSE = 5
} cohavora_http_failure_layer;

typedef enum cohavora_http_transport_error {
    COHAVORA_HTTP_ERR_NONE = 0,
    COHAVORA_HTTP_ERR_TRANSIENT_NETWORK = 1,
    COHAVORA_HTTP_ERR_FATAL_NETWORK = 2,
    COHAVORA_HTTP_ERR_REDIRECT_REJECTED = 3,
    COHAVORA_HTTP_ERR_RESPONSE_TOO_LARGE = 4,
    COHAVORA_HTTP_ERR_CANCELLED = 5
} cohavora_http_transport_error;

typedef enum cohavora_om_error_key {
    COHAVORA_OM_ERR_NONE = 0,
    COHAVORA_OM_ERR_ALREADY_REGISTERED = 1,
    COHAVORA_OM_ERR_WRONG_PASSWORD = 2,
    COHAVORA_OM_ERR_ACCOUNT_NOT_FOUND = 3,
    COHAVORA_OM_ERR_SESSION_REPLACED = 4,
    COHAVORA_OM_ERR_TOKEN_EXPIRED = 5,
    COHAVORA_OM_ERR_MEETING_USER_LIMIT = 6,
    COHAVORA_OM_ERR_MEETING_PASSWORD = 7,
    COHAVORA_OM_ERR_MEETING_PERMISSION_DENIED = 8,
    COHAVORA_OM_ERR_MEETING_UNAVAILABLE = 9,
    COHAVORA_OM_ERR_MEETING_AGENT_ALREADY_ONLINE = 10,
    COHAVORA_OM_ERR_MEETING_AGENT_BUSY = 11,
    COHAVORA_OM_ERR_CONTACT_BLOCKED = 12,
    COHAVORA_OM_ERR_CONTACT_REQUEST_NOT_FOUND = 13,
    COHAVORA_OM_ERR_CONTACT_REQUEST_ALREADY_HANDLED = 14,
    COHAVORA_OM_ERR_CONTACT_NOT_FOUND = 15,
    COHAVORA_OM_ERR_DEPARTMENT_NOT_FOUND = 16,
    COHAVORA_OM_ERR_CALL_BUSY = 17,
    COHAVORA_OM_ERR_CALL_NOT_FOUND = 18,
    COHAVORA_OM_ERR_CALL_ALREADY_ENDED = 19,
    COHAVORA_OM_ERR_CALL_PERMISSION_DENIED = 20,
    COHAVORA_OM_ERR_RECORD_NOT_FOUND = 21,
    COHAVORA_OM_ERR_INVALID_PARAMS = 22,
    COHAVORA_OM_ERR_SERVER_INTERNAL = 23,
    COHAVORA_OM_ERR_SERVER_DATABASE = 24,
    COHAVORA_OM_ERR_SERVER_NETWORK = 25,
    COHAVORA_OM_ERR_SERVER_DATA = 26,
    COHAVORA_OM_ERR_PARSE_FAILED = 27,
    COHAVORA_OM_ERR_POLICY_BLOCKED = 28,
    COHAVORA_OM_ERR_UNKNOWN = 29,
    COHAVORA_OM_ERR_ACCOUNT_DISABLED = 30,
    COHAVORA_OM_ERR_PASSWORD_CHANGED = 31,
    COHAVORA_OM_ERR_SESSION_REVOKED = 32,
    COHAVORA_OM_ERR_REFRESH_TOKEN_EXPIRED = 33,
    COHAVORA_OM_ERR_GUILD_NOT_FOUND = 34,
    COHAVORA_OM_ERR_GUILD_INVITE_INVALID = 35,
    COHAVORA_OM_ERR_GUILD_PERMISSION_DENIED = 36,
    COHAVORA_OM_ERR_CHANNEL_NOT_FOUND = 37,
    COHAVORA_OM_ERR_VOICE_CHANNEL_FULL = 38,
    COHAVORA_OM_ERR_DM_BLOCKED_BY_PRIVACY = 39,
    COHAVORA_OM_ERR_GUILD_OWNER_CANNOT_LEAVE = 40,
    COHAVORA_OM_ERR_CHANNEL_PASSWORD = 41
} cohavora_om_error_key;

typedef enum cohavora_event_stream_state {
    COHAVORA_EVENT_STREAM_DISCONNECTED = 0,
    COHAVORA_EVENT_STREAM_CONNECTING = 1,
    COHAVORA_EVENT_STREAM_CONNECTED = 2,
    COHAVORA_EVENT_STREAM_RECONNECTING = 3
} cohavora_event_stream_state;

typedef enum cohavora_manual_presence_status {
    COHAVORA_MANUAL_PRESENCE_ONLINE = 0,
    COHAVORA_MANUAL_PRESENCE_AWAY = 1
} cohavora_manual_presence_status;

typedef struct cohavora_om_envelope_view {
    uint32_t struct_size;
    uint8_t ok;
    uint8_t reserved0[3];
    int32_t failure_layer;        /* cohavora_http_failure_layer */
    int32_t client_code;
    int32_t business_code;
    int32_t http_status;
    int32_t error_key;            /* cohavora_om_error_key */
    int32_t credential_rejection; /* cohavora_credential_rejection */
    const char* error_message;
    const char* data_json;
} cohavora_om_envelope_view;

typedef void (*cohavora_om_envelope_fn)(
    const cohavora_om_envelope_view* view,
    void* user_data);

typedef struct cohavora_http_header_pair {
    const char* name;
    const char* value;
} cohavora_http_header_pair;

typedef struct cohavora_http_dispatch_view {
    uint32_t struct_size;
    int32_t timeout_ms;
    uint64_t request_id;
    const char* url;
    const char* route_path;
    const char* body_json;
    const char* operation_id;
    const cohavora_http_header_pair* headers;
    size_t header_count;
    size_t max_response_bytes;
    uint8_t detached;
    uint8_t reserved[7];
} cohavora_http_dispatch_view;

typedef struct cohavora_http_submit_options {
    uint32_t struct_size;
    int32_t timeout_ms;
    const char* custom_base_url;
    const char* anonymous_session_id;
    const char* parent_operation_id;
    uint8_t has_creation_encryption;
    uint8_t creation_encryption;
    uint8_t detached;
    uint8_t reserved[5];
} cohavora_http_submit_options;

typedef struct cohavora_http_response_view {
    uint32_t struct_size;
    uint8_t ok;
    uint8_t reserved0[3];
    int32_t failure_layer;
    int32_t client_code;
    int32_t business_code;
    int32_t http_status;
    int32_t error_key;
    int32_t credential_rejection;
    const char* error_message;
    const char* data_json;
    const char* operation_id;
} cohavora_http_response_view;

typedef void (*cohavora_http_completion_fn)(
    const cohavora_http_response_view* response,
    void* user_data);

typedef struct cohavora_http_transport_callbacks {
    uint32_t struct_size;
    uint32_t reserved0;
    void (*send_http_post)(const cohavora_http_dispatch_view* req, void* user_data);
    void (*evict_idle_connections)(void* user_data);
    void (*schedule_timer)(uint64_t timer_id, int32_t delay_ms, void* user_data);
    void (*cancel_timer)(uint64_t timer_id, void* user_data);
    int64_t (*now_ms)(void* user_data);
    void (*on_credential_rejected)(uint64_t auth_revision, int32_t rejection, void* user_data);
    void* user_data;
} cohavora_http_transport_callbacks;

typedef struct cohavora_om_http_session cohavora_om_http_session;

typedef struct cohavora_ws_connect_view {
    uint32_t struct_size;
    int32_t connect_timeout_ms;
    uint64_t connection_id;
    const char* url;
    const char* token;
    const char* operation_id;
    uint8_t allow_insecure_ws;
    uint8_t reserved[7];
} cohavora_ws_connect_view;

typedef struct cohavora_ws_hello_view {
    uint32_t struct_size;
    uint8_t sync_reset_required;
    uint8_t has_active_incoming_call;
    uint8_t has_self_presence;
    uint8_t reserved;
    int64_t server_time_ms;
    int64_t latest_seq;
    const char* active_incoming_call_json;
    const char* self_presence_json;
} cohavora_ws_hello_view;

typedef struct cohavora_ws_event_view {
    uint32_t struct_size;
    int32_t frame_type;
    int64_t seq;
    int64_t timestamp_ms;
    const char* type_name;
    const char* payload_json;
} cohavora_ws_event_view;

typedef struct cohavora_ws_transport_callbacks {
    uint32_t struct_size;
    uint8_t auto_ack_events;
    uint8_t reserved[3];
    void (*ws_connect)(const cohavora_ws_connect_view* req, void* user_data);
    void (*ws_send_text)(uint64_t connection_id, const char* text, void* user_data);
    void (*ws_close)(uint64_t connection_id, uint16_t code, const char* reason, void* user_data);
    void (*schedule_timer)(uint64_t timer_id, int32_t delay_ms, void* user_data);
    void (*cancel_timer)(uint64_t timer_id, void* user_data);
    int64_t (*now_ms)(void* user_data);
    int32_t (*jitter_permille)(void* user_data);
    void (*on_state_changed)(int32_t state, void* user_data);
    void (*on_hello)(const cohavora_ws_hello_view* hello, void* user_data);
    void (*on_event)(const cohavora_ws_event_view* event, void* user_data);
    void (*on_sync_seq_advanced)(int64_t seq, void* user_data);
    void (*on_sync_reset_required)(void* user_data);
    void (*on_session_kicked)(const char* reason, void* user_data);
    void (*on_session_auth_rejected)(const char* reason, void* user_data);
    void* user_data;
} cohavora_ws_transport_callbacks;

typedef struct cohavora_user_event_stream cohavora_user_event_stream;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_endpoint_evaluate(
    const char* raw_url,
    uint8_t debug_http_enabled,
    int32_t* out_status,
    char* out_canonical,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API uint8_t cohavora_endpoint_is_same_origin(
    const char* base_url,
    const char* target_url);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_endpoint_build_ws_url(
    const char* base_url,
    int64_t since_seq,
    char* out_url,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_redact_url(
    const char* raw_url,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_redact_log_text(
    const char* raw_text,
    size_t raw_len,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API int32_t cohavora_account_validate_credentials(
    const char* account,
    const char* password);
COHAVORA_BUSINESS_C_API int32_t cohavora_account_validate_password_update(
    const char* current_password,
    const char* new_password,
    const char* confirm_password);
COHAVORA_BUSINESS_C_API int32_t cohavora_om_classify_error(
    int32_t failure_layer,
    int32_t client_code,
    int32_t business_code,
    const char* raw_message,
    uint8_t force_token_expired);
COHAVORA_BUSINESS_C_API uint8_t cohavora_om_route_is_valid(const char* route_path);
COHAVORA_BUSINESS_C_API uint8_t cohavora_om_route_requires_auth(const char* route_path);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_om_parse_envelope(
    int32_t http_status,
    const uint8_t* body,
    size_t body_len,
    int32_t transport_error,
    cohavora_om_envelope_fn visitor,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_om_http_session* cohavora_om_http_session_create(
    const cohavora_http_transport_callbacks* callbacks);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_destroy(
    cohavora_om_http_session* session);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_set_debug_http(
    cohavora_om_http_session* session,
    uint8_t enabled);
COHAVORA_BUSINESS_C_API int32_t cohavora_om_http_session_set_base_url(
    cohavora_om_http_session* session,
    const char* url);
COHAVORA_BUSINESS_C_API int32_t cohavora_om_http_session_set_registration_base_url(
    cohavora_om_http_session* session,
    const char* url);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_set_credentials(
    cohavora_om_http_session* session,
    const char* token,
    const char* user_id);
COHAVORA_BUSINESS_C_API uint64_t cohavora_om_http_session_begin_login(
    cohavora_om_http_session* session);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_clear_credentials(
    cohavora_om_http_session* session);
COHAVORA_BUSINESS_C_API uint64_t cohavora_om_http_session_auth_revision(
    const cohavora_om_http_session* session);
COHAVORA_BUSINESS_C_API uint64_t cohavora_om_http_session_submit_post(
    cohavora_om_http_session* session,
    const char* route_path,
    const char* body_json,
    const cohavora_http_submit_options* options,
    cohavora_http_completion_fn on_complete,
    void* user_data);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_on_response(
    cohavora_om_http_session* session,
    uint64_t request_id,
    int32_t http_status,
    int32_t transport_error,
    uint8_t response_started,
    const uint8_t* body,
    size_t body_len);
COHAVORA_BUSINESS_C_API void cohavora_om_http_session_on_timer_fired(
    cohavora_om_http_session* session,
    uint64_t timer_id);

COHAVORA_BUSINESS_C_API cohavora_user_event_stream* cohavora_user_event_stream_create(
    const cohavora_ws_transport_callbacks* callbacks);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_destroy(
    cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_set_debug_http(
    cohavora_user_event_stream* stream,
    uint8_t enabled);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_set_endpoint(
    cohavora_user_event_stream* stream,
    const char* http_base_url);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_set_credentials(
    cohavora_user_event_stream* stream,
    const char* token,
    uint64_t auth_generation);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_clear_credentials(
    cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_set_initial_since_seq(
    cohavora_user_event_stream* stream,
    int64_t seq,
    uint8_t force_reset);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_set_manual_status(
    cohavora_user_event_stream* stream,
    int32_t manual_status);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_send_presence_watch(
    cohavora_user_event_stream* stream,
    const char* const* fixed_user_ids,
    size_t fixed_count,
    const char* const* viewport_user_ids,
    size_t viewport_count);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_send_guild_watch(
    cohavora_user_event_stream* stream,
    const char* const* guild_ids,
    size_t guild_count);
COHAVORA_BUSINESS_C_API int32_t cohavora_event_stream_classify_frame_type(
    const char* type_name);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_start(
    cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_stop(
    cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_notify_foreground_resume(
    cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_ack_event_delivered(
    cohavora_user_event_stream* stream,
    int64_t seq);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_on_ws_open(
    cohavora_user_event_stream* stream,
    uint64_t connection_id);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_on_ws_text(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    const char* json_text,
    size_t json_len);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_on_ws_closed(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    uint16_t close_code,
    const char* reason);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_on_ws_error(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    uint32_t http_status,
    const char* detail);
COHAVORA_BUSINESS_C_API void cohavora_user_event_stream_on_timer_fired(
    cohavora_user_event_stream* stream,
    uint64_t timer_id);
COHAVORA_BUSINESS_C_API int32_t cohavora_user_event_stream_state(
    const cohavora_user_event_stream* stream);
COHAVORA_BUSINESS_C_API int64_t cohavora_user_event_stream_last_seq(
    const cohavora_user_event_stream* stream);

/* =========================================================================
 * 12. AI Streaming Parser, Meeting Tool Specs & Streaming ASR Protocols
 * ========================================================================= */

typedef struct cohavora_ai_stream_parser cohavora_ai_stream_parser;

typedef enum cohavora_ai_dialect {
    COHAVORA_AI_DIALECT_OPENAI_CHAT_SSE = 0,
    COHAVORA_AI_DIALECT_OPENAI_RESPONSES_SSE = 1,
    COHAVORA_AI_DIALECT_ANTHROPIC_MESSAGES_SSE = 2,
    COHAVORA_AI_DIALECT_GEMINI_GENERATE_CONTENT_SSE = 3,
    COHAVORA_AI_DIALECT_CUSTOM_WEBHOOK_JSON = 4
} cohavora_ai_dialect;

typedef enum cohavora_asr_protocol {
    COHAVORA_ASR_OPENAI_REALTIME = 0,
    COHAVORA_ASR_DASHSCOPE_QWEN3_REALTIME = 1,
    COHAVORA_ASR_DASHSCOPE_INFERENCE = 2,
    COHAVORA_ASR_VOLCENGINE_BIGMODEL_WS = 3,
    COHAVORA_ASR_DEEPGRAM_WS = 4,
    COHAVORA_ASR_ASSEMBLYAI_V3_WS = 5,
    COHAVORA_ASR_ELEVENLABS_REALTIME = 6,
    COHAVORA_ASR_XAI_GROK_STT = 7,
    COHAVORA_ASR_GEMINI_LIVE = 8
} cohavora_asr_protocol;

typedef enum cohavora_tool_platform_profile {
    COHAVORA_TOOL_PLATFORM_UNIFIED = 0,
    COHAVORA_TOOL_PLATFORM_DESKTOP = 1,
    COHAVORA_TOOL_PLATFORM_MOBILE = 2
} cohavora_tool_platform_profile;

typedef enum cohavora_ui_grounding_platform {
    COHAVORA_UI_PLATFORM_DESKTOP = 0,
    COHAVORA_UI_PLATFORM_ANDROID = 1,
    COHAVORA_UI_PLATFORM_HARMONYOS = 2
} cohavora_ui_grounding_platform;

typedef enum cohavora_speech_model_class {
    COHAVORA_SPEECH_NOT_SPEECH = 0,
    COHAVORA_SPEECH_SYNC_MULTIPART = 1,
    COHAVORA_SPEECH_SYNC_CHAT_INPUT_AUDIO = 2,
    COHAVORA_SPEECH_ASYNC_FILETRANS = 3,
    COHAVORA_SPEECH_REALTIME_STREAM = 4,
    COHAVORA_SPEECH_TTS_ONLY = 5,
    COHAVORA_SPEECH_AUDIO_UNDERSTANDING = 6
} cohavora_speech_model_class;

#define COHAVORA_EFFORT_LOW    (UINT32_C(1) << 0)
#define COHAVORA_EFFORT_MEDIUM (UINT32_C(1) << 1)
#define COHAVORA_EFFORT_HIGH   (UINT32_C(1) << 2)
#define COHAVORA_EFFORT_XHIGH  (UINT32_C(1) << 3)

typedef struct cohavora_ai_stream_delta_view {
    uint32_t struct_size;
    uint8_t has_usage;
    uint8_t has_tool_call;
    uint8_t is_done;
    uint8_t switched_to_responses;
    int64_t input_tokens;
    int64_t output_tokens;
    int64_t total_tokens;
    int64_t reasoning_tokens;
    const char* text_delta;
    const char* reasoning_delta;
    const char* finish_reason;
    const char* error_message;
    const char* tool_call_id;
    const char* tool_call_name;
    const char* tool_call_args_json;
} cohavora_ai_stream_delta_view;

typedef void (*cohavora_ai_stream_delta_fn)(
    const cohavora_ai_stream_delta_view* delta,
    void* user_data);

typedef struct cohavora_ai_model_caps {
    uint32_t struct_size;
    int32_t speech_class; /* cohavora_speech_model_class */
    int64_t context_length_tokens;
    uint8_t supports_reasoning;
    uint8_t supports_vision;
    uint8_t from_server_metadata;
    uint8_t is_non_chat;
    uint32_t efforts_mask;
} cohavora_ai_model_caps;

typedef struct cohavora_meeting_tool_filter {
    uint32_t struct_size;
    int32_t platform; /* cohavora_tool_platform_profile */
    uint8_t in_meeting;
    uint8_t allow_in_meeting_tools;
    uint8_t writes_enabled;
    uint8_t is_host;
    uint8_t account_directory_allowed;
    uint8_t client_prefs_allowed;
    uint8_t encrypted_meeting;
    uint8_t e2ee_context_authorized;
} cohavora_meeting_tool_filter;

typedef struct cohavora_asr_session_config {
    uint32_t struct_size;
    int32_t protocol; /* cohavora_asr_protocol */
    int32_t sample_rate_override;
    uint8_t enable_server_vad;
    uint8_t use_gzip;
    uint8_t reserved[2];
    const char* model;
    const char* language;
    const char* prompt;
    const char* task_id;
    const char* resource_id;
} cohavora_asr_session_config;

typedef struct cohavora_asr_server_event_view {
    uint32_t struct_size;
    uint32_t error_code;
    uint8_t valid;
    uint8_t is_ready;
    uint8_t is_finished;
    uint8_t is_error;
    uint8_t is_heartbeat;
    uint8_t has_transcript;
    uint8_t is_final_transcript;
    uint8_t reserved;
    const char* segment_id;
    const char* text;
    const char* error_message;
} cohavora_asr_server_event_view;

typedef void (*cohavora_asr_server_event_fn)(
    const cohavora_asr_server_event_view* ev,
    void* user_data);

COHAVORA_BUSINESS_C_API cohavora_ai_stream_parser* cohavora_ai_stream_parser_create(
    int32_t dialect,
    const char* content_type);
COHAVORA_BUSINESS_C_API void cohavora_ai_stream_parser_destroy(
    cohavora_ai_stream_parser* parser);
COHAVORA_BUSINESS_C_API void cohavora_ai_stream_parser_reset(
    cohavora_ai_stream_parser* parser);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_stream_parser_feed(
    cohavora_ai_stream_parser* parser,
    const char* bytes,
    size_t len,
    cohavora_ai_stream_delta_fn visitor,
    void* user_data,
    char* out_err_buf,
    size_t out_err_cap);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_stream_parser_finish(
    cohavora_ai_stream_parser* parser,
    cohavora_ai_stream_delta_fn visitor,
    void* user_data);
COHAVORA_BUSINESS_C_API int32_t cohavora_ai_stream_parser_effective_dialect(
    const cohavora_ai_stream_parser* parser);
COHAVORA_BUSINESS_C_API uint8_t cohavora_ai_stream_parser_using_json_fallback(
    const cohavora_ai_stream_parser* parser);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_build_request_json(
    const char* canonical_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_classify_model(
    const char* model_id,
    const char* base_url,
    const char* metadata_json,
    cohavora_ai_model_caps* out_caps);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_list_json(
    const cohavora_meeting_tool_filter* filter,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_validate_call(
    const char* tool_name,
    const char* arguments_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_valid,
    char* out_norm_buf,
    size_t out_norm_cap,
    size_t* out_norm_len,
    char* out_block_code_buf,
    size_t out_block_code_cap,
    char* out_err_buf,
    size_t out_err_cap);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_validate_raw_invocation(
    const char* invocation_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_valid,
    char* out_norm_buf,
    size_t out_norm_cap,
    size_t* out_norm_len,
    char* out_block_code_buf,
    size_t out_block_code_cap,
    char* out_err_buf,
    size_t out_err_cap);
COHAVORA_BUSINESS_C_API uint8_t cohavora_meeting_tools_check_e2ee_attachments(
    uint8_t in_meeting,
    uint8_t encrypted_meeting,
    uint8_t e2ee_authorized,
    uint8_t has_images,
    uint8_t has_meeting_context_chips,
    char* out_err_buf,
    size_t out_err_cap);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_ui_navigation_guide(
    int32_t platform, /* cohavora_ui_grounding_platform */
    const char* labels_json,
    uint8_t show_console_button,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_client_preferences_ui_details(
    int32_t platform, /* cohavora_ui_grounding_platform */
    const char* raw_prefs_json,
    const char* labels_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

typedef struct cohavora_followup_stream_filter cohavora_followup_stream_filter;
typedef struct cohavora_followup_engine cohavora_followup_engine;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_followup_system_prompt(
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_followup_stream_filter* cohavora_followup_filter_create(void);
COHAVORA_BUSINESS_C_API void cohavora_followup_filter_destroy(
    cohavora_followup_stream_filter* filter);
COHAVORA_BUSINESS_C_API void cohavora_followup_filter_reset(
    cohavora_followup_stream_filter* filter);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_filter_feed(
    cohavora_followup_stream_filter* filter,
    const char* utf8_bytes,
    size_t len,
    char* out_clean_buf,
    size_t out_clean_cap,
    size_t* out_clean_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_filter_flush(
    cohavora_followup_stream_filter* filter,
    char* out_json_buf,
    size_t out_json_cap,
    size_t* out_json_len);

COHAVORA_BUSINESS_C_API cohavora_followup_engine* cohavora_followup_engine_create(void);
COHAVORA_BUSINESS_C_API void cohavora_followup_engine_destroy(
    cohavora_followup_engine* engine);
COHAVORA_BUSINESS_C_API void cohavora_followup_engine_clear(
    cohavora_followup_engine* engine);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_record_tool(
    cohavora_followup_engine* engine,
    uint64_t turn_generation,
    const char* tool_id,
    const char* args_json,
    const char* result_json);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_evaluate(
    cohavora_followup_engine* engine,
    const char* eval_req_json,
    const cohavora_meeting_tool_filter* filter,
    char* out_json_buf,
    size_t out_json_cap,
    size_t* out_json_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_record_event(
    cohavora_followup_engine* engine,
    const char* item_id,
    int32_t event_kind);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_validate_click(
    cohavora_followup_engine* engine,
    const char* click_req_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_allowed);

COHAVORA_BUSINESS_C_API int32_t cohavora_asr_expected_sample_rate(
    int32_t protocol,
    const char* model);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_start_frame(
    const cohavora_asr_session_config* cfg,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_audio_frame(
    const cohavora_asr_session_config* cfg,
    const uint8_t* pcm_bytes,
    size_t pcm_len,
    int32_t sequence,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_finish_frame(
    const cohavora_asr_session_config* cfg,
    int32_t final_sequence,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_parse_server_frame(
    int32_t protocol,
    uint8_t is_binary,
    const uint8_t* data,
    size_t len,
    cohavora_asr_server_event_fn visitor,
    void* user_data);

/* =========================================================================
 * 13. Screen Share Profile Resolution & Dynamic Downshift Adaptation
 * ========================================================================= */

typedef enum cohavora_screen_share_resolution_preset {
    COHAVORA_SCREEN_SHARE_PRESET_AUTO = 0,
    COHAVORA_SCREEN_SHARE_PRESET_720P = 1,
    COHAVORA_SCREEN_SHARE_PRESET_1080P = 2,
    COHAVORA_SCREEN_SHARE_PRESET_1440P = 3,
    COHAVORA_SCREEN_SHARE_PRESET_NATIVE = 4,
    COHAVORA_SCREEN_SHARE_PRESET_2160P = 5
} cohavora_screen_share_resolution_preset;

typedef enum cohavora_screen_share_pressure_reason {
    COHAVORA_SCREEN_SHARE_PRESSURE_NONE = 0,
    COHAVORA_SCREEN_SHARE_PRESSURE_BANDWIDTH = 1,
    COHAVORA_SCREEN_SHARE_PRESSURE_CPU = 2,
    COHAVORA_SCREEN_SHARE_PRESSURE_ENCODER_DROPS = 3,
    COHAVORA_SCREEN_SHARE_PRESSURE_MEMORY = 4,
    COHAVORA_SCREEN_SHARE_PRESSURE_CODEC_CAP = 5
} cohavora_screen_share_pressure_reason;

typedef struct cohavora_screen_share_profile {
    uint32_t struct_size;
    int32_t resolution_preset; /* cohavora_screen_share_resolution_preset */
    int32_t fps;
    int32_t source_width;
    int32_t source_height;
    int32_t target_width;
    int32_t target_height;
    int32_t target_bitrate_kbps;
    int32_t tier_index;
    int32_t reason; /* cohavora_screen_share_pressure_reason */
    uint8_t degraded;
    uint8_t reserved[3];
} cohavora_screen_share_profile;

typedef struct cohavora_screen_share_pressure_sample {
    uint32_t struct_size;
    int32_t encode_drop_permille;
    int64_t now_ms;
    uint8_t bandwidth_limited;
    uint8_t cpu_limited;
    uint8_t memory_pressure_low;
    uint8_t reserved[5];
} cohavora_screen_share_pressure_sample;

typedef struct cohavora_screen_share_adaptor cohavora_screen_share_adaptor;

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_screen_share_resolve_profile(
    int32_t source_width,
    int32_t source_height,
    int32_t resolution_preset,
    int32_t fps,
    int32_t cap_max_width,
    int32_t cap_max_height,
    cohavora_screen_share_profile* out_profile);

COHAVORA_BUSINESS_C_API cohavora_screen_share_adaptor* cohavora_screen_share_adaptor_create(void);
COHAVORA_BUSINESS_C_API void cohavora_screen_share_adaptor_destroy(
    cohavora_screen_share_adaptor* adaptor);
COHAVORA_BUSINESS_C_API void cohavora_screen_share_adaptor_reset(
    cohavora_screen_share_adaptor* adaptor);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_screen_share_adaptor_configure(
    cohavora_screen_share_adaptor* adaptor,
    int32_t source_width,
    int32_t source_height,
    int32_t resolution_preset,
    int32_t fps,
    int32_t cap_max_width,
    int32_t cap_max_height,
    int32_t cap_max_fps);
COHAVORA_BUSINESS_C_API uint8_t cohavora_screen_share_adaptor_observe(
    cohavora_screen_share_adaptor* adaptor,
    const cohavora_screen_share_pressure_sample* sample,
    cohavora_screen_share_profile* out_profile);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_screen_share_adaptor_current_profile(
    const cohavora_screen_share_adaptor* adaptor,
    cohavora_screen_share_profile* out_profile);

/* =========================================================================
 * 14. Biometric Auth Policy (Shared Single Source of Truth)
 * ========================================================================= */

typedef enum cohavora_biometric_login_mode {
    COHAVORA_BIO_LOGIN_PASSWORD_ONLY = 0,
    COHAVORA_BIO_LOGIN_RESUME_UNPROTECTED = 1,
    COHAVORA_BIO_LOGIN_BIOMETRIC_LOCKED = 2
} cohavora_biometric_login_mode;

typedef enum cohavora_biometric_logout_mode {
    COHAVORA_BIO_LOGOUT_DIRECT_REVOKE = 0,
    COHAVORA_BIO_LOGOUT_TWO_OPTION_SHEET = 1
} cohavora_biometric_logout_mode;

typedef enum cohavora_biometric_logout_choice {
    COHAVORA_BIO_CHOICE_LOCK_KEEP_BIOMETRIC = 0,
    COHAVORA_BIO_CHOICE_WIPE_AND_REVOKE = 1
} cohavora_biometric_logout_choice;

#pragma pack(push, 8)
typedef struct cohavora_biometric_policy_input {
    uint32_t struct_size;
    uint8_t has_saved_token;
    uint8_t biometric_protected;
    uint8_t device_biometric_ready;
    uint8_t locked_by_user;
    uint8_t exited_from_error;
    uint8_t remember_account;
    uint8_t enroll_prompt_dismissed;
    uint8_t is_guest;
    uint8_t is_cold_start;
    uint8_t biometric_prompt_active;
    uint8_t reserved[2];
} cohavora_biometric_policy_input;

typedef struct cohavora_biometric_policy_decision {
    uint32_t struct_size;
    int32_t login_mode;  /* cohavora_biometric_login_mode */
    int32_t logout_mode; /* cohavora_biometric_logout_mode */
    uint8_t should_auto_prompt_biometric;
    uint8_t should_invalidate_biometric_binding;
    uint8_t should_show_enroll_prompt;
    uint8_t show_password_form_and_biometric_card_only;
    uint8_t should_hide_unprotected_resume;
    uint8_t reserved[3];
} cohavora_biometric_policy_decision;

typedef struct cohavora_biometric_logout_effect {
    uint32_t struct_size;
    uint8_t should_revoke_server_token;
    uint8_t should_clear_saved_credentials;
    uint8_t should_clear_biometric_binding;
    uint8_t should_set_locked_by_user;
    uint8_t should_stop_event_stream;
    uint8_t should_unbind_push_token;
    uint8_t reserved[2];
} cohavora_biometric_logout_effect;
#pragma pack(pop)

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_biometric_policy_evaluate(
    const cohavora_biometric_policy_input* input,
    cohavora_biometric_policy_decision* out_decision);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_biometric_policy_on_logout_choice(
    uint8_t biometric_protected,
    int32_t choice, /* cohavora_biometric_logout_choice */
    cohavora_biometric_logout_effect* out_effect);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_biometric_policy_on_server_rejection(
    int32_t rejection_v2, /* cohavora_credential_rejection_v2 */
    cohavora_biometric_logout_effect* out_effect);

/* =========================================================================
 * 15. Remote Control 120Hz Input Shaper (Move<=30Hz / Wheel<=60Hz / Edge Flush)
 * ========================================================================= */

typedef struct cohavora_rc_input_shaper cohavora_rc_input_shaper;

COHAVORA_BUSINESS_C_API cohavora_rc_input_shaper* cohavora_rc_input_shaper_create(void);
COHAVORA_BUSINESS_C_API void cohavora_rc_input_shaper_destroy(
    cohavora_rc_input_shaper* shaper);
COHAVORA_BUSINESS_C_API void cohavora_rc_input_shaper_reset(
    cohavora_rc_input_shaper* shaper);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_input_shaper_offer(
    cohavora_rc_input_shaper* shaper,
    const cohavora_rc_input* input,
    uint64_t now_ms,
    uint8_t soft_backpressure,
    cohavora_rc_input* out_batch,
    size_t out_cap,
    size_t* out_count);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_rc_input_shaper_flush(
    cohavora_rc_input_shaper* shaper,
    uint64_t now_ms,
    uint8_t soft_backpressure,
    cohavora_rc_input* out_batch,
    size_t out_cap,
    size_t* out_count);

/* =========================================================================
 * 16. Chat Inbound Deduplication, Scoped UI ID & Remote Recall Auth
 * ========================================================================= */

typedef struct cohavora_chat_text_dedup cohavora_chat_text_dedup;

COHAVORA_BUSINESS_C_API cohavora_chat_text_dedup* cohavora_chat_text_dedup_create(void);
COHAVORA_BUSINESS_C_API void cohavora_chat_text_dedup_destroy(
    cohavora_chat_text_dedup* dedup);
COHAVORA_BUSINESS_C_API void cohavora_chat_text_dedup_clear(
    cohavora_chat_text_dedup* dedup);
COHAVORA_BUSINESS_C_API uint8_t cohavora_chat_text_dedup_try_admit(
    cohavora_chat_text_dedup* dedup,
    uint64_t coordinator_session,
    uint64_t native_room_generation,
    uint64_t participant_incarnation,
    uint64_t encryption_revision,
    const char* room_sid,
    const char* sender_identity,
    const char* wire_msg_id,
    int64_t now_ms);
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_chat_format_remote_ui_id(
    const char* sender_identity,
    const char* wire_msg_id,
    int64_t seq,
    uint64_t local_counter,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);
COHAVORA_BUSINESS_C_API uint8_t cohavora_chat_can_remote_recall(
    const char* actor_identity,
    uint8_t entry_is_mine,
    const char* entry_sender_identity);

/* =========================================================================
 * 17. ABI v4 Zero-Copy FlatBuffers Composite Event Pack / Verify
 * ========================================================================= */

#pragma pack(push, 8)
typedef struct cohavora_fb_participant_input_v4 {
    uint32_t struct_size;
    uint16_t audio_level_q15;
    uint8_t role;
    uint8_t speaking;
    uint8_t audio_muted;
    uint8_t video_muted;
    uint8_t reserved[6];
    const char* identity;
    const char* name;
    const char* sid;
} cohavora_fb_participant_input_v4;

typedef struct cohavora_fb_subtitle_input_v4 {
    uint32_t struct_size;
    uint8_t is_final;
    uint8_t reserved[3];
    int64_t timestamp_ms;
    const char* speaker_identity;
    const char* segment_id;
    const char* text;
    const char* language;
} cohavora_fb_subtitle_input_v4;

typedef struct cohavora_fb_composite_summary_v4 {
    uint32_t struct_size;
    uint32_t schema_version;
    uint64_t room_generation;
    uint64_t sequence;
    int64_t timestamp_ms;
    uint32_t participant_count;
    uint32_t subtitle_count;
    uint32_t stroke_count;
    uint32_t reserved;
} cohavora_fb_composite_summary_v4;
#pragma pack(pop)

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_business_pack_composite_event_fb_v4(
    uint64_t room_generation,
    uint64_t sequence,
    int64_t timestamp_ms,
    const char* room_sid,
    const cohavora_fb_participant_input_v4* participants,
    size_t participant_count,
    const cohavora_fb_subtitle_input_v4* subtitles,
    size_t subtitle_count,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_business_verify_composite_event_fb_v4(
    const uint8_t* fb_bytes,
    size_t fb_len,
    cohavora_fb_composite_summary_v4* out_summary);

/* =========================================================================
 * 18. Unified Role Authority Metadata & Moderation Authorization Matrix
 * ========================================================================= */

#define COHAVORA_MODERATION_ACTION_KICK_OFF_NOTIFY 0
#define COHAVORA_MODERATION_ACTION_MEETING_HOST_NOTIFY 1
#define COHAVORA_MODERATION_ACTION_STREAM_OPERATE 2
#define COHAVORA_MODERATION_ACTION_MUTE_PARTICIPANT 3
#define COHAVORA_MODERATION_ACTION_MUTE_ALL 4
#define COHAVORA_MODERATION_ACTION_UNMUTE_ALL 5
#define COHAVORA_MODERATION_ACTION_LOWER_HAND 6
#define COHAVORA_MODERATION_ACTION_REMOVE_PARTICIPANT 7
#define COHAVORA_MODERATION_ACTION_END_MEETING_FOR_ALL 8
#define COHAVORA_MODERATION_ACTION_SPOTLIGHT 9

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_parse_room_authority_json(
    const char* raw_metadata_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API uint8_t cohavora_moderation_authorize_action(
    uint8_t origin_is_server,
    const char* sender_identity,
    const char* claimed_operator_id,
    const char* target_identity,
    const char* effective_host_id,
    const char* const* cohost_ids,
    size_t cohost_count,
    int32_t action_kind);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_decode_notify_json(
    const uint8_t* data,
    size_t len,
    const char* local_user_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_moderation_classify_disconnect_json(
    int32_t raw_reason_code,
    const char* raw_message,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

/* =========================================================================
 * 19. Unified Update Manifest Authentication & Bounded HAP Verification
 * ========================================================================= */

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_update_authenticate_envelope(
    const uint8_t* envelope_bytes,
    size_t envelope_len,
    const uint8_t* public_key_32,
    size_t public_key_len,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_update_authenticate_ohos_manifest_json(
    const uint8_t* envelope_bytes,
    size_t envelope_len,
    const uint8_t* public_key_32,
    size_t public_key_len,
    const char* expected_bundle_name,
    const char* preferred_abi,
    int64_t current_version_code,
    int64_t now_epoch_sec,
    uint8_t allow_debug_http_urls,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_update_verify_hap_file_json(
    const char* hap_file_path,
    int64_t expected_size,
    const char* expected_sha256_hex,
    const char* expected_bundle_name,
    const char* expected_version_name,
    int64_t expected_version_code,
    int64_t min_installed_version_code,
    const char* expected_abi,
    uint8_t require_signing_block,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_update_verify_hap_file_with_signer_json(
    const char* hap_file_path,
    int64_t expected_size,
    const char* expected_sha256_hex,
    const char* expected_signer_sha256_hex,
    const char* expected_bundle_name,
    const char* expected_version_name,
    int64_t expected_version_code,
    int64_t min_installed_version_code,
    const char* expected_abi,
    uint8_t require_signing_block,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap);

/* =========================================================================
 * 20. Dual Workspace Mode & Oopz Channel / Guild Shared Policies
 * ========================================================================= */

typedef enum cohavora_workspace_mode {
    COHAVORA_WORKSPACE_MODE_MEETING = 0,
    COHAVORA_WORKSPACE_MODE_CHANNEL = 1
} cohavora_workspace_mode;

typedef enum cohavora_event_stream_frame_type {
    COHAVORA_EVENT_FRAME_UNKNOWN = 0,
    COHAVORA_EVENT_FRAME_HELLO_OK = 1,
    COHAVORA_EVENT_FRAME_PONG = 2,
    COHAVORA_EVENT_FRAME_SESSION_KICKED = 3,
    COHAVORA_EVENT_FRAME_CONTACT_RELATION_UPDATED = 4,
    COHAVORA_EVENT_FRAME_CONTACT_REQUEST_RECEIVED = 5,
    COHAVORA_EVENT_FRAME_CONTACT_REQUEST_HANDLED = 6,
    COHAVORA_EVENT_FRAME_ORG_TREE_UPDATED = 7,
    COHAVORA_EVENT_FRAME_MEETING_INVITED = 8,
    COHAVORA_EVENT_FRAME_PRESENCE_CHANGED_BATCH = 9,
    COHAVORA_EVENT_FRAME_CALL_INCOMING = 10,
    COHAVORA_EVENT_FRAME_CALL_ACCEPTED = 11,
    COHAVORA_EVENT_FRAME_CALL_REJECTED = 12,
    COHAVORA_EVENT_FRAME_CALL_CANCELLED = 13,
    COHAVORA_EVENT_FRAME_CALL_TIMEOUT = 14,
    COHAVORA_EVENT_FRAME_SESSION_DEVICES_CHANGED = 15,
    COHAVORA_EVENT_FRAME_CALL_HANDLED_ELSEWHERE = 16,
    COHAVORA_EVENT_FRAME_GUILD_JOINED = 17,
    COHAVORA_EVENT_FRAME_GUILD_LEFT = 18,
    COHAVORA_EVENT_FRAME_GUILD_STRUCTURE_UPDATED = 19,
    COHAVORA_EVENT_FRAME_GUILD_MEMBER_ROLE_UPDATED = 20,
    COHAVORA_EVENT_FRAME_GUILD_VOICE_STATE_UPDATED = 21,
    COHAVORA_EVENT_FRAME_CHANNEL_MESSAGE_CREATED = 22,
    COHAVORA_EVENT_FRAME_CHANNEL_MESSAGE_UPDATED = 23,
    COHAVORA_EVENT_FRAME_CHANNEL_MESSAGE_DELETED = 24,
    COHAVORA_EVENT_FRAME_DM_MESSAGE_CREATED = 25
} cohavora_event_stream_frame_type;

#pragma pack(push, 8)
typedef struct cohavora_voice_self_audio_state {
    uint32_t struct_size;
    uint8_t self_muted;
    uint8_t self_deafened;
    uint8_t pre_deafen_muted;
    uint8_t reserved;
} cohavora_voice_self_audio_state;
#pragma pack(pop)

COHAVORA_BUSINESS_C_API int32_t cohavora_workspace_mode_from_string(
    const char* mode_str);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_workspace_mode_to_string(
    int32_t mode,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API uint8_t cohavora_workspace_mode_needs_restart(
    int32_t active_mode,
    int32_t configured_mode);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_build_templates_catalog_json(
    const char* lang_code,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_build_ws_watch_frame_json(
    const char* const* guild_ids,
    size_t guild_count,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

// Metadata only. current/page contain {id,seq,deleted}, changed lists live IDs since
// dispatch (including deletions), hasMore describes the latest page. Returns sorted
// zero-based indices into current followed by page, without copying message bodies.
COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_plan_message_history_json(
    const char* request_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_voice_toggle_mic_mute(
    const cohavora_voice_self_audio_state* current_state,
    cohavora_voice_self_audio_state* out_next_state);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_voice_toggle_deafen(
    const cohavora_voice_self_audio_state* current_state,
    cohavora_voice_self_audio_state* out_next_state);

COHAVORA_BUSINESS_C_API int32_t cohavora_guild_clamp_participant_volume_percent(
    int32_t volume_percent);

COHAVORA_BUSINESS_C_API float cohavora_guild_participant_volume_to_linear_gain(
    int32_t volume_percent);

COHAVORA_BUSINESS_C_API int32_t cohavora_guild_linear_gain_to_participant_volume(
    float linear_gain);

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_guild_apply_participant_gain_pcm16(
    int16_t* samples,
    size_t sample_count,
    int32_t volume_percent,
    uint8_t locally_muted);

COHAVORA_BUSINESS_C_API uint8_t cohavora_guild_is_supported_dnd_duration(
    int32_t duration_minutes);

COHAVORA_BUSINESS_C_API int64_t cohavora_guild_compute_dnd_mute_until_ms(
    int32_t duration_minutes,
    int64_t now_ms);

COHAVORA_BUSINESS_C_API uint8_t cohavora_guild_is_dnd_muted_at(
    int64_t mute_until_ms,
    int64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_BUSINESS_C_H */
