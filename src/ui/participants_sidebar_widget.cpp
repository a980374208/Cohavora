// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/ui/participants_sidebar_widget.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"
#include "src/net/session_manager.h"

#include <QtCore/QDebug>
#include <QtWidgets/QAction>
#include <QtGui/QPainter>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;

ParticipantsSidebarWidget::ParticipantsSidebarWidget(std::shared_ptr<MeetingCoordinator> coordinator, QWidget *parent)
    : QWidget(parent)
    , _coordinator(coordinator) {
    MeetingUI::AppTheme::setTone(*this, MeetingUI::AppTheme::Tone::Dark);
    setupUi();

    if (_coordinator) {
        connect(_coordinator.get(), &MeetingCoordinator::participantsUpdated,
                this, &ParticipantsSidebarWidget::updateParticipants);
        updateParticipants(_coordinator->participants());
    }
}

void ParticipantsSidebarWidget::setupUi() {
    setMinimumWidth(280);
    MeetingUI::AppTheme::setStyleVariant(*this, "participants-sidebar-widget-this");
    setObjectName("ParticipantsSidebar");

    auto *mainLayout = new QVBoxLayout(this);
    // Keep the 6 DIP scrollbar outside the meeting window's 8 DIP resize band.
    mainLayout->setContentsMargins(2, 0, 8, 0);
    mainLayout->setSpacing(0);

    // 1. Header
    auto *headerWidget = new QWidget(this);
    headerWidget->setMinimumHeight(56);
    headerWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(16, 0, 12, 0);

    _titleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Participants (0)"), headerWidget);
    _titleLabel->setObjectName("SidebarTitle");
    _titleLabel->setWordWrap(true);

    _closeBtn = new QPushButton(QString::fromUtf8("✕"), headerWidget);
    _closeBtn->setObjectName("CloseBtn");
    _closeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close"));
    _closeBtn->setToolTip(_closeBtn->accessibleName());
    _closeBtn->setCursor(Qt::PointingHandCursor);
    connect(_closeBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::closeRequested);

    headerLayout->addWidget(_titleLabel);
    MeetingUI::installHeaderEffect(headerWidget, headerLayout);
    headerLayout->addWidget(_closeBtn);
    mainLayout->addWidget(headerWidget);

    // 2. Search box
    auto *searchContainer = new QWidget(this);
    auto *searchLayout = new QHBoxLayout(searchContainer);
    searchLayout->setContentsMargins(12, 4, 12, 8);

    _searchEdit = new QLineEdit(searchContainer);
    _searchEdit->setObjectName("SearchEdit");
    _searchEdit->setMinimumHeight(34);
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search participants..."));
    _searchEdit->setClearButtonEnabled(true);
    connect(_searchEdit, &QLineEdit::textChanged, this, &ParticipantsSidebarWidget::onSearchTextChanged);
    searchLayout->addWidget(_searchEdit);
    mainLayout->addWidget(searchContainer);

    _mediaStatusLabel = new QLabel(this);
    _mediaStatusLabel->setObjectName("participantLocalMediaStatus");
    _mediaStatusLabel->setWordWrap(true);
    _mediaStatusLabel->setContentsMargins(12, 0, 12, 8);
    _mediaStatusLabel->hide();
    mainLayout->addWidget(_mediaStatusLabel);

    // 3. Participants list (QListView + Model/Delegate)
    _listModel = new ParticipantListModel(this);
    _proxyModel = new ParticipantFilterProxyModel(this);
    _proxyModel->setSourceModel(_listModel);

    _listView = new QListView(this);
    _listView->setObjectName("ParticipantList");
    _listView->setModel(_proxyModel);
    _listView->setUniformItemSizes(true);
    // Keep the full scroll range during media-state relayouts. Batched layout
    // temporarily reports only its first 100 rows and clamps a scrolled view.
    _listView->setLayoutMode(QListView::SinglePass);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);

    _itemDelegate = new ParticipantItemDelegate(this);
    _listView->setItemDelegate(_itemDelegate);

    connect(_itemDelegate, &ParticipantItemDelegate::micClicked, this, &ParticipantsSidebarWidget::onMicClicked);
    connect(_itemDelegate, &ParticipantItemDelegate::cameraClicked, this, &ParticipantsSidebarWidget::onCameraClicked);
    connect(_itemDelegate, &ParticipantItemDelegate::moreClicked, this, &ParticipantsSidebarWidget::onMoreClicked);

    mainLayout->addWidget(_listView, 1);

    // 4. Bottom all-participant control panel
    _bottomPanel = new QWidget(this);
    _bottomPanel->setObjectName("BottomPanel");
    _bottomPanel->setMinimumHeight(52);
    auto *bottomLayout = new QHBoxLayout(_bottomPanel);
    bottomLayout->setContentsMargins(12, 0, 12, 0);
    bottomLayout->setSpacing(10);

    _muteAllBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Mute All"), _bottomPanel);
    _muteAllBtn->setObjectName("MuteAllBtn");
    _muteAllBtn->setCursor(Qt::PointingHandCursor);
    connect(_muteAllBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onMuteAllClicked);

    _unmuteAllBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Unmute"), _bottomPanel);
    _unmuteAllBtn->setObjectName("UnmuteAllBtn");
    _unmuteAllBtn->setCursor(Qt::PointingHandCursor);
    connect(_unmuteAllBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onUnmuteAllClicked);

    _lowerAllHandsBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Lower All Hands"), _bottomPanel);
    _lowerAllHandsBtn->setObjectName("LowerAllHandsBtn");
    _lowerAllHandsBtn->setCursor(Qt::PointingHandCursor);
    connect(_lowerAllHandsBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onLowerAllHandsClicked);

    bottomLayout->addWidget(_muteAllBtn, 1);
    bottomLayout->addWidget(_unmuteAllBtn, 1);
    bottomLayout->addWidget(_lowerAllHandsBtn, 1);
    mainLayout->addWidget(_bottomPanel);

    updateHostControlsVisibility();
}

void ParticipantsSidebarWidget::updateParticipants(const std::vector<ParticipantInfo> &participants) {
    std::vector<ParticipantInfo> visible;
    visible.reserve(participants.size());
    for (const auto &p : participants) {
        if (!p.isAgent) {
            visible.push_back(p);
        }
    }
    _listModel->setParticipants(visible);
    QString mId = _coordinator ? _coordinator->currentMeetingId() : "";
    if (!mId.isEmpty()) {
        _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Participants (%1) · Meeting ID: %2").arg(visible.size()).arg(mId));
    } else {
        _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Participants (%1)").arg(visible.size()));
    }
    updateHostControlsVisibility();
}

void ParticipantsSidebarWidget::updateHostControlsVisibility() {
    bool isHostUser = _coordinator ? _coordinator->isHost() : false;
    _bottomPanel->setVisible(isHostUser);
    if (_lowerAllHandsBtn && _coordinator) {
        bool anyRaised = false;
        for (const auto &p : _coordinator->participants()) {
            if (!p.isAgent && p.isHandRaised) {
                anyRaised = true;
                break;
            }
        }
        _lowerAllHandsBtn->setEnabled(anyRaised);
    }
}

void ParticipantsSidebarWidget::setLocalMediaPreparation(
        std::optional<bool> audioMuted, std::optional<bool> videoEnabled,
        const QString &error) {
    _pendingAudioMuted = audioMuted;
    _pendingVideoEnabled = videoEnabled;
    const bool preparing = audioMuted.has_value() || videoEnabled.has_value();
    _mediaStatusLabel->setText(preparing
        ? QCoreApplication::translate("MeetingUI", "Preparing audio and video devices...") : error);
    _mediaStatusLabel->setVisible(preparing || !error.isEmpty());
}

void ParticipantsSidebarWidget::onSearchTextChanged(const QString &text) {
    _proxyModel->setSearchKeyword(text);
}

void ParticipantsSidebarWidget::onMicClicked(const QString &identity) {
    if (!_coordinator) return;

    ParticipantInfo target = _listModel->findParticipantById(identity);
    if (target.identity.isEmpty()) return;

    if (target.isLocal) {
        emit localMicrophoneRequested(!_pendingAudioMuted.value_or(target.isAudioMuted));
    } else if (_coordinator->isHost()) {
        // Host controls remote participant
        bool newMute = !target.isAudioMuted;
        _coordinator->requestParticipantMicrophone(target.identity, !newMute);
    }
}

void ParticipantsSidebarWidget::onCameraClicked(const QString &identity) {
    if (!_coordinator) return;

    ParticipantInfo target = _listModel->findParticipantById(identity);
    if (target.identity.isEmpty()) return;

    if (target.isLocal) {
        emit localCameraRequested(!_pendingVideoEnabled.value_or(target.isVideoEnabled));
    } else if (_coordinator->isHost()) {
        // Host controls remote participant camera
        bool newEnable = !target.isVideoEnabled;
        _coordinator->requestParticipantCamera(target.identity, newEnable);
    }
}

void ParticipantsSidebarWidget::onMoreClicked(const QString &identity, const QPoint &globalPos) {
    if (!_coordinator) return;

    ParticipantInfo target = _listModel->findParticipantById(identity);
    if (target.identity.isEmpty()) return;

    QMenu menu(this);
    MeetingUI::AppTheme::styleMenu(menu, MeetingUI::AppTheme::Tone::Dark);

    if (target.isLocal) {
        const bool audioMuted = _pendingAudioMuted.value_or(target.isAudioMuted);
        const bool videoEnabled = _pendingVideoEnabled.value_or(target.isVideoEnabled);
        // Local user menu
        auto *infoAct = menu.addAction(QCoreApplication::translate("MeetingUI", "Role: Local Participant"));
        infoAct->setEnabled(false);
        auto *toggleMicAct = menu.addAction(audioMuted ? QCoreApplication::translate("MeetingUI", "Enable Microphone") : QCoreApplication::translate("MeetingUI", "Mute Myself"));
        toggleMicAct->setObjectName("participantLocalMicrophoneAction");
        connect(toggleMicAct, &QAction::triggered, this, [this, identity]() {
            onMicClicked(identity);
        });
        auto *toggleCamAct = menu.addAction(videoEnabled ? QCoreApplication::translate("MeetingUI", "Turn Off Camera") : QCoreApplication::translate("MeetingUI", "Turn On Camera"));
        toggleCamAct->setObjectName("participantLocalCameraAction");
        connect(toggleCamAct, &QAction::triggered, this, [this, identity]() {
            onCameraClicked(identity);
        });
        const bool handRaised = _coordinator->isLocalHandRaised();
        auto *toggleHandAct = menu.addAction(handRaised
            ? QCoreApplication::translate("MeetingUI", "Lower Hand")
            : QCoreApplication::translate("MeetingUI", "Raise Hand"));
        toggleHandAct->setObjectName(QStringLiteral("participantLocalHandAction"));
        connect(toggleHandAct, &QAction::triggered, this, [this]() {
            _coordinator->toggleLocalHandRaised();
        });
    } else {
        // Remote participant
        bool canAdmin = _coordinator->isHost();
        if (canAdmin) {
            auto *toggleMic = menu.addAction(target.isAudioMuted ? QCoreApplication::translate("MeetingUI", "Request Unmute") : QCoreApplication::translate("MeetingUI", "Mute Participant"));
            connect(toggleMic, &QAction::triggered, this, [this, target]() {
                _coordinator->requestParticipantMicrophone(target.identity, target.isAudioMuted);
            });

            auto *toggleCam = menu.addAction(target.isVideoEnabled ? QCoreApplication::translate("MeetingUI", "Turn Off Participant Video") : QCoreApplication::translate("MeetingUI", "Request Camera On"));
            connect(toggleCam, &QAction::triggered, this, [this, target]() {
                _coordinator->requestParticipantCamera(target.identity, !target.isVideoEnabled);
            });

            if (target.isHandRaised) {
                auto *lowerHandAct = menu.addAction(QCoreApplication::translate("MeetingUI", "Lower Hand"));
                lowerHandAct->setObjectName(QStringLiteral("participantLowerHandAction"));
                connect(lowerHandAct, &QAction::triggered, this, [this, target]() {
                    _coordinator->lowerParticipantHand(target.identity);
                });
            }

            menu.addSeparator();

            auto *transferAct = menu.addAction(QCoreApplication::translate("MeetingUI", "Transfer Host"));
            connect(transferAct, &QAction::triggered, this, [this, target]() {
                auto ret = QMessageBox::question(this, QCoreApplication::translate("MeetingUI", "Transfer Host"),
                    QCoreApplication::translate("MeetingUI", "Transfer host permissions to \"%1\"?").arg(target.name));
                if (ret == QMessageBox::Yes) {
                    _coordinator->transferHost(target.identity);
                }
            });

            auto *kickAct = menu.addAction(QCoreApplication::translate("MeetingUI", "Remove from Meeting"));
            connect(kickAct, &QAction::triggered, this, [this, target]() {
                auto ret = QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Confirm Removal"),
                    QCoreApplication::translate("MeetingUI", "Remove \"%1\" from this meeting?").arg(target.name),
                    QMessageBox::Yes | QMessageBox::Cancel);
                if (ret == QMessageBox::Yes) {
                    _coordinator->kickParticipant(target.identity, QCoreApplication::translate("MeetingUI", "Removed from the meeting by the host"));
                }
            });
        } else {
            auto *infoAct = menu.addAction(QCoreApplication::translate("MeetingUI", "Participant: %1").arg(target.name));
            infoAct->setEnabled(false);
        }
    }

    menu.exec(globalPos);
}

void ParticipantsSidebarWidget::onMuteAllClicked() {
    if (!_coordinator || !_coordinator->isHost()) return;
    const auto title = QCoreApplication::translate("MeetingUI", "Mute All");
    QMessageBox confirmation(QMessageBox::Question, title,
        QCoreApplication::translate("MeetingUI", "Mute all participants?"),
        QMessageBox::Yes | QMessageBox::No, this);
    confirmation.setObjectName(QStringLiteral("MuteAllConfirmation"));
    confirmation.setDefaultButton(QMessageBox::Yes);
    confirmation.setEscapeButton(QMessageBox::No);
    confirmation.button(QMessageBox::Yes)->setObjectName(QStringLiteral("ConfirmMuteAll"));
    confirmation.button(QMessageBox::No)->setObjectName(QStringLiteral("CancelMuteAll"));
    if (confirmation.exec() == QMessageBox::Yes) {
        _coordinator->muteAllParticipants(true);
    }
}

void ParticipantsSidebarWidget::onUnmuteAllClicked() {
    if (!_coordinator || !_coordinator->isHost()) return;
    _coordinator->muteAllParticipants(false);
}

void ParticipantsSidebarWidget::onLowerAllHandsClicked() {
    if (!_coordinator || !_coordinator->isHost()) return;
    _coordinator->lowerAllHands();
}

void ParticipantsSidebarWidget::paintEvent(QPaintEvent *e) {
    Q_UNUSED(e);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    // 1. Fill main background color
    p.fillRect(rect(), Theme::color(Theme::ColorRole::Surface));

    // 2. Prominent yet subtle 3D dual-layer divider
    // Stage-side deep shadow baseline (x=0)
    p.setPen(QPen(Theme::color(Theme::ColorRole::Border), 1));
    p.drawLine(0, 0, 0, height());

    // Sidebar-side medium cool-gray highlight divider (x=1) - clearly defines panel edge
    p.setPen(QPen(Theme::color(Theme::ColorRole::Border), 1));
    p.drawLine(1, 0, 1, height());

    // 3. Subtle edge ambient depth shadow (x=2 ~ 10)
    QLinearGradient shadow(2, 0, 10, 0);
    shadow.setColorAt(0.0, QColor(0, 0, 0, 45));
    shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
    p.fillRect(QRect(2, 0, 8, height()), shadow);
}

} // namespace OpenMeeting
