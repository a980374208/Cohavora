// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/meeting_types.h"
#include "src/ui/window/app_dialog.h"

#include <optional>

class QLabel;
class QPushButton;

namespace OpenMeeting {
class AgentCoordinator;
class ContactCatalogController;
class MeetingCatalogController;
class PresenceWatchController;
class SessionManager;
}

namespace MeetingUI {

class MeetingDetailDialog final : public MeetingUI::Window::AppDialog {
    friend class MeetingEntryEncryptionInspectionAccess;
public:
	MeetingDetailDialog(
		const QString &meetingId,
		OpenMeeting::MeetingCatalogController &controller,
		OpenMeeting::SessionManager &session,
		QWidget *parent = nullptr,
		OpenMeeting::ContactCatalogController *contacts = nullptr,
		OpenMeeting::PresenceWatchController *presence = nullptr,
		OpenMeeting::AgentCoordinator *agentCoordinator = nullptr);
	bool joinRequested() const { return _joinRequested; }
	std::optional<OpenMeeting::MeetingCatalogDetail> detailForJoin() const;

private:
	void applyThemeTone();
	void updateDetail();
	void handleWriteState();
	void populate(const OpenMeeting::MeetingCatalogDetail &detail, bool allowJoin);
	void editMeeting();
	void cancelMeeting();
	void copyMeetingId();
	void openChatHistory();
	void openTranscriptAndMinutes();
	void requestJoin();
	void setActionsEnabled(bool enabled);

	QString _meetingId;
	OpenMeeting::MeetingCatalogController &_controller;
	OpenMeeting::SessionManager &_session;
	OpenMeeting::ContactCatalogController *_contacts = nullptr;
	OpenMeeting::PresenceWatchController *_presence = nullptr;
	OpenMeeting::AgentCoordinator *_agentCoordinator = nullptr;
	quint64 _authGeneration = 0;
	std::optional<OpenMeeting::MeetingCatalogDetail> _detail;
	QLabel *_titleLabel = nullptr;
	QLabel *_meetingIdLabel = nullptr;
	QLabel *_creatorLabel = nullptr;
	QLabel *_timeLabel = nullptr;
	QLabel *_durationLabel = nullptr;
	QLabel *_timeZoneLabel = nullptr;
	QLabel *_meetingStatusLabel = nullptr;
	QLabel *_repeatLabel = nullptr;
	QLabel *_passwordLabel = nullptr;
	QLabel *_encryptionLabel = nullptr;
	QLabel *_stateLabel = nullptr;
	QPushButton *_retryButton = nullptr;
	QPushButton *_copyButton = nullptr;
	QPushButton *_chatHistoryButton = nullptr;
	QPushButton *_minutesButton = nullptr;
	QPushButton *_joinButton = nullptr;
	QPushButton *_editButton = nullptr;
	QPushButton *_cancelMeetingButton = nullptr;
	bool _cancelling = false;
	bool _joinRequested = false;
};

} // namespace MeetingUI
