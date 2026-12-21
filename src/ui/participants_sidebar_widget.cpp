// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/ui/participants_sidebar_widget.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/window/app_surface_host.h"
#include "src/net/session_manager.h"

#include <QtCore/QDebug>
#include <QtCore/QEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtWidgets/QAccessibleWidget>
#include <QtCore/qglobal.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QAction>
#else
#include <QtWidgets/QAction>
#endif
#include <QtWidgets/QFrame>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;
namespace Style = MeetingUI::Style;

namespace {

class ParticipantsGlassTint final : public QWidget {
public:
    explicit ParticipantsGlassTint(QWidget *parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("ParticipantsGlassTint"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        const auto *parent = parentWidget();
        const auto *bg = parent
            ? parent->findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)
            : nullptr;
        if (!bg || !bg->isVisible()) {
            return;
        }
        QPainter p(this);
        p.fillRect(rect(), Style::resolveGlassPalette().sidebar);
    }
};

class ParticipantsLeftEdgeShadowStrip final : public QWidget {
public:
    explicit ParticipantsLeftEdgeShadowStrip(QWidget *parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("ParticipantsLeftEdgeShadow"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        if (width() <= 0 || height() <= 0) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);

        const QColor borderColor = Theme::color(Theme::ColorRole::Border);
        p.setPen(QPen(borderColor, 1));
        p.drawLine(0, 0, 0, height());
        p.drawLine(1, 0, 1, height());

        QLinearGradient shadow(2, 0, 10, 0);
        shadow.setColorAt(0.0, QColor(0, 0, 0, 45));
        shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(QRect(2, 0, 8, height()), shadow);
    }
};

class ParticipantsAccessibleDecoration final : public QAccessibleWidget {
public:
    explicit ParticipantsAccessibleDecoration(QWidget *widget)
        : QAccessibleWidget(widget, QAccessible::NoRole) {}
    int childCount() const override { return 0; }
    QAccessibleInterface *child(int) const override { return nullptr; }
    int indexOfChild(const QAccessibleInterface *) const override { return -1; }
    QAccessibleInterface *childAt(int, int) const override { return nullptr; }
    QRect rect() const override { return {}; }
    QAccessible::State state() const override {
        QAccessible::State s;
        s.invisible = true;
        return s;
    }
};

QAccessibleInterface *participantsDecorationFactory(const QString &, QObject *object) {
    if (auto *tint = dynamic_cast<ParticipantsGlassTint *>(object)) {
        return new ParticipantsAccessibleDecoration(tint);
    }
    if (auto *strip = dynamic_cast<ParticipantsLeftEdgeShadowStrip *>(object)) {
        return new ParticipantsAccessibleDecoration(strip);
    }
    return nullptr;
}

void ensureParticipantsAccessibleFactory() {
    static const bool installed = [] {
        QAccessible::installFactory(participantsDecorationFactory);
        return true;
    }();
    Q_UNUSED(installed);
}

} // namespace

ParticipantsSidebarWidget::ParticipantsSidebarWidget(std::shared_ptr<MeetingCoordinator> coordinator, QWidget *parent)
    : QWidget(parent)
    , _coordinator(coordinator) {
    ensureParticipantsAccessibleFactory();
    Theme::setTone(*this, Theme::Tone::Dark);
    setupUi();
    Theme::observeChanges(*this, [this]() {
        syncOverlayLayers();
        update();
    });

    if (_coordinator) {
        connect(_coordinator.get(), &MeetingCoordinator::participantsUpdated,
                this, &ParticipantsSidebarWidget::updateParticipants);
        updateParticipants(_coordinator->participants());
    }
    syncStandaloneSurfaceHost();
}

void ParticipantsSidebarWidget::setupUi() {
    setMinimumWidth(280);
    setObjectName("ParticipantsSidebar");
    Style::setSurfaceRole(*this, Style::SurfaceRole::Sidebar);

    _glassTint = new ParticipantsGlassTint(this);

    auto *mainLayout = new QVBoxLayout(this);
    // Keep the 6 DIP scrollbar outside the meeting window's 8 DIP resize band.
    mainLayout->setContentsMargins(2, 0, 8, 0);
    mainLayout->setSpacing(0);

    // 1. Header
    auto *headerWidget = new QWidget(this);
    Style::setSurfaceRole(*headerWidget, Style::SurfaceRole::ContentTransparent);
    headerWidget->setMinimumHeight(56);
    headerWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(16, 0, 12, 0);

    _titleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Participants (0)"), headerWidget);
    _titleLabel->setObjectName("SidebarTitle");
    _titleLabel->setWordWrap(true);
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Subtitle);

    _closeBtn = new QPushButton(QString::fromUtf8("✕"), headerWidget);
    _closeBtn->setObjectName("CloseBtn");
    _closeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close"));
    _closeBtn->setToolTip(_closeBtn->accessibleName());
    _closeBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_closeBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeBtn, Style::SizeVariant::Compact);
    connect(_closeBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::closeRequested);

    headerLayout->addWidget(_titleLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(_closeBtn);
    mainLayout->addWidget(headerWidget);

    // 2. Search box
    auto *searchContainer = new QWidget(this);
    Style::setSurfaceRole(*searchContainer, Style::SurfaceRole::ContentTransparent);
    auto *searchLayout = new QHBoxLayout(searchContainer);
    searchLayout->setContentsMargins(12, 4, 12, 8);

    _searchEdit = new QLineEdit(searchContainer);
    _searchEdit->setObjectName("SearchEdit");
    _searchEdit->setMinimumHeight(34);
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search participants..."));
    _searchEdit->setClearButtonEnabled(true);
    Style::setSurfaceRole(*_searchEdit, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*_searchEdit, Style::SizeVariant::Normal);
    connect(_searchEdit, &QLineEdit::textChanged, this, &ParticipantsSidebarWidget::onSearchTextChanged);
    searchLayout->addWidget(_searchEdit);
    mainLayout->addWidget(searchContainer);

    _mediaStatusLabel = new QLabel(this);
    _mediaStatusLabel->setObjectName("participantLocalMediaStatus");
    _mediaStatusLabel->setWordWrap(true);
    _mediaStatusLabel->setContentsMargins(12, 0, 12, 8);
    Style::setTypographyRole(*_mediaStatusLabel, Style::TypographyRole::Caption);
    _mediaStatusLabel->hide();
    mainLayout->addWidget(_mediaStatusLabel);

    // 3. Participants list (QListView + Model/Delegate)
    _listModel = new ParticipantListModel(this);
    _proxyModel = new ParticipantFilterProxyModel(this);
    _proxyModel->setSourceModel(_listModel);

    _listView = new QListView(this);
    _listView->setObjectName("ParticipantList");
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_listView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _listView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    _listView->setModel(_proxyModel);
    _listView->setUniformItemSizes(true);
    // Keep the full scroll range during media-state relayouts. Batched layout
    // temporarily reports only its first 100 rows and clamps a scrolled view.
    _listView->setLayoutMode(QListView::SinglePass);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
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
    Style::setSurfaceRole(*_bottomPanel, Style::SurfaceRole::ContentTransparent);
    auto *bottomLayout = new QHBoxLayout(_bottomPanel);
    bottomLayout->setContentsMargins(12, 0, 12, 0);
    bottomLayout->setSpacing(10);

    _muteAllBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Mute All"), _bottomPanel);
    _muteAllBtn->setObjectName("MuteAllBtn");
    _muteAllBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_muteAllBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_muteAllBtn, Style::SizeVariant::Compact);
    connect(_muteAllBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onMuteAllClicked);

    _unmuteAllBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Unmute"), _bottomPanel);
    _unmuteAllBtn->setObjectName("UnmuteAllBtn");
    _unmuteAllBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_unmuteAllBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_unmuteAllBtn, Style::SizeVariant::Compact);
    connect(_unmuteAllBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onUnmuteAllClicked);

    _lowerAllHandsBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Lower All Hands"), _bottomPanel);
    _lowerAllHandsBtn->setObjectName("LowerAllHandsBtn");
    _lowerAllHandsBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_lowerAllHandsBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_lowerAllHandsBtn, Style::SizeVariant::Compact);
    connect(_lowerAllHandsBtn, &QPushButton::clicked, this, &ParticipantsSidebarWidget::onLowerAllHandsClicked);

    bottomLayout->addWidget(_muteAllBtn, 1);
    bottomLayout->addWidget(_unmuteAllBtn, 1);
    bottomLayout->addWidget(_lowerAllHandsBtn, 1);
    mainLayout->addWidget(_bottomPanel);

    _leftEdgeShadowStrip = new ParticipantsLeftEdgeShadowStrip(this);
    syncOverlayLayers();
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

    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    MeetingUI::AppTheme::styleMenu(*menu, MeetingUI::AppTheme::Tone::Dark);
    QPointer<ParticipantsSidebarWidget> self(this);

    if (target.isLocal) {
        const bool audioMuted = _pendingAudioMuted.value_or(target.isAudioMuted);
        const bool videoEnabled = _pendingVideoEnabled.value_or(target.isVideoEnabled);
        // Local user menu
        auto *infoAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Role: Local Participant"));
        infoAct->setEnabled(false);
        auto *toggleMicAct = menu->addAction(audioMuted ? QCoreApplication::translate("MeetingUI", "Enable Microphone") : QCoreApplication::translate("MeetingUI", "Mute Myself"));
        toggleMicAct->setObjectName("participantLocalMicrophoneAction");
        connect(toggleMicAct, &QAction::triggered, this, [self, identity]() {
            if (self) self->onMicClicked(identity);
        });
        auto *toggleCamAct = menu->addAction(videoEnabled ? QCoreApplication::translate("MeetingUI", "Turn Off Camera") : QCoreApplication::translate("MeetingUI", "Turn On Camera"));
        toggleCamAct->setObjectName("participantLocalCameraAction");
        connect(toggleCamAct, &QAction::triggered, this, [self, identity]() {
            if (self) self->onCameraClicked(identity);
        });
        const bool handRaised = _coordinator->isLocalHandRaised();
        auto *toggleHandAct = menu->addAction(handRaised
            ? QCoreApplication::translate("MeetingUI", "Lower Hand")
            : QCoreApplication::translate("MeetingUI", "Raise Hand"));
        toggleHandAct->setObjectName(QStringLiteral("participantLocalHandAction"));
        connect(toggleHandAct, &QAction::triggered, this, [self]() {
            if (self && self->_coordinator) self->_coordinator->toggleLocalHandRaised();
        });
    } else {
        // Remote participant
        bool canAdmin = _coordinator->isHost();
        if (canAdmin) {
            auto *toggleMic = menu->addAction(target.isAudioMuted ? QCoreApplication::translate("MeetingUI", "Request Unmute") : QCoreApplication::translate("MeetingUI", "Mute Participant"));
            connect(toggleMic, &QAction::triggered, this, [self, target]() {
                if (self && self->_coordinator) self->_coordinator->requestParticipantMicrophone(target.identity, target.isAudioMuted);
            });

            auto *toggleCam = menu->addAction(target.isVideoEnabled ? QCoreApplication::translate("MeetingUI", "Turn Off Participant Video") : QCoreApplication::translate("MeetingUI", "Request Camera On"));
            connect(toggleCam, &QAction::triggered, this, [self, target]() {
                if (self && self->_coordinator) self->_coordinator->requestParticipantCamera(target.identity, !target.isVideoEnabled);
            });

            if (target.isHandRaised) {
                auto *lowerHandAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Lower Hand"));
                lowerHandAct->setObjectName(QStringLiteral("participantLowerHandAction"));
                connect(lowerHandAct, &QAction::triggered, this, [self, target]() {
                    if (self && self->_coordinator) self->_coordinator->lowerParticipantHand(target.identity);
                });
            }

            menu->addSeparator();

            auto *transferAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Transfer Host"));
            connect(transferAct, &QAction::triggered, this, [self, target]() {
                if (!self || !self->_coordinator) return;
                auto *box = new QMessageBox(
                    QMessageBox::Question,
                    QCoreApplication::translate("MeetingUI", "Transfer Host"),
                    QCoreApplication::translate("MeetingUI", "Transfer host permissions to \"%1\"?").arg(target.name),
                    QMessageBox::Yes | QMessageBox::No,
                    self);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->setWindowModality(Qt::WindowModal);
                QPointer<QMessageBox> boxGuard(box);
                connect(box, &QMessageBox::finished, self, [self, boxGuard, target](int result) {
                    if (result == QMessageBox::Yes && self && self->_coordinator) {
                        self->_coordinator->transferHost(target.identity);
                    }
                    if (boxGuard) boxGuard->deleteLater();
                });
                box->open();
            });

            auto *kickAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Remove from Meeting"));
            connect(kickAct, &QAction::triggered, this, [self, target]() {
                if (!self || !self->_coordinator) return;
                auto *box = new QMessageBox(
                    QMessageBox::Warning,
                    QCoreApplication::translate("MeetingUI", "Confirm Removal"),
                    QCoreApplication::translate("MeetingUI", "Remove \"%1\" from this meeting?").arg(target.name),
                    QMessageBox::Yes | QMessageBox::Cancel,
                    self);
                box->setAttribute(Qt::WA_DeleteOnClose);
                box->setWindowModality(Qt::WindowModal);
                QPointer<QMessageBox> boxGuard(box);
                connect(box, &QMessageBox::finished, self, [self, boxGuard, target](int result) {
                    if (result == QMessageBox::Yes && self && self->_coordinator) {
                        self->_coordinator->kickParticipant(target.identity, QCoreApplication::translate("MeetingUI", "Removed from the meeting by the host"));
                    }
                    if (boxGuard) boxGuard->deleteLater();
                });
                box->open();
            });
        } else {
            auto *infoAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Participant: %1").arg(target.name));
            infoAct->setEnabled(false);
        }
    }

    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->popup(globalPos);
}

void ParticipantsSidebarWidget::onMuteAllClicked() {
    if (!_coordinator || !_coordinator->isHost()) return;
    const auto title = QCoreApplication::translate("MeetingUI", "Mute All");
    auto *confirmation = new QMessageBox(QMessageBox::Question, title,
        QCoreApplication::translate("MeetingUI", "Mute all participants?"),
        QMessageBox::Yes | QMessageBox::No, this);
    confirmation->setAttribute(Qt::WA_DeleteOnClose);
    confirmation->setWindowModality(Qt::WindowModal);
    confirmation->setObjectName(QStringLiteral("MuteAllConfirmation"));
    confirmation->setDefaultButton(QMessageBox::Yes);
    confirmation->setEscapeButton(QMessageBox::No);
    confirmation->button(QMessageBox::Yes)->setObjectName(QStringLiteral("ConfirmMuteAll"));
    confirmation->button(QMessageBox::No)->setObjectName(QStringLiteral("CancelMuteAll"));
    QPointer<ParticipantsSidebarWidget> self(this);
    QPointer<QMessageBox> boxGuard(confirmation);
    connect(confirmation, &QMessageBox::finished, this, [self, boxGuard](int result) {
        if (result == QMessageBox::Yes && self && self->_coordinator && self->_coordinator->isHost()) {
            self->_coordinator->muteAllParticipants(true);
        }
        if (boxGuard) boxGuard->deleteLater();
    });
    confirmation->open();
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
    p.fillRect(rect(), Theme::color(Theme::ColorRole::Surface));
}

void ParticipantsSidebarWidget::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    syncOverlayLayers();
}

void ParticipantsSidebarWidget::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    syncStandaloneSurfaceHost();
    syncOverlayLayers();
}

void ParticipantsSidebarWidget::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if (e && e->type() == QEvent::ParentChange) {
        syncStandaloneSurfaceHost();
    }
}

void ParticipantsSidebarWidget::syncStandaloneSurfaceHost() {
    if (parentWidget() != nullptr) {
        if (_standaloneSurfaceHost) {
            _standaloneSurfaceHost->retire();
            _standaloneSurfaceHost->deleteLater();
            _standaloneSurfaceHost.clear();
        }
    } else if (!_standaloneSurfaceHost) {
        _standaloneSurfaceHost = new MeetingUI::Window::AppSurfaceHost(
            this,
            Cohavora::Effects::Scene::FullSidebar,
            MeetingUI::Window::SurfaceCoverage::FullSidebar,
            this);
    }
    syncOverlayLayers();
}

void ParticipantsSidebarWidget::syncOverlayLayers() {
    if (_glassTint) {
        _glassTint->setGeometry(rect());
        _glassTint->lower();
        if (auto *bg = findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)) {
            bg->lower();
        }
        _glassTint->update();
    }
    if (_leftEdgeShadowStrip) {
        constexpr int kShadowStripWidth = 10;
        _leftEdgeShadowStrip->setGeometry(0, 0, kShadowStripWidth, height());
        _leftEdgeShadowStrip->raise();
        _leftEdgeShadowStrip->update();
    }
}

} // namespace OpenMeeting
