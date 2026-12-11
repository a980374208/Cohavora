// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include <cstdint>
#include <optional>

namespace OpenMeeting {

struct MeetingTranscriptItem {
    QString segmentId;
    QString senderIdentity;
    QString speakerIdentity;
    QString speakerName;
    QString trackSid;
    QString text;
    QString sourceText;
    QString sourceLanguage;
    QString language;
    qint64 timestampMs = 0;
    bool isFinal = false;
    bool isLocalSpeaker = false;
    bool isAgentGenerated = false;
    bool isTranslated = false;
    bool isLocalTranslator = false;
};

struct MeetingMinutesActionItem {
    QString task;
    QString owner;
    QString deadline;
    bool completed = false;
};

struct MeetingMinutesDocument {
    QString meetingId;
    QString meetingTitle;
    qint64 generatedAtMs = 0;
    qint64 meetingStartedAtMs = 0;
    qint64 meetingEndedAtMs = 0;
    QStringList participants;
    QString summary;
    QStringList keyPoints;
    QStringList decisions;
    QVector<MeetingMinutesActionItem> actionItems;
    QString rawMarkdown;
    QString generatorModel;
    bool isAiGenerated = false;

    [[nodiscard]] bool isEmpty() const {
        return summary.trimmed().isEmpty() &&
            keyPoints.isEmpty() &&
            decisions.isEmpty() &&
            actionItems.isEmpty() &&
            rawMarkdown.trimmed().isEmpty();
    }

    [[nodiscard]] QString toMarkdown() const {
        if (!rawMarkdown.trimmed().isEmpty()) {
            return rawMarkdown.trimmed() + QLatin1Char('\n');
        }
        QStringList lines;
        const QString cleanTitle = meetingTitle.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Meeting Minutes")
            : meetingTitle.trimmed();
        lines.push_back(QStringLiteral("# %1").arg(cleanTitle));
        if (!meetingId.trimmed().isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "- Meeting ID: `%1`")
                .arg(meetingId.trimmed()));
        }
        if (generatedAtMs > 0) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "- Generated: %1")
                .arg(QDateTime::fromMSecsSinceEpoch(generatedAtMs)
                    .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
        }
        if (!participants.isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "- Participants: %1")
                .arg(participants.join(QStringLiteral(", "))));
        }
        if (!generatorModel.trimmed().isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "- Source: %1")
                .arg(isAiGenerated
                    ? QCoreApplication::translate("MeetingUI", "AI (%1)").arg(generatorModel.trimmed())
                    : QCoreApplication::translate("MeetingUI", "Local Extractive Summary")));
        }
        lines.push_back(QString());

        if (!summary.trimmed().isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "## Overview"));
            lines.push_back(summary.trimmed());
            lines.push_back(QString());
        }
        if (!keyPoints.isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "## Key Points"));
            for (const QString &pt : keyPoints) {
                const QString trimmed = pt.trimmed();
                if (!trimmed.isEmpty()) {
                    lines.push_back(QStringLiteral("- %1").arg(trimmed));
                }
            }
            lines.push_back(QString());
        }
        if (!decisions.isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "## Decisions"));
            for (const QString &dec : decisions) {
                const QString trimmed = dec.trimmed();
                if (!trimmed.isEmpty()) {
                    lines.push_back(QStringLiteral("- %1").arg(trimmed));
                }
            }
            lines.push_back(QString());
        }
        if (!actionItems.isEmpty()) {
            lines.push_back(QCoreApplication::translate("MeetingUI", "## Action Items"));
            for (const auto &act : actionItems) {
                const QString task = act.task.trimmed();
                if (task.isEmpty()) {
                    continue;
                }
                const QString check = act.completed ? QStringLiteral("x") : QStringLiteral(" ");
                QString row = QStringLiteral("- [%1] %2").arg(check, task);
                if (!act.owner.trimmed().isEmpty()) {
                    row += QStringLiteral(" — %1").arg(act.owner.trimmed());
                }
                if (!act.deadline.trimmed().isEmpty()) {
                    row += QStringLiteral(" (%1)").arg(act.deadline.trimmed());
                }
                lines.push_back(row);
            }
            lines.push_back(QString());
        }
        return lines.join(QLatin1Char('\n')).trimmed() + QLatin1Char('\n');
    }
};

struct MeetingTranscriptArchive {
    int schemaVersion = 1;
    QString meetingId;
    QString meetingTitle;
    qint64 updatedAtMs = 0;
    std::optional<bool> e2eeRequired;
    QVector<MeetingTranscriptItem> entries;
    MeetingMinutesDocument minutes;

    [[nodiscard]] bool isEmpty() const {
        return entries.isEmpty() && minutes.isEmpty();
    }
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::MeetingTranscriptItem)
Q_DECLARE_METATYPE(OpenMeeting::MeetingMinutesDocument)
Q_DECLARE_METATYPE(OpenMeeting::MeetingTranscriptArchive)
