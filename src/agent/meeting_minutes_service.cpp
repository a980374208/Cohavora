// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/meeting_minutes_service.h"

#include "src/agent/agent_coordinator.h"
#include "src/agent/openai_compatible_transport.h"
#include "src/core/meeting_coordinator.h"
#include "src/core/meeting_minutes_policy.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>

#include <algorithm>

namespace OpenMeeting {
namespace {

constexpr int kMaxPromptTranscriptChars = 24000;

QStringList collectDistinctParticipants(
    const QVector<MeetingTranscriptItem> &entries,
    const QStringList &knownParticipants) {
    QSet<QString> seen;
    QStringList result;
    auto appendUnique = [&](const QString &raw) {
        const QString clean = raw.trimmed();
        if (clean.isEmpty()) {
            return;
        }
        const QString key = clean.toLower();
        if (!seen.contains(key)) {
            seen.insert(key);
            result.push_back(clean);
        }
    };
    for (const QString &name : knownParticipants) {
        appendUnique(name);
    }
    for (const auto &entry : entries) {
        QString speaker = entry.speakerName.trimmed();
        if (speaker.isEmpty()) {
            speaker = entry.speakerIdentity.trimmed();
        }
        appendUnique(speaker);
    }
    return result;
}

void computeTimeBounds(
    const QVector<MeetingTranscriptItem> &entries,
    qint64 &outStartMs,
    qint64 &outEndMs) {
    outStartMs = 0;
    outEndMs = 0;
    for (const auto &entry : entries) {
        if (entry.timestampMs <= 0) {
            continue;
        }
        if (outStartMs == 0 || entry.timestampMs < outStartMs) {
            outStartMs = entry.timestampMs;
        }
        if (entry.timestampMs > outEndMs) {
            outEndMs = entry.timestampMs;
        }
    }
}

QString preferredSegmentText(const MeetingTranscriptItem &item) {
    const QString source = item.sourceText.trimmed();
    const QString text = item.text.trimmed();
    if (!source.isEmpty() && !text.isEmpty() && source != text) {
        return source;
    }
    return text.isEmpty() ? source : text;
}

QString stripMarkdownCodeFence(const QString &raw) {
    QString text = raw.trimmed();
    if (!text.startsWith(QStringLiteral("```"))) {
        return text;
    }
    const int firstNewline = text.indexOf(QLatin1Char('\n'));
    if (firstNewline >= 0) {
        text = text.mid(firstNewline + 1);
    }
    if (text.endsWith(QStringLiteral("```"))) {
        text.chop(3);
    }
    return text.trimmed();
}

QString formatBoundedTranscriptForPrompt(const QVector<MeetingTranscriptItem> &entries) {
    QStringList lines;
    lines.reserve(entries.size());
    for (const auto &item : entries) {
        const QString body = preferredSegmentText(item);
        if (body.isEmpty()) {
            continue;
        }
        const QString timeStr = item.timestampMs > 0
            ? QDateTime::fromMSecsSinceEpoch(item.timestampMs).toString(QStringLiteral("HH:mm:ss"))
            : QStringLiteral("--:--:--");
        QString speaker = item.speakerName.trimmed();
        if (speaker.isEmpty()) {
            speaker = item.speakerIdentity.trimmed().isEmpty()
                ? QStringLiteral("Participant")
                : item.speakerIdentity.trimmed();
        }
        QString line = QStringLiteral("[%1] %2: %3").arg(timeStr, speaker, body);
        if (item.isTranslated && !item.text.trimmed().isEmpty() &&
            !item.sourceText.trimmed().isEmpty() && item.text.trimmed() != item.sourceText.trimmed()) {
            line += QStringLiteral(" (%1)").arg(item.text.trimmed());
        }
        lines.push_back(line);
    }

    QString combined = lines.join(QLatin1Char('\n'));
    if (combined.size() <= kMaxPromptTranscriptChars) {
        return combined;
    }
    // Keep the most recent portion within character cap, aligned on line boundary.
    QString tail = combined.right(kMaxPromptTranscriptChars);
    const int nl = tail.indexOf(QLatin1Char('\n'));
    if (nl >= 0 && nl + 1 < tail.size()) {
        tail = tail.mid(nl + 1);
    }
    return QStringLiteral("[... earlier transcript omitted for length ...]\n") + tail;
}

QString buildMinutesSystemPrompt() {
    return QStringLiteral(
        "You are an expert meeting minutes assistant. Given a multi-speaker meeting transcript, "
        "produce concise, accurate structured minutes in the primary language of the conversation.\n"
        "Respond ONLY with a single JSON object (no surrounding prose) using this exact schema:\n"
        "{\n"
        "  \"summary\": \"2-4 sentence overview of the meeting purpose and outcomes\",\n"
        "  \"key_points\": [\"concise topic or discussion point\"],\n"
        "  \"decisions\": [\"concrete agreement or decision made, omit speculative items\"],\n"
        "  \"action_items\": [\n"
        "    {\"task\": \"clear action description\", \"owner\": \"person name or empty\", \"deadline\": \"time if stated or empty\"}\n"
        "  ]\n"
        "}\n"
        "For each key point, decision and task, prefix the text with the exact [HH:mm:ss] of its supporting transcript line when available. Omit unsupported timestamps. Do not invent speakers, facts, or deadlines not supported by the transcript.");
}

} // namespace

MeetingMinutesService::MeetingMinutesService(
    AgentCoordinator *agentCoordinator,
    std::unique_ptr<IAgentTransport> transport,
    QObject *parent)
    : QObject(parent)
    , _agentCoordinator(agentCoordinator)
    , _transport(transport ? std::move(transport) : std::make_unique<OpenAiCompatibleTransport>()) {}

MeetingMinutesService::~MeetingMinutesService() {
    cancel();
}

void MeetingMinutesService::cancel() {
    ++_generation;
    const bool wasGenerating = (_activeHandle != nullptr);
    if (_activeHandle) {
        _activeHandle->disconnect(this);
        _activeHandle->cancel();
        _activeHandle->deleteLater();
        _activeHandle.clear();
    }
    if (wasGenerating) {
        emit generatingChanged(false);
    }
}

bool MeetingMinutesService::generateMinutes(
    const QString &meetingId,
    const QString &meetingTitle,
    const QVector<MeetingTranscriptItem> &entries,
    const QStringList &participants,
    bool encryptedMeeting,
    bool allowLocalFallback) {
    return generateMinutes(
        meetingId,
        meetingTitle,
        entries,
        participants,
        encryptedMeeting ? MinutesEncryptionPolicy::Encrypted : MinutesEncryptionPolicy::Unencrypted,
        allowLocalFallback);
}

bool MeetingMinutesService::generateMinutes(
    const QString &meetingId,
    const QString &meetingTitle,
    const QVector<MeetingTranscriptItem> &entries,
    const QStringList &participants,
    MinutesEncryptionPolicy encryptionPolicy,
    bool allowLocalFallback) {
    cancel();

    QVector<MeetingTranscriptItem> usable;
    usable.reserve(entries.size());
    for (const auto &entry : entries) {
        if (!preferredSegmentText(entry).isEmpty()) {
            usable.push_back(entry);
        }
    }
    if (usable.isEmpty()) {
        emit generationFailed(QCoreApplication::translate(
            "MeetingUI", "No transcript entries available to generate minutes."));
        return false;
    }

    const QStringList mergedParticipants = collectDistinctParticipants(usable, participants);
    qint64 startMs = 0;
    qint64 endMs = 0;
    computeTimeBounds(usable, startMs, endMs);

    if (encryptionPolicy == MinutesEncryptionPolicy::UnknownForceLocal) {
        if (allowLocalFallback) {
            MeetingMinutesDocument doc = buildExtractiveMinutes(
                meetingId, meetingTitle, usable, mergedParticipants);
            emit minutesGenerated(doc);
            return true;
        }
        emit generationFailed(QCoreApplication::translate(
            "MeetingUI",
            "Meeting encryption policy is unknown: cloud AI upload is blocked; only local summary is permitted."));
        return false;
    }

    bool e2eeAuthorized = false;
    if (_agentCoordinator &&
        _agentCoordinator->isEncryptedMeeting() &&
        _agentCoordinator->isE2eeContextAuthorized()) {
        const auto *attached = _agentCoordinator->attachedMeeting();
        const QString activeMeetingId = attached ? attached->currentMeetingId().trimmed() : QString();
        e2eeAuthorized = !activeMeetingId.isEmpty() && activeMeetingId == meetingId.trimmed();
    }
    if (encryptionPolicy == MinutesEncryptionPolicy::Encrypted && !e2eeAuthorized) {
        if (allowLocalFallback) {
            MeetingMinutesDocument doc = buildExtractiveMinutes(
                meetingId, meetingTitle, usable, mergedParticipants);
            emit minutesGenerated(doc);
            return true;
        }
        emit generationFailed(QCoreApplication::translate(
            "MeetingUI",
            "End-to-end encrypted meeting: authorize AI context sharing before uploading transcript."));
        return false;
    }

    QString apiKeyError;
    const bool coordinatorReady = _agentCoordinator && _agentCoordinator->isConfigured() && _transport;
    const QString apiKey = coordinatorReady
        ? _agentCoordinator->loadApiKeyForChat(&apiKeyError)
        : QString();
    if (!coordinatorReady || apiKey.trimmed().isEmpty()) {
        if (allowLocalFallback) {
            MeetingMinutesDocument doc = buildExtractiveMinutes(
                meetingId, meetingTitle, usable, mergedParticipants);
            emit minutesGenerated(doc);
            return true;
        }
        emit generationFailed(apiKeyError.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "AI Copilot is not configured.")
            : apiKeyError);
        return false;
    }

    AgentChatRequest req;
    req.profile = _agentCoordinator->profile();
    req.profile.temperature = 0.2;
    req.profile.reasoningEffort = AgentReasoningEffort::Low;
    req.profile.systemPrompt = buildMinutesSystemPrompt();
    req.apiKey = apiKey;
    req.mode = AgentChatMode::Ask;
    req.stream = true;

    AgentChatMessage userMsg;
    userMsg.id = QStringLiteral("minutes_%1").arg(QDateTime::currentMSecsSinceEpoch());
    userMsg.role = AgentChatMessage::Role::User;
    const QString headerTitle = meetingTitle.trimmed().isEmpty()
        ? meetingId.trimmed()
        : meetingTitle.trimmed();
    userMsg.content = QStringLiteral("Meeting: %1\nParticipants: %2\n\nTranscript:\n%3")
        .arg(headerTitle,
             mergedParticipants.join(QStringLiteral(", ")),
             formatBoundedTranscriptForPrompt(usable));
    req.messages.push_back(std::move(userMsg));

    QPointer<AgentRequestHandle> handle = _transport->sendChat(req, this);
    if (!handle) {
        if (allowLocalFallback) {
            emit minutesGenerated(buildExtractiveMinutes(
                meetingId, meetingTitle, usable, mergedParticipants));
            return true;
        }
        emit generationFailed(QCoreApplication::translate(
            "MeetingUI", "Unable to start AI minutes request."));
        return false;
    }

    const quint64 gen = _generation;
    const QString modelName = req.profile.model;
    _activeHandle = handle;
    emit generatingChanged(true);

    constexpr qsizetype kMaxStreamingAccumulatedChars = 2 * 1024 * 1024;
    auto accumulated = std::make_shared<QString>();
    auto overflowed = std::make_shared<bool>(false);
    auto completed = std::make_shared<bool>(false);
    const QPointer<MeetingMinutesService> self(this);
    auto finishRequest = [self, gen, handle, accumulated, overflowed, completed,
                          meetingId, meetingTitle, usable, mergedParticipants,
                          startMs, endMs, modelName, allowLocalFallback](
                             bool success, const QString &safeError) {
        if (*completed) {
            return;
        }
        *completed = true;
        if (!self) {
            return;
        }
        if (self->_activeHandle == handle) {
            self->_activeHandle.clear();
        }
        if (handle) {
            handle->deleteLater();
        }
        if (gen != self->_generation) {
            return;
        }
        emit self->generatingChanged(false);

        MeetingMinutesDocument parsed;
        if (success && !*overflowed && parseMinutesJson(*accumulated, &parsed)) {
            parsed.meetingId = meetingId.trimmed();
            parsed.meetingTitle = meetingTitle.trimmed();
            parsed.generatedAtMs = QDateTime::currentMSecsSinceEpoch();
            parsed.meetingStartedAtMs = startMs;
            parsed.meetingEndedAtMs = endMs;
            parsed.participants = mergedParticipants;
            parsed.generatorModel = modelName;
            parsed.isAiGenerated = true;
            emit self->minutesGenerated(parsed);
            return;
        }

        const QString err = *overflowed
            ? QCoreApplication::translate(
                "MeetingUI", "AI minutes response exceeded the 2 MiB streaming size limit.")
            : (!safeError.trimmed().isEmpty()
                ? safeError.trimmed()
                : QCoreApplication::translate("MeetingUI", "AI minutes generation did not return structured content."));
        emit self->generationFailed(err);
        if (allowLocalFallback) {
            emit self->minutesGenerated(buildExtractiveMinutes(
                meetingId, meetingTitle, usable, mergedParticipants));
        }
    };
    connect(handle, &AgentRequestHandle::deltaReceived, this,
        [handle, accumulated, overflowed, completed, finishRequest, kMaxStreamingAccumulatedChars](
            const AgentStreamDelta &delta) {
            if (*overflowed || *completed || delta.textDelta.isEmpty()) {
                return;
            }
            if (delta.textDelta.size() > kMaxStreamingAccumulatedChars - accumulated->size()) {
                *overflowed = true;
                QString{}.swap(*accumulated);
                if (handle) {
                    handle->cancel();
                }
                if (!*completed) {
                    finishRequest(false, QString());
                }
                return;
            }
            accumulated->append(delta.textDelta);
        });
    connect(handle, &AgentRequestHandle::finished, this, finishRequest);
    return true;
}

MeetingMinutesDocument MeetingMinutesService::buildExtractiveMinutes(
    const QString &meetingId,
    const QString &meetingTitle,
    const QVector<MeetingTranscriptItem> &entries,
    const QStringList &knownParticipants) {
    MeetingMinutesDocument doc;
    doc.meetingId = meetingId.trimmed();
    doc.meetingTitle = meetingTitle.trimmed();
    doc.generatedAtMs = QDateTime::currentMSecsSinceEpoch();
    doc.isAiGenerated = false;
    doc.generatorModel = QStringLiteral("local-extractive");
    doc.participants = collectDistinctParticipants(entries, knownParticipants);
    computeTimeBounds(entries, doc.meetingStartedAtMs, doc.meetingEndedAtMs);

    std::vector<cohavora::minutes::Line> lines;
    lines.reserve(entries.size());
    std::vector<qint64> sourceTimes;
    sourceTimes.reserve(entries.size());
    for (const auto &entry : entries) {
        const QString text = preferredSegmentText(entry);
        if (text.isEmpty()) {
            continue;
        }
        QString speaker = entry.speakerName.trimmed();
        if (speaker.isEmpty()) {
            speaker = entry.speakerIdentity.trimmed();
        }
        sourceTimes.push_back(entry.timestampMs);
        lines.push_back({speaker.toStdString(), text.toStdString(), entry.isFinal, true});
    }
    const auto selected = cohavora::minutes::Extract(lines);
    const auto sourcePrefix = [&](std::size_t index) {
        const auto ms = sourceTimes[index];
        return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("[HH:mm:ss] "))
                      : QString{};
    };
    const auto formatted = [&](std::size_t index) {
        const auto& line = lines[index];
        const auto text = QString::fromStdString(line.text);
        return sourcePrefix(index) + (line.speaker.empty() ? text : QStringLiteral("%1: %2").arg(QString::fromStdString(line.speaker), text));
    };
    for (const auto index : selected.highlights) doc.keyPoints.push_back(formatted(index));
    for (const auto index : selected.decisions) doc.decisions.push_back(formatted(index));
    for (const auto index : selected.tasks) {
        const auto& line = lines[index];
        doc.actionItems.push_back({sourcePrefix(index) + QString::fromStdString(line.text), QString::fromStdString(line.speaker), {}, false});
    }

    int durationMins = 0;
    if (doc.meetingEndedAtMs > doc.meetingStartedAtMs) {
        durationMins = static_cast<int>(std::max<qint64>(
            1, (doc.meetingEndedAtMs - doc.meetingStartedAtMs + 59999) / 60000));
    }
    doc.summary = QCoreApplication::translate(
        "MeetingUI",
        "Captured %1 transcript segment(s) across %2 participant(s)%3.")
        .arg(static_cast<qlonglong>(lines.size()))
        .arg(doc.participants.size())
        .arg(durationMins > 0
            ? QCoreApplication::translate("MeetingUI", " (%1 min)").arg(durationMins)
            : QString());
    return doc;
}

bool MeetingMinutesService::parseMinutesJson(
    const QString &rawResponse,
    MeetingMinutesDocument *outDoc) {
    if (!outDoc) {
        return false;
    }
    const QString clean = stripMarkdownCodeFence(rawResponse);
    if (clean.isEmpty()) {
        return false;
    }

    int start = clean.indexOf(QLatin1Char('{'));
    int end = clean.lastIndexOf(QLatin1Char('}'));
    if (start >= 0 && end > start) {
        QJsonParseError err;
        const QJsonDocument jdoc = QJsonDocument::fromJson(clean.mid(start, end - start + 1).toUtf8(), &err);
        if (err.error == QJsonParseError::NoError && jdoc.isObject()) {
            const QJsonObject obj = jdoc.object();
            MeetingMinutesDocument doc;
            doc.summary = obj.value(QStringLiteral("summary")).toString().trimmed();

            auto readStringArray = [&](const QString &k1, const QString &k2) {
                QStringList out;
                const QJsonArray arr = obj.contains(k1)
                    ? obj.value(k1).toArray()
                    : obj.value(k2).toArray();
                for (const QJsonValue &v : arr) {
                    const QString s = v.toString().trimmed();
                    if (!s.isEmpty()) {
                        out.push_back(s);
                    }
                }
                return out;
            };

            doc.keyPoints = readStringArray(QStringLiteral("key_points"), QStringLiteral("keyPoints"));
            doc.decisions = readStringArray(QStringLiteral("decisions"), QStringLiteral("decisions"));

            const QJsonArray actionsArr = obj.contains(QStringLiteral("action_items"))
                ? obj.value(QStringLiteral("action_items")).toArray()
                : obj.value(QStringLiteral("actionItems")).toArray();
            for (const QJsonValue &v : actionsArr) {
                if (v.isString()) {
                    const QString t = v.toString().trimmed();
                    if (!t.isEmpty()) {
                        doc.actionItems.push_back({t, QString(), QString(), false});
                    }
                    continue;
                }
                if (!v.isObject()) {
                    continue;
                }
                const QJsonObject ao = v.toObject();
                MeetingMinutesActionItem act;
                act.task = ao.value(QStringLiteral("task")).toString().trimmed();
                if (act.task.isEmpty()) {
                    act.task = ao.value(QStringLiteral("description")).toString().trimmed();
                }
                act.owner = ao.value(QStringLiteral("owner")).toString().trimmed();
                act.deadline = ao.value(QStringLiteral("deadline")).toString().trimmed();
                act.completed = ao.value(QStringLiteral("completed")).toBool(false);
                if (!act.task.isEmpty()) {
                    doc.actionItems.push_back(std::move(act));
                }
            }

            if (!doc.isEmpty()) {
                *outDoc = std::move(doc);
                return true;
            }
        }
    }

    // Fallback when model returned formatted Markdown/text instead of JSON.
    MeetingMinutesDocument doc;
    doc.summary = clean.left(400);
    doc.rawMarkdown = clean;
    *outDoc = std::move(doc);
    return true;
}

} // namespace OpenMeeting
