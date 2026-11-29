#pragma once

#include "src/agent/agent_transport.h"
#include "src/core/meeting_transcript_types.h"

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include <memory>

namespace OpenMeeting {

class AgentCoordinator;

/**
 * @brief 基于会议多说话人转写记录异步生成结构化会议纪要（支持本地提取兜底与 E2EE 拦截）。
 */
class MeetingMinutesService final : public QObject {
    Q_OBJECT
public:
    explicit MeetingMinutesService(
        AgentCoordinator *agentCoordinator,
        std::unique_ptr<IAgentTransport> transport = nullptr,
        QObject *parent = nullptr);
    ~MeetingMinutesService() override;

    [[nodiscard]] bool isGenerating() const { return _activeHandle != nullptr; }

    bool generateMinutes(
        const QString &meetingId,
        const QString &meetingTitle,
        const QVector<MeetingTranscriptItem> &entries,
        const QStringList &participants = {},
        bool encryptedMeeting = false,
        bool allowLocalFallback = true);
    void cancel();

    [[nodiscard]] static MeetingMinutesDocument buildExtractiveMinutes(
        const QString &meetingId,
        const QString &meetingTitle,
        const QVector<MeetingTranscriptItem> &entries,
        const QStringList &knownParticipants = {});

    [[nodiscard]] static bool parseMinutesJson(
        const QString &rawResponse,
        MeetingMinutesDocument *outDoc);

signals:
    void generatingChanged(bool generating);
    void minutesGenerated(const OpenMeeting::MeetingMinutesDocument &minutes);
    void generationFailed(const QString &safeError);

private:
    QPointer<AgentCoordinator> _agentCoordinator;
    std::unique_ptr<IAgentTransport> _transport;
    QPointer<AgentRequestHandle> _activeHandle;
    quint64 _generation = 0;
};

} // namespace OpenMeeting
