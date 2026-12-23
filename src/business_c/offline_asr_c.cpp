// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"
#include "offline_asr_internal.h"

#include "src/core/speech/offline_asr_engine.h"

#include <memory>
#include <new>

namespace {
using namespace cohavora::business_c;
} // namespace

struct cohavora_offline_asr {
    std::unique_ptr<cohavora::speech::OfflineAsrEngine> engine;
};

bool cohavora::business_c::WaitForOfflineAsrReady(cohavora_offline_asr* asr) noexcept {
    return GuardValue<bool>(false, [asr] {
        return asr && asr->engine && asr->engine->WaitUntilReady();
    });
}

void cohavora_offline_asr_set_runtime_search_dir(const char* dir) {
    GuardVoid([&]() {
        cohavora::speech::SetOfflineAsrRuntimeSearchDir(SafeString(dir));
    });
}

uint8_t cohavora_offline_asr_is_backend_available(void) {
    return GuardValue<uint8_t>(0u, []() -> uint8_t {
        return (cohavora::speech::GetActiveSherpaApi().IsComplete() ||
                cohavora::speech::GetActiveVoskApi().IsComplete())
                   ? 1u
                   : 0u;
    });
}

uint8_t cohavora_offline_asr_is_sherpa_available(void) {
    return GuardValue<uint8_t>(0u, []() -> uint8_t {
        return cohavora::speech::ProbeSystemOfflineAsrBackends().sherpa_present ? 1u : 0u;
    });
}

cohavora_offline_asr* cohavora_offline_asr_create(
    const cohavora_offline_asr_options* options,
    cohavora_offline_asr_caption_fn callback,
    void* user_data) {
    return GuardValue<cohavora_offline_asr*>(nullptr, [&]() -> cohavora_offline_asr* {
        if (!HasValidStructSize(options) || IsNullOrEmpty(options->model_path) || !callback) {
            return nullptr;
        }
        cohavora::speech::OfflineAsrOptions core_opts;
        core_opts.model_path = SafeString(options->model_path);
        core_opts.language = IsNullOrEmpty(options->language)
            ? std::string("zh")
            : SafeString(options->language);
        core_opts.partial_throttle_ms = options->partial_throttle_ms <= 0
            ? cohavora::speech::kOfflineAsrDefaultPartialThrottleMs
            : options->partial_throttle_ms;

        auto engine = std::make_unique<cohavora::speech::OfflineAsrEngine>(
            std::move(core_opts),
            [callback, user_data](const cohavora::speech::OfflineAsrCaption& caption) {
                cohavora_offline_asr_caption c_caption{};
                c_caption.struct_size = sizeof(c_caption);
                c_caption.is_final = caption.is_final ? 1u : 0u;
                c_caption.speaker = caption.speaker.c_str();
                c_caption.track = caption.track.c_str();
                c_caption.segment_id = caption.segment_id.c_str();
                c_caption.text = caption.text.c_str();
                c_caption.language = caption.language.c_str();
                callback(&c_caption, user_data);
            });
        if (!engine->Start()) {
            return nullptr;
        }
        return new cohavora_offline_asr{std::move(engine)};
    });
}

uint8_t cohavora_offline_asr_offer_pcm(
    cohavora_offline_asr* asr,
    const char* speaker,
    const char* track,
    const int16_t* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!asr || !asr->engine) {
            return 0u;
        }
        return asr->engine->OfferFrame(
                   SafeString(speaker),
                   SafeString(track),
                   samples,
                   sample_count,
                   sample_rate,
                   channels)
                   ? 1u
                   : 0u;
    });
}

void cohavora_offline_asr_stop(cohavora_offline_asr* asr) {
    GuardVoid([&]() {
        if (asr && asr->engine) {
            asr->engine->Stop();
        }
    });
}

void cohavora_offline_asr_destroy(cohavora_offline_asr* asr) {
    if (!asr) {
        return;
    }
    GuardVoid([&]() {
        if (asr->engine) {
            asr->engine->Stop();
        }
    });
    GuardVoid([&]() {
        delete asr;
    });
}
