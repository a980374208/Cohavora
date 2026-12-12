// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effect_background.h"
#include "src/ui/active_sessions_dialog.h"

#include "src/net/session_manager.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/frameless_dialog_frame.h"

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
    const bool highlighted = !isCurrent && (selected || focused);
    painter->setPen(QPen(
        Theme::color((isCurrent || highlighted) ? Theme::ColorRole::Accent : Theme::ColorRole::Border),
        highlighted ? 1.5 : 1.0));
    painter->setBrush(Theme::color(Theme::ColorRole::Surface));
    painter->drawRoundedRect(card, 10, 10);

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

    QFont titleFont = option.font;
    titleFont.setPixelSize(13);
    titleFont.setBold(true);
    painter->setFont(titleFont);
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
    QFont subFont = option.font;
    subFont.setPixelSize(12);
    subFont.setBold(false);
    painter->setFont(subFont);
    painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
    const QRect subRect(textLeft, card.top() + 36, textWidth, 18);
    painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(metaParts.join(QStringLiteral(" · ")), Qt::ElideRight, subRect.width()));

    if (isCurrent) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::color(Theme::ColorRole::AccentSoft));
        painter->drawRoundedRect(rightArea, 12, 12);
        QFont badgeFont = option.font;
        badgeFont.setPixelSize(11);
        badgeFont.setBold(true);
        painter->setFont(badgeFont);
        painter->setPen(Theme::color(Theme::ColorRole::Accent));
        painter->drawText(rightArea, Qt::AlignCenter,
                          QCoreApplication::translate("MeetingUI", "This device"));
    } else {
        const bool hovered = (_hoveredRow == index.row());
        painter->setPen(QPen(Theme::color(hovered ? Theme::ColorRole::Danger : Theme::ColorRole::Border), 1.0));
        painter->setBrush(Theme::color(hovered ? Theme::ColorRole::Hover : Theme::ColorRole::Surface));
        painter->drawRoundedRect(rightArea, 7, 7);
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
    : QDialog(parent)
    , _session(session) {
    setObjectName(QStringLiteral("activeSessionsDialog"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);

    auto *root = new QVBoxLayout(this);
    MeetingUI::installEffect(this, MeetingUI::EffectScene::Panel);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(12);

    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(10);
    _titleLabel = new QLabel(this);
    _titleLabel->setObjectName(QStringLiteral("sessionsTitleLabel"));
    QFont tf = font();
    tf.setPixelSize(17);
    tf.setBold(true);
    _titleLabel->setFont(tf);
    headerRow->addWidget(_titleLabel, 1);

    _refreshButton = new QPushButton(this);
    _refreshButton->setObjectName(QStringLiteral("sessionsSecondaryBtn"));
    _refreshButton->setCursor(Qt::PointingHandCursor);
    _refreshButton->setFixedHeight(32);
    _refreshButton->setIconSize(QSize(14, 14));
    headerRow->addWidget(_refreshButton);
    root->addLayout(headerRow);

    _summaryLabel = new QLabel(this);
    _summaryLabel->setObjectName(QStringLiteral("sessionsSummaryBanner"));
    _summaryLabel->setWordWrap(true);
    _summaryLabel->setTextFormat(Qt::PlainText);
    root->addWidget(_summaryLabel);

    _model = new ActiveSessionsModel(this);
    _delegate = new ActiveSessionItemDelegate(this);
    _listView = new QListView(this);
    _listView->setObjectName(QStringLiteral("sessionsListView"));
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->setSelectionMode(QAbstractItemView::SingleSelection);
    _listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setMouseTracking(true);
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->installEventFilter(this);
    root->addWidget(_listView, 1);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName(QStringLiteral("sessionsStatusBanner"));
    _statusLabel->setWordWrap(true);
    _statusLabel->setTextFormat(Qt::PlainText);
    _statusLabel->hide();
    root->addWidget(_statusLabel);

    auto *footer = new QHBoxLayout();
    footer->setSpacing(10);
    _revokeSelectedButton = new QPushButton(this);
    _revokeSelectedButton->setObjectName(QStringLiteral("sessionsSecondaryBtn"));
    _revokeSelectedButton->setCursor(Qt::PointingHandCursor);
    _revokeSelectedButton->setFixedHeight(34);
    _revokeSelectedButton->setEnabled(false);
    footer->addWidget(_revokeSelectedButton);
    footer->addStretch(1);
    _closeButton = new QPushButton(this);
    _closeButton->setObjectName(QStringLiteral("sessionsCloseBtn"));
    _closeButton->setCursor(Qt::PointingHandCursor);
    _closeButton->setFixedHeight(34);
    _closeButton->setMinimumWidth(92);
    footer->addWidget(_closeButton);
    root->addLayout(footer);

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

    retranslateUi();
    applyTheme();
    Theme::observeChanges(*this, [this] { applyTheme(); });
    Theme::makeDialogAdaptive(*this, QSize(560, 460));
    setMinimumSize(460, 360);
    installNativeDialogDecoration(*this);

    syncModel(_session.activeSessions());
    refreshFromServer();
}

void ActiveSessionsDialog::changeEvent(QEvent *event) {
    QDialog::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
        syncModel(_session.activeSessions());
    }
}

void ActiveSessionsDialog::retranslateUi() {
    const QString title = QCoreApplication::translate("MeetingUI", "Signed-in Devices");
    setWindowTitle(title);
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
    return QDialog::eventFilter(watched, event);
}

void ActiveSessionsDialog::applyTheme() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    Theme::setTone(*this, tone);
    Theme::styleChoiceControls(*this, tone);

    const QString winBg = Theme::color(Theme::ColorRole::Window).name();
    const QString surface = Theme::color(Theme::ColorRole::Surface).name();
    const QString surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt).name();
    const QString border = Theme::color(Theme::ColorRole::Border).name();
    const QString hover = Theme::color(Theme::ColorRole::Hover).name();
    const QString text = Theme::color(Theme::ColorRole::Text).name();
    const QString textSec = Theme::color(Theme::ColorRole::TextSecondary).name();
    const QString textMuted = Theme::color(Theme::ColorRole::TextMuted).name();
    const QString accent = Theme::color(Theme::ColorRole::Accent).name();

    setStyleSheet(QStringLiteral(
        "QDialog#activeSessionsDialog { background-color: %1; color: %6; }"
        "QLabel#sessionsTitleLabel { color: %6; background: transparent; }"
        "QLabel#sessionsSummaryBanner {"
        "  background-color: %3; color: %7; border: 1px solid %4; border-radius: 8px; padding: 8px 12px; font-size: 12px;"
        "}"
        "QListView#sessionsListView { background: transparent; border: none; outline: none; }"
        "QPushButton#sessionsSecondaryBtn, QPushButton#sessionsCloseBtn {"
        "  background-color: %2; color: %6; border: 1px solid %4; border-radius: 8px; padding: 0 14px; font-size: 12px; font-weight: 600;"
        "}"
        "QPushButton#sessionsSecondaryBtn:hover:enabled, QPushButton#sessionsCloseBtn:hover:enabled {"
        "  background-color: %5; border-color: %8;"
        "}"
        "QPushButton#sessionsSecondaryBtn:disabled { background-color: %3; color: %9; border-color: %4; }")
        .arg(winBg, surface, surfaceAlt, border, hover, text, textSec, accent, textMuted));

    if (_refreshButton) {
        _refreshButton->setIcon(Theme::icon(Theme::Icon::Refresh, Theme::ColorRole::TextSecondary));
    }
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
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
            self->_statusLabel->setStyleSheet(QStringLiteral("color: %1;")
                .arg(Theme::color(Theme::ColorRole::Danger).name()));
            self->_statusLabel->setText(errMsg);
            self->_statusLabel->show();
        }
    });
}

void ActiveSessionsDialog::handleRevokeSession(const QString &sessionId) {
    if (_revoking || sessionId.isEmpty()) return;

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
    confirmDlg.exec();
    if (confirmDlg.clickedButton() != yesBtn) return;

    _revoking = true;
    updateRevokeSelectedButtonState();
    const QPointer<ActiveSessionsDialog> self(this);
    _session.revokeRemoteSession(sessionId, [self](bool ok, const QString &errMsg) {
        if (!self) return;
        self->_revoking = false;
        self->updateRevokeSelectedButtonState();
        if (ok) {
            self->_statusLabel->setStyleSheet(QStringLiteral("color: %1;")
                .arg(Theme::color(Theme::ColorRole::Success).name()));
            self->_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Remote device has been signed out."));
            self->_statusLabel->show();
            self->syncModel(self->_session.activeSessions());
        } else {
            self->_statusLabel->setStyleSheet(QStringLiteral("color: %1;")
                .arg(Theme::color(Theme::ColorRole::Danger).name()));
            self->_statusLabel->setText(errMsg.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to sign out remote device.")
                : errMsg);
            self->_statusLabel->show();
        }
    });
}

} // namespace MeetingUI
