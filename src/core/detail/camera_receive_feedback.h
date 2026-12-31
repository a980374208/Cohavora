// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/participant_event.h"
#include "telemetry/stats.h"
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "diagnostic_camera_cadence.h"
#include "telemetry/camera_recovery_diagnostic.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace livekit::detail {

// One sampler per subscriber peer, shared by its active camera bindings.
// Access is serialized by Room. A cancelled or failed collection releases
// its reservation when the last completion owner goes away.
struct CameraStatsSampler {
    using TimePoint = std::chrono::steady_clock::time_point;
    struct Request {
        // A serial can be allocated before attachment completes. Only
        // receivers actually active at admission may supply a baseline.
        template<class Receivers>
        void CaptureAudio(const Receivers& receivers) {
            for (const auto& receiver : receivers) {
                const auto& media = receiver.media_binding;
                if (receiver.audio_telemetry_probe && media && media->active.load(std::memory_order_acquire))
                    microphones.emplace(media->key.serial, media);
            }
        }
        std::unordered_map<std::uint64_t, MediaBindingTicket> microphones;
    };
    std::weak_ptr<Request> pending;
    TimePoint last_attempt{};
    std::uint64_t epoch = 1;

    void Invalidate() {
        ++epoch;
        pending.reset();
        last_attempt = {};
    }

    std::shared_ptr<Request> Reserve(TimePoint now) {
        if (!pending.expired() || now - last_attempt < std::chrono::seconds(1)) return {};
        auto ticket = std::make_shared<Request>();
        pending = ticket;
        last_attempt = now;
        return ticket;
    }
};

// Borrow one subscriber report for the duration of its dispatch under the
// Room lock. Ambiguous native track identifiers must not join two streams.
struct CameraStatsView {
    CameraStatsView(const StatsReport& report) : timestamp_ms(report.timestamp_ms) {
        for (const auto& item : report.inbound_rtp) {
            if (!item.track_identifier_available || item.track_identifier.empty()) continue;
            auto [it, added] = streams.emplace(item.track_identifier, &item);
            if (!added) it->second = nullptr;
        }
        for (const auto& pair : report.candidate_pairs) {
            if (!pair.current_pair || !pair.selected_relationship_available) continue;
            if (selected) {
                streams.clear();
                return;
            }
            selected = &pair;
        }
    }

    const InboundRtpStreamStats* Find(std::string_view track) const {
        const auto it = streams.find(track);
        return it == streams.end() ? nullptr : it->second;
    }

    std::int64_t timestamp_ms;
    const CandidatePairStats* selected = nullptr;
    std::unordered_map<std::string_view, const InboundRtpStreamStats*> streams;
};

class CameraReceiveFeedback {
public:
    using TimePoint = CameraStatsSampler::TimePoint;
    explicit CameraReceiveFeedback(TimePoint attached,
            std::shared_ptr<CameraStatsSampler> peer = {})
        : sampler(peer ? std::move(peer) : std::make_shared<CameraStatsSampler>()),
          path_started_(attached) {}

    const std::shared_ptr<CameraStatsSampler> sampler;

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    using Trace = telemetry::CameraRecoveryDiagnostic;
    const std::uint64_t diagnostic_camera = telemetry::camera_recovery.NewCamera();
    const std::shared_ptr<DiagnosticCameraCadence> cadence = DiagnosticCameraCadence::Active()
        ? std::make_shared<DiagnosticCameraCadence>(diagnostic_camera) : nullptr;

    // Policy watchdog only. In particular, DownshiftDelay continues to use
    // HighStallBudget without any diagnostic influence on the PLI schedule.
    bool CadenceReady(std::int64_t decoded_ns, TimePoint entered) const {
        const auto path = PathStarted();
        return path != TimePoint::max() && FrameSince(decoded_ns, path) &&
            cadence && cadence->Qualifies(decoded_ns, std::max(entered, path)) &&
            high_frame_ns_.load(std::memory_order_acquire) == decoded_ns &&
            fast_frame_ns_.load(std::memory_order_acquire) == decoded_ns;
    }

    void TraceDecision(Trace::Action action, TimePoint now, TimePoint phase,
                       TimePoint deadline = {}, std::int64_t cadence_frame = 0) const {
        if (!telemetry::camera_recovery.Active()) return;
        Trace::Event event{action, diagnostic_camera, now};
        event.phase = phase;
        if (deadline != TimePoint{})
            event.delay_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (lock) FillTrace(event);
        if (cadence_frame) event.high_ns = cadence_frame;
        telemetry::camera_recovery.Record(event, cadence_frame ? fast_high_stall.count() : 0);
    }
#endif

    static constexpr auto key_frame_wait = std::chrono::milliseconds(300);
    static constexpr auto recovery_first_wait = std::chrono::milliseconds(550);
    static constexpr auto recovery_key_frame_retry = std::chrono::milliseconds(1600);
    static constexpr auto handover_limit = std::chrono::seconds(3);
    static constexpr auto high_stall = std::chrono::milliseconds(1100);
    static constexpr auto fast_high_stall = std::chrono::milliseconds(750);
    static constexpr auto high_repair_gap = std::chrono::milliseconds(350);
    static constexpr auto stalled_key_frame_wait = std::chrono::milliseconds(150);
    static constexpr auto stalled_key_frame_retry = std::chrono::milliseconds(1350);
    static constexpr auto key_frame_retry = std::chrono::milliseconds(1800);
    static constexpr auto stalled_key_frame_rescue = stalled_key_frame_retry + key_frame_retry;
    static constexpr auto key_frame_rescue = std::chrono::milliseconds(3600);
    static constexpr auto key_frame_slot = std::chrono::milliseconds(700);
    static bool IsResize(std::uint32_t old_width, std::uint32_t old_height,
                         std::uint32_t width, std::uint32_t height) {
        return old_width && old_height && width && height &&
            (width != old_width || height != old_height);
    }

    void CancelKeyFrame() {
        std::lock_guard lock(mutex_);
        expected_size_.store(0, std::memory_order_release);
        ++resize_serial_;
    }

    // Serialized by Room. A settings-only supersession (e.g. priority)
    // retains the original dimensions only for this binding's pending send.
    bool TrackResize(bool eligible, bool carry, std::uint32_t old_width,
                     std::uint32_t old_height, std::uint32_t width, std::uint32_t height) {
        // A priority-only update preserves the running grace period. Leaving
        // the target invalidates it even if a later intent switches back.
        if (!width || !height || width != old_width || height != old_height) CancelKeyFrame();
        if (!carry) {
            original_width_ = old_width;
            original_height_ = old_height;
        }
        if (eligible && IsResize(original_width_, original_height_, width, height)) return true;
        original_width_ = original_height_ = 0;
        return false;
    }

    // A resumed PC can retain the binding and the subscription revision.
    // Invalidate both the statistics baseline and any unsatisfied resize.
    void ResetForRecovery() {
        std::lock_guard lock(mutex_);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        telemetry::camera_recovery.Record({Trace::Action::Paused, diagnostic_camera, Trace::Clock::now()});
#endif
        path_started_ = TimePoint::max();
        previous_ = latest_ = {};
        unserved_at_ = {};
        disproven_bps_ = 0;
        observed_bps_ = 0;
        estimate_changed_ = {};
        estimate_renewed_ = false;
        estimate_pair_.clear();
        timestamp_ = 0;
        received_ = 0;
        lost_ = 0;
        counters_ = {};
        stream_.clear();
        ssrc_.clear();
        pair_.clear();
        requested_ = phase_ = last_key_frame_ = {};
        attempts_ = 0;
        recovery_trial_ = false;
        recovery_retry_.reset();
        expected_size_.store(0, std::memory_order_release);
        ++resize_serial_;
    }

    void ResumeAfterRecovery(TimePoint now) {
        std::lock_guard lock(mutex_);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        if (path_started_ == TimePoint::max())
            telemetry::camera_recovery.Record({Trace::Action::Resumed, diagnostic_camera, now});
#endif
        if (path_started_ == TimePoint::max()) path_started_ = now;
    }

    TimePoint PathStarted() const {
        std::lock_guard lock(mutex_);
        return path_started_;
    }

    static std::int64_t FrameSince(std::int64_t ns, TimePoint start) {
        return ns > 0 && TimePoint(std::chrono::duration_cast<TimePoint::duration>(
            std::chrono::nanoseconds(ns))) >= start ? ns : 0;
    }

    bool IsDownshift(std::uint32_t width, std::uint32_t height) const {
        return width && height && (width <= 180 || height <= 180) &&
            width < original_width_ && height < original_height_;
    }

    std::chrono::milliseconds DownshiftDelay(TimePoint sent, std::int64_t decoded_ns) const {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        // A high-layer request may have just been issued. Preserve the first
        // downshift opportunity by scheduling it after the full cooldown.
        if (last_key_frame_ != TimePoint{} && sent + key_frame_wait < last_key_frame_ + 1s)
            return std::chrono::ceil<std::chrono::milliseconds>(last_key_frame_ + 1s - sent);
        if (!FrameSince(decoded_ns, path_started_) ||
            (last_key_frame_ != TimePoint{} && sent + stalled_key_frame_wait - last_key_frame_ < 1s))
            return key_frame_wait;
        if (!FrameSince(decoded_ns, sent - high_stall) ||
            (HighStallBudget(decoded_ns, path_started_) == fast_high_stall &&
             decoded_ns <= std::chrono::duration_cast<std::chrono::nanoseconds>(
                 (sent - fast_high_stall).time_since_epoch()).count())) return stalled_key_frame_wait;
        // Only a failed probe from stable low may use the earlier slot for a
        // shorter stall. The last decode across all layers must still be low,
        // with no successful high frame even if a trailing low frame followed.
        const auto cutoff = std::chrono::duration_cast<std::chrono::nanoseconds>(
            (sent - 800ms).time_since_epoch()).count();
        if (recovery_trial_ && sent - phase_ >= 800ms && sent - phase_ < 6s &&
            decoded_ns <= cutoff && decoded_ns == LowFrameTimeNs() &&
            FrameSince(decoded_ns, phase_ - 500ms) &&
            !FrameSince(high_frame_ns_.load(std::memory_order_acquire), phase_))
            return stalled_key_frame_wait;
        return key_frame_wait;
    }

    std::uint64_t ArmKeyFrame(std::uint32_t width = 0, std::uint32_t height = 0,
                              bool downshift = true, std::chrono::milliseconds first = key_frame_wait) {
        std::lock_guard lock(mutex_);
        last_claimed_delay_ = {};
        first_slot_ = FirstSlot::Normal;
        acknowledged_low_ns_ = 0;
        retry_downshift_ = downshift && width && height;
        first_delay_ = retry_downshift_ ? first : key_frame_wait;
        expected_size_.store(SizeKey(width, height), std::memory_order_release);
        return ++resize_serial_;
    }

    // Called by Room while serializing settings. One timer per real low-to-high
    // recovery, even if the same target is later reissued in this phase.
    bool ArmRecoveryRetry(std::uint64_t serial, TimePoint sent) {
        std::lock_guard lock(mutex_);
        const auto short_edge = static_cast<std::uint32_t>(expected_size_.load(std::memory_order_acquire));
        if (!recovery_trial_ || recovery_retry_ || serial != resize_serial_ || retry_downshift_ ||
            short_edge <= 180 || !original_width_ || !original_height_ ||
            std::min(original_width_, original_height_) > 180 || phase_ < path_started_ ||
            sent < phase_ || sent + recovery_key_frame_retry >= phase_ + handover_limit) return false;
        recovery_retry_ = RecoveryRetry{serial, {}, sent + recovery_key_frame_retry, {}};
        recovery_retry_->same_stream = !pair_.empty() && !ssrc_.empty();
        recovery_retry_->allow_late_pair = pair_.empty();
        unserved_at_ = {};
        return true;
    }

    // The SFU can already have a key in flight. Move only this wakeup,
    // never the original 300 ms claim slot or its expiry.
    TimePoint RecoveryFirstAt(std::uint64_t serial, TimePoint sent, TimePoint now) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        const auto due = sent + key_frame_wait;
        if (!recovery_retry_ || serial != resize_serial_ || recovery_retry_->serial != serial ||
            sent + recovery_key_frame_retry != recovery_retry_->due || !recovery_retry_->same_stream ||
            first_slot_ != FirstSlot::Normal || last_claimed_delay_ != 0ms ||
            now < due || now >= sent + recovery_first_wait || ReceivedHighSince(phase_) ||
            (last_key_frame_ != TimePoint{} && now - last_key_frame_ < 1s)) return due;
        first_slot_ = FirstSlot::Deferred;
        return sent + recovery_first_wait;
    }

    // A mixed report can reserve the remainder of the original retry
    // slot, never authorize a request. Only its complete successor can.
    std::optional<TimePoint> DeferRecoveryRetry(std::uint64_t serial, TimePoint now) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (!recovery_retry_ || serial != resize_serial_ || recovery_retry_->serial != serial ||
            last_claimed_delay_ != first_delay_ || now < recovery_retry_->due ||
            recovery_retry_->loss_retry_delay != 0ms ||
            recovery_retry_->deferred_until != TimePoint{} ||
            recovery_retry_->observing == TimePoint{} || recovery_retry_->observing != latest_.at ||
            ReceivedHighSince(phase_)) return {};
        const auto next = latest_.at + (latest_.at - latest_.start) + 75ms;
        if (next <= now || next >= recovery_retry_->due + key_frame_slot ||
            next >= phase_ + handover_limit) return {};
        recovery_retry_->deferred_until = next;
        return next;
    }

    // Only the original timer can trade its unused opportunity for the next
    // complete report. A decreasing loss counter is distinct from missing
    // statistics. This reservation neither authorizes a PLI nor extends the
    // policy's observation of the stalled low frame.
    std::optional<std::chrono::milliseconds> ReserveLossRecoveryRetry(
            std::uint64_t serial, TimePoint now, std::int64_t decoded_ns) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (!recovery_retry_ || serial != resize_serial_ || recovery_retry_->serial != serial ||
            !recovery_retry_->same_stream || !recovery_target_bps_ || phase_ < path_started_ ||
            last_claimed_delay_ != first_delay_ || recovery_retry_->loss_retry_delay != 0ms ||
            recovery_retry_->deferred_until != TimePoint{} || now < recovery_retry_->due ||
            now >= recovery_retry_->due + key_frame_slot || previous_.start >= phase_ ||
            latest_.start < phase_ || latest_.at > recovery_retry_->due ||
            !latest_.loss_decreased || lost_ < 0 ||
            !StalledRepair(latest_, now) || !previous_.sustained ||
            previous_.at - previous_.start < 750ms || previous_.at - previous_.start > 1250ms ||
            !FrameSince(decoded_ns, phase_) || decoded_ns != LowFrameTimeNs() ||
            FrameSince(decoded_ns, latest_.start) || ReceivedHighSince(phase_) ||
            std::chrono::nanoseconds(decoded_ns) > (now - high_stall).time_since_epoch()) return {};
        const auto sent = recovery_retry_->due - recovery_key_frame_retry;
        const auto next = latest_.at + (latest_.at - latest_.start) + 75ms;
        const auto delay = std::chrono::ceil<std::chrono::milliseconds>(next - sent);
        if (next <= now || sent + delay > phase_ + handover_limit - high_repair_gap) return {};
        recovery_retry_->loss_retry_delay = delay;
        recovery_retry_->loss_retry_sample = latest_.at;
        recovery_retry_->loss_retry_frame = decoded_ns;
        return delay;
    }

    // Once the high layer has arrived, the retry cannot help handover.
    // Reuse its single timer to observe a newly broken reference chain.
    // No persistent monitor: only the existing six-second recovery burst.
    struct HighRepair {
        TimePoint due;
        std::int64_t frame_ns;
    };
    std::optional<HighRepair> HighRepairAt(std::uint64_t serial, TimePoint now) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        auto repair = PendingHighRepair(serial, now);
        if (!repair || now < repair->due || recovery_retry_->high_wait_frame ||
            !recovery_retry_->same_stream || !latest_.regular_interval || now - last_key_frame_ < 1s ||
            std::chrono::nanoseconds(repair->frame_ns) <= latest_.at.time_since_epoch() ||
            latest_.payload_bps <= 0 || latest_.payload_bps >= 0.75 * recovery_target_bps_ ||
            !HighRepairWindow(now))
            return repair;
        // Only payload is short, and the high layer advanced since that
        // report. Wake the same timer once for its contiguous successor.
        // PendingHighRepair keeps the original frame-based claim deadline.
        const auto interval = latest_.at - latest_.start;
        const auto next = latest_.at + interval + 75ms;
        if (interval <= 1250ms && now < next && next < phase_ + 6s &&
            next < repair->due + (fast_high_stall - high_repair_gap)) {
            recovery_retry_->high_wait_frame = repair->frame_ns;
            recovery_retry_->high_wait_sample = latest_.at;
            repair->due = next;
        }
        return repair;
    }

    // A late signaling task can leave the 1600 ms retry inside the actual
    // first request's cooldown. Preserve its slot, frame and report identity.
    TimePoint AfterFirstCooldown(std::uint64_t serial, TimePoint now, TimePoint planned,
                                 std::int64_t repair_frame_ns = 0) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        const auto ready = last_key_frame_ + 1s;
        if (!recovery_retry_ || serial != resize_serial_ || recovery_retry_->serial != serial ||
            last_claimed_delay_ != first_delay_ || now < recovery_retry_->due ||
            ready <= planned || ready <= now) return planned;
        // A late first claim needs the same cooldown even without first-slot
        // deferral. Only this wakeup can use a pair established after arming.
        if (!recovery_retry_->same_stream &&
            (!recovery_retry_->allow_late_pair || pair_.empty() || ssrc_.empty() ||
             latest_.start < recovery_retry_->due - recovery_key_frame_retry ||
             !latest_.sustained || latest_.at - latest_.start < 750ms)) return planned;
        if (repair_frame_ns) {
            const auto repair = PendingHighRepair(serial, now);
            if (!repair || repair->frame_ns != repair_frame_ns || now < repair->due ||
                ready >= repair->due + (fast_high_stall - high_repair_gap) || ready >= phase_ + 6s ||
                !HighRepairWindow(now) || latest_.payload_bps < 0.75 * recovery_target_bps_) return planned;
        } else {
            if (ready >= phase_ + handover_limit || ready >= recovery_retry_->due + key_frame_slot ||
                ReceivedHighSince(phase_)) return planned;
            // A mixed or reset report already reserved its own successor.
            if (recovery_retry_->deferred_until != TimePoint{}) return ready;
            if (recovery_retry_->loss_retry_delay != 0ms)
                return ready <= phase_ + handover_limit - high_repair_gap ? ready : planned;
            if (recovery_retry_->sample == TimePoint{} || recovery_retry_->sample != latest_.at ||
                !StalledLow(now, LowFrameTimeNs())) return planned;
        }
        if (ready - latest_.at >= 1500ms) return planned;
        recovery_retry_->cooldown_sample = latest_.at;
        return ready;
    }

    // At the ordinary retry timer the first claim may have run later than
    // planned. Keep this same slot and its original expiry across cooldown.
    std::optional<TimePoint> DownshiftRetryAt(std::uint64_t serial, TimePoint sent) const {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (serial != resize_serial_ || sent < path_started_ || !retry_downshift_ ||
            last_claimed_delay_ >= stalled_key_frame_retry) return {};
        const auto due = sent + key_frame_retry;
        if (last_claimed_delay_ != first_delay_) return due;
        const auto ready = std::max(due, last_key_frame_ + 1s);
        if (ready >= due + key_frame_slot) return {};
        return ready;
    }

    // Residual frames from the old layer must not acknowledge either switch.
    void Decoded(std::uint32_t width, std::uint32_t height, std::int64_t frame_ns,
                 std::int64_t previous_ns = 0) {
        if (width <= 180 || height <= 180) {
            high_run_ns_.store(0, std::memory_order_release);
            low_frame_ns_.store(frame_ns, std::memory_order_release);
        } else {
            if (previous_ns <= 0 || previous_ns != high_frame_ns_.load(std::memory_order_acquire) ||
                frame_ns <= previous_ns ||
                std::chrono::nanoseconds(frame_ns - previous_ns) > std::chrono::milliseconds(180) ||
                !high_run_ns_.load(std::memory_order_acquire))
                high_run_ns_.store(frame_ns, std::memory_order_release);
            high_frame_ns_.store(frame_ns, std::memory_order_release);
        }
        if (width > 180 && height > 180 && previous_ns > 0 && frame_ns > previous_ns) {
            const auto interval = std::chrono::nanoseconds(frame_ns - previous_ns);
            if (interval <= std::chrono::milliseconds(125))
                fast_frame_ns_.store(frame_ns, std::memory_order_release);
            else if (interval >= std::chrono::milliseconds(350) &&
                     fast_frame_ns_.load(std::memory_order_acquire) == previous_ns)
                gap_ns_.store(frame_ns, std::memory_order_release);
        }
        const auto expected = expected_size_.load(std::memory_order_acquire);
        if (expected && expected == SizeKey(width, height))
            matched_ns_.store(frame_ns, std::memory_order_release);
    }

    bool ReceivedHighSince(TimePoint entered) const {
        return FrameSince(high_frame_ns_.load(std::memory_order_acquire), entered) != 0;
    }

    // The decode clock is published just before the layer. A low frame
    // from the start boundary may have triggered the upgrade itself.
    bool HighOnlySince(TimePoint start, std::int64_t decoded_ns) const {
        if (!FrameSince(decoded_ns, start) ||
            high_frame_ns_.load(std::memory_order_acquire) != decoded_ns) return false;
        const auto low = low_frame_ns_.load(std::memory_order_acquire);
        return low <= 0 || std::chrono::nanoseconds(low) <= start.time_since_epoch();
    }

    std::int64_t LowFrameTimeNs() const {
        return low_frame_ns_.load(std::memory_order_acquire);
    }

    // Shorten an established camera's watchdog only after a full second of
    // closely spaced high frames. Slow cameras and handovers retain 1.1 s.
    std::chrono::milliseconds HighStallBudget(std::int64_t decoded_ns, TimePoint entered) const {
        using namespace std::chrono_literals;
        if (decoded_ns <= 0 || decoded_ns != high_frame_ns_.load(std::memory_order_acquire) ||
            decoded_ns != fast_frame_ns_.load(std::memory_order_acquire)) return high_stall;
        const auto run = high_run_ns_.load(std::memory_order_acquire);
        const auto arrival = TimePoint(std::chrono::duration_cast<TimePoint::duration>(
            std::chrono::nanoseconds(decoded_ns)));
        return run > 0 && decoded_ns >= run && std::chrono::nanoseconds(decoded_ns - run) >= 1s &&
            arrival >= entered && arrival - entered >= 1s ? fast_high_stall : high_stall;
    }

    bool RecentGap(TimePoint entered, TimePoint now, std::int64_t decoded_ns) const {
        using namespace std::chrono_literals;
        return FrameSince(gap_ns_.load(std::memory_order_acquire), std::max(entered, now - 1500ms)) ||
            (decoded_ns > 0 && decoded_ns == fast_frame_ns_.load(std::memory_order_acquire) &&
             FrameSince(decoded_ns, entered) && !FrameSince(decoded_ns, now - 350ms));
    }

    // Called on the signaling thread after validating the subscription.
    bool ClaimKeyFrame(std::uint64_t serial, TimePoint sent, TimePoint now,
                       std::int64_t last_frame_ns, std::chrono::milliseconds delay = key_frame_wait,
                       std::int64_t repair_frame_ns = 0) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        telemetry::camera_recovery.Record({Trace::Action::Claim, diagnostic_camera, now, serial, delay.count()});
#endif
        // A busy signaling thread can miss a whole slot. A later slot still
        // stands on its own, but cannot repeat or revive an earlier claim.
        if (serial != resize_serial_ || sent < path_started_ || delay <= last_claimed_delay_) return false;
        const bool probing = recovery_retry_ && recovery_retry_->serial == serial;
        if (probing && recovery_retry_->cooldown_sample != TimePoint{} &&
            (recovery_retry_->cooldown_sample != latest_.at ||
             sent + recovery_key_frame_retry != recovery_retry_->due)) return false;
        if (first_slot_ != FirstSlot::Normal &&
            (!probing || !recovery_retry_->same_stream || sent + recovery_key_frame_retry != recovery_retry_->due ||
             (delay == first_delay_ && (first_slot_ == FirstSlot::Satisfied || now < sent + recovery_first_wait))))
            return false;
        const bool loss_retry = probing && recovery_retry_->loss_retry_delay != 0ms;
        if (loss_retry && (repair_frame_ns || delay != recovery_retry_->loss_retry_delay ||
            sent + recovery_key_frame_retry != recovery_retry_->due)) return false;
        if (repair_frame_ns) {
            const auto repair = PendingHighRepair(serial, now);
            if (!repair || repair->frame_ns != repair_frame_ns || repair_frame_ns != last_frame_ns ||
                now < repair->due || now - repair->due >= fast_high_stall - high_repair_gap ||
                now - last_key_frame_ < 1s || !HighRepairWindow(now) ||
                latest_.payload_bps < 0.75 * recovery_target_bps_) return false;
            // Consume the only retry without cancelling a drain that the
            // same, already delivered high frame would otherwise receive.
            last_key_frame_ = now;
            last_claimed_delay_ = std::max(delay, recovery_key_frame_retry);
            recovery_retry_->repaired_high_ns = repair_frame_ns;
            return true;
        }
        const bool downshift = retry_downshift_;
        const bool recovery_retry = probing && (delay == recovery_key_frame_retry || loss_retry);
        const bool rescue = delay == key_frame_rescue || delay == stalled_key_frame_rescue;
        if (!recovery_retry && delay != first_delay_ && (!downshift || (delay != stalled_key_frame_retry &&
            delay != key_frame_retry && !rescue))) return false;
        // The early and ordinary retries share one claim. A busy signaling
        // thread or a cooldown miss keeps the ordinary opportunity intact.
        if (delay == key_frame_retry && last_claimed_delay_ == stalled_key_frame_retry) return false;
        const auto due = sent + delay;
        if (now < due || now >= due + key_frame_slot ||
            (last_key_frame_ != TimePoint{} && now - last_key_frame_ < 1s)) return false;
        last_frame_ns = FrameSince(last_frame_ns, path_started_);
        if (recovery_retry) {
            // The timer and policy may run in either order. The policy must
            // independently have admitted this exact gap for observation.
            if (loss_retry && (!recovery_retry_->same_stream || last_claimed_delay_ != first_delay_ ||
                now > phase_ + handover_limit - high_repair_gap ||
                last_frame_ns != recovery_retry_->loss_retry_frame ||
                recovery_retry_->draining_frame != last_frame_ns ||
                recovery_retry_->draining_sample != latest_.start ||
                recovery_retry_->loss_retry_sample != latest_.start || !previous_.loss_decreased ||
                latest_.at > recovery_retry_->draining_until ||
                !StalledRepair(latest_, now) || latest_.loss < 0 || latest_.loss >= 0.05 ||
                latest_.payload_bps < 0.75 * recovery_target_bps_)) return false;
            // The grace decision belongs to one specific report. A new
            // sample must earn its own authorization, even on the same PC.
            const bool deferred = recovery_retry_->deferred_until != TimePoint{} &&
                now >= recovery_retry_->deferred_until && recovery_retry_->observing == latest_.start &&
                latest_.start >= phase_ && latest_.at - latest_.start >= 750ms &&
                latest_.sustained && latest_.frames_stalled && latest_.loss >= 0 && latest_.loss < 0.05 &&
                latest_.retransmit_ratio >= 0 && latest_.retransmit_ratio < 0.10 &&
                latest_.nacks_per_second > 0 && latest_.payload_bps > 0 &&
                FrameSince(last_frame_ns, phase_) && !FrameSince(last_frame_ns, latest_.start);
            if ((!deferred && !loss_retry &&
                    (recovery_retry_->sample == TimePoint{} || recovery_retry_->sample != latest_.at)) ||
                !StalledLow(now, last_frame_ns)) return false;
            if (deferred || loss_retry) recovery_retry_->sample = latest_.at;
        }
        const auto arrived = expected_size_.load(std::memory_order_acquire)
            ? matched_ns_.load(std::memory_order_acquire) : last_frame_ns;
        // The final downshift request needs a previously decoding camera
        // and a sustained gap on every layer, not just a size mismatch.
        const bool stalled = last_frame_ns > 0 && last_frame_ns <=
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                (now - 1500ms).time_since_epoch()).count();
        if (delay == stalled_key_frame_retry && !stalled) return false;
        // Keep the retry-to-rescue spacing for cameras that already used
        // the early retry and have decoded nothing since the downshift.
        // Any progress leaves the ordinary timer in charge.
        if (delay == stalled_key_frame_rescue && (last_claimed_delay_ != stalled_key_frame_retry ||
            !stalled || FrameSince(last_frame_ns, sent))) return false;
        const bool matched = arrived > std::chrono::duration_cast<std::chrono::nanoseconds>(
            sent.time_since_epoch()).count();
        if (matched && first_slot_ == FirstSlot::Deferred && delay == first_delay_) {
            // No PLI was sent. Preserve the high-frame repair lease without
            // starting a sender cooldown or authorizing a low-frame retry.
            first_slot_ = FirstSlot::Satisfied;
            expected_size_.store(0, std::memory_order_release);
            return false;
        }
        if (downshift && !rescue && matched) {
            // Keep only the existing final slot. A resumed stream can lose
            // a new reference even after the switch has been acknowledged.
            if (!acknowledged_low_ns_) acknowledged_low_ns_ = arrived;
            return false;
        }
        const bool restalled = delay == key_frame_rescue && downshift && stalled &&
            acknowledged_low_ns_ && arrived > acknowledged_low_ns_ &&
            arrived == last_frame_ns && arrived == LowFrameTimeNs() &&
            high_frame_ns_.load(std::memory_order_acquire) <= arrived &&
            !SpeechImpaired(latest_, now, latest_.microphone.lock());
        if ((rescue && !stalled) || (!recovery_retry && matched && !restalled)) {
            if (expected_size_.load(std::memory_order_acquire)) {
                expected_size_.store(0, std::memory_order_release);
                ++resize_serial_;
            }
            return false;
        }
        last_key_frame_ = now;
        last_claimed_delay_ = delay;
        if (!downshift || rescue) {
            expected_size_.store(0, std::memory_order_release);
            if (!probing || recovery_retry) ++resize_serial_;
            // A successful retry consumes its claim, not the handover wait.
            // A subsequent resize or cancellation invalidates both.
            if (recovery_retry) recovery_retry_->wait_serial = resize_serial_;
        }
        return true;
    }

    // Only short windows around a switch or a decode gap request extra samples.
    // The regular stats stream, when present, takes precedence.
    void RequestSample(TimePoint phase, TimePoint now, bool recovery_trial = false,
                       std::uint32_t target_bps = 0) {
        std::lock_guard lock(mutex_);
        if (phase < path_started_ || phase < phase_ || phase > now) return;
        if (phase != phase_) {
            phase_ = phase;
            attempts_ = 0;
            recovery_trial_ = recovery_trial;
            recovery_target_bps_ = recovery_trial ? target_bps : 0;
            recovery_retry_.reset();
            requested_ = {};
        }
        if (attempts_ < 3 && (latest_.at == TimePoint{} || now - latest_.at >= SampleSpacing()))
            requested_ = now;
    }

    bool ConsumeRequest(TimePoint now) {
        std::lock_guard lock(mutex_);
        const auto requested = std::exchange(requested_, TimePoint{});
        if (requested == TimePoint{} || now < requested ||
            now - requested >= std::chrono::seconds(1) ||
            (latest_.at != TimePoint{} && now - latest_.at < SampleSpacing())) return false;
        ++attempts_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        if (telemetry::camera_recovery.Active()) {
            Trace::Event event{Trace::Action::Sample, diagnostic_camera, now};
            event.phase = phase_;
            FillTrace(event);
            telemetry::camera_recovery.Record(event);
        }
#endif
        return true;
    }

    // Subscriber PC only. Never turn received throughput into a link estimate.
    void Record(const CameraStatsView& report, const std::string& track, TimePoint at,
                std::string_view microphone = {}, MediaBindingTicket audio_binding = {},
                std::weak_ptr<Track> audio_track = {}, bool audible = false) {
        using namespace std::chrono_literals;
        if (track.empty() || report.timestamp_ms <= 0) return;
        const auto* stream = report.Find(track);
        if (!stream || stream->kind != "video" || stream->id.empty() ||
            !stream->packets_received_available) return;
        const auto* selected = report.selected;
        const auto estimate = selected && selected->available_incoming_bitrate_available &&
            std::isfinite(selected->available_incoming_bitrate) &&
            selected->available_incoming_bitrate > 0 ? selected->available_incoming_bitrate : 0.0;
        const std::string pair_id = selected ? selected->id : std::string{};
        std::lock_guard lock(mutex_);
        if (at < path_started_ || at <= latest_.at || report.timestamp_ms <= timestamp_) return;
        if (!pair_id.empty() && pair_id != estimate_pair_) {
            estimate_pair_ = pair_id;
            disproven_bps_ = 0;
            observed_bps_ = 0;
            estimate_renewed_ = false;
        }
        // ICE can keep reporting the last receive-side estimate while
        // transport feedback takes over. Re-reading it does not refresh it.
        if (!pair_id.empty() && estimate > 0 && estimate != observed_bps_) {
            estimate_renewed_ = observed_bps_ > 0;
            observed_bps_ = estimate;
            estimate_changed_ = at;
            disproven_bps_ = 0;
        }
        const bool continuing = stream->ssrc == ssrc_ && stream->id == stream_ &&
            stream->packets_received >= received_;
        if (pair_id.empty() || pair_id != pair_ || !continuing) {
            unserved_at_ = {};
            if (recovery_retry_) {
                recovery_retry_->same_stream = false;
                // Learning a missing pair is allowed. Losing a known pair
                // or replacing a previously observed stream is permanent.
                if (!pair_.empty() || (!stream_.empty() && !continuing))
                    recovery_retry_->allow_late_pair = false;
            }
        }
        Window window{latest_.at, at};
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        window.loss_reported = stream->packets_lost_available;
#endif
        Counters counters;
        const auto* audio = report.Find(microphone);
        if (audio && audio->kind == "audio" && !audio->id.empty() && !audio->ssrc.empty() &&
            !audio_binding.expired() && audio->total_samples_received_available &&
            audio->concealed_samples_available && audio->silent_concealed_samples_available) {
            counters.audio = {audio_binding, audio->id, audio->ssrc, audio->total_samples_received,
                audio->concealed_samples, audio->silent_concealed_samples};
        }
        if (stream->bytes_received_available) counters.bytes = stream->bytes_received;
        if (stream->frames_decoded_available) counters.decoded = stream->frames_decoded;
        if (stream->frames_received_available) counters.received = stream->frames_received;
        counters.key_frames = stream->key_frames_decoded;
        if (stream->retransmitted_bytes_received_available)
            counters.retransmitted = stream->retransmitted_bytes_received;
        if (stream->nack_count_available) counters.nacks = stream->nack_count;
        if (stream->jitter_buffer_delay_available && stream->jitter_buffer_emitted_count_available &&
            std::isfinite(stream->jitter_buffer_delay) && stream->jitter_buffer_delay >= 0) {
            counters.delay = stream->jitter_buffer_delay;
            counters.emitted = stream->jitter_buffer_emitted_count;
        }
        if (continuing && pair_ == pair_id && at - latest_.at <= 2500ms) {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
            window.loss_baseline = lost_ >= 0;
#endif
            window.loss_decreased = stream->packets_lost_available && lost_ >= 0 &&
                stream->packets_lost < lost_;
            // A new binding's first report is only a baseline. Capture an
            // advancing high clock strictly within a continuous stream.
            const auto high_ns = high_frame_ns_.load(std::memory_order_acquire);
            if (!pair_id.empty() && !stream->ssrc.empty() && high_ns > 0 &&
                std::chrono::nanoseconds(high_ns) > latest_.at.time_since_epoch() &&
                std::chrono::nanoseconds(high_ns) <= at.time_since_epoch())
                window.high_ns = high_ns;
            const bool valid_loss = stream->packets_lost_available && lost_ >= 0 &&
                stream->packets_lost >= lost_;
            const auto lost = valid_loss ? static_cast<double>(stream->packets_lost - lost_) : 0.0;
            const auto total = static_cast<double>(stream->packets_received - received_) + lost;
            const auto elapsed_ms = report.timestamp_ms - timestamp_;
            const bool clean_low_rate_frames = elapsed_ms >= 750 && valid_loss && lost == 0.0 &&
                counters.decoded && counters_.decoded && *counters.decoded >= *counters_.decoded + 8 &&
                total >= 8;
            if (total >= 20 || clean_low_rate_frames) {
                if (valid_loss) window.loss = lost / total;
                if (!pair_id.empty() && estimate != disproven_bps_ && at - estimate_changed_ < 5s)
                    window.incoming_bps = estimate;
                window.sustained = elapsed_ms >= 750;
                window.regular_interval = window.sustained && elapsed_ms <= 1250;
                window.key_frame = counters.key_frames && counters_.key_frames &&
                    *counters.key_frames > *counters_.key_frames;
                // Explicitly flat frame counters with continuing payload and
                // new NACKs can identify a stalled reference chain. Missing
                // counters, resets and a new transport are not that signal.
                window.frames_stalled = !pair_id.empty() && !stream->ssrc.empty() &&
                    counters.received && counters.received == counters_.received &&
                    counters.decoded && counters.decoded == counters_.decoded &&
                    counters.key_frames && counters.key_frames == counters_.key_frames;
                if (window.sustained && elapsed_ms <= 2500 && at - latest_.at >= 750ms &&
                    !stream->ssrc.empty() && stream->packets_received > received_) {
                    window.concealment = counters.audio.NonSilentRatio(counters_.audio);
                    if (window.concealment >= 0) {
                        window.microphone = audio_binding;
                        window.audio_track = audio_track;
                        window.audible = audible;
                    }
                }
                const auto seconds = double(elapsed_ms) / 1000.0;
                if (counters.decoded && counters_.decoded && *counters.decoded > *counters_.decoded &&
                    seconds >= 0.5 && seconds <= 2.5) {
                    const auto frames = *counters.decoded - *counters_.decoded;
                    window.decoding = frames >= 2;
                    window.decoded_fps = frames / seconds;
                }
                if (counters.nacks && counters_.nacks && *counters.nacks >= *counters_.nacks)
                    window.nacks_per_second = (*counters.nacks - *counters_.nacks) / seconds;
                if (counters.emitted > counters_.emitted && counters.delay && counters_.delay &&
                    *counters.delay >= *counters_.delay)
                    window.buffer_seconds = (*counters.delay - *counters_.delay) /
                        static_cast<double>(counters.emitted - counters_.emitted);
                if (counters.bytes && counters_.bytes && *counters.bytes > *counters_.bytes &&
                    counters.retransmitted && counters_.retransmitted &&
                    *counters.retransmitted >= *counters_.retransmitted) {
                    const auto bytes = *counters.bytes - *counters_.bytes;
                    const auto repeated = *counters.retransmitted - *counters_.retransmitted;
                    if (repeated <= bytes) {
                        window.retransmit_ratio = double(repeated) / double(bytes);
                        window.payload_bps = double(bytes - repeated) * 8.0 / seconds;
                        // Useful payload can disprove a stale, low candidate
                        // estimate, but cannot establish unused capacity.
                        if (estimate > 0 && window.payload_bps > estimate * 1.2) {
                            window.incoming_bps = 0;
                            // Two sustained contradictions quarantine this value
                            // on this path. A quieter layer cannot validate it.
                            if (seconds >= 0.5 && seconds <= 2.5) {
                                window.contradicted_bps = estimate;
                                if (latest_.contradicted_bps == estimate &&
                                    at - latest_.start >= 1500ms) disproven_bps_ = estimate;
                            }
                        }
                    }
                }
            }
        }
        timestamp_ = report.timestamp_ms;
        stream_ = stream->id;
        ssrc_ = stream->ssrc;
        pair_ = pair_id;
        received_ = stream->packets_received;
        lost_ = stream->packets_lost_available ? stream->packets_lost : -1;
        counters_ = std::move(counters);
        previous_ = latest_;
        latest_ = window;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        if (telemetry::camera_recovery.Active() && recovery_trial_ && at >= phase_ && at - phase_ < 6s) {
            Trace::Event event{Trace::Action::Report, diagnostic_camera, Trace::Clock::now()};
            event.phase = phase_;
            FillTrace(event);
            telemetry::camera_recovery.Record(event);
        }
#endif
    }

    // An upgrade can drain the old layer before the first higher frame.
    // Only recovery from a real downshift gets this bounded handover.
    std::optional<TimePoint> RecoveryHandover(TimePoint entered, TimePoint now,
                                              const MediaBindingTicket& microphone) {
        using namespace std::chrono_literals;
        if (now - entered < high_stall || now - entered >= handover_limit) return {};
        std::lock_guard lock(mutex_);
        if (!recovery_trial_ || phase_ != entered || entered < path_started_ ||
            latest_.at < entered || latest_.at > now) return {};
        const auto high = FrameSince(high_frame_ns_.load(std::memory_order_acquire), entered);
        const auto low_since_switch = FrameSince(LowFrameTimeNs(), entered);
        // During repair, a clean window can straddle the last low frame.
        // Separate a full 750 ms of silence at its tail from a fully stalled
        // reference window: the former only permits observation, never a PLI.
        const bool low_tail = !high && !latest_.key_frame &&
            FrameSince(low_since_switch, latest_.start) &&
            std::chrono::nanoseconds(low_since_switch) <= (latest_.at - 750ms).time_since_epoch();
        const bool clean_repair = latest_.start >= entered && latest_.loss >= 0 &&
            latest_.loss < 0.05 && latest_.retransmit_ratio >= 0 && latest_.retransmit_ratio < 0.10;
        // If the high layer advanced across adjacent reports, an interval
        // without a *new* key can still end on a broken reference chain.
        // Only the observed frame may use the existing, non-renewable drain.
        // One decoded delta after an observed key interval is progress
        // too, but only for this drain, never for a PLI or a healthy window.
        const bool last_delta = latest_.decoded_fps > 0 && previous_.key_frame && previous_.decoding &&
            std::chrono::nanoseconds(high) <= (latest_.at - 750ms).time_since_epoch();
        const bool high_advanced = clean_repair && (latest_.decoding || last_delta) &&
            FrameSince(previous_.high_ns, entered) && previous_.high_ns < high &&
            latest_.high_ns == high && FrameSince(high, latest_.start) &&
            !FrameSince(low_since_switch, latest_.start);
        const bool high_tail = high && high >= low_since_switch && (latest_.key_frame || high_advanced);
        // A key in the first report can still belong to the old layer.
        // With active repair, observe that one gap for the usual short
        // drain only. A mixed report cannot authorize another key request.
        const bool mixed_key_tail = !high && low_since_switch && !ssrc_.empty() && !pair_.empty() &&
            latest_.start < entered && latest_.at - entered >= 750ms && latest_.key_frame && latest_.decoding &&
            !FrameSince(low_since_switch, latest_.at) && latest_.loss >= 0 && latest_.loss < 0.05 &&
            latest_.retransmit_ratio >= 0.10;
        const bool drain = latest_.loss < 0 || mixed_key_tail || (clean_repair && (low_tail || high_tail));
        if (drain &&
            recovery_retry_ && recovery_retry_->serial == resize_serial_ &&
            (last_claimed_delay_ == first_delay_ || (high && (SatisfiedHigh() ||
                recovery_retry_->repaired_high_ns == high))) &&
            latest_.sustained && latest_.at - latest_.start >= 750ms && now - latest_.at < 1500ms &&
            latest_.payload_bps > 0 && latest_.nacks_per_second > 0 &&
            latest_.retransmit_ratio >= 0 && latest_.retransmit_ratio < 0.20 &&
            !SpeechImpaired(latest_, now, microphone.lock())) {
            const auto last = std::max(high, low_since_switch);
            const auto arrival = TimePoint(std::chrono::duration_cast<TimePoint::duration>(
                std::chrono::nanoseconds(last)));
            if (last && now >= arrival + high_stall &&
                ((!high && low_since_switch && latest_.start >= entered) ||
                 high_tail || mixed_key_tail) &&
                (!recovery_retry_->draining_frame || recovery_retry_->draining_frame == last)) {
                // A late first check must not leave evidence of a drain
                // the policy never admitted, even if the timer ran first.
                auto until = arrival + high_stall + 350ms;
                if (!recovery_retry_->draining_frame && now < until) {
                    // A full interval with flat frame counters can still
                    // contain fragments waiting on the first high key.
                    // Only an established cadence justifies waiting for
                    // the next report. Freeze that deadline on first use.
                    const auto interval = latest_.at - latest_.start;
                    const auto prior = previous_.at - previous_.start;
                    if (!high && arrival < latest_.start && latest_.frames_stalled &&
                        previous_.sustained && prior >= 750ms && prior <= 1250ms &&
                        interval <= 1250ms)
                        until = std::max(until, latest_.at + interval + 75ms);
                    recovery_retry_->draining_frame = last;
                    recovery_retry_->draining_sample = latest_.at;
                    recovery_retry_->draining_until = std::min(entered + handover_limit, until);
                }
                if (now < recovery_retry_->draining_until) return recovery_retry_->draining_until;
            }
        }
        if (high) {
            // An acquired key can be followed by a gap in its reference
            // chain. Only a fresh, contiguous repair report on exactly that
            // gap may finish the original handover. No additional request.
            if (recovery_retry_ && recovery_retry_->serial == resize_serial_ &&
                recovery_retry_->draining_frame == high && high >= low_since_switch &&
                recovery_retry_->draining_sample == latest_.start &&
                latest_.at <= recovery_retry_->draining_until &&
                previous_.key_frame && previous_.loss >= 0 && previous_.loss < 0.05 &&
                latest_.sustained && latest_.at - latest_.start >= 750ms &&
                now - latest_.at < 1500ms && clean_repair && latest_.payload_bps > 0 &&
                latest_.nacks_per_second > 0 &&
                std::chrono::nanoseconds(high) <= (latest_.at - 750ms).time_since_epoch() &&
                !SpeechImpaired(latest_, now, microphone.lock()))
                return entered + handover_limit;
            return {};
        }
        if (latest_.start < entered) {
            // Give the asynchronous follow-up a chance to arrive, without
            // treating a missing measurement as evidence of recovery.
            if (now - entered < 1450ms && now - latest_.at >= 1s) return entered + 1450ms;
            // A periodic snapshot can straddle the switch. The first full
            // observation can be later than the retry. In that case wait for
            // the observation only, without authorizing another key frame.
            const auto interval = latest_.at - latest_.start;
            const auto next = latest_.at + interval + 75ms;
            if (recovery_retry_ && recovery_retry_->serial == resize_serial_ &&
                latest_.sustained && interval >= 750ms && interval <= 1500ms &&
                latest_.loss >= 0 && latest_.loss < 0.10 && latest_.retransmit_ratio >= 0 &&
                latest_.retransmit_ratio < 0.10 && !SpeechImpaired(latest_, now, microphone.lock()) &&
                now < next) {
                if (next < recovery_retry_->due) return next;
                const auto low = LowFrameTimeNs();
                // The key counter covers both layers. A late low key is
                // not a high-layer acknowledgement. With clean repair and
                // a stalled low frame, keep only the same observation slot.
                const bool low_key_gap = latest_.loss < 0.05 &&
                    std::chrono::nanoseconds(low) <= (now - high_stall).time_since_epoch();
                if (last_claimed_delay_ == first_delay_ && (!latest_.key_frame || low_key_gap) &&
                    latest_.payload_bps > 0 && latest_.nacks_per_second > 0 &&
                    FrameSince(low, entered) && !FrameSince(low, latest_.at) &&
                    next < recovery_retry_->due + key_frame_slot && next < entered + handover_limit) {
                    recovery_retry_->observing = latest_.at;
                    return next;
                }
            }
            return {};
        }
        const bool can_retry = recovery_retry_ && recovery_retry_->serial == resize_serial_ &&
            last_claimed_delay_ == first_delay_ && now < recovery_retry_->due;
        // Reconciliation can run between the timer and the signaling
        // thread's claim. Keep the *same* authorized report for that slot.
        const bool waiting = recovery_retry_ && recovery_retry_->sample == latest_.at &&
            (recovery_retry_->wait_serial == resize_serial_ ||
             (recovery_retry_->serial == resize_serial_ && now < recovery_retry_->due + key_frame_slot));
        const auto low = LowFrameTimeNs();
        const bool stalled_reference = latest_.frames_stalled && latest_.payload_bps > 0 &&
            latest_.nacks_per_second > 0 && FrameSince(low, entered - 500ms) && !FrameSince(low, latest_.start);
        // A switch can reset the loss counter. If the immediately following
        // report restores that counter and still shows active repair on the
        // same gap, drain to the existing phase limit. Never authorize a
        // retry from this observation; only the timer can reserve one.
        if (stalled_reference && recovery_retry_ && recovery_retry_->serial == resize_serial_ &&
            recovery_retry_->draining_frame == low && recovery_retry_->draining_sample == latest_.start &&
            previous_.frames_stalled && previous_.loss < 0 && previous_.start >= entered &&
            latest_.sustained && latest_.at - latest_.start >= 750ms && now - latest_.at < 1500ms &&
            clean_repair && !SpeechImpaired(latest_, now, microphone.lock()))
            return entered + handover_limit;
        // A periodic report can finish after the signaling timer. It
        // can still prove continued repair on the same stalled reference.
        // Finish the existing handover without granting a late PLI.
        const bool observing = stalled_reference && recovery_retry_ &&
            recovery_retry_->serial == resize_serial_ &&
            recovery_retry_->observing != TimePoint{} && recovery_retry_->observing == latest_.start &&
            now >= recovery_retry_->due && last_claimed_delay_ == first_delay_ && clean_repair;
        const bool needs_reference = observing || ((can_retry || waiting) && stalled_reference);
        if (latest_.sustained && latest_.at - latest_.start >= 750ms &&
            now - latest_.at < 1500ms && (latest_.key_frame || needs_reference) && latest_.loss >= 0 &&
            latest_.loss < 0.10 && latest_.retransmit_ratio >= 0 &&
            latest_.retransmit_ratio < 0.10 && !SpeechImpaired(latest_, now, microphone.lock())) {
            if (!observing && recovery_retry_ && recovery_retry_->serial == resize_serial_)
                recovery_retry_->sample = latest_.at;
            return entered + handover_limit;
        }
        return {};
    }

    // With continuous reports already arriving, align the next high-layer
    // check with the expected delivery. Never poll for a missing sample.
    TimePoint NextAudioCheck(TimePoint now) const {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        const auto interval = latest_.at - latest_.start;
        if (latest_.concealment < 0 || interval < 750ms || interval > 1500ms ||
            latest_.at > now) return TimePoint::max();
        const auto next = latest_.at + interval + 75ms;
        return next <= now ? TimePoint::max() : std::max(next, now + 250ms);
    }

    static bool ConsumesAudio(const Track& track, bool audible) {
        return track.kind() == TrackKind::Audio && track.source() == TrackSource::Microphone &&
            !track.muted() && ((audible && !track.playout_muted()) || track.hasAudioSinks());
    }

    void SilencePlayout() {
        std::lock_guard lock(mutex_);
        previous_.audible = latest_.audible = false;
    }

    // Reconsider a request that expired while the same low layer kept
    // decoding. A stall, a startup attempt or a pressure-driven fallback
    // must not create this opportunity.
    void NoteUnservedTrial(TimePoint entered, TimePoint now, std::int64_t decoded_ns) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        const auto low = LowFrameTimeNs();
        if (!recovery_trial_ || !recovery_retry_ || !recovery_retry_->same_stream ||
            recovery_retry_->serial != resize_serial_ || phase_ != entered || now - entered < handover_limit ||
            latest_.at < recovery_retry_->due - recovery_key_frame_retry ||
            latest_.at > now || now - latest_.at >= 2500ms ||
            pair_.empty() || ssrc_.empty() || ReceivedHighSince(entered) ||
            decoded_ns <= 0 || decoded_ns > low || !FrameSince(low, now - 500ms)) return;
        unserved_at_ = now;
    }

    // This is permission to retry once, not a capacity estimate. Require
    // both full reports to show uninterrupted delivery, even with a flat
    // ICE estimate. Never reuse the permission across a stream change.
    bool CanRecheckUnserved(TimePoint entered, TimePoint now, std::uint32_t target_bps,
                            const MediaBindingTicket& microphone, bool* needs_final_sample = nullptr) const {
        using namespace std::chrono_literals;
        if (needs_final_sample) *needs_final_sample = false;
        std::lock_guard lock(mutex_);
        // A quarantined estimate can no longer veto this one recheck.
        // Payload alone still grants no recovery budget.
        if (!target_bps || (observed_bps_ > 0 && observed_bps_ != disproven_bps_ &&
                estimate_changed_ >= entered && now - estimate_changed_ < 5s && observed_bps_ < target_bps) ||
            unserved_at_ == TimePoint{} || unserved_at_ != entered || now - entered < 6s ||
            now - entered >= 12s || latest_.at > now ||
            now - latest_.at >= 2500ms || ReceivedHighSince(entered)) return false;
        const auto mic = microphone.lock();
        const auto clean = [&](const Window& w) {
            return w.sustained && w.at - w.start >= 750ms && w.loss == 0 &&
                w.retransmit_ratio == 0 && w.nacks_per_second == 0 && w.decoded_fps >= 8 &&
                (!mic || (w.microphone.lock() == mic && w.concealment >= 0 && w.concealment < 0.05));
        };
        if (!clean(latest_)) return false;
        if (previous_.start < entered) {
            // The first report can straddle the downshift. Finish the same
            // burst only if a full window and one decision tick still fit.
            if (needs_final_sample && phase_ == entered && attempts_ == 2 &&
                latest_.start >= entered && now - entered + 500ms < 12s &&
                now - latest_.at >= SampleSpacing()) *needs_final_sample = true;
            return false;
        }
        return clean(previous_);
    }

    // Only a renewed estimate corroborated by clean delivery can shorten
    // recovery. Low-layer throughput cannot measure unused path capacity.
    bool HasRecoveryBudget(TimePoint entered, TimePoint now, std::uint32_t target_bps,
                           const MediaBindingTicket& microphone) const {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (!target_bps || !estimate_renewed_ || estimate_changed_ < entered ||
            now - estimate_changed_ >= 5s || latest_.at > now || now - latest_.at >= 2500ms ||
            previous_.start < entered) return false;
        const auto mic = microphone.lock();
        const auto clean = [&](const Window& w) {
            return w.sustained && w.at - w.start >= 750ms && w.incoming_bps >= target_bps &&
                w.decoded_fps >= 8 && w.loss >= 0 && w.loss < 0.05 &&
                w.retransmit_ratio >= 0 && w.retransmit_ratio < 0.10 &&
                w.nacks_per_second >= 0 && w.nacks_per_second < 3 && !SpeechImpaired(w, now, mic);
        };
        return clean(previous_) && clean(latest_);
    }

    // Respond to a full interval dominated by repair traffic with ongoing
    // NACKs. Less severe signals need two consecutive windows. A low
    // candidate estimate alone never downgrades a healthy camera.
    bool Congested(TimePoint entered, TimePoint now, std::uint32_t target_bps,
                   const MediaBindingTicket& microphone = {}) const {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (latest_.at > now || now - latest_.at >= 2500ms) return false;
        const auto mic = microphone.lock();
        const auto speech_impaired = [&](const Window& w) { return SpeechImpaired(w, now, mic); };
        if (latest_.start >= entered && latest_.at - latest_.start >= 750ms && latest_.sustained) {
            // A healthy video bitrate cannot compensate for concealed speech.
            // A milder audio disturbance needs new video-path pressure too.
            if (speech_impaired(latest_)) {
                if (latest_.concealment >= 0.12 &&
                    (latest_.nacks_per_second > 0 || latest_.loss >= 0.05)) return true;
                if (latest_.nacks_per_second >= 12 && previous_.start >= entered &&
                    previous_.sustained && previous_.microphone.lock() == mic &&
                    ((latest_.loss >= 0.10 && previous_.loss >= 0 &&
                      latest_.loss >= previous_.loss + 0.05) ||
                     (latest_.retransmit_ratio >= 0.25 && previous_.retransmit_ratio >= 0 &&
                      latest_.retransmit_ratio >= previous_.retransmit_ratio + 0.15))) return true;
            }
            if (latest_.retransmit_ratio >= 0.50 && latest_.nacks_per_second >= 4) return true;
            // With frequent NACKs and little useful media, a second full
            // interval would just add more repair traffic to the same path.
            if (latest_.retransmit_ratio >= 0.40 && latest_.nacks_per_second >= 8 &&
                latest_.payload_bps < 0.5 * target_bps) return true;
        }
        const auto congested = [&](const Window& w) {
            // The published bitrate is a ceiling. Sustained decoding with
            // little loss can demonstrate recovery below that ceiling while
            // the receiver is still draining repairs from a layer switch.
            if (target_bps && w.decoding && w.loss >= 0) {
                if (w.payload_bps >= 0.90 * target_bps && w.loss < 0.10 &&
                    w.retransmit_ratio < 0.50) return false;
                if (w.decoded_fps >= 8 && w.payload_bps >= 0.75 * target_bps &&
                    w.loss < 0.05 && w.retransmit_ratio < 0.40 && !speech_impaired(w)) return false;
            }
            const bool limited = now - estimate_changed_ < 5s &&
                w.incoming_bps > 0 && w.incoming_bps < 0.8 * target_bps;
            // NACKs and buffering can coexist with healthy delivery. Require
            // both a trusted low budget and measured payload below target.
            const bool delayed = w.buffer_seconds >= 0.20 && limited &&
                w.payload_bps > 0 && w.payload_bps < target_bps;
            const bool repairing = w.nacks_per_second >= 3 &&
                (delayed || w.retransmit_ratio >= 0.20);
            return w.loss >= 0.20 || repairing || (w.loss >= 0.05 && limited);
        };
        return previous_.start >= entered &&
            latest_.at - previous_.start >= 1500ms && congested(previous_) && congested(latest_);
    }

private:
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    // Called with mutex_ held. Missing details stay unavailable if the
    // observer could not acquire the policy lock without waiting.
    void FillTrace(Trace::Event& event) const {
        event.low_ns = FrameSince(LowFrameTimeNs(), path_started_);
        event.high_ns = FrameSince(high_frame_ns_.load(std::memory_order_acquire), path_started_);
        event.attempts = static_cast<int>(attempts_);
        event.start = latest_.start;
        event.sample = latest_.at;
        event.sustained = latest_.sustained;
        event.key_increase = latest_.key_frame;
        event.loss_reported = latest_.loss_reported;
        event.loss_baseline = latest_.loss_baseline;
        event.loss_decreased = latest_.loss_decreased;
        event.loss = latest_.loss;
        event.repair = latest_.retransmit_ratio;
        event.nacks = latest_.nacks_per_second;
        if (latest_.retransmit_ratio >= 0) event.payload = latest_.payload_bps;
    }
#endif
    bool SatisfiedHigh() const {
        return first_slot_ == FirstSlot::Satisfied && recovery_retry_ && recovery_retry_->same_stream &&
            last_claimed_delay_ == std::chrono::milliseconds::zero();
    }
    bool StalledLow(TimePoint now, std::int64_t last_frame_ns) const {
        using namespace std::chrono_literals;
        return now >= latest_.at && now - latest_.at < 1500ms && now < phase_ + handover_limit &&
            !SpeechImpaired(latest_, now, latest_.microphone.lock()) && !ReceivedHighSince(phase_) &&
            FrameSince(last_frame_ns, phase_ - 500ms) && last_frame_ns == LowFrameTimeNs() &&
            std::chrono::nanoseconds(last_frame_ns) <= (now - high_stall).time_since_epoch();
    }
    bool HighRepairWindow(TimePoint now) const {
        using namespace std::chrono_literals;
        return latest_.start >= phase_ && latest_.at <= now &&
            now - latest_.at < 1500ms && latest_.sustained && latest_.at - latest_.start >= 750ms &&
            latest_.decoding && FrameSince(latest_.high_ns, phase_) &&
            latest_.loss >= 0 && latest_.loss < 0.05 && latest_.nacks_per_second > 0 &&
            latest_.retransmit_ratio >= 0 && latest_.retransmit_ratio < 0.10 &&
            !SpeechImpaired(latest_, now, latest_.microphone.lock());
    }
    std::optional<HighRepair> PendingHighRepair(std::uint64_t serial, TimePoint now) const {
        using namespace std::chrono_literals;
        if (!recovery_target_bps_ || !recovery_trial_ || !recovery_retry_ ||
            recovery_retry_->serial != serial || serial != resize_serial_ ||
            (first_slot_ != FirstSlot::Normal && !recovery_retry_->same_stream) ||
            recovery_retry_->loss_retry_delay != 0ms ||
            (last_claimed_delay_ != first_delay_ && !SatisfiedHigh()) || phase_ < path_started_ ||
            now < recovery_retry_->due || now >= phase_ + 6s) return {};
        const auto high = high_frame_ns_.load(std::memory_order_acquire);
        if (!FrameSince(high, phase_) || high <= LowFrameTimeNs()) return {};
        if (recovery_retry_->high_wait_frame &&
            (!recovery_retry_->same_stream || high != recovery_retry_->high_wait_frame ||
             latest_.start != recovery_retry_->high_wait_sample || latest_.high_ns != high)) return {};
        const auto due = TimePoint(std::chrono::duration_cast<TimePoint::duration>(
            std::chrono::nanoseconds(high))) + high_repair_gap;
        if (due >= phase_ + 6s) return {};
        return HighRepair{due, high};
    }

    std::chrono::milliseconds SampleSpacing() const {
        using namespace std::chrono_literals;
        // The final observation must fit before the report that opened
        // the drain expires. Keep the existing three-request limit.
        const bool refreshing = attempts_ == 2 && recovery_retry_ &&
            recovery_retry_->serial == resize_serial_ && recovery_retry_->draining_frame &&
            recovery_retry_->draining_sample == latest_.at;
        return recovery_trial_ && (attempts_ == 1 || refreshing) && latest_.at >= phase_
            ? 1000ms : 1500ms;
    }

    static std::uint64_t SizeKey(std::uint32_t width, std::uint32_t height) {
        if (width < height) std::swap(width, height);
        return (std::uint64_t(width) << 32) | height;
    }
    struct Window {
        TimePoint start{};
        TimePoint at{};
        double loss = -1;
        double incoming_bps = 0;
        double contradicted_bps = 0;
        double payload_bps = 0;
        double retransmit_ratio = -1;
        double decoded_fps = 0;
        bool decoding = false;
        bool sustained = false;
        bool regular_interval = false;
        bool key_frame = false;
        bool frames_stalled = false;
        bool loss_decreased = false;
        std::int64_t high_ns = 0;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        bool loss_reported = false, loss_baseline = false;
#endif
        bool audible = false;
        double concealment = -1;
        MediaBindingTicket microphone;
        std::weak_ptr<Track> audio_track;
        double nacks_per_second = -1;
        double buffer_seconds = 0;
    };
    static bool SpeechImpaired(const Window& w, TimePoint now,
                               const std::shared_ptr<const MediaBindingState>& mic) {
        // Missing or expired speech evidence has no vote on video health.
        if (w.concealment < 0.05 || now - w.at >= std::chrono::milliseconds(1500) || !mic ||
            mic != w.microphone.lock() || !mic->active.load(std::memory_order_acquire)) return false;
        const auto track = w.audio_track.lock();
        return track && ConsumesAudio(*track, w.audible);
    }
    static bool StalledRepair(const Window& w, TimePoint now) {
        using namespace std::chrono_literals;
        return w.regular_interval && w.at - w.start >= 750ms && w.at - w.start <= 1250ms &&
            w.at <= now && now - w.at < 1500ms && w.frames_stalled && w.payload_bps > 0 &&
            w.nacks_per_second > 0 && w.retransmit_ratio >= 0 && w.retransmit_ratio < 0.10 &&
            !SpeechImpaired(w, now, w.microphone.lock());
    }
    struct AudioCounters {
        MediaBindingTicket microphone;
        std::string id, ssrc;
        std::uint64_t samples = 0, concealed = 0, silent = 0;

        double NonSilentRatio(const AudioCounters& previous) const {
            const auto mic = microphone.lock();
            if (!mic || !mic->active.load(std::memory_order_acquire) ||
                mic != previous.microphone.lock() || id != previous.id || ssrc != previous.ssrc ||
                samples < previous.samples || concealed < previous.concealed || silent < previous.silent)
                return -1;
            const auto count = samples - previous.samples;
            const auto lost = concealed - previous.concealed;
            const auto quiet = silent - previous.silent;
            if (count < 4000 || quiet > lost || lost > count) return -1;
            return double(lost - quiet) / count;
        }
    };
    struct Counters {
        AudioCounters audio;
        std::optional<std::uint64_t> bytes, retransmitted;
        std::optional<std::uint32_t> nacks, decoded, key_frames;
        std::optional<std::uint64_t> received;
        std::optional<double> delay;
        std::uint64_t emitted = 0;
    };
    TimePoint path_started_;
    std::uint32_t original_width_ = 0;
    std::uint32_t original_height_ = 0;
    TimePoint last_key_frame_{};
    std::atomic<std::uint64_t> expected_size_{0};
    std::atomic<std::int64_t> low_frame_ns_{0};
    std::atomic<std::int64_t> high_frame_ns_{0}, high_run_ns_{0};
    std::atomic<std::int64_t> fast_frame_ns_{0}, gap_ns_{0};
    std::atomic<std::int64_t> matched_ns_{0};
    std::int64_t acknowledged_low_ns_ = 0;
    bool retry_downshift_ = false;
    enum class FirstSlot { Normal, Deferred, Satisfied };
    FirstSlot first_slot_ = FirstSlot::Normal;
    std::chrono::milliseconds first_delay_{key_frame_wait};
    std::chrono::milliseconds last_claimed_delay_{};
    std::uint64_t resize_serial_ = 0;
    mutable std::mutex mutex_;
    TimePoint phase_{};
    TimePoint unserved_at_{};
    bool recovery_trial_ = false;
    std::uint32_t recovery_target_bps_ = 0;
    struct RecoveryRetry {
        std::uint64_t serial;
        TimePoint sample;
        TimePoint due;
        std::optional<std::uint64_t> wait_serial;
        std::int64_t draining_frame = 0;
        TimePoint draining_sample{};
        TimePoint draining_until{};
        TimePoint observing{};
        TimePoint deferred_until{};
        std::chrono::milliseconds loss_retry_delay{};
        TimePoint loss_retry_sample{};
        std::int64_t loss_retry_frame = 0;
        std::int64_t repaired_high_ns = 0;
        std::int64_t high_wait_frame = 0;
        TimePoint high_wait_sample{};
        TimePoint cooldown_sample{};
        bool same_stream = false;
        bool allow_late_pair = false;
    };
    std::optional<RecoveryRetry> recovery_retry_;
    unsigned attempts_ = 0;
    TimePoint requested_{};
    Window previous_, latest_;
    Counters counters_;
    std::int64_t timestamp_ = 0;
    std::string stream_, ssrc_, pair_;
    std::string estimate_pair_;
    double disproven_bps_ = 0;
    double observed_bps_ = 0;
    TimePoint estimate_changed_{};
    bool estimate_renewed_ = false;
    std::uint64_t received_ = 0;
    std::int64_t lost_ = 0;
};

// Both periodic and on-demand providers dispatch the same subscriber report.
// Resolve RTC identifiers once and only pair a camera with its publisher's
// unique, active microphone. No raw receiver is retained across this call.
template<class Receivers, class Participants>
void RecordSubscriberCameras(const StatsReport& report, const Receivers& receivers,
                             const Participants& participants, const CameraStatsSampler& sampler,
                             CameraStatsSampler::TimePoint at, const CameraStatsSampler::Request& request) {
    struct Audio {
        std::string_view id;
        MediaBindingTicket binding;
        std::weak_ptr<Track> track;
        bool audible;
    };
    const CameraStatsView view(report);
    std::unordered_map<std::string_view, Audio> microphones;
    for (const auto& receiver : receivers) {
        const auto& media = receiver.media_binding;
        if (!receiver.audio_telemetry_probe || !media ||
            !media->active.load(std::memory_order_acquire)) continue;
        const auto admitted = request.microphones.find(media->key.serial);
        if (admitted == request.microphones.end() || admitted->second.lock() != media) continue;
        const auto& key = media->key.track;
        const auto participant = participants.find(key.participant.sid);
        if (participant == participants.end() || !participant->second) continue;
        const auto pub = participant->second->get_publication(key.publication_sid);
        if (!pub || !pub->subscription_allowed() ||
            pub->subscription_error() != TrackPublication::SubscriptionError::None ||
            pub->stream_state() != TrackPublication::StreamState::Active) continue;
        const auto track = pub->track();
        if (!track) continue;
        // Room::SetParticipantVolume owns this value under the same Room
        // lock. Pass only the decision to the policy running on the strand.
        const bool audible = track->volume() > 0.001;
        if (!CameraReceiveFeedback::ConsumesAudio(*track, audible)) continue;
        auto [it, added] = microphones.emplace(key.participant.sid,
            Audio{receiver.rtc_track_id, media, track, audible});
        if (!added) it->second = {};
    }
    for (const auto& receiver : receivers) {
        const auto& media = receiver.media_binding;
        if (!media || !media->camera_feedback || media->camera_feedback->sampler.get() != &sampler ||
            !media->active.load(std::memory_order_acquire)) continue;
        const auto& member = media->key.track.participant;
        const auto mic = microphones.find(member.sid);
        if (mic != microphones.end()) {
            const auto& audio = mic->second;
            const auto binding = audio.binding.lock();
            if (binding && binding->key.track.participant == member) {
                media->camera_feedback->Record(view, receiver.rtc_track_id, at,
                    audio.id, audio.binding, audio.track, audio.audible);
                continue;
            }
        }
        media->camera_feedback->Record(view, receiver.rtc_track_id, at);
    }
}

} // namespace livekit::detail
