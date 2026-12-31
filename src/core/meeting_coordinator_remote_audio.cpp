// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_coordinator.h"
#include "src/core/detail/meeting_coordinator_internal.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace OpenMeeting {

void MeetingCoordinator::setRemoteParticipantVolume(const QString &identity, float gain) {
    const QString cleanId = identity.trimmed();
    if (cleanId.isEmpty()) return;
    const float clamped = std::isfinite(gain) ? std::clamp(gain, 0.0f, 2.0f) : 1.0f;
    const auto prevIt = _remoteAudio->gains.find(cleanId);
    const float prev = (prevIt != _remoteAudio->gains.end()) ? prevIt->second : 1.0f;
    if (std::fabs(prev - clamped) < 1e-4f) {
        return;
    }
    if (std::fabs(clamped - 1.0f) < 1e-4f) {
        _remoteAudio->gains.erase(cleanId);
    } else {
        _remoteAudio->gains[cleanId] = clamped;
    }
    if (_room) {
        _room->SetParticipantVolume(cleanId.toStdString(), static_cast<double>(clamped));
    }
}

float MeetingCoordinator::remoteParticipantVolume(const QString &identity) const {
    const auto it = _remoteAudio->gains.find(identity.trimmed());
    return it != _remoteAudio->gains.end() ? it->second : 1.0f;
}

void MeetingCoordinator::setRemoteParticipantPlayoutMuted(const QString &identity, bool muted) {
    const QString cleanId = identity.trimmed();
    if (cleanId.isEmpty()) return;
    const bool prevMuted = _remoteAudio->muted.count(cleanId) > 0;
    if (prevMuted == muted) {
        return;
    }
    if (muted) {
        _remoteAudio->muted.insert(cleanId);
    } else {
        _remoteAudio->muted.erase(cleanId);
    }
    if (_room) {
        _room->SetParticipantMuted(cleanId.toStdString(), muted);
    }
}

bool MeetingCoordinator::isRemoteParticipantPlayoutMuted(const QString &identity) const {
    return _remoteAudio->muted.count(identity.trimmed()) > 0;
}

void MeetingCoordinator::setRemoteAudioOutputMuted(bool muted) {
    const bool sameOverride = _remoteAudio->outputMuted.has_value() &&
        *_remoteAudio->outputMuted == muted;
    _remoteAudio->outputMuted = muted;
    if (_room && (!sameOverride || _room->IsAudioOutputMuted() != muted)) {
        _room->SetAudioOutputMuted(muted);
    }
}

void MeetingCoordinator::applyRemoteAudioOverridesToRoom() {
    if (!_room) return;
    if (!_remoteAudio->outputMuted.has_value() &&
        _remoteAudio->gains.empty() &&
        _remoteAudio->muted.empty()) {
        return;
    }
    if (_remoteAudio->outputMuted.has_value() &&
        _room->IsAudioOutputMuted() != *_remoteAudio->outputMuted) {
        _room->SetAudioOutputMuted(*_remoteAudio->outputMuted);
    }
    for (const auto &[id, vol] : _remoteAudio->gains) {
        _room->SetParticipantVolume(id.toStdString(), static_cast<double>(vol));
    }
    for (const auto &id : _remoteAudio->muted) {
        _room->SetParticipantMuted(id.toStdString(), true);
    }
}

void MeetingCoordinator::applyRemoteAudioOverridesForParticipant(const QString &identity) {
    if (!_room) return;
    const QString cleanId = identity.trimmed();
    if (cleanId.isEmpty()) return;
    if (_remoteAudio->outputMuted.has_value() &&
        _room->IsAudioOutputMuted() != *_remoteAudio->outputMuted) {
        _room->SetAudioOutputMuted(*_remoteAudio->outputMuted);
    }
    if (const auto vit = _remoteAudio->gains.find(cleanId);
        vit != _remoteAudio->gains.end()) {
        _room->SetParticipantVolume(cleanId.toStdString(), static_cast<double>(vit->second));
    }
    if (_remoteAudio->muted.count(cleanId) > 0) {
        _room->SetParticipantMuted(cleanId.toStdString(), true);
    }
}

MeetingCoordinator::RemoteAudioObserverId MeetingCoordinator::RemoteAudioSession::add(
        RemoteAudioFrameCallback callback, bool includeShare) {
    if (!callback) return 0;
    auto observer = std::make_shared<Observer>();
    observer->id = nextId++;
    if (!observer->id) observer->id = nextId++;
    observer->includeShare = includeShare;
    observer->deliver = std::move(callback);
    const auto current = recipients.load();
    auto next = current ? std::make_shared<List>(*current) : std::make_shared<List>();
    next->push_back(observer);
    recipients.store(std::move(next));
    return observer->id;
}

bool MeetingCoordinator::RemoteAudioSession::remove(RemoteAudioObserverId id) {
    const auto current = recipients.load();
    if (!current) return false;
    const auto it = std::find_if(current->begin(), current->end(),
        [id](const auto& observer) { return observer->id == id; });
    if (it == current->end()) return false;
    auto next = std::make_shared<List>(*current);
    next->erase(next->begin() + (it - current->begin()));
    (*it)->active.store(false, std::memory_order_release);
    recipients.store(std::move(next));
    return true;
}

void MeetingCoordinator::RemoteAudioSession::retire() {
    if (const auto current = recipients.exchange(nullptr)) {
        for (const auto& observer : *current)
            observer->active.store(false, std::memory_order_release);
    }
}

void MeetingCoordinator::RemoteAudioSession::bind(RemoteAudioTrackEntry& entry) const {
    const auto list = recipients.load();
    const bool share = entry.isScreenShareAudio;
    if (!entry.track || !livekit::IsMediaBindingTicketActive(entry.mediaBindingTicket, entry.mediaBindingKey) ||
        !list || std::none_of(list->begin(), list->end(), [share](const auto& observer) {
            return !share || observer->includeShare;
        })) {
        entry.subscription.reset();
        return;
    }
    if (entry.subscription && entry.subscription->active()) return;

    auto lease = std::make_shared<livekit::Track::AudioFrameSubscription>();
    *lease = entry.track->subscribeAudioFrames(
        [registry = weak_from_this(), subscription = std::weak_ptr(lease),
         ticket = entry.mediaBindingTicket, key = entry.mediaBindingKey,
         id = entry.speakerIdentity, name = entry.speakerName, sid = entry.trackSid, share]
        (const livekit::AudioFrame& frame) {
            const auto session = registry.lock();
            if (!session) return;
            const auto observers = session->recipients.load();
            if (!observers) return;
            for (const auto& observer : *observers) {
                // A previous callback may have removed a recipient or retired the track.
                if (subscription.expired() || !livekit::IsMediaBindingTicketActive(ticket, key)) return;
                if ((!share || observer->includeShare) && observer->active.load(std::memory_order_acquire))
                    observer->deliver(id, name, sid, frame);
            }
        });
    entry.subscription = std::move(lease);
}

void MeetingCoordinator::RemoteAudioSession::refresh(ParticipantRoster& roster) const {
    // TrackAvailable records every binding, even without observers. A room rescan
    // by SID here could resurrect a replaced track without its native binding ticket.
    for (auto& [_, entry] : roster.audioTracks) {
        const auto peer = roster.participants.find(entry.speakerIdentity);
        if (peer == roster.participants.end() || peer->second.isAgent ||
            peer->second.participantKey != entry.mediaBindingKey.track.participant) {
            entry.subscription.reset();
            continue;
        }
        bind(entry);
    }
}

MeetingCoordinator::RemoteAudioObserverId MeetingCoordinator::addRemoteAudioFrameObserver(
        RemoteAudioFrameCallback callback, bool includeScreenShareAudio) {
    const auto id = _remoteAudio->add(std::move(callback), includeScreenShareAudio);
    if (id) _remoteAudio->refresh(_roster);
    return id;
}

void MeetingCoordinator::removeRemoteAudioFrameObserver(RemoteAudioObserverId observerId) {
    if (_remoteAudio->remove(observerId)) _remoteAudio->refresh(_roster);
}

} // namespace OpenMeeting
