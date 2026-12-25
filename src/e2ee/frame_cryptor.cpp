// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "frame_cryptor.h"
#include "meeting_encryption.h"
#include "api/crypto/frame_crypto_transformer.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <iostream>
#include "api/make_ref_counted.h"

namespace livekit {

namespace {
inline void CleanseAndClearBytes(std::vector<uint8_t>& buf) noexcept {
    if (!buf.empty()) {
        OPENSSL_cleanse(buf.data(), buf.size());
        buf.clear();
    }
}

struct ScopedByteVectorCleanse {
    std::vector<uint8_t>& buf;
    ~ScopedByteVectorCleanse() noexcept {
        if (!buf.empty()) {
            OPENSSL_cleanse(buf.data(), buf.size());
        }
    }
};
struct ThreadLocalCipherCtx {
    EVP_CIPHER_CTX* ctx = nullptr;
    ~ThreadLocalCipherCtx() {
        if (ctx) {
            EVP_CIPHER_CTX_free(ctx);
            ctx = nullptr;
        }
    }
    EVP_CIPHER_CTX* Acquire() noexcept {
        if (!ctx) {
            ctx = EVP_CIPHER_CTX_new();
        } else {
            EVP_CIPHER_CTX_reset(ctx);
        }
        return ctx;
    }
};

EVP_CIPHER_CTX* AcquireThreadCipherCtx() noexcept {
    thread_local ThreadLocalCipherCtx holder;
    return holder.Acquire();
}

unsigned ClassifyMimeCodecBit(std::string_view mime) noexcept {
    const size_t n = mime.size();
    if (n == 10 && mime[0] == 'a' && std::memcmp(mime.data(), "audio/opus", 10) == 0) {
        return 0;
    }
    if (n == 9 && mime[0] == 'v' && std::memcmp(mime.data(), "video/", 6) == 0) {
        if (mime[6] == 'V' && mime[7] == 'P') {
            if (mime[8] == '8') return 1;
            if (mime[8] == '9') return 2;
        } else if (mime[6] == 'H' && mime[7] == '2' && mime[8] == '6') {
            return 4;
        }
    } else if (n == 10 && mime[0] == 'v' && std::memcmp(mime.data(), "video/H264", 10) == 0) {
        return 3;
    }
    return 4;
}
class MediaReceiverHook : public webrtc::FrameTransformerInterface {
public:
    explicit MediaReceiverHook(std::shared_ptr<MediaReceiverGate> gate) : gate_(std::move(gate)) {}
    void Transform(std::unique_ptr<webrtc::TransformableFrameInterface> frame) override { gate_->Transform(std::move(frame)); }
    void RegisterTransformedFrameCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback) override { gate_->Register(std::move(callback)); }
    void RegisterTransformedFrameSinkCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback, uint32_t ssrc) override { gate_->Register(std::move(callback), ssrc); }
    void UnregisterTransformedFrameCallback() override { gate_->Unregister(); }
    void UnregisterTransformedFrameSinkCallback(uint32_t ssrc) override { gate_->Unregister(ssrc); }
private:
    std::shared_ptr<MediaReceiverGate> gate_;
};
class MediaDiscarder : public webrtc::FrameTransformerInterface {
public:
    void Transform(std::unique_ptr<webrtc::TransformableFrameInterface>) override {}
    void RegisterTransformedFrameCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback>) override {}
    void RegisterTransformedFrameSinkCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback>, uint32_t) override {}
    void UnregisterTransformedFrameCallback() override {}
    void UnregisterTransformedFrameSinkCallback(uint32_t) override {}
};
bool MediaActive(const E2eeManager::MediaObservation& observation) {
    return !observation.retired.load(std::memory_order_acquire) &&
        (!observation.binding_active || observation.binding_active->load(std::memory_order_acquire));
}
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
void TraceEncodedMediaFrame(const E2eeManager::MediaObservation& observation,
    const webrtc::TransformableFrameInterface& frame, MediaFrameTracePhase phase,
    uint64_t install_epoch, bool sif = false) {
    if (!observation.frame_trace) return;
    MediaFrameTraceRecord record;
    record.phase = phase;
    record.binding_id = observation.binding_id;
    record.generation = observation.generation;
    record.install_epoch = install_epoch;
    record.rtp_timestamp = frame.GetTimestamp();
    record.ssrc = frame.GetSsrc();
    record.ssrc_available = true;
    record.sif_match = sif;
    const auto bytes = frame.GetData();
    const auto size = bytes.size() - (sif ? observation.sif_trailer.size() : 0);
    record.sfu_vp8_signature = BoundedMediaFrameTrace::MatchesSfuVp8BlankFrame(bytes.data(), size);
    observation.frame_trace->Record(record);
}
#endif
class MediaOutput : public webrtc::TransformedFrameCallback {
public:
    MediaOutput(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> target,
                std::shared_ptr<E2eeManager::MediaObservation> observation)
        : target_(std::move(target)), observation_(std::move(observation)) {}
    void OnTransformedFrame(std::unique_ptr<webrtc::TransformableFrameInterface> frame) override {
        if (!MediaActive(*observation_)) return;
        const auto install_epoch = observation_->install_epoch->load(std::memory_order_acquire);
        observation_->frame_evidence.Complete(frame.get(), install_epoch);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        TraceEncodedMediaFrame(*observation_, *frame, MediaFrameTracePhase::Output, install_epoch);
#endif
        observation_->output.fetch_add(1, std::memory_order_relaxed);
        target_->OnTransformedFrame(std::move(frame));
    }
private:
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> target_;
    std::shared_ptr<E2eeManager::MediaObservation> observation_;
};
class MediaState : public webrtc::FrameCryptorTransformerObserver {
public:
    MediaState(std::shared_ptr<E2eeManager::MediaObservation> observation,
               E2eeManager::MediaStateChangedHandler handler,
               std::shared_ptr<FrameCryptorControl> track_control = nullptr)
        : observation_(std::move(observation)),
          handler_(std::move(handler)),
          track_control_(std::move(track_control)) {}
    void OnFrameCryptionStateChanged(const std::string, webrtc::FrameCryptionState state) override {
        if (!MediaActive(*observation_)) return;
        observation_->state.store(static_cast<int>(state), std::memory_order_relaxed);
        EncryptionState mapped = EncryptionState::INTERNAL_ERROR;
        switch (state) {
        case webrtc::kNew: mapped = EncryptionState::NEW; break;
        case webrtc::kOk: mapped = EncryptionState::OK; break;
        case webrtc::kEncryptionFailed: mapped = EncryptionState::ENCRYPTION_FAILED; break;
        case webrtc::kDecryptionFailed: mapped = EncryptionState::DECRYPTION_FAILED; break;
        case webrtc::kMissingKey: mapped = EncryptionState::MISSING_KEY; break;
        case webrtc::kKeyRatcheted: mapped = EncryptionState::KEY_RATCHETED; break;
        case webrtc::kInternalError: break;
        }
        observation_->reported_state.store(mapped, std::memory_order_release);
        if (track_control_) {
            track_control_->live_state.store(mapped, std::memory_order_release);
        }
        if (handler_) handler_(observation_, mapped);
    }
private:
    std::shared_ptr<E2eeManager::MediaObservation> observation_;
    E2eeManager::MediaStateChangedHandler handler_;
    std::shared_ptr<FrameCryptorControl> track_control_;
};
class MediaTransformer : public webrtc::FrameTransformerInterface {
public:
    MediaTransformer(webrtc::scoped_refptr<webrtc::FrameCryptorTransformer> cryptor,
                std::shared_ptr<E2eeManager::MediaObservation> observation,
                std::shared_ptr<std::atomic<int>> index,
                std::shared_ptr<void> owner,
                std::shared_ptr<FrameCryptorControl> track_control = nullptr,
                std::shared_ptr<FrameCryptorControl> participant_control = nullptr,
                std::shared_ptr<void> control_lease = nullptr)
        : cryptor_(std::move(cryptor)),
          cryptor_slot_(cryptor_ ? std::make_shared<const CryptorSlot>(CryptorSlot{cryptor_}) : nullptr),
          observation_(std::move(observation)),
          index_(std::move(index)),
          owner_(std::move(owner)),
          track_control_(std::move(track_control)),
          participant_control_(std::move(participant_control)),
          control_lease_(std::move(control_lease)) {}
    ~MediaTransformer() override {
        Retire();
    }
    void Retire() {
        observation_->retired.store(true, std::memory_order_release);
        cryptor_slot_.store(nullptr, std::memory_order_release);
        std::shared_ptr<void> retired_owner;
        std::shared_ptr<void> retired_control_lease;
        webrtc::scoped_refptr<webrtc::FrameCryptorTransformer> retired;
        {
            std::lock_guard lock(cryptor_mutex_);
            retired.swap(cryptor_);
            retired_owner.swap(owner_);
            retired_control_lease.swap(control_lease_);
        }
        if (retired) retired->UnRegisterFrameCryptorTransformerObserver();
        retired_control_lease.reset();
    }
    void Transform(std::unique_ptr<webrtc::TransformableFrameInterface> frame) override {
        if (!MediaActive(*observation_)) return;
        // Fail-closed pause when a per-participant/track FrameCryptor is disabled:
        // drop frames rather than toggling the native transformer to plaintext bypass.
        if (!GateEnabled()) return;
        const auto mime = frame->GetMimeType();
        const unsigned bit = ClassifyMimeCodecBit(mime);
        observation_->codec_mask.fetch_or(1u << bit, std::memory_order_relaxed);
        observation_->input.fetch_add(1, std::memory_order_relaxed);
        const bool sender_codec_allowed = bit == observation_->expected_codec ||
            (observation_->expected_codec == 3 && observation_->allow_vp8_fallback && bit == 1);
        // Unsupported encoded output is never sent unprotected or passed through.
        if (bit == 4 || (observation_->receiving ? ((bit != 0) != observation_->video)
                                               : !sender_codec_allowed)) {
            observation_->state.store(static_cast<int>(webrtc::FrameCryptionState::kInternalError));
            observation_->reported_state.store(EncryptionState::INTERNAL_ERROR, std::memory_order_release);
            return;
        }
        auto cryptor = Cryptor();
        if (!cryptor) return;
        const auto bytes = frame->GetData();
        const auto& trailer = observation_->sif_trailer;
        const bool sif = observation_->receiving && !trailer.empty() && bytes.size() >= trailer.size() &&
            std::equal(trailer.begin(), trailer.end(), bytes.end() - trailer.size());
        const auto install_epoch = observation_->install_epoch->load(std::memory_order_acquire);
        observation_->frame_evidence.Admit(frame.get(), install_epoch, !bytes.empty() && !sif);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        TraceEncodedMediaFrame(*observation_, *frame, MediaFrameTracePhase::Input, install_epoch, sif);
#endif
        const int selected = ResolveKeyIndex();
        if (selected >= 0 && last_index_.exchange(selected, std::memory_order_acq_rel) != selected) {
            cryptor->SetKeyIndex(selected);
        }
        static_cast<webrtc::FrameTransformerInterface*>(cryptor.get())->Transform(std::move(frame));
    }
    void RegisterTransformedFrameCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> sink) override {
        if (auto cryptor = Cryptor()) static_cast<webrtc::FrameTransformerInterface*>(cryptor.get())->RegisterTransformedFrameCallback(webrtc::make_ref_counted<MediaOutput>(sink, observation_));
    }
    void RegisterTransformedFrameSinkCallback(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> sink, uint32_t ssrc) override {
        if (auto cryptor = Cryptor()) static_cast<webrtc::FrameTransformerInterface*>(cryptor.get())->RegisterTransformedFrameSinkCallback(webrtc::make_ref_counted<MediaOutput>(sink, observation_), ssrc);
    }
    void UnregisterTransformedFrameCallback() override { if (auto cryptor = Cryptor()) static_cast<webrtc::FrameTransformerInterface*>(cryptor.get())->UnregisterTransformedFrameCallback(); }
    void UnregisterTransformedFrameSinkCallback(uint32_t ssrc) override { if (auto cryptor = Cryptor()) static_cast<webrtc::FrameTransformerInterface*>(cryptor.get())->UnregisterTransformedFrameSinkCallback(ssrc); }
private:
    bool GateEnabled() const noexcept {
        if (track_control_ && !track_control_->gate_enabled.load(std::memory_order_acquire)) {
            return false;
        }
        if (participant_control_ && !participant_control_->gate_enabled.load(std::memory_order_acquire)) {
            return false;
        }
        return true;
    }
    int ResolveKeyIndex() const noexcept {
        if (track_control_) {
            const int idx = track_control_->override_key_index.load(std::memory_order_acquire);
            if (idx >= 0) return idx;
        }
        if (participant_control_) {
            const int idx = participant_control_->override_key_index.load(std::memory_order_acquire);
            if (idx >= 0) return idx;
        }
        return index_ ? index_->load(std::memory_order_acquire) : -1;
    }
    struct CryptorSlot {
        webrtc::scoped_refptr<webrtc::FrameCryptorTransformer> cryptor;
    };
    webrtc::scoped_refptr<webrtc::FrameCryptorTransformer> Cryptor() const noexcept {
        if (auto slot = cryptor_slot_.load(std::memory_order_acquire)) {
            return slot->cryptor;
        }
        return nullptr;
    }
    std::mutex cryptor_mutex_;
    webrtc::scoped_refptr<webrtc::FrameCryptorTransformer> cryptor_;
    detail::AtomicSharedPtr<const CryptorSlot> cryptor_slot_;
    std::shared_ptr<E2eeManager::MediaObservation> observation_;
    std::shared_ptr<std::atomic<int>> index_;
    std::shared_ptr<void> owner_;
    std::shared_ptr<FrameCryptorControl> track_control_;
    std::shared_ptr<FrameCryptorControl> participant_control_;
    std::shared_ptr<void> control_lease_;
    std::atomic<int> last_index_{-1};
};
}

std::shared_ptr<MediaReceiverGate> CreateMediaReceiverGate() {
    auto gate = std::make_shared<MediaReceiverGate>();
    gate->self_ = gate;
    return gate;
}
webrtc::scoped_refptr<webrtc::FrameTransformerInterface> MediaReceiverGate::Hook() {
    return webrtc::make_ref_counted<MediaReceiverHook>(self_.lock());
}
bool MediaReceiverGate::SetTarget(uint64_t binding_serial, webrtc::scoped_refptr<webrtc::FrameTransformerInterface> target) {
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> previous;
    {
        std::lock_guard lock(mutex_);
        if (binding_serial <= binding_serial_) return false;
        if (target) {
            if (callback_) target->RegisterTransformedFrameCallback(callback_);
            for (const auto& [ssrc, callback] : sinks_) target->RegisterTransformedFrameSinkCallback(callback, ssrc);
        }
        previous.swap(target_);
        target_ = std::move(target);
        target_slot_.store(
            target_ ? std::make_shared<const TargetSlot>(TargetSlot{target_}) : nullptr,
            std::memory_order_release);
        binding_serial_ = binding_serial;
    }
    // Destroying an old backend may join its queue. Never do so under this lock.
    return true;
}
void MediaReceiverGate::Transform(std::unique_ptr<webrtc::TransformableFrameInterface> frame) {
    if (auto slot = target_slot_.load(std::memory_order_acquire); slot && slot->target) {
        slot->target->Transform(std::move(frame));
    }
}
void MediaReceiverGate::Register(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback) {
    std::lock_guard lock(mutex_);
    callback_ = std::move(callback);
    if (target_) target_->RegisterTransformedFrameCallback(callback_);
}
void MediaReceiverGate::Register(webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback, uint32_t ssrc) {
    std::lock_guard lock(mutex_);
    sinks_[ssrc] = std::move(callback);
    if (target_) target_->RegisterTransformedFrameSinkCallback(sinks_[ssrc], ssrc);
}
void MediaReceiverGate::Unregister() {
    std::lock_guard lock(mutex_);
    if (target_) target_->UnregisterTransformedFrameCallback();
    callback_ = nullptr;
}
void MediaReceiverGate::Unregister(uint32_t ssrc) {
    std::lock_guard lock(mutex_);
    if (target_) target_->UnregisterTransformedFrameSinkCallback(ssrc);
    sinks_.erase(ssrc);
}

struct E2eeManager::ControlRegistry {
    struct Entry {
        std::shared_ptr<FrameCryptorControl> control;
        uint64_t generation = 0;
        bool has_generation = false;
        std::size_t active_bindings = 0;
        bool retire_when_idle = false;
    };
    mutable std::mutex mutex;
    std::map<std::pair<std::string, std::string>, Entry> controls;
    std::map<std::pair<std::string, std::string>, std::shared_ptr<FrameCryptor>> cryptors;
};

int E2eeManager::ResolveKeyRingSize() const noexcept {
    const int configured = options_.key_provider ? options_.key_provider->options().key_ring_size : 16;
    return configured > 0 ? configured : 16;
}

std::shared_ptr<FrameCryptorControl> E2eeManager::FindControlLocked(
    const std::string& participant_identity,
    const std::string& track_sid) const {
    if (!control_registry_) return nullptr;
    std::lock_guard reg_lock(control_registry_->mutex);
    auto it = control_registry_->controls.find(std::make_pair(participant_identity, track_sid));
    if (it != control_registry_->controls.end()) {
        return it->second.control;
    }
    return nullptr;
}

std::shared_ptr<FrameCryptorControl> E2eeManager::GetOrCreateControlLocked(
    const std::string& participant_identity,
    const std::string& track_sid) {
    std::lock_guard reg_lock(control_registry_->mutex);
    auto key = std::make_pair(participant_identity, track_sid);
    auto& entry = control_registry_->controls[key];
    if (entry.control) {
        return entry.control;
    }
    auto ctrl = std::make_shared<FrameCryptorControl>();
    ctrl->gate_enabled.store(enabled_, std::memory_order_release);
    ctrl->key_ring_size.store(ResolveKeyRingSize(), std::memory_order_release);
    entry.control = ctrl;
    return ctrl;
}

std::pair<std::shared_ptr<FrameCryptorControl>, std::shared_ptr<void>>
E2eeManager::AcquireBindingControlLocked(
    const std::string& participant_identity,
    const std::string& track_sid,
    uint64_t generation) {
    std::lock_guard reg_lock(control_registry_->mutex);
    auto key = std::make_pair(participant_identity, track_sid);
    auto& entry = control_registry_->controls[key];
    if (!entry.control) {
        auto ctrl = std::make_shared<FrameCryptorControl>();
        ctrl->gate_enabled.store(enabled_, std::memory_order_release);
        ctrl->key_ring_size.store(ResolveKeyRingSize(), std::memory_order_release);
        entry.control = std::move(ctrl);
    }
    if (!entry.has_generation || generation >= entry.generation) {
        entry.generation = generation;
        entry.has_generation = true;
    }
    entry.retire_when_idle = false;
    ++entry.active_bindings;

    std::weak_ptr<ControlRegistry> weak_reg = control_registry_;
    std::shared_ptr<void> lease(nullptr, [weak_reg, key](void*) {
        if (auto reg = weak_reg.lock()) {
            std::lock_guard lock(reg->mutex);
            auto it = reg->controls.find(key);
            if (it == reg->controls.end()) return;
            if (it->second.active_bindings > 0) {
                --it->second.active_bindings;
            }
            if (it->second.active_bindings == 0 && it->second.retire_when_idle) {
                reg->cryptors.erase(key);
                reg->controls.erase(it);
            }
        }
    });
    return {entry.control, std::move(lease)};
}

bool E2eeManager::CanPublishMedia(const std::string& identity, const std::string& codec) const {
    if (codec != "opus" && codec != "vp8" && codec != "h264" && codec != "vp9") return false;
    if (options_.encryption_type != EncryptionType::GCM || !options_.key_provider) return false;
    int media_index = media_send_index_->load(std::memory_order_acquire);
    {
        std::lock_guard lock(mutex_);
        if (!enabled_) return false;
        if (auto ctrl = FindControlLocked(identity, std::string{})) {
            const int override_idx = ctrl->override_key_index.load(std::memory_order_acquire);
            if (override_idx >= 0) {
                media_index = override_idx;
            }
        }
    }
    auto key = options_.key_provider->options().shared_key
        ? options_.key_provider->GetSharedKey(media_index)
        : options_.key_provider->GetKey(identity, media_index);
    ScopedByteVectorCleanse wipe_key{key};
    return !identity.empty() && !key.empty();
}

webrtc::scoped_refptr<webrtc::FrameTransformerInterface> E2eeManager::CreateSenderCryptor(
    webrtc::Thread* signaling, const std::string& identity, const std::string& track,
    const std::string& codec, uint64_t generation, bool allow_vp8_fallback,
    std::function<void()>* retire) {
    if (retire) *retire = {};
    if (!signaling || (allow_vp8_fallback && codec != "h264")) return nullptr;
    if (codec != "opus" && codec != "vp8" && codec != "h264" && codec != "vp9") return nullptr;
    if (identity.empty() || options_.encryption_type != EncryptionType::GCM || !options_.key_provider) {
        return nullptr;
    }
    // Serialize admission and observation registration with SetEnabled: a
    // concurrent disable must not slip between the check and binding creation.
    std::lock_guard lock(mutex_);
    if (!enabled_) return nullptr;
    int initial_index = media_send_index_->load(std::memory_order_acquire);
    if (auto existing_p = FindControlLocked(identity, "")) {
        if (const int p_idx = existing_p->override_key_index.load(std::memory_order_acquire); p_idx >= 0) {
            initial_index = p_idx;
        }
    }
    if (auto existing_t = FindControlLocked(identity, track)) {
        if (const int t_idx = existing_t->override_key_index.load(std::memory_order_acquire); t_idx >= 0) {
            initial_index = t_idx;
        }
    }
    auto admission_key = options_.key_provider->options().shared_key
        ? options_.key_provider->GetSharedKey(initial_index)
        : options_.key_provider->GetKey(identity, initial_index);
    ScopedByteVectorCleanse wipe_admission_key{admission_key};
    if (admission_key.empty()) return nullptr;

    auto [track_control, track_lease] = AcquireBindingControlLocked(identity, track, generation);
    auto [participant_control, participant_lease] = AcquireBindingControlLocked(identity, "", generation);
    std::shared_ptr<void> combined_lease(nullptr,
        [t = std::move(track_lease), p = std::move(participant_lease)](void*) mutable {
            t.reset();
            p.reset();
        });

    const bool video = codec != "opus";
    options_.key_provider->ClaimMediaOwner(media_owner_);
    auto observation = std::make_shared<MediaObservation>(allow_vp8_fallback);
    observation->binding_id = ++next_media_binding_id_;
    observation->install_epoch = options_.key_provider->MediaInstallEpoch();
    observation->sif_trailer = options_.key_provider->MediaBackend()->options().uncrypted_magic_bytes;
    observation->track = track; observation->identity = identity; observation->video = video; observation->generation = generation;
    observation->expected_codec = codec == "opus" ? 0 : codec == "vp8" ? 1 : codec == "vp9" ? 2 : 3;
    auto cryptor = webrtc::scoped_refptr<webrtc::FrameCryptorTransformer>(new webrtc::FrameCryptorTransformer(
        signaling, identity, video ? webrtc::FrameCryptorTransformer::MediaType::kVideoFrame :
        webrtc::FrameCryptorTransformer::MediaType::kAudioFrame,
        webrtc::FrameCryptorTransformer::Algorithm::kAesGcm, options_.key_provider->MediaBackend()));
    cryptor->SetKeyIndex(initial_index);
    cryptor->SetEnabled(true);
    cryptor->RegisterFrameCryptorTransformerObserver(webrtc::make_ref_counted<MediaState>(
        observation, media_state_changed_handler_, track_control));
    std::erase_if(media_observations_, [](const auto& entry) { return entry.expired(); });
    media_observations_.push_back(observation);
    auto transformer = webrtc::make_ref_counted<MediaTransformer>(
        std::move(cryptor), std::move(observation), media_send_index_, media_owner_,
        std::move(track_control), std::move(participant_control), std::move(combined_lease));
    if (retire) *retire = [transformer] { transformer->Retire(); };
    return transformer;
}

std::vector<std::shared_ptr<const E2eeManager::MediaObservation>> E2eeManager::media_observations() const {
    std::lock_guard lock(mutex_);
    std::vector<std::shared_ptr<const MediaObservation>> result;
    for (const auto& entry : media_observations_) if (auto value = entry.lock()) result.push_back(std::move(value));
    return result;
}

MediaEncryptionStatus E2eeManager::ReadMediaStatus(uint64_t generation) const {
    std::lock_guard lock(mutex_);
    MediaEncryptionStatus result;
    result.native_generation = generation;
    result.policy_revision = data_packet_policy_revision_;
    result.enabled = enabled_ && options_.encryption_type == EncryptionType::GCM;
    if (!result.enabled) return result;
    const auto epoch = options_.key_provider->MediaInstallEpoch();
    result.install_epoch = epoch->load(std::memory_order_acquire);
    for (const auto& weak : media_observations_) {
        const auto binding = weak.lock();
        if (!binding || binding->generation != generation || !MediaActive(*binding)) continue;
        MediaEncryptionTrackStatus track;
        track.binding_id = binding->binding_id;
        track.participant_identity = binding->identity;
        track.track_id = binding->track;
        track.receiving = binding->receiving;
        track.video = binding->video;
        track.protected_after_current_install = !(result.install_epoch & 1) &&
            binding->frame_evidence.protected_epoch() == result.install_epoch;
        switch (binding->reported_state.load(std::memory_order_acquire)) {
        case EncryptionState::NEW: track.report = MediaCryptorReport::Waiting; break;
        case EncryptionState::OK: track.report = MediaCryptorReport::Ok; break;
        case EncryptionState::MISSING_KEY: track.report = MediaCryptorReport::MissingKey; break;
        case EncryptionState::KEY_RATCHETED: track.report = MediaCryptorReport::Ratcheted; break;
        default: track.report = MediaCryptorReport::Failed; break;
        }
        result.tracks.push_back(std::move(track));
    }
    // A concurrent explicit provider operation invalidates this sample's proof.
    if (epoch->load(std::memory_order_acquire) != result.install_epoch)
        for (auto& track : result.tracks) track.protected_after_current_install = false;
    return result;
}

FrameCryptor::FrameCryptor(const std::string& participant_identity,
                           const std::string& track_sid,
                           std::shared_ptr<KeyProvider> key_provider,
                           std::shared_ptr<FrameCryptorControl> control)
    : participant_identity_(participant_identity),
      track_sid_(track_sid),
      key_provider_(std::move(key_provider)),
      control_(std::move(control)) {
    if (control_) {
        enabled_.store(control_->gate_enabled.load(std::memory_order_acquire), std::memory_order_release);
        const int override_idx = control_->override_key_index.load(std::memory_order_acquire);
        if (override_idx >= 0) {
            key_index_.store(override_idx, std::memory_order_release);
        }
    }
}

bool FrameCryptor::enabled() const {
    return control_ ? control_->gate_enabled.load(std::memory_order_acquire)
                    : enabled_.load(std::memory_order_acquire);
}

void FrameCryptor::set_enabled(bool enabled) {
    enabled_.store(enabled, std::memory_order_release);
    if (control_) {
        control_->gate_enabled.store(enabled, std::memory_order_release);
    }
}

EncryptionState FrameCryptor::state() const {
    return control_ ? control_->live_state.load(std::memory_order_acquire) : state_;
}

int FrameCryptor::key_index() const noexcept {
    if (control_) {
        const int override_idx = control_->override_key_index.load(std::memory_order_acquire);
        if (override_idx >= 0) {
            return override_idx;
        }
    }
    return key_index_.load(std::memory_order_acquire);
}

void FrameCryptor::set_key_index(int index) {
    if (control_) {
        const int ring_size = control_->key_ring_size.load(std::memory_order_acquire);
        if (index < 0 || index >= ring_size) {
            return;
        }
        key_index_.store(index, std::memory_order_release);
        control_->override_key_index.store(index, std::memory_order_release);
        return;
    }
    if (index >= 0) {
        key_index_.store(index, std::memory_order_release);
    }
}

bool FrameCryptor::EncryptFrame(const std::vector<uint8_t>& unencrypted_payload, std::vector<uint8_t>& encrypted_payload) {
    if (!enabled()) {
        encrypted_payload.clear();
        state_ = EncryptionState::INTERNAL_ERROR;
        return false;
    }

    if (!key_provider_) {
        state_ = EncryptionState::MISSING_KEY;
        return false;
    }

    std::vector<uint8_t> key = key_provider_->GetKey(participant_identity_, key_index());
    ScopedByteVectorCleanse wipe_key{key};
    if (key.empty()) {
        key = key_provider_->GetSharedKey(key_index());
    }

    if (key.size() < 32 ||
        unencrypted_payload.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) {
        state_ = key.size() < 32 ? EncryptionState::MISSING_KEY : EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    // Generate 12-byte IV for AES-GCM
    uint8_t iv[12];
    if (RAND_bytes(iv, sizeof(iv)) != 1) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    EVP_CIPHER_CTX* ctx = AcquireThreadCipherCtx();
    if (!ctx) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    if (1 != EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr)) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    if (1 != EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv)) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    encrypted_payload.resize(sizeof(iv) + unencrypted_payload.size() + 16); // IV + Ciphertext + Tag(16)
    std::memcpy(encrypted_payload.data(), iv, sizeof(iv));

    int len = 0;
    int ciphertext_len = 0;
    if (1 != EVP_EncryptUpdate(ctx, encrypted_payload.data() + sizeof(iv), &len, unencrypted_payload.data(), static_cast<int>(unencrypted_payload.size()))) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }
    ciphertext_len = len;

    if (1 != EVP_EncryptFinal_ex(ctx, encrypted_payload.data() + sizeof(iv) + ciphertext_len, &len)) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }
    ciphertext_len += len;

    uint8_t tag[16];
    if (1 != EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag)) {
        state_ = EncryptionState::ENCRYPTION_FAILED;
        return false;
    }

    std::memcpy(encrypted_payload.data() + sizeof(iv) + ciphertext_len, tag, sizeof(tag));
    encrypted_payload.resize(sizeof(iv) + ciphertext_len + sizeof(tag));

    state_ = EncryptionState::OK;
    return true;
}

bool FrameCryptor::DecryptFrame(const std::vector<uint8_t>& encrypted_payload, std::vector<uint8_t>& decrypted_payload) {
    if (!enabled()) {
        decrypted_payload.clear();
        state_ = EncryptionState::INTERNAL_ERROR;
        return false;
    }

    if (encrypted_payload.size() < (12 + 16)) { // 12-byte IV + 16-byte Tag minimum
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }

    if (!key_provider_) {
        state_ = EncryptionState::MISSING_KEY;
        return false;
    }

    std::vector<uint8_t> key = key_provider_->GetKey(participant_identity_, key_index());
    ScopedByteVectorCleanse wipe_key{key};
    if (key.empty()) {
        key = key_provider_->GetSharedKey(key_index());
    }

    if (key.size() < 32) {
        state_ = EncryptionState::MISSING_KEY;
        return false;
    }

    const uint8_t* iv = encrypted_payload.data();
    size_t ciphertext_len = encrypted_payload.size() - 12 - 16;
    if (ciphertext_len > static_cast<size_t>((std::numeric_limits<int>::max)())) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }
    const uint8_t* ciphertext = encrypted_payload.data() + 12;
    const uint8_t* tag = encrypted_payload.data() + 12 + ciphertext_len;

    EVP_CIPHER_CTX* ctx = AcquireThreadCipherCtx();
    if (!ctx) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }

    if (1 != EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr)) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }

    if (1 != EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), iv)) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }

    decrypted_payload.resize(ciphertext_len);
    int len = 0;
    int plaintext_len = 0;
    if (1 != EVP_DecryptUpdate(ctx, decrypted_payload.data(), &len, ciphertext, static_cast<int>(ciphertext_len))) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }
    plaintext_len = len;

    if (1 != EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<uint8_t*>(tag))) {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }

    int ret = EVP_DecryptFinal_ex(ctx, decrypted_payload.data() + plaintext_len, &len);

    if (ret > 0) {
        plaintext_len += len;
        decrypted_payload.resize(plaintext_len);
        state_ = EncryptionState::OK;
        return true;
    } else {
        state_ = EncryptionState::DECRYPTION_FAILED;
        return false;
    }
}

struct DataPacketCryptor::PacketBackend {
    std::mutex mutex;
    // One cached key context: bounded even with arbitrarily many sender IDs.
    std::string identity;
    uint32_t index = 0;
    std::vector<uint8_t> material;
    webrtc::scoped_refptr<webrtc::KeyProvider> provider;
    webrtc::scoped_refptr<webrtc::DataPacketCryptor> cryptor;

    ~PacketBackend() {
        CleanseAndClearBytes(material);
    }
};

DataPacketCryptor::DataPacketCryptor(std::shared_ptr<KeyProvider> key_provider)
    : packet_backend_(std::make_shared<PacketBackend>()),
      send_backend_(std::make_shared<PacketBackend>()),
      key_provider_(std::move(key_provider)) {}

std::variant<EncryptedDataPacket, PacketCryptoError>
DataPacketCryptor::EncryptPacket(std::string_view sender_identity, int key_index,
                                const std::vector<uint8_t>& payload,
                                size_t max_packet_bytes) {
    // Account for both the IV and the authentication tag before encrypting.
    if (max_packet_bytes < 28 || payload.size() > max_packet_bytes - 12 - 16)
        return PacketCryptoError::SizeLimitExceeded;
    if (sender_identity.empty()) return PacketCryptoError::InvalidEnvelope;
    if (!key_provider_) return PacketCryptoError::MissingKey;
    try {
        const auto options = key_provider_->options();
        const int ring_size = options.key_ring_size <= 0 ? 16 :
            std::min(options.key_ring_size, 255);
        if (key_index < 0 || key_index >= ring_size)
            return PacketCryptoError::InvalidEnvelope;
        std::lock_guard lock(send_backend_->mutex);
        const std::string identity(sender_identity);
        // One material snapshot for this exact identity/slot, even during rotation.
        auto material = options.shared_key ? key_provider_->GetSharedKey(key_index)
                                          : key_provider_->GetKey(identity, key_index);
        ScopedByteVectorCleanse wipe_material{material};
        if (material.empty()) return PacketCryptoError::MissingKey;
        auto& backend = *send_backend_;
        if (!backend.cryptor || backend.identity != identity) {
            webrtc::KeyProviderOptions native_options;
            native_options.shared_key = options.shared_key;
            native_options.key_ring_size = ring_size;
            native_options.ratchet_salt.assign(options.ratchet_salt.begin(), options.ratchet_salt.end());
            native_options.key_derivation_algorithm =
                options.key_derivation_algorithm == KeyDerivationAlgorithm::Hkdf
                    ? webrtc::kHKDF : webrtc::kPBKDF2;
            native_options.ratchet_window_size = 0;
            auto provider = webrtc::make_ref_counted<webrtc::DefaultKeyProviderImpl>(native_options);
            auto cryptor = webrtc::make_ref_counted<webrtc::DataPacketCryptor>(
                webrtc::FrameCryptorTransformer::Algorithm::kAesGcm, provider);
            backend.provider = std::move(provider);
            backend.cryptor = std::move(cryptor);
            backend.identity = identity;
            CleanseAndClearBytes(backend.material);
        }
        if (backend.index != static_cast<uint32_t>(key_index) || backend.material != material) {
            const bool installed = options.shared_key
                ? backend.provider->SetSharedKey(key_index, material)
                : backend.provider->SetKey(identity, key_index, material);
            if (!installed) return PacketCryptoError::BackendFailure;
            backend.index = static_cast<uint32_t>(key_index);
            CleanseAndClearBytes(backend.material);
            backend.material = std::move(material);
        }
        // Keep the sending cryptor alive across slot/material changes, preserving
        // its IV counter. Receive-side cache replacement never resets this state.
        auto sealed = backend.cryptor->Encrypt(identity, key_index, payload);
        if (!sealed.ok()) return PacketCryptoError::BackendFailure;
        const auto& result = sealed.value();
        if (result->iv.size() != 12 || result->data.size() != payload.size() + 16 ||
            result->key_index != key_index)
            return PacketCryptoError::BackendFailure;
        return EncryptedDataPacket{EncryptionType::GCM, result->key_index,
                                   result->iv, result->data};
    } catch (...) {
        return PacketCryptoError::BackendFailure;
    }
}

std::variant<AuthenticatedDataPayload, PacketCryptoError>
DataPacketCryptor::DecryptPacket(std::string_view sender_identity,
                               const EncryptedDataPacket& packet,
                               size_t max_packet_bytes) {
    if (packet.encryption_type != EncryptionType::GCM)
        return PacketCryptoError::UnsupportedType;
    if (max_packet_bytes < 28 ||
        packet.iv.size() > max_packet_bytes ||
        packet.ciphertext.size() > max_packet_bytes - packet.iv.size())
        return PacketCryptoError::SizeLimitExceeded;
    if (sender_identity.empty() || packet.iv.size() != 12 ||
        packet.ciphertext.size() < 16)
        return PacketCryptoError::InvalidEnvelope;
    if (!key_provider_) return PacketCryptoError::MissingKey;

    try {
        const auto options = key_provider_->options();
        const auto ring_size = options.key_ring_size <= 0 ? 16 :
            std::min(options.key_ring_size, 255);
        // Check before narrowing: the native key ring indexes without bounds checks.
        if (packet.key_index >= static_cast<uint32_t>(ring_size))
            return PacketCryptoError::InvalidEnvelope;
        std::lock_guard lock(packet_backend_->mutex);
        const std::string identity(sender_identity);
        // Get*Key takes the provider lock and returns one consistent material snapshot.
        auto material = options.shared_key
            ? key_provider_->GetSharedKey(static_cast<int>(packet.key_index))
            : key_provider_->GetKey(identity, static_cast<int>(packet.key_index));
        ScopedByteVectorCleanse wipe_material{material};
        if (material.empty()) return PacketCryptoError::MissingKey;
        auto& backend = *packet_backend_;
        if (!backend.cryptor || backend.identity != identity ||
            backend.index != packet.key_index || backend.material != material) {
            webrtc::KeyProviderOptions native_options;
            native_options.shared_key = options.shared_key;
            native_options.key_ring_size = ring_size;
            native_options.ratchet_salt.assign(
                options.ratchet_salt.begin(), options.ratchet_salt.end());
            native_options.key_derivation_algorithm =
                options.key_derivation_algorithm == KeyDerivationAlgorithm::Hkdf
                    ? webrtc::kHKDF : webrtc::kPBKDF2;
            // Packet reception uses explicitly installed slots. Do not silently
            // adopt the frame backend's different automatic ratchet semantics.
            native_options.ratchet_window_size = 0;
            auto provider = webrtc::make_ref_counted<webrtc::DefaultKeyProviderImpl>(native_options);
            const bool installed = options.shared_key
                ? provider->SetSharedKey(static_cast<int>(packet.key_index), material)
                : provider->SetKey(identity, static_cast<int>(packet.key_index), material);
            if (!installed) return PacketCryptoError::BackendFailure;
            auto cryptor = webrtc::make_ref_counted<webrtc::DataPacketCryptor>(
                webrtc::FrameCryptorTransformer::Algorithm::kAesGcm, provider);
            backend.cryptor = std::move(cryptor);
            backend.provider = std::move(provider);
            backend.identity = identity;
            backend.index = packet.key_index;
            CleanseAndClearBytes(backend.material);
            backend.material = std::move(material);
        }
        auto envelope = webrtc::make_ref_counted<webrtc::EncryptedPacket>(
            packet.ciphertext, packet.iv, static_cast<uint8_t>(packet.key_index));
        auto result = backend.cryptor->Decrypt(identity, envelope);
        if (!result.ok()) return PacketCryptoError::AuthenticationFailed;
        return AuthenticatedDataPayload{EncryptionType::GCM, std::move(result.value())};
    } catch (...) {
        // Never expose backend exceptions, key material or unauthenticated bytes.
        return PacketCryptoError::BackendFailure;
    }
}

bool DataPacketCryptor::EncryptData(const std::vector<uint8_t>& plain_data, std::vector<uint8_t>& encrypted_data) {
    FrameCryptor cryptor("global", "data_packet", key_provider_);
    return cryptor.EncryptFrame(plain_data, encrypted_data);
}

bool DataPacketCryptor::DecryptData(const std::vector<uint8_t>& encrypted_data, std::vector<uint8_t>& decrypted_data) {
    FrameCryptor cryptor("global", "data_packet", key_provider_);
    return cryptor.DecryptFrame(encrypted_data, decrypted_data);
}

E2eeManager::E2eeManager(const E2eeOptions& options)
    : options_(options),
      enabled_(options.encryption_type != EncryptionType::NONE),
      data_packet_key_index_(options.data_packet_key_index),
      data_packet_cryptor_(std::make_shared<DataPacketCryptor>(options.key_provider)),
      control_registry_(std::make_shared<ControlRegistry>()) {
    media_send_index_->store(options.media_key_index);
}

std::shared_ptr<void> E2eeManager::AcquireMediaPublishPolicy() {
    std::lock_guard lock(mutex_);
    auto leases = media_policy_leases_;
    leases->fetch_add(1);
    return std::shared_ptr<void>(nullptr, [leases](void*) { leases->fetch_sub(1); });
}

void E2eeManager::PrepareMediaSession(const std::vector<uint8_t>& sif_trailer) {
    std::lock_guard lock(mutex_);
    for (const auto& entry : media_observations_) {
        if (auto observation = entry.lock(); observation && !observation->retired.load())
            throw std::logic_error("media session preparation requires retired bindings");
    }
    if (options_.key_provider) options_.key_provider->PrepareMediaSession(sif_trailer, media_owner_);
}

bool E2eeManager::HasActiveMediaBindings() const {
    std::lock_guard lock(mutex_);
    for (const auto& entry : media_observations_)
        if (auto value = entry.lock(); value && !value->retired.load()) return true;
    return false;
}

webrtc::scoped_refptr<webrtc::FrameTransformerInterface> CreateMediaDiscarder() {
    return webrtc::make_ref_counted<MediaDiscarder>();
}

void E2eeManager::SetMediaFrameTrace(std::shared_ptr<BoundedMediaFrameTrace> trace) {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    std::lock_guard lock(mutex_);
    if (std::any_of(media_observations_.begin(), media_observations_.end(),
        [](const auto& entry) { auto value = entry.lock(); return value && !value->retired.load(); })) {
        throw std::logic_error("media frame trace requires retired bindings");
    }
    media_frame_trace_ = std::move(trace);
#else
    (void)trace;
#endif
}

webrtc::scoped_refptr<webrtc::FrameTransformerInterface> E2eeManager::CreateReceiverCryptor(
    webrtc::Thread* signaling, const std::string& identity, const std::string& track,
    bool video, uint64_t generation, std::shared_ptr<const std::atomic<bool>> binding_active,
    std::function<void()>* retire, std::shared_ptr<const MediaObservation>* observation_out) {
    if (observation_out) observation_out->reset();
    if (!signaling || identity.empty() || track.empty() || !binding_active ||
        options_.encryption_type != EncryptionType::GCM || !options_.key_provider) return nullptr;
    std::lock_guard lock(mutex_);
    if (!enabled_) return nullptr;
    options_.key_provider->ClaimMediaOwner(media_owner_);
    auto [track_control, track_lease] = AcquireBindingControlLocked(identity, track, generation);
    auto [participant_control, participant_lease] = AcquireBindingControlLocked(identity, "", generation);
    std::shared_ptr<void> combined_lease(nullptr,
        [t = std::move(track_lease), p = std::move(participant_lease)](void*) mutable {
            t.reset();
            p.reset();
        });
    auto observation = std::make_shared<MediaObservation>();
    observation->binding_id = ++next_media_binding_id_;
    observation->install_epoch = options_.key_provider->MediaInstallEpoch();
    observation->sif_trailer = options_.key_provider->MediaBackend()->options().uncrypted_magic_bytes;
    observation->track = track; observation->identity = identity;
    observation->video = video;
    observation->receiving = true;
    observation->generation = generation;
    observation->binding_active = std::move(binding_active);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    if (video) observation->frame_trace = media_frame_trace_;
#endif
    // Missing keys remain fail-closed in the backend, but the binding survives
    // so an explicit later key installation can recover without plaintext.
    auto cryptor = webrtc::scoped_refptr<webrtc::FrameCryptorTransformer>(new webrtc::FrameCryptorTransformer(
        signaling, identity, video ? webrtc::FrameCryptorTransformer::MediaType::kVideoFrame :
        webrtc::FrameCryptorTransformer::MediaType::kAudioFrame,
        webrtc::FrameCryptorTransformer::Algorithm::kAesGcm, options_.key_provider->MediaBackend()));
    if (const int t_idx = track_control->override_key_index.load(std::memory_order_acquire); t_idx >= 0) {
        cryptor->SetKeyIndex(t_idx);
    } else if (const int p_idx = participant_control->override_key_index.load(std::memory_order_acquire); p_idx >= 0) {
        cryptor->SetKeyIndex(p_idx);
    }
    cryptor->SetEnabled(true);
    cryptor->RegisterFrameCryptorTransformerObserver(webrtc::make_ref_counted<MediaState>(
        observation, media_state_changed_handler_, track_control));
    std::erase_if(media_observations_, [](const auto& entry) { return entry.expired(); });
    media_observations_.push_back(observation);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    if (observation->frame_trace) {
        // A numeric event survives even a binding that retires before fixture polling.
        MediaFrameTraceRecord record;
        record.phase = MediaFrameTracePhase::BindingCreated;
        record.binding_id = observation->binding_id;
        record.generation = observation->generation;
        record.install_epoch = observation->install_epoch->load(std::memory_order_acquire);
        observation->frame_trace->Record(record);
        if (observation_out) *observation_out = observation;
    }
#endif
    auto transformer = webrtc::make_ref_counted<MediaTransformer>(
        std::move(cryptor), std::move(observation), nullptr, media_owner_,
        std::move(track_control), std::move(participant_control), std::move(combined_lease));
    if (retire) *retire = [transformer] { transformer->Retire(); };
    return transformer;
}

void E2eeManager::SetEnabled(bool enabled) {
    std::lock_guard lock(mutex_);
    if (enabled && options_.encryption_type == EncryptionType::NONE)
        throw std::invalid_argument("NONE policy cannot enable encryption; install a GCM policy");
    if (enabled != enabled_ && media_policy_leases_->load() != 0)
        throw std::logic_error("media publication policy is in use");
    if (!enabled && std::any_of(media_observations_.begin(), media_observations_.end(),
        [](const auto& binding) { auto value = binding.lock(); return value && !value->retired.load(); })) {
        throw std::logic_error("protected media must stop before encryption is disabled");
    }
    if (enabled_ != enabled) ++data_packet_policy_revision_;
    enabled_ = enabled;
    std::lock_guard reg_lock(control_registry_->mutex);
    for (auto& [key, cryptor] : control_registry_->cryptors) {
        if (cryptor) cryptor->set_enabled(enabled);
    }
    for (auto& [key, entry] : control_registry_->controls) {
        if (entry.control) entry.control->gate_enabled.store(enabled, std::memory_order_release);
    }
}

E2eeManager::DataPacketState E2eeManager::data_packet_state() const {
    std::lock_guard lock(mutex_);
    return {enabled_, data_packet_key_index_, data_packet_policy_revision_};
}

bool E2eeManager::InstallRecoveryKey(const std::shared_ptr<MeetingSecretHandle>& secret) {
    if (!secret) return false;
    std::lock_guard lock(mutex_);
    if (!enabled_ || options_.encryption_type != EncryptionType::GCM ||
        !options_.key_provider || !options_.key_provider->options().shared_key ||
        data_packet_key_index_ != 0 || media_send_index_->load() != 0) {
        secret->Revoke();
        return false;
    }
    try { secret->ConsumeInto(*options_.key_provider); }
    catch (const EncryptionRequestException&) { return false; }
    ++data_packet_policy_revision_;
    return true;
}

bool E2eeManager::SetDataPacketKeyIndex(int index) {
    const int configured = options_.key_provider ? options_.key_provider->options().key_ring_size : 16;
    const int ring_size = configured <= 0 ? 16 : std::min(configured, 255);
    if (index < 0 || index >= ring_size) return false;
    std::lock_guard lock(mutex_);
    data_packet_key_index_ = index;
    return true;
}

bool E2eeManager::SetMediaKeyIndex(int index) {
    const int configured = options_.key_provider ? options_.key_provider->options().key_ring_size : 16;
    if (index < 0 || index >= configured) return false;
    media_send_index_->store(index, std::memory_order_release);
    return true;
}

std::shared_ptr<FrameCryptor> E2eeManager::GetCryptor(const std::string& participant_identity, const std::string& track_sid) {
    std::lock_guard lock(mutex_);
    auto control = GetOrCreateControlLocked(participant_identity, track_sid);
    std::lock_guard reg_lock(control_registry_->mutex);
    auto key = std::make_pair(participant_identity, track_sid);
    auto it = control_registry_->cryptors.find(key);
    if (it != control_registry_->cryptors.end() && it->second) {
        return it->second;
    }

    auto cryptor = std::make_shared<FrameCryptor>(
        participant_identity, track_sid, options_.key_provider, std::move(control));
    control_registry_->cryptors[key] = cryptor;
    return cryptor;
}

void E2eeManager::SetSharedKey(const std::vector<uint8_t>& key, int key_index) {
    std::lock_guard lock(mutex_);
    if (!options_.key_provider) {
        throw std::logic_error("key provider is unavailable");
    }
    options_.key_provider->SetSharedKey(key, key_index);
    ++data_packet_policy_revision_;
}

std::vector<uint8_t> E2eeManager::ExportSharedKey(int key_index) const {
    std::lock_guard lock(mutex_);
    return options_.key_provider ? options_.key_provider->GetSharedKey(key_index) : std::vector<uint8_t>{};
}

std::vector<uint8_t> E2eeManager::RatchetSharedKey(int key_index) {
    std::lock_guard lock(mutex_);
    if (!options_.key_provider) return {};
    auto derived = options_.key_provider->RatchetSharedKey(key_index);
    if (!derived.empty()) {
        ++data_packet_policy_revision_;
    }
    return derived;
}

bool E2eeManager::SetKey(const std::string& participant_identity, const std::vector<uint8_t>& key, int key_index) {
    std::lock_guard lock(mutex_);
    if (!options_.key_provider) return false;
    if (!options_.key_provider->SetKey(participant_identity, key_index, key)) return false;
    ++data_packet_policy_revision_;
    return true;
}

std::vector<uint8_t> E2eeManager::ExportKey(const std::string& participant_identity, int key_index) const {
    std::lock_guard lock(mutex_);
    return options_.key_provider
        ? options_.key_provider->GetKey(participant_identity, key_index)
        : std::vector<uint8_t>{};
}

std::vector<uint8_t> E2eeManager::RatchetKey(const std::string& participant_identity, int key_index) {
    std::lock_guard lock(mutex_);
    if (!options_.key_provider) return {};
    auto derived = options_.key_provider->RatchetKey(participant_identity, key_index);
    if (!derived.empty()) {
        ++data_packet_policy_revision_;
    }
    return derived;
}

std::vector<std::shared_ptr<FrameCryptor>> E2eeManager::frame_cryptors() const {
    std::lock_guard lock(mutex_);
    std::lock_guard reg_lock(control_registry_->mutex);
    std::vector<std::shared_ptr<FrameCryptor>> result;
    result.reserve(control_registry_->cryptors.size());
    for (const auto& [key, cryptor] : control_registry_->cryptors) {
        (void)key;
        if (cryptor) {
            result.push_back(cryptor);
        }
    }
    return result;
}

void E2eeManager::RetireTrackControl(const std::string& participant_identity,
                                     const std::string& track_sid,
                                     uint64_t generation) {
    if (participant_identity.empty() || track_sid.empty()) return;
    std::lock_guard lock(mutex_);
    std::erase_if(media_observations_, [](const auto& entry) { return entry.expired(); });
    std::lock_guard reg_lock(control_registry_->mutex);
    auto key = std::make_pair(participant_identity, track_sid);
    auto it = control_registry_->controls.find(key);
    if (it == control_registry_->controls.end()) return;
    if (generation != 0 && it->second.has_generation && it->second.generation > generation) {
        return;
    }
    if (it->second.active_bindings > 0) {
        it->second.retire_when_idle = true;
        return;
    }
    control_registry_->cryptors.erase(key);
    control_registry_->controls.erase(it);
}

void E2eeManager::RetireParticipantControls(const std::string& participant_identity,
                                            uint64_t generation) {
    if (participant_identity.empty()) return;
    std::lock_guard lock(mutex_);
    std::erase_if(media_observations_, [](const auto& entry) { return entry.expired(); });
    std::lock_guard reg_lock(control_registry_->mutex);
    for (auto it = control_registry_->controls.begin(); it != control_registry_->controls.end();) {
        if (it->first.first != participant_identity) {
            ++it;
            continue;
        }
        if (generation != 0 && it->second.has_generation && it->second.generation > generation) {
            ++it;
            continue;
        }
        if (it->second.active_bindings > 0) {
            it->second.retire_when_idle = true;
            ++it;
            continue;
        }
        control_registry_->cryptors.erase(it->first);
        it = control_registry_->controls.erase(it);
    }
}

void E2eeManager::RetireStaleGenerationControls(uint64_t min_active_generation) {
    if (min_active_generation == 0) return;
    std::lock_guard lock(mutex_);
    std::erase_if(media_observations_, [](const auto& entry) { return entry.expired(); });
    std::lock_guard reg_lock(control_registry_->mutex);
    for (auto it = control_registry_->controls.begin(); it != control_registry_->controls.end();) {
        if (!it->second.has_generation || it->second.generation >= min_active_generation) {
            ++it;
            continue;
        }
        if (it->second.active_bindings > 0) {
            it->second.retire_when_idle = true;
            ++it;
            continue;
        }
        control_registry_->cryptors.erase(it->first);
        it = control_registry_->controls.erase(it);
    }
}

std::size_t E2eeManager::cryptor_control_count() const {
    std::lock_guard lock(mutex_);
    std::lock_guard reg_lock(control_registry_->mutex);
    return control_registry_->controls.size();
}

bool IsE2eeMediaBackendAvailable() noexcept {
#if defined(COHAVORA_E2EE_MEDIA_GUARD)
    return true;
#else
    return false;
#endif
}

} // namespace livekit
