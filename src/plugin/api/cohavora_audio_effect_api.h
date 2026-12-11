// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#ifndef COHAVORA_AUDIO_EFFECT_API_H
#define COHAVORA_AUDIO_EFFECT_API_H

#include <stddef.h>
#include <stdint.h>

#include "cohavora_plugin_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COHAVORA_AUDIO_SR_16000 (UINT32_C(1) << 0)
#define COHAVORA_AUDIO_SR_48000 (UINT32_C(1) << 1)

typedef enum cohavora_platform_ns_policy {
    COHAVORA_NS_POLICY_DEFAULT = 0,
    COHAVORA_NS_POLICY_FORCE_DISABLE_OS_NS_KEEP_AEC = 1
} cohavora_platform_ns_policy;

#pragma pack(push, 8)
typedef struct cohavora_platform_3a_directive {
    uint32_t struct_size;
    uint8_t keep_platform_aec;
    uint8_t disable_platform_ns;
    uint8_t keep_platform_agc;
    uint8_t reserved[9];
} cohavora_platform_3a_directive;

typedef struct cohavora_audio_effect_descriptor_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    const char* plugin_id;
    uint32_t supported_sample_rates_mask;
    uint32_t frame_ms;
    uint32_t lookahead_samples;
    uint8_t has_builtin_aec;
    uint8_t has_builtin_agc;
    uint8_t reserved[2];
    void* descriptor_ctx;
    int32_t (COHAVORA_PLUGIN_CALL *create_instance)(
        uint32_t sample_rate_hz,
        uint32_t channels,
        const char* options_json,
        void** out_instance,
        void* descriptor_ctx);
    void (COHAVORA_PLUGIN_CALL *destroy_instance)(void* instance);
    int32_t (COHAVORA_PLUGIN_CALL *activate)(void* instance);
    void (COHAVORA_PLUGIN_CALL *deactivate)(void* instance);
    int32_t (COHAVORA_PLUGIN_CALL *process_int16_inplace)(
        void* instance,
        int16_t* interleaved_pcm,
        uint32_t sample_rate_hz,
        uint32_t channels,
        size_t samples_per_channel);
    int32_t (COHAVORA_PLUGIN_CALL *get_parameters_schema_json)(
        void* instance,
        char* out_buf,
        size_t out_cap,
        size_t* out_len);
    int32_t (COHAVORA_PLUGIN_CALL *update_parameters_json)(
        void* instance,
        const char* params_json);
    void (COHAVORA_PLUGIN_CALL *reset)(void* instance);
} cohavora_audio_effect_descriptor_v1;
#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* COHAVORA_AUDIO_EFFECT_API_H */
