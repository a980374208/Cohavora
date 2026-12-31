// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "publication_catalog.h"
#include "video_demand_types.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace livekit {

struct VideoDemandPolicyConfig {
    uint32_t video_budget = kMaximumRemoteVideoTracks;
    uint32_t default_grid_page_size = 9;
    uint32_t sidebar_limit = kMaximumRemoteVideoTracks;
    std::chrono::milliseconds speaker_candidate_delay{1000};
    std::chrono::milliseconds focus_minimum_residence{3000};
    std::chrono::milliseconds thumbnail_speaker_delay{150};
    std::chrono::milliseconds thumbnail_speaker_retention{2000};
};

class VideoDemandPolicy final {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    explicit VideoDemandPolicy(
        uint64_t coordinator_session = 0,
        VideoDemandPolicyConfig config = {});

    bool UpdateCatalog(const PublicationCatalogSnapshot& snapshot);
    bool UpdateBudget(uint32_t video_budget,
                      uint32_t default_grid_page_size,
                      uint32_t sidebar_limit);
    bool UpdateViewport(const ViewportIntent& intent, TimePoint now);
    bool UpdateSpeakers(const std::vector<ActiveSpeakerInfo>& speakers,
                        TimePoint now);
    const VideoDemandPlan& Reconcile(TimePoint now);
    std::optional<TimePoint> NextReconcileAt(TimePoint now) const;
    void Retire();

    bool accepting() const noexcept { return accepting_; }
    const VideoDemandPlan& plan() const noexcept { return plan_; }

private:
    enum class FocusOrigin {
        None,
        Pinned,
        SelectedShare,
        AutoShare,
        ActiveSpeaker,
        Fallback,
    };

    struct PageAnchorIdentity {
        std::string participant_identity;
        std::string publication_sid;
        TrackSource source = TrackSource::Unknown;
        bool source_was_unique = false;
    };

    struct PageState {
        uint32_t requested_page = 0;
        uint32_t page_size = 0;
        std::optional<TrackKey> anchor;
        std::optional<PageAnchorIdentity> replay_anchor;

        void ResetAnchor() {
            anchor.reset();
            replay_anchor.reset();
        }
    };

    struct SeatExtent {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    struct FocusChoice {
        std::optional<TrackKey> key;
        FocusOrigin origin = FocusOrigin::None;
    };

    struct SeatCandidate {
        TrackKey key;
        TrackSource source = TrackSource::Unknown;
        const RemotePublicationInfo* publication = nullptr;
    };

    struct ThumbnailSpeaker {
        ParticipantKey key;
        bool is_local = false;
        TimePoint started;
        std::optional<TimePoint> stopped;
    };

    struct DecodeWatch {
        static constexpr auto startup = std::chrono::seconds(6);
        MediaBindingTicket binding;
        TimePoint entered{};
        TimePoint path_started{};
        TimePoint next_check{};
        std::optional<TimePoint> last_frame;
        std::optional<TimePoint> stable_since;
        std::optional<TimePoint> gap_sample;
        unsigned retries = 0;
        unsigned failed_probes = 0;
        bool rechecked_unserved = false;
        bool awaiting_binding = false;
        bool starting_low = false;
        bool lowered = false;
        bool selected = false;

        void Observe(TimePoint now, int64_t decoded_ns, int64_t low_frame_ns,
                     std::chrono::seconds stable_for);
    };
    void ApplyDecodeFeedback(VideoDemandPlan& plan, TimePoint now);

    const RemotePublicationInfo* Find(const TrackKey& key) const;
    std::vector<const RemotePublicationInfo*> OrderedVideo() const;
    std::vector<SeatCandidate> OrderedSeats() const;
    std::vector<TrackKey> SelectedAudio() const;
    std::optional<TrackKey> ResolveSpeakerCamera() const;
    std::optional<TrackKey> ResolveIntentTrack(
        const std::optional<TrackKey>& key,
        std::optional<TrackSource> required_source = std::nullopt) const;
    std::optional<TrackKey> ResolveIntentSeat(const std::optional<TrackKey>& key) const;
    bool IsAutoShare(const TrackKey& key) const;
    bool IsDemandable(const RemotePublicationInfo& publication) const;
    void AdvanceSpeaker(TimePoint now);
    bool IsThumbnailSpeaker(const ParticipantKey& key, bool is_local,
                            TimePoint now) const;
    void FinalizeLayout(VideoDemandPlan& plan, bool main_stage_visible);
    SeatExtent RectExtent(const LogicalViewport& rect) const;
    static SeatExtent RectExtentForDpr(const LogicalViewport& rect, double raw_dpr);
    void RefreshAutoShare();
    FocusChoice ChooseFocus(const std::vector<SeatCandidate>& videos,
                            bool allow_auto_share,
                            TimePoint now);
    VideoDemandPlan BuildPlan(TimePoint now);
    void BuildGrid(VideoDemandPlan& plan,
                   const std::vector<SeatCandidate>& videos,
                   uint32_t page_size,
                   bool use_paging);
    void BuildFocused(VideoDemandPlan& plan,
                      const std::vector<SeatCandidate>& videos,
                      VideoLayoutMode mode,
                      bool allow_auto_share,
                      bool main_stage_visible,
                      TimePoint now);
    void AddSeat(VideoDemandPlan& plan,
                 const SeatCandidate& candidate,
                 VideoSeatRole role,
                 SeatExtent extent,
                 FocusOrigin origin = FocusOrigin::None);
    SeatExtent StageExtent() const;
    static uint32_t NormalizePageSize(uint32_t requested,
                                      uint32_t default_size);
    static VideoDemandReason ReasonForFocus(FocusOrigin origin,
                                            TrackSource source);
    static bool SamePlan(const VideoDemandPlan& left,
                         const VideoDemandPlan& right);

    uint64_t coordinator_session_ = 0;
    VideoDemandPolicyConfig config_;
    bool accepting_ = true;
    std::optional<PublicationCatalogSnapshot> catalog_;
    ViewportIntent viewport_;
    bool has_viewport_ = false;
    std::vector<ActiveSpeakerInfo> speakers_;
    std::vector<ThumbnailSpeaker> thumbnail_speakers_;
    std::optional<TrackKey> speaker_candidate_;
    std::optional<TimePoint> speaker_candidate_since_;
    std::optional<TrackKey> stable_speaker_;
    std::optional<TrackKey> current_auto_share_;
    std::optional<TrackKey> current_focus_;
    FocusOrigin current_focus_origin_ = FocusOrigin::None;
    std::optional<TimePoint> focus_since_;
    PageState grid_page_;
    PageState sidebar_page_;
    std::map<TrackTicket, DecodeWatch, std::owner_less<TrackTicket>> decode_watches_;
    VideoDemandPlan plan_;
};

} // namespace livekit
