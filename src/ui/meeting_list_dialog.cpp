// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/ui/app_theme.h"
#include "src/ui/meeting_list_dialog.h"
#include "src/ui/style/design_tokens.h"

#include "src/core/meeting_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/ui/meeting_list_delegate.h"
#include "src/ui/meeting_list_model.h"

#include <QtCore/QItemSelectionModel>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>

namespace MeetingUI {
namespace {

QWidget *createListPage(
		MeetingListModel *model,
		QListView **view,
		QLabel **stateLabel,
		QWidget *parent) {
	auto *page = new QWidget(parent);
	page->setAutoFillBackground(false);
	Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(12, 12, 12, 12);
	layout->setSpacing(8);

	*stateLabel = new QLabel(page);
	(*stateLabel)->setWordWrap(true);
	(*stateLabel)->setTextFormat(Qt::PlainText);
	(*stateLabel)->setAlignment(Qt::AlignCenter);
	Style::setTypographyRole(*(*stateLabel), Style::TypographyRole::Caption);
	Style::setSemanticState(*(*stateLabel), Style::SemanticState::Muted);
	layout->addWidget(*stateLabel);

	*view = new QListView(page);
	(*view)->setFrameShape(QFrame::NoFrame);
	(*view)->setAutoFillBackground(false);
	Style::setSurfaceRole(*(*view), Style::SurfaceRole::ContentTransparent);
	if (auto *vp = (*view)->viewport()) {
		vp->setAutoFillBackground(false);
		Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
	}
	(*view)->setModel(model);
	(*view)->setItemDelegate(new MeetingListDelegate(false, *view));
	(*view)->setSelectionMode(QAbstractItemView::SingleSelection);
	(*view)->setEditTriggers(QAbstractItemView::NoEditTriggers);
	(*view)->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	(*view)->setMouseTracking(true);
	(*view)->setUniformItemSizes(false);
	layout->addWidget(*view, 1);
	return page;
}

QString stateText(
		const OpenMeeting::MeetingListViewState &state,
		const MeetingListModel &model,
		bool history) {
	if (state.refreshing && !state.hasSnapshot) return QCoreApplication::translate("MeetingUI", "Loading meeting...");
	if (state.state == OpenMeeting::MeetingCatalogLoadState::Error && !state.hasSnapshot) {
		return QCoreApplication::translate("MeetingUI", "Unable to load meetings. Check your network and try again.");
	}
	if (model.rowCount() == 0) {
		if (model.isFiltering()) return QCoreApplication::translate("MeetingUI", "No matching meetings.");
		return history
			? QCoreApplication::translate("MeetingUI", "You have no past meetings.")
			: QCoreApplication::translate("MeetingUI", "No upcoming meetings.");
	}
	if (state.refreshing) return QCoreApplication::translate("MeetingUI", "Refreshing. Showing the last available results.");
	if (state.error.code != 0) return QCoreApplication::translate("MeetingUI", "Refresh failed. Showing the last available results.");
	return {};
}

Window::AppDialogOptions makeListDialogOptions() {
	Window::AppDialogOptions opts;
	opts.preferredSize = QSize(720, 620);
	opts.resizable = true;
	opts.adaptiveScroll = false;
	opts.effectScene = Cohavora::Effects::Scene::Panel;
	return opts;
}

} // namespace

MeetingListDialog::MeetingListDialog(
		OpenMeeting::MeetingCatalogController &controller,
		OpenMeeting::SessionManager &session,
		QWidget *parent)
	: AppDialog(parent, makeListDialogOptions())
	, _controller(controller)
	, _session(session) {
	setDialogTitle(QCoreApplication::translate("MeetingUI", "All Meetings"));
	setModal(true);
	setMinimumSize(620, 500);

	_upcomingModel = new MeetingListModel(this);
	_historyModel = new MeetingListModel(this);

	QWidget *bodyParent = contentWidget();
	auto *root = contentLayout();
	root->setContentsMargins(20, 16, 20, 16);
	root->setSpacing(12);
	auto *heading = new QLabel(QCoreApplication::translate("MeetingUI", "Meeting Schedule"), bodyParent);
	Style::setTypographyRole(*heading, Style::TypographyRole::Headline);
	heading->setFont(Style::fontFor(Style::TypographyRole::Headline));
	root->addWidget(heading);

	auto *toolbar = new QHBoxLayout();
	_searchEdit = new QLineEdit(bodyParent);
	_searchEdit->setClearButtonEnabled(true);
	_searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search by meeting title or creator"));
	_refreshButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Refresh"), bodyParent);
	_refreshButton->setObjectName(QStringLiteral("secondary"));
	Style::setControlRole(*_refreshButton, Style::ControlRole::Secondary);
	toolbar->addWidget(_searchEdit, 1);
	toolbar->addWidget(_refreshButton);
	root->addLayout(toolbar);

	_tabs = new QTabWidget(bodyParent);
	_tabs->addTab(
		createListPage(_upcomingModel, &_upcomingView, &_upcomingState, _tabs),
		QCoreApplication::translate("MeetingUI", "Upcoming and Active"));
	_tabs->addTab(
		createListPage(_historyModel, &_historyView, &_historyState, _tabs),
		QCoreApplication::translate("MeetingUI", "My Past Meetings"));
	root->addWidget(_tabs, 1);

	auto *closeButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Close"),
		Style::ControlRole::Secondary,
		false);
	closeButton->setObjectName(QStringLiteral("secondary"));
	_viewButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "View Details"),
		Style::ControlRole::Secondary,
		false);
	_viewButton->setObjectName(QStringLiteral("secondary"));
	_viewButton->setEnabled(false);
	_joinButton = addActionButton(
		QCoreApplication::translate("MeetingUI", "Join Meeting"),
		Style::ControlRole::Primary,
		true);
	_joinButton->setObjectName(QStringLiteral("primary"));
	_joinButton->setEnabled(false);

	applyThemeTone();
	AppTheme::observeChanges(*this, [this] { applyThemeTone(); });

	connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(_refreshButton, &QPushButton::clicked, this, [this] { refreshCurrent(); });
	connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
		_upcomingModel->setSearchText(text);
		_historyModel->setSearchText(text);
		updateUpcoming();
		updateHistory();
	});
	connect(_tabs, &QTabWidget::currentChanged, this, [this](int) {
		const auto &state = _tabs->currentIndex() == 0
			? _controller.upcomingState() : _controller.historyState();
		if (state.state == OpenMeeting::MeetingCatalogLoadState::Idle) refreshCurrent();
		updateCommandButtons();
	});
	connect(_upcomingView, &QListView::activated, this,
		[this](const QModelIndex &index) { activateIndex(_upcomingView, index); });
	connect(_historyView, &QListView::activated, this,
		[this](const QModelIndex &index) { activateIndex(_historyView, index); });
	auto selectionChanged = [this] { updateCommandButtons(); };
	connect(_upcomingView->selectionModel(), &QItemSelectionModel::selectionChanged,
		this, [selectionChanged] { selectionChanged(); });
	connect(_historyView->selectionModel(), &QItemSelectionModel::selectionChanged,
		this, [selectionChanged] { selectionChanged(); });
	connect(_viewButton, &QPushButton::clicked, this, [this] {
		auto *view = _tabs->currentIndex() == 0 ? _upcomingView : _historyView;
		activateIndex(view, view->currentIndex());
	});
	connect(_joinButton, &QPushButton::clicked, this,
		[this] { requestSelectedJoin(); });

	connect(&_controller, &OpenMeeting::MeetingCatalogController::upcomingChanged,
		this, [this] { updateUpcoming(); });
	connect(&_controller, &OpenMeeting::MeetingCatalogController::historyChanged,
		this, [this] { updateHistory(); });
	connect(&_session, &OpenMeeting::SessionManager::authenticationReset,
		this, [this](quint64) { reject(); });

	updateUpcoming();
	updateHistory();
	if (_controller.upcomingState().state == OpenMeeting::MeetingCatalogLoadState::Idle) {
		_controller.refreshUpcoming();
	}
}

void MeetingListDialog::updateUpcoming() {
	updatePage(
		_controller.upcomingState(),
		_upcomingModel,
		_upcomingView,
		_upcomingState,
		false);
}

void MeetingListDialog::updateHistory() {
	updatePage(
		_controller.historyState(),
		_historyModel,
		_historyView,
		_historyState,
		true);
}

void MeetingListDialog::updatePage(
		const OpenMeeting::MeetingListViewState &state,
		MeetingListModel *model,
		QListView *view,
		QLabel *stateLabel,
		bool history) {
	model->setCurrentUserId(_session.userId());
	model->setMeetings(state.meetings, history, history ? _session.userId() : QString());
	const auto message = stateText(state, *model, history);
	stateLabel->setText(message);
	stateLabel->setVisible(!message.isEmpty());
	view->setVisible(model->rowCount() > 0);
	if ((_tabs->currentIndex() == (history ? 1 : 0))) {
		_refreshButton->setEnabled(!state.refreshing);
		updateCommandButtons();
	}
}

void MeetingListDialog::activateIndex(QListView *view, const QModelIndex &index) {
	if (!index.isValid() || index.model() != view->model()) return;
	const auto meetingId = index.data(MeetingIdRole).toString();
	if (!meetingId.isEmpty()) emit meetingActivated(meetingId);
}

void MeetingListDialog::requestSelectedJoin() {
	if (_tabs->currentIndex() != 0) return;
	const auto index = _upcomingView->currentIndex();
	const auto *meeting = _upcomingModel->meetingAt(index.row());
	if (!meeting || (meeting->status != OpenMeeting::MeetingStatus::Scheduled &&
		meeting->status != OpenMeeting::MeetingStatus::InProgress)) return;
	emit joinRequested(meeting->meetingId);
}

void MeetingListDialog::updateCommandButtons() {
	auto *view = _tabs->currentIndex() == 0 ? _upcomingView : _historyView;
	const auto index = view->currentIndex();
	_viewButton->setEnabled(index.isValid());

	bool canJoin = false;
	if (_tabs->currentIndex() == 0 && index.isValid()) {
		if (const auto *meeting = _upcomingModel->meetingAt(index.row())) {
			canJoin = meeting->status == OpenMeeting::MeetingStatus::Scheduled ||
				meeting->status == OpenMeeting::MeetingStatus::InProgress;
		}
	}
	_joinButton->setEnabled(canJoin);
}

void MeetingListDialog::applyThemeTone() {
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
		? AppTheme::Tone::Dark
		: AppTheme::Tone::Light;
	AppTheme::setTone(*this, tone);
	AppTheme::styleChoiceControls(*this, tone);
	if (_upcomingView && _upcomingView->viewport()) {
		_upcomingView->viewport()->update();
	}
	if (_historyView && _historyView->viewport()) {
		_historyView->viewport()->update();
	}
}

void MeetingListDialog::refreshCurrent() {
	if (_tabs->currentIndex() == 0) {
		if (!_controller.upcomingState().refreshing) _controller.refreshUpcoming();
	} else {
		if (!_controller.historyState().refreshing) _controller.refreshHistory();
	}
}

} // namespace MeetingUI
