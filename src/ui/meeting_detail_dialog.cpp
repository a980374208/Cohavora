// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/ui/whiteboard/accessible_combo_box.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"
#include "src/ui/frameless_dialog_frame.h"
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

} // namespace

MeetingDetailDialog::MeetingDetailDialog(
		const QString &meetingId,
		OpenMeeting::MeetingCatalogController &controller,
		OpenMeeting::SessionManager &session,
		QWidget *parent,
		OpenMeeting::ContactCatalogController *contacts,
		OpenMeeting::PresenceWatchController *presence,
		OpenMeeting::AgentCoordinator *agentCoordinator)
	: QDialog(parent)
	, _meetingId(meetingId)
	, _controller(controller)
	, _session(session)
	, _contacts(contacts)
	, _presence(presence)
	, _agentCoordinator(agentCoordinator)
	, _authGeneration(session.authGeneration()) {
	setWindowTitle(QCoreApplication::translate("MeetingUI", "Meeting Details"));
	setWindowFlag(Qt::WindowContextHelpButtonHint, false);
	setModal(true);
	setMinimumWidth(540);
	MeetingUI::AppTheme::setStyleVariant(*this, "meeting-detail-dialog-this");

	auto *root = new QVBoxLayout(this);
	MeetingUI::installEffect(this, MeetingUI::EffectScene::Panel);
	root->setContentsMargins(28, 24, 28, 24);
	root->setSpacing(15);
	_titleLabel = detailValue(this);
	auto titleFont = _titleLabel->font();
	titleFont.setPixelSize(21);
	titleFont.setBold(true);
	_titleLabel->setFont(titleFont);
	_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Loading meeting..."));
	root->addWidget(_titleLabel);

	auto *form = new QFormLayout();
	form->setHorizontalSpacing(18);
	form->setVerticalSpacing(11);
	form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
	_meetingIdLabel = detailValue(this);
	_creatorLabel = detailValue(this);
	_timeLabel = detailValue(this);
	_durationLabel = detailValue(this);
	_timeZoneLabel = detailValue(this);
	_meetingStatusLabel = detailValue(this);
	_repeatLabel = detailValue(this);
	_encryptionLabel = detailValue(this);
	form->addRow(QCoreApplication::translate("MeetingUI", "Meeting ID"), _meetingIdLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Created By"), _creatorLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Scheduled For"), _timeLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Duration"), _durationLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Time Zone"), _timeZoneLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Status"), _meetingStatusLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Repeat"), _repeatLabel);
	form->addRow(QCoreApplication::translate("MeetingUI", "Encryption"), _encryptionLabel);
	root->addLayout(form);

	_stateLabel = new QLabel(this);
	_stateLabel->setWordWrap(true);
	_stateLabel->setTextFormat(Qt::PlainText);
	MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel");
	root->addWidget(_stateLabel);

	_retryButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Retry"), this);
	_retryButton->setObjectName(QStringLiteral("secondary"));
	_retryButton->hide();
	root->addWidget(_retryButton, 0, Qt::AlignLeft);

	auto *buttons = new QHBoxLayout();
	_copyButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy Meeting ID"), this);
	_copyButton->setObjectName(QStringLiteral("secondary"));
	_chatHistoryButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Chat History"), this);
	_chatHistoryButton->setObjectName(QStringLiteral("secondary"));
	_chatHistoryButton->hide();
	_minutesButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Transcript & Minutes"), this);
	_minutesButton->setObjectName(QStringLiteral("secondary"));
	_minutesButton->hide();
	_joinButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Join Meeting"), this);
	_joinButton->setObjectName(QStringLiteral("primary"));
	_editButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit"), this);
	_editButton->setObjectName(QStringLiteral("secondary"));
	_cancelMeetingButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel Meeting"), this);
	_cancelMeetingButton->setObjectName(QStringLiteral("danger"));
	auto *closeButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Close"), this);
	closeButton->setObjectName(QStringLiteral("secondary"));
	buttons->addWidget(_copyButton);
	buttons->addWidget(_chatHistoryButton);
	buttons->addWidget(_minutesButton);
	buttons->addStretch();
	buttons->addWidget(_cancelMeetingButton);
	buttons->addWidget(_editButton);
	buttons->addWidget(closeButton);
	buttons->addWidget(_joinButton);
	root->addLayout(buttons);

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

	AppTheme::makeDialogAdaptive(*this, QSize(640, 520));
	applyThemeTone();
	AppTheme::observeChanges(*this, [this] { applyThemeTone(); });
	installNativeDialogDecoration(*this);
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
	if (state.detail) {
		_detail = state.detail;
		const bool freshForJoin = !state.refreshing && state.error.code == 0 &&
			state.state == OpenMeeting::MeetingCatalogLoadState::Ready;
		populate(*state.detail, freshForJoin);
		_retryButton->hide();
		if (state.refreshing) {
			MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-2");
			_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Refreshing details..."));
		} else if (state.error.code != 0) {
			MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-3");
			_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Refresh failed. Showing the last available results."));
		}
		return;
	}

	setActionsEnabled(false);
	if (state.state == OpenMeeting::MeetingCatalogLoadState::Loading || state.refreshing) {
		_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Loading meeting..."));
		MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-4");
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Loading the latest meeting details..."));
		_retryButton->hide();
	} else if (state.state == OpenMeeting::MeetingCatalogLoadState::Error) {
		_titleLabel->setText(QCoreApplication::translate("MeetingUI", "Unable to Load Meeting"));
		MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-5");
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Unable to load meeting details. Check your network and try again."));
		_retryButton->show();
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
	if (_chatHistoryButton) {
		const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
			_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
		_chatHistoryButton->setVisible(OpenMeeting::MeetingChatStore().hasHistory(scope, _meetingId));
		_chatHistoryButton->setEnabled(true);
	}
	_joinButton->setEnabled(canJoin);
	_editButton->setEnabled(canManage);
	_cancelMeetingButton->setEnabled(canManage);
	if (!singleMeeting && !_cancelling) {
		MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-6");
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Recurring meetings are currently read-only."));
	} else if (!ownsMeeting && !_cancelling) {
		MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-7");
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Only the meeting creator can edit or cancel this meeting."));
	} else if (!scheduled && !_cancelling) {
		MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-8");
		_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting details are read-only in the current state."));
	}
}

void MeetingDetailDialog::handleWriteState() {
	if (!_cancelling) return;
	const auto &result = _controller.lastWriteResult();
	if (result.kind != OpenMeeting::MeetingWriteKind::Cancel || result.meetingId != _meetingId) return;
	if (result.inFlight) return;
	_cancelling = false;
	if (result.success) {
		accept();
		return;
	}
	if (_detail) populate(*_detail, false);
	MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-9");
	_stateLabel->setText(cancelFailureText(result.error));
}

void MeetingDetailDialog::editMeeting() {
	if (!_detail || !_editButton->isEnabled()) return;
	MeetingBookingDialog dialog(_controller, _session, *_detail, this, _contacts, _presence);
	dialog.exec();
}

void MeetingDetailDialog::cancelMeeting() {
	if (!_detail || _cancelling || !_cancelMeetingButton->isEnabled()) return;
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
	if (confirm.exec() != QMessageBox::Yes) return;

	_cancelling = true;
	setActionsEnabled(false);
	MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-10");
	_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Canceling meeting..."));
	if (!_controller.cancelMeeting(_meetingId)) {
		_cancelling = false;
		if (_detail) populate(*_detail, false);
	}
}

void MeetingDetailDialog::copyMeetingId() {
	if (!_detail) return;
	QApplication::clipboard()->setText(_detail->record.meetingId);
	MeetingUI::AppTheme::setStyleVariant(*_stateLabel, "meeting-detail-dialog-statelabel-11");
	_stateLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting ID copied."));
}

void MeetingDetailDialog::openChatHistory() {
	const auto scope = OpenMeeting::MeetingChatStore::accountScopeKey(
		_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
	const auto messages = OpenMeeting::MeetingChatStore().loadMessages(scope, _meetingId);
	const QString title = (_detail && !_detail->record.title.trimmed().isEmpty())
		? _detail->record.title.trimmed()
		: QCoreApplication::translate("MeetingUI", "Meeting Chat History");

	QDialog dialog(this);
	AppTheme::setTone(dialog, AppTheme::Tone::Dark);
	AppTheme::setStyleVariant(dialog, "meeting-chat-sidebar-widget-this-3");
	dialog.setWindowTitle(QCoreApplication::translate("MeetingUI", "Chat History - %1").arg(title));
	dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);

	auto *layout = new QVBoxLayout(&dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);

	auto *header = new QLabel(
		QCoreApplication::translate("MeetingUI", "%1 (%2 messages)")
			.arg(title)
			.arg(messages.size()),
		&dialog);
	AppTheme::setStyleVariant(*header, "meeting-chat-sidebar-widget-titlelabel");
	layout->addWidget(header);

	auto *model = new OpenMeeting::MeetingChatModel(&dialog);
	model->setMessages(messages);
	auto *listView = new QListView(&dialog);
	listView->setObjectName(QStringLiteral("MessageListView"));
	listView->setModel(model);
	listView->setUniformItemSizes(false);
	listView->setLayoutMode(QListView::SinglePass);
	listView->setSelectionMode(QAbstractItemView::NoSelection);
	listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	listView->setResizeMode(QListView::Adjust);
	listView->setItemDelegate(new OpenMeeting::MeetingChatItemDelegate(listView));
	layout->addWidget(listView, 1);

	auto *btnRow = new QHBoxLayout();
	auto *exportBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Export Markdown"), &dialog);
	exportBtn->setObjectName(QStringLiteral("secondary"));
	exportBtn->setEnabled(!messages.isEmpty());
	connect(exportBtn, &QPushButton::clicked, &dialog, [&]() {
		const QString savePath = QFileDialog::getSaveFileName(
			&dialog,
			QCoreApplication::translate("MeetingUI", "Export Chat History"),
			QStringLiteral("meeting_chat_%1.md").arg(_meetingId),
			QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"),
			nullptr,
			QFileDialog::DontUseNativeDialog);
		if (savePath.isEmpty()) return;
		const QString md = OpenMeeting::MeetingChatStore::exportToMarkdown(title, _meetingId, messages);
		QSaveFile out(savePath);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(md.toUtf8()) < 0 || !out.commit()) {
			QMessageBox::critical(
				&dialog,
				QCoreApplication::translate("MeetingUI", "Export Failed"),
				QCoreApplication::translate("MeetingUI", "Unable to write chat history to the selected file."));
		}
	});

	auto *closeBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Close"), &dialog);
	closeBtn->setObjectName(QStringLiteral("secondary"));
	connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
	btnRow->addWidget(exportBtn);
	btnRow->addStretch();
	btnRow->addWidget(closeBtn);
	layout->addLayout(btnRow);

	AppTheme::makeDialogAdaptive(dialog, QSize(540, 560));
	installNativeDialogDecoration(dialog);
	dialog.exec();
}

void MeetingDetailDialog::openTranscriptAndMinutes() {
	const auto scope = OpenMeeting::MeetingTranscriptStore::accountScopeKey(
		_session.isLoggedIn(), _session.userId(), _session.serverBaseUrl());
	OpenMeeting::MeetingTranscriptStore store;
	bool archiveWritable = false;
	OpenMeeting::MeetingTranscriptArchive archive = store.loadArchive(scope, _meetingId, &archiveWritable);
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

	QDialog dialog(this);
	AppTheme::setTone(dialog, AppTheme::Tone::Dark);
	AppTheme::setStyleVariant(dialog, "meeting-chat-sidebar-widget-this-3");
	dialog.setWindowTitle(QCoreApplication::translate("MeetingUI", "Transcript & Minutes - %1").arg(title));
	dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);

	auto *layout = new QVBoxLayout(&dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(10);

	auto *header = new QLabel(
		QCoreApplication::translate("MeetingUI", "%1 (%2 segments)")
			.arg(title)
			.arg(archive.entries.size()),
		&dialog);
	AppTheme::setStyleVariant(*header, "meeting-chat-sidebar-widget-titlelabel");
	layout->addWidget(header);

	auto *tabs = new QTabWidget(&dialog);
	layout->addWidget(tabs, 1);

	// Tab 1: Structured Minutes
	auto *minutesTab = new QWidget(tabs);
	auto *minutesLayout = new QVBoxLayout(minutesTab);
	minutesLayout->setContentsMargins(10, 10, 10, 10);
	minutesLayout->setSpacing(8);

	auto *minutesMeta = new QLabel(minutesTab);
	AppTheme::setStyleVariant(*minutesMeta, "meeting-chat-sidebar-widget-timelabel");
	minutesLayout->addWidget(minutesMeta);

	auto *minutesToolbar = new QHBoxLayout();
	minutesToolbar->setSpacing(8);
	auto *regenBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "AI Regenerate"), minutesTab);
	regenBtn->setObjectName(QStringLiteral("primary"));
	regenBtn->setEnabled(!archive.entries.isEmpty());
	auto *editBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit"), minutesTab);
	editBtn->setObjectName(QStringLiteral("secondary"));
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
		const std::optional<bool> effectiveE2ee = archive.e2eeRequired.has_value()
			? archive.e2eeRequired
			: (_detail ? _detail->record.e2eeRequired : std::nullopt);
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
	MeetingUI::installEffect(transcriptTab, MeetingUI::EffectScene::Panel);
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
	AppTheme::styleChoiceControls(*speakerCombo, AppTheme::Tone::Dark);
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

	auto *btnRow = new QHBoxLayout();
	auto *exportBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Export Markdown"), &dialog);
	exportBtn->setObjectName(QStringLiteral("secondary"));
	exportBtn->setEnabled(!archive.isEmpty());
	connect(exportBtn, &QPushButton::clicked, &dialog, [&]() {
		const QString savePath = QFileDialog::getSaveFileName(
			&dialog,
			QCoreApplication::translate("MeetingUI", "Export Meeting Archive"),
			QStringLiteral("meeting_minutes_%1.md").arg(_meetingId),
			QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"),
			nullptr,
			QFileDialog::DontUseNativeDialog);
		if (savePath.isEmpty()) return;
		const QString md = OpenMeeting::MeetingTranscriptStore::exportFullArchiveMarkdown(archive);
		QSaveFile out(savePath);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(md.toUtf8()) < 0 || !out.commit()) {
			QMessageBox::critical(
				&dialog,
				QCoreApplication::translate("MeetingUI", "Export Failed"),
				QCoreApplication::translate("MeetingUI", "Unable to write archive to the selected file."));
		}
	});

	auto *closeBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Close"), &dialog);
	closeBtn->setObjectName(QStringLiteral("secondary"));
	connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
	btnRow->addWidget(exportBtn);
	btnRow->addStretch();
	btnRow->addWidget(closeBtn);
	layout->addLayout(btnRow);

	AppTheme::makeDialogAdaptive(dialog, QSize(720, 600));
	installNativeDialogDecoration(dialog);
	dialog.exec();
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
	_joinButton->setEnabled(enabled);
	_editButton->setEnabled(enabled);
	_cancelMeetingButton->setEnabled(enabled);
}

} // namespace MeetingUI
