// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/qt_path.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/telemetry/frame_trace_snapshot.h"
#include "src/ui/app_theme.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/ui/telemetry_mvd_models.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QtGlobal>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTableView>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace MeetingUI {

inline bool IsWindowsDx11SwapModelDiscard(std::optional<bool> override_val = std::nullopt) {
    if (override_val.has_value()) {
        return *override_val;
    }
#if defined(Q_OS_WIN)
    const QString value = qEnvironmentVariable("COHAVORA_DX11_SWAP_MODEL").trimmed().toLower();
    return value != QStringLiteral("flip_discard") && value != QStringLiteral("flip_sequential");
#else
    return false;
#endif
}

inline QString FormatFrameTraceUs(std::int64_t us) {
    if (us > -1000 && us < 1000) {
        return QString::number(us) + QStringLiteral(" µs");
    }
    return QString::number(static_cast<double>(us) / 1000.0, 'f', 2) + QStringLiteral(" ms");
}

inline QString FormatFrameTraceOptionalUs(const nlohmann::json &obj, const char *key) {
    const auto val = livekit::telemetry::frame_trace::ReadSignedOpt(obj, key);
    return val ? FormatFrameTraceUs(*val) : QStringLiteral("--");
}

inline QString FormatFrameTraceUncertainty(std::uint64_t us) {
    const auto clamped = (std::min<std::uint64_t>)(
        us, static_cast<std::uint64_t>(livekit::telemetry::frame_trace::kMaxLatencyAbsUs));
    return QStringLiteral("±") + FormatFrameTraceUs(static_cast<std::int64_t>(clamped));
}

inline QString FrameTraceModeLabel(const QString &mode) {
    if (mode == QLatin1String("normal")) {
        return QCoreApplication::translate("MeetingUI", "Normal (1 Hz)");
    }
    if (mode == QLatin1String("diagnostic")) {
        return QCoreApplication::translate("MeetingUI", "Diagnostic (5 Hz, 30 s)");
    }
    return QCoreApplication::translate("MeetingUI", "Off");
}

inline QString FrameTraceModeCardLabel(const QString &mode, std::uint64_t remainingMs) {
    if (mode == QLatin1String("diagnostic")) {
        const auto secs = (remainingMs + 999ULL) / 1000ULL;
        return secs > 0
            ? QCoreApplication::translate("MeetingUI", "Diag (%1s)").arg(secs)
            : QCoreApplication::translate("MeetingUI", "Diagnostic");
    }
    if (mode == QLatin1String("normal")) {
        return QCoreApplication::translate("MeetingUI", "Normal");
    }
    return QCoreApplication::translate("MeetingUI", "Off");
}

inline QString FrameTraceGateLabel(const QString &gate) {
    if (gate == QLatin1String("open")) {
        return QCoreApplication::translate("MeetingUI", "Open");
    }
    if (gate == QLatin1String("open_sfu_verified")) {
        return QCoreApplication::translate("MeetingUI", "Open (SFU verified)");
    }
    if (gate == QLatin1String("blocked_no_local_trailer")) {
        return QCoreApplication::translate("MeetingUI", "Blocked: no local trailer");
    }
    if (gate == QLatin1String("blocked_no_track_frame_id")) {
        return QCoreApplication::translate("MeetingUI", "Blocked: no frame ID feature");
    }
    if (gate == QLatin1String("blocked_no_capable_peer")) {
        return QCoreApplication::translate("MeetingUI", "Blocked: no capable peer");
    }
    if (gate == QLatin1String("blocked_mixed_client")) {
        return QCoreApplication::translate("MeetingUI", "Blocked: mixed clients");
    }
    return QCoreApplication::translate("MeetingUI", "Disabled");
}

inline QString FrameTraceGateHint(const QString &gate) {
    if (gate == QLatin1String("open")) {
        return QCoreApplication::translate("MeetingUI", "Trailer gate is open; sampled frames carry cross-peer frame IDs.");
    }
    if (gate == QLatin1String("open_sfu_verified")) {
        return QCoreApplication::translate("MeetingUI", "Trailer gate is open (mixed-client SFU stripping verified).");
    }
    if (gate == QLatin1String("blocked_no_local_trailer")) {
        return QCoreApplication::translate("MeetingUI", "Local packet trailer was disabled at join. Enable \"Packet trailer on next join\" and rejoin to tag TX/RX frames.");
    }
    if (gate == QLatin1String("blocked_no_track_frame_id")) {
        return QCoreApplication::translate("MeetingUI", "No active unmuted local video track carries frame_id metadata.");
    }
    if (gate == QLatin1String("blocked_no_capable_peer")) {
        return QCoreApplication::translate("MeetingUI", "Waiting for a peer advertising cohavora.telemetry.ft.v1 support.");
    }
    if (gate == QLatin1String("blocked_mixed_client")) {
        return QCoreApplication::translate("MeetingUI", "Blocked in mixed-client room until SFU trailer stripping is verified.");
    }
    return QCoreApplication::translate("MeetingUI", "Frame trace is off. No TX sampling, packet trailers, or Recorder events are emitted.");
}

inline QString FrameTraceClockLabel(const QString &state) {
    if (state == QLatin1String("valid")) {
        return QCoreApplication::translate("MeetingUI", "Valid");
    }
    if (state == QLatin1String("warming_up")) {
        return QCoreApplication::translate("MeetingUI", "Warming up");
    }
    if (state == QLatin1String("uncertain")) {
        return QCoreApplication::translate("MeetingUI", "Uncertain");
    }
    if (state == QLatin1String("stale")) {
        return QCoreApplication::translate("MeetingUI", "Stale");
    }
    if (state == QLatin1String("invalid")) {
        return QCoreApplication::translate("MeetingUI", "Invalid");
    }
    return QCoreApplication::translate("MeetingUI", "Unavailable");
}

inline QString FrameTracePresentationStatusLabel(const QString &status) {
    if (status == QLatin1String("confirmed")) return QCoreApplication::translate("MeetingUI", "Confirmed");
    if (status == QLatin1String("pending")) return QCoreApplication::translate("MeetingUI", "Pending");
    if (status == QLatin1String("superseded")) return QCoreApplication::translate("MeetingUI", "Superseded");
    if (status == QLatin1String("disjoint")) return QCoreApplication::translate("MeetingUI", "Disjoint");
    if (status == QLatin1String("occluded")) return QCoreApplication::translate("MeetingUI", "Occluded");
    if (status == QLatin1String("timeout")) return QCoreApplication::translate("MeetingUI", "Timeout");
    if (status == QLatin1String("reset")) return QCoreApplication::translate("MeetingUI", "Reset");
    return QCoreApplication::translate("MeetingUI", "Unsupported");
}

inline QString FrameTracePresentationSourceLabel(const QString &source) {
    if (source == QLatin1String("dxgi_frame_statistics")) return QCoreApplication::translate("MeetingUI", "DXGI FrameStatistics");
    if (source == QLatin1String("wayland_presentation_time")) return QCoreApplication::translate("MeetingUI", "Wayland presentation-time");
    if (source == QLatin1String("metal_presented_time")) return QCoreApplication::translate("MeetingUI", "Metal presentedTime");
    if (source == QLatin1String("external_native")) return QCoreApplication::translate("MeetingUI", "Native surface timestamps");
    return QCoreApplication::translate("MeetingUI", "None");
}

inline QString FrameTraceKindLabel(const QString &kind) {
    if (kind == QLatin1String("measured")) {
        return QCoreApplication::translate("MeetingUI", "Measured");
    }
    if (kind == QLatin1String("estimated_native_presentation")) {
        return QCoreApplication::translate("MeetingUI", "Native presentation est.");
    }
    if (kind == QLatin1String("estimated")) {
        return QCoreApplication::translate("MeetingUI", "Estimated (clock-synced)");
    }
    return QCoreApplication::translate("MeetingUI", "Unavailable");
}

inline QString FrameTraceStageLabel(std::string_view key) {
    if (key == "rtcPreprocessUs") return QCoreApplication::translate("MeetingUI", "RTC preprocess (T01→T03)");
    if (key == "encoderWaitUs") return QCoreApplication::translate("MeetingUI", "Encoder wait (T03→T04)");
    if (key == "encodeUs") return QCoreApplication::translate("MeetingUI", "Encode (T04→T05)");
    if (key == "encodeToTrailerUs") return QCoreApplication::translate("MeetingUI", "Encode → trailer (T05→T06)");
    if (key == "trailerToFirstRtpUs") return QCoreApplication::translate("MeetingUI", "Trailer → first RTP (T06→T07)");
    if (key == "networkOneWayUs") return QCoreApplication::translate("MeetingUI", "Network one-way (T07→T09)");
    if (key == "rxSpanUs") return QCoreApplication::translate("MeetingUI", "RX packet span (T09→T10)");
    if (key == "lastRtpToTrailerUs") return QCoreApplication::translate("MeetingUI", "Last RTP → trailer (T10→T11)");
    if (key == "trailerToDecodeUs") return QCoreApplication::translate("MeetingUI", "Trailer → decode start (T11→T13)");
    if (key == "decodeUs") return QCoreApplication::translate("MeetingUI", "Decode (T13→T14)");
    if (key == "decodeDeliveryUs") return QCoreApplication::translate("MeetingUI", "Decode delivery (T14→T15)");
    if (key == "renderQueueUs") return QCoreApplication::translate("MeetingUI", "Render queue (T15→T17)");
    if (key == "rxTrailerToSubmitUs") return QCoreApplication::translate("MeetingUI", "RX trailer → submit (T11→T19)");
    if (key == "submitToDisplayUs") return QCoreApplication::translate("MeetingUI", "Submit → display (T19→T20)");
    if (key == "e2eCaptureToSubmitUs") return QCoreApplication::translate("MeetingUI", "E2E capture → submit (T01→T19)");
    if (key == "e2eCaptureToDisplayUs") return QCoreApplication::translate("MeetingUI", "E2E capture → display (T01→T20)");
    return QString::fromUtf8(key.data(), static_cast<int>(key.size()));
}

inline QString FrameTraceUnavailableNote() {
    return QCoreApplication::translate(
        "MeetingUI",
        "Independent per-stage percentiles across sampled frames. Do not sum stage medians or combine with rolling-window pipeline averages.\n"
        "Unavailable without estimation (never fabricated): camera sensor exposure, pacer/NIC egress, SFU up/down split, exclusive jitter buffer, GPU execution, display photons.");
}

struct FrameTracePresentationSummary {
    QString mode = QStringLiteral("off");
    QString gate = QStringLiteral("disabled");
    std::uint64_t diagnosticRemainingMs = 0;
    bool hasData = false;
    QStringList trackSids;
    QString selectedTrackSid;
    QString modeCard = QStringLiteral("--");
    QString clockCard = QStringLiteral("--");
    QString submitCard = QStringLiteral("--");
    QString displayCard = QStringLiteral("--");
    QString bannerText;
    QString metaText;
    std::vector<QStringList> stageRows;
};

inline FrameTracePresentationSummary BuildFrameTraceView(
    std::string_view rawJson,
    const QString &preferredTrackSid = {},
    std::optional<bool> swapModelIsDiscardOverride = std::nullopt) {
    namespace ft = livekit::telemetry::frame_trace;
    FrameTracePresentationSummary summary;
    const auto sanitized = ft::SanitizeFrameTraceSnapshotJson(rawJson);
    if (!sanitized.is_object()) {
        summary.bannerText = FrameTraceGateHint(summary.gate);
        summary.metaText = QCoreApplication::translate("MeetingUI", "No active sampled frame trace in this session.");
        return summary;
    }

    summary.mode = QString::fromStdString(ft::ReadStringField(sanitized, "mode"));
    summary.gate = QString::fromStdString(ft::ReadStringField(sanitized, "trailerGate"));
    summary.diagnosticRemainingMs = ft::ReadUnsigned(sanitized, "diagnosticRemainingMs", 0u);
    summary.hasData = !ft::IsFrameTraceSnapshotIdle(sanitized);
    summary.modeCard = FrameTraceModeCardLabel(summary.mode, summary.diagnosticRemainingMs);

    const auto &tracks = sanitized.at("tracks");
    const auto &peers = sanitized.at("peers");
    std::string firstTrackedWithSamples;
    std::string firstAny;
    for (auto it = tracks.begin(); it != tracks.end(); ++it) {
        const auto sid = QString::fromStdString(it.key());
        summary.trackSids.push_back(sid);
        if (firstAny.empty()) {
            firstAny = it.key();
        }
        if (firstTrackedWithSamples.empty() &&
            ft::ReadBool(it.value(), "tracked", false) &&
            ft::ReadUnsigned(it.value(), "completedCount", 0u) > 0u) {
            firstTrackedWithSamples = it.key();
        }
    }

    std::string chosenSid;
    if (!preferredTrackSid.isEmpty() && tracks.contains(preferredTrackSid.toStdString())) {
        chosenSid = preferredTrackSid.toStdString();
    } else if (!firstTrackedWithSamples.empty()) {
        chosenSid = firstTrackedWithSamples;
    } else {
        chosenSid = firstAny;
    }
    summary.selectedTrackSid = QString::fromStdString(chosenSid);

    QString peerClockState = QStringLiteral("invalid");
    std::uint64_t peerClockUncUs = 0;
    std::uint64_t peerAccepted = 0;
    bool hasPeerClock = false;

    const auto readPeerClock = [&](const std::string &psid) {
        if (!psid.empty() && peers.contains(psid)) {
            const auto &p = peers.at(psid);
            peerClockState = QString::fromStdString(ft::ReadStringField(p, "clockState"));
            peerClockUncUs = ft::ReadUnsigned(p, "clockUncertaintyUs", 0u);
            peerAccepted = ft::ReadUnsigned(p, "acceptedClockSamples", 0u);
            hasPeerClock = true;
        }
    };

    const nlohmann::json *trackObj = nullptr;
    if (!chosenSid.empty() && tracks.contains(chosenSid)) {
        trackObj = &tracks.at(chosenSid);
        readPeerClock(ft::ReadStringField(*trackObj, "participantSid"));
        if (!hasPeerClock && trackObj->contains("latestFrame") && trackObj->at("latestFrame").is_object()) {
            const auto &lf = trackObj->at("latestFrame");
            peerClockState = QString::fromStdString(ft::ReadStringField(lf, "clockState"));
            peerClockUncUs = ft::ReadUnsigned(lf, "clockUncertaintyUs", 0u);
            hasPeerClock = true;
        }
    } else if (!peers.empty()) {
        readPeerClock(peers.begin().key());
    }

    if (!summary.hasData && !hasPeerClock) {
        summary.clockCard = QStringLiteral("--");
    } else if (!hasPeerClock) {
        summary.clockCard = QCoreApplication::translate("MeetingUI", "Waiting");
    } else if (peerClockState == QLatin1String("valid") || peerClockState == QLatin1String("uncertain")) {
        summary.clockCard = QCoreApplication::translate("MeetingUI", "%1 (%2)")
            .arg(FrameTraceClockLabel(peerClockState), FormatFrameTraceUncertainty(peerClockUncUs));
    } else {
        summary.clockCard = FrameTraceClockLabel(peerClockState);
    }

    std::uint64_t presConfirmed = 0;
    bool trailerStripped = false;
    if (trackObj) {
        trailerStripped = ft::ReadBool(*trackObj, "trailerStripped", false);
        if (trackObj->contains("presentationCounts") && trackObj->at("presentationCounts").is_object()) {
            presConfirmed = ft::ReadUnsigned(trackObj->at("presentationCounts"), "confirmed", 0u);
        }
    }

    const nlohmann::json *stagesPtr = nullptr;
    const nlohmann::json emptyStages = nlohmann::json::object();
    if (trackObj && trackObj->contains("stages") && trackObj->at("stages").is_object()) {
        stagesPtr = &trackObj->at("stages");
    } else if (sanitized.is_object()) {
        stagesPtr = &emptyStages;
    }

    if (stagesPtr != nullptr) {
        const auto &stages = *stagesPtr;
        const auto readCardP50 = [&](const char *stageKey) -> QString {
            if (!stages.contains(stageKey) || !stages.at(stageKey).is_object()) {
                return QStringLiteral("--");
            }
            const auto &st = stages.at(stageKey);
            if (ft::ReadUnsigned(st, "n", 0u) == 0u) {
                return QStringLiteral("--");
            }
            return FormatFrameTraceOptionalUs(st, "p50Us");
        };
        summary.submitCard = readCardP50("e2eCaptureToSubmitUs");
        summary.displayCard = readCardP50("e2eCaptureToDisplayUs");

        const nlohmann::json *latestObj =
            (trackObj && trackObj->contains("latestFrame") && trackObj->at("latestFrame").is_object())
                ? &trackObj->at("latestFrame")
                : nullptr;

        summary.stageRows.reserve(ft::kStageKeys.size());
        const nlohmann::json emptyStageObj = nlohmann::json::object();
        for (const auto *stageKey : ft::kStageKeys) {
            const auto stIt = stages.find(stageKey);
            const nlohmann::json &st = (stIt != stages.end() && stIt->is_object()) ? *stIt : emptyStageObj;
            const auto kindStr = st.empty()
                ? QString::fromLatin1(ft::DefaultStageKind(stageKey).data(),
                                      static_cast<int>(ft::DefaultStageKind(stageKey).size()))
                : QString::fromStdString(ft::ReadStringField(st, "kind"));
            const auto n = ft::ReadUnsigned(st, "n", 0u);
            const QString p50 = n > 0u ? FormatFrameTraceOptionalUs(st, "p50Us") : QStringLiteral("--");
            const QString p95 = n > 0u ? FormatFrameTraceOptionalUs(st, "p95Us") : QStringLiteral("--");
            const QString p99 = n > 0u ? FormatFrameTraceOptionalUs(st, "p99Us") : QStringLiteral("--");
            const QString nStr = QString::number(static_cast<qulonglong>(n));
            const QString kindLabel = FrameTraceKindLabel(kindStr);

            QString note;
            const std::string_view keySv(stageKey);
            if (keySv == "networkOneWayUs") {
                if (n > 0u) {
                    const auto netUnc = latestObj
                        ? ft::ReadUnsigned(*latestObj, "networkUncertaintyUs", 0u)
                        : 0u;
                    const auto unc = netUnc > 0u ? netUnc : peerClockUncUs;
                    note = unc > 0u
                        ? QCoreApplication::translate("MeetingUI", "%1 · Clock-synced").arg(FormatFrameTraceUncertainty(unc))
                        : QCoreApplication::translate("MeetingUI", "Clock-synced");
                } else {
                    note = (peerClockState != QLatin1String("valid"))
                        ? QCoreApplication::translate("MeetingUI", "Requires valid clock sync")
                        : QCoreApplication::translate("MeetingUI", "No samples");
                }
            } else if (keySv == "e2eCaptureToSubmitUs") {
                if (n > 0u) {
                    const auto e2eUnc = latestObj
                        ? ft::ReadUnsigned(*latestObj, "e2eUncertaintyUs", 0u)
                        : 0u;
                    const auto unc = e2eUnc > 0u ? e2eUnc : peerClockUncUs;
                    note = unc > 0u
                        ? QCoreApplication::translate("MeetingUI", "%1 · T01→T19 (submit)").arg(FormatFrameTraceUncertainty(unc))
                        : QCoreApplication::translate("MeetingUI", "T01→T19 (submit)");
                } else {
                    note = (peerClockState != QLatin1String("valid"))
                        ? QCoreApplication::translate("MeetingUI", "Requires valid clock sync")
                        : QCoreApplication::translate("MeetingUI", "No samples");
                }
            } else if (keySv == "e2eCaptureToDisplayUs") {
                if (n > 0u) {
                    const auto e2eUnc = latestObj
                        ? ft::ReadUnsigned(*latestObj, "e2eUncertaintyUs", 0u)
                        : 0u;
                    const auto unc = e2eUnc > 0u ? e2eUnc : peerClockUncUs;
                    note = unc > 0u
                        ? QCoreApplication::translate("MeetingUI", "%1 · T01→T20 (display)").arg(FormatFrameTraceUncertainty(unc))
                        : QCoreApplication::translate("MeetingUI", "T01→T20 (display)");
                } else {
                    note = (peerClockState != QLatin1String("valid") || presConfirmed == 0u)
                        ? QCoreApplication::translate("MeetingUI", "Requires T20 + valid clock")
                        : QCoreApplication::translate("MeetingUI", "No samples");
                }
            } else if (keySv == "submitToDisplayUs") {
                if (n > 0u) {
                    const QString srcLabel = latestObj
                        ? FrameTracePresentationSourceLabel(QString::fromStdString(
                            ft::ReadStringField(*latestObj, "presentationSource")))
                        : FrameTracePresentationSourceLabel({});
                    note = QCoreApplication::translate("MeetingUI", "T19→T20 · %1").arg(srcLabel);
                } else {
                    note = QCoreApplication::translate("MeetingUI", "Display stats unavailable");
                }
            } else {
                note = n > 0u
                    ? QCoreApplication::translate("MeetingUI", "Same-clock domain")
                    : QCoreApplication::translate("MeetingUI", "No samples");
            }

            summary.stageRows.push_back({
                FrameTraceStageLabel(keySv),
                p50,
                p95,
                p99,
                nStr,
                kindLabel,
                note,
            });
        }
    }

    QStringList bannerParts;
    bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Gate: %1 · %2")
        .arg(FrameTraceGateLabel(summary.gate), FrameTraceGateHint(summary.gate)));
    if (trailerStripped) {
        bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Warning: SFU or peer appears to strip packet trailers on this track."));
    }
    if (hasPeerClock && peerClockState != QLatin1String("valid")) {
        bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Clock sync is %1 (%2 accepted samples); one-way network and E2E totals remain unavailable until Valid.")
            .arg(FrameTraceClockLabel(peerClockState))
            .arg(static_cast<qulonglong>(peerAccepted)));
    }
    const bool swapIsDiscard = IsWindowsDx11SwapModelDiscard(swapModelIsDiscardOverride);
    if (trackObj && presConfirmed == 0u) {
        if (swapIsDiscard) {
            bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Display presentation (T20) unavailable under default Discard swap model; T01→T19 reflects render submit."));
        } else {
            bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Display presentation (T20) has no confirmed frames on this track yet; T01→T19 reflects render submit."));
        }
    } else if (!trackObj && summary.mode != QLatin1String("off") && swapIsDiscard) {
        bannerParts.push_back(QCoreApplication::translate("MeetingUI", "Display presentation (T20) unavailable under default Discard swap model; T01→T19 reflects render submit."));
    }
    summary.bannerText = bannerParts.join(QLatin1Char('\n'));

    const auto &c = sanitized.at("counters");
    QStringList metaParts;
    metaParts.push_back(
        QCoreApplication::translate("MeetingUI", "TX sent: %1 frames (%2 batches) · TX dropped (overwrite/cap/budget): %3/%4/%5")
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "txSentFrames", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "txSentBatches", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "txDroppedCaptureOverwrite", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "txDroppedCapacity", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "txBudgetDropped", 0u))));
    metaParts.push_back(
        QCoreApplication::translate("MeetingUI", "RX matched: %1 / trailers %2 · Missing (trailer/TX/expired): %3/%4/%5 · Recorder drops: %6")
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "rxMatched", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "rxTrailersSeen", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "rxMissingTrailer", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "rxMissingTx", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "rxExpired", 0u)))
            .arg(static_cast<qulonglong>(ft::ReadUnsigned(c, "recorderDropped", 0u))));

    if (trackObj) {
        const auto &pc = trackObj->at("presentationCounts");
        metaParts.push_back(
            QCoreApplication::translate("MeetingUI", "Track %1 · Completed: %2 · Presentation (confirmed/timeout/unsupported/disjoint/occluded/superseded/reset/pending): %3/%4/%5/%6/%7/%8/%9/%10")
                .arg(summary.selectedTrackSid)
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(*trackObj, "completedCount", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "confirmed", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "timeout", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "unsupported", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "disjoint", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "occluded", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "superseded", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "reset", 0u)))
                .arg(static_cast<qulonglong>(ft::ReadUnsigned(pc, "pending", 0u))));
        if (trackObj->contains("latestFrame") && trackObj->at("latestFrame").is_object()) {
            const auto &lf = trackObj->at("latestFrame");
            metaParts.push_back(
                QCoreApplication::translate("MeetingUI", "Latest frame #%1 · Clock %2 · Presentation %3 (%4) · T01→T19 %5 · T19→T20 %6 · T01→T20 %7")
                    .arg(static_cast<qulonglong>(ft::ReadUnsigned(lf, "frameId", 0u)))
                    .arg(FrameTraceClockLabel(QString::fromStdString(ft::ReadStringField(lf, "clockState"))))
                    .arg(FrameTracePresentationStatusLabel(QString::fromStdString(ft::ReadStringField(lf, "presentationStatus"))))
                    .arg(FrameTracePresentationSourceLabel(QString::fromStdString(ft::ReadStringField(lf, "presentationSource"))))
                    .arg(FormatFrameTraceOptionalUs(lf, "e2eCaptureToSubmitUs"))
                    .arg(FormatFrameTraceOptionalUs(lf, "submitToDisplayUs"))
                    .arg(FormatFrameTraceOptionalUs(lf, "e2eCaptureToDisplayUs")));
        }
    }
    summary.metaText = metaParts.join(QLatin1Char('\n'));
    return summary;
}

inline QTableView *MakeFrameTraceTable(QWidget *parent) {
    auto *table = CreateTelemetryTableView(parent);
    auto *model = new TelemetryTableModel(table);
    model->setHeaders({
        QCoreApplication::translate("MeetingUI", "Stage"),
        QCoreApplication::translate("MeetingUI", "P50"),
        QCoreApplication::translate("MeetingUI", "P95"),
        QCoreApplication::translate("MeetingUI", "P99"),
        QCoreApplication::translate("MeetingUI", "Samples"),
        QCoreApplication::translate("MeetingUI", "Data kind"),
        QCoreApplication::translate("MeetingUI", "Uncertainty / note"),
    });
    table->setModel(model);
    table->setItemDelegate(new TelemetryTableItemDelegate(table));
    table->setMouseTracking(true);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(false);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(34);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectItems);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->setTabKeyNavigation(false);
    table->setWordWrap(false);
    table->setAccessibleName(QCoreApplication::translate("MeetingUI", "Frame trace stage latencies"));
    table->setAccessibleDescription(QCoreApplication::translate(
        "MeetingUI",
        "Per-stage percentiles across sampled frames. Do not sum stage medians or combine with rolling-window averages."));
    return table;
}

inline void ShowFrameTraceTable(
    QTableView *table,
    const std::vector<QStringList> &rows,
    bool forceResize = false) {
    if (!table || !table->model()) {
        return;
    }
    auto *model = static_cast<TelemetryTableModel *>(table->model());
    std::vector<std::vector<TelemetryTableCell>> cells;
    cells.reserve(rows.size());
    for (const auto &row : rows) {
        auto &line = cells.emplace_back();
        line.reserve(static_cast<std::size_t>(row.size()));
        const QString tip = row.join(QStringLiteral(" | "));
        for (const auto &value : row) {
            line.push_back({value, tip, {}});
        }
    }
    const bool layoutChanged = model->rowCount() != static_cast<int>(cells.size());
    model->setRows(std::move(cells));
    if (forceResize || layoutChanged) {
        table->resizeColumnsToContents();
    }
}

inline bool SaveSanitizedFrameTraceJson(
    QWidget *parent,
    std::string_view rawJson,
    QLabel *status = nullptr) {
    auto sanitized = livekit::telemetry::frame_trace::SanitizeFrameTraceSnapshotJson(rawJson);
    if (!sanitized.is_object() || livekit::telemetry::frame_trace::IsFrameTraceSnapshotIdle(sanitized)) {
        if (status) {
            status->setText(QCoreApplication::translate("MeetingUI", "No frame trace data to save"));
            Platform::NotifyUiaStatus(status, status->text());
        }
        return false;
    }
    auto *picker = new QFileDialog(parent, QCoreApplication::translate("MeetingUI", "Save frame trace snapshot"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setWindowModality(Qt::WindowModal);
    picker->setOption(QFileDialog::DontUseNativeDialog);
    picker->setAcceptMode(QFileDialog::AcceptSave);
    picker->setDefaultSuffix(QStringLiteral("json"));
    picker->setNameFilter(QStringLiteral("JSON (*.json)"));
    picker->selectFile(QStringLiteral("frame-trace-snapshot.json"));
    AppTheme::setTone(*picker, AppTheme::Tone::Dark);
    AppTheme::setStyleVariant(*picker, "standard-dialog");
    AppTheme::styleChoiceControls(*picker, AppTheme::Tone::Dark);
    AppTheme::makeDialogAdaptive(*picker, {760, 520});
    QPointer<QFileDialog> pickerGuard(picker);
    QPointer<QLabel> statusGuard(status);
    QObject::connect(picker, &QDialog::finished, picker,
        [pickerGuard, statusGuard, sanitized = std::move(sanitized)](int result) {
            if (result == QDialog::Accepted && pickerGuard && !pickerGuard->selectedFiles().isEmpty()) {
                const std::string dumped = sanitized.dump(2);
                const QByteArray bytes(dumped.data(), static_cast<int>(dumped.size()));
                QSaveFile output(pickerGuard->selectedFiles().front());
                const bool ok = output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
                if (statusGuard) {
                    statusGuard->setText(ok
                        ? QCoreApplication::translate("MeetingUI", "Frame trace snapshot saved")
                        : QCoreApplication::translate("MeetingUI", "Could not save frame trace snapshot"));
                    Platform::NotifyUiaStatus(statusGuard, statusGuard->text());
                }
            }
            if (pickerGuard) {
                Platform::DisconnectUiaForWidgetTree(pickerGuard);
                pickerGuard->deleteLater();
            }
        });
    picker->open();
    return true;
}

} // namespace MeetingUI
