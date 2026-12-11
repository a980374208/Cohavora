// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_transcript_store.h"

#include "src/core/service_account_scope.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include "bounded_meeting_archive.h"
#include <QtCore/QStandardPaths>
#include <QtCore/QStringList>

#include <algorithm>

namespace OpenMeeting {
namespace {

constexpr int kTranscriptStorageSchemaVersion = 1;
constexpr qint64 kMaxArchiveFileBytes = 8LL * 1024 * 1024;
constexpr int kMaxPersistedTranscriptEntries = 5000;

qint64 readInt64(const QJsonObject &obj, const QString &key, qint64 fallback = 0) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) {
        return fallback;
    }
    bool ok = false;
    const qint64 res = v.toVariant().toLongLong(&ok);
    return ok ? res : static_cast<qint64>(v.toDouble(static_cast<double>(fallback)));
}

QString sanitizePathSegment(const QString &raw, const QString &fallbackPrefix) {
    const QString trimmed = raw.trimmed();
    QString safe;
    safe.reserve(trimmed.size());
    bool allSafe = !trimmed.isEmpty();
    for (const QChar ch : trimmed) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
            (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
            ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            safe.append(ch);
        } else {
            allSafe = false;
            break;
        }
        if (safe.size() >= 64) {
            allSafe = false;
            break;
        }
    }
    if (allSafe && !safe.isEmpty()) {
        return safe;
    }
    if (trimmed.isEmpty()) {
        return fallbackPrefix;
    }
    const QByteArray hash = QCryptographicHash::hash(trimmed.toUtf8(), QCryptographicHash::Sha256).toHex();
    return fallbackPrefix + QLatin1Char('_') + QString::fromLatin1(hash.left(32));
}

QJsonObject serializeTranscriptItem(const MeetingTranscriptItem &item) {
    QJsonObject obj;
    if (!item.segmentId.isEmpty()) obj.insert(QStringLiteral("segmentId"), item.segmentId);
    if (!item.senderIdentity.isEmpty()) obj.insert(QStringLiteral("senderIdentity"), item.senderIdentity);
    if (!item.speakerIdentity.isEmpty()) obj.insert(QStringLiteral("speakerIdentity"), item.speakerIdentity);
    if (!item.speakerName.isEmpty()) obj.insert(QStringLiteral("speakerName"), item.speakerName);
    if (!item.trackSid.isEmpty()) obj.insert(QStringLiteral("trackSid"), item.trackSid);
    if (!item.text.isEmpty()) obj.insert(QStringLiteral("text"), item.text);
    if (!item.sourceText.isEmpty()) obj.insert(QStringLiteral("sourceText"), item.sourceText);
    if (!item.sourceLanguage.isEmpty()) obj.insert(QStringLiteral("sourceLanguage"), item.sourceLanguage);
    if (!item.language.isEmpty()) obj.insert(QStringLiteral("language"), item.language);
    obj.insert(QStringLiteral("timestampMs"), item.timestampMs);
    obj.insert(QStringLiteral("isFinal"), item.isFinal);
    if (item.isLocalSpeaker) obj.insert(QStringLiteral("isLocalSpeaker"), true);
    if (item.isAgentGenerated) obj.insert(QStringLiteral("isAgentGenerated"), true);
    if (item.isTranslated) obj.insert(QStringLiteral("isTranslated"), true);
    if (item.isLocalTranslator) obj.insert(QStringLiteral("isLocalTranslator"), true);
    return obj;
}

bool deserializeTranscriptItem(const QJsonObject &obj, MeetingTranscriptItem &out) {
    out = MeetingTranscriptItem{};
    out.segmentId = obj.value(QStringLiteral("segmentId")).toString();
    out.senderIdentity = obj.value(QStringLiteral("senderIdentity")).toString();
    out.speakerIdentity = obj.value(QStringLiteral("speakerIdentity")).toString();
    out.speakerName = obj.value(QStringLiteral("speakerName")).toString();
    out.trackSid = obj.value(QStringLiteral("trackSid")).toString();
    out.text = obj.value(QStringLiteral("text")).toString();
    out.sourceText = obj.value(QStringLiteral("sourceText")).toString();
    out.sourceLanguage = obj.value(QStringLiteral("sourceLanguage")).toString();
    out.language = obj.value(QStringLiteral("language")).toString();
    out.timestampMs = readInt64(obj, QStringLiteral("timestampMs"));
    out.isFinal = obj.value(QStringLiteral("isFinal")).toBool(true);
    out.isLocalSpeaker = obj.value(QStringLiteral("isLocalSpeaker")).toBool(false);
    out.isAgentGenerated = obj.value(QStringLiteral("isAgentGenerated")).toBool(false);
    out.isTranslated = obj.value(QStringLiteral("isTranslated")).toBool(false);
    out.isLocalTranslator = obj.value(QStringLiteral("isLocalTranslator")).toBool(false);
    return !out.text.trimmed().isEmpty() || !out.sourceText.trimmed().isEmpty();
}

QJsonObject serializeMinutes(const MeetingMinutesDocument &minutes) {
    QJsonObject obj;
    if (!minutes.meetingId.isEmpty()) obj.insert(QStringLiteral("meetingId"), minutes.meetingId);
    if (!minutes.meetingTitle.isEmpty()) obj.insert(QStringLiteral("meetingTitle"), minutes.meetingTitle);
    if (minutes.generatedAtMs > 0) obj.insert(QStringLiteral("generatedAtMs"), minutes.generatedAtMs);
    if (minutes.meetingStartedAtMs > 0) obj.insert(QStringLiteral("meetingStartedAtMs"), minutes.meetingStartedAtMs);
    if (minutes.meetingEndedAtMs > 0) obj.insert(QStringLiteral("meetingEndedAtMs"), minutes.meetingEndedAtMs);
    if (!minutes.participants.isEmpty()) {
        QJsonArray pArr;
        for (const QString &p : minutes.participants) {
            if (!p.trimmed().isEmpty()) {
                pArr.append(p.trimmed());
            }
        }
        obj.insert(QStringLiteral("participants"), pArr);
    }
    if (!minutes.summary.isEmpty()) obj.insert(QStringLiteral("summary"), minutes.summary);
    if (!minutes.keyPoints.isEmpty()) {
        QJsonArray kpArr;
        for (const QString &kp : minutes.keyPoints) {
            if (!kp.trimmed().isEmpty()) {
                kpArr.append(kp.trimmed());
            }
        }
        obj.insert(QStringLiteral("keyPoints"), kpArr);
    }
    if (!minutes.decisions.isEmpty()) {
        QJsonArray dArr;
        for (const QString &dec : minutes.decisions) {
            if (!dec.trimmed().isEmpty()) {
                dArr.append(dec.trimmed());
            }
        }
        obj.insert(QStringLiteral("decisions"), dArr);
    }
    if (!minutes.actionItems.isEmpty()) {
        QJsonArray aArr;
        for (const auto &act : minutes.actionItems) {
            if (act.task.trimmed().isEmpty()) {
                continue;
            }
            QJsonObject aObj;
            aObj.insert(QStringLiteral("task"), act.task.trimmed());
            if (!act.owner.trimmed().isEmpty()) aObj.insert(QStringLiteral("owner"), act.owner.trimmed());
            if (!act.deadline.trimmed().isEmpty()) aObj.insert(QStringLiteral("deadline"), act.deadline.trimmed());
            if (act.completed) aObj.insert(QStringLiteral("completed"), true);
            aArr.append(aObj);
        }
        obj.insert(QStringLiteral("actionItems"), aArr);
    }
    if (!minutes.rawMarkdown.isEmpty()) obj.insert(QStringLiteral("rawMarkdown"), minutes.rawMarkdown);
    if (!minutes.generatorModel.isEmpty()) obj.insert(QStringLiteral("generatorModel"), minutes.generatorModel);
    if (minutes.isAiGenerated) obj.insert(QStringLiteral("isAiGenerated"), true);
    return obj;
}

MeetingMinutesDocument deserializeMinutes(const QJsonObject &obj) {
    MeetingMinutesDocument m;
    m.meetingId = obj.value(QStringLiteral("meetingId")).toString();
    m.meetingTitle = obj.value(QStringLiteral("meetingTitle")).toString();
    m.generatedAtMs = readInt64(obj, QStringLiteral("generatedAtMs"));
    m.meetingStartedAtMs = readInt64(obj, QStringLiteral("meetingStartedAtMs"));
    m.meetingEndedAtMs = readInt64(obj, QStringLiteral("meetingEndedAtMs"));
    for (const QJsonValue &v : obj.value(QStringLiteral("participants")).toArray()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) {
            m.participants.push_back(s);
        }
    }
    m.summary = obj.value(QStringLiteral("summary")).toString();
    for (const QJsonValue &v : obj.value(QStringLiteral("keyPoints")).toArray()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) {
            m.keyPoints.push_back(s);
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("decisions")).toArray()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) {
            m.decisions.push_back(s);
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("actionItems")).toArray()) {
        if (!v.isObject()) {
            continue;
        }
        const QJsonObject ao = v.toObject();
        MeetingMinutesActionItem item;
        item.task = ao.value(QStringLiteral("task")).toString().trimmed();
        item.owner = ao.value(QStringLiteral("owner")).toString().trimmed();
        item.deadline = ao.value(QStringLiteral("deadline")).toString().trimmed();
        item.completed = ao.value(QStringLiteral("completed")).toBool(false);
        if (!item.task.isEmpty()) {
            m.actionItems.push_back(std::move(item));
        }
    }
    m.rawMarkdown = obj.value(QStringLiteral("rawMarkdown")).toString();
    m.generatorModel = obj.value(QStringLiteral("generatorModel")).toString();
    m.isAiGenerated = obj.value(QStringLiteral("isAiGenerated")).toBool(false);
    return m;
}

} // namespace

MeetingTranscriptStore::MeetingTranscriptStore(QString baseDirectory)
    : _baseDirectory(std::move(baseDirectory)) {
    if (_baseDirectory.trimmed().isEmpty()) {
        _baseDirectory = resolveBaseDirectory();
    }
}

QString MeetingTranscriptStore::resolveBaseDirectory() {
    if (!qEnvironmentVariableIsEmpty("LIVEKIT_UIA_DATA_ROOT")) {
        const QString uiaRoot = qEnvironmentVariable("LIVEKIT_UIA_DATA_ROOT").trimmed();
        if (!uiaRoot.isEmpty()) {
            return QDir(uiaRoot).filePath(QStringLiteral("meeting_transcripts"));
        }
    }
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData).filePath(QStringLiteral("meeting_transcripts"));
}

QString MeetingTranscriptStore::accountScopeKey(
    bool loggedIn, const QString &userId, const QString &serviceUrl) {
    return localServiceAccountScopeKey(loggedIn, userId, serviceUrl);
}

QString MeetingTranscriptStore::archiveFilePath(
    const QString &accountScope, const QString &meetingId) const {
    const QString safeScope = sanitizePathSegment(accountScope, QStringLiteral("anonymous"));
    const QString safeMeeting = sanitizePathSegment(meetingId, QStringLiteral("meeting"));
    return QDir(QDir(_baseDirectory).filePath(safeScope)).filePath(safeMeeting + QStringLiteral(".json"));
}

bool MeetingTranscriptStore::hasArchive(
    const QString &accountScope, const QString &meetingId) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    const QFileInfo fi(archiveFilePath(accountScope, meetingId));
    return fi.exists() && fi.isFile() && fi.size() > 0 && fi.size() <= kMaxArchiveFileBytes;
}

MeetingTranscriptArchive MeetingTranscriptStore::loadArchive(
    const QString &accountScope, const QString &meetingId) const {
    MeetingTranscriptArchive result;
    if (meetingId.trimmed().isEmpty()) {
        return result;
    }
    QFile file(archiveFilePath(accountScope, meetingId));
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return result;
    }
    if (file.size() <= 0 || file.size() > kMaxArchiveFileBytes) {
        return result;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return result;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("version")).toInt() != kTranscriptStorageSchemaVersion) {
        return result;
    }

    result.schemaVersion = kTranscriptStorageSchemaVersion;
    result.meetingId = root.value(QStringLiteral("meetingId")).toString();
    result.meetingTitle = root.value(QStringLiteral("meetingTitle")).toString();
    result.updatedAtMs = readInt64(root, QStringLiteral("updatedAtMs"));
    const QJsonValue e2eeVal = root.value(QStringLiteral("e2eeRequired"));
    if (e2eeVal.isBool()) {
        result.e2eeRequired = e2eeVal.toBool();
    } else {
        result.e2eeRequired = std::nullopt;
    }

    const QJsonArray arr = root.value(QStringLiteral("entries")).toArray();
    result.entries.reserve(std::min(arr.size(), kMaxPersistedTranscriptEntries));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        MeetingTranscriptItem item;
        if (deserializeTranscriptItem(val.toObject(), item)) {
            result.entries.push_back(std::move(item));
            if (result.entries.size() >= kMaxPersistedTranscriptEntries) {
                break;
            }
        }
    }

    if (root.value(QStringLiteral("minutes")).isObject()) {
        result.minutes = deserializeMinutes(root.value(QStringLiteral("minutes")).toObject());
    }
    return result;
}

bool MeetingTranscriptStore::saveArchive(
    const QString &accountScope,
    const QString &meetingId,
    const MeetingTranscriptArchive &archive) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    QVector<MeetingTranscriptItem> persistable;
    persistable.reserve(archive.entries.size());
    for (const auto &entry : archive.entries) {
        if (!entry.text.trimmed().isEmpty() || !entry.sourceText.trimmed().isEmpty()) {
            persistable.push_back(entry);
        }
    }
    if (persistable.size() > kMaxPersistedTranscriptEntries) {
        persistable.erase(persistable.begin(), persistable.end() - kMaxPersistedTranscriptEntries);
    }

    const QString path = archiveFilePath(accountScope, meetingId);
    const QFileInfo fi(path);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }

    QJsonArray array;
    for (const auto &entry : persistable) {
        array.append(serializeTranscriptItem(entry));
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QJsonObject root;
    root.insert(QStringLiteral("version"), kTranscriptStorageSchemaVersion);
    root.insert(QStringLiteral("meetingId"), meetingId.trimmed());
    if (!archive.meetingTitle.trimmed().isEmpty()) {
        root.insert(QStringLiteral("meetingTitle"), archive.meetingTitle.trimmed());
    }
    root.insert(QStringLiteral("updatedAtMs"), archive.updatedAtMs > 0 ? archive.updatedAtMs : nowMs);
    if (archive.e2eeRequired.has_value()) {
        root.insert(QStringLiteral("e2eeRequired"), *archive.e2eeRequired);
    }
    root.insert(QStringLiteral("entries"), array);
    if (!archive.minutes.isEmpty()) {
        root.insert(QStringLiteral("minutes"), serializeMinutes(archive.minutes));
    }

    return saveBoundedMeetingArchive(path, root, QStringLiteral("entries"), kMaxArchiveFileBytes);
}

bool MeetingTranscriptStore::saveMinutes(
    const QString &accountScope,
    const QString &meetingId,
    const MeetingMinutesDocument &minutes) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    MeetingTranscriptArchive archive = loadArchive(accountScope, meetingId);
    archive.schemaVersion = kTranscriptStorageSchemaVersion;
    archive.meetingId = meetingId.trimmed();
    if (archive.meetingTitle.trimmed().isEmpty() && !minutes.meetingTitle.trimmed().isEmpty()) {
        archive.meetingTitle = minutes.meetingTitle.trimmed();
    }
    archive.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    archive.minutes = minutes;
    if (archive.minutes.meetingId.trimmed().isEmpty()) {
        archive.minutes.meetingId = archive.meetingId;
    }
    if (archive.minutes.meetingTitle.trimmed().isEmpty()) {
        archive.minutes.meetingTitle = archive.meetingTitle;
    }
    return saveArchive(accountScope, meetingId, archive);
}

bool MeetingTranscriptStore::deleteArchive(
    const QString &accountScope, const QString &meetingId) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    const QString path = archiveFilePath(accountScope, meetingId);
    if (!QFile::exists(path)) {
        return true;
    }
    return QFile::remove(path);
}

QString MeetingTranscriptStore::exportTranscriptMarkdown(
    const QString &meetingTitle,
    const QString &meetingId,
    const QVector<MeetingTranscriptItem> &entries) {
    QStringList lines;
    const QString cleanTitle = meetingTitle.trimmed().isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Meeting Transcript")
        : meetingTitle.trimmed();
    lines.push_back(QStringLiteral("# %1").arg(cleanTitle));
    if (!meetingId.trimmed().isEmpty()) {
        lines.push_back(QCoreApplication::translate("MeetingUI", "- Meeting ID: `%1`").arg(meetingId.trimmed()));
    }
    lines.push_back(QCoreApplication::translate("MeetingUI", "- Exported: %1")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    lines.push_back(QString());

    for (const auto &item : entries) {
        const QString text = item.text.trimmed();
        const QString source = item.sourceText.trimmed();
        if (text.isEmpty() && source.isEmpty()) {
            continue;
        }
        const QString timeStr = item.timestampMs > 0
            ? QDateTime::fromMSecsSinceEpoch(item.timestampMs).toString(QStringLiteral("HH:mm:ss"))
            : QStringLiteral("--:--:--");
        QString speaker = item.speakerName.trimmed();
        if (speaker.isEmpty()) {
            speaker = item.speakerIdentity.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Participant")
                : item.speakerIdentity.trimmed();
        }
        QString tag;
        if (item.isAgentGenerated) {
            tag = QStringLiteral(" [AI]");
        } else if (item.isLocalSpeaker) {
            tag = QCoreApplication::translate("MeetingUI", " (Me)");
        }
        const bool hasDistinctTranslation = item.isTranslated &&
            !source.isEmpty() && !text.isEmpty() && source != text;
        if (hasDistinctTranslation) {
            lines.push_back(QStringLiteral("- `[%1]` **%2**%3: %4").arg(timeStr, speaker, tag, source));
            lines.push_back(QStringLiteral("  > %1").arg(text));
        } else {
            const QString body = text.isEmpty() ? source : text;
            lines.push_back(QStringLiteral("- `[%1]` **%2**%3: %4").arg(timeStr, speaker, tag, body));
        }
    }
    return lines.join(QLatin1Char('\n')).trimmed() + QLatin1Char('\n');
}

QString MeetingTranscriptStore::exportFullArchiveMarkdown(
    const MeetingTranscriptArchive &archive) {
    QStringList sections;
    if (!archive.minutes.isEmpty()) {
        sections.push_back(archive.minutes.toMarkdown().trimmed());
    } else {
        const QString cleanTitle = archive.meetingTitle.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Meeting Archive")
            : archive.meetingTitle.trimmed();
        sections.push_back(QStringLiteral("# %1").arg(cleanTitle));
        if (!archive.meetingId.trimmed().isEmpty()) {
            sections.push_back(QCoreApplication::translate("MeetingUI", "- Meeting ID: `%1`")
                .arg(archive.meetingId.trimmed()));
        }
    }
    if (!archive.entries.isEmpty()) {
        sections.push_back(QCoreApplication::translate("MeetingUI", "## Full Transcript"));
        QStringList transcriptLines;
        for (const auto &item : archive.entries) {
            const QString text = item.text.trimmed();
            const QString source = item.sourceText.trimmed();
            if (text.isEmpty() && source.isEmpty()) {
                continue;
            }
            const QString timeStr = item.timestampMs > 0
                ? QDateTime::fromMSecsSinceEpoch(item.timestampMs).toString(QStringLiteral("HH:mm:ss"))
                : QStringLiteral("--:--:--");
            QString speaker = item.speakerName.trimmed();
            if (speaker.isEmpty()) {
                speaker = item.speakerIdentity.trimmed().isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Participant")
                    : item.speakerIdentity.trimmed();
            }
            const bool hasDistinctTranslation = item.isTranslated &&
                !source.isEmpty() && !text.isEmpty() && source != text;
            if (hasDistinctTranslation) {
                transcriptLines.push_back(QStringLiteral("- `[%1]` **%2**: %3").arg(timeStr, speaker, source));
                transcriptLines.push_back(QStringLiteral("  > %1").arg(text));
            } else {
                const QString body = text.isEmpty() ? source : text;
                transcriptLines.push_back(QStringLiteral("- `[%1]` **%2**: %3").arg(timeStr, speaker, body));
            }
        }
        sections.push_back(transcriptLines.join(QLatin1Char('\n')));
    }
    return sections.join(QStringLiteral("\n\n")).trimmed() + QLatin1Char('\n');
}

} // namespace OpenMeeting
