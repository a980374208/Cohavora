// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/ui/whiteboard/accessible_combo_box.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/meeting_detail_dialog.h"

#include "src/agent/meeting_minutes_service.h"
#include "src/core/meeting_catalog_controller.h"
#include "src/core/meeting_chat_store.h"
#include "src/core/meeting_transcript_store.h"
#include "src/net/session_manager.h"
#include "src/ui/meeting_booking_dialog.h"
#include "src/ui/meeting_chat_item_delegate.h"
#include "src/ui/meeting_chat_model.h"
#include "src/ui/meeting_list_model.h"
#include "src/ui/meeting_transcript_item_delegate.h"
#include "src/ui/meeting_transcript_model.h"
#include "src/ui/meeting_transcript_sidebar_widget.h"

#include <QtCore/QDateTime>
#include <QtCore/QSaveFile>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QTextBrowser>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {
namespace {

QLabel *detailValue(QWidget *parent) {
	auto *label = new QLabel(parent);
	label->setTextFormat(Qt::PlainText);
	label->setWordWrap(true);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	return label;
}

QString durationText(qint64 seconds) {
	const auto minutes = std::max<qint64>(1, (seconds + 59) / 60);
	if (minutes % 60 == 0) return QCoreApplication::translate("MeetingUI", "%1 hr").arg(minutes / 60);
	if (minutes > 60) {
		return QCoreApplication::translate("MeetingUI", "%1 hr %2 min").arg(minutes / 60).arg(minutes % 60);
	}
	return QCoreApplication::translate("MeetingUI", "%1 min").arg(minutes);
}

QString cancelFailureText(const OpenMeeting::HttpError &error) {
	if (error.failureLayer == OpenMeeting::HttpFailureLayer::Business) {
		if (error.isTokenExpired()) {
			return QCoreApplication::translate("MeetingUI",
				"Unable to cancel because your sign-in session has expired. Please sign in again.");
		}
		if (error.businessCode > 0) {
			return QCoreApplication::translate("MeetingUI",
				"Unable to cancel. The server rejected this request (code %1). Refresh the meeting list and try again.")
				.arg(error.businessCode);
		}
		return QCoreApplication::translate("MeetingUI",
			"Unable to cancel. The server rejected this request. Refresh the meeting list and try again.");
	}
	if (error.failureLayer == OpenMeeting::HttpFailureLayer::Policy) {
		return QCoreApplication::translate("MeetingUI",
			"Unable to cancel. Please check the server configuration and try again.");
	}
	if (error.failureLayer == OpenMeeting::HttpFailureLayer::Http && error.httpStatus >= 400) {
		return QCoreApplication::translate("MeetingUI",
			"Unable to cancel (HTTP %1). Refresh the meeting list and try again.")
			.arg(error.httpStatus);
	}
	if (error.code == 0) {
		return QCoreApplication::translate("MeetingUI", "Unable to cancel. Please try again later.");
	}
	return QCoreApplication::translate("MeetingUI",
		"Unable to cancel. A network interruption may leave the result unknown. Refresh the meeting list before trying again.");
}

Window::AppDialogOptions makeDetailDialogOptions(const QSize &preferredSize, bool adaptiveScroll) {
	Window::AppDialogOptions opts;
	opts.preferredSize = preferredSize;
	opts.resizable = true;
	opts.adaptiveScroll = adaptiveScroll;
	opts.effectScene = Cohavora::Effects::Scene::Panel;
	return opts;
}

std::optional<bool> resolveHistoryE2eeState(
		std::optional<bool> archiveE2ee,
		std::optional<bool> detailE2ee) {
	if (archiveE2ee == true || detailE2ee == true) {
		return true;
	}
	if (archiveE2ee == false) {
		return false;
	}
	return std::nullopt;
}

} // namespace

MeetingDetailDialog::MeetingDetailDialog(
		const QString &meetingId,
		OpenMeeting::MeetingCatalogController &controller,
		OpenMeeting::SessionManager &session,
		QWidget *parent,
		OpenMeeting::ContactCatalogController *contacts,
		OpenMeeting::PresenceWatchController *presence,
		OpenMeeting::AgentCoordinator *agentCoordinator)
	: AppDialog(parent, makeDetailDialogOptions(QSize(640, 520), true))
	, _meetingId(meetingId)
	, _controller(controller)
	, _session(session)
	, _contacts(contacts)
	, _presence(presence)
	, _agentCoordinator(agentCoordinator)
	, _authGeneration(session.authGeneration()) {
	setDialogTitle(QCoreApplication::translate("MeetingUI", "Meeting Details"));
	setModal(true);
	setMinimumWidth(540);

	QWidget *bodyParent = contentWidget();
	auto *root = contentLayout();
	root->setContentsMargins(24, 18, 24, 18);
	root->setSpacing(15);
	_titleLabel = detailValue(bodyParent);
	Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Headline);
	_titleLabel->setFont(Style::fontFor(Style::TypographyRole::Headline));
	_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Loading meeting..."));
	root->addWidget(_titleLabel);

	auto *form = new QFormLayout();
	form->setHorizontalSpacing(18);
	form->setVerticalSpacing(11);
	form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
	_meetingIdLabel = detailValue(bodyParent);
	_creatorLabel = detailValue(bodyParent);
	_timeLabel = detailValue(bodyParent);
	_durationLabel = detailValue(bodyParent);
	_timeZoneLabel = detailValue(bodyParent);
	_meetingStatusLabel = detailValue(bodyParent);
	_repeatLabel = detailValue(bodyParent);
	_passwordLabel = detailValue(bodyParent);
	_encryptionLabel = detailValue(bodyParent);
	form->addRow(QCoreApplication::translate("MeetingUI", "Meeting ID"), _meetingIdLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Created By"), _creatorLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Scheduled For"), _timeLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Duration"), _durationLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Time Zone"), _timeZoneLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Status"), _meetingStatusLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Repeat"), _repeatLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Meeting Password"), _passwordLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Encryption"), _encryptionLabel);
	root->addLayout(form);

	_stateLabel = new QLabel(bodyParent);
	_stateLabel->setWordWrap(true);
	_stateLabel->setTextFormat(Qt::PlainText);
	Style::setTypographyRole(*_stateLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_stateLabel, Style::SemanticState::Muted);
	root->addWidget(_stateLabel);

	_retryButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Retry"), bodyParent);
	_retryButton->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*_retryButton, Style::ControlRole::Secondary);
	_retryButton->hide();
	root->addWidget(_retryButton, 0, Qt::AlignLeft);

	auto *utilityRow = new QHBoxLayout();
	utilityRow->setSpacing(8);
	_copyButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy Meeting ID"), bodyParent);
	_copyButton->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*_copyButton, Style::ControlRole::Secondary);
	_chatHistoryButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Chat History"), bodyParent);
	_chatHistoryButton->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*_chatHistoryButton, Style::ControlRole::Secondary);
	_chatHistoryButton->hide();
	_minutesButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Transcript & Minutes"), bodyParent);
	_minutesButton->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*_minutesButton, Style::ControlRole::Secondary);
	_minutesButton->hide();
	utilityRow->addWidget(_copyButton);
	utilityRow->addWidget(_chatHistoryButton);
	utilityRow->addWidget(_minutesButton);
	utilityRow->addStretch(1);
	root->addLayout(utilityRow);

	_cancelMeetingButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Cancel Meeting"),
		Style::ControlRole::Danger,
		false);
	_cancelMeetingButton->setObjectName(QStringLiteral("danger"));
	_editButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Edit"),
		Style::ControlRole::Secondary,
		false);
	_editButton->setObjectName(QStringLiteral("secondary"));
	auto *closeButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Close"),
		Style::ControlRole::Secondary,
		false);
	closeButton->setObjectName(QStringLiteral("secondary"));
	_joinButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Join Meeting"),
		Style::ControlRole::Primary,
		true);
	_joinButton->setObjectName(QStringLiteral("primary"));

	connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(_retryButton, &QPushButton::clicked, this,
		[this] { _controller.loadMeetingDetail(_meetingId); });
	connect(_copyButton, &QPushButton::clicked, this,
		[this] { copyMeetingId(); });
	connect(_chatHistoryButton, &QPushButton::clicked, this,
		[this] { openChatHistory(); });
	connect(_minutesButton, &QPushButton::clicked, this,
		[this] { openTranscriptAndMinutes(); });
	connect(_editButton, &QPushButton::clicked, this,
		[this] { editMeeting(); });
	connect(_cancelMeetingButton, &QPushButton::clicked, this,
		[this] { cancelMeeting(); });
	connect(_joinButton, &QPushButton::clicked, this,
		[this] { requestJoin(); });
	connect(&_controller, &OpenMeeting::MeetingCatalogController::detailChanged,
		this, [this] { updateDetail(); });
	connect(&_controller, &OpenMeeting::MeetingCatalogController::writeStateChanged,
		this, [this] { handleWriteState(); });
	connect(&_session, &OpenMeeting::SessionManager::authenticationReset,
		this, [this](quint64) { reject(); });

	applyThemeTone();
	AppTheme::observeChanges(*this, [this] { applyThemeTone(); });
	setActionsEnabled(false);
	{
		const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
			_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
		if (OpenMeeting::MeetingChatStore().hasHistory(scope, _meetingId)) {
			_chatHistoryButton->show();
		}
		if (OpenMeeting::MeetingTranscriptStore().hasArchive(scope, _meetingId)) {
			_minutesButton->show();
		}
	}
	updateDetail();
	_controller.loadMeetingDetail(_meetingId);
}

void MeetingDetailDialog::updateDetail() {
	const auto &state = _controller.detailState();
	if (state.meetingId != _meetingId) return;
	const bool loadingDetail = (state.state == OpenMeeting::MeetingCatalogLoadState::Loading || state.refreshing);
	if (state.detail) {
		_detail = state.detail;
		const bool freshForJoin = !state.refreshing && state.error.code == 0 &&
			state.state == OpenMeeting::MeetingCatalogLoadState::Ready;
		populate(*state.detail, freshForJoin);
		if (loadingDetail) {
			if (_chatHistoryButton) _chatHistoryButton->setEnabled(false);
			if (_minutesButton) _minutesButton->setEnabled(false);
		}
		_retryButton->hide();
		if (state.refreshing) {
			Style::setSemanticState(*_stateLabel, Style::SemanticState::Accent);
			_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Refreshing details..."));
		} else if (state.error.code != 0) {
			Style::setSemanticState(*_stateLabel, Style::SemanticState::Warning);
			_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Refresh failed. Showing the last available results."));
		}
		return;
	}

	setActionsEnabled(false);
	if (loadingDetail) {
		_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Loading meeting..."));
		Style::setSemanticState(*_stateLabel, Style::SemanticState::Accent);
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Loading the latest meeting details..."));
		_retryButton->hide();
	} else if (state.state == OpenMeeting::MeetingCatalogLoadState::Error) {
		_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Unable to Load Meeting"));
		Style::setSemanticState(*_stateLabel, Style::SemanticState::Warning);
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Unable to load meeting details. Check your network and try again."));
		_retryButton->show();
		const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
			_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
		if (_chatHistoryButton) {
			const bool hasChat = OpenMeeting::MeetingChatStore().hasHistory(scope, _meetingId);
			_chatHistoryButton->setVisible(hasChat);
			_chatHistoryButton->setEnabled(hasChat);
		}
		if (_minutesButton) {
			const bool hasArchive = OpenMeeting::MeetingTranscriptStore().hasArchive(scope, _meetingId);
			_minutesButton->setVisible(hasArchive);
			_minutesButton->setEnabled(hasArchive);
		}
	}
}

void MeetingDetailDialog::populate(
		const OpenMeeting::MeetingCatalogDetail &detail,
		bool allowJoin) {
	const auto &meeting = detail.record;
	if (!_cancelling) _stateLabel->clear();
	_titleLabel->setText(meeting.title.trimmed().isEmpty()
		? QCoreApplication::translate("MeetingUI", "Untitled Meeting") : meeting.title);
	_meetingIdLabel->setText(meeting.meetingId);
	_creatorLabel->setText(meeting.creatorNickname.trimmed().isEmpty()
		? meeting.creatorUserId : meeting.creatorNickname);
	const auto dateTime = MeetingListModel::scheduledDateTime(meeting);
	_timeLabel->setText(dateTime.isValid()
		? dateTime.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
		: QCoreApplication::translate("MeetingUI", "Time to Be Confirmed"));
	_durationLabel->setText(durationText(meeting.meetingDurationSeconds));
	_timeZoneLabel->setText(meeting.timeZone.trimmed().isEmpty()
		? QCoreApplication::translate("MeetingUI", "System Time Zone") : meeting.timeZone);
	_meetingStatusLabel->setText(MeetingListModel::statusText(meeting.status));
	_repeatLabel->setText(MeetingListModel::repeatText(meeting.repeatRule, meeting.timeZone));
	if (_passwordLabel) {
		_passwordLabel->setText((meeting.hasPassword || !detail.password.trimmed().isEmpty())
			? QCoreApplication::translate("MeetingUI", "Password Protected")
			: QCoreApplication::translate("MeetingUI", "None (Default)"));
	}
	if (_encryptionLabel) {
		if (meeting.e2eeRequired.has_value()) {
			_encryptionLabel->setText(*meeting.e2eeRequired
				? QCoreApplication::translate("MeetingUI", "End-to-End Encrypted (E2EE)")
				: QCoreApplication::translate("MeetingUI", "Standard Transport Encryption"));
		} else {
			_encryptionLabel->setText(QCoreApplication::translate("MeetingUI", "Not specified"));
		}
	}

	const bool ownsMeeting = !meeting.creatorUserId.isEmpty() &&
		meeting.creatorUserId == _session.userId();
	const bool scheduled = meeting.status == OpenMeeting::MeetingStatus::Scheduled;
	const bool singleMeeting = meeting.repeatRule.type == OpenMeeting::MeetingRepeatType::None;
	const bool canManage = ownsMeeting && scheduled && singleMeeting && !_cancelling;
	const bool canJoin = allowJoin && !_cancelling &&
		(meeting.status == OpenMeeting::MeetingStatus::Scheduled ||
		 meeting.status == OpenMeeting::MeetingStatus::InProgress);
	_copyButton->setEnabled(true);
	const auto &detailState = _controller.detailState();
	const bool historyReady = !(detailState.meetingId == _meetingId &&
		(detailState.state == OpenMeeting::MeetingCatalogLoadState::Loading || detailState.refreshing));
	if (_chatHistoryButton || _minutesButton) {
		const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
			_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
		if (_chatHistoryButton) {
			const bool hasChat = OpenMeeting::MeetingChatStore().hasHistory(scope, _meetingId);
			_chatHistoryButton->setVisible(hasChat);
			_chatHistoryButton->setEnabled(hasChat && historyReady);
		}
		if (_minutesButton) {
			const bool hasArchive = OpenMeeting::MeetingTranscriptStore().hasArchive(scope, _meetingId);
			_minutesButton->setVisible(hasArchive);
			_minutesButton->setEnabled(hasArchive && historyReady);
		}
	}
	_joinButton->setEnabled(canJoin);
	_editButton->setEnabled(canManage);
	_cancelMeetingButton->setEnabled(canManage);
	if (!singleMeeting && !_cancelling) {
		Style::setSemanticState(*_stateLabel, Style::SemanticState::Muted);
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Recurring meetings are currently read-only."));
	} else if (!ownsMeeting && !_cancelling) {
		Style::setSemanticState(*_stateLabel, Style::SemanticState::Muted);
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Only the meeting creator can edit or cancel this meeting."));
	} else if (!scheduled && !_cancelling) {
		Style::setSemanticState(*_stateLabel, Style::SemanticState::Muted);
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting details are read-only in the current state."));
	}
}

void MeetingDetailDialog::handleWriteState() {
	if (!_cancelling) return;
	if (!_session.isLoggedIn() || _session.authGeneration() != _authGeneration) {
		_cancelling = false;
		return;
	}
	const auto &result = _controller.lastWriteResult();
	if (result.kind != OpenMeeting::MeetingWriteKind::Cancel || result.meetingId != _meetingId) return;
	if (result.inFlight) return;
	_cancelling = false;
	if (result.success) {
		accept();
		return;
	}
	if (_detail) populate(*_detail, false);
	Style::setSemanticState(*_stateLabel, Style::SemanticState::Warning);
	_stateLabel->setText(cancelFailureText(result.error));
}

void MeetingDetailDialog::editMeeting() {
	if (!_detail || !_editButton->isEnabled()) return;
	if (!_session.isLoggedIn() || _session.authGeneration() != _authGeneration) return;
	MeetingBookingDialog dialog(_controller, _session, *_detail, this, _contacts, _presence);
	const auto resetConn = QObject::connect(
		&_session, &OpenMeeting::SessionManager::authenticationReset,
		&dialog, &QDialog::reject);
	dialog.exec();
	QObject::disconnect(resetConn);
}

void MeetingDetailDialog::cancelMeeting() {
	if (!_detail || _cancelling || !_cancelMeetingButton->isEnabled()) return;
	const quint64 expectedAuthGeneration = _authGeneration;
	if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
		return;
	}
	const auto when = MeetingListModel::scheduledDateTime(_detail->record);
	QMessageBox confirm(QMessageBox::Question,
		QCoreApplication::translate("MeetingUI", "Cancel Meeting"),
		QCoreApplication::translate("MeetingUI", "Cancel \"%1\"?\nScheduled for: %2")
			.arg(_detail->record.title.trimmed().isEmpty()
				? QCoreApplication::translate("MeetingUI", "Untitled Meeting") : _detail->record.title,
				when.isValid() ? when.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
					: QCoreApplication::translate("MeetingUI", "Time to Be Confirmed")),
		QMessageBox::Yes | QMessageBox::No,
		this);
	confirm.setTextFormat(Qt::PlainText);
	const auto resetConn = QObject::connect(
		&_session, &OpenMeeting::SessionManager::authenticationReset,
		&confirm, &QDialog::reject);
	const int confirmResult = confirm.exec();
	QObject::disconnect(resetConn);
	if (confirmResult != QMessageBox::Yes) return;
	if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
		return;
	}
	if (!_detail || _cancelling) {
		return;
	}

	_cancelling = true;
	setActionsEnabled(false);
	Style::setSemanticState(*_stateLabel, Style::SemanticState::Accent);
	_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Canceling meeting..."));
	if (!_controller.cancelMeeting(_meetingId)) {
		_cancelling = false;
		if (_detail) populate(*_detail, false);
	}
}

void MeetingDetailDialog::copyMeetingId() {
	if (!_detail) return;
	QApplication::clipboard()->setText(_detail->record.meetingId);
	Style::setSemanticState(*_stateLabel, Style::SemanticState::Success);
	_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting ID copied."));
}

void MeetingDetailDialog::openChatHistory() {
	const quint64 expectedAuthGeneration = _authGeneration;
	if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
		return;
	}
	const auto &detailState = _controller.detailState();
	if (detailState.meetingId == _meetingId &&
		(detailState.state == OpenMeeting::MeetingCatalogLoadState::Loading || detailState.refreshing)) {
		return;
	}
	const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
		_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
	OpenMeeting::MeetingChatStore store;
	bool chatWritable = false;
	std::optional<bool> savedE2ee;
	bool wasPlaintext = false;
	auto messages = store.loadMessages(scope, _meetingId, &chatWritable, &savedE2ee, &wasPlaintext);
	const std::optional<bool> effectiveE2ee = resolveHistoryE2eeState(
		savedE2ee, _detail ? _detail->record.e2eeRequired : std::nullopt);
	const bool allowEncryptedPersistence =
		_session.meetingSecurityPreferences().persistEncryptedMeetingHistory;
	bool blockedByPolicy = false;
	if (!allowEncryptedPersistence && effectiveE2ee != false) {
		blockedByPolicy = true;
		if (effectiveE2ee == true) {
			store.deleteHistory(scope, _meetingId);
		}
		messages.clear();
		chatWritable = false;
	} else if (effectiveE2ee == true && wasPlaintext && chatWritable && !messages.isEmpty()) {
		store.saveMessages(scope, _meetingId, messages, true);
	}
	const QString title = (_detail && !_detail->record.title.trimmed().isEmpty())
		? _detail->record.title.trimmed()
		: QCoreApplication::translate("MeetingUI", "Meeting Chat History");

	Window::AppDialog dialog(this, makeDetailDialogOptions(QSize(540, 560), false));
	AppTheme::setTone(dialog, AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light);
	dialog.setDialogTitle(QCoreApplication::translate("MeetingUI", "Chat History - %1").arg(title));

	auto *layout = dialog.contentLayout();
	layout->setContentsMargins(16, 14, 16, 14);
	layout->setSpacing(12);

	auto *header = new QLabel(
		blockedByPolicy
			? QCoreApplication::translate("MeetingUI", "%1 (hidden by encryption policy)").arg(title)
			: QCoreApplication::translate("MeetingUI", "%1 (%2 messages)")
				.arg(title)
				.arg(messages.size()),
		dialog.contentWidget());
	Style::setTypographyRole(*header, Style::TypographyRole::Subtitle);
	layout->addWidget(header);

	auto *model = new OpenMeeting::MeetingChatModel(&dialog);
	model->setMessages(messages);
	auto *listView = new QListView(dialog.contentWidget());
	listView->setObjectName(QStringLiteral("MessageListView"));
	listView->setFrameShape(QFrame::NoFrame);
	listView->setAutoFillBackground(false);
	Style::setSurfaceRole(*listView, Style::SurfaceRole::ContentTransparent);
	if (auto *vp = listView->viewport()) {
		vp->setAutoFillBackground(false);
		Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
	}
	listView->setModel(model);
	listView->setUniformItemSizes(false);
	listView->setLayoutMode(QListView::SinglePass);
	listView->setSelectionMode(QAbstractItemView::NoSelection);
	listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	listView->setResizeMode(QListView::Adjust);
	listView->setItemDelegate(new OpenMeeting::MeetingChatItemDelegate(listView));
	layout->addWidget(listView, 1);

	auto *exportBtn = dialog.addActionButton(
		QCoreApplication::translate("MeetingUI", "Export Markdown"),
		Style::ControlRole::Secondary,
		false);
	exportBtn->setObjectName(QStringLiteral("secondary"));
	exportBtn->setEnabled(!messages.isEmpty());
	connect(exportBtn, &QPushButton::clicked, &dialog, [&]() {
		if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		QFileDialog exportDialog(
			&dialog,
			QCoreApplication::translate("MeetingUI", "Export Chat History"));
		exportDialog.setOption(QFileDialog::DontUseNativeDialog, true);
		exportDialog.setAcceptMode(QFileDialog::AcceptSave);
		exportDialog.setFileMode(QFileDialog::AnyFile);
		exportDialog.setNameFilter(
			QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"));
		exportDialog.setDefaultSuffix(QStringLiteral("md"));
		exportDialog.selectFile(QStringLiteral("meeting_chat_%1.md").arg(_meetingId));
		const auto exportTone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		AppTheme::setTone(exportDialog, exportTone);
		AppTheme::styleChoiceControls(exportDialog, exportTone);
		const auto exportResetConn = QObject::connect(
			&_session, &OpenMeeting::SessionManager::authenticationReset,
			&exportDialog, &QDialog::reject);
		const int exportResult = exportDialog.exec();
		QObject::disconnect(exportResetConn);
		if (exportResult != QDialog::Accepted ||
			!_session.isLoggedIn() ||
			_session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		const QStringList selectedFiles = exportDialog.selectedFiles();
		const QString savePath = selectedFiles.isEmpty() ? QString() : selectedFiles.front();
		if (savePath.isEmpty()) return;
		const QByteArray payload =
			OpenMeeting::MeetingChatStore::exportToMarkdown(title, _meetingId, messages).toUtf8();
		QSaveFile out(savePath);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
			out.write(payload) != payload.size() ||
			!out.commit()) {
			QMessageBox errBox(
				QMessageBox::Critical,
				QCoreApplication::translate("MeetingUI", "Export Failed"),
				QCoreApplication::translate("MeetingUI", "Unable to write chat history to the selected file."),
				QMessageBox::Ok,
				&dialog);
			errBox.setTextFormat(Qt::PlainText);
			const auto errResetConn = QObject::connect(
				&_session, &OpenMeeting::SessionManager::authenticationReset,
				&errBox, &QDialog::reject);
			errBox.exec();
			QObject::disconnect(errResetConn);
		}
	});

	auto *closeBtn = dialog.addActionButton(
		QCoreApplication::translate("MeetingUI", "Close"),
		Style::ControlRole::Secondary,
		false);
	closeBtn->setObjectName(QStringLiteral("secondary"));
	connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
	const auto resetConn = QObject::connect(
		&_session, &OpenMeeting::SessionManager::authenticationReset,
		&dialog, &QDialog::reject);
	dialog.exec();
	QObject::disconnect(resetConn);
}

void MeetingDetailDialog::openTranscriptAndMinutes() {
	const quint64 expectedAuthGeneration = _authGeneration;
	if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
		return;
	}
	const auto &detailState = _controller.detailState();
	if (detailState.meetingId == _meetingId &&
		(detailState.state == OpenMeeting::MeetingCatalogLoadState::Loading || detailState.refreshing)) {
		return;
	}
	const auto scope = OpenMeeting::MeetingTranscriptStore::accountScopeKey(
		_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
	OpenMeeting::MeetingTranscriptStore store;
	bool archiveWritable = false;
	bool wasPlaintext = false;
	OpenMeeting::MeetingTranscriptArchive archive =
		store.loadArchive(scope, _meetingId, &archiveWritable, &wasPlaintext);
	const std::optional<bool> effectiveE2ee = resolveHistoryE2eeState(
		archive.e2eeRequired, _detail ? _detail->record.e2eeRequired : std::nullopt);
	const bool allowEncryptedPersistence =
		_session.meetingSecurityPreferences().persistEncryptedMeetingHistory;
	bool blockedByPolicy = false;
	if (!allowEncryptedPersistence && effectiveE2ee != false) {
		blockedByPolicy = true;
		if (effectiveE2ee == true) {
			store.deleteArchive(scope, _meetingId);
		}
		archive = OpenMeeting::MeetingTranscriptArchive{};
		archiveWritable = false;
	} else if (effectiveE2ee == true && wasPlaintext && archiveWritable && !archive.isEmpty()) {
		archive.e2eeRequired = true;
		store.saveArchive(scope, _meetingId, archive);
	}
	const QString title = (_detail && !_detail->record.title.trimmed().isEmpty())
		? _detail->record.title.trimmed()
		: (!archive.meetingTitle.trimmed().isEmpty()
			? archive.meetingTitle.trimmed()
			: QCoreApplication::translate("MeetingUI", "Transcript & Minutes"));
	if (archive.meetingId.trimmed().isEmpty()) {
		archive.meetingId = _meetingId;
	}
	if (archive.meetingTitle.trimmed().isEmpty()) {
		archive.meetingTitle = title;
	}
	if (archive.minutes.isEmpty() && !archive.entries.isEmpty()) {
		archive.minutes = OpenMeeting::MeetingMinutesService::buildExtractiveMinutes(
			_meetingId, title, archive.entries);
	}

	Window::AppDialog dialog(this, makeDetailDialogOptions(QSize(720, 600), false));
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
	AppTheme::setTone(dialog, tone);
	dialog.setDialogTitle(QCoreApplication::translate("MeetingUI", "Transcript & Minutes - %1").arg(title));

	auto *layout = dialog.contentLayout();
	layout->setContentsMargins(16, 14, 16, 14);
	layout->setSpacing(10);

	auto *header = new QLabel(
		blockedByPolicy
			? QCoreApplication::translate("MeetingUI", "%1 (hidden by encryption policy)").arg(title)
			: QCoreApplication::translate("MeetingUI", "%1 (%2 segments)")
				.arg(title)
				.arg(archive.entries.size()),
		dialog.contentWidget());
	Style::setTypographyRole(*header, Style::TypographyRole::Subtitle);
	layout->addWidget(header);

	auto *tabs = new QTabWidget(dialog.contentWidget());
	layout->addWidget(tabs, 1);

	// Tab 1: Structured Minutes
	auto *minutesTab = new QWidget(tabs);
	auto *minutesLayout = new QVBoxLayout(minutesTab);
	minutesLayout->setContentsMargins(10, 10, 10, 10);
	minutesLayout->setSpacing(8);

	auto *minutesMeta = new QLabel(minutesTab);
	Style::setTypographyRole(*minutesMeta, Style::TypographyRole::Caption);
	Style::setSemanticState(*minutesMeta, Style::SemanticState::Muted);
	minutesLayout->addWidget(minutesMeta);

	auto *minutesToolbar = new QHBoxLayout();
	minutesToolbar->setSpacing(8);
	auto *regenBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "AI Regenerate"), minutesTab);
	regenBtn->setObjectName(QStringLiteral("primary"));
	Style::setControlRole(*regenBtn, Style::ControlRole::Primary);
	regenBtn->setEnabled(!archive.entries.isEmpty());
	auto *editBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit"), minutesTab);
	editBtn->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*editBtn, Style::ControlRole::Secondary);
	editBtn->setEnabled(archiveWritable);
	minutesToolbar->addWidget(regenBtn);
	minutesToolbar->addWidget(editBtn);
	minutesToolbar->addStretch();
	minutesLayout->addLayout(minutesToolbar);

	auto *minutesStack = new QStackedWidget(minutesTab);
	installEffect(minutesTab, EffectScene::Minutes, minutesStack);
	auto *minutesBrowser = new QTextBrowser(minutesStack);
	minutesBrowser->setObjectName(QStringLiteral("MinutesPreviewView"));
	minutesBrowser->setReadOnly(true);
	minutesBrowser->setOpenExternalLinks(false);
	auto *minutesEditor = new QPlainTextEdit(minutesStack);
	minutesEditor->setObjectName(QStringLiteral("MinutesEditorView"));
	minutesStack->addWidget(minutesBrowser);
	minutesStack->addWidget(minutesEditor);
	minutesLayout->addWidget(minutesStack, 1);
	tabs->addTab(minutesTab, QCoreApplication::translate("MeetingUI", "Structured Minutes"));

	bool editing = false;
	const auto refreshMinutes = [&]() {
		if (archive.minutes.isEmpty()) {
			minutesMeta->setText(QCoreApplication::translate("MeetingUI", "No structured minutes recorded."));
			minutesBrowser->setHtml(OpenMeeting::MeetingTranscriptSidebarWidget::renderMinutesMarkdownToHtml(
				QCoreApplication::translate("MeetingUI", "*No minutes recorded.*")));
		} else {
			const QString src = archive.minutes.isAiGenerated
				? QCoreApplication::translate("MeetingUI", "AI (%1)").arg(archive.minutes.generatorModel)
				: QCoreApplication::translate("MeetingUI", "Local Summary");
			const QString when = archive.minutes.generatedAtMs > 0
				? QDateTime::fromMSecsSinceEpoch(archive.minutes.generatedAtMs).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
				: QString();
			minutesMeta->setText(when.isEmpty() ? src : QStringLiteral("%1 · %2").arg(src, when));
			minutesBrowser->setHtml(OpenMeeting::MeetingTranscriptSidebarWidget::renderMinutesMarkdownToHtml(
				archive.minutes.toMarkdown()));
		}
		minutesStack->setCurrentIndex(editing ? 1 : 0);
		editBtn->setText(editing
			? QCoreApplication::translate("MeetingUI", "Save")
			: QCoreApplication::translate("MeetingUI", "Edit"));
	};
	refreshMinutes();

	connect(editBtn, &QPushButton::clicked, &dialog, [&]() {
		if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		if (!editing) {
			editing = true;
			minutesEditor->setPlainText(archive.minutes.isEmpty() ? QString() : archive.minutes.toMarkdown());
			refreshMinutes();
			return;
		}
		archive.minutes.rawMarkdown = minutesEditor->toPlainText().trimmed();
		archive.minutes.generatedAtMs = QDateTime::currentMSecsSinceEpoch();
		if (!archiveWritable || !store.saveMinutes(scope, _meetingId, archive.minutes)) {
			minutesMeta->setText(QCoreApplication::translate("MeetingUI", "Could not save meeting history."));
			return;
		}
		editing = false;
		refreshMinutes();
	});

	auto *minutesService = new OpenMeeting::MeetingMinutesService(_agentCoordinator, nullptr, &dialog);
	connect(minutesService, &OpenMeeting::MeetingMinutesService::generatingChanged, &dialog, [&](bool busy) {
		setEffectState(minutesTab, busy ? EffectState::Processing : EffectState::Idle);
		regenBtn->setEnabled(!busy && !archive.entries.isEmpty());
		regenBtn->setText(busy
			? QCoreApplication::translate("MeetingUI", "Generating...")
			: QCoreApplication::translate("MeetingUI", "AI Regenerate"));
	});
	connect(minutesService, &OpenMeeting::MeetingMinutesService::minutesGenerated, &dialog,
		[&](const OpenMeeting::MeetingMinutesDocument &doc) {
			if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
				return;
			}
			setEffectState(minutesTab, doc.isAiGenerated ? EffectState::Completed : EffectState::Idle);
			archive.minutes = doc;
			if (!archiveWritable || !store.saveMinutes(scope, _meetingId, archive.minutes)) {
				minutesMeta->setText(QCoreApplication::translate("MeetingUI", "Could not save meeting history."));
				return;
			}
			editing = false;
			refreshMinutes();
		});
	connect(minutesService, &OpenMeeting::MeetingMinutesService::generationFailed, &dialog,
		[&](const QString &err) {
			setEffectState(minutesTab, EffectState::Failed);
			minutesMeta->setText(err);
		});
	connect(regenBtn, &QPushButton::clicked, &dialog, [&]() {
		if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		const std::optional<bool> effectiveE2ee = resolveHistoryE2eeState(
			archive.e2eeRequired, _detail ? _detail->record.e2eeRequired : std::nullopt);
		const auto policy = !effectiveE2ee.has_value()
			? OpenMeeting::MinutesEncryptionPolicy::UnknownForceLocal
			: (*effectiveE2ee
				? OpenMeeting::MinutesEncryptionPolicy::Encrypted
				: OpenMeeting::MinutesEncryptionPolicy::Unencrypted);
		minutesService->generateMinutes(
			_meetingId, title, archive.entries, archive.minutes.participants, policy, true);
	});

	// Tab 2: Multi-speaker Transcript (MVD)
	auto *transcriptTab = new QWidget(tabs);
	transcriptTab->setAutoFillBackground(false);
	Style::setSurfaceRole(*transcriptTab, Style::SurfaceRole::ContentTransparent);
	auto *tLayout = new QVBoxLayout(transcriptTab);
	tLayout->setContentsMargins(10, 10, 10, 10);
	tLayout->setSpacing(8);

	auto *filterRow = new QHBoxLayout();
	filterRow->setSpacing(8);
	auto *searchEdit = new QLineEdit(transcriptTab);
	searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search transcript..."));
	searchEdit->setClearButtonEnabled(true);
	auto *speakerCombo = createAccessibleComboBox(transcriptTab);
	speakerCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Transcript Speaker Filter"));
	speakerCombo->addItem(QCoreApplication::translate("MeetingUI", "All Speakers"), QString());
	AppTheme::styleChoiceControls(*speakerCombo, tone);
	filterRow->addWidget(searchEdit, 1);
	filterRow->addWidget(speakerCombo);
	tLayout->addLayout(filterRow);

	auto *tModel = new OpenMeeting::MeetingTranscriptModel(&dialog);
	tModel->setEntries(archive.entries);
	for (const auto &sp : tModel->distinctSpeakers()) {
		speakerCombo->addItem(sp.second, sp.first);
	}
	auto *tProxy = new OpenMeeting::MeetingTranscriptFilterProxyModel(&dialog);
	tProxy->setSourceModel(tModel);

	auto *tView = new QListView(transcriptTab);
	tView->setObjectName(QStringLiteral("TranscriptListView"));
	tView->setFrameShape(QFrame::NoFrame);
	tView->setAutoFillBackground(false);
	Style::setSurfaceRole(*tView, Style::SurfaceRole::ContentTransparent);
	if (auto *vp = tView->viewport()) {
		vp->setAutoFillBackground(false);
		Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
	}
	tView->setModel(tProxy);
	tView->setUniformItemSizes(false);
	tView->setLayoutMode(QListView::SinglePass);
	tView->setSelectionMode(QAbstractItemView::NoSelection);
	tView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	tView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	tView->setResizeMode(QListView::Adjust);
	tView->setItemDelegate(new OpenMeeting::MeetingTranscriptItemDelegate(tView));
	tLayout->addWidget(tView, 1);
	tabs->addTab(transcriptTab, QCoreApplication::translate("MeetingUI", "Transcript (%1)").arg(archive.entries.size()));

	connect(searchEdit, &QLineEdit::textChanged, tProxy, &OpenMeeting::MeetingTranscriptFilterProxyModel::setSearchQuery);
	connect(speakerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog, [&](int idx) {
		tProxy->setSpeakerFilter(speakerCombo->itemData(idx).toString());
	});

	auto *exportBtn = dialog.addActionButton(
		QCoreApplication::translate("MeetingUI", "Export Markdown"),
		Style::ControlRole::Secondary,
		false);
	exportBtn->setObjectName(QStringLiteral("secondary"));
	exportBtn->setEnabled(!archive.isEmpty());
	connect(exportBtn, &QPushButton::clicked, &dialog, [&]() {
		if (!_session.isLoggedIn() || _session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		QFileDialog exportDialog(
			&dialog,
			QCoreApplication::translate("MeetingUI", "Export Meeting Archive"));
		exportDialog.setOption(QFileDialog::DontUseNativeDialog, true);
		exportDialog.setAcceptMode(QFileDialog::AcceptSave);
		exportDialog.setFileMode(QFileDialog::AnyFile);
		exportDialog.setNameFilter(
			QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"));
		exportDialog.setDefaultSuffix(QStringLiteral("md"));
		exportDialog.selectFile(QStringLiteral("meeting_minutes_%1.md").arg(_meetingId));
		const auto exportTone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		AppTheme::setTone(exportDialog, exportTone);
		AppTheme::styleChoiceControls(exportDialog, exportTone);
		const auto exportResetConn = QObject::connect(
			&_session, &OpenMeeting::SessionManager::authenticationReset,
			&exportDialog, &QDialog::reject);
		const int exportResult = exportDialog.exec();
		QObject::disconnect(exportResetConn);
		if (exportResult != QDialog::Accepted ||
			!_session.isLoggedIn() ||
			_session.authGeneration() != expectedAuthGeneration) {
			return;
		}
		const QStringList selectedFiles = exportDialog.selectedFiles();
		const QString savePath = selectedFiles.isEmpty() ? QString() : selectedFiles.front();
		if (savePath.isEmpty()) return;
		const QByteArray payload =
			OpenMeeting::MeetingTranscriptStore::exportFullArchiveMarkdown(archive).toUtf8();
		QSaveFile out(savePath);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
			out.write(payload) != payload.size() ||
			!out.commit()) {
			QMessageBox errBox(
				QMessageBox::Critical,
				QCoreApplication::translate("MeetingUI", "Export Failed"),
				QCoreApplication::translate("MeetingUI", "Unable to write archive to the selected file."),
				QMessageBox::Ok,
				&dialog);
			errBox.setTextFormat(Qt::PlainText);
			const auto errResetConn = QObject::connect(
				&_session, &OpenMeeting::SessionManager::authenticationReset,
				&errBox, &QDialog::reject);
			errBox.exec();
			QObject::disconnect(errResetConn);
		}
	});

	auto *closeBtn = dialog.addActionButton(
		QCoreApplication::translate("MeetingUI", "Close"),
		Style::ControlRole::Secondary,
		false);
	closeBtn->setObjectName(QStringLiteral("secondary"));
	connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);

	const auto resetConn = QObject::connect(
		&_session, &OpenMeeting::SessionManager::authenticationReset,
		&dialog, &QDialog::reject);
	dialog.exec();
	QObject::disconnect(resetConn);
}

void MeetingDetailDialog::requestJoin() {
	if (!_detail || !_joinButton->isEnabled()) return;
	const auto &state = _controller.detailState();
	if (state.meetingId != _meetingId || state.refreshing || state.error.code != 0 ||
		state.state != OpenMeeting::MeetingCatalogLoadState::Ready || !state.detail ||
		state.detail->record.meetingId != _meetingId) return;
	const auto status = state.detail->record.status;
	if (!_session.isLoggedIn() || _session.authGeneration() != _authGeneration ||
		(status != OpenMeeting::MeetingStatus::Scheduled &&
		 status != OpenMeeting::MeetingStatus::InProgress)) return;
	_detail = state.detail;
	_joinRequested = true;
	accept();
}

std::optional<OpenMeeting::MeetingCatalogDetail> MeetingDetailDialog::detailForJoin() const {
	if (!_joinRequested || result() != QDialog::Accepted || !_session.isLoggedIn() ||
		_session.authGeneration() != _authGeneration) return std::nullopt;
	const auto &state = _controller.detailState();
	if (state.meetingId != _meetingId || state.refreshing || state.error.code != 0 ||
		state.state != OpenMeeting::MeetingCatalogLoadState::Ready || !state.detail ||
		state.detail->record.meetingId != _meetingId) return std::nullopt;
	const auto status = state.detail->record.status;
	return status == OpenMeeting::MeetingStatus::Scheduled || status == OpenMeeting::MeetingStatus::InProgress
		? state.detail : std::nullopt;
}

void MeetingDetailDialog::applyThemeTone() {
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
		? AppTheme::Tone::Dark
		: AppTheme::Tone::Light;
	AppTheme::setTone(*this, tone);
	AppTheme::styleChoiceControls(*this, tone);
}

void MeetingDetailDialog::setActionsEnabled(bool enabled) {
	_copyButton->setEnabled(enabled);
	if (_chatHistoryButton) _chatHistoryButton->setEnabled(enabled);
	if (_minutesButton) _minutesButton->setEnabled(enabled);
	_joinButton->setEnabled(enabled);
	_editButton->setEnabled(enabled);
	_cancelMeetingButton->setEnabled(enabled);
}

} // namespace MeetingUI
