// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/active_sessions_dialog.h"

#include "src/net/session_manager.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QEvent>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QPointer>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {
constexpr int kCardHeight = 76;
constexpr int kRevokeBtnWidth = 84;
constexpr int kRevokeBtnHeight = 30;
constexpr int kCardPadRight = 14;

Window::AppDialogOptions makeSessionsDialogOptions() {
    Window::AppDialogOptions opts;
    opts.preferredSize = QSize(560, 460);
    opts.resizable = true;
    opts.adaptiveScroll = false;
    opts.effectScene = Cohavora::Effects::Scene::Panel;
    return opts;
}
} // namespace

ActiveSessionsModel::ActiveSessionsModel(QObject *parent)
    : QAbstractListModel(parent) {}

int ActiveSessionsModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_items.size());
}

QVariant ActiveSessionsModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= _items.size()) {
        return {};
    }
    const auto &item = _items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return item.deviceName.isEmpty()
            ? ActiveSessionItemDelegate::platformDisplayName(item.platform)
            : item.deviceName;
    case Qt::AccessibleTextRole: {
        const QString platformLabel = ActiveSessionItemDelegate::platformDisplayName(item.platform);
        const QString name = item.deviceName.isEmpty() ? platformLabel : item.deviceName;
        const QString statusLabel = (item.isCurrent || item.online)
            ? QCoreApplication::translate("MeetingUI", "Online")
            : QCoreApplication::translate("MeetingUI", "Offline");
        return item.isCurrent
            ? QCoreApplication::translate("MeetingUI", "%1 (%2, %3) · This device").arg(name, platformLabel, statusLabel)
            : QCoreApplication::translate("MeetingUI", "%1 (%2, %3) · Remote session").arg(name, platformLabel, statusLabel);
    }
    case SessionIdRole: return item.sessionId;
    case DeviceNameRole: return item.deviceName;
    case PlatformRole: return item.platform;
    case AppVersionRole: return item.appVersion;
    case LastActiveMsRole: return item.lastActiveAtMs;
    case CreatedAtMsRole: return item.createdAtMs;
    case IsCurrentRole: return item.isCurrent;
    case OnlineRole: return item.online;
    default: return {};
    }
}

void ActiveSessionsModel::setSessions(const QList<OpenMeeting::ActiveSessionInfo> &sessions) {
    QList<OpenMeeting::ActiveSessionInfo> sorted = sessions;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        if (a.isCurrent != b.isCurrent) return a.isCurrent && !b.isCurrent;
        if (a.online != b.online) return a.online && !b.online;
        return a.lastActiveAtMs > b.lastActiveAtMs;
    });
    if (_items == sorted) {
        return;
    }
    beginResetModel();
    _items = std::move(sorted);
    endResetModel();
}

ActiveSessionItemDelegate::ActiveSessionItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QString ActiveSessionItemDelegate::platformDisplayName(const QString &platform) {
    const QString clean = platform.trimmed().toLower();
    if (clean == QStringLiteral("windows")) return QStringLiteral("Windows");
    if (clean == QStringLiteral("macos")) return QStringLiteral("macOS");
    if (clean == QStringLiteral("linux")) return QStringLiteral("Linux");
    if (clean == QStringLiteral("android")) return QStringLiteral("Android");
    if (clean == QStringLiteral("ios")) return QStringLiteral("iOS");
    if (clean == QStringLiteral("harmonyos")) return QStringLiteral("HarmonyOS");
    if (clean == QStringLiteral("web")) return QStringLiteral("Web");
    return platform.isEmpty() ? QCoreApplication::translate("MeetingUI", "Unknown device") : platform;
}

QRect ActiveSessionItemDelegate::cardRectForItem(const QRect &itemRect) {
    return itemRect.adjusted(0, 4, 0, -4);
}

QRect ActiveSessionItemDelegate::revokeButtonRect(const QRect &cardRect) {
    const int y = cardRect.top() + (cardRect.height() - kRevokeBtnHeight) / 2;
    const int x = cardRect.right() - kCardPadRight - kRevokeBtnWidth + 1;
    return QRect(x, y, kRevokeBtnWidth, kRevokeBtnHeight);
}

QSize ActiveSessionItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), kCardHeight);
}

void ActiveSessionItemDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect card = cardRectForItem(option.rect);
    const bool isCurrent = index.data(ActiveSessionsModel::IsCurrentRole).toBool();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool focused = option.state.testFlag(QStyle::State_HasFocus);
    const bool hoveredRow = option.state.testFlag(QStyle::State_MouseOver);
    const bool highlighted = !isCurrent && (selected || focused);
    const Style::GlassPalette gp = Style::resolveGlassPalette();

    if (highlighted) {
        Style::Primitives::drawPillSelection(
            *painter, QRectF(card), 10.0,
            selected ? Theme::color(Theme::ColorRole::AccentSoft) : gp.card,
            Theme::color(Theme::ColorRole::Accent));
    } else {
        Style::Primitives::drawGlassSurface(
            *painter, QRectF(card), 10.0,
            hoveredRow ? Theme::color(Theme::ColorRole::Hover) : gp.card,
            isCurrent ? Theme::color(Theme::ColorRole::Accent) : gp.border,
            gp.highlightInner);
    }
    if (focused) {
        Style::Primitives::drawFocusRing(
            *painter, QRectF(card), 10.0,
            Theme::color(Theme::ColorRole::Accent), 0.72);
    }

    const QString platform = index.data(ActiveSessionsModel::PlatformRole).toString();
    const QString platformLabel = platformDisplayName(platform);
    const QString rawDevice = index.data(ActiveSessionsModel::DeviceNameRole).toString().trimmed();
    const QString titleText = rawDevice.isEmpty() ? platformLabel : rawDevice;
    const QString appVersion = index.data(ActiveSessionsModel::AppVersionRole).toString().trimmed();
    const qint64 lastActiveMs = index.data(ActiveSessionsModel::LastActiveMsRole).toLongLong();
    const bool isOnline = isCurrent || index.data(ActiveSessionsModel::OnlineRole).toBool();

    QRect rightArea;
    if (isCurrent) {
        rightArea = QRect(card.right() - kCardPadRight - 104, card.top() + (card.height() - 24) / 2, 104, 24);
    } else {
        rightArea = revokeButtonRect(card);
    }

    const int textLeft = card.left() + 14;
    const int textWidth = std::max(60, rightArea.left() - 12 - textLeft);

    painter->setFont(Style::fontFor(Style::TypographyRole::BodyMedium));
    painter->setPen(Theme::color(Theme::ColorRole::Text));
    const QRect titleRect(textLeft, card.top() + 13, textWidth, 20);
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(titleText, Qt::ElideRight, titleRect.width()));

    QStringList metaParts;
    metaParts.append(platformLabel);
    metaParts.append(isOnline
        ? QCoreApplication::translate("MeetingUI", "Online")
        : QCoreApplication::translate("MeetingUI", "Offline"));
    if (!appVersion.isEmpty()) {
        metaParts.append(QStringLiteral("v%1").arg(appVersion));
    }
    if (lastActiveMs > 0) {
        const QString timeStr = QDateTime::fromMSecsSinceEpoch(lastActiveMs)
            .toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        metaParts.append(QCoreApplication::translate("MeetingUI", "Last active %1").arg(timeStr));
    }
    const QFont &subFont = Style::fontFor(Style::TypographyRole::Caption);
    painter->setFont(subFont);
    painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
    const QRect subRect(textLeft, card.top() + 36, textWidth, 18);
    painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(metaParts.join(QStringLiteral(" · ")), Qt::ElideRight, subRect.width()));

    if (isCurrent) {
        Style::Primitives::drawBadge(
            *painter, QRectF(rightArea),
            QCoreApplication::translate("MeetingUI", "This device"),
            Theme::color(Theme::ColorRole::AccentSoft),
            Theme::color(Theme::ColorRole::Accent));
    } else {
        const bool hovered = (_hoveredRow == index.row());
        Style::Primitives::drawGlassSurface(
            *painter, QRectF(rightArea), 7.0,
            hovered ? Theme::color(Theme::ColorRole::Hover) : gp.card,
            Theme::color(hovered ? Theme::ColorRole::Danger : Theme::ColorRole::Border),
            gp.highlightInner);
        painter->setFont(subFont);
        painter->setPen(Theme::color(hovered ? Theme::ColorRole::Danger : Theme::ColorRole::Text));
        painter->drawText(rightArea, Qt::AlignCenter,
                          QCoreApplication::translate("MeetingUI", "Sign out"));
    }

    painter->restore();
}

bool ActiveSessionItemDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }
    const bool isCurrent = index.data(ActiveSessionsModel::IsCurrentRole).toBool();
    if (isCurrent) {
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }
    const QRect card = cardRectForItem(option.rect);
    const QRect btn = revokeButtonRect(card);

    if (event->type() == QEvent::MouseMove) {
        const auto *me = static_cast<QMouseEvent *>(event);
        const int nextHover = btn.contains(me->pos()) ? index.row() : -1;
        if (_hoveredRow != nextHover) {
            _hoveredRow = nextHover;
            if (option.widget) {
                const_cast<QWidget *>(option.widget)->update(option.rect);
            }
        }
        return false;
    }

    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && btn.contains(me->pos())) {
            const QString sessionId = index.data(ActiveSessionsModel::SessionIdRole).toString();
            if (!sessionId.isEmpty()) {
                emit revokeRequested(sessionId);
                return true;
            }
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

ActiveSessionsDialog::ActiveSessionsDialog(OpenMeeting::SessionManager &session, QWidget *parent)
    : AppDialog(parent, makeSessionsDialogOptions())
    , _session(session) {
    setObjectName(QStringLiteral("activeSessionsDialog"));
    setModal(true);
    setMinimumSize(460, 360);

    QWidget *bodyParent = contentWidget();
    auto *root = contentLayout();
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);

    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(10);
    _titleLabel = new QLabel(bodyParent);
    _titleLabel->setObjectName(QStringLiteral("sessionsTitleLabel"));
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Title);
    _titleLabel->setFont(Style::fontFor(Style::TypographyRole::Title));
    headerRow->addWidget(_titleLabel, 1);

    _refreshButton = new QPushButton(bodyParent);
    _refreshButton->setObjectName(QStringLiteral("sessionsSecondaryBtn"));
    Style::setControlRole(*_refreshButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_refreshButton, Style::SizeVariant::Compact);
    _refreshButton->setCursor(Qt::PointingHandCursor);
    _refreshButton->setFixedHeight(32);
    _refreshButton->setIconSize(QSize(14, 14));
    headerRow->addWidget(_refreshButton);
    root->addLayout(headerRow);

    _summaryLabel = new QLabel(bodyParent);
    _summaryLabel->setObjectName(QStringLiteral("sessionsSummaryBanner"));
    Style::setSurfaceRole(*_summaryLabel, Style::SurfaceRole::Banner);
    Style::setTypographyRole(*_summaryLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_summaryLabel, Style::SemanticState::Muted);
    _summaryLabel->setContentsMargins(12, 8, 12, 8);
    _summaryLabel->setWordWrap(true);
    _summaryLabel->setTextFormat(Qt::PlainText);
    root->addWidget(_summaryLabel);

    _model = new ActiveSessionsModel(this);
    _delegate = new ActiveSessionItemDelegate(this);
    _listView = new QListView(bodyParent);
    _listView->setObjectName(QStringLiteral("sessionsListView"));
    _listView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_listView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _listView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->setSelectionMode(QAbstractItemView::SingleSelection);
    _listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setMouseTracking(true);
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->installEventFilter(this);
    root->addWidget(_listView, 1);

    _statusLabel = new QLabel(bodyParent);
    _statusLabel->setObjectName(QStringLiteral("sessionsStatusBanner"));
    Style::setTypographyRole(*_statusLabel, Style::TypographyRole::Caption);
    _statusLabel->setWordWrap(true);
    _statusLabel->setTextFormat(Qt::PlainText);
    _statusLabel->hide();
    root->addWidget(_statusLabel);

    _revokeSelectedButton = addActionButton(QString(), Style::ControlRole::Secondary, false);
    _revokeSelectedButton->setObjectName(QStringLiteral("sessionsSecondaryBtn"));
    _revokeSelectedButton->setEnabled(false);

    _closeButton = addActionButton(QString(), Style::ControlRole::Secondary, false);
    _closeButton->setObjectName(QStringLiteral("sessionsCloseBtn"));
    _closeButton->setMinimumWidth(92);

    connect(_closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(_revokeSelectedButton, &QPushButton::clicked, this, [this] { revokeSelectedSession(); });
    connect(_refreshButton, &QPushButton::clicked, this, [this] { refreshFromServer(); });
    connect(_delegate, &ActiveSessionItemDelegate::revokeRequested, this, &ActiveSessionsDialog::handleRevokeSession);
    if (auto *sel = _listView->selectionModel()) {
        connect(sel, &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &, const QModelIndex &) {
            updateRevokeSelectedButtonState();
        });
        connect(sel, &QItemSelectionModel::selectionChanged, this, [this](const QItemSelection &, const QItemSelection &) {
            updateRevokeSelectedButtonState();
        });
    }
    connect(_listView, &QAbstractItemView::activated, this, [this](const QModelIndex &index) {
        if (!index.isValid() || index.data(ActiveSessionsModel::IsCurrentRole).toBool()) return;
        const QString sessionId = index.data(ActiveSessionsModel::SessionIdRole).toString();
        if (!sessionId.isEmpty()) {
            handleRevokeSession(sessionId);
        }
    });
    connect(&_session, &OpenMeeting::SessionManager::activeSessionsChanged, this, [this](const QList<OpenMeeting::ActiveSessionInfo> &sessions) {
        syncModel(sessions);
    });
    connect(&_session, &OpenMeeting::SessionManager::authenticationReset, this, &QDialog::reject);
    connect(&_session, &OpenMeeting::SessionManager::loggedOut, this, &QDialog::reject);

    retranslateUi();
    applyTheme();
    Theme::observeChanges(*this, [this] { applyTheme(); });

    syncModel(_session.activeSessions());
    refreshFromServer();
}

void ActiveSessionsDialog::changeEvent(QEvent *event) {
    AppDialog::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        syncModel(_session.activeSessions());
    }
}

void ActiveSessionsDialog::retranslateUi() {
    AppDialog::retranslateUi();
    const QString title = QCoreApplication::translate("MeetingUI", "Signed-in Devices");
    setDialogTitle(title);
    if (_titleLabel) {
        _titleLabel->setText(title);
    }
    if (_listView) {
        _listView->setAccessibleName(title);
    }
    if (_refreshButton) {
        _refreshButton->setText(QCoreApplication::translate("MeetingUI", "Refresh"));
    }
    if (_revokeSelectedButton) {
        _revokeSelectedButton->setText(QCoreApplication::translate("MeetingUI", "Sign Out Selected Device"));
    }
    if (_closeButton) {
        _closeButton->setText(QCoreApplication::translate("MeetingUI", "Close"));
    }
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
}

bool ActiveSessionsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _listView && event && event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        switch (ke->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
        case Qt::Key_Delete:
            revokeSelectedSession();
            return true;
        default:
            break;
        }
    }
    return AppDialog::eventFilter(watched, event);
}

void ActiveSessionsDialog::applyTheme() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    Theme::setTone(*this, tone);
    Theme::styleChoiceControls(*this, tone);

    if (_refreshButton) {
        _refreshButton->setIcon(Theme::icon(Theme::Icon::Refresh, Theme::ColorRole::TextSecondary));
    }
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
    update();
}

void ActiveSessionsDialog::syncModel(const QList<OpenMeeting::ActiveSessionInfo> &sessions) {
    if (_model) {
        _model->setSessions(sessions);
    }
    const int otherCount = _session.otherActiveSessionsCount();
    const int onlineOtherCount = _session.otherOnlineSessionsCount();
    int onlineTotal = onlineOtherCount;
    for (const auto &s : sessions) {
        if (s.isCurrent || s.sessionId == _session.currentSessionId()) {
            ++onlineTotal;
            break;
        }
    }
    if (_summaryLabel) {
        if (otherCount <= 0) {
            _summaryLabel->setText(QCoreApplication::translate("MeetingUI", "Only this device is currently signed in."));
        } else if (onlineOtherCount > 0) {
            _summaryLabel->setText(
                QCoreApplication::translate("MeetingUI", "%1 online device(s) (%2 signed-in record(s)). You can sign out any remote session below.")
                    .arg(onlineTotal)
                    .arg(sessions.size()));
        } else {
            _summaryLabel->setText(
                QCoreApplication::translate("MeetingUI", "Only this device is currently online (%1 other offline signed-in device record(s)).")
                    .arg(otherCount));
        }
    }
    updateRevokeSelectedButtonState();
}

void ActiveSessionsDialog::updateRevokeSelectedButtonState() {
    if (!_revokeSelectedButton) return;
    bool canRevoke = false;
    if (!_revoking && _listView) {
        const QModelIndex idx = _listView->currentIndex();
        canRevoke = idx.isValid()
            && !idx.data(ActiveSessionsModel::IsCurrentRole).toBool()
            && !idx.data(ActiveSessionsModel::SessionIdRole).toString().isEmpty();
    }
    _revokeSelectedButton->setEnabled(canRevoke);
}

void ActiveSessionsDialog::revokeSelectedSession() {
    if (_revoking || !_listView) return;
    const QModelIndex idx = _listView->currentIndex();
    if (!idx.isValid() || idx.data(ActiveSessionsModel::IsCurrentRole).toBool()) return;
    const QString sessionId = idx.data(ActiveSessionsModel::SessionIdRole).toString();
    if (!sessionId.isEmpty()) {
        handleRevokeSession(sessionId);
    }
}

void ActiveSessionsDialog::refreshFromServer() {
    if (_refreshButton) _refreshButton->setEnabled(false);
    const QPointer<ActiveSessionsDialog> self(this);
    _session.refreshActiveSessions([self](bool ok, const QList<OpenMeeting::ActiveSessionInfo> &sessions, const QString &errMsg) {
        if (!self) return;
        if (self->_refreshButton) self->_refreshButton->setEnabled(true);
        if (ok) {
            self->_statusLabel->hide();
            self->syncModel(sessions);
        } else if (!errMsg.isEmpty()) {
            Style::setSemanticState(*self->_statusLabel, Style::SemanticState::Danger);
            self->_statusLabel->setText(errMsg);
            self->_statusLabel->show();
        }
    });
}

void ActiveSessionsDialog::handleRevokeSession(const QString &sessionId) {
    if (_revoking || sessionId.isEmpty() || !_session.isLoggedIn()) return;
    const auto expectedAuthGen = _session.authGeneration();

    QMessageBox confirmDlg(QMessageBox::Question,
        QCoreApplication::translate("MeetingUI", "Sign Out Device"),
        QCoreApplication::translate(
            "MeetingUI",
            "Sign out this remote device session? The device will need to sign in again."),
        QMessageBox::NoButton, this);
    confirmDlg.setObjectName(QStringLiteral("signOutDeviceConfirmation"));
    auto *cancelBtn = confirmDlg.addButton(
        QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
    cancelBtn->setObjectName(QStringLiteral("confirmCancelBtn"));
    auto *yesBtn = confirmDlg.addButton(
        QCoreApplication::translate("MeetingUI", "Sign out"), QMessageBox::DestructiveRole);
    yesBtn->setObjectName(QStringLiteral("confirmDangerBtn"));
    confirmDlg.setDefaultButton(cancelBtn);
    confirmDlg.setEscapeButton(cancelBtn);
    const auto resetConn = connect(&_session, &OpenMeeting::SessionManager::authenticationReset,
        &confirmDlg, &QDialog::reject);
    confirmDlg.exec();
    disconnect(resetConn);
    if (confirmDlg.clickedButton() != yesBtn || !_session.isLoggedIn() ||
        _session.authGeneration() != expectedAuthGen) {
        return;
    }

    _revoking = true;
    updateRevokeSelectedButtonState();
    const QPointer<ActiveSessionsDialog> self(this);
    _session.revokeRemoteSession(sessionId, [self](bool ok, const QString &errMsg) {
        if (!self) return;
        self->_revoking = false;
        self->updateRevokeSelectedButtonState();
        if (ok) {
            Style::setSemanticState(*self->_statusLabel, Style::SemanticState::Success);
            self->_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Remote device has been signed out."));
            self->_statusLabel->show();
            self->syncModel(self->_session.activeSessions());
        } else {
            Style::setSemanticState(*self->_statusLabel, Style::SemanticState::Danger);
            self->_statusLabel->setText(errMsg.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to sign out remote device.")
                : errMsg);
            self->_statusLabel->show();
        }
    });
}

} // namespace MeetingUI
