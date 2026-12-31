// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_modals.h"

#include "src/core/contact_catalog_controller.h"
#include "src/core/dm/direct_message_controller.h"
#include "src/core/guild/channel_chat_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/guild/dnd_schedule_policy.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/core/presence_watch_controller.h"
#include "src/media/system_audio_capture.h"
#include "src/net/session_manager.h"
#include "src/ui/app_theme.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/screen_share_quality_controls.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QIODevice>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSet>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QAccessible>
#include <QtGui/QClipboard>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QKeyEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include "src/platform/linux/x11_qt_display_trap_linux.h"
#include <dlfcn.h>
#endif

namespace MeetingUI {

namespace {

QSize desktopSourcePixelSize(const livekit::DesktopSource &source) {
    if (source.kind == livekit::DesktopSourceKind::Screen) {
        const auto screens = QGuiApplication::screens();
        if (!screens.isEmpty()) {
            return screenShareDisplayPixelSize(screens.front());
        }
    }
    return QSize(1920, 1080);
}

std::uint32_t resolveDesktopWindowPid(const livekit::DesktopSource &source) {
    if (source.kind != livekit::DesktopSourceKind::Window || source.id == 0) {
        return 0;
    }
#if defined(Q_OS_WIN)
    DWORD pid = 0;
    const auto hwnd = reinterpret_cast<HWND>(source.id);
    if (hwnd && IsWindow(hwnd)) {
        GetWindowThreadProcessId(hwnd, &pid);
    }
    return static_cast<std::uint32_t>(pid);
#elif defined(Q_OS_LINUX)
    if (!MeetingUI::Platform::detail::IsQtXcbPlatform()) {
        return 0;
    }
    const auto &api = MeetingUI::Platform::detail::GetX11RuntimeApi();
    if (!api.x11 || !api.internAtom || !api.sync || !api.setErrorHandler) {
        return 0;
    }
    auto *display = MeetingUI::Platform::detail::ResolveQtX11Display();
    if (!display) {
        return 0;
    }
    using XGetWindowPropertyFn = int (*)(
        void *, unsigned long, unsigned long, long, long, int, unsigned long,
        unsigned long *, int *, unsigned long *, unsigned long *, unsigned char **);
    using XFreeFn = int (*)(void *);
    const auto getWindowProperty = reinterpret_cast<XGetWindowPropertyFn>(
        dlsym(api.x11, "XGetWindowProperty"));
    const auto xFree = reinterpret_cast<XFreeFn>(dlsym(api.x11, "XFree"));
    if (!getWindowProperty || !xFree) {
        return 0;
    }

    MeetingUI::Platform::detail::ScopedQtX11ErrorTrap trap(api, display);
    const unsigned long pidAtom = api.internAtom(display, "_NET_WM_PID", 1);
    if (pidAtom == 0 || trap.SyncAndCheck()) {
        return 0;
    }

    unsigned long actualType = 0;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char *propData = nullptr;
    constexpr unsigned long kXaCardinal = 6UL;
    const int status = getWindowProperty(
        display,
        static_cast<unsigned long>(source.id),
        pidAtom,
        0,
        1,
        0,
        kXaCardinal,
        &actualType,
        &actualFormat,
        &nitems,
        &bytesAfter,
        &propData);
    std::uint32_t pid = 0;
    if (status == 0 && !trap.SyncAndCheck() && propData && actualFormat == 32 && nitems >= 1) {
        const auto rawPid = *reinterpret_cast<const unsigned long *>(propData);
        if (rawPid > 0 && rawPid <= 0xFFFFFFFFUL) {
            pid = static_cast<std::uint32_t>(rawPid);
        }
    }
    if (propData) {
        xFree(propData);
    }
    (void)trap.SyncAndRestore();
    return pid;
#else
    return 0;
#endif
}

// MVD model & delegate for flat borderless friend rows inside KOOK-aligned GuildInviteDialog
class QuickInviteContactsModel final : public QAbstractListModel {
public:
    struct Entry {
        QString userId;
        QString displayName;
        OpenMeeting::PresenceStatus status = OpenMeeting::PresenceStatus::Offline;
        bool invited = false;
    };

    explicit QuickInviteContactsModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_visibleIndices.size());
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_visibleIndices.size())) {
            return {};
        }
        const auto &e = _entries[_visibleIndices[static_cast<size_t>(index.row())]];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return e.displayName;
        if (role == Qt::UserRole + 1) return e.userId;
        if (role == Qt::UserRole + 2) return e.invited;
        if (role == Qt::UserRole + 3) return static_cast<int>(e.status);
        return {};
    }

    void setEntries(std::vector<Entry> entries) {
        _entries = std::move(entries);
        rebuildFilter();
    }

    void setFilterText(const QString &keyword) {
        const QString clean = keyword.trimmed().toLower();
        if (_filterKeyword == clean) return;
        _filterKeyword = clean;
        rebuildFilter();
    }

    void refreshPresences(const OpenMeeting::PresenceWatchController *presenceWatch) {
        if (!presenceWatch) return;
        for (auto &e : _entries) {
            e.status = presenceWatch->statusFor(e.userId);
        }
        if (!_visibleIndices.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_visibleIndices.size()) - 1, 0), {Qt::UserRole + 3});
        }
    }

    void markInvited(int visibleRow) {
        if (visibleRow < 0 || visibleRow >= static_cast<int>(_visibleIndices.size())) return;
        _entries[_visibleIndices[static_cast<size_t>(visibleRow)]].invited = true;
        emit dataChanged(index(visibleRow, 0), index(visibleRow, 0), {Qt::UserRole + 2});
    }

    int rowForUserId(const QString &userId) const {
        if (userId.isEmpty()) return -1;
        for (size_t i = 0; i < _visibleIndices.size(); ++i) {
            if (_entries[_visibleIndices[i]].userId == userId) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

private:
    void rebuildFilter() {
        std::vector<size_t> nextVisible;
        nextVisible.reserve(_entries.size());
        for (size_t i = 0; i < _entries.size(); ++i) {
            const auto &e = _entries[i];
            if (_filterKeyword.isEmpty() ||
                e.displayName.toLower().contains(_filterKeyword) ||
                e.userId.toLower().contains(_filterKeyword)) {
                nextVisible.push_back(i);
            }
        }
        const int oldSize = static_cast<int>(_visibleIndices.size());
        const int newSize = static_cast<int>(nextVisible.size());
        const int common = std::min(oldSize, newSize);

        for (int i = 0; i < common; ++i) {
            _visibleIndices[static_cast<size_t>(i)] = nextVisible[static_cast<size_t>(i)];
        }
        if (common > 0) {
            emit dataChanged(index(0, 0), index(common - 1, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _visibleIndices.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _visibleIndices.push_back(nextVisible[static_cast<size_t>(i)]);
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _visibleIndices.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

    std::vector<Entry> _entries;
    std::vector<size_t> _visibleIndices;
    QString _filterKeyword;
};

class QuickInviteContactsDelegate final : public QStyledItemDelegate {
public:
    std::function<void(int row, const QString &userId)> onInviteClicked;

    explicit QuickInviteContactsDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return QSize(option.rect.width(), 50);
    }

    static QRect actionButtonRect(const QRect &r) {
        return QRect(r.right() - 68, r.center().y() - 15, 64, 30);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid()) return;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect.adjusted(2, 2, -2, -2);
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        // Flat borderless row: hover highlight only (matching KOOK invite modal).
        if (hovered) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.hoverBg);
            p->drawRoundedRect(QRectF(r), 8.0, 8.0);
        }
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r), 8.0, pal.lime);
        }

        const QString uid = idx.data(Qt::UserRole + 1).toString();
        const QString name = idx.data(Qt::DisplayRole).toString();
        const bool invited = idx.data(Qt::UserRole + 2).toBool();
        const auto status = static_cast<OpenMeeting::PresenceStatus>(idx.data(Qt::UserRole + 3).toInt());

        const QRectF av(r.left() + 6.0, r.center().y() - 18.0, 36.0, 36.0);
        InitialsAvatarPainter::paintAvatar(
            *p, av, uid, name, status, hovered ? pal.hoverBg : pal.cardBg);

        const QRect btnR = actionButtonRect(r);
        p->setPen(invited ? Qt::NoPen : QPen(pal.border, 1.0));
        p->setBrush(invited ? pal.cardAltBg : (hovered ? pal.cardBg : Qt::transparent));
        p->drawRoundedRect(QRectF(btnR), 6.0, 6.0);
        p->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        p->setPen(invited ? pal.textMuted : pal.textPrimary);
        p->drawText(btnR, Qt::AlignCenter,
                    invited ? QCoreApplication::translate("MeetingUI", "Invited")
                            : QCoreApplication::translate("MeetingUI", "Invite"));

        p->setFont(ChannelUi::pixelFont(14, QFont::Medium));
        p->setPen(pal.textPrimary);
        const int textLeft = qRound(av.right() + 12.0);
        const QRect tr(textLeft, r.top(), std::max(0, btnR.left() - 10 - textLeft), r.height());
        const QFontMetrics fm(p->font());
        p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(name, Qt::ElideRight, tr.width()));
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !idx.isValid() || idx.data(Qt::UserRole + 2).toBool()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            const QRect r = opt.rect.adjusted(2, 2, -2, -2);
            if (me->button() == Qt::LeftButton && actionButtonRect(r).contains(me->pos())) {
                if (onInviteClicked) {
                    onInviteClicked(idx.row(), idx.data(Qt::UserRole + 1).toString());
                }
                return true;
            }
        }
        return false;
    }
};

// Lightweight custom-painted QR preview card widget for GuildInviteDialog popover
class InviteQrMatrixWidget final : public QWidget {
public:
    explicit InviteQrMatrixWidget(const QString &payload, QWidget *parent = nullptr)
        : QWidget(parent), _payload(payload) {
        setFixedSize(164, 164);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.fillRect(rect(), Qt::white);

        constexpr int kGrid = 21;
        const int pad = 10;
        const qreal cell = (width() - pad * 2) / static_cast<qreal>(kGrid);
        const QColor ink(0x11, 0x18, 0x27);

        auto isFinderZone = [](int r, int c) {
            return (r < 7 && c < 7) || (r < 7 && c >= kGrid - 7) || (r >= kGrid - 7 && c < 7);
        };
        auto drawFinder = [&](int r0, int c0) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRect(QRectF(pad + c0 * cell, pad + r0 * cell, 7 * cell, 7 * cell));
            p.setBrush(Qt::white);
            p.drawRect(QRectF(pad + (c0 + 1) * cell, pad + (r0 + 1) * cell, 5 * cell, 5 * cell));
            p.setBrush(ink);
            p.drawRect(QRectF(pad + (c0 + 2) * cell, pad + (r0 + 2) * cell, 3 * cell, 3 * cell));
        };
        drawFinder(0, 0);
        drawFinder(0, kGrid - 7);
        drawFinder(kGrid - 7, 0);

        // Deterministic FNV-1a seeded matrix for data modules
        const QByteArray bytes = _payload.toUtf8();
        uint64_t state = 14695981039346656037ULL;
        for (char ch : bytes) {
            state ^= static_cast<uint8_t>(ch);
            state *= 1099511628211ULL;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (int r = 0; r < kGrid; ++r) {
            for (int c = 0; c < kGrid; ++c) {
                if (isFinderZone(r, c)) continue;
                if ((r == 7 && (c < 8 || c >= kGrid - 8)) ||
                    (c == 7 && (r < 8 || r >= kGrid - 8)) ||
                    (r == kGrid - 8 && c < 8) ||
                    (c == kGrid - 8 && r < 8)) {
                    continue;
                }
                bool bit = false;
                if (r == 6) {
                    bit = (c % 2 == 0);
                } else if (c == 6) {
                    bit = (r % 2 == 0);
                } else {
                    state ^= state >> 12;
                    state ^= state << 25;
                    state ^= state >> 27;
                    bit = (((state * 2685821657736338717ULL) >> 62) & 1ULL) != 0;
                }
                if (bit) {
                    p.drawRect(QRectF(pad + c * cell, pad + r * cell, cell + 0.25, cell + 0.25));
                }
            }
        }
    }

private:
    QString _payload;
};

// MVD models & delegates for interactive Two-Column Roles & Permissions Editor inside GuildSettingsDialog
class GuildRoleEditorListModel final : public QAbstractListModel {
public:
    explicit GuildRoleEditorListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_roles.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_roles.size())) return {};
        const auto &r = _roles[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return r.name;
        if (role == Qt::UserRole + 1) return r.roleId;
        if (role == Qt::UserRole + 2) return r.colorHex;
        if (role == Qt::UserRole + 3) return r.key;
        if (role == Qt::UserRole + 4) return r.isSystem;
        return {};
    }

    void setRoles(std::vector<OpenMeeting::GuildRole> roles) {
        if (_roles == roles) return;
        const int oldSize = static_cast<int>(_roles.size());
        const int newSize = static_cast<int>(roles.size());
        const int common = std::min(oldSize, newSize);

        int firstChanged = -1;
        int lastChanged = -1;
        for (int i = 0; i < common; ++i) {
            if (!(_roles[static_cast<size_t>(i)] == roles[static_cast<size_t>(i)])) {
                _roles[static_cast<size_t>(i)] = roles[static_cast<size_t>(i)];
                if (firstChanged < 0) {
                    firstChanged = i;
                }
                lastChanged = i;
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _roles.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _roles.push_back(std::move(roles[static_cast<size_t>(i)]));
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _roles.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

    void setSelectedRoleId(const QString &roleId) {
        if (_selectedRoleId == roleId) return;
        _selectedRoleId = roleId;
        if (!_roles.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_roles.size()) - 1, 0));
        }
    }

    const QString &selectedRoleId() const noexcept { return _selectedRoleId; }

    const OpenMeeting::GuildRole *roleAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_roles.size())) return nullptr;
        return &_roles[static_cast<size_t>(row)];
    }

    const OpenMeeting::GuildRole *findById(const QString &roleId) const {
        for (const auto &r : _roles) {
            if (r.roleId == roleId) return &r;
        }
        return nullptr;
    }

    int rowForId(const QString &roleId) const {
        for (size_t i = 0; i < _roles.size(); ++i) {
            if (_roles[i].roleId == roleId) return static_cast<int>(i);
        }
        return -1;
    }

private:
    std::vector<OpenMeeting::GuildRole> _roles;
    QString _selectedRoleId;
};

class GuildRoleEditorListDelegate final : public QStyledItemDelegate {
public:
    explicit GuildRoleEditorListDelegate(GuildRoleEditorListModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 34);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto pal = ChannelUi::resolvePalette();
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
        const QRect pill = opt.rect.adjusted(2, 2, -2, -2);
        const QString roleId = idx.data(Qt::UserRole + 1).toString();
        const QString key = idx.data(Qt::UserRole + 3).toString();
        const bool selected = (!roleId.isEmpty() && roleId == _model->selectedRoleId());
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;
        const bool isAdmin = (key == QStringLiteral("admin"));

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        if (selected || hovered) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? pal.selectedBg : pal.hoverBg);
            p->drawRoundedRect(QRectF(pill), 6.0, 6.0);
        }
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(pill), 6.0, pal.lime);
        }

        int rightEdge = pill.right() - 8;
        if (isAdmin) {
            const QPixmap &lockPix = _icons.pixmap(ChannelUi::Glyph::Lock, 12, pal.textMuted, dpr);
            p->drawPixmap(rightEdge - 12, pill.center().y() - 6, lockPix);
            rightEdge -= 18;
        }

        const QColor nameCol = ChannelUi::parseHexColor(
            idx.data(Qt::UserRole + 2).toString(), pal.textPrimary);
        p->setFont(ChannelUi::pixelFont(13, selected ? QFont::DemiBold : QFont::Medium));
        p->setPen(nameCol);
        const QRect tr(pill.left() + 10, pill.top(), std::max(0, rightEdge - pill.left() - 10), pill.height());
        const QFontMetrics fm(p->font());
        p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(idx.data(Qt::DisplayRole).toString(), Qt::ElideRight, tr.width()));
        p->restore();
    }

private:
    GuildRoleEditorListModel *_model = nullptr;
    mutable ChannelUi::IconBank _icons;
};

struct GuildRoleSwitchRow {
    enum class Kind : int {
        SectionHeader = 0,
        DisplayHoist = 1,
        DisplayMentionable = 2,
        PermissionBit = 3,
    };
    Kind kind = Kind::PermissionBit;
    QString title;
    QString description;
    qint64 permBit = 0;
};

class GuildRolePermSwitchModel final : public QAbstractListModel {
public:
    explicit GuildRolePermSwitchModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {
        buildRows();
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_rows.size());
    }

    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_rows.size())) {
            return Qt::NoItemFlags;
        }
        if (_rows[static_cast<size_t>(idx.row())].kind == GuildRoleSwitchRow::Kind::SectionHeader) {
            return Qt::NoItemFlags;
        }
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_rows.size())) return {};
        const auto &r = _rows[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole) return r.title;
        if (role == Qt::AccessibleTextRole) {
            if (r.kind == GuildRoleSwitchRow::Kind::SectionHeader) return r.title;
            return QStringLiteral("%1 (%2)").arg(
                r.title,
                isRowChecked(idx.row())
                    ? QCoreApplication::translate("MeetingUI", "Enabled")
                    : QCoreApplication::translate("MeetingUI", "Disabled"));
        }
        if (role == Qt::UserRole + 1) return static_cast<int>(r.kind);
        if (role == Qt::UserRole + 2) return r.description;
        if (role == Qt::UserRole + 3) return isRowChecked(idx.row());
        if (role == Qt::UserRole + 4) return isRowLocked(idx.row());
        return {};
    }

    void setRoleState(qint64 permissions,
                      bool hoist,
                      bool mentionable,
                      bool isAdminRole,
                      bool callerCanEditRole,
                      bool callerCanToggleAdmin) {
        _permissions = permissions;
        _hoist = hoist;
        _mentionable = mentionable;
        _isAdminRole = isAdminRole;
        _callerCanEditRole = callerCanEditRole;
        _callerCanToggleAdmin = callerCanToggleAdmin;
        if (_isAdminRole) {
            _permissions |= OpenMeeting::GuildPerm::Admin;
        }
        if (!_rows.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_rows.size()) - 1, 0));
        }
    }

    bool isRowChecked(int row) const noexcept {
        if (row < 0 || row >= static_cast<int>(_rows.size())) return false;
        const auto &r = _rows[static_cast<size_t>(row)];
        switch (r.kind) {
        case GuildRoleSwitchRow::Kind::DisplayHoist:
            return _hoist;
        case GuildRoleSwitchRow::Kind::DisplayMentionable:
            return _mentionable;
        case GuildRoleSwitchRow::Kind::PermissionBit:
            return (_permissions & r.permBit) == r.permBit;
        default:
            return false;
        }
    }

    bool isRowLocked(int row) const noexcept {
        if (row < 0 || row >= static_cast<int>(_rows.size())) return true;
        if (!_callerCanEditRole) return true;
        const auto &r = _rows[static_cast<size_t>(row)];
        if (r.kind == GuildRoleSwitchRow::Kind::SectionHeader) return true;
        if (r.kind == GuildRoleSwitchRow::Kind::PermissionBit &&
            r.permBit == OpenMeeting::GuildPerm::Admin) {
            if (_isAdminRole || !_callerCanToggleAdmin) return true;
        }
        return false;
    }

    bool toggleRow(int row) {
        if (isRowLocked(row)) return false;
        const auto &r = _rows[static_cast<size_t>(row)];
        switch (r.kind) {
        case GuildRoleSwitchRow::Kind::DisplayHoist:
            _hoist = !_hoist;
            break;
        case GuildRoleSwitchRow::Kind::DisplayMentionable:
            _mentionable = !_mentionable;
            break;
        case GuildRoleSwitchRow::Kind::PermissionBit:
            if ((_permissions & r.permBit) == r.permBit) {
                _permissions &= ~r.permBit;
            } else {
                _permissions |= r.permBit;
            }
            if (_isAdminRole) {
                _permissions |= OpenMeeting::GuildPerm::Admin;
            }
            break;
        default:
            return false;
        }
        emit dataChanged(index(row, 0), index(row, 0));
        return true;
    }

    qint64 permissions() const noexcept { return _permissions; }
    bool hoist() const noexcept { return _hoist; }
    bool mentionable() const noexcept { return _mentionable; }

    const GuildRoleSwitchRow *rowAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_rows.size())) return nullptr;
        return &_rows[static_cast<size_t>(row)];
    }

private:
    void buildRows() {
        using namespace OpenMeeting;
        using K = GuildRoleSwitchRow::Kind;
        _rows = {
            // Display switches (directly under color picker in KOOK)
            {K::DisplayHoist,
             QCoreApplication::translate("MeetingUI", "Display role members separately from online members"),
             QString(),
             0},
            {K::DisplayMentionable,
             QCoreApplication::translate("MeetingUI", "Allow anyone to @mention this role"),
             QCoreApplication::translate("MeetingUI", "Note: Members with \"Mention @everyone, @online and All Roles\" can always mention this role."),
             0},

            // General Permissions
            {K::SectionHeader, QCoreApplication::translate("MeetingUI", "General Permissions"), QString(), 0},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Administrator"),
             QCoreApplication::translate("MeetingUI", "Members with this permission have full server access and bypass channel-specific permission restrictions. High-risk permission."),
             GuildPerm::Admin},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Create Invite"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can create invite links."),
             GuildPerm::CreateInvite},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Start Team Up"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can start team-up sessions in channels."),
             GuildPerm::StartTeamUp},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Manage Text Channels"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can create, edit, and delete text channels and categories."),
             GuildPerm::ManageTextCh},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Manage Voice Channels"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can create, edit, and delete voice channels and adjust limits/bitrates."),
             GuildPerm::ManageVoiceCh},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Manage Roles & Permissions"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can manage roles and channel permission overwrites."),
             GuildPerm::ManageRoles},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "View Channels"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can browse channels in the server."),
             GuildPerm::View},

            // Text Permissions
            {K::SectionHeader, QCoreApplication::translate("MeetingUI", "Text Permissions"), QString(), 0},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Send Messages & Posts"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can send messages in text channels and publish posts."),
             GuildPerm::SendMsg},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Manage Content"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can manage content sent by other members in text channels."),
             GuildPerm::ManageMsg},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Upload Files"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can upload files (including images)."),
             GuildPerm::UploadFiles},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Mention @everyone, @online and All Roles"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can mention @everyone or @online to notify all members in this channel."),
             GuildPerm::MentionEveryone},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Add Reactions"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can add emoji reactions to messages."),
             GuildPerm::AddReactions},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Reply to Posts"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can reply to posts in post channels."),
             GuildPerm::ReplyPosts},

            // Voice Permissions
            {K::SectionHeader, QCoreApplication::translate("MeetingUI", "Voice Permissions"), QString(), 0},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Voice Connect"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can connect to voice channels."),
             GuildPerm::ConnectVoice},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Passive Voice Connect"),
             QCoreApplication::translate("MeetingUI", "Members without Voice Connect permission can still be invited or moved into a voice channel."),
             GuildPerm::PassiveConnectVoice},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Speak"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can speak in voice channels."),
             GuildPerm::SpeakVoice},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Play Soundtrack"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can play music accompaniment in voice channels."),
             GuildPerm::PlaySoundtrack},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Voice Management"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can adjust speaking mode, move members between channels, and kick members from voice."),
             GuildPerm::KickVoice},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Server Deafen"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can restrict other members from hearing voice audio in the server."),
             GuildPerm::ServerDeafenMembers},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Server Mute"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can restrict other members from speaking or playing audio in voice channels."),
             GuildPerm::ServerMuteMembers},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Use Voice Activity"),
             QCoreApplication::translate("MeetingUI", "Members without this permission must use Push-to-Talk in this channel."),
             GuildPerm::UseVoiceActivity},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Screen Share"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can share their screen with others in the channel."),
             GuildPerm::ShareScreen},
            {K::PermissionBit,
             QCoreApplication::translate("MeetingUI", "Start Recording"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can start recording in the channel."),
             GuildPerm::StartRecording},
        };
    }

    std::vector<GuildRoleSwitchRow> _rows;
    qint64 _permissions = 0;
    bool _hoist = false;
    bool _mentionable = false;
    bool _isAdminRole = false;
    bool _callerCanEditRole = false;
    bool _callerCanToggleAdmin = false;
};

class GuildRolePermSwitchDelegate final : public QStyledItemDelegate {
public:
    GuildRolePermSwitchDelegate(GuildRolePermSwitchModel *model, QListView *view, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model), _view(view) {}

    std::function<void()> onAnySwitchToggled;

    static QRect switchRectFor(const QRect &itemRect) {
        return QRect(itemRect.right() - 52, itemRect.top() + 14, 40, 22);
    }

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        const auto *row = _model ? _model->rowAt(idx.row()) : nullptr;
        const int vw = (_view && _view->viewport() && _view->viewport()->width() > 160)
            ? _view->viewport()->width()
            : std::max(360, opt.rect.width());
        if (!row) return QSize(vw, 48);
        if (row->kind == GuildRoleSwitchRow::Kind::SectionHeader) {
            return QSize(vw, 34);
        }
        const int textW = std::max(140, vw - 74);
        if (row->description.isEmpty()) {
            return QSize(vw, 44);
        }
        const QFontMetrics dfm(ChannelUi::pixelFont(11, QFont::Normal));
        const QRect db = dfm.boundingRect(QRect(0, 0, textW, 1000), Qt::TextWordWrap, row->description);
        return QSize(vw, std::max(54, 34 + db.height() + 10));
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto *row = _model->rowAt(idx.row());
        if (!row) return;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        if (row->kind == GuildRoleSwitchRow::Kind::SectionHeader) {
            p->setPen(QPen(pal.borderSubtle, 1.0));
            p->drawLine(r.left() + 8, r.top() + 4, r.right() - 8, r.top() + 4);
            p->setFont(ChannelUi::pixelFont(13, QFont::Bold));
            p->setPen(pal.textPrimary);
            p->drawText(r.adjusted(8, 10, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, row->title);
            p->restore();
            return;
        }

        const bool checked = idx.data(Qt::UserRole + 3).toBool();
        const bool locked = idx.data(Qt::UserRole + 4).toBool();
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;

        if (hovered && !locked) {
            p->setPen(Qt::NoPen);
            p->setBrush(Style::withOpacity(pal.hoverBg, 0.55));
            p->drawRoundedRect(QRectF(r.adjusted(4, 2, -4, -2)), 8.0, 8.0);
        }
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r.adjusted(4, 2, -4, -2)), 8.0, pal.lime);
        }

        const QRect swR = switchRectFor(r);
        const int textLeft = r.left() + 10;
        const int textW = std::max(80, swR.left() - 14 - textLeft);

        p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        p->setPen(locked ? pal.textMuted : pal.textPrimary);
        if (row->description.isEmpty()) {
            p->drawText(QRect(textLeft, r.top(), textW, r.height()),
                        Qt::AlignVCenter | Qt::AlignLeft, row->title);
        } else {
            p->drawText(QRect(textLeft, r.top() + 8, textW, 20),
                        Qt::AlignVCenter | Qt::AlignLeft, row->title);
            p->setFont(ChannelUi::pixelFont(11, QFont::Normal));
            p->setPen(pal.textMuted);
            p->drawText(QRect(textLeft, r.top() + 30, textW, r.height() - 36),
                        Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, row->description);
        }

        // Custom-painted 2-state green pill toggle switch (matching KOOK role permissions)
        const QRectF track(swR.left() + 0.5, swR.top() + 1.0, swR.width() - 1.0, swR.height() - 2.0);
        const qreal radius = track.height() / 2.0;
        if (checked) {
            p->setPen(Qt::NoPen);
            p->setBrush(locked ? Style::withOpacity(pal.lime, 0.45) : pal.lime);
            p->drawRoundedRect(track, radius, radius);
        } else {
            p->setPen(QPen(locked ? pal.borderSubtle : pal.textMuted, 1.4));
            p->setBrush(pal.dark ? QColor(255, 255, 255, 14) : QColor(0, 0, 0, 10));
            p->drawRoundedRect(track, radius, radius);
        }
        const qreal knobD = track.height() - 6.0;
        const qreal knobX = checked ? (track.right() - knobD - 3.0) : (track.left() + 3.0);
        p->setPen(Qt::NoPen);
        p->setBrush(checked
            ? (locked ? Style::withOpacity(pal.limeInk, 0.72) : pal.limeInk)
            : (pal.dark ? QColor(0xC6, 0xCC, 0xD4) : pal.textSecondary));
        p->drawEllipse(QRectF(knobX, track.top() + 3.0, knobD, knobD));

        // Subtle separator line below item
        p->setPen(QPen(Style::withOpacity(pal.borderSubtle, 0.6), 1.0));
        p->drawLine(r.left() + 10, r.bottom(), r.right() - 10, r.bottom());
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !idx.isValid() || !_model) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton &&
                switchRectFor(opt.rect).adjusted(-6, -6, 6, 6).contains(me->pos())) {
                if (_model->toggleRow(idx.row()) && onAnySwitchToggled) {
                    onAnySwitchToggled();
                }
                return true;
            }
        }
        return false;
    }

private:
    GuildRolePermSwitchModel *_model = nullptr;
    QListView *_view = nullptr;
};

// Custom vector UFO empty state widget matching KOOK Server Blacklist screenshot
class GuildBansEmptyStateWidget final : public QWidget {
public:
    explicit GuildBansEmptyStateWidget(QWidget *parent = nullptr)
        : QWidget(parent) {
        setMinimumHeight(280);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = ChannelUi::resolvePalette();
        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.42;

        // Minimalist vector UFO scene (matching KOOK blacklist empty art)
        const QColor lineCol = Style::withOpacity(pal.textMuted, pal.dark ? 0.55 : 0.65);
        QPen pen(lineCol, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        // Main tilted UFO saucer
        p.save();
        p.translate(cx - 10.0, cy - 38.0);
        p.rotate(14.0);
        p.drawEllipse(QRectF(-28.0, -7.0, 56.0, 17.0));
        p.drawArc(QRectF(-15.0, -18.0, 30.0, 22.0), 0, 180 * 16);
        p.drawEllipse(QRectF(-4.0, -12.0, 8.0, 7.0));
        p.drawLine(QPointF(-8.0, -17.0), QPointF(-14.0, -25.0));
        p.drawLine(QPointF(8.0, -17.0), QPointF(14.0, -25.0));
        p.setBrush(lineCol);
        p.drawEllipse(QPointF(-14.5, -25.5), 1.8, 1.8);
        p.drawEllipse(QPointF(14.5, -25.5), 1.8, 1.8);
        p.setBrush(Qt::NoBrush);
        // Saucer lights
        p.drawEllipse(QPointF(-14.0, 1.5), 1.4, 1.4);
        p.drawEllipse(QPointF(0.0, 3.0), 1.4, 1.4);
        p.drawEllipse(QPointF(14.0, 1.5), 1.4, 1.4);
        // Traction beam lines
        p.drawLine(QPointF(-11.0, 13.0), QPointF(-16.0, 27.0));
        p.drawLine(QPointF(0.0, 15.0), QPointF(-1.0, 25.0));
        p.drawLine(QPointF(11.0, 13.0), QPointF(15.0, 27.0));
        p.restore();

        // Companion smaller UFO on right
        p.save();
        p.translate(cx + 42.0, cy - 16.0);
        p.rotate(-12.0);
        p.drawEllipse(QRectF(-16.0, -4.5, 32.0, 10.0));
        p.drawArc(QRectF(-8.5, -11.0, 17.0, 13.0), 0, 180 * 16);
        p.drawLine(QPointF(-4.0, -10.5), QPointF(-7.5, -16.0));
        p.drawLine(QPointF(4.0, -10.5), QPointF(7.5, -16.0));
        p.restore();

        // Tiny ringed planet & stars
        p.drawEllipse(QPointF(cx + 38.0, cy - 52.0), 5.5, 5.5);
        p.drawArc(QRectF(cx + 28.0, cy - 55.0, 20.0, 6.0), -25 * 16, 230 * 16);
        p.drawEllipse(QPointF(cx - 48.0, cy - 54.0), 1.6, 1.6);

        // Ground cloud / hill silhouette
        QPainterPath hill;
        hill.moveTo(cx - 64.0, cy + 16.0);
        hill.quadTo(cx - 46.0, cy + 2.0, cx - 26.0, cy + 10.0);
        hill.quadTo(cx - 8.0, cy - 4.0, cx + 16.0, cy + 9.0);
        hill.quadTo(cx + 40.0, cy + 3.0, cx + 66.0, cy + 16.0);
        p.drawPath(hill);
        p.drawLine(QPointF(cx - 72.0, cy + 20.0), QPointF(cx + 72.0, cy + 20.0));

        // Heading & 2-line caption
        p.setFont(ChannelUi::pixelFont(15, QFont::Bold));
        p.setPen(pal.textPrimary);
        p.drawText(QRectF(24.0, cy + 34.0, width() - 48.0, 24.0),
                   Qt::AlignHCenter | Qt::AlignVCenter,
                   QCoreApplication::translate("MeetingUI", "No users in the blacklist"));

        p.setFont(ChannelUi::pixelFont(12, QFont::Normal));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(36.0, cy + 64.0, width() - 72.0, 64.0),
                   Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                   QCoreApplication::translate("MeetingUI",
                       "Nobody has been blacklisted, which is a good thing. Yet in a way, maybe not entirely.\n"
                       "When needed, don't hesitate to take action."));
    }
};

QString formatLocalBanTimestamp(qint64 epochMs) {
    if (epochMs <= 0) {
        return {};
    }
    const qint64 secs = epochMs / 1000;
    if (secs > 0 && secs <= 253402300799LL) {
        const std::time_t rawTime = static_cast<std::time_t>(secs);
        std::tm localTm{};
#if defined(_WIN32)
        const bool ok = (::localtime_s(&localTm, &rawTime) == 0);
#else
        const bool ok = (::localtime_r(&rawTime, &localTm) != nullptr);
#endif
        if (ok) {
            char buf[20]{};
            const int n = std::snprintf(
                buf,
                sizeof(buf),
                "%04d-%02d-%02d %02d:%02d",
                localTm.tm_year + 1900,
                localTm.tm_mon + 1,
                localTm.tm_mday,
                localTm.tm_hour,
                localTm.tm_min);
            if (n == 16) {
                return QString::fromLatin1(buf, n);
            }
        }
    }
    return QDateTime::fromMSecsSinceEpoch(epochMs).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

// MVD model & delegate for Server Blacklist entries inside GuildSettingsDialog
class GuildBansListModel final : public QAbstractListModel {
public:
    struct BanRowItem {
        OpenMeeting::GuildBan ban;
        QString titleLine;
        QString metaLine;
        QString searchKeyLower;

        bool sameVisual(const BanRowItem &o) const {
            return ban.userId == o.ban.userId &&
                ban.createdAtMs == o.ban.createdAtMs &&
                titleLine == o.titleLine &&
                metaLine == o.metaLine;
        }
    };

    explicit GuildBansListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_filtered.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_filtered.size())) return {};
        const auto &item = _filtered[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return item.ban.displayName();
        return {};
    }

    const BanRowItem *itemAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_filtered.size())) return nullptr;
        return &_filtered[static_cast<size_t>(row)];
    }

    const OpenMeeting::GuildBan *banAt(int row) const {
        const auto *item = itemAt(row);
        return item ? &item->ban : nullptr;
    }

    int rowForUserId(const QString &userId) const {
        if (userId.isEmpty()) return -1;
        for (size_t i = 0; i < _filtered.size(); ++i) {
            if (_filtered[i].ban.userId == userId) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    bool contains(const OpenMeeting::GuildBan &ban) const {
        return std::any_of(_all.begin(), _all.end(), [&](const BanRowItem &entry) {
            return entry.ban.userId == ban.userId && entry.ban.createdAtMs == ban.createdAtMs;
        });
    }

    void setBans(std::vector<OpenMeeting::GuildBan> bans, const QString &keyword) {
        std::vector<BanRowItem> built;
        built.reserve(bans.size());
        const QString sep = QStringLiteral(" · ");
        for (auto &b : bans) {
            if (!b.userId.isEmpty() && !b.avatarUrl.trimmed().isEmpty()) {
                InitialsAvatarPainter::setUserAvatarUrl(b.userId, b.avatarUrl);
            }
            BanRowItem item;
            item.titleLine = b.displayName();
            const QString trimmedAcc = b.account.trimmed();
            if (!trimmedAcc.isEmpty() && trimmedAcc != item.titleLine) {
                item.titleLine += QLatin1String(" (");
                item.titleLine += trimmedAcc;
                item.titleLine += QLatin1Char(')');
            }

            item.metaLine = QLatin1String("ID: ");
            item.metaLine += b.userId;
            const QString trimmedReason = b.reason.trimmed();
            if (!trimmedReason.isEmpty()) {
                item.metaLine += sep;
                item.metaLine += QCoreApplication::translate("MeetingUI", "Reason: %1").arg(trimmedReason);
            }
            const QString trimmedOp = b.operatorNickname.trimmed();
            if (!trimmedOp.isEmpty()) {
                item.metaLine += sep;
                item.metaLine += QCoreApplication::translate("MeetingUI", "By %1").arg(trimmedOp);
            }
            if (b.createdAtMs > 0) {
                const QString ts = formatLocalBanTimestamp(b.createdAtMs);
                if (!ts.isEmpty()) {
                    item.metaLine += sep;
                    item.metaLine += ts;
                }
            }

            item.searchKeyLower = b.displayName().toLower();
            item.searchKeyLower += QLatin1Char('\n');
            item.searchKeyLower += b.account.toLower();
            item.searchKeyLower += QLatin1Char('\n');
            item.searchKeyLower += b.userId.toLower();
            item.searchKeyLower += QLatin1Char('\n');
            item.searchKeyLower += b.reason.toLower();
            item.ban = std::move(b);
            built.push_back(std::move(item));
        }
        _all = std::move(built);
        applyFilter(keyword);
    }

    void applyFilter(const QString &keyword) {
        const QString needle = keyword.trimmed().toLower();
        std::vector<BanRowItem> next;
        next.reserve(_all.size());
        for (const auto &item : _all) {
            if (needle.isEmpty() || item.searchKeyLower.contains(needle)) {
                next.push_back(item);
            }
        }
        syncFilteredDelta(std::move(next));
    }

    void removeByUserId(const QString &userId) {
        _all.erase(
            std::remove_if(_all.begin(), _all.end(),
                           [&](const BanRowItem &item) { return item.ban.userId == userId; }),
            _all.end());
        for (int i = static_cast<int>(_filtered.size()) - 1; i >= 0; --i) {
            if (_filtered[static_cast<size_t>(i)].ban.userId == userId) {
                beginRemoveRows(QModelIndex(), i, i);
                _filtered.erase(_filtered.begin() + i);
                endRemoveRows();
            }
        }
    }

    bool totalEmpty() const noexcept { return _all.empty(); }

private:
    void syncFilteredDelta(std::vector<BanRowItem> next) {
        const int oldSize = static_cast<int>(_filtered.size());
        const int newSize = static_cast<int>(next.size());
        const int common = std::min(oldSize, newSize);

        int firstChanged = -1;
        int lastChanged = -1;
        for (int i = 0; i < common; ++i) {
            if (!_filtered[static_cast<size_t>(i)].sameVisual(next[static_cast<size_t>(i)])) {
                _filtered[static_cast<size_t>(i)] = std::move(next[static_cast<size_t>(i)]);
                if (firstChanged < 0) {
                    firstChanged = i;
                }
                lastChanged = i;
            } else {
                _filtered[static_cast<size_t>(i)] = std::move(next[static_cast<size_t>(i)]);
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _filtered.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _filtered.push_back(std::move(next[static_cast<size_t>(i)]));
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _filtered.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

    std::vector<BanRowItem> _all;
    std::vector<BanRowItem> _filtered;
};

class GuildBansListDelegate final : public QStyledItemDelegate {
public:
    GuildBansListModel *modelRef = nullptr;
    std::function<void(const OpenMeeting::GuildBan &ban)> onUnbanClicked;

    explicit GuildBansListDelegate(GuildBansListModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), modelRef(model) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 62);
    }

    static QRect unbanBtnRect(const QRect &r) {
        return QRect(r.right() - 102, r.center().y() - 14, 92, 28);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !modelRef) return;
        const auto *item = modelRef->itemAt(idx.row());
        if (!item) return;
        const auto &b = item->ban;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect.adjusted(2, 3, -2, -3);
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->setBrush(hovered ? pal.hoverBg : pal.cardBg);
        p->drawRoundedRect(QRectF(r), 8.0, 8.0);
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r), 8.0, pal.lime);
        }

        const QRectF av(r.left() + 10.0, r.center().y() - 17.0, 34.0, 34.0);
        InitialsAvatarPainter::paintAvatar(*p, av, b.userId, b.displayName());

        const QRect ubRect = unbanBtnRect(r);
        p->setPen(QPen(pal.border, 1.0));
        p->setBrush(pal.cardAltBg);
        p->drawRoundedRect(QRectF(ubRect), 6.0, 6.0);
        p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        p->setPen(pal.textPrimary);
        p->drawText(ubRect, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Remove Ban"));

        const int textLeft = qRound(av.right() + 12.0);
        const int availW = std::max(0, ubRect.left() - 10 - textLeft);

        p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        p->setPen(pal.textPrimary);
        const QFontMetrics nfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 8, availW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                    nfm.elidedText(item->titleLine, Qt::ElideRight, availW));

        p->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        p->setPen(pal.textMuted);
        const QFontMetrics mfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 30, availW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                    mfm.elidedText(item->metaLine, Qt::ElideRight, availW));
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !modelRef || !idx.isValid()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            const QRect r = opt.rect.adjusted(2, 3, -2, -3);
            if (me->button() == Qt::LeftButton && unbanBtnRect(r).contains(me->pos())) {
                if (const auto *b = modelRef->banAt(idx.row()); b && onUnbanClicked) {
                    onUnbanClicked(*b);
                }
                return true;
            }
        }
        return false;
    }
};

// Themed Add-to-Blacklist modal (pick current server member OR enter UserID/Account + optional reason)
class AddGuildBanDialog final : public MeetingUI::Window::AppDialog {
public:
    using Submit = std::function<bool(const QString &, const QString &, std::optional<qint64>,
                                      OpenMeeting::ResultCallback<OpenMeeting::GuildBan>)>;
    AddGuildBanDialog(const std::vector<OpenMeeting::GuildMember> &members,
                      const QString &ownerUserId,
                      const QString &selfUserId,
                      Submit submit,
                      QWidget *parent = nullptr)
        : AppDialog(parent, [] {
              MeetingUI::Window::AppDialogOptions opts;
              opts.preferredSize = QSize(430, 310);
              opts.resizable = false;
              return opts;
          }())
        , _submit(std::move(submit)) {
        setObjectName(QStringLiteral("channelAddGuildBanDialog"));
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Add User to Blacklist"));

        auto *lay = contentLayout();
        lay->setContentsMargins(20, 12, 20, 10);
        lay->setSpacing(10);

        auto *pickLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Select Server Member (Optional)"), contentWidget());
        pickLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        lay->addWidget(pickLbl);

        _memberCombo = createAccessibleComboBox(contentWidget());
        _memberCombo->setAccessibleName(pickLbl->text());
        _memberCombo->setFixedHeight(34);
        _memberCombo->addItem(QCoreApplication::translate("MeetingUI", "-- Enter user ID or account manually --"), QString());
        for (const auto &m : members) {
            if (m.userId.isEmpty() || m.isOwner || m.userId == ownerUserId || m.userId == selfUserId) continue;
            const QString label = m.account.trimmed().isEmpty()
                ? QStringLiteral("%1 (%2)").arg(m.displayName(), m.userId)
                : QStringLiteral("%1 (%2 · %3)").arg(m.displayName(), m.account, m.userId);
            _memberCombo->addItem(label, m.userId);
            _memberCombo->setItemData(_memberCombo->count() - 1, m.joinedAtMs, Qt::UserRole + 1);
        }
        connect(_memberCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (idx < 0 || !_targetEdit || !_memberCombo) return;
            _targetEdit->setText(_memberCombo->itemData(idx).toString());
        });
        lay->addWidget(_memberCombo);

        auto *targetLbl = new QLabel(QCoreApplication::translate("MeetingUI", "User ID or Account"), contentWidget());
        targetLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        lay->addWidget(targetLbl);

        _targetEdit = new QLineEdit(contentWidget());
        _targetEdit->setObjectName(QStringLiteral("channelGuildBanTarget"));
        connect(_targetEdit, &QLineEdit::textEdited, this, [this] {
            const QSignalBlocker blocker(_memberCombo);
            _memberCombo->setCurrentIndex(0);
        });
        _targetEdit->setAccessibleName(targetLbl->text());
        _targetEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter user ID or account to blacklist"));
        _targetEdit->setFixedHeight(34);
        lay->addWidget(_targetEdit);

        auto *reasonLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Reason (Optional)"), contentWidget());
        reasonLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        lay->addWidget(reasonLbl);

        _reasonEdit = new QLineEdit(contentWidget());
        _reasonEdit->setAccessibleName(reasonLbl->text());
        _reasonEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Optional reason visible to server admins"));
        _reasonEdit->setMaxLength(200);
        _reasonEdit->setFixedHeight(34);
        lay->addWidget(_reasonEdit);

        _errorLbl = new QLabel(contentWidget());
        _errorLbl->setWordWrap(true);
        _errorLbl->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        _errorLbl->hide();
        lay->addWidget(_errorLbl);
        lay->addStretch(1);

        auto *cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

        _confirmBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Add to Blacklist"), Style::ControlRole::Danger, true);
        _confirmBtn->setObjectName(QStringLiteral("channelGuildBanConfirm"));
        connect(_confirmBtn, &QPushButton::clicked, this, &AddGuildBanDialog::submitBan);
        connect(_targetEdit, &QLineEdit::returnPressed, this, &AddGuildBanDialog::submitBan);

        applyTheme();
        AppTheme::observeChanges(*this, [this] { applyTheme(); });
    }

private:
    void applyTheme() {
        const auto pal = ChannelUi::resolvePalette();
        const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
        if (_errorLbl) {
            _errorLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
        }
        if (contentWidget()) {
            AppTheme::styleChoiceControls(*contentWidget(), tone);
        }
    }

    void submitBan() {
        if (!_confirmBtn->isEnabled()) return;
        const QString target = _targetEdit->text().trimmed();
        if (target.isEmpty()) {
            _errorLbl->setText(QCoreApplication::translate("MeetingUI", "Please select a member or enter a user ID / account."));
            _errorLbl->show();
            return;
        }
        _errorLbl->hide();
        if (_confirmBtn) _confirmBtn->setEnabled(false);

        std::optional<qint64> joined;
        if (_memberCombo->currentIndex() > 0) {
            if (_memberCombo->currentData().toString() != target) { reject(); return; }
            joined = _memberCombo->currentData(Qt::UserRole + 1).toLongLong();
        }
        QPointer<AddGuildBanDialog> self(this);
        const bool submitted = _submit(target, _reasonEdit->text().trimmed(), joined,
            [self](bool ok, const OpenMeeting::GuildBan &, const OpenMeeting::HttpError &err) {
                if (!self) return;
                if (self->_confirmBtn) self->_confirmBtn->setEnabled(true);
                if (!ok) {
                    self->_errorLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to add user to blacklist.")
                            : err.message);
                    self->_errorLbl->show();
                    return;
                }
                self->accept();
            });
        if (!submitted && self) reject();
    }

    Submit _submit;
    QComboBox *_memberCombo = nullptr;
    QLineEdit *_targetEdit = nullptr;
    QLineEdit *_reasonEdit = nullptr;
    QLabel *_errorLbl = nullptr;
    QPushButton *_confirmBtn = nullptr;
};

// MVD model & delegate for Top-bar Inbox Popover
struct InboxEntry {
    bool isFriendRequest = false;
    QString id; // threadId or requestId
    QString peerUserId;
    QString title;
    QString subtitle;
    int badgeCount = 0;
};

class InboxListModel final : public QAbstractListModel {
public:
    explicit InboxListModel(std::vector<InboxEntry> entries, QObject *parent = nullptr)
        : QAbstractListModel(parent), _entries(std::move(entries)) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_entries.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_entries.size())) return {};
        const auto &e = _entries[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
            return QStringLiteral("%1: %2").arg(e.title, e.subtitle);
        }
        return {};
    }

    const InboxEntry *entryAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_entries.size())) return nullptr;
        return &_entries[static_cast<size_t>(row)];
    }

private:
    std::vector<InboxEntry> _entries;
};

class InboxItemDelegate final : public QStyledItemDelegate {
public:
    InboxListModel *modelRef = nullptr;
    std::function<void(const InboxEntry &)> onRowClicked;

    explicit InboxItemDelegate(InboxListModel *m, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), modelRef(m) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 52);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !modelRef) return;
        const auto *e = modelRef->entryAt(idx.row());
        if (!e) return;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect.adjusted(4, 2, -4, -2);
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(Qt::NoPen);
        p->setBrush(hovered ? pal.hoverBg : pal.cardAltBg);
        p->drawRoundedRect(QRectF(r), 8.0, 8.0);
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r), 8.0, pal.lime);
        }

        const QRectF av(r.left() + 8.0, r.center().y() - 15.0, 30.0, 30.0);
        InitialsAvatarPainter::paintAvatar(*p, av, e->peerUserId.isEmpty() ? e->title : e->peerUserId, e->title);

        int rightEdge = r.right() - 8;
        if (e->isFriendRequest) {
            const int bw = ChannelUi::paintPillBadge(
                *p, rightEdge, r.center().y(),
                QCoreApplication::translate("MeetingUI", "Friend Request"),
                pal.limeSoft, pal.lime, 18, 10);
            rightEdge -= (bw + 6);
        } else if (e->badgeCount > 0) {
            const int bw = ChannelUi::paintPillBadge(
                *p, rightEdge, r.center().y(),
                QString::number(e->badgeCount),
                pal.danger, Qt::white, 16, 10);
            rightEdge -= (bw + 6);
        }

        const int textLeft = qRound(av.right() + 8.0);
        const int availW = std::max(0, rightEdge - textLeft);

        p->setFont(ChannelUi::pixelFont(12, QFont::Bold));
        p->setPen(pal.textPrimary);
        const QFontMetrics tfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 6, availW, 17),
                    Qt::AlignVCenter | Qt::AlignLeft,
                    tfm.elidedText(e->title, Qt::ElideRight, availW));

        p->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        p->setPen(pal.textSecondary);
        const QFontMetrics sfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 24, availW, 16),
                    Qt::AlignVCenter | Qt::AlignLeft,
                    sfm.elidedText(e->subtitle, Qt::ElideRight, availW));

        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &, const QModelIndex &idx) override {
        if (!ev || !modelRef || !idx.isValid()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                if (const auto *e = modelRef->entryAt(idx.row()); e && onRowClicked) {
                    onRowClicked(*e);
                    return true;
                }
            }
        }
        return false;
    }
};

class ChannelToggleSwitch;
void ensureChannelToggleAccessibleFactoryInstalled();

class ChannelToggleSwitch final : public QAbstractButton {
public:
    explicit ChannelToggleSwitch(QWidget *parent = nullptr)
        : QAbstractButton(parent) {
        setProperty("cohavoraChannelToggleSwitch", true);
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(42, 24);
        setCursor(Qt::PointingHandCursor);
        ensureChannelToggleAccessibleFactoryInstalled();
    }

    QSize sizeHint() const override { return QSize(42, 24); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!isEnabled()) {
            p.setOpacity(0.45);
        }
        const auto pal = ChannelUi::resolvePalette();
        const QRectF track(1.5, 2.0, width() - 3.0, height() - 4.0);
        const qreal radius = track.height() / 2.0;

        if (isChecked()) {
            p.setPen(Qt::NoPen);
            p.setBrush(pal.lime);
            p.drawRoundedRect(track, radius, radius);
        } else {
            p.setPen(QPen(pal.textMuted, 1.4));
            p.setBrush(pal.dark ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 14));
            p.drawRoundedRect(track, radius, radius);
        }

        const qreal knobD = track.height() - 6.0;
        const qreal knobX = isChecked()
            ? (track.right() - knobD - 3.0)
            : (track.left() + 3.0);
        const QRectF knob(knobX, track.top() + 3.0, knobD, knobD);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? pal.limeInk : (pal.dark ? QColor(0xC6, 0xCC, 0xD4) : pal.textSecondary));
        p.drawEllipse(knob);

        if (hasFocus()) {
            Style::Primitives::drawFocusRing(p, track.adjusted(-1.0, -1.0, 1.0, 1.0), radius + 1.0, pal.lime);
        }
    }
};

class AccessibleChannelToggleSwitch final : public QAccessibleWidget {
public:
    explicit AccessibleChannelToggleSwitch(ChannelToggleSwitch *toggle)
        : QAccessibleWidget(toggle, QAccessible::CheckBox) {}

    QString text(QAccessible::Text t) const override {
        if (const auto *btn = static_cast<const ChannelToggleSwitch *>(widget())) {
            if (t == QAccessible::Name) {
                const QString acc = btn->accessibleName();
                if (!acc.isEmpty()) {
                    return acc;
                }
                if (!btn->text().isEmpty()) {
                    return btn->text();
                }
            } else if (t == QAccessible::Description) {
                const QString desc = btn->accessibleDescription();
                if (!desc.isEmpty()) {
                    return desc;
                }
            }
        }
        return QAccessibleWidget::text(t);
    }

    QAccessible::State state() const override {
        QAccessible::State st = QAccessibleWidget::state();
        if (const auto *btn = static_cast<const ChannelToggleSwitch *>(widget())) {
            st.checkable = btn->isCheckable();
            st.checked = btn->isChecked();
            if (btn->isDown()) {
                st.pressed = true;
            }
        }
        return st;
    }

    QStringList actionNames() const override {
        QStringList actions;
        if (widget() && widget()->isEnabled()) {
            actions << QAccessibleActionInterface::toggleAction()
                    << QAccessibleActionInterface::pressAction();
        }
        return actions;
    }

    void doAction(const QString &actionName) override {
        auto *btn = static_cast<ChannelToggleSwitch *>(widget());
        if (!btn || !btn->isEnabled()) {
            return;
        }
        if (actionName == QAccessibleActionInterface::toggleAction() ||
            actionName == QAccessibleActionInterface::pressAction()) {
            btn->click();
        } else {
            QAccessibleWidget::doAction(actionName);
        }
    }
};

void ensureChannelToggleAccessibleFactoryInstalled() {
    static bool s_installed = false;
    if (s_installed) {
        return;
    }
    s_installed = true;
    QAccessible::installFactory([](const QString &, QObject *object) -> QAccessibleInterface * {
        if (!object || !object->isWidgetType() ||
            !object->property("cohavoraChannelToggleSwitch").toBool()) {
            return nullptr;
        }
        if (auto *toggle = dynamic_cast<ChannelToggleSwitch *>(object)) {
            return new AccessibleChannelToggleSwitch(toggle);
        }
        return nullptr;
    });
}

} // namespace

// ---------------------------------------------------------------------------
// 1. CreateOrEditChannelDialog
// ---------------------------------------------------------------------------

CreateOrEditChannelDialog::CreateOrEditChannelDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        const QString &channelKind,
        const QString &parentCategoryId,
        const OpenMeeting::GuildChannel *existingChannel,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(444, 492);
          opts.resizable = false;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _guildId(guildId)
    , _parentCategoryId(parentCategoryId)
    , _editMode(existingChannel != nullptr) {
    setObjectName(QStringLiteral("channelCreateOrEditChannelDialog"));
    if (existingChannel) {
        _channelId = existingChannel->channelId;
        _parentCategoryId = existingChannel->parentId;
    }

    const QString effectiveKind = existingChannel
        ? existingChannel->kind
        : (channelKind == QStringLiteral("voice")
               ? QStringLiteral("voice")
               : (channelKind == QStringLiteral("category")
                      ? QStringLiteral("category")
                      : QStringLiteral("text")));
    const bool isCategoryInit = (effectiveKind == QStringLiteral("category"));

    setDialogTitle(_editMode
        ? (isCategoryInit ? QCoreApplication::translate("MeetingUI", "Edit Category")
                          : QCoreApplication::translate("MeetingUI", "Edit Channel"))
        : (isCategoryInit ? QCoreApplication::translate("MeetingUI", "Create New Category")
                          : QCoreApplication::translate("MeetingUI", "Create Channel")));

    auto *lay = contentLayout();
    lay->setContentsMargins(22, 14, 22, 12);
    lay->setSpacing(10);

    auto *kindLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Type"), contentWidget());
    kindLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(kindLbl);

    _kindCombo = createAccessibleComboBox(contentWidget());
    _kindCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Type"));
    _kindCombo->setMinimumHeight(36);
    _kindCombo->addItem(QCoreApplication::translate("MeetingUI", "# Text Channel"), QStringLiteral("text"));
    _kindCombo->addItem(QCoreApplication::translate("MeetingUI", "🔊 Voice Channel"), QStringLiteral("voice"));
    _kindCombo->addItem(QCoreApplication::translate("MeetingUI", "📁 Channel Category"), QStringLiteral("category"));
    const int initKindIdx = _kindCombo->findData(effectiveKind);
    _kindCombo->setCurrentIndex(initKindIdx >= 0 ? initKindIdx : 0);
    _kindCombo->setEnabled(!_editMode);
    lay->addWidget(_kindCombo);

    auto *nameLbl = new QLabel(
        isCategoryInit ? QCoreApplication::translate("MeetingUI", "Category Name")
                       : QCoreApplication::translate("MeetingUI", "Channel Name"),
        contentWidget());
    nameLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(nameLbl);

    _nameEdit = new QLineEdit(contentWidget());
    _nameEdit->setAccessibleName(nameLbl->text());
    _nameEdit->setPlaceholderText(isCategoryInit
        ? QCoreApplication::translate("MeetingUI", "e.g. Gaming Squad / Announcements")
        : QCoreApplication::translate("MeetingUI", "e.g. general / squad-voice"));
    _nameEdit->setFixedHeight(36);
    _nameEdit->setMaxLength(64);
    if (existingChannel) _nameEdit->setText(existingChannel->name);
    lay->addWidget(_nameEdit);

    _topicLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Channel Topic (Optional)"), contentWidget());
    _topicLabel->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(_topicLabel);

    _topicEdit = new QLineEdit(contentWidget());
    _topicEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Topic"));
    _topicEdit->setFixedHeight(36);
    _topicEdit->setMaxLength(160);
    if (existingChannel) _topicEdit->setText(existingChannel->topic);
    lay->addWidget(_topicEdit);

    _voiceFieldsHost = new QWidget(contentWidget());
    auto *vfOuterLay = new QVBoxLayout(_voiceFieldsHost);
    vfOuterLay->setContentsMargins(0, 0, 0, 0);
    vfOuterLay->setSpacing(10);

    auto *vfLay = new QHBoxLayout();
    vfLay->setContentsMargins(0, 0, 0, 0);
    vfLay->setSpacing(10);

    auto *capCol = new QVBoxLayout();
    capCol->setSpacing(6);
    auto *capLbl = new QLabel(QCoreApplication::translate("MeetingUI", "User Limit (0 = unlimited)"), _voiceFieldsHost);
    capLbl->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _userLimitSpin = new QSpinBox(_voiceFieldsHost);
    _userLimitSpin->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel User Limit"));
    _userLimitSpin->setRange(0, 99);
    _userLimitSpin->setValue(existingChannel ? existingChannel->userLimit : 25);
    _userLimitSpin->setFixedHeight(36);
    capCol->addWidget(capLbl);
    capCol->addWidget(_userLimitSpin);
    vfLay->addLayout(capCol, 1);

    auto *bitCol = new QVBoxLayout();
    bitCol->setSpacing(6);
    auto *bitLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Audio Bitrate"), _voiceFieldsHost);
    bitLbl->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _bitrateCombo = createAccessibleComboBox(_voiceFieldsHost);
    _bitrateCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel Audio Bitrate"));
    _bitrateCombo->setMinimumHeight(36);
    for (int kbps : {32, 64, 96, 128}) {
        _bitrateCombo->addItem(QStringLiteral("%1 kbps").arg(kbps), kbps);
    }
    const int curKbps = existingChannel && existingChannel->bitrateKbps > 0
        ? existingChannel->bitrateKbps
        : 64;
    const int bIdx = _bitrateCombo->findData(curKbps);
    _bitrateCombo->setCurrentIndex(bIdx >= 0 ? bIdx : 1);
    bitCol->addWidget(bitLbl);
    bitCol->addWidget(_bitrateCombo);
    vfLay->addLayout(bitCol, 1);
    vfOuterLay->addLayout(vfLay);

    auto *presenceRow = new QHBoxLayout();
    presenceRow->setSpacing(12);
    auto *presenceTxt = new QVBoxLayout();
    presenceTxt->setSpacing(3);
    auto *presenceTitle = new QLabel(
        QCoreApplication::translate("MeetingUI", "Expose Voice Presence to All Members"),
        _voiceFieldsHost);
    presenceTitle->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _exposeVoicePresenceHintLabel = new QLabel(
        QCoreApplication::translate(
            "MeetingUI",
            "When enabled, participants and screen share titles remain visible to the entire server even if this voice channel is hidden from regular members."),
        _voiceFieldsHost);
    _exposeVoicePresenceHintLabel->setWordWrap(true);
    _exposeVoicePresenceHintLabel->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    presenceTxt->addWidget(presenceTitle);
    presenceTxt->addWidget(_exposeVoicePresenceHintLabel);
    _exposeVoicePresenceSwitch = new ChannelToggleSwitch(_voiceFieldsHost);
    _exposeVoicePresenceSwitch->setAccessibleName(presenceTitle->text());
    _exposeVoicePresenceSwitch->setAccessibleDescription(_exposeVoicePresenceHintLabel->text());
    _exposeVoicePresenceSwitch->setChecked(existingChannel ? existingChannel->exposeVoicePresence : false);
    presenceRow->addLayout(presenceTxt, 1);
    presenceRow->addWidget(_exposeVoicePresenceSwitch, 0, Qt::AlignVCenter);
    vfOuterLay->addLayout(presenceRow);

    _passwordLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "Channel Password (Optional)"),
        contentWidget());
    _passwordLabel->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));

    _passwordEdit = new QLineEdit(contentWidget());
    _passwordEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Password"));
    _passwordEdit->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Leave blank for an unlocked channel"));
    _passwordEdit->setEchoMode(QLineEdit::Password);
    _passwordEdit->setFixedHeight(36);
    _passwordEdit->setMaxLength(64);

    const auto updateFieldsForKind = [this, nameLbl](const QString &kind) {
        const bool isVoice = (kind == QStringLiteral("voice"));
        const bool isCat = (kind == QStringLiteral("category"));
        _voiceFieldsHost->setVisible(isVoice);
        if (_topicLabel) _topicLabel->setVisible(!isCat);
        if (_topicEdit) _topicEdit->setVisible(!isCat);
        if (_passwordLabel) _passwordLabel->setVisible(!isCat && !_editMode);
        if (_passwordEdit) _passwordEdit->setVisible(!isCat && !_editMode);
        if (nameLbl) {
            nameLbl->setText(isCat
                ? QCoreApplication::translate("MeetingUI", "Category Name")
                : QCoreApplication::translate("MeetingUI", "Channel Name"));
        }
        if (!_editMode) {
            setDialogTitle(isCat
                ? QCoreApplication::translate("MeetingUI", "Create New Category")
                : QCoreApplication::translate("MeetingUI", "Create Channel"));
        }
        if (_submitBtn && !_editMode) {
            _submitBtn->setText(isCat
                ? QCoreApplication::translate("MeetingUI", "Create Category")
                : QCoreApplication::translate("MeetingUI", "Create Channel"));
        }
        syncDialogHeightForKind(kind);
    };
    connect(_kindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, updateFieldsForKind](int) {
        updateFieldsForKind(_kindCombo->currentData().toString());
    });
    lay->addWidget(_voiceFieldsHost);
    lay->addWidget(_passwordLabel);
    lay->addWidget(_passwordEdit);

    _errorLabel = new QLabel(contentWidget());
    _errorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    lay->addWidget(_errorLabel);
    lay->addStretch(1);

    auto *cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    _submitBtn = addActionButton(
        _editMode ? QCoreApplication::translate("MeetingUI", "Save")
                  : (isCategoryInit ? QCoreApplication::translate("MeetingUI", "Create Category")
                                    : QCoreApplication::translate("MeetingUI", "Create Channel")),
        Style::ControlRole::Primary,
        true);
    connect(_submitBtn, &QPushButton::clicked, this, &CreateOrEditChannelDialog::submit);

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
    updateFieldsForKind(effectiveKind);
}

void CreateOrEditChannelDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    if (_errorLabel) {
        _errorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    if (_exposeVoicePresenceHintLabel) {
        _exposeVoicePresenceHintLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_exposeVoicePresenceSwitch) {
        _exposeVoicePresenceSwitch->update();
    }
    if (contentWidget()) {
        AppTheme::styleChoiceControls(*contentWidget(), tone);
    }
    update();
}

void CreateOrEditChannelDialog::syncDialogHeightForKind(const QString &kind) {
    int targetH = _editMode ? 416 : 478;
    if (kind == QStringLiteral("voice")) {
        targetH = _editMode ? 578 : 640;
    } else if (kind == QStringLiteral("category")) {
        targetH = 318;
    }
    setMinimumHeight(targetH);
    setMaximumHeight(targetH);
    resize(width(), targetH);
}

void CreateOrEditChannelDialog::submit() {
    if (!_guildCatalog) return;
    const QString name = _nameEdit->text().trimmed();
    const QString kind = _kindCombo->currentData().toString();
    if (name.isEmpty()) {
        _errorLabel->setText(kind == QStringLiteral("category")
            ? QCoreApplication::translate("MeetingUI", "Please enter a category name.")
            : QCoreApplication::translate("MeetingUI", "Please enter a channel name."));
        return;
    }
    _submitBtn->setEnabled(false);
    QPointer<CreateOrEditChannelDialog> self(this);

    if (_editMode) {
        OpenMeeting::UpdateGuildChannelRequest req;
        req.guildId = _guildId;
        req.channelId = _channelId;
        req.name = name;
        if (kind != QStringLiteral("category")) {
            req.topic = _topicEdit->text().trimmed();
        }
        if (kind == QStringLiteral("voice")) {
            req.userLimit = _userLimitSpin->value();
            req.bitrateKbps = _bitrateCombo->currentData().toInt();
            if (_exposeVoicePresenceSwitch) {
                req.exposeVoicePresence = _exposeVoicePresenceSwitch->isChecked();
            }
        }
        _guildCatalog->updateChannel(
            req,
            [self](bool ok, const OpenMeeting::GuildChannel &, const OpenMeeting::HttpError &err) {
                if (!self) return;
                self->_submitBtn->setEnabled(true);
                if (!ok) {
                    self->_errorLabel->setText(err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "Failed to save changes")
                        : err.message);
                    return;
                }
                self->accept();
            });
    } else {
        OpenMeeting::CreateGuildChannelRequest req;
        req.guildId = _guildId;
        req.parentId = (kind == QStringLiteral("category")) ? QString() : _parentCategoryId;
        req.kind = kind;
        req.name = name;
        if (kind != QStringLiteral("category")) {
            req.topic = _topicEdit->text().trimmed();
            if (_passwordEdit) {
                req.password = _passwordEdit->text().trimmed();
            }
        }
        if (kind == QStringLiteral("voice")) {
            req.userLimit = _userLimitSpin->value();
            req.bitrateKbps = _bitrateCombo->currentData().toInt();
            if (_exposeVoicePresenceSwitch) {
                req.exposeVoicePresence = _exposeVoicePresenceSwitch->isChecked();
            }
        }
        _guildCatalog->createChannel(
            req,
            [self](bool ok, const OpenMeeting::GuildChannel &, const OpenMeeting::HttpError &err) {
                if (!self) return;
                self->_submitBtn->setEnabled(true);
                if (!ok) {
                    self->_errorLabel->setText(err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "Failed to create")
                        : err.message);
                    return;
                }
                self->accept();
            });
    }
}

// ---------------------------------------------------------------------------
// 1b. EditGuildNicknameDialog ("我的服务器内昵称")
// ---------------------------------------------------------------------------

EditGuildNicknameDialog::EditGuildNicknameDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(400, 256);
          opts.resizable = false;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _guildId(guildId) {
    setObjectName(QStringLiteral("channelEditGuildNicknameDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "My Server Nickname"));

    const auto guildOpt = _guildCatalog ? _guildCatalog->findGuild(guildId) : std::nullopt;
    const QString globalNick = OpenMeeting::SessionManager::instance().nickname().trimmed();

    auto *lay = contentLayout();
    lay->setContentsMargins(22, 14, 22, 10);
    lay->setSpacing(10);

    auto *lbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Display Nickname"), contentWidget());
    lbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(lbl);

    _nickEdit = new QLineEdit(contentWidget());
    _nickEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Nickname"));
    _nickEdit->setFixedHeight(36);
    _nickEdit->setMaxLength(32);
    _nickEdit->setPlaceholderText(globalNick.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Enter a nickname for this server")
        : globalNick);
    if (guildOpt && !guildOpt->myNickname.trimmed().isEmpty()) {
        _nickEdit->setText(guildOpt->myNickname.trimmed());
    }
    lay->addWidget(_nickEdit);

    _hintLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "This nickname only applies in this server. Leave blank and save to restore your default profile nickname."),
        contentWidget());
    _hintLabel->setWordWrap(true);
    _hintLabel->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    lay->addWidget(_hintLabel);

    _errorLabel = new QLabel(contentWidget());
    _errorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    lay->addWidget(_errorLabel);
    lay->addStretch(1);

    auto *cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    _saveBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Save"), Style::ControlRole::Primary, true);
    connect(_saveBtn, &QPushButton::clicked, this, &EditGuildNicknameDialog::submit);

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

void EditGuildNicknameDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    if (_hintLabel) {
        _hintLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (_errorLabel) {
        _errorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    update();
}

void EditGuildNicknameDialog::submit() {
    if (!_guildCatalog || _guildId.isEmpty()) return;
    _saveBtn->setEnabled(false);
    _errorLabel->clear();

    OpenMeeting::SetGuildPrefRequest req;
    req.guildId = _guildId;
    req.nickname = _nickEdit ? _nickEdit->text().trimmed() : QString();
    QPointer<EditGuildNicknameDialog> self(this);
    _guildCatalog->setGuildPreference(req, [self](bool ok, bool, const OpenMeeting::HttpError &err) {
        if (!self) return;
        self->_saveBtn->setEnabled(true);
        if (!ok) {
            self->_errorLabel->setText(err.message.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to save nickname")
                : err.message);
            return;
        }
        self->accept();
    });
}

// ---------------------------------------------------------------------------
// 1c. DeleteGuildConfirmDialog (Fig.4 — "删除「xxx」")
// ---------------------------------------------------------------------------

DeleteGuildConfirmDialog::DeleteGuildConfirmDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        const QString &guildName,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(444, 308);
          opts.resizable = false;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _guildId(guildId)
    , _guildName(guildName) {
    setObjectName(QStringLiteral("channelDeleteGuildConfirmDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Delete \"%1\"").arg(_guildName));

    auto *lay = contentLayout();
    lay->setContentsMargins(22, 12, 22, 10);
    lay->setSpacing(12);

    _warnBanner = new QFrame(contentWidget());
    _warnBanner->setObjectName(QStringLiteral("channelDeleteGuildWarnBanner"));
    auto *wLay = new QHBoxLayout(_warnBanner);
    wLay->setContentsMargins(12, 10, 12, 10);
    wLay->setSpacing(8);

    _warnLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "⚠ Are you sure you want to delete %1? All existing content will be permanently lost and cannot be undone!")
            .arg(_guildName),
        _warnBanner);
    _warnLabel->setWordWrap(true);
    _warnLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    wLay->addWidget(_warnLabel, 1);
    lay->addWidget(_warnBanner);

    auto *inputLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Enter Server Name"), contentWidget());
    inputLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(inputLbl);

    _nameEdit = new QLineEdit(contentWidget());
    _nameEdit->setObjectName(QStringLiteral("channelDeleteGuildNameConfirmEdit"));
    _nameEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Enter Server Name"));
    _nameEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Type \"%1\" to confirm deletion").arg(_guildName));
    _nameEdit->setFixedHeight(38);
    lay->addWidget(_nameEdit);

    _errorLabel = new QLabel(contentWidget());
    _errorLabel->setWordWrap(true);
    _errorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    lay->addWidget(_errorLabel);
    lay->addStretch(1);

    auto *cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    _deleteBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Delete Server"),
        Style::ControlRole::Danger,
        false);
    _deleteBtn->setEnabled(false);
    connect(_deleteBtn, &QPushButton::clicked, this, &DeleteGuildConfirmDialog::submitDelete);

    connect(_nameEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (_deleteBtn) {
            _deleteBtn->setEnabled(text.trimmed() == _guildName);
        }
        if (_errorLabel) {
            _errorLabel->clear();
        }
    });

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

void DeleteGuildConfirmDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    if (_warnBanner) {
        const QColor bg = pal.dark ? QColor(245, 158, 11, 34) : QColor(245, 158, 11, 26);
        const QColor bd = pal.dark ? QColor(245, 158, 11, 96) : QColor(217, 119, 6, 84);
        _warnBanner->setStyleSheet(QStringLiteral(
            "QFrame#channelDeleteGuildWarnBanner { background: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(ChannelUi::qss(bg), ChannelUi::qss(bd)));
    }
    if (_warnLabel) {
        const QColor fg = pal.dark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xB4, 0x53, 0x09);
        _warnLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;").arg(fg.name()));
    }
    if (_errorLabel) {
        _errorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    update();
}

void DeleteGuildConfirmDialog::submitDelete() {
    if (!_guildCatalog || _guildId.isEmpty()) return;
    if (!_nameEdit || _nameEdit->text().trimmed() != _guildName) {
        return;
    }
    _deleteBtn->setEnabled(false);
    _errorLabel->clear();
    QPointer<DeleteGuildConfirmDialog> self(this);
    _guildCatalog->deleteGuild(_guildId, [self](bool ok, bool, const OpenMeeting::HttpError &err) {
        if (!self) return;
        if (!ok) {
            self->_deleteBtn->setEnabled(
                self->_nameEdit && self->_nameEdit->text().trimmed() == self->_guildName);
            self->_errorLabel->setText(err.message.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to delete server. Please ensure the server is up to date and try again.")
                : err.message);
            return;
        }
        self->accept();
    });
}

// ---------------------------------------------------------------------------
// 2. GuildInviteDialog (KOOK-aligned invite modal)
// ---------------------------------------------------------------------------

GuildInviteDialog::GuildInviteDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ContactCatalogController *contactCatalog,
        OpenMeeting::DirectMessageController *directMessages,
        const QString &guildId,
        const QString &targetChannelId,
        const QString &targetChannelName,
        OpenMeeting::PresenceWatchController *presenceWatch,
        OpenMeeting::ChannelChatController *channelChat,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(436, 548);
          opts.cornerRadius = 14;
          opts.resizable = false;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _contactCatalog(contactCatalog)
    , _directMessages(directMessages)
    , _presenceWatch(presenceWatch)
    , _channelChat(channelChat)
    , _guildId(guildId)
    , _targetChannelId(targetChannelId)
    , _targetChannelName(targetChannelName) {
    setObjectName(QStringLiteral("channelGuildInviteDialog"));
    setFooterVisible(false);

    _guildName = QCoreApplication::translate("MeetingUI", "Server");
    if (_guildCatalog) {
        if (const auto g = _guildCatalog->findGuild(guildId)) {
            _guildName = g->name;
            _inviteCode = g->inviteCode;
        }
    }
    setDialogTitle(_targetChannelName.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Invite Friends to %1").arg(_guildName)
        : QCoreApplication::translate("MeetingUI", "Invite Friends to #%1").arg(_targetChannelName));

    auto *lay = contentLayout();
    lay->setContentsMargins(20, 8, 20, 18);
    lay->setSpacing(0);

    // 1. Top 38px rounded pill search bar
    _searchBarFrame = new QFrame(contentWidget());
    _searchBarFrame->setObjectName(QStringLiteral("channelInviteSearchFrame"));
    _searchBarFrame->setFixedHeight(38);
    auto *searchLay = new QHBoxLayout(_searchBarFrame);
    searchLay->setContentsMargins(12, 0, 10, 0);
    searchLay->setSpacing(6);

    _searchEdit = new QLineEdit(_searchBarFrame);
    _searchEdit->setObjectName(QStringLiteral("channelInviteSearchEdit"));
    _searchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search Friends"));
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search"));
    _searchEdit->setFrame(false);
    _searchEdit->setFont(ChannelUi::pixelFont(13, QFont::Normal));
    searchLay->addWidget(_searchEdit, 1);

    _searchIconLbl = new QLabel(_searchBarFrame);
    _searchIconLbl->setFixedSize(18, 18);
    _searchIconLbl->setAlignment(Qt::AlignCenter);
    searchLay->addWidget(_searchIconLbl, 0, Qt::AlignVCenter);
    lay->addWidget(_searchBarFrame);
    lay->addSpacing(12);

    // 2. 56px "Start Live Squad Invite" action row
    _squadRow = new QWidget(contentWidget());
    _squadRow->setFixedHeight(56);
    auto *sqLay = new QHBoxLayout(_squadRow);
    sqLay->setContentsMargins(6, 6, 4, 6);
    sqLay->setSpacing(12);

    _squadBadgeLbl = new QLabel(_squadRow);
    _squadBadgeLbl->setObjectName(QStringLiteral("channelInviteSquadBadge"));
    _squadBadgeLbl->setFixedSize(36, 36);
    _squadBadgeLbl->setAlignment(Qt::AlignCenter);
    sqLay->addWidget(_squadBadgeLbl, 0, Qt::AlignVCenter);

    auto *sqTextCol = new QVBoxLayout();
    sqTextCol->setContentsMargins(0, 0, 0, 0);
    sqTextCol->setSpacing(2);
    _squadTitleLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Start Live Squad Invite"), _squadRow);
    _squadTitleLbl->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    _squadSubLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Send your squad invite to the server channel"), _squadRow);
    _squadSubLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    sqTextCol->addWidget(_squadTitleLbl);
    sqTextCol->addWidget(_squadSubLbl);
    sqLay->addLayout(sqTextCol, 1);

    _launchSquadBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Launch"), _squadRow);
    _launchSquadBtn->setObjectName(QStringLiteral("channelInviteLaunchSquadBtn"));
    _launchSquadBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start Live Squad Invite"));
    _launchSquadBtn->setFixedSize(64, 30);
    _launchSquadBtn->setCursor(Qt::PointingHandCursor);
    _launchSquadBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    connect(_launchSquadBtn, &QPushButton::clicked, this, &GuildInviteDialog::triggerLiveSquadInvite);
    sqLay->addWidget(_launchSquadBtn, 0, Qt::AlignVCenter);
    lay->addWidget(_squadRow);

    lay->addSpacing(6);
    _squadDivider = new QFrame(contentWidget());
    _squadDivider->setObjectName(QStringLiteral("channelInviteSquadDivider"));
    _squadDivider->setFixedHeight(1);
    lay->addWidget(_squadDivider);
    lay->addSpacing(6);

    // 3. Flat borderless MVD friends list
    _contactsView = new QListView(contentWidget());
    _contactsView->setObjectName(QStringLiteral("channelInviteContactsListView"));
    _contactsView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Invitable Friends List"));
    _contactsView->setFrameShape(QFrame::NoFrame);
    _contactsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _contactsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _contactsView->setSelectionMode(QAbstractItemView::NoSelection);
    _contactsView->setMouseTracking(true);
    _contactsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_contactsView, Style::SurfaceRole::ContentTransparent);
    _contactsView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_contactsView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *cModel = new QuickInviteContactsModel(_contactsView);
    std::vector<QuickInviteContactsModel::Entry> entries;
    if (_contactCatalog) {
        for (const auto &c : _contactCatalog->contacts()) {
            if (c.isBlocked || c.targetUserId.isEmpty()) continue;
            if (c.profile && !c.profile->avatarUrl.trimmed().isEmpty()) {
                InitialsAvatarPainter::setUserAvatarUrl(c.targetUserId, c.profile->avatarUrl);
            }
            const auto st = _presenceWatch
                ? _presenceWatch->statusFor(c.targetUserId)
                : OpenMeeting::PresenceStatus::Offline;
            entries.push_back({c.targetUserId, c.effectiveDisplayName(), st, false});
        }
        std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
            const bool aOnline = (a.status != OpenMeeting::PresenceStatus::Offline);
            const bool bOnline = (b.status != OpenMeeting::PresenceStatus::Offline);
            if (aOnline != bOnline) return aOnline;
            return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
        });
    }
    cModel->setEntries(std::move(entries));
    _markRowInvited = [cModel](int row) {
        cModel->markInvited(row);
    };
    connect(_searchEdit, &QLineEdit::textChanged, this, [this, cModel](const QString &q) {
        const QString prevUserId = (_contactsView && _contactsView->currentIndex().isValid())
            ? _contactsView->currentIndex().data(Qt::UserRole + 1).toString()
            : QString();
        cModel->setFilterText(q);
        if (_contactsView && !prevUserId.isEmpty()) {
            const int row = cModel->rowForUserId(prevUserId);
            if (row >= 0) {
                _contactsView->setCurrentIndex(cModel->index(row, 0));
            }
        }
    });
    if (_presenceWatch) {
        connect(_presenceWatch, &OpenMeeting::PresenceWatchController::presencesUpdated,
                this, [this, cModel](const QStringList &) {
                    cModel->refreshPresences(_presenceWatch);
                });
    }
    InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] {
        if (_contactsView && _contactsView->viewport()) {
            _contactsView->viewport()->update();
        }
    });

    auto *cDel = new QuickInviteContactsDelegate(_contactsView);
    cDel->onInviteClicked = [this](int row, const QString &peerUserId) {
        triggerInviteForRow(row, peerUserId);
    };
    _contactsView->setModel(cModel);
    _contactsView->setItemDelegate(cDel);
    _contactsView->installEventFilter(this);
    lay->addWidget(_contactsView, 1);

    // 4. Bottom Share Link Block
    lay->addSpacing(12);
    _shareCaptionLbl = new QLabel(
        QCoreApplication::translate("MeetingUI", "Share this link so friends can click to join your channel"),
        contentWidget());
    _shareCaptionLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    lay->addWidget(_shareCaptionLbl);
    lay->addSpacing(6);

    _linkBoxFrame = new QFrame(contentWidget());
    _linkBoxFrame->setObjectName(QStringLiteral("channelInviteLinkBoxFrame"));
    _linkBoxFrame->setFixedHeight(44);
    auto *linkLay = new QHBoxLayout(_linkBoxFrame);
    linkLay->setContentsMargins(12, 4, 6, 4);
    linkLay->setSpacing(6);

    _codeEdit = new QLineEdit(_linkBoxFrame);
    _codeEdit->setObjectName(QStringLiteral("channelInviteShareLinkEdit"));
    _codeEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Invite Link"));
    _codeEdit->setReadOnly(true);
    _codeEdit->setFrame(false);
    _codeEdit->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    linkLay->addWidget(_codeEdit, 1);

    _qrBtn = new QPushButton(_linkBoxFrame);
    _qrBtn->setObjectName(QStringLiteral("channelInviteQrButton"));
    _qrBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Show Invite QR Code"));
    _qrBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Show Invite QR Code"));
    _qrBtn->setFixedSize(30, 30);
    _qrBtn->setCursor(Qt::PointingHandCursor);
    _qrBtn->setFlat(true);
    connect(_qrBtn, &QPushButton::clicked, this, &GuildInviteDialog::showInviteQrPopover);
    linkLay->addWidget(_qrBtn, 0, Qt::AlignVCenter);

    _copyBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy"), _linkBoxFrame);
    _copyBtn->setObjectName(QStringLiteral("channelInviteCopyLinkBtn"));
    _copyBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Copy Invite Link"));
    _copyBtn->setFixedSize(68, 32);
    _copyBtn->setCursor(Qt::PointingHandCursor);
    _copyBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    connect(_copyBtn, &QPushButton::clicked, this, [this] {
        if (auto *cb = QGuiApplication::clipboard()) {
            cb->setText(_codeEdit ? _codeEdit->text() : _inviteCode);
        }
        if (_copyBtn) {
            _copyBtn->setText(QCoreApplication::translate("MeetingUI", "Copied"));
            QPointer<QPushButton> btnGuard(_copyBtn);
            QTimer::singleShot(2000, this, [btnGuard] {
                if (btnGuard) btnGuard->setText(QCoreApplication::translate("MeetingUI", "Copy"));
            });
        }
    });
    linkLay->addWidget(_copyBtn, 0, Qt::AlignVCenter);
    lay->addWidget(_linkBoxFrame);

    lay->addSpacing(8);
    auto *expRow = new QHBoxLayout();
    expRow->setContentsMargins(0, 0, 0, 0);
    expRow->setSpacing(4);
    _expiryLbl = new QLabel(contentWidget());
    _expiryLbl->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    expRow->addWidget(_expiryLbl, 0, Qt::AlignVCenter);

    _editExpiryBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit"), contentWidget());
    _editExpiryBtn->setObjectName(QStringLiteral("channelInviteEditExpiryBtn"));
    _editExpiryBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Regenerate Invite Link"));
    _editExpiryBtn->setCursor(Qt::PointingHandCursor);
    _editExpiryBtn->setFlat(true);
    _editExpiryBtn->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    connect(_editExpiryBtn, &QPushButton::clicked, this, &GuildInviteDialog::refreshInviteFromServer);
    expRow->addWidget(_editExpiryBtn, 0, Qt::AlignVCenter);
    expRow->addStretch(1);
    lay->addLayout(expRow);

    updateShareLinkUi();
    updateExpiryLabel();
    refreshInviteFromServer();

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

QString GuildInviteDialog::formatShareLink(const QString &code) const {
    const QString clean = code.trimmed();
    if (clean.isEmpty()) return {};
    const QString rawServer = OpenMeeting::SessionManager::instance().serverBaseUrl().trimmed();
    const QUrl url = QUrl::fromUserInput(rawServer);
    if (url.isValid() && !url.scheme().isEmpty() && !url.host().isEmpty()) {
        QString origin = QStringLiteral("%1://%2").arg(url.scheme(), url.host());
        if (url.port() > 0 &&
            !((url.scheme() == QStringLiteral("http") && url.port() == 80) ||
              (url.scheme() == QStringLiteral("https") && url.port() == 443))) {
            origin += QStringLiteral(":%1").arg(url.port());
        }
        return QStringLiteral("%1/i/%2").arg(origin, clean);
    }
    return clean;
}

void GuildInviteDialog::refreshInviteFromServer() {
    if (!_guildCatalog || _guildId.isEmpty()) return;
    if (_editExpiryBtn) _editExpiryBtn->setEnabled(false);
    OpenMeeting::CreateGuildInviteRequest req;
    req.guildId = _guildId;
    req.channelId = _targetChannelId;
    QPointer<GuildInviteDialog> self(this);
    _guildCatalog->createInvite(
        req,
        [self](bool ok, const OpenMeeting::GuildInviteResponse &resp, const OpenMeeting::HttpError &) {
            if (!self) return;
            if (self->_editExpiryBtn) self->_editExpiryBtn->setEnabled(true);
            if (ok && !resp.inviteCode.isEmpty()) {
                self->_inviteCode = resp.inviteCode;
                self->_inviteExpiresAtMs = resp.expiresAtMs;
                self->updateShareLinkUi();
                self->updateExpiryLabel();
            }
        });
}

void GuildInviteDialog::updateShareLinkUi() {
    if (!_codeEdit) return;
    const QString code = _inviteCode.isEmpty() ? _guildId : _inviteCode;
    _codeEdit->setText(formatShareLink(code));
}

void GuildInviteDialog::updateExpiryLabel() {
    if (!_expiryLbl) return;
    qint64 remainingMins = 6LL * 24 * 60 + 23 * 60 + 59;
    if (_inviteExpiresAtMs > 0) {
        const qint64 deltaMs = _inviteExpiresAtMs - QDateTime::currentMSecsSinceEpoch();
        remainingMins = std::max<qint64>(1, deltaMs / 60000);
    }
    const qint64 days = remainingMins / (24 * 60);
    const qint64 hours = (remainingMins % (24 * 60)) / 60;
    const qint64 mins = remainingMins % 60;
    _expiryLbl->setText(
        QCoreApplication::translate("MeetingUI", "Your invite link will expire in %1d %2h %3m.")
            .arg(days)
            .arg(hours)
            .arg(mins));
}

void GuildInviteDialog::showInviteQrPopover() {
    if (!_qrBtn || !_codeEdit) return;
    const QString link = _codeEdit->text().trimmed();
    if (link.isEmpty()) return;

    auto *popup = new ChannelUi::ChannelPopupFrame(this);
    popup->setObjectName(QStringLiteral("channelInviteQrPopover"));
    popup->setCornerRadius(12.0);
    const int m = ChannelUi::ChannelPopupFrame::kShadowMargin;
    auto *lay = new QVBoxLayout(popup);
    lay->setContentsMargins(m + 14, m + 12, m + 14, m + 14);
    lay->setSpacing(8);

    const auto pal = ChannelUi::resolvePalette();
    auto *title = new QLabel(
        _targetChannelName.isEmpty() ? _guildName : QStringLiteral("#%1").arg(_targetChannelName),
        popup);
    title->setAlignment(Qt::AlignCenter);
    title->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    title->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    lay->addWidget(title);

    auto *qrWrap = new QFrame(popup);
    qrWrap->setStyleSheet(QStringLiteral("background: #FFFFFF; border-radius: 10px; padding: 4px;"));
    auto *qrLay = new QVBoxLayout(qrWrap);
    qrLay->setContentsMargins(4, 4, 4, 4);
    qrLay->addWidget(new InviteQrMatrixWidget(link, qrWrap), 0, Qt::AlignCenter);
    lay->addWidget(qrWrap, 0, Qt::AlignCenter);

    auto *codeLbl = new QLabel(_inviteCode.isEmpty() ? _guildId : _inviteCode, popup);
    codeLbl->setAlignment(Qt::AlignCenter);
    codeLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    codeLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textSecondary.name()));
    codeLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(codeLbl);

    auto *copyPopBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy Invite Link"), popup);
    copyPopBtn->setFixedHeight(30);
    copyPopBtn->setCursor(Qt::PointingHandCursor);
    copyPopBtn->setFont(ChannelUi::pixelFont(12, QFont::Bold));
    copyPopBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 0 12px; }"
        "QPushButton:hover { background: %3; }")
        .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name()));
    connect(copyPopBtn, &QPushButton::clicked, popup, [popup, link] {
        if (auto *cb = QGuiApplication::clipboard()) {
            cb->setText(link);
        }
        popup->retirePopup();
    });
    lay->addWidget(copyPopBtn);

    popup->adjustSize();
    const QPoint btnTopLeft = _qrBtn->mapToGlobal(QPoint(0, 0));
    const QPoint pos(
        btnTopLeft.x() + _qrBtn->width() / 2 - popup->width() / 2,
        btnTopLeft.y() - popup->height() - 6);
    popup->move(pos);
    popup->show();
}

void GuildInviteDialog::triggerLiveSquadInvite() {
    if (!_launchSquadBtn) return;
    QString targetVoiceId = _targetChannelId;
    QString targetVoiceName = _targetChannelName;
    QString targetTextId;
    if (_guildCatalog) {
        if (const auto g = _guildCatalog->findGuild(_guildId)) {
            if (!_guildCatalog->selectedTextChannelId().isEmpty()) {
                for (const auto &ch : g->channels) {
                    if (ch.isText() && ch.channelId == _guildCatalog->selectedTextChannelId()) {
                        targetTextId = ch.channelId;
                        break;
                    }
                }
            }
            for (const auto &ch : g->channels) {
                if (targetTextId.isEmpty() && ch.isText()) {
                    targetTextId = ch.channelId;
                }
                if (targetVoiceId.isEmpty() && ch.isVoice()) {
                    targetVoiceId = ch.channelId;
                    targetVoiceName = ch.name;
                }
            }
        }
    }

    const QString shareLink = _codeEdit ? _codeEdit->text() : formatShareLink(_inviteCode);
    if (auto *cb = QGuiApplication::clipboard(); cb && !shareLink.isEmpty()) {
        cb->setText(shareLink);
    }
    if (_channelChat && !targetTextId.isEmpty() && !targetVoiceId.isEmpty()) {
        _channelChat->sendVoiceInviteMessage(
            _guildId,
            targetTextId,
            targetVoiceId,
            targetVoiceName.isEmpty() ? _guildName : targetVoiceName,
            QCoreApplication::translate("MeetingUI", "Join my live squad in #%1! %2")
                .arg(targetVoiceName.isEmpty() ? _guildName : targetVoiceName, shareLink));
    } else if (_channelChat && !targetTextId.isEmpty()) {
        _channelChat->sendTextMessage(
            _guildId,
            targetTextId,
            QCoreApplication::translate("MeetingUI", "Live squad invite for %1: %2").arg(_guildName, shareLink));
    }
    _launchSquadBtn->setText(QCoreApplication::translate("MeetingUI", "Sent"));
    _launchSquadBtn->setEnabled(false);
}

void GuildInviteDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();
    if (_searchBarFrame) {
        _searchBarFrame->setStyleSheet(QStringLiteral(
            "QFrame#channelInviteSearchFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(ChannelUi::qss(pal.inputBg), ChannelUi::qss(pal.border)));
    }
    if (_searchEdit) {
        _searchEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: transparent; color: %1; border: none; padding: 0; }")
            .arg(pal.textPrimary.name()));
    }
    if (_searchIconLbl) {
        _searchIconLbl->setPixmap(_icons.pixmap(ChannelUi::Glyph::Search, 16, pal.textMuted, dpr));
    }
    if (_squadBadgeLbl) {
        _squadBadgeLbl->setStyleSheet(QStringLiteral(
            "QLabel#channelInviteSquadBadge { background: %1; border-radius: 10px; }")
            .arg(ChannelUi::qss(Style::withOpacity(pal.success, pal.dark ? 0.20 : 0.14))));
        _squadBadgeLbl->setPixmap(_icons.pixmap(ChannelUi::Glyph::Users, 18, pal.success, dpr));
    }
    if (_squadTitleLbl) {
        _squadTitleLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    }
    if (_squadSubLbl) {
        _squadSubLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_launchSquadBtn) {
        _launchSquadBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; color: %1; border: 1px solid %2; border-radius: 6px; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:disabled { background: %4; color: %5; border: none; }")
            .arg(pal.textPrimary.name(),
                 ChannelUi::qss(pal.border),
                 ChannelUi::qss(pal.hoverBg),
                 ChannelUi::qss(pal.cardAltBg),
                 pal.textMuted.name()));
    }
    if (_squadDivider) {
        _squadDivider->setStyleSheet(QStringLiteral("background: %1;").arg(ChannelUi::qss(pal.borderSubtle)));
    }
    if (_shareCaptionLbl) {
        _shareCaptionLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_linkBoxFrame) {
        _linkBoxFrame->setStyleSheet(QStringLiteral(
            "QFrame#channelInviteLinkBoxFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(ChannelUi::qss(pal.inputBg), ChannelUi::qss(pal.border)));
    }
    if (_codeEdit) {
        _codeEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: transparent; color: %1; border: none; padding: 0; }")
            .arg(pal.textPrimary.name()));
    }
    if (_qrBtn) {
        _qrBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::QrCode, 16, pal.textSecondary, dpr)));
        _qrBtn->setIconSize(QSize(16, 16));
        _qrBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 6px; }"
            "QPushButton:hover { background: %1; }")
            .arg(ChannelUi::qss(pal.hoverBg)));
    }
    if (_copyBtn) {
        _copyBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 0 12px; }"
            "QPushButton:hover { background: %3; }")
            .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name()));
    }
    if (_expiryLbl) {
        _expiryLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_editExpiryBtn) {
        const QColor linkCol = pal.dark ? QColor(0x3B, 0x82, 0xF6) : pal.accent;
        _editExpiryBtn->setStyleSheet(QStringLiteral(
            "QPushButton { color: %1; background: transparent; border: none; padding: 0 2px; }"
            "QPushButton:hover { text-decoration: underline; }")
            .arg(linkCol.name()));
    }
    if (_contactsView && _contactsView->viewport()) {
        _contactsView->viewport()->update();
    }
    update();
}

void GuildInviteDialog::triggerInviteForRow(int row, const QString &peerUserId) {
    if (!_directMessages || peerUserId.isEmpty()) return;
    if (_markRowInvited) {
        _markRowInvited(row);
    }
    const QString codeText = _codeEdit ? _codeEdit->text() : _guildId;
    const QString gId = _guildId;
    const QString gName = _guildName;
    const QString chId = _targetChannelId;
    const QString chName = _targetChannelName;
    QPointer<OpenMeeting::DirectMessageController> dm(_directMessages);
    dm->openThreadWithPeer(
        peerUserId,
        false,
        [dm, gId, chId, chName, gName, codeText](bool ok, const OpenMeeting::DmThread &t, const OpenMeeting::HttpError &) {
            if (!dm || !ok || t.threadId.isEmpty()) return;
            if (!chId.isEmpty()) {
                dm->sendVoiceInvite(t.threadId, gId, chId, chName);
            } else {
                dm->sendTextMessage(
                    t.threadId,
                    QCoreApplication::translate("MeetingUI", "Invited you to join server \"%1\". Invite code: %2").arg(gName, codeText));
            }
        });
}

bool GuildInviteDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _contactsView && _contactsView && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat()) {
            const bool isActivate = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space);
            const bool isMenu = (ke->key() == Qt::Key_Menu ||
                (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)));
            if (isActivate || isMenu) {
                QModelIndex idx = _contactsView->currentIndex();
                if (!idx.isValid() && _contactsView->model() && _contactsView->model()->rowCount() > 0) {
                    idx = _contactsView->model()->index(0, 0);
                    _contactsView->setCurrentIndex(idx);
                }
                if (idx.isValid()) {
                    const bool alreadyInvited = idx.data(Qt::UserRole + 2).toBool();
                    const QString peerId = idx.data(Qt::UserRole + 1).toString();
                    if (isMenu) {
                        const QRect vr = _contactsView->visualRect(idx);
                        const QPoint globalPos = _contactsView->viewport()->mapToGlobal(
                            vr.isValid() ? vr.center() : _contactsView->viewport()->rect().center());
                        auto *menu = new QMenu(this);
                        menu->setAttribute(Qt::WA_DeleteOnClose, true);
                        AppTheme::styleMenu(
                            *menu,
                            AppTheme::effectiveTheme() == AppTheme::Theme::Dark
                                ? AppTheme::Tone::Dark
                                : AppTheme::Tone::Light);
                        auto *invAct = menu->addAction(
                            alreadyInvited
                                ? QCoreApplication::translate("MeetingUI", "Sent")
                                : QCoreApplication::translate("MeetingUI", "Send Invite"));
                        invAct->setEnabled(!alreadyInvited);
                        connect(invAct, &QAction::triggered, this, [this, row = idx.row(), peerId] {
                            triggerInviteForRow(row, peerId);
                        });
                        menu->popup(globalPos);
                    } else if (!alreadyInvited) {
                        triggerInviteForRow(idx.row(), peerId);
                    }
                    return true;
                }
            }
        }
    }
    return AppDialog::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------
// 3. GuildSettingsDialog (Fig.2 — KOOK-style two-column MVD server settings)
// ---------------------------------------------------------------------------

namespace {

enum class GuildNavRowKind : int {
    GroupHeader = 0,
    TabItem = 1,
    Divider = 2,
    DangerAction = 3,
};

struct GuildNavEntry {
    GuildNavRowKind kind = GuildNavRowKind::TabItem;
    QString label;
    GuildSettingsTab tab = GuildSettingsTab::Overview;
};

class GuildSettingsNavModel final : public QAbstractListModel {
public:
    explicit GuildSettingsNavModel(std::vector<GuildNavEntry> entries, QObject *parent = nullptr)
        : QAbstractListModel(parent), _entries(std::move(entries)) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_entries.size());
    }

    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_entries.size())) {
            return Qt::NoItemFlags;
        }
        const auto k = _entries[static_cast<size_t>(idx.row())].kind;
        if (k == GuildNavRowKind::GroupHeader || k == GuildNavRowKind::Divider) {
            return Qt::NoItemFlags;
        }
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_entries.size())) return {};
        const auto &e = _entries[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return e.label;
        if (role == Qt::UserRole + 1) return static_cast<int>(e.kind);
        if (role == Qt::UserRole + 2) return static_cast<int>(e.tab);
        return {};
    }

    void setActiveTab(GuildSettingsTab tab) {
        _activeTab = tab;
        if (!_entries.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_entries.size()) - 1, 0));
        }
    }

    GuildSettingsTab activeTab() const noexcept { return _activeTab; }

    int rowForTab(GuildSettingsTab tab) const {
        for (size_t i = 0; i < _entries.size(); ++i) {
            if (_entries[i].kind == GuildNavRowKind::TabItem && _entries[i].tab == tab) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const GuildNavEntry *entryAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_entries.size())) return nullptr;
        return &_entries[static_cast<size_t>(row)];
    }

private:
    std::vector<GuildNavEntry> _entries;
    GuildSettingsTab _activeTab = GuildSettingsTab::Overview;
};

class GuildSettingsNavDelegate final : public QStyledItemDelegate {
public:
    explicit GuildSettingsNavDelegate(GuildSettingsNavModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        const auto kind = static_cast<GuildNavRowKind>(idx.data(Qt::UserRole + 1).toInt());
        if (kind == GuildNavRowKind::GroupHeader) {
            return QSize(opt.rect.width(), idx.row() == 0 ? 26 : 38);
        }
        if (kind == GuildNavRowKind::Divider) return QSize(opt.rect.width(), 14);
        return QSize(opt.rect.width(), 36);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto pal = ChannelUi::resolvePalette();
        const auto kind = static_cast<GuildNavRowKind>(idx.data(Qt::UserRole + 1).toInt());
        const QString text = idx.data(Qt::DisplayRole).toString();
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        if (kind == GuildNavRowKind::GroupHeader) {
            if (idx.row() > 0) {
                p->setPen(QPen(pal.borderSubtle, 1.0));
                const int divY = opt.rect.top() + 7;
                p->drawLine(opt.rect.left() + 8, divY, opt.rect.right() - 8, divY);
            }
            p->setFont(ChannelUi::pixelFont(11, QFont::Bold));
            p->setPen(Style::withOpacity(pal.textMuted, 0.88));
            const QRect headerRect(
                opt.rect.left() + 8,
                opt.rect.bottom() - 20,
                std::max(0, opt.rect.width() - 16),
                18);
            p->drawText(headerRect, Qt::AlignVCenter | Qt::AlignLeft, text);
            p->restore();
            return;
        }
        if (kind == GuildNavRowKind::Divider) {
            p->setPen(QPen(pal.borderSubtle, 1.0));
            const int y = opt.rect.center().y();
            p->drawLine(opt.rect.left() + 8, y, opt.rect.right() - 8, y);
            p->restore();
            return;
        }

        const QRect pill = opt.rect.adjusted(8, 2, -4, -2);
        if (kind == GuildNavRowKind::DangerAction) {
            if (hovered) {
                p->setPen(Qt::NoPen);
                p->setBrush(pal.dangerSoft);
                p->drawRoundedRect(QRectF(pill), 8.0, 8.0);
            }
            p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
            p->setPen(pal.danger);
            p->drawText(pill.adjusted(12, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
            if ((opt.state & QStyle::State_HasFocus) != 0) {
                Style::Primitives::drawFocusRing(*p, QRectF(pill), 8.0, pal.danger);
            }
            p->restore();
            return;
        }

        const auto tab = static_cast<GuildSettingsTab>(idx.data(Qt::UserRole + 2).toInt());
        const bool active = (_model->activeTab() == tab);
        if (active || hovered) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? pal.limeSoft : pal.hoverBg);
            p->drawRoundedRect(QRectF(pill), 8.0, 8.0);
        }
        if (active) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.lime);
            const QRectF bar(pill.left() + 3.0, pill.center().y() - 8.0, 3.5, 16.0);
            p->drawRoundedRect(bar, 1.75, 1.75);
        }
        p->setFont(ChannelUi::pixelFont(13, active ? QFont::DemiBold : QFont::Medium));
        p->setPen(active ? pal.lime : pal.textPrimary);
        p->drawText(pill.adjusted(12, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(pill), 8.0, pal.lime);
        }
        p->restore();
    }

private:
    GuildSettingsNavModel *_model = nullptr;
};

// Small custom-painted 36x36 rounded server icon preview widget for Overview page
class GuildOverviewIconBadge final : public QWidget {
public:
    explicit GuildOverviewIconBadge(QWidget *parent = nullptr)
        : QWidget(parent) {
        setFixedSize(36, 36);
        InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] { update(); });
    }

    void setIconState(const QString &guildId, const QString &iconText, const QString &colorHex, const QString &iconUrl) {
        _guildId = guildId;
        _iconText = iconText;
        _colorHex = colorHex;
        if (!_guildId.isEmpty()) {
            InitialsAvatarPainter::setUserAvatarUrl(QStringLiteral("guild:%1").arg(_guildId), iconUrl);
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = ChannelUi::resolvePalette();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QColor bg = ChannelUi::parseHexColor(_colorHex, pal.lime);
        InitialsAvatarPainter::paintRoundedRectIcon(
            p,
            r,
            9.0,
            _guildId.isEmpty() ? QString() : QStringLiteral("guild:%1").arg(_guildId),
            _iconText.isEmpty() ? QStringLiteral("S") : _iconText,
            bg,
            13);
        p.setPen(QPen(pal.borderSubtle, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 9.0, 9.0);
    }

private:
    QString _guildId;
    QString _iconText;
    QString _colorHex;
};

// Custom-painted right-hand preview card matching Fig.2
class GuildOverviewPreviewCard final : public QWidget {
public:
    explicit GuildOverviewPreviewCard(QWidget *parent = nullptr)
        : QWidget(parent) {
        setFixedWidth(244);
        setMinimumHeight(256);
        InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] { update(); });
    }

    void setPreviewData(const QString &guildId,
                        const QString &name,
                        const QString &iconText,
                        const QString &colorHex,
                        const QString &iconUrl,
                        int onlineCount) {
        _guildId = guildId;
        _name = name;
        _iconText = iconText;
        _colorHex = colorHex;
        _onlineCount = std::max(1, onlineCount);
        if (!_guildId.isEmpty()) {
            InitialsAvatarPainter::setUserAvatarUrl(QStringLiteral("guild:%1").arg(_guildId), iconUrl);
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = ChannelUi::resolvePalette();
        const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        QPainterPath clipPath;
        clipPath.addRoundedRect(card, 12.0, 12.0);
        p.setClipPath(clipPath);

        // Base surface
        p.fillRect(card, pal.cardAltBg);

        // Top gradient banner tinted with server card color
        const QColor tint = ChannelUi::parseHexColor(_colorHex, pal.lime);
        const QRectF banner(card.left(), card.top(), card.width(), 116.0);
        QLinearGradient grad(banner.topLeft(), banner.bottomRight());
        grad.setColorAt(0.0, tint.lighter(pal.dark ? 115 : 132));
        grad.setColorAt(0.55, tint);
        grad.setColorAt(1.0, tint.darker(pal.dark ? 145 : 112));
        p.fillRect(banner, grad);

        // Soft highlight sheen
        QLinearGradient sheen(banner.topLeft(), banner.bottomLeft());
        sheen.setColorAt(0.0, QColor(255, 255, 255, pal.dark ? 32 : 52));
        sheen.setColorAt(1.0, QColor(0, 0, 0, pal.dark ? 36 : 12));
        p.fillRect(banner, sheen);

        // Overlapping server rounded icon badge (renders uploaded image or fallback text)
        const QRectF badgeRect(card.left() + 16.0, banner.bottom() - 26.0, 48.0, 48.0);
        const QString glyphText = !_iconText.trimmed().isEmpty()
            ? _iconText.trimmed().left(2)
            : (_name.trimmed().isEmpty() ? QStringLiteral("S") : _name.trimmed().left(2));
        InitialsAvatarPainter::paintRoundedRectIcon(
            p,
            badgeRect,
            12.0,
            _guildId.isEmpty() ? QString() : QStringLiteral("guild:%1").arg(_guildId),
            glyphText,
            tint,
            16);
        p.setPen(QPen(pal.cardAltBg, 3.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(badgeRect, 12.0, 12.0);

        // Server name
        const qreal textLeft = card.left() + 16.0;
        const qreal textW = card.width() - 32.0;
        p.setFont(ChannelUi::pixelFont(16, QFont::Bold));
        p.setPen(pal.textPrimary);
        const QFontMetrics nfm(p.font());
        p.drawText(
            QRectF(textLeft, badgeRect.bottom() + 10.0, textW, 24.0),
            Qt::AlignVCenter | Qt::AlignLeft,
            nfm.elidedText(_name.isEmpty() ? QCoreApplication::translate("MeetingUI", "Untitled Server") : _name,
                           Qt::ElideRight, qRound(textW)));

        // Subtitle ("非公开服务器")
        p.setFont(ChannelUi::pixelFont(11, QFont::Normal));
        p.setPen(pal.textMuted);
        p.drawText(
            QRectF(textLeft, badgeRect.bottom() + 36.0, textW, 18.0),
            Qt::AlignVCenter | Qt::AlignLeft,
            QCoreApplication::translate("MeetingUI", "Private Server"));

        // Online pill row
        const qreal onlineY = card.bottom() - 28.0;
        p.setPen(Qt::NoPen);
        p.setBrush(pal.success);
        p.drawEllipse(QPointF(textLeft + 4.5, onlineY + 8.0), 4.0, 4.0);
        p.setFont(ChannelUi::pixelFont(11, QFont::Medium));
        p.setPen(pal.textSecondary);
        p.drawText(
            QRectF(textLeft + 14.0, onlineY, textW - 14.0, 16.0),
            Qt::AlignVCenter | Qt::AlignLeft,
            QCoreApplication::translate("MeetingUI", "%1 Online").arg(_onlineCount));

        // Outer crisp border
        p.setClipping(false);
        p.setPen(QPen(pal.borderSubtle, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(card, 12.0, 12.0);
    }

private:
    QString _guildId;
    QString _name;
    QString _iconText;
    QString _colorHex;
    int _onlineCount = 1;
};

// MVD model & delegate for Channel Management tab
class GuildChannelsManageModel final : public QAbstractListModel {
public:
    explicit GuildChannelsManageModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_channels.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_channels.size())) return {};
        const auto &ch = _channels[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return ch.name;
        if (role == Qt::UserRole + 1) return ch.channelId;
        if (role == Qt::UserRole + 2) return ch.kind;
        if (role == Qt::UserRole + 3) return ch.topic;
        if (role == Qt::UserRole + 4) return ch.userLimit;
        if (role == Qt::UserRole + 5) return ch.bitrateKbps;
        return {};
    }

    int rowForId(const QString &channelId) const {
        if (channelId.isEmpty()) return -1;
        for (size_t i = 0; i < _channels.size(); ++i) {
            if (_channels[i].channelId == channelId) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void setChannels(std::vector<OpenMeeting::GuildChannel> channels) {
        std::stable_sort(channels.begin(), channels.end(),
                         [](const OpenMeeting::GuildChannel &a, const OpenMeeting::GuildChannel &b) {
                             auto rank = [](const QString &k) {
                                 if (k == QStringLiteral("category")) return 0;
                                 if (k == QStringLiteral("text")) return 1;
                                 return 2;
                             };
                             if (rank(a.kind) != rank(b.kind)) return rank(a.kind) < rank(b.kind);
                             if (a.position != b.position) return a.position < b.position;
                             return a.channelId < b.channelId;
                         });
        if (_channels == channels) {
            return;
        }
        const int oldSize = static_cast<int>(_channels.size());
        const int newSize = static_cast<int>(channels.size());
        const int common = std::min(oldSize, newSize);

        int firstChanged = -1;
        int lastChanged = -1;
        for (int i = 0; i < common; ++i) {
            if (!(_channels[static_cast<size_t>(i)] == channels[static_cast<size_t>(i)])) {
                _channels[static_cast<size_t>(i)] = channels[static_cast<size_t>(i)];
                if (firstChanged < 0) {
                    firstChanged = i;
                }
                lastChanged = i;
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _channels.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _channels.push_back(std::move(channels[static_cast<size_t>(i)]));
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _channels.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

private:
    std::vector<OpenMeeting::GuildChannel> _channels;
};

class GuildChannelsManageDelegate final : public QStyledItemDelegate {
public:
    std::function<void(const QString &channelId)> onEditClicked;
    std::function<void(const QString &channelId, const QString &name)> onDeleteClicked;

    explicit GuildChannelsManageDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 52);
    }

    static QRect deleteBtnRect(const QRect &r) {
        return QRect(r.right() - 62, r.center().y() - 13, 54, 26);
    }
    static QRect editBtnRect(const QRect &r) {
        return QRect(r.right() - 122, r.center().y() - 13, 54, 26);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid()) return;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect.adjusted(2, 3, -2, -3);
        const QString kind = idx.data(Qt::UserRole + 2).toString();
        const QString name = idx.data(Qt::DisplayRole).toString();
        const QString topic = idx.data(Qt::UserRole + 3).toString();
        const int userLimit = idx.data(Qt::UserRole + 4).toInt();
        const int kbps = idx.data(Qt::UserRole + 5).toInt();

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->setBrush(pal.cardBg);
        p->drawRoundedRect(QRectF(r), 8.0, 8.0);

        QString tag = QCoreApplication::translate("MeetingUI", "Text");
        QColor tagBg = pal.limeSoft;
        QColor tagFg = pal.lime;
        if (kind == QStringLiteral("voice")) {
            tag = QCoreApplication::translate("MeetingUI", "Voice");
            tagBg = Style::withOpacity(pal.success, pal.dark ? 0.22 : 0.14);
            tagFg = pal.success;
        } else if (kind == QStringLiteral("category")) {
            tag = QCoreApplication::translate("MeetingUI", "Category");
            tagBg = pal.cardAltBg;
            tagFg = pal.textSecondary;
        }
        const QRect badgeR(r.left() + 10, r.center().y() - 10, 38, 20);
        p->setPen(Qt::NoPen);
        p->setBrush(tagBg);
        p->drawRoundedRect(QRectF(badgeR), 5.0, 5.0);
        p->setFont(ChannelUi::pixelFont(10, QFont::Bold));
        p->setPen(tagFg);
        p->drawText(badgeR, Qt::AlignCenter, tag);

        const QRect editR = editBtnRect(r);
        const QRect delR = deleteBtnRect(r);

        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->setBrush(pal.cardAltBg);
        p->drawRoundedRect(QRectF(editR), 6.0, 6.0);
        p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        p->setPen(pal.textPrimary);
        p->drawText(editR, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Edit"));

        p->setPen(QPen(pal.danger, 1.0));
        p->setBrush(pal.dangerSoft);
        p->drawRoundedRect(QRectF(delR), 6.0, 6.0);
        p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        p->setPen(pal.danger);
        p->drawText(delR, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Delete"));

        const int textLeft = badgeR.right() + 10;
        const int availW = std::max(0, editR.left() - 10 - textLeft);
        p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        p->setPen(pal.textPrimary);
        const QFontMetrics nfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 5, availW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                    nfm.elidedText(name, Qt::ElideRight, availW));

        QString sub;
        if (kind == QStringLiteral("voice")) {
            sub = QCoreApplication::translate("MeetingUI", "Limit %1 · %2 kbps")
                .arg(userLimit > 0 ? QString::number(userLimit) : QCoreApplication::translate("MeetingUI", "Unlimited"))
                .arg(kbps > 0 ? kbps : 64);
        } else if (kind == QStringLiteral("category")) {
            sub = QCoreApplication::translate("MeetingUI", "Channel category group");
        } else {
            sub = topic.isEmpty() ? QCoreApplication::translate("MeetingUI", "No channel topic yet") : topic;
        }
        p->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        p->setPen(pal.textMuted);
        const QFontMetrics sfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 24, availW, 16), Qt::AlignVCenter | Qt::AlignLeft,
                    sfm.elidedText(sub, Qt::ElideRight, availW));
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r), 8.0, pal.lime);
        }
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !idx.isValid()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                const QRect r = opt.rect.adjusted(2, 3, -2, -3);
                const QString chId = idx.data(Qt::UserRole + 1).toString();
                if (editBtnRect(r).contains(me->pos())) {
                    if (onEditClicked) onEditClicked(chId);
                    return true;
                }
                if (deleteBtnRect(r).contains(me->pos())) {
                    if (onDeleteClicked) onDeleteClicked(chId, idx.data(Qt::DisplayRole).toString());
                    return true;
                }
            }
        }
        return false;
    }
};

// MVD model & delegate for Members Management tab
class GuildMembersManageModel final : public QAbstractListModel {
public:
    QString selfUserId;
    bool canManageRoles = false;
    bool canRemove = false;
    explicit GuildMembersManageModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_filtered.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_filtered.size())) return {};
        const auto &m = _filtered[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return m.displayName();
        if (role == Qt::AccessibleDescriptionRole) {
            QStringList actions;
            if (m.isOwner || m.userId == _ownerId) return QCoreApplication::translate("MeetingUI", "Owner");
            if (canManageRoles) actions << QCoreApplication::translate("MeetingUI", "Roles");
            if (canRemove && m.userId != selfUserId)
                actions << QCoreApplication::translate("MeetingUI", "Kick")
                        << QCoreApplication::translate("MeetingUI", "Blacklist");
            if (!actions.isEmpty())
                return QCoreApplication::translate("MeetingUI", "Press Enter for member actions. %1")
                    .arg(actions.join(QStringLiteral(", ")));
        }
        return {};
    }

    const OpenMeeting::GuildMember *memberAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_filtered.size())) return nullptr;
        return &_filtered[static_cast<size_t>(row)];
    }

    int rowForUserId(const QString &userId) const {
        if (userId.isEmpty()) return -1;
        for (size_t i = 0; i < _filtered.size(); ++i) {
            if (_filtered[i].userId == userId) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void setMembers(std::vector<OpenMeeting::GuildMember> members, const QString &ownerId, const QString &keyword) {
        const bool metaChanged = (_ownerId != ownerId);
        _ownerId = ownerId;
        _all = std::move(members);
        applyFilter(keyword, metaChanged);
    }

    void applyFilter(const QString &keyword, bool forceRefreshCommon = false) {
        const QString needle = keyword.trimmed().toLower();
        std::vector<OpenMeeting::GuildMember> next;
        next.reserve(_all.size());
        for (const auto &m : _all) {
            if (needle.isEmpty() ||
                m.displayName().toLower().contains(needle) ||
                m.userId.toLower().contains(needle)) {
                next.push_back(m);
            }
        }
        std::stable_sort(next.begin(), next.end(), [this](const OpenMeeting::GuildMember &a, const OpenMeeting::GuildMember &b) {
            const bool aOwner = (a.userId == _ownerId);
            const bool bOwner = (b.userId == _ownerId);
            if (aOwner != bOwner) return aOwner;
            if (a.online != b.online) return a.online;
            return a.displayName().compare(b.displayName(), Qt::CaseInsensitive) < 0;
        });

        if (!forceRefreshCommon && _filtered == next) {
            return;
        }
        const int oldSize = static_cast<int>(_filtered.size());
        const int newSize = static_cast<int>(next.size());
        const int common = std::min(oldSize, newSize);

        int firstChanged = forceRefreshCommon && common > 0 ? 0 : -1;
        int lastChanged = forceRefreshCommon && common > 0 ? common - 1 : -1;
        for (int i = 0; i < common; ++i) {
            if (!(_filtered[static_cast<size_t>(i)] == next[static_cast<size_t>(i)])) {
                _filtered[static_cast<size_t>(i)] = next[static_cast<size_t>(i)];
                if (firstChanged < 0) {
                    firstChanged = i;
                }
                lastChanged = std::max(lastChanged, i);
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _filtered.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _filtered.push_back(std::move(next[static_cast<size_t>(i)]));
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _filtered.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

    const QString &ownerId() const noexcept { return _ownerId; }

private:
    QString _ownerId;
    std::vector<OpenMeeting::GuildMember> _all;
    std::vector<OpenMeeting::GuildMember> _filtered;
};

class GuildMembersManageDelegate final : public QStyledItemDelegate {
public:
    GuildMembersManageModel *modelRef = nullptr;
    std::function<void(const OpenMeeting::GuildMember &m, const QPoint &globalPos)> onRolesClicked;
    std::function<void(const OpenMeeting::GuildMember &m)> onKickClicked;
    std::function<void(const OpenMeeting::GuildMember &m)> onBanClicked;

    explicit GuildMembersManageDelegate(GuildMembersManageModel *m, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), modelRef(m) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 54);
    }

    static QRect banBtnRect(const QRect &r) {
        return QRect(r.right() - 62, r.center().y() - 13, 54, 26);
    }
    static QRect kickBtnRect(const QRect &r, bool hasBan) {
        return QRect(r.right() - (hasBan ? 122 : 62), r.center().y() - 13, 54, 26);
    }
    static QRect rolesBtnRect(const QRect &r, bool hasKick, bool hasBan) {
        const int shift = (hasBan ? 60 : 0) + (hasKick ? 60 : 0);
        return QRect(r.right() - 70 - shift, r.center().y() - 13, 62, 26);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !modelRef) return;
        const auto *m = modelRef->memberAt(idx.row());
        if (!m) return;
        const auto pal = ChannelUi::resolvePalette();
        const QRect r = opt.rect.adjusted(2, 3, -2, -3);
        const bool isRowOwner = m->isOwner || m->userId == modelRef->ownerId();
        const bool showBan = modelRef->canRemove && !isRowOwner && m->userId != modelRef->selfUserId;
        const bool showKick = showBan;
        const bool showRoles = modelRef->canManageRoles && !isRowOwner;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->setBrush(pal.cardBg);
        p->drawRoundedRect(QRectF(r), 8.0, 8.0);

        const QRectF av(r.left() + 10.0, r.center().y() - 15.0, 30.0, 30.0);
        InitialsAvatarPainter::paintAvatar(
            *p, av, m->userId, m->displayName(),
            m->online ? OpenMeeting::PresenceStatus::Online : OpenMeeting::PresenceStatus::Offline,
            pal.cardBg);

        int rightEdge = r.right() - 10;
        if (showBan) {
            const QRect br = banBtnRect(r);
            p->setPen(QPen(pal.danger, 1.0));
            p->setBrush(pal.dangerSoft);
            p->drawRoundedRect(QRectF(br), 6.0, 6.0);
            p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
            p->setPen(pal.danger);
            p->drawText(br, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Blacklist"));
            rightEdge = br.left() - 6;
        }
        if (showKick) {
            const QRect kr = kickBtnRect(r, showBan);
            p->setPen(QPen(pal.borderSubtle, 1.0));
            p->setBrush(pal.cardAltBg);
            p->drawRoundedRect(QRectF(kr), 6.0, 6.0);
            p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
            p->setPen(pal.danger);
            p->drawText(kr, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Kick"));
            rightEdge = kr.left() - 6;
        }
        if (showRoles) {
            const QRect rr = rolesBtnRect(r, showKick, showBan);
            p->setPen(QPen(pal.borderSubtle, 1.0));
            p->setBrush(pal.cardAltBg);
            p->drawRoundedRect(QRectF(rr), 6.0, 6.0);
            p->setFont(ChannelUi::pixelFont(11, QFont::Medium));
            p->setPen(pal.textPrimary);
            p->drawText(rr, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Roles"));
            rightEdge = rr.left() - 8;
        }

        const QString badge = isRowOwner
            ? QCoreApplication::translate("MeetingUI", "Owner")
            : m->highestRoleName;
        if (!badge.isEmpty()) {
            const QColor badgeCol = isRowOwner
                ? pal.warning
                : ChannelUi::parseHexColor(m->highestRoleColor, pal.textSecondary);
            const int bw = ChannelUi::paintPillBadge(
                *p, rightEdge, r.center().y(), badge,
                Style::withOpacity(badgeCol, pal.dark ? 0.24 : 0.14), badgeCol, 18, 10);
            rightEdge -= (bw + 8);
        }

        const int textLeft = qRound(av.right() + 10.0);
        const int availW = std::max(0, rightEdge - textLeft);
        p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        p->setPen(pal.textPrimary);
        const QFontMetrics nfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 6, availW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                    nfm.elidedText(m->displayName(), Qt::ElideRight, availW));

        const QString sub = m->online
            ? (!m->activeChannelName.isEmpty()
                   ? QCoreApplication::translate("MeetingUI", "In Voice · %1").arg(m->activeChannelName)
                   : QCoreApplication::translate("MeetingUI", "Online · ID: %1").arg(m->userId))
            : QCoreApplication::translate("MeetingUI", "Offline · ID: %1").arg(m->userId);
        p->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        p->setPen(pal.textMuted);
        const QFontMetrics sfm(p->font());
        p->drawText(QRect(textLeft, r.top() + 26, availW, 16), Qt::AlignVCenter | Qt::AlignLeft,
                    sfm.elidedText(sub, Qt::ElideRight, availW));
        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r), 8.0, pal.lime);
        }
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !modelRef || !idx.isValid()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                const auto *m = modelRef->memberAt(idx.row());
                if (!m) return false;
                const QRect r = opt.rect.adjusted(2, 3, -2, -3);
                const bool isRowOwner = m->isOwner || m->userId == modelRef->ownerId();
                const bool showBan = modelRef->canRemove && !isRowOwner && m->userId != modelRef->selfUserId;
                const bool showKick = showBan;
                const bool showRoles = modelRef->canManageRoles && !isRowOwner;
                if (showBan && banBtnRect(r).contains(me->pos())) {
                    if (onBanClicked) onBanClicked(*m);
                    return true;
                }
                if (showKick && kickBtnRect(r, showBan).contains(me->pos())) {
                    if (onKickClicked) onKickClicked(*m);
                    return true;
                }
                if (showRoles && rolesBtnRect(r, showKick, showBan).contains(me->pos())) {
                    if (onRolesClicked) onRolesClicked(*m, ChannelUi::mouseGlobalPos(me));
                    return true;
                }
            }
        }
        return false;
    }
};

constexpr const char *kGuildCardSwatches[16] = {
    // Row 1: Deep / dark accents (matching Fig.2)
    "#64748B", "#2D6A4F", "#4F46E5", "#2563EB", "#9A6B42", "#0F766E", "#7F1D1D", "#6B705C",
    // Row 2: Light / pastel accents (matching Fig.2)
    "#93C5FD", "#F0ABFC", "#F9A8D4", "#C4B5FD", "#FDE68A", "#BBF7D0", "#99F6E4", "#C7D2FE",
};

constexpr const char *kGuildRoleColorSwatches[16] = {
    // Row 1: Vivid role accent colors (matching KOOK role color swatches)
    "#1ABC9C", "#2ECC71", "#3498DB", "#9B59B6", "#E91E63", "#F1C40F", "#E67E22", "#E74C3C",
    // Row 2: Deeper tones & neutral slate
    "#11806A", "#1F8B4C", "#206694", "#71368A", "#AD1457", "#C27C0E", "#A84300", "#99AAB5",
};

} // namespace

GuildSettingsDialog::GuildSettingsDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        int initialTab,
        std::function<bool(const QString &)> isHideMutedChannels,
        std::function<void(const QString &, bool)> setHideMutedChannels,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(960, 660);
          opts.resizable = true;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _guildId(guildId)
    , _isHideMutedChannels(std::move(isHideMutedChannels))
    , _setHideMutedChannels(std::move(setHideMutedChannels)) {
    setObjectName(QStringLiteral("channelGuildSettingsDialog"));
    setMinimumSize(820, 560);

    const auto guildOpt = _guildCatalog ? _guildCatalog->findGuild(guildId) : std::nullopt;
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    _actorId = selfId;
    _authGeneration = OpenMeeting::SessionManager::instance().authGeneration();
    _isOwner = guildOpt && !selfId.isEmpty() && (guildOpt->ownerUserId == selfId);
    _canManageServer = _isOwner || (_guildCatalog && _guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::Admin));
    _canManageRoles = _canManageServer ||
        (_guildCatalog && _guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageRoles));
    _canManageChannels = _canManageServer ||
        (_guildCatalog && (_guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageTextCh) ||
                           _guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageVoiceCh)));

    const QString gName = guildOpt ? guildOpt->name : QCoreApplication::translate("MeetingUI", "Server");
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Server Settings · %1").arg(gName));

    auto *lay = contentLayout();
    lay->setContentsMargins(16, 10, 16, 10);
    lay->setSpacing(0);

    auto *bodyRow = new QHBoxLayout();
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(16);

    // 100% MVD Grouped Left Navigation List
    std::vector<GuildNavEntry> navEntries;
    if (_canManageServer || _canManageRoles) {
        navEntries.push_back({GuildNavRowKind::GroupHeader, QCoreApplication::translate("MeetingUI", "Basic Settings"), GuildSettingsTab::Overview});
        if (_canManageServer) {
            navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Overview"), GuildSettingsTab::Overview});
        }
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Roles & Permissions"), GuildSettingsTab::Roles});
    }
    if (_canManageChannels) {
        navEntries.push_back({GuildNavRowKind::GroupHeader, QCoreApplication::translate("MeetingUI", "Management"), GuildSettingsTab::Channels});
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Channels"), GuildSettingsTab::Channels});
    }
    if (_canManageServer) {
        navEntries.push_back({GuildNavRowKind::GroupHeader, QCoreApplication::translate("MeetingUI", "User Management"), GuildSettingsTab::Members});
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Members"), GuildSettingsTab::Members});
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Invites"), GuildSettingsTab::Invites});
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Server Blacklist"), GuildSettingsTab::Bans});
    }
    navEntries.push_back({GuildNavRowKind::GroupHeader, QCoreApplication::translate("MeetingUI", "Personal Preferences"), GuildSettingsTab::Notifications});
    navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Notification Settings"), GuildSettingsTab::Notifications});
    navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Privacy Settings"), GuildSettingsTab::Privacy});
    if (!_canManageServer && !_canManageRoles) {
        navEntries.push_back({GuildNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Roles & Permissions"), GuildSettingsTab::Roles});
    }
    if (_isOwner) {
        navEntries.push_back({GuildNavRowKind::Divider, QString(), GuildSettingsTab::Overview});
        navEntries.push_back({GuildNavRowKind::DangerAction, QCoreApplication::translate("MeetingUI", "Delete Server"), GuildSettingsTab::Overview});
    }

    _navView = new QListView(contentWidget());
    _navView->setObjectName(QStringLiteral("channelGuildSettingsNavView"));
    _navView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Settings Navigation"));
    _navView->setFixedWidth(176);
    _navView->setFrameShape(QFrame::NoFrame);
    _navView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _navView->setSelectionMode(QAbstractItemView::SingleSelection);
    _navView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _navView->setMouseTracking(true);
    _navView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_navView, Style::SurfaceRole::ContentTransparent);
    _navView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_navView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *navModel = new GuildSettingsNavModel(std::move(navEntries), _navView);
    auto *navDel = new GuildSettingsNavDelegate(navModel, _navView);
    _navView->setModel(navModel);
    _navView->setItemDelegate(navDel);

    auto handleNavActivation = [this, navModel](const QModelIndex &idx) {
        if (!idx.isValid()) return;
        const auto *entry = navModel->entryAt(idx.row());
        if (!entry) return;
        if (entry->kind == GuildNavRowKind::DangerAction) {
            openDeleteServerConfirmation();
            return;
        }
        if (entry->kind == GuildNavRowKind::TabItem) {
            selectTab(entry->tab);
        }
    };
    connect(_navView, &QListView::clicked, this, handleNavActivation);
    connect(_navView, &QListView::activated, this, handleNavActivation);
    bodyRow->addWidget(_navView, 0);

    auto *sep = new QFrame(contentWidget());
    sep->setFrameShape(QFrame::VLine);
    sep->setFixedWidth(1);
    sep->setObjectName(QStringLiteral("channelGuildSettingsNavDivider"));
    bodyRow->addWidget(sep, 0);

    // Right Stacked Pages
    _stack = new QStackedWidget(contentWidget());
    auto registerPage = [&](GuildSettingsTab tab, QWidget *page) {
        const int idx = _stack->addWidget(page);
        _tabToPageIndex.insert(static_cast<int>(tab), idx);
    };
    if (_canManageServer) {
        registerPage(GuildSettingsTab::Overview, buildOverviewPage());
    }
    registerPage(GuildSettingsTab::Roles, buildRolesPage());
    if (_canManageChannels) {
        registerPage(GuildSettingsTab::Channels, buildChannelsPage());
    }
    if (_canManageServer) {
        registerPage(GuildSettingsTab::Members, buildMembersPage());
        registerPage(GuildSettingsTab::Invites, buildInvitesPage());
        registerPage(GuildSettingsTab::Bans, buildBansPage());
    }
    registerPage(GuildSettingsTab::Notifications, buildNotificationsPage());
    registerPage(GuildSettingsTab::Privacy, buildPrivacyPage());

    bodyRow->addWidget(_stack, 1);
    lay->addLayout(bodyRow, 1);

    auto *closeBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Done"), Style::ControlRole::Primary, true);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    if (_guildCatalog) {
        connect(_guildCatalog, &QObject::destroyed, this, &QDialog::reject);
        connect(&OpenMeeting::SessionManager::instance(), &OpenMeeting::SessionManager::authenticationReset,
                this, &QDialog::reject);
        connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildsChanged, this, [this] {
            if (!_guildCatalog || !_guildCatalog->findGuild(_guildId)) {
                _guildCatalog = nullptr;
                reject();
                return;
            }
            syncRolesFromCatalog(_selectedRoleId);
        });
        connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildUpdated,
                this, [this](const QString &gId) {
                    if (gId != _guildId) return;
                    syncOverviewFromCatalog();
                    syncRolesFromCatalog(_selectedRoleId);
                    syncChannelsModel();
                    syncInviteFromCatalog();
                });
        connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildMembersChanged,
                this, [this](const QString &gId) {
                    if (gId != _guildId) return;
                    syncMembersModel();
                    syncOverviewFromCatalog();
                });
    }

    auto targetTab = static_cast<GuildSettingsTab>(initialTab);
    if (!_tabToPageIndex.contains(static_cast<int>(targetTab))) {
        targetTab = _canManageServer ? GuildSettingsTab::Overview : GuildSettingsTab::Notifications;
    }
    selectTab(targetTab);
    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

QWidget *GuildSettingsDialog::buildOverviewPage() {
    auto *scroll = new QScrollArea(_stack);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setAutoFillBackground(false);
    Style::setSurfaceRole(*scroll, Style::SurfaceRole::ContentTransparent);
    scroll->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*scroll->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *page = new QWidget(scroll);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 8, 12);
    lay->setSpacing(14);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Server Overview"), page);
    title->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    lay->addWidget(title);

    auto *secBasic = new QLabel(QCoreApplication::translate("MeetingUI", "Server Basic Info"), page);
    secBasic->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    lay->addWidget(secBasic);

    // Top Card Container (Left Info + Swatches, Right Preview Card)
    _infoCard = new QFrame(page);
    _infoCard->setObjectName(QStringLiteral("channelGuildOverviewCard"));
    auto *topCardLay = new QHBoxLayout(_infoCard);
    topCardLay->setContentsMargins(16, 16, 16, 16);
    topCardLay->setSpacing(18);

    // Left column
    auto *leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    auto addRow = [&](const QString &labelText, QWidget *valWidget, QWidget *editWidget) {
        auto *row = new QHBoxLayout();
        row->setSpacing(10);
        auto *lbl = new QLabel(labelText, _infoCard);
        lbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        lbl->setFixedWidth(74);
        row->addWidget(lbl, 0, Qt::AlignVCenter);
        row->addWidget(valWidget, 1, Qt::AlignVCenter);
        if (editWidget) {
            row->addWidget(editWidget, 1, Qt::AlignVCenter);
            editWidget->hide();
        }
        leftCol->addLayout(row);
    };

    _nameValueLbl = new QLabel(_infoCard);
    _nameValueLbl->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    _nameValueLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    _nameEdit = new QLineEdit(_infoCard);
    _nameEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Name"));
    _nameEdit->setFixedHeight(32);
    _nameEdit->setMaxLength(64);
    addRow(QCoreApplication::translate("MeetingUI", "Server Name"), _nameValueLbl, _nameEdit);

    // Server Icon row: always shows 36x36 live image/text preview + Upload Image / Use Text + fallback initials in edit mode
    {
        auto *iconRow = new QHBoxLayout();
        iconRow->setSpacing(10);
        auto *lbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Icon"), _infoCard);
        lbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        lbl->setFixedWidth(74);
        iconRow->addWidget(lbl, 0, Qt::AlignVCenter);

        auto *controlsWrap = new QWidget(_infoCard);
        auto *controlsLay = new QHBoxLayout(controlsWrap);
        controlsLay->setContentsMargins(0, 0, 0, 0);
        controlsLay->setSpacing(8);
        controlsLay->addStretch(1);

        _iconPreviewWidget = new GuildOverviewIconBadge(controlsWrap);
        controlsLay->addWidget(_iconPreviewWidget, 0, Qt::AlignVCenter);

        _uploadIconBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Upload Image..."), controlsWrap);
        _uploadIconBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Upload Server Icon Image"));
        _uploadIconBtn->setCursor(Qt::PointingHandCursor);
        _uploadIconBtn->setFixedHeight(30);
        Style::setControlRole(*_uploadIconBtn, Style::ControlRole::Secondary);
        connect(_uploadIconBtn, &QPushButton::clicked, this, &GuildSettingsDialog::pickCustomGuildIcon);
        controlsLay->addWidget(_uploadIconBtn, 0, Qt::AlignVCenter);

        _resetIconBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Use Text"), controlsWrap);
        _resetIconBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Reset Server Icon to Text"));
        _resetIconBtn->setCursor(Qt::PointingHandCursor);
        _resetIconBtn->setFixedHeight(30);
        Style::setControlRole(*_resetIconBtn, Style::ControlRole::Secondary);
        connect(_resetIconBtn, &QPushButton::clicked, this, &GuildSettingsDialog::resetGuildIconToText);
        controlsLay->addWidget(_resetIconBtn, 0, Qt::AlignVCenter);

        _iconTextEdit = new QLineEdit(controlsWrap);
        _iconTextEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Icon Text"));
        _iconTextEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "1–2 chars"));
        _iconTextEdit->setFixedHeight(30);
        _iconTextEdit->setFixedWidth(74);
        _iconTextEdit->setMaxLength(4);
        _iconTextEdit->hide();
        controlsLay->addWidget(_iconTextEdit, 0, Qt::AlignVCenter);

        iconRow->addWidget(controlsWrap, 1, Qt::AlignVCenter);
        leftCol->addLayout(iconRow);
    }

    _descValueLbl = new QLabel(_infoCard);
    _descValueLbl->setWordWrap(true);
    _descValueLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    _descValueLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    _descEdit = new QLineEdit(_infoCard);
    _descEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Description"));
    _descEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Briefly describe your server"));
    _descEdit->setFixedHeight(32);
    _descEdit->setMaxLength(200);
    addRow(QCoreApplication::translate("MeetingUI", "Server Description"), _descValueLbl, _descEdit);

    auto *actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);
    _editInfoBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit Server Info"), _infoCard);
    _editInfoBtn->setAccessibleName(_editInfoBtn->text());
    _editInfoBtn->setCursor(Qt::PointingHandCursor);
    _editInfoBtn->setFixedHeight(34);
    Style::setControlRole(*_editInfoBtn, Style::ControlRole::Primary);
    connect(_editInfoBtn, &QPushButton::clicked, this, [this] { setProfileEditMode(true); });
    actionRow->addWidget(_editInfoBtn);

    _saveInfoBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Save Changes"), _infoCard);
    _saveInfoBtn->setAccessibleName(_saveInfoBtn->text());
    _saveInfoBtn->setCursor(Qt::PointingHandCursor);
    _saveInfoBtn->setFixedHeight(34);
    Style::setControlRole(*_saveInfoBtn, Style::ControlRole::Primary);
    _saveInfoBtn->hide();
    connect(_saveInfoBtn, &QPushButton::clicked, this, &GuildSettingsDialog::saveProfileInfo);
    actionRow->addWidget(_saveInfoBtn);

    _cancelInfoBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel"), _infoCard);
    _cancelInfoBtn->setAccessibleName(_cancelInfoBtn->text());
    _cancelInfoBtn->setCursor(Qt::PointingHandCursor);
    _cancelInfoBtn->setFixedHeight(34);
    Style::setControlRole(*_cancelInfoBtn, Style::ControlRole::Secondary);
    _cancelInfoBtn->hide();
    connect(_cancelInfoBtn, &QPushButton::clicked, this, [this] { setProfileEditMode(false); });
    actionRow->addWidget(_cancelInfoBtn);
    actionRow->addStretch(1);
    leftCol->addLayout(actionRow);

    _overviewStatusLbl = new QLabel(_infoCard);
    _overviewStatusLbl->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    _overviewStatusLbl->hide();
    leftCol->addWidget(_overviewStatusLbl);

    auto *swatchTitle = new QLabel(QCoreApplication::translate("MeetingUI", "Server Card Gradient Color"), _infoCard);
    swatchTitle->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    leftCol->addSpacing(6);
    leftCol->addWidget(swatchTitle);

    auto *swatchGrid = new QGridLayout();
    swatchGrid->setHorizontalSpacing(8);
    swatchGrid->setVerticalSpacing(8);
    _colorSwatches.clear();
    for (int i = 0; i < 16; ++i) {
        const QString hex = QString::fromLatin1(kGuildCardSwatches[i]);
        auto *sw = new QPushButton(_infoCard);
        sw->setFixedSize(24, 24);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setAccessibleName(QCoreApplication::translate("MeetingUI", "Card Color %1").arg(hex));
        sw->setProperty("swatchHex", hex);
        connect(sw, &QPushButton::clicked, this, [this, hex] { applyCardColor(hex); });
        swatchGrid->addWidget(sw, i / 8, i % 8);
        _colorSwatches.push_back(sw);
    }
    auto *swatchWrap = new QHBoxLayout();
    swatchWrap->addLayout(swatchGrid);
    swatchWrap->addStretch(1);
    leftCol->addLayout(swatchWrap);
    leftCol->addStretch(1);
    topCardLay->addLayout(leftCol, 1);

    // Right column: Fig.2 Live Preview Card
    auto *previewCard = new GuildOverviewPreviewCard(_infoCard);
    _previewCard = previewCard;
    topCardLay->addWidget(previewCard, 0, Qt::AlignTop);
    lay->addWidget(_infoCard);

    // Bottom Section: 服务器区域和ID
    auto *secRegion = new QLabel(QCoreApplication::translate("MeetingUI", "Server Region & ID"), page);
    secRegion->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    lay->addWidget(secRegion);

    _regionCard = new QFrame(page);
    _regionCard->setObjectName(QStringLiteral("channelGuildRegionCard"));
    auto *regLay = new QVBoxLayout(_regionCard);
    regLay->setContentsMargins(16, 14, 16, 14);
    regLay->setSpacing(12);

    auto *regRow = new QHBoxLayout();
    auto *regLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Region"), _regionCard);
    regLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    _regionCombo = createAccessibleComboBox(_regionCard);
    _regionCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Region"));
    _regionCombo->setMinimumWidth(200);
    _regionCombo->setMinimumHeight(34);
    struct RegionOption {
        QString wireTag;
        QString label;
    };
    const RegionOption regions[] = {
        {QStringLiteral("自建节点"), QCoreApplication::translate("MeetingUI", "Self-Hosted Node")},
        {QStringLiteral("华南(深圳)"), QCoreApplication::translate("MeetingUI", "South China (Shenzhen)")},
        {QStringLiteral("华东(上海)"), QCoreApplication::translate("MeetingUI", "East China (Shanghai)")},
        {QStringLiteral("华北(北京)"), QCoreApplication::translate("MeetingUI", "North China (Beijing)")},
        {QStringLiteral("西南(成都)"), QCoreApplication::translate("MeetingUI", "Southwest China (Chengdu)")},
        {QStringLiteral("中国香港"), QCoreApplication::translate("MeetingUI", "Hong Kong, China")},
        {QStringLiteral("新加坡"), QCoreApplication::translate("MeetingUI", "Singapore")},
    };
    for (const auto &r : regions) {
        _regionCombo->addItem(r.label, r.wireTag);
    }
    connect(_regionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_syncingControls || idx < 0 || !_regionCombo) return;
        applyRegionTag(_regionCombo->itemData(idx).toString());
    });
    regRow->addWidget(regLbl, 1);
    regRow->addWidget(_regionCombo, 0);
    regLay->addLayout(regRow);

    auto *idRow = new QHBoxLayout();
    auto *idCol = new QVBoxLayout();
    idCol->setSpacing(2);
    auto *idTitle = new QLabel(QCoreApplication::translate("MeetingUI", "Server ID"), _regionCard);
    idTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    _guildIdValueLbl = new QLabel(_guildId, _regionCard);
    _guildIdValueLbl->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    _guildIdValueLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    idCol->addWidget(idTitle);
    idCol->addWidget(_guildIdValueLbl);

    _copyGuildIdBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy ID"), _regionCard);
    _copyGuildIdBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Copy Server ID"));
    _copyGuildIdBtn->setCursor(Qt::PointingHandCursor);
    _copyGuildIdBtn->setFixedHeight(32);
    Style::setControlRole(*_copyGuildIdBtn, Style::ControlRole::Secondary);
    connect(_copyGuildIdBtn, &QPushButton::clicked, this, [this] {
        if (auto *cb = QGuiApplication::clipboard()) cb->setText(_guildId);
        if (_copyGuildIdBtn) _copyGuildIdBtn->setText(QCoreApplication::translate("MeetingUI", "Copied"));
    });
    idRow->addLayout(idCol, 1);
    idRow->addWidget(_copyGuildIdBtn, 0, Qt::AlignVCenter);
    regLay->addLayout(idRow);

    _inviteOnlyDivider = new QFrame(_regionCard);
    _inviteOnlyDivider->setFrameShape(QFrame::HLine);
    _inviteOnlyDivider->setFixedHeight(1);
    regLay->addWidget(_inviteOnlyDivider);

    auto *inviteRow = new QHBoxLayout();
    inviteRow->setSpacing(16);
    auto *inviteCol = new QVBoxLayout();
    inviteCol->setSpacing(3);
    auto *inviteTitle = new QLabel(
        QCoreApplication::translate("MeetingUI", "Invite-Only Joining"),
        _regionCard);
    inviteTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    _inviteOnlyDescLbl = new QLabel(
        QCoreApplication::translate(
            "MeetingUI",
            "When enabled, new members must join using an invite code. When disabled, anyone can join directly with the 8-digit server ID."),
        _regionCard);
    _inviteOnlyDescLbl->setWordWrap(true);
    _inviteOnlyDescLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    inviteCol->addWidget(inviteTitle);
    inviteCol->addWidget(_inviteOnlyDescLbl);

    _inviteOnlySwitch = new ChannelToggleSwitch(_regionCard);
    _inviteOnlySwitch->setAccessibleName(inviteTitle->text());
    _inviteOnlySwitch->setAccessibleDescription(_inviteOnlyDescLbl->text());
    connect(_inviteOnlySwitch, &QAbstractButton::toggled, this, [this](bool checked) {
        if (_syncingControls || !_inviteOnlySwitch) return;
        applyInviteOnly(checked);
    });
    inviteRow->addLayout(inviteCol, 1);
    inviteRow->addWidget(_inviteOnlySwitch, 0, Qt::AlignVCenter);
    regLay->addLayout(inviteRow);

    lay->addWidget(_regionCard);
    lay->addStretch(1);

    scroll->setWidget(page);
    syncOverviewFromCatalog();
    return scroll;
}

QWidget *GuildSettingsDialog::buildRolesPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(10);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Roles & Permissions"), page);
    title->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    lay->addWidget(title);

    _rolesSubtitleLbl = new QLabel(page);
    _rolesSubtitleLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    lay->addWidget(_rolesSubtitleLbl);

    _rolesSplitCard = new QFrame(page);
    _rolesSplitCard->setObjectName(QStringLiteral("channelGuildRolesSplitCard"));
    auto *splitLay = new QHBoxLayout(_rolesSplitCard);
    splitLay->setContentsMargins(0, 0, 0, 0);
    splitLay->setSpacing(0);

    // Left Role List Column (192px)
    auto *leftPane = new QWidget(_rolesSplitCard);
    leftPane->setFixedWidth(192);
    auto *leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(10, 12, 10, 12);
    leftLay->setSpacing(8);

    auto *leftHead = new QHBoxLayout();
    leftHead->setContentsMargins(4, 0, 2, 0);
    auto *leftHeadLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Roles"), leftPane);
    leftHeadLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    leftHead->addWidget(leftHeadLbl, 1);

    _addRoleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Add Role +"), leftPane);
    _addRoleBtn->setObjectName(QStringLiteral("channelGuildAddRoleBtn"));
    _addRoleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Add New Role"));
    _addRoleBtn->setCursor(Qt::PointingHandCursor);
    _addRoleBtn->setFlat(true);
    _addRoleBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _addRoleBtn->setVisible(_canManageRoles);
    connect(_addRoleBtn, &QPushButton::clicked, this, &GuildSettingsDialog::beginCreateNewRole);
    leftHead->addWidget(_addRoleBtn, 0);
    leftLay->addLayout(leftHead);

    _rolesView = new QListView(leftPane);
    _rolesView->setObjectName(QStringLiteral("channelGuildRolesListView"));
    _rolesView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Roles List"));
    _rolesView->setFrameShape(QFrame::NoFrame);
    _rolesView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _rolesView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _rolesView->setSelectionMode(QAbstractItemView::SingleSelection);
    _rolesView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _rolesView->setMouseTracking(true);
    _rolesView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_rolesView, Style::SurfaceRole::ContentTransparent);
    _rolesView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_rolesView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *roleListModel = new GuildRoleEditorListModel(_rolesView);
    auto *roleListDel = new GuildRoleEditorListDelegate(roleListModel, _rolesView);
    _rolesView->setModel(roleListModel);
    _rolesView->setItemDelegate(roleListDel);
    auto onRoleRowPicked = [this, roleListModel](const QModelIndex &idx) {
        if (_syncingRoleEditor || !idx.isValid()) return;
        if (const auto *r = roleListModel->roleAt(idx.row())) {
            if (_editingNewRole || _selectedRoleId != r->roleId) selectRoleInEditor(r->roleId);
        }
    };
    connect(_rolesView, &QListView::clicked, this, onRoleRowPicked);
    connect(_rolesView, &QListView::activated, this, onRoleRowPicked);
    connect(_rolesView->selectionModel(), &QItemSelectionModel::currentChanged, this, onRoleRowPicked);
    connect(_rolesView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [onRoleRowPicked](const QItemSelection &selected) {
                if (!selected.isEmpty()) onRoleRowPicked(selected.first().topLeft());
            });
    leftLay->addWidget(_rolesView, 1);

    _rolesPriorityHintLbl = new QLabel(
        QCoreApplication::translate("MeetingUI",
            "Roles higher in the list take priority. A member's name uses the color of their highest role."),
        leftPane);
    _rolesPriorityHintLbl->setWordWrap(true);
    _rolesPriorityHintLbl->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    leftLay->addWidget(_rolesPriorityHintLbl);
    splitLay->addWidget(leftPane, 0);

    auto *vSep = new QFrame(_rolesSplitCard);
    vSep->setFrameShape(QFrame::VLine);
    vSep->setFixedWidth(1);
    splitLay->addWidget(vSep, 0);

    // Right Role Display Settings + 100% MVD Permission Switches Column
    auto *rightPane = new QWidget(_rolesSplitCard);
    auto *rightLay = new QVBoxLayout(rightPane);
    rightLay->setContentsMargins(16, 12, 14, 12);
    rightLay->setSpacing(8);

    auto *dispHeading = new QLabel(QCoreApplication::translate("MeetingUI", "Display Settings"), rightPane);
    dispHeading->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    rightLay->addWidget(dispHeading);

    auto *nameRow = new QHBoxLayout();
    nameRow->setSpacing(10);
    auto *rNameLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Role Name"), rightPane);
    rNameLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    rNameLbl->setFixedWidth(68);
    _roleNameEdit = new QLineEdit(rightPane);
    _roleNameEdit->setObjectName(QStringLiteral("channelGuildRoleNameEdit"));
    _roleNameEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Role Name"));
    _roleNameEdit->setMaxLength(48);
    _roleNameEdit->setFixedHeight(32);
    nameRow->addWidget(rNameLbl, 0, Qt::AlignVCenter);
    nameRow->addWidget(_roleNameEdit, 1, Qt::AlignVCenter);
    rightLay->addLayout(nameRow);

    auto *descRow = new QHBoxLayout();
    descRow->setSpacing(10);
    auto *rDescLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Role Description"), rightPane);
    rDescLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    rDescLbl->setFixedWidth(68);
    _roleDescEdit = new QLineEdit(rightPane);
    _roleDescEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Role Description"));
    _roleDescEdit->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Shown on member profile cards when hovering over the role"));
    _roleDescEdit->setMaxLength(200);
    _roleDescEdit->setFixedHeight(32);
    connect(_roleNameEdit, &QLineEdit::textChanged, this, &GuildSettingsDialog::roleEdited);
    connect(_roleDescEdit, &QLineEdit::textChanged, this, &GuildSettingsDialog::roleEdited);
    descRow->addWidget(rDescLbl, 0, Qt::AlignVCenter);
    descRow->addWidget(_roleDescEdit, 1, Qt::AlignVCenter);
    rightLay->addLayout(descRow);

    auto *colorRow = new QHBoxLayout();
    colorRow->setSpacing(10);
    auto *rColLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Role Color"), rightPane);
    rColLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    rColLbl->setFixedWidth(68);
    colorRow->addWidget(rColLbl, 0, Qt::AlignTop);

    _roleColorPreviewLbl = new QLabel(rightPane);
    _roleColorPreviewLbl->setFixedSize(36, 36);
    _roleColorPreviewLbl->setAlignment(Qt::AlignCenter);
    colorRow->addWidget(_roleColorPreviewLbl, 0, Qt::AlignVCenter);

    auto *roleSwatchGrid = new QGridLayout();
    roleSwatchGrid->setHorizontalSpacing(6);
    roleSwatchGrid->setVerticalSpacing(6);
    _roleColorSwatches.clear();
    for (int i = 0; i < 16; ++i) {
        const QString hex = QString::fromLatin1(kGuildRoleColorSwatches[i]);
        auto *sw = new QPushButton(rightPane);
        sw->setFixedSize(18, 18);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setAccessibleName(QCoreApplication::translate("MeetingUI", "Role Color %1").arg(hex));
        sw->setProperty("roleSwatchHex", hex);
        connect(sw, &QPushButton::clicked, this, [this, hex] { applyRoleColorSwatch(hex); });
        roleSwatchGrid->addWidget(sw, i / 8, i % 8);
        _roleColorSwatches.push_back(sw);
    }
    colorRow->addLayout(roleSwatchGrid, 0);
    colorRow->addStretch(1);
    rightLay->addLayout(colorRow);

    // 100% MVD Virtualized Role Permissions Switch List
    _rolePermsView = new QListView(rightPane);
    _rolePermsView->setObjectName(QStringLiteral("channelGuildRolePermsListView"));
    _rolePermsView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Role Permissions Switch List"));
    _rolePermsView->setFrameShape(QFrame::NoFrame);
    _rolePermsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _rolePermsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _rolePermsView->setSelectionMode(QAbstractItemView::SingleSelection);
    _rolePermsView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _rolePermsView->setMouseTracking(true);
    _rolePermsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_rolePermsView, Style::SurfaceRole::ContentTransparent);
    _rolePermsView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_rolePermsView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *permModel = new GuildRolePermSwitchModel(_rolePermsView);
    auto *permDel = new GuildRolePermSwitchDelegate(permModel, _rolePermsView, _rolePermsView);
    permDel->onAnySwitchToggled = [this] { roleEdited(); };
    _rolePermsView->setModel(permModel);
    _rolePermsView->setItemDelegate(permDel);
    connect(_rolePermsView, &QListView::activated, this, [this, permModel](const QModelIndex &idx) {
        if (idx.isValid() && permModel->toggleRow(idx.row())) roleEdited();
    });
    rightLay->addWidget(_rolePermsView, 1);

    // Bottom Save / Delete Role bar
    auto *footRow = new QHBoxLayout();
    footRow->setSpacing(10);
    _deleteRoleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Delete Role"), rightPane);
    _deleteRoleBtn->setObjectName(QStringLiteral("channelGuildDeleteRoleBtn"));
    _deleteRoleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Delete Role"));
    _deleteRoleBtn->setCursor(Qt::PointingHandCursor);
    _deleteRoleBtn->setFixedHeight(32);
    Style::setControlRole(*_deleteRoleBtn, Style::ControlRole::Danger);
    connect(_deleteRoleBtn, &QPushButton::clicked, this, &GuildSettingsDialog::deleteActiveRole);
    footRow->addWidget(_deleteRoleBtn, 0);

    _roleStatusLbl = new QLabel(rightPane);
    _roleStatusLbl->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _roleStatusLbl->hide();
    footRow->addWidget(_roleStatusLbl, 1);

    _saveRoleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Save Changes"), rightPane);
    _saveRoleBtn->setObjectName(QStringLiteral("channelGuildSaveRoleBtn"));
    _saveRoleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Save Role Changes"));
    _saveRoleBtn->setCursor(Qt::PointingHandCursor);
    _saveRoleBtn->setFixedHeight(32);
    Style::setControlRole(*_saveRoleBtn, Style::ControlRole::Primary);
    _saveRoleBtn->setVisible(_canManageRoles);
    connect(_saveRoleBtn, &QPushButton::clicked, this, &GuildSettingsDialog::saveActiveRole);
    footRow->addWidget(_saveRoleBtn, 0);
    rightLay->addLayout(footRow);

    splitLay->addWidget(rightPane, 1);
    lay->addWidget(_rolesSplitCard, 1);

    syncRolesFromCatalog();
    return page;
}

QWidget *GuildSettingsDialog::buildChannelsPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(10);

    auto *headRow = new QHBoxLayout();
    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Channels"), page);
    title->setFont(ChannelUi::pixelFont(18, QFont::Bold));
    headRow->addWidget(title, 1);

    auto *addCatBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "+ Create Category"), page);
    addCatBtn->setAccessibleName(addCatBtn->text());
    addCatBtn->setCursor(Qt::PointingHandCursor);
    addCatBtn->setFixedHeight(32);
    Style::setControlRole(*addCatBtn, Style::ControlRole::Secondary);
    connect(addCatBtn, &QPushButton::clicked, this, [this] {
        const QPointer<GuildSettingsDialog> self(this);
        ChannelUi::ScopedHeapDialog<CreateOrEditChannelDialog> dlg(
            _guildCatalog, _guildId, QStringLiteral("category"), QString(), nullptr, this);
        if (dlg.exec() == QDialog::Accepted && self) {
            syncChannelsModel();
        }
    });
    headRow->addWidget(addCatBtn);

    auto *addChBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "+ Create Channel"), page);
    addChBtn->setAccessibleName(addChBtn->text());
    addChBtn->setCursor(Qt::PointingHandCursor);
    addChBtn->setFixedHeight(32);
    Style::setControlRole(*addChBtn, Style::ControlRole::Primary);
    connect(addChBtn, &QPushButton::clicked, this, [this] {
        const QPointer<GuildSettingsDialog> self(this);
        ChannelUi::ScopedHeapDialog<CreateOrEditChannelDialog> dlg(
            _guildCatalog, _guildId, QStringLiteral("text"), QString(), nullptr, this);
        if (dlg.exec() == QDialog::Accepted && self) {
            syncChannelsModel();
        }
    });
    headRow->addWidget(addChBtn);
    lay->addLayout(headRow);

    _channelsView = new QListView(page);
    _channelsView->setObjectName(QStringLiteral("channelGuildSettingsChannelsListView"));
    _channelsView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Management List"));
    _channelsView->setFrameShape(QFrame::NoFrame);
    _channelsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _channelsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _channelsView->setSelectionMode(QAbstractItemView::NoSelection);
    _channelsView->setMouseTracking(true);
    _channelsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_channelsView, Style::SurfaceRole::ContentTransparent);
    _channelsView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_channelsView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *chModel = new GuildChannelsManageModel(_channelsView);
    auto *chDel = new GuildChannelsManageDelegate(_channelsView);
    chDel->onEditClicked = [this](const QString &chId) {
        if (!_guildCatalog) return;
        const auto chOpt = _guildCatalog->findChannel(_guildId, chId);
        if (!chOpt) return;
        const QPointer<GuildSettingsDialog> self(this);
        ChannelUi::ScopedHeapDialog<ChannelSettingsDialog> dlg(
            _guildCatalog, _guildId, chId, static_cast<int>(ChannelSettingsTab::Overview), this);
        if (dlg.exec() == QDialog::Accepted && self) {
            syncChannelsModel();
        }
    };
    chDel->onDeleteClicked = [this](const QString &chId, const QString &chName) {
        if (!_guildCatalog) return;
        const QPointer<GuildSettingsDialog> self(this);
        const bool ok = ChannelUi::showThemedConfirmBox(
            this,
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Delete Channel"),
            QCoreApplication::translate("MeetingUI", "Are you sure you want to permanently delete \"%1\"? This action cannot be undone.").arg(chName),
            QCoreApplication::translate("MeetingUI", "Confirm Delete"),
            QCoreApplication::translate("MeetingUI", "Cancel"),
            QMessageBox::DestructiveRole);
        if (ok && self && _guildCatalog) {
            _guildCatalog->deleteChannel(_guildId, chId);
        }
    };
    _channelsView->setModel(chModel);
    _channelsView->setItemDelegate(chDel);
    lay->addWidget(_channelsView, 1);

    syncChannelsModel();
    return page;
}

QWidget *GuildSettingsDialog::buildMembersPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(10);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Members"), page);
    title->setFont(ChannelUi::pixelFont(18, QFont::Bold));
    lay->addWidget(title);

    _memberSearchEdit = new QLineEdit(page);
    _memberSearchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search Server Members"));
    _memberSearchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search members by name or user ID..."));
    _memberSearchEdit->setClearButtonEnabled(true);
    _memberSearchEdit->setFixedHeight(34);
    lay->addWidget(_memberSearchEdit);

    _membersView = new QListView(page);
    _membersView->setObjectName(QStringLiteral("channelGuildSettingsMembersListView"));
    _membersView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Member Management List"));
    _membersView->setFrameShape(QFrame::NoFrame);
    _membersView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _membersView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _membersView->setSelectionMode(QAbstractItemView::SingleSelection);
    _membersView->setMouseTracking(true);
    _membersView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_membersView, Style::SurfaceRole::ContentTransparent);
    _membersView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_membersView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *mModel = new GuildMembersManageModel(_membersView);
    auto *mDel = new GuildMembersManageDelegate(mModel, _membersView);
    mDel->onBanClicked = [this](const auto &member) { confirmMemberRemoval(member, true); };
    mDel->onKickClicked = [this](const auto &member) { confirmMemberRemoval(member, false); };
    mDel->onRolesClicked = [this](const auto &member, const QPoint &position) {
        openMemberMenu(member, position, true);
    };
    _membersView->setAccessibleDescription(
        QCoreApplication::translate("MeetingUI", "Press Enter or Shift+F10 for member actions."));
    _membersView->installEventFilter(this);
    connect(_membersView, &QListView::activated, this, [this, mModel](const QModelIndex &index) {
        if (const auto *member = mModel->memberAt(index.row())) {
            const auto position = _membersView->viewport()->mapToGlobal(_membersView->visualRect(index).center());
            openMemberMenu(*member, position, false);
        }
    });
    _membersView->setModel(mModel);
    _membersView->setItemDelegate(mDel);
    connect(_memberSearchEdit, &QLineEdit::textChanged, this, [this, mModel](const QString &q) {
        QString prevUserId;
        if (_membersView && _membersView->currentIndex().isValid()) {
            if (const auto *cur = mModel->memberAt(_membersView->currentIndex().row())) {
                prevUserId = cur->userId;
            }
        }
        mModel->applyFilter(q);
        if (_membersView && !prevUserId.isEmpty()) {
            const int row = mModel->rowForUserId(prevUserId);
            if (row >= 0) {
                _membersView->setCurrentIndex(mModel->index(row, 0));
            }
        }
    });
    lay->addWidget(_membersView, 1);

    syncMembersModel();
    return page;
}

bool GuildSettingsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _membersView && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool activate = key->modifiers() == Qt::NoModifier &&
            (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
             key->key() == Qt::Key_Space || key->key() == Qt::Key_Menu);
        if (activate || (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier)) {
            if (!key->isAutoRepeat() && _membersView->currentIndex().isValid())
                _membersView->activated(_membersView->currentIndex());
            return true;
        }
    }
    return AppDialog::eventFilter(watched, event);
}

bool GuildSettingsDialog::canManage(qint64 permission) const {
    auto &session = OpenMeeting::SessionManager::instance();
    return _guildCatalog && !_actorId.isEmpty() && session.isLoggedIn() && !session.isSessionInvalidating() &&
        session.authGeneration() == _authGeneration && session.userId() == _actorId &&
        _guildCatalog->hasPermission(_guildId, permission);
}

std::optional<OpenMeeting::GuildMember> GuildSettingsDialog::currentMember(
        const OpenMeeting::GuildMember &target, bool roles) const {
    if (target.userId.isEmpty() || (!roles && target.userId == _actorId) ||
        !canManage(roles ? OpenMeeting::GuildPerm::ManageRoles : OpenMeeting::GuildPerm::Admin))
        return std::nullopt;
    const auto guild = _guildCatalog->findGuild(_guildId);
    if (!guild || guild->ownerUserId == target.userId) return std::nullopt;
    for (const auto &member : _guildCatalog->membersForGuild(_guildId)) {
        if (member.userId == target.userId && member.joinedAtMs == target.joinedAtMs && !member.isOwner)
            return member;
    }
    return std::nullopt;
}

void GuildSettingsDialog::openMemberMenu(OpenMeeting::GuildMember member, const QPoint &position, bool rolesOnly) {
    const auto roleTarget = currentMember(member, true);
    const bool canRemove = !rolesOnly && currentMember(member, false).has_value();
    if (!roleTarget && !canRemove) return;
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    const auto guild = _guildCatalog->findGuild(_guildId);
    if (!guild) return;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("channelGuildMemberActions"));
    menu->setAccessibleName(QCoreApplication::translate("MeetingUI", "Member actions for %1").arg(member.displayName()));
    AppTheme::styleMenu(*menu, tone);
    if (roleTarget) {
        auto *roles = rolesOnly ? menu : menu->addMenu(QCoreApplication::translate("MeetingUI", "Roles"));
        if (!rolesOnly) AppTheme::styleMenu(*roles, tone);
        for (const auto &role : guild->roles) {
            if (role.key == QStringLiteral("member") || role.roleId.isEmpty()) continue;
            auto *action = roles->addAction(role.name);
            action->setCheckable(true);
            action->setChecked(roleTarget->roleIds.contains(role.roleId));
            connect(action, &QAction::triggered, this, [this, member, role](bool checked) {
                auto current = currentMember(member, true);
                if (!current || current->roleIds.contains(role.roleId) == checked) return;
                const auto guild = _guildCatalog->findGuild(_guildId);
                if (!guild || std::find(guild->roles.begin(), guild->roles.end(), role) == guild->roles.end()) return;
                // Merge this toggle with the latest role set. Other edits may
                // have arrived while the menu was open.
                if (checked) current->roleIds.push_back(role.roleId);
                else current->roleIds.removeAll(role.roleId);
                OpenMeeting::UpdateGuildMemberRolesRequest req;
                req.guildId = _guildId;
                req.targetUserId = member.userId;
                req.roleIds = current->roleIds;
                _guildCatalog->updateMemberRoles(req);
            });
        }
        if (roles->isEmpty()) roles->menuAction()->setEnabled(false);
    }
    if (canRemove) {
        connect(menu->addAction(QCoreApplication::translate("MeetingUI", "Kick")), &QAction::triggered,
                this, [this, member] { confirmMemberRemoval(member, false); });
        connect(menu->addAction(QCoreApplication::translate("MeetingUI", "Blacklist")), &QAction::triggered,
                this, [this, member] { confirmMemberRemoval(member, true); });
    }
    if (menu->isEmpty()) { menu->deleteLater(); return; }
    menu->popup(position);
}

QWidget *GuildSettingsDialog::buildInvitesPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Invites"), page);
    title->setFont(ChannelUi::pixelFont(18, QFont::Bold));
    lay->addWidget(title);

    auto *desc = new QLabel(
        QCoreApplication::translate("MeetingUI", "Share the invite code below or the 8-digit server ID so friends can join this server directly."),
        page);
    desc->setWordWrap(true);
    desc->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    lay->addWidget(desc);

    auto *codeRow = new QHBoxLayout();
    codeRow->setSpacing(8);
    _inviteCodeEdit = new QLineEdit(page);
    _inviteCodeEdit->setReadOnly(true);
    _inviteCodeEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Invite Code"));
    _inviteCodeEdit->setFixedHeight(36);
    codeRow->addWidget(_inviteCodeEdit, 1);

    _copyInviteBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Copy Invite Code"), page);
    _copyInviteBtn->setAccessibleName(_copyInviteBtn->text());
    _copyInviteBtn->setCursor(Qt::PointingHandCursor);
    _copyInviteBtn->setFixedHeight(36);
    Style::setControlRole(*_copyInviteBtn, Style::ControlRole::Primary);
    connect(_copyInviteBtn, &QPushButton::clicked, this, [this] {
        if (_inviteCodeEdit && QGuiApplication::clipboard()) {
            QGuiApplication::clipboard()->setText(_inviteCodeEdit->text());
        }
        if (_copyInviteBtn) _copyInviteBtn->setText(QCoreApplication::translate("MeetingUI", "Copied"));
    });
    codeRow->addWidget(_copyInviteBtn);

    _regenInviteBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Generate New Invite Code"), page);
    _regenInviteBtn->setAccessibleName(_regenInviteBtn->text());
    _regenInviteBtn->setCursor(Qt::PointingHandCursor);
    _regenInviteBtn->setFixedHeight(36);
    Style::setControlRole(*_regenInviteBtn, Style::ControlRole::Secondary);
    connect(_regenInviteBtn, &QPushButton::clicked, this, [this] {
        if (!_guildCatalog) return;
        _regenInviteBtn->setEnabled(false);
        OpenMeeting::CreateGuildInviteRequest req;
        req.guildId = _guildId;
        QPointer<GuildSettingsDialog> self(this);
        _guildCatalog->createInvite(req, [self](bool ok, const OpenMeeting::GuildInviteResponse &resp, const OpenMeeting::HttpError &) {
            if (!self) return;
            self->_regenInviteBtn->setEnabled(true);
            if (ok && !resp.inviteCode.isEmpty() && self->_inviteCodeEdit) {
                self->_inviteCodeEdit->setText(resp.inviteCode);
                if (self->_copyInviteBtn) {
                    self->_copyInviteBtn->setText(QCoreApplication::translate("MeetingUI", "Copy Invite Code"));
                }
            }
        });
    });
    codeRow->addWidget(_regenInviteBtn);
    lay->addLayout(codeRow);
    lay->addStretch(1);

    syncInviteFromCatalog();
    return page;
}

QWidget *GuildSettingsDialog::buildBansPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Blacklist"), page);
    title->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    lay->addWidget(title);

    auto *toolRow = new QHBoxLayout();
    toolRow->setSpacing(12);

    _bansAddBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Add User"), page);
    _bansAddBtn->setObjectName(QStringLiteral("channelGuildBansAddUserBtn"));
    _bansAddBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Add User to Blacklist"));
    _bansAddBtn->setFixedHeight(34);
    _bansAddBtn->setCursor(Qt::PointingHandCursor);
    _bansAddBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    Style::setControlRole(*_bansAddBtn, Style::ControlRole::Primary);
    connect(_bansAddBtn, &QPushButton::clicked, this, &GuildSettingsDialog::openAddBanDialog);
    toolRow->addWidget(_bansAddBtn, 0);
    toolRow->addStretch(1);

    _bansSearchFrame = new QFrame(page);
    _bansSearchFrame->setObjectName(QStringLiteral("channelGuildBansSearchFrame"));
    _bansSearchFrame->setFixedSize(268, 34);
    auto *bsLay = new QHBoxLayout(_bansSearchFrame);
    bsLay->setContentsMargins(10, 0, 10, 0);
    bsLay->setSpacing(6);

    _bansSearchEdit = new QLineEdit(_bansSearchFrame);
    _bansSearchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search Blacklisted Users"));
    _bansSearchEdit->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Search by username, account or user ID"));
    _bansSearchEdit->setFrame(false);
    _bansSearchEdit->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    bsLay->addWidget(_bansSearchEdit, 1);

    _bansSearchIconLbl = new QLabel(_bansSearchFrame);
    _bansSearchIconLbl->setFixedSize(16, 16);
    _bansSearchIconLbl->setAlignment(Qt::AlignCenter);
    bsLay->addWidget(_bansSearchIconLbl, 0, Qt::AlignVCenter);
    toolRow->addWidget(_bansSearchFrame, 0);
    lay->addLayout(toolRow);

    _bansStatusLbl = new QLabel(page);
    _bansStatusLbl->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _bansStatusLbl->hide();
    lay->addWidget(_bansStatusLbl);

    _bansContentStack = new QStackedWidget(page);
    _bansEmptyWidget = new GuildBansEmptyStateWidget(_bansContentStack);
    _bansContentStack->addWidget(_bansEmptyWidget);

    _bansView = new QListView(_bansContentStack);
    _bansView->setObjectName(QStringLiteral("channelGuildSettingsBansListView"));
    _bansView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Blacklist"));
    _bansView->setFrameShape(QFrame::NoFrame);
    _bansView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _bansView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _bansView->setSelectionMode(QAbstractItemView::NoSelection);
    _bansView->setMouseTracking(true);
    _bansView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_bansView, Style::SurfaceRole::ContentTransparent);
    _bansView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_bansView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *bansModel = new GuildBansListModel(_bansView);
    auto *bansDel = new GuildBansListDelegate(bansModel, _bansView);
    bansDel->onUnbanClicked = [this](const OpenMeeting::GuildBan &ban) {
        confirmUnbanUser(ban);
    };
    _bansView->setModel(bansModel);
    _bansView->setItemDelegate(bansDel);
    InitialsAvatarPainter::registerAvatarChangedCallback(_bansView, [this] {
        if (_bansView && _bansView->viewport()) _bansView->viewport()->update();
    });
    _bansContentStack->addWidget(_bansView);

    connect(_bansSearchEdit, &QLineEdit::textChanged, this, [this, bansModel](const QString &q) {
        QString prevUserId;
        if (_bansView && _bansView->currentIndex().isValid()) {
            if (const auto *cur = bansModel->banAt(_bansView->currentIndex().row())) {
                prevUserId = cur->userId;
            }
        }
        bansModel->applyFilter(q);
        if (_bansView && !prevUserId.isEmpty()) {
            const int row = bansModel->rowForUserId(prevUserId);
            if (row >= 0) {
                _bansView->setCurrentIndex(bansModel->index(row, 0));
            }
        }
        syncBansViewState();
    });

    lay->addWidget(_bansContentStack, 1);
    syncBansViewState();
    return page;
}

QWidget *GuildSettingsDialog::buildNotificationsPage() {
    const auto guildOpt = _guildCatalog ? _guildCatalog->findGuild(_guildId) : std::nullopt;
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(14);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Notification Settings"), page);
    title->setFont(ChannelUi::pixelFont(18, QFont::Bold));
    lay->addWidget(title);

    auto *dndRow = new QHBoxLayout();
    auto *dndLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Do Not Disturb"), page);
    dndLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    _dndDurationCombo = createAccessibleComboBox(page);
    _dndDurationCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Do Not Disturb Duration"));
    _dndDurationCombo->setMinimumWidth(180);
    _dndDurationCombo->setMinimumHeight(34);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "Turn Off Do Not Disturb"), cohavora::guild::kDndDurationOffMinutes);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "For 15 minutes"), cohavora::guild::kDndDuration15Minutes);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "For 1 hour"), cohavora::guild::kDndDuration1HourMinutes);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "For 8 hours"), cohavora::guild::kDndDuration8HoursMinutes);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "For 24 hours"), cohavora::guild::kDndDuration24HoursMinutes);
    _dndDurationCombo->addItem(QCoreApplication::translate("MeetingUI", "Until I turn it off"), cohavora::guild::kDndDurationUntilTurnedOff);
    const bool currentlyMuted = _guildCatalog && _guildCatalog->isGuildMutedAt(_guildId);
    _dndDurationCombo->setCurrentIndex(currentlyMuted ? 5 : 0);
    connect(_dndDurationCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_syncingControls || !_guildCatalog || idx < 0) return;
        _guildCatalog->setGuildDndDuration(_guildId, _dndDurationCombo->itemData(idx).toInt());
    });
    dndRow->addWidget(dndLbl, 1);
    dndRow->addWidget(_dndDurationCombo, 0);
    lay->addLayout(dndRow);

    _suppressEveryoneCheck = new QCheckBox(
        QCoreApplication::translate("MeetingUI", "Suppress @everyone and broadcast alerts"),
        page);
    _suppressEveryoneCheck->setAccessibleName(_suppressEveryoneCheck->text());
    _suppressEveryoneCheck->setChecked(guildOpt && guildOpt->suppressEveryone);
    connect(_suppressEveryoneCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!_guildCatalog) return;
        OpenMeeting::SetGuildPrefRequest req;
        req.guildId = _guildId;
        req.suppressEveryone = checked;
        _guildCatalog->setGuildPreference(req);
    });
    lay->addWidget(_suppressEveryoneCheck);

    _hideMutedCheck = new QCheckBox(
        QCoreApplication::translate("MeetingUI", "Hide muted channels in channel list"),
        page);
    _hideMutedCheck->setAccessibleName(_hideMutedCheck->text());
    _hideMutedCheck->setChecked(_isHideMutedChannels ? _isHideMutedChannels(_guildId) : false);
    connect(_hideMutedCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (_setHideMutedChannels) _setHideMutedChannels(_guildId, checked);
    });
    lay->addWidget(_hideMutedCheck);

    lay->addStretch(1);
    return page;
}

QWidget *GuildSettingsDialog::buildPrivacyPage() {
    const auto guildOpt = _guildCatalog ? _guildCatalog->findGuild(_guildId) : std::nullopt;
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(14);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Privacy Settings"), page);
    title->setFont(ChannelUi::pixelFont(18, QFont::Bold));
    lay->addWidget(title);

    _allowDmCheck = new QCheckBox(
        QCoreApplication::translate("MeetingUI", "Allow direct messages from server members"),
        page);
    _allowDmCheck->setAccessibleName(_allowDmCheck->text());
    _allowDmCheck->setChecked(!guildOpt || guildOpt->allowDirectMessages);
    connect(_allowDmCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!_guildCatalog) return;
        OpenMeeting::SetGuildPrefRequest req;
        req.guildId = _guildId;
        req.allowDirectMessages = checked;
        _guildCatalog->setGuildPreference(req);
    });
    lay->addWidget(_allowDmCheck);

    auto *nickLbl = new QLabel(QCoreApplication::translate("MeetingUI", "My Server Nickname"), page);
    nickLbl->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    lay->addWidget(nickLbl);

    auto *nickRow = new QHBoxLayout();
    nickRow->setSpacing(8);
    _myNicknameEdit = new QLineEdit(page);
    _myNicknameEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "My Server Nickname"));
    _myNicknameEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Leave blank to use your default nickname"));
    _myNicknameEdit->setMaxLength(32);
    _myNicknameEdit->setFixedHeight(34);
    if (guildOpt && !guildOpt->myNickname.trimmed().isEmpty()) {
        _myNicknameEdit->setText(guildOpt->myNickname.trimmed());
    }
    nickRow->addWidget(_myNicknameEdit, 1);

    _saveMyNicknameBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Save Nickname"), page);
    _saveMyNicknameBtn->setAccessibleName(_saveMyNicknameBtn->text());
    _saveMyNicknameBtn->setCursor(Qt::PointingHandCursor);
    _saveMyNicknameBtn->setFixedHeight(34);
    Style::setControlRole(*_saveMyNicknameBtn, Style::ControlRole::Secondary);
    connect(_saveMyNicknameBtn, &QPushButton::clicked, this, [this] {
        if (!_guildCatalog || !_myNicknameEdit) return;
        _saveMyNicknameBtn->setEnabled(false);
        OpenMeeting::SetGuildPrefRequest req;
        req.guildId = _guildId;
        req.nickname = _myNicknameEdit->text().trimmed();
        QPointer<GuildSettingsDialog> self(this);
        _guildCatalog->setGuildPreference(req, [self](bool ok, bool, const OpenMeeting::HttpError &) {
            if (!self) return;
            self->_saveMyNicknameBtn->setEnabled(true);
            if (ok && self->_saveMyNicknameBtn) {
                self->_saveMyNicknameBtn->setText(QCoreApplication::translate("MeetingUI", "Saved"));
            }
        });
    });
    nickRow->addWidget(_saveMyNicknameBtn);
    lay->addLayout(nickRow);

    lay->addStretch(1);
    return page;
}

void GuildSettingsDialog::selectTab(GuildSettingsTab tab) {
    if (!_stack || !_tabToPageIndex.contains(static_cast<int>(tab))) {
        return;
    }
    _currentTab = tab;
    _stack->setCurrentIndex(_tabToPageIndex.value(static_cast<int>(tab)));
    if (_navView) {
        if (auto *navModel = static_cast<GuildSettingsNavModel *>(_navView->model())) {
            navModel->setActiveTab(tab);
            const int row = navModel->rowForTab(tab);
            if (row >= 0) {
                _navView->setCurrentIndex(navModel->index(row, 0));
            }
        }
        _navView->viewport()->update();
    }
    if (tab == GuildSettingsTab::Members && _guildCatalog) {
        _guildCatalog->refreshGuildMembers(_guildId);
        syncMembersModel();
    } else if (tab == GuildSettingsTab::Roles) {
        syncRolesFromCatalog(_selectedRoleId);
    } else if (tab == GuildSettingsTab::Channels) {
        syncChannelsModel();
    } else if (tab == GuildSettingsTab::Overview) {
        syncOverviewFromCatalog();
    } else if (tab == GuildSettingsTab::Invites) {
        syncInviteFromCatalog();
    } else if (tab == GuildSettingsTab::Bans) {
        if (_guildCatalog) {
            _guildCatalog->refreshGuildMembers(_guildId);
        }
        refreshBansFromServer();
    }
}

void GuildSettingsDialog::syncOverviewFromCatalog() {
    if (!_guildCatalog) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    if (!guildOpt) return;
    const auto &g = *guildOpt;

    _selectedIconColor = g.iconColor.trimmed().isEmpty() ? QStringLiteral("#5C8AFF") : g.iconColor.trimmed();
    _currentIconUrl = g.iconUrl.trimmed();
    if (_nameValueLbl) _nameValueLbl->setText(g.name);
    if (_nameEdit && !_editingProfile) _nameEdit->setText(g.name);
    const QString iconGlyph = g.iconText.trimmed().isEmpty() ? g.name.left(2) : g.iconText.trimmed().left(2);
    if (auto *badge = static_cast<GuildOverviewIconBadge *>(_iconPreviewWidget)) {
        badge->setIconState(g.guildId, iconGlyph, _selectedIconColor, _currentIconUrl);
    }
    if (_resetIconBtn) {
        _resetIconBtn->setEnabled(!_currentIconUrl.isEmpty() && !_uploadingIcon);
    }
    if (_iconTextEdit && !_editingProfile) _iconTextEdit->setText(g.iconText);
    if (_descValueLbl) {
        _descValueLbl->setText(g.description.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "No description yet")
            : g.description.trimmed());
    }
    if (_descEdit && !_editingProfile) _descEdit->setText(g.description);
    if (_guildIdValueLbl) _guildIdValueLbl->setText(g.guildId);

    int onlineCnt = 0;
    for (const auto &m : _guildCatalog->membersForGuild(_guildId)) {
        if (m.online) ++onlineCnt;
    }
    if (auto *pc = static_cast<GuildOverviewPreviewCard *>(_previewCard)) {
        pc->setPreviewData(g.guildId, g.name, iconGlyph, _selectedIconColor, _currentIconUrl, std::max(1, onlineCnt));
    }

    if (_regionCombo) {
        const QSignalBlocker blocker(_regionCombo);
        _syncingControls = true;
        const QString region = g.regionTag.trimmed().isEmpty() ? QStringLiteral("自建节点") : g.regionTag.trimmed();
        int idx = _regionCombo->findData(region);
        if (idx < 0) {
            _regionCombo->insertItem(0, region, region);
            idx = 0;
        }
        _regionCombo->setCurrentIndex(idx);
        _syncingControls = false;
    }
    _savedInviteOnly = g.inviteOnly;
    if (_inviteOnlySwitch) {
        const QSignalBlocker blocker(_inviteOnlySwitch);
        _syncingControls = true;
        _inviteOnlySwitch->setChecked(g.inviteOnly);
        _inviteOnlySwitch->setEnabled(_canManageServer);
        _syncingControls = false;
    }
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Server Settings · %1").arg(g.name));
    applyTheme();
}

void GuildSettingsDialog::syncRolesFromCatalog(const QString &preferRoleId) {
    if (!_guildCatalog || !_rolesView) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    if (!guildOpt) return;

    const auto &roles = guildOpt->roles;
    const bool server = canManage(OpenMeeting::GuildPerm::Admin);
    const bool manage = canManage(OpenMeeting::GuildPerm::ManageRoles);
    const bool permissionsChanged = server != _canManageServer || manage != _canManageRoles;
    _canManageServer = server;
    _canManageRoles = manage;
    if (_membersView) {
        const auto *members = static_cast<GuildMembersManageModel *>(_membersView->model());
        if (permissionsChanged || (members && members->ownerId() != guildOpt->ownerUserId)) syncMembersModel();
    }
    if (_rolesSubtitleLbl) {
        _rolesSubtitleLbl->setText(
            QCoreApplication::translate("MeetingUI", "Up to 100 roles allowed, %1 configured")
                .arg(static_cast<int>(roles.size())));
    }
    if (_addRoleBtn) {
        _addRoleBtn->setVisible(_canManageRoles);
        _addRoleBtn->setEnabled(roles.size() < 100);
    }

    auto *model = static_cast<GuildRoleEditorListModel *>(_rolesView->model());
    if (!model) return;
    const QScopedValueRollback<bool> syncing(_syncingRoleEditor, true);
    const auto *oldRole = model->findById(_selectedRoleId);
    const bool unchanged = oldRole && std::find(roles.begin(), roles.end(), *oldRole) != roles.end();
    model->setRoles(roles);

    if (_editingNewRole && preferRoleId.isEmpty() && !permissionsChanged) {
        return;
    }
    QString nextId = !preferRoleId.isEmpty() ? preferRoleId : _selectedRoleId;
    if (nextId.isEmpty() || !model->findById(nextId)) {
        if (!roles.empty()) {
            nextId = roles.front().roleId;
        } else {
            nextId.clear();
        }
    }
    if (nextId.isEmpty()) {
        if (!_selectedRoleId.isEmpty() || _editingNewRole) ++_roleEditorId;
        _editingNewRole = false;
        _selectedRoleId.clear();
        _roleNameEdit->clear();
        _roleDescEdit->clear();
        _saveRoleBtn->setEnabled(false);
        _deleteRoleBtn->hide();
        return;
    }
    // A write first updates the catalog and only then delivers its receipt.
    // Restore selection after a model reset without reloading another draft.
    if (!permissionsChanged && nextId == _selectedRoleId &&
        (unchanged || _roleEditRevision || _pendingRoleEditor == _roleEditorId)) {
        _rolesView->setCurrentIndex(model->index(model->rowForId(nextId), 0));
        updateRoleActions();
        return;
    }
    selectRoleInEditor(nextId);
}

void GuildSettingsDialog::roleEdited() {
    if (_syncingRoleEditor) return;
    ++_roleEditRevision;
    if (_roleStatusLbl) _roleStatusLbl->hide();
}

void GuildSettingsDialog::updateRoleActions() {
    const auto *model = static_cast<GuildRoleEditorListModel *>(_rolesView->model());
    const auto *role = _editingNewRole ? nullptr : model->findById(_selectedRoleId);
    const bool manage = canManage(OpenMeeting::GuildPerm::ManageRoles);
    const bool admin = canManage(OpenMeeting::GuildPerm::Admin);
    const bool edit = manage && (_editingNewRole || (role && (role->key != QStringLiteral("admin") || admin)));
    const bool remove = manage && role && !role->isSystem &&
        (!(role->permissions & OpenMeeting::GuildPerm::Admin) || admin);
    _saveRoleBtn->setVisible(manage);
    _saveRoleBtn->setEnabled(edit && !_pendingRoleEditor);
    _deleteRoleBtn->setVisible(remove);
    _deleteRoleBtn->setEnabled(remove && !_pendingRoleEditor);
}

bool GuildSettingsDialog::finishRoleWrite(quint64 editor, const QString &roleId) {
    // Both backend replies may replace the entire role table. Serialize writes
    // across editor changes, but let the user start drafting another role.
    if (_pendingRoleEditor != editor) return false;
    _pendingRoleEditor = 0;
    updateRoleActions();
    return editor == _roleEditorId && _selectedRoleId == roleId &&
        canManage(OpenMeeting::GuildPerm::ManageRoles);
}

void GuildSettingsDialog::selectRoleInEditor(const QString &roleId) {
    if (!_rolesView || !_rolePermsView) return;
    auto *model = static_cast<GuildRoleEditorListModel *>(_rolesView->model());
    auto *permModel = static_cast<GuildRolePermSwitchModel *>(_rolePermsView->model());
    if (!model || !permModel) return;

    const auto *selected = model->findById(roleId);
    if (!selected) return;
    const auto role = *selected;

    const QScopedValueRollback<bool> syncing(_syncingRoleEditor, true);
    ++_roleEditorId;
    _roleEditRevision = 0;
    _editingNewRole = false;
    _selectedRoleId = role.roleId;
    model->setSelectedRoleId(_selectedRoleId);
    const int row = model->rowForId(_selectedRoleId);
    if (row >= 0) {
        _rolesView->setCurrentIndex(model->index(row, 0));
    }

    const bool isAdminRole = (role.key == QStringLiteral("admin"));
    const bool canEditThisRole = _canManageRoles && (!isAdminRole || _canManageServer);

    if (_roleNameEdit) {
        _roleNameEdit->setText(role.name);
        _roleNameEdit->setReadOnly(!canEditThisRole);
    }
    if (_roleDescEdit) {
        _roleDescEdit->setText(role.description);
        _roleDescEdit->setReadOnly(!canEditThisRole);
    }
    _selectedRoleColor = role.colorHex.trimmed();
    for (auto *sw : _roleColorSwatches) {
        if (sw) sw->setEnabled(canEditThisRole);
    }
    permModel->setRoleState(
        role.permissions,
        role.hoist,
        role.mentionable,
        isAdminRole,
        canEditThisRole,
        _canManageServer);

    updateRoleActions();
    if (_roleStatusLbl) _roleStatusLbl->hide();
    applyTheme();
}

void GuildSettingsDialog::beginCreateNewRole() {
    if (!canManage(OpenMeeting::GuildPerm::ManageRoles) || !_rolesView || !_rolePermsView) return;
    auto *model = static_cast<GuildRoleEditorListModel *>(_rolesView->model());
    auto *permModel = static_cast<GuildRolePermSwitchModel *>(_rolePermsView->model());
    if (!model || !permModel) return;

    const QScopedValueRollback<bool> syncing(_syncingRoleEditor, true);
    ++_roleEditorId;
    _roleEditRevision = 0;
    _editingNewRole = true;
    _selectedRoleId.clear();
    model->setSelectedRoleId(QString());
    _rolesView->clearSelection();

    if (_roleNameEdit) {
        _roleNameEdit->setReadOnly(false);
        _roleNameEdit->setText(QCoreApplication::translate("MeetingUI", "New Role"));
        _roleNameEdit->selectAll();
        _roleNameEdit->setFocus();
    }
    if (_roleDescEdit) {
        _roleDescEdit->setReadOnly(false);
        _roleDescEdit->clear();
    }
    _selectedRoleColor = QStringLiteral("#3498DB");
    for (auto *sw : _roleColorSwatches) {
        if (sw) sw->setEnabled(true);
    }
    const qint64 defaultPerms = OpenMeeting::GuildPerm::View |
        OpenMeeting::GuildPerm::SendMsg |
        OpenMeeting::GuildPerm::ConnectVoice |
        OpenMeeting::GuildPerm::SpeakVoice |
        OpenMeeting::GuildPerm::ShareScreen |
        OpenMeeting::GuildPerm::CreateInvite |
        OpenMeeting::GuildPerm::ExtendedMemberDefaults;
    permModel->setRoleState(
        defaultPerms,
        /*hoist=*/false,
        /*mentionable=*/false,
        /*isAdminRole=*/false,
        /*callerCanEditRole=*/true,
        /*callerCanToggleAdmin=*/_canManageServer);

    updateRoleActions();
    if (_roleStatusLbl) _roleStatusLbl->hide();
    applyTheme();
}

void GuildSettingsDialog::applyRoleColorSwatch(const QString &hexColor) {
    if (_selectedRoleColor == hexColor) return;
    _selectedRoleColor = hexColor;
    roleEdited();
    applyTheme();
}

void GuildSettingsDialog::saveActiveRole() {
    if (!canManage(OpenMeeting::GuildPerm::ManageRoles) || _pendingRoleEditor ||
        !_roleNameEdit || !_rolePermsView || (!_editingNewRole && _selectedRoleId.isEmpty())) return;
    const QString name = _roleNameEdit->text().trimmed();
    if (name.isEmpty()) {
        if (_roleStatusLbl) {
            _roleStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Role name cannot be empty."));
            _roleStatusLbl->show();
        }
        return;
    }
    auto *permModel = static_cast<GuildRolePermSwitchModel *>(_rolePermsView->model());
    if (!permModel) return;

    OpenMeeting::UpsertGuildRoleRequest req;
    req.guildId = _guildId;
    req.roleId = _editingNewRole ? QString() : _selectedRoleId;
    req.name = name;
    req.description = _roleDescEdit ? _roleDescEdit->text().trimmed() : QString();
    req.colorHex = _selectedRoleColor;
    req.permissions = permModel->permissions();
    req.hoist = permModel->hoist();
    req.mentionable = permModel->mentionable();

    const auto guild = _guildCatalog->findGuild(_guildId);
    if (!guild) return;
    const auto role = std::find_if(guild->roles.begin(), guild->roles.end(),
        [&](const auto &entry) { return entry.roleId == req.roleId; });
    if (!_editingNewRole && role == guild->roles.end()) return;
    if (!canManage(OpenMeeting::GuildPerm::Admin)) {
        const auto oldPermissions = _editingNewRole ? 0 : role->permissions;
        if ((!_editingNewRole && role->key == QStringLiteral("admin")) ||
            ((req.permissions ^ oldPermissions) & OpenMeeting::GuildPerm::Admin)) return;
    }
    const auto editor = ++_roleEditorId;
    _pendingRoleEditor = editor;
    const auto revision = _roleEditRevision;
    if (_saveRoleBtn) _saveRoleBtn->setEnabled(false);
    if (_deleteRoleBtn) _deleteRoleBtn->setEnabled(false);
    if (_roleStatusLbl) _roleStatusLbl->hide();

    QPointer<GuildSettingsDialog> self(this);
    const bool submitted = _guildCatalog->upsertGuildRole(
        req,
        [self, editor, revision, roleId = req.roleId](bool ok,
                const OpenMeeting::UpsertGuildRoleResponse &resp, const OpenMeeting::HttpError &err) {
            if (!self || !self->finishRoleWrite(editor, roleId)) return;
            const auto savedId = roleId.isEmpty() ? resp.role.roleId : roleId;
            if (revision != self->_roleEditRevision) {
                // A newly created role now has an ID. The next save must
                // update it, while preserving the user's newer field values.
                if (ok && roleId.isEmpty() && !savedId.isEmpty()) {
                    self->_editingNewRole = false;
                    self->_selectedRoleId = savedId;
                    auto *model = static_cast<GuildRoleEditorListModel *>(self->_rolesView->model());
                    model->setSelectedRoleId(savedId);
                    self->syncRolesFromCatalog(savedId);
                }
                return;
            }
            if (!ok) {
                if (self->_roleStatusLbl) {
                    self->_roleStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to save role permissions.")
                            : err.message);
                    self->_roleStatusLbl->show();
                }
                return;
            }
            self->selectRoleInEditor(savedId);
            if (self->_roleStatusLbl) {
                self->_roleStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Saved"));
                self->_roleStatusLbl->show();
            }
        });
    if (!submitted && self) finishRoleWrite(editor, req.roleId);
}

void GuildSettingsDialog::deleteActiveRole() {
    if (!canManage(OpenMeeting::GuildPerm::ManageRoles) || _editingNewRole || _pendingRoleEditor ||
        _selectedRoleId.isEmpty() || !_rolesView) return;
    auto *model = static_cast<GuildRoleEditorListModel *>(_rolesView->model());
    const auto *role = model ? model->findById(_selectedRoleId) : nullptr;
    if (!role || role->isSystem ||
        ((role->permissions & OpenMeeting::GuildPerm::Admin) && !canManage(OpenMeeting::GuildPerm::Admin))) return;

    const auto target = *role;
    const auto editor = ++_roleEditorId;
    const auto revision = _roleEditRevision;
    const QPointer<GuildSettingsDialog> self(this);
    const bool ok = ChannelUi::showThemedConfirmBox(
        this,
        QMessageBox::Warning,
        QCoreApplication::translate("MeetingUI", "Delete Role"),
        QCoreApplication::translate("MeetingUI", "Are you sure you want to permanently delete role \"%1\"? Members holding this role will lose its permissions.").arg(target.name),
        QCoreApplication::translate("MeetingUI", "Confirm Delete"),
        QCoreApplication::translate("MeetingUI", "Cancel"),
        QMessageBox::DestructiveRole);
    if (!ok || !self || _pendingRoleEditor || editor != _roleEditorId || revision != _roleEditRevision ||
        _selectedRoleId != target.roleId || !canManage(OpenMeeting::GuildPerm::ManageRoles) ||
        ((target.permissions & OpenMeeting::GuildPerm::Admin) && !canManage(OpenMeeting::GuildPerm::Admin))) return;
    const auto guild = _guildCatalog->findGuild(_guildId);
    if (!guild || std::find(guild->roles.begin(), guild->roles.end(), target) == guild->roles.end()) return;

    OpenMeeting::DeleteGuildRoleRequest req;
    req.guildId = _guildId;
    req.roleId = target.roleId;
    _pendingRoleEditor = editor;
    if (_deleteRoleBtn) _deleteRoleBtn->setEnabled(false);
    if (_saveRoleBtn) _saveRoleBtn->setEnabled(false);

    const bool submitted = _guildCatalog->deleteGuildRole(
        req,
        [self, editor, revision, roleId = target.roleId](bool delOk,
                const OpenMeeting::DeleteGuildRoleResponse &, const OpenMeeting::HttpError &err) {
            if (!self || !self->finishRoleWrite(editor, roleId)) return;
            if (revision != self->_roleEditRevision) return;
            if (!delOk) {
                if (self->_roleStatusLbl) {
                    self->_roleStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to delete role.")
                            : err.message);
                    self->_roleStatusLbl->show();
                }
                return;
            }
            self->_selectedRoleId.clear();
            self->syncRolesFromCatalog();
        });
    if (!submitted && self) finishRoleWrite(editor, req.roleId);
}

void GuildSettingsDialog::refreshBansFromServer() {
    if (!_guildCatalog || !_bansView) return;
    OpenMeeting::ListGuildBansRequest req;
    req.guildId = _guildId;
    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->listGuildBans(
        req,
        [self](bool ok, const OpenMeeting::ListGuildBansResponse &resp, const OpenMeeting::HttpError &err) {
            if (!self || !self->_bansView) return;
            if (!ok) {
                if (self->_bansStatusLbl) {
                    self->_bansStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to load server blacklist.")
                            : err.message);
                    self->_bansStatusLbl->show();
                }
                return;
            }
            if (self->_bansStatusLbl) self->_bansStatusLbl->hide();
            if (auto *m = static_cast<GuildBansListModel *>(self->_bansView->model())) {
                QString prevUserId;
                if (self->_bansView->currentIndex().isValid()) {
                    if (const auto *cur = m->banAt(self->_bansView->currentIndex().row())) {
                        prevUserId = cur->userId;
                    }
                }
                m->setBans(resp.bans, self->_bansSearchEdit ? self->_bansSearchEdit->text() : QString());
                if (!prevUserId.isEmpty()) {
                    const int row = m->rowForUserId(prevUserId);
                    if (row >= 0) {
                        self->_bansView->setCurrentIndex(m->index(row, 0));
                    }
                }
            }
            self->syncBansViewState();
        });
}

void GuildSettingsDialog::syncBansViewState() {
    if (!_bansContentStack || !_bansView) return;
    auto *m = static_cast<GuildBansListModel *>(_bansView->model());
    const bool hasRows = m && m->rowCount() > 0;
    _bansContentStack->setCurrentIndex(hasRows ? 1 : 0);
}

void GuildSettingsDialog::openAddBanDialog() {
    if (!canManage(OpenMeeting::GuildPerm::Admin)) return;
    const auto g = _guildCatalog->findGuild(_guildId);
    if (!g) return;
    const QPointer<GuildSettingsDialog> self(this);
    ChannelUi::ScopedHeapDialog<AddGuildBanDialog> dlg(
        _guildCatalog->membersForGuild(_guildId),
        g->ownerUserId,
        _actorId,
        [self](const QString &target, const QString &reason, std::optional<qint64> joined,
               OpenMeeting::ResultCallback<OpenMeeting::GuildBan> done) {
            if (!self || !self->canManage(OpenMeeting::GuildPerm::Admin)) return false;
            if (joined) {
                OpenMeeting::GuildMember selected;
                selected.userId = target;
                selected.joinedAtMs = *joined;
                if (!self->currentMember(selected, false)) return false;
            } else {
                const auto guild = self->_guildCatalog->findGuild(self->_guildId);
                if (!guild || target == self->_actorId || target == guild->ownerUserId) return false;
            }
            OpenMeeting::BanGuildMemberRequest req;
            req.guildId = self->_guildId;
            req.targetUserId = target;
            req.reason = reason;
            return self->_guildCatalog->banGuildMember(req, std::move(done));
        },
        this);
    connect(_guildCatalog, &QObject::destroyed, dlg.get(), &QDialog::reject);
    connect(this, &QDialog::finished, dlg.get(), &QDialog::reject);
    if (dlg.exec() == QDialog::Accepted && self && canManage(OpenMeeting::GuildPerm::Admin)) {
        refreshBansFromServer();
        syncMembersModel();
    }
}

void GuildSettingsDialog::confirmMemberRemoval(OpenMeeting::GuildMember member, bool blacklist) {
    if (!currentMember(member, false)) return;
    const QPointer<GuildSettingsDialog> self(this);
    const bool ok = ChannelUi::showThemedConfirmBox(
        this,
        QMessageBox::Warning,
        blacklist ? QCoreApplication::translate("MeetingUI", "Add to Server Blacklist")
                  : QCoreApplication::translate("MeetingUI", "Remove from Server"),
        blacklist ? QCoreApplication::translate("MeetingUI", "Are you sure you want to blacklist \"%1\"? They will be removed from this server and blocked from rejoining.").arg(member.displayName())
                  : QCoreApplication::translate("MeetingUI", "Are you sure you want to remove \"%1\" from this server?").arg(member.displayName()),
        blacklist ? QCoreApplication::translate("MeetingUI", "Add to Blacklist")
                  : QCoreApplication::translate("MeetingUI", "Confirm Remove"),
        QCoreApplication::translate("MeetingUI", "Cancel"),
        QMessageBox::DestructiveRole);
    if (!ok || !self || !currentMember(member, false)) return;
    if (!blacklist) {
        OpenMeeting::KickGuildMemberRequest req;
        req.guildId = _guildId;
        req.targetUserId = member.userId;
        _guildCatalog->kickGuildMember(req);
        return;
    }
    OpenMeeting::BanGuildMemberRequest req;
    req.guildId = _guildId;
    req.targetUserId = member.userId;
    _guildCatalog->banGuildMember(req, [self](bool banOk, const OpenMeeting::GuildBan &, const OpenMeeting::HttpError &) {
        if (self && banOk && self->canManage(OpenMeeting::GuildPerm::Admin)) {
            self->refreshBansFromServer();
        }
    });
}

void GuildSettingsDialog::confirmUnbanUser(OpenMeeting::GuildBan ban) {
    if (!canManage(OpenMeeting::GuildPerm::Admin) || ban.userId.isEmpty()) return;
    const QPointer<GuildSettingsDialog> self(this);
    const bool ok = ChannelUi::showThemedConfirmBox(
        this,
        QMessageBox::Question,
        QCoreApplication::translate("MeetingUI", "Remove from Blacklist"),
        QCoreApplication::translate("MeetingUI", "Allow \"%1\" to rejoin this server again?").arg(ban.displayName()),
        QCoreApplication::translate("MeetingUI", "Remove Ban"),
        QCoreApplication::translate("MeetingUI", "Cancel"),
        QMessageBox::AcceptRole);
    if (!ok || !self || !canManage(OpenMeeting::GuildPerm::Admin) ||
        !static_cast<GuildBansListModel *>(_bansView->model())->contains(ban)) return;

    OpenMeeting::UnbanGuildMemberRequest req;
    req.guildId = _guildId;
    req.targetUserId = ban.userId;
    _guildCatalog->unbanGuildMember(
        req,
        [self, ban](bool unbanOk, bool, const OpenMeeting::HttpError &err) {
            if (!self || !self->canManage(OpenMeeting::GuildPerm::Admin)) return;
            if (!unbanOk) {
                if (self->_bansStatusLbl) {
                    self->_bansStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to remove user from blacklist.")
                            : err.message);
                    self->_bansStatusLbl->show();
                }
                return;
            }
            if (self->_bansView) {
                if (auto *m = static_cast<GuildBansListModel *>(self->_bansView->model())) {
                    if (m->contains(ban)) m->removeByUserId(ban.userId);
                }
            }
            self->syncBansViewState();
        });
}

void GuildSettingsDialog::pickCustomGuildIcon() {
    if (!_guildCatalog || _uploadingIcon) return;
    auto &session = OpenMeeting::SessionManager::instance();
    if (!session.isLoggedIn() || session.authGeneration() != _authGeneration) {
        return;
    }
    const QPointer<GuildSettingsDialog> self(this);
    const quint64 expectedAuthGen = session.authGeneration();
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Select Server Icon Image"),
        QString(),
        QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp)"));
    if (!self || !session.isLoggedIn() || session.authGeneration() != expectedAuthGen) {
        return;
    }
    if (filePath.isEmpty() || !_guildCatalog || _uploadingIcon) return;

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        if (_overviewStatusLbl) {
            _overviewStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Failed to read the selected image file."));
            _overviewStatusLbl->show();
        }
        return;
    }

    const int side = std::min(img.width(), img.height());
    const QRect crop((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    const QImage scaled = img.copy(crop).scaled(
        256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QByteArray encoded;
    QString mimeType = QStringLiteral("image/png");
    {
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "PNG");
    }
    if (encoded.size() > 512 * 1024) {
        encoded.clear();
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "JPEG", 90);
        mimeType = QStringLiteral("image/jpeg");
    }

    _uploadingIcon = true;
    if (_uploadIconBtn) _uploadIconBtn->setEnabled(false);
    if (_resetIconBtn) _resetIconBtn->setEnabled(false);
    if (_overviewStatusLbl) _overviewStatusLbl->hide();

    session.httpClient().uploadMedia(
        encoded, mimeType, scaled.width(), scaled.height(),
        [self, expectedAuthGen](bool ok, const OpenMeeting::UploadedMediaInfo &info, const OpenMeeting::HttpError &err) {
            auto &sess = OpenMeeting::SessionManager::instance();
            if (!self || !self->_guildCatalog || !sess.isLoggedIn() ||
                sess.authGeneration() != expectedAuthGen) {
                return;
            }
            if (!ok || info.url.trimmed().isEmpty()) {
                self->_uploadingIcon = false;
                if (self->_uploadIconBtn) self->_uploadIconBtn->setEnabled(true);
                if (self->_resetIconBtn) self->_resetIconBtn->setEnabled(!self->_currentIconUrl.isEmpty());
                if (self->_overviewStatusLbl) {
                    self->_overviewStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to upload server icon.")
                            : err.message);
                    self->_overviewStatusLbl->show();
                }
                return;
            }
            const QString newUrl = info.url.trimmed();
            OpenMeeting::UpdateGuildRequest req;
            req.guildId = self->_guildId;
            req.iconUrl = newUrl;
            self->_guildCatalog->updateGuild(
                req,
                [self, expectedAuthGen, newUrl](bool saveOk, const OpenMeeting::GuildSnapshot &, const OpenMeeting::HttpError &saveErr) {
                    auto &innerSess = OpenMeeting::SessionManager::instance();
                    if (!self || !innerSess.isLoggedIn() ||
                        innerSess.authGeneration() != expectedAuthGen) {
                        return;
                    }
                    self->_uploadingIcon = false;
                    if (self->_uploadIconBtn) self->_uploadIconBtn->setEnabled(true);
                    if (!saveOk) {
                        if (self->_resetIconBtn) self->_resetIconBtn->setEnabled(!self->_currentIconUrl.isEmpty());
                        if (self->_overviewStatusLbl) {
                            self->_overviewStatusLbl->setText(
                                saveErr.message.isEmpty()
                                    ? QCoreApplication::translate("MeetingUI", "Failed to save server icon.")
                                    : saveErr.message);
                            self->_overviewStatusLbl->show();
                        }
                        return;
                    }
                    self->_currentIconUrl = newUrl;
                    InitialsAvatarPainter::setUserAvatarUrl(
                        QStringLiteral("guild:%1").arg(self->_guildId), newUrl);
                    self->syncOverviewFromCatalog();
                });
        });
}

void GuildSettingsDialog::resetGuildIconToText() {
    if (!_guildCatalog || _uploadingIcon || _currentIconUrl.isEmpty()) return;
    _uploadingIcon = true;
    if (_uploadIconBtn) _uploadIconBtn->setEnabled(false);
    if (_resetIconBtn) _resetIconBtn->setEnabled(false);

    OpenMeeting::UpdateGuildRequest req;
    req.guildId = _guildId;
    req.iconUrl = QString();
    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->updateGuild(
        req,
        [self](bool ok, const OpenMeeting::GuildSnapshot &, const OpenMeeting::HttpError &err) {
            if (!self) return;
            self->_uploadingIcon = false;
            if (self->_uploadIconBtn) self->_uploadIconBtn->setEnabled(true);
            if (!ok) {
                if (self->_resetIconBtn) self->_resetIconBtn->setEnabled(!self->_currentIconUrl.isEmpty());
                if (self->_overviewStatusLbl) {
                    self->_overviewStatusLbl->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to reset server icon.")
                            : err.message);
                    self->_overviewStatusLbl->show();
                }
                return;
            }
            self->_currentIconUrl.clear();
            InitialsAvatarPainter::setUserAvatarUrl(
                QStringLiteral("guild:%1").arg(self->_guildId), QString());
            self->syncOverviewFromCatalog();
        });
}

void GuildSettingsDialog::syncChannelsModel() {
    if (!_guildCatalog || !_channelsView) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    if (!guildOpt) return;
    if (auto *m = static_cast<GuildChannelsManageModel *>(_channelsView->model())) {
        const QString prevChId = _channelsView->currentIndex().isValid()
            ? _channelsView->currentIndex().data(Qt::UserRole + 1).toString()
            : QString();
        m->setChannels(guildOpt->channels);
        if (!prevChId.isEmpty()) {
            const int row = m->rowForId(prevChId);
            if (row >= 0) {
                _channelsView->setCurrentIndex(m->index(row, 0));
            }
        }
    }
}

void GuildSettingsDialog::syncMembersModel() {
    if (!_guildCatalog || !_membersView) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    const QString ownerId = guildOpt ? guildOpt->ownerUserId : QString();
    const QString q = _memberSearchEdit ? _memberSearchEdit->text() : QString();
    if (auto *m = static_cast<GuildMembersManageModel *>(_membersView->model())) {
        QString prevUserId;
        if (_membersView->currentIndex().isValid()) {
            if (const auto *cur = m->memberAt(_membersView->currentIndex().row())) {
                prevUserId = cur->userId;
            }
        }
        const bool nextManageRoles = canManage(OpenMeeting::GuildPerm::ManageRoles);
        const bool nextCanRemove = canManage(OpenMeeting::GuildPerm::Admin);
        const bool permChanged = (m->selfUserId != _actorId) ||
            (m->canManageRoles != nextManageRoles) ||
            (m->canRemove != nextCanRemove);
        m->selfUserId = _actorId;
        m->canManageRoles = nextManageRoles;
        m->canRemove = nextCanRemove;
        m->setMembers(_guildCatalog->membersForGuild(_guildId), ownerId, q);
        if (permChanged && m->rowCount() > 0) {
            emit m->dataChanged(m->index(0, 0), m->index(m->rowCount() - 1, 0));
        }
        if (!prevUserId.isEmpty()) {
            const int row = m->rowForUserId(prevUserId);
            if (row >= 0) {
                _membersView->setCurrentIndex(m->index(row, 0));
            }
        }
    }
}

void GuildSettingsDialog::syncInviteFromCatalog() {
    if (!_guildCatalog || !_inviteCodeEdit) return;
    if (const auto g = _guildCatalog->findGuild(_guildId)) {
        _inviteCodeEdit->setText(g->inviteCode.trimmed().isEmpty() ? g->guildId : g->inviteCode.trimmed());
    }
}

void GuildSettingsDialog::setProfileEditMode(bool editing) {
    _editingProfile = editing;
    if (_nameValueLbl) _nameValueLbl->setVisible(!editing);
    if (_nameEdit) _nameEdit->setVisible(editing);
    if (_iconTextEdit) _iconTextEdit->setVisible(editing);
    if (_descValueLbl) _descValueLbl->setVisible(!editing);
    if (_descEdit) _descEdit->setVisible(editing);
    if (_editInfoBtn) _editInfoBtn->setVisible(!editing);
    if (_saveInfoBtn) _saveInfoBtn->setVisible(editing);
    if (_cancelInfoBtn) _cancelInfoBtn->setVisible(editing);
    if (!editing) {
        syncOverviewFromCatalog();
    } else if (_nameEdit) {
        _nameEdit->setFocus();
    }
}

void GuildSettingsDialog::saveProfileInfo() {
    if (!_guildCatalog || !_nameEdit) return;
    const QString nextName = _nameEdit->text().trimmed();
    if (nextName.isEmpty()) {
        if (_overviewStatusLbl) {
            _overviewStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Server name cannot be empty."));
            _overviewStatusLbl->show();
        }
        return;
    }
    if (_saveInfoBtn) _saveInfoBtn->setEnabled(false);
    OpenMeeting::UpdateGuildRequest req;
    req.guildId = _guildId;
    req.name = nextName;
    if (_iconTextEdit) req.iconText = _iconTextEdit->text().trimmed();
    if (_descEdit) req.description = _descEdit->text().trimmed();
    if (_inviteOnlySwitch && _inviteOnlySwitch->isChecked() != _savedInviteOnly) {
        req.inviteOnly = _inviteOnlySwitch->isChecked();
    }

    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->updateGuild(req, [self](bool ok, const OpenMeeting::GuildSnapshot &updated, const OpenMeeting::HttpError &err) {
        if (!self) return;
        if (self->_saveInfoBtn) self->_saveInfoBtn->setEnabled(true);
        if (!ok) {
            if (self->_overviewStatusLbl) {
                self->_overviewStatusLbl->setText(err.message.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Failed to update server info. Please ensure the server is up to date.")
                    : err.message);
                self->_overviewStatusLbl->show();
            }
            return;
        }
        self->_savedInviteOnly = updated.inviteOnly;
        if (self->_overviewStatusLbl) self->_overviewStatusLbl->hide();
        self->setProfileEditMode(false);
    });
}

void GuildSettingsDialog::applyCardColor(const QString &hexColor) {
    _selectedIconColor = hexColor;
    if (auto *pc = static_cast<GuildOverviewPreviewCard *>(_previewCard)) {
        const auto g = _guildCatalog ? _guildCatalog->findGuild(_guildId) : std::nullopt;
        const QString name = g ? g->name : QString();
        const QString icon = g ? g->iconText : QString();
        const QString iconUrl = g ? g->iconUrl : _currentIconUrl;
        pc->setPreviewData(_guildId, name, icon, _selectedIconColor, iconUrl, 1);
    }
    if (auto *badge = static_cast<GuildOverviewIconBadge *>(_iconPreviewWidget)) {
        const auto g = _guildCatalog ? _guildCatalog->findGuild(_guildId) : std::nullopt;
        const QString icon = g ? (g->iconText.trimmed().isEmpty() ? g->name.left(2) : g->iconText.trimmed().left(2)) : QStringLiteral("S");
        badge->setIconState(_guildId, icon, _selectedIconColor, _currentIconUrl);
    }
    applyTheme();
    if (!_guildCatalog) return;
    OpenMeeting::UpdateGuildRequest req;
    req.guildId = _guildId;
    req.iconColor = hexColor;
    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->updateGuild(req, [self](bool ok, const OpenMeeting::GuildSnapshot &, const OpenMeeting::HttpError &err) {
        if (!self || ok) return;
        if (self->_overviewStatusLbl) {
            self->_overviewStatusLbl->setText(err.message.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to save card color. Please ensure the server is up to date.")
                : err.message);
            self->_overviewStatusLbl->show();
        }
    });
}

void GuildSettingsDialog::applyRegionTag(const QString &regionTag) {
    if (!_guildCatalog || regionTag.trimmed().isEmpty()) return;
    OpenMeeting::UpdateGuildRequest req;
    req.guildId = _guildId;
    req.regionTag = regionTag.trimmed();
    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->updateGuild(req, [self](bool ok, const OpenMeeting::GuildSnapshot &, const OpenMeeting::HttpError &err) {
        if (!self || ok) return;
        if (self->_overviewStatusLbl) {
            self->_overviewStatusLbl->setText(err.message.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Failed to save server region. Please ensure the server is up to date.")
                : err.message);
            self->_overviewStatusLbl->show();
        }
    });
}

void GuildSettingsDialog::applyInviteOnly(bool inviteOnly) {
    if (!_guildCatalog || !_canManageServer) return;
    if (inviteOnly == _savedInviteOnly) return;
    if (_inviteOnlySwitch) _inviteOnlySwitch->setEnabled(false);
    OpenMeeting::UpdateGuildRequest req;
    req.guildId = _guildId;
    req.inviteOnly = inviteOnly;
    QPointer<GuildSettingsDialog> self(this);
    _guildCatalog->updateGuild(req, [self](bool ok, const OpenMeeting::GuildSnapshot &updated, const OpenMeeting::HttpError &err) {
        if (!self) return;
        if (self->_inviteOnlySwitch) self->_inviteOnlySwitch->setEnabled(self->_canManageServer);
        if (!ok) {
            if (self->_inviteOnlySwitch) {
                const QSignalBlocker blocker(self->_inviteOnlySwitch);
                self->_syncingControls = true;
                self->_inviteOnlySwitch->setChecked(self->_savedInviteOnly);
                self->_syncingControls = false;
            }
            if (self->_overviewStatusLbl) {
                self->_overviewStatusLbl->setText(err.message.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Failed to save join policy. Please ensure the server is up to date.")
                    : err.message);
                self->_overviewStatusLbl->show();
            }
            return;
        }
        self->_savedInviteOnly = updated.inviteOnly;
        if (self->_overviewStatusLbl) self->_overviewStatusLbl->hide();
    });
}

void GuildSettingsDialog::openDeleteServerConfirmation() {
    if (!_isOwner || !_guildCatalog) return;
    const auto g = _guildCatalog->findGuild(_guildId);
    if (!g) return;
    const QPointer<GuildSettingsDialog> self(this);
    ChannelUi::ScopedHeapDialog<DeleteGuildConfirmDialog> dlg(
        _guildCatalog, _guildId, g->name, this);
    if (dlg.exec() == QDialog::Accepted && self) {
        accept();
    }
}

void GuildSettingsDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    const qreal dpr = devicePixelRatioF();

    const QString cardQss = QStringLiteral(
        "QFrame#%1 { background: %2; border: 1px solid %3; border-radius: 12px; }");
    if (_infoCard) {
        _infoCard->setStyleSheet(cardQss.arg(_infoCard->objectName(), ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_regionCard) {
        _regionCard->setStyleSheet(cardQss.arg(_regionCard->objectName(), ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_rolesSplitCard) {
        _rolesSplitCard->setStyleSheet(cardQss.arg(_rolesSplitCard->objectName(), ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_rolesSubtitleLbl) {
        _rolesSubtitleLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (_rolesPriorityHintLbl) {
        _rolesPriorityHintLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (_addRoleBtn) {
        _addRoleBtn->setStyleSheet(QStringLiteral(
            "QPushButton { color: %1; background: transparent; border: none; padding: 2px 4px; }"
            "QPushButton:hover { color: %2; }"
            "QPushButton:disabled { color: %3; }")
            .arg(pal.lime.name(), pal.limeHover.name(), pal.textMuted.name()));
    }
    if (_roleColorPreviewLbl) {
        const QColor rc = ChannelUi::parseHexColor(_selectedRoleColor, pal.textSecondary);
        _roleColorPreviewLbl->setStyleSheet(QStringLiteral(
            "background: %1; border: 2px solid %2; border-radius: 18px;")
            .arg(rc.name(), ChannelUi::qss(pal.border)));
    }
    for (auto *sw : _roleColorSwatches) {
        if (!sw) continue;
        const QString hex = sw->property("roleSwatchHex").toString();
        const bool selected = (hex.compare(_selectedRoleColor, Qt::CaseInsensitive) == 0);
        sw->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: %2px solid %3; border-radius: 9px; }"
            "QPushButton:hover { border: 2px solid %4; }")
            .arg(hex)
            .arg(selected ? 2 : 1)
            .arg(selected ? pal.textPrimary.name() : ChannelUi::qss(pal.borderSubtle), pal.lime.name()));
    }
    if (_roleStatusLbl) {
        const bool isSaved = (_roleStatusLbl->text() == QCoreApplication::translate("MeetingUI", "Saved"));
        _roleStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(isSaved ? pal.success.name() : pal.danger.name()));
    }
    if (_bansSearchFrame) {
        _bansSearchFrame->setStyleSheet(QStringLiteral(
            "QFrame#channelGuildBansSearchFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
            .arg(ChannelUi::qss(pal.inputBg), ChannelUi::qss(pal.border)));
    }
    if (_bansSearchEdit) {
        _bansSearchEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: transparent; color: %1; border: none; padding: 0; }")
            .arg(pal.textPrimary.name()));
    }
    if (_bansSearchIconLbl) {
        _bansSearchIconLbl->setPixmap(_icons.pixmap(ChannelUi::Glyph::Search, 15, pal.textMuted, dpr));
    }
    if (_bansStatusLbl) {
        _bansStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    if (_descValueLbl) {
        _descValueLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (_guildIdValueLbl) {
        _guildIdValueLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (_inviteOnlyDivider) {
        _inviteOnlyDivider->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(ChannelUi::qss(pal.borderSubtle)));
    }
    if (_inviteOnlyDescLbl) {
        _inviteOnlyDescLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_inviteOnlySwitch) {
        _inviteOnlySwitch->update();
    }
    if (_overviewStatusLbl) {
        _overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    for (auto *sw : _colorSwatches) {
        if (!sw) continue;
        const QString hex = sw->property("swatchHex").toString();
        const bool selected = (hex.compare(_selectedIconColor, Qt::CaseInsensitive) == 0);
        sw->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: %2px solid %3; border-radius: 12px; }"
            "QPushButton:hover { border: 2px solid %4; }")
            .arg(hex)
            .arg(selected ? 2 : 1)
            .arg(selected ? pal.textPrimary.name() : ChannelUi::qss(pal.borderSubtle), pal.lime.name()));
    }
    if (contentWidget()) {
        AppTheme::styleChoiceControls(*contentWidget(), tone);
    }
    if (_navView && _navView->viewport()) _navView->viewport()->update();
    if (_rolesView && _rolesView->viewport()) _rolesView->viewport()->update();
    if (_rolePermsView && _rolePermsView->viewport()) _rolePermsView->viewport()->update();
    if (_channelsView && _channelsView->viewport()) _channelsView->viewport()->update();
    if (_membersView && _membersView->viewport()) _membersView->viewport()->update();
    if (_bansView && _bansView->viewport()) _bansView->viewport()->update();
    if (_bansEmptyWidget) _bansEmptyWidget->update();
    if (_iconPreviewWidget) _iconPreviewWidget->update();
    if (_previewCard) _previewCard->update();
    update();
}

// ---------------------------------------------------------------------------
// 4. ChannelScreenShareDialog
// ---------------------------------------------------------------------------

ChannelScreenShareDialog::ChannelScreenShareDialog(
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        const std::vector<livekit::DesktopSource> &sources,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(512, 476);
          opts.resizable = false;
          opts.adaptiveScroll = true;
          return opts;
      }())
    , _voiceSession(voiceSession)
    , _sources(sources) {
    setObjectName(QStringLiteral("channelScreenSharePickerDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Select Screen or Window to Share"));

    auto *lay = contentLayout();
    lay->setContentsMargins(20, 14, 20, 12);
    lay->setSpacing(10);

    auto *srcLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Capture Display or Application Window:"), contentWidget());
    srcLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    lay->addWidget(srcLbl);

    _sourceCombo = createElidedAccessibleComboBox(contentWidget());
    _sourceCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen Share Capture Source"));
    for (size_t i = 0; i < _sources.size(); ++i) {
        const auto &src = _sources[i];
        const QString kindLabel = (src.kind == livekit::DesktopSourceKind::Screen)
            ? QCoreApplication::translate("MeetingUI", "Display")
            : QCoreApplication::translate("MeetingUI", "Window");
        const QString title = QString::fromStdString(src.title).trimmed();
        _sourceCombo->addItem(
            title.isEmpty()
                ? QStringLiteral("%1 %2").arg(kindLabel).arg(i + 1)
                : QStringLiteral("%1. %2 — %3").arg(i + 1).arg(kindLabel, title));
    }
    lay->addWidget(_sourceCombo);

    auto *qualRow = new QHBoxLayout();
    qualRow->setSpacing(10);

    auto *resCol = new QVBoxLayout();
    auto *resLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Share Resolution"), contentWidget());
    resLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _resolutionCombo = createElidedAccessibleComboBox(contentWidget());
    _resolutionCombo->setAccessibleName(resLbl->text());
    resCol->addWidget(resLbl);
    resCol->addWidget(_resolutionCombo);
    qualRow->addLayout(resCol, 1);

    auto *fpsCol = new QVBoxLayout();
    auto *fpsLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Frame Rate"), contentWidget());
    fpsLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _fpsCombo = createElidedAccessibleComboBox(contentWidget());
    _fpsCombo->setAccessibleName(fpsLbl->text());
    for (int fps : {15, 20, 30, 60}) {
        _fpsCombo->addItem(QStringLiteral("%1 FPS").arg(fps), fps);
    }
    const int prefFps = OpenMeeting::SessionManager::instance().mediaPreferences().screenShareFps;
    const int fIdx = _fpsCombo->findData(prefFps);
    _fpsCombo->setCurrentIndex(fIdx >= 0 ? fIdx : 2);
    fpsCol->addWidget(fpsLbl);
    fpsCol->addWidget(_fpsCombo);
    qualRow->addLayout(fpsCol, 1);
    lay->addLayout(qualRow);

    _constraintHintLabel = new QLabel(contentWidget());
    _constraintHintLabel->setWordWrap(true);
    _constraintHintLabel->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    _constraintHintLabel->hide();
    lay->addWidget(_constraintHintLabel);

    // System / Process Audio Capture
    const auto *coord = _voiceSession ? _voiceSession->coordinator() : nullptr;
    const bool audioAvailable = livekit::SystemAudioSharingAvailable();
    const auto audioCaps = livekit::QuerySystemAudioCapabilities();
    const bool canShareAudio = audioAvailable && audioCaps.available;

    _systemAudioCheck = new QCheckBox(
        QCoreApplication::translate("MeetingUI", "Also share system/game audio (automatically excludes Cohavora voice)"),
        contentWidget());
    _systemAudioCheck->setAccessibleName(_systemAudioCheck->text());
    _systemAudioCheck->setEnabled(canShareAudio);
    _systemAudioCheck->setChecked(canShareAudio);
    if (!canShareAudio) {
        _systemAudioCheck->hide();
    }
    lay->addWidget(_systemAudioCheck);

    if (canShareAudio && audioCaps.supports_output_selection && coord) {
        _audioOutputCombo = createElidedAccessibleComboBox(contentWidget());
        _audioOutputCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "System Audio Output Device"));
        _audioOutputCombo->addItem(QCoreApplication::translate("MeetingUI", "System Default Output Device"), QString());
        for (const auto &out : coord->screenShareAudioOutputs()) {
            if (!out.id.empty()) {
                _audioOutputCombo->addItem(QString::fromStdString(out.name),
                                           QString::fromStdString(out.id));
            }
        }
        _audioOutputCombo->setEnabled(_systemAudioCheck->isChecked());
        connect(_systemAudioCheck, &QCheckBox::toggled, _audioOutputCombo, &QWidget::setEnabled);
        lay->addWidget(_audioOutputCombo);
    }

    lay->addStretch(1);

    updateResolutionChoices();
    connect(_sourceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateResolutionChoices(); });
    connect(_fpsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { updateResolutionChoices(); });

    if (_voiceSession && _voiceSession->isScreenSharing()) {
        auto *stopBtn = addActionButton(
            QCoreApplication::translate("MeetingUI", "Stop Current Share"),
            Style::ControlRole::Danger,
            false);
        connect(stopBtn, &QPushButton::clicked, this, [this] {
            if (_voiceSession) _voiceSession->stopScreenShare();
            accept();
        });
    }

    auto *cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *startBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Start Screen Share"),
        Style::ControlRole::Primary,
        true);
    connect(startBtn, &QPushButton::clicked, this, &ChannelScreenShareDialog::startSelectedShare);

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

void ChannelScreenShareDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    if (_constraintHintLabel) {
        _constraintHintLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }
    if (contentWidget()) {
        AppTheme::styleChoiceControls(*contentWidget(), tone);
    }
    update();
}

void ChannelScreenShareDialog::updateResolutionChoices() {
    const int srcIdx = _sourceCombo ? _sourceCombo->currentIndex() : -1;
    const QSize pixels = (srcIdx >= 0 && srcIdx < static_cast<int>(_sources.size()))
        ? desktopSourcePixelSize(_sources[static_cast<size_t>(srcIdx)])
        : QSize(1920, 1080);
    const int prevRes = _resolutionCombo->currentData().isValid()
        ? _resolutionCombo->currentData().toInt()
        : static_cast<int>(livekit::ScreenShareResolution::Auto);

    populateScreenShareResolutionChoices(*_resolutionCombo, pixels);
    selectScreenShareResolution(*_resolutionCombo, prevRes);

    const int fps = _fpsCombo->currentData().isValid() ? _fpsCombo->currentData().toInt() : 30;
    const auto *coord = _voiceSession ? _voiceSession->coordinator() : nullptr;
    const auto ceiling = coord
        ? coord->evaluateScreenShareCodecCeiling(fps)
        : livekit::ScreenShareQualityConstraint{};
    annotateScreenShareResolutionChoices(*_resolutionCombo, pixels, ceiling);

    const auto curRes = static_cast<livekit::ScreenShareResolution>(_resolutionCombo->currentData().toInt());
    const QString hint = screenShareConstraintHintText(pixels, curRes, ceiling);
    _constraintHintLabel->setText(hint);
    _constraintHintLabel->setVisible(!hint.isEmpty());
}

void ChannelScreenShareDialog::startSelectedShare() {
    if (!_voiceSession) return;
    const int idx = _sourceCombo ? _sourceCombo->currentIndex() : -1;
    if (idx < 0 || idx >= static_cast<int>(_sources.size())) {
        return;
    }

    const auto &src = _sources[static_cast<size_t>(idx)];
    livekit::ScreenShareQuality quality;
    quality.resolution = static_cast<livekit::ScreenShareResolution>(
        _resolutionCombo->currentData().toInt());
    quality.fps = _fpsCombo->currentData().toInt();

    livekit::ScreenShareAudioOptions audio;
    audio.enabled = _systemAudioCheck && _systemAudioCheck->isVisible() &&
        _systemAudioCheck->isEnabled() && _systemAudioCheck->isChecked();
    if (audio.enabled) {
        if (_audioOutputCombo) {
            audio.output_id = _audioOutputCombo->currentData().toString().toStdString();
            audio.output_name = _audioOutputCombo->currentText().toStdString();
        }
        if (src.kind == livekit::DesktopSourceKind::Window &&
            livekit::QuerySystemAudioCapabilities().supports_target_process_capture) {
            audio.target_process_id = resolveDesktopWindowPid(src);
        }
    }

    _voiceSession->startScreenShare(src, quality, audio, QString::fromStdString(src.title));
    accept();
}

// ---------------------------------------------------------------------------
// 5. Top-bar Inbox Aggregated Popover
// ---------------------------------------------------------------------------

void showChannelInboxPopover(
        QWidget *parent,
        const QPoint &globalAnchor,
        OpenMeeting::DirectMessageController *directMessages,
        OpenMeeting::ContactCatalogController *contacts,
        std::function<void(const QString &threadId)> onOpenDmThread,
        std::function<void()> onOpenFriendRequests) {
    const auto pal = ChannelUi::resolvePalette();
    auto *pop = new ChannelUi::ChannelPopupFrame(parent);
    pop->setObjectName(QStringLiteral("channelInboxPopover"));
    pop->setAccessibleName(QCoreApplication::translate("MeetingUI", "Inbox Notifications Popover"));
    pop->setFixedSize(344, 368);

    auto *lay = new QVBoxLayout(pop);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(8);

    std::vector<InboxEntry> entries;
    const QString selfId = OpenMeeting::SessionManager::instance().userId();

    if (contacts) {
        for (const auto &req : contacts->requests()) {
            if (req.status != OpenMeeting::ContactRequestStatus::Pending) continue;
            if (!selfId.isEmpty() && req.fromUserId == selfId) continue;
            InboxEntry e;
            e.isFriendRequest = true;
            e.id = req.requestId;
            e.peerUserId = req.fromUserId;
            e.title = req.fromProfile ? req.fromProfile->displayName() : req.fromUserId;
            e.subtitle = req.greeting.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Sent you a friend request")
                : req.greeting.trimmed();
            e.badgeCount = 1;
            entries.push_back(std::move(e));
        }
    }

    if (directMessages) {
        for (const auto &t : directMessages->threads()) {
            if (t.unreadCount <= 0) continue;
            InboxEntry e;
            e.isFriendRequest = false;
            e.id = t.threadId;
            e.peerUserId = t.peerUserId;
            e.title = t.displayName();
            e.subtitle = t.lastPreview.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Sent a new direct message")
                : t.lastPreview;
            e.badgeCount = t.unreadCount;
            entries.push_back(std::move(e));
        }
    }

    auto *head = new QLabel(
        QCoreApplication::translate("MeetingUI", "Inbox (%1)").arg(entries.size()),
        pop);
    head->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    head->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(pal.textPrimary.name()));
    lay->addWidget(head);

    if (entries.empty()) {
        auto *empty = new QLabel(
            QCoreApplication::translate("MeetingUI", "All caught up! No unread direct messages or pending friend requests."),
            pop);
        empty->setWordWrap(true);
        empty->setAlignment(Qt::AlignCenter);
        empty->setFont(ChannelUi::pixelFont(12, QFont::Normal));
        empty->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(pal.textMuted.name()));
        lay->addWidget(empty, 1);
    } else {
        auto *view = new QListView(pop);
        view->setObjectName(QStringLiteral("channelInboxListView"));
        view->setAccessibleName(QCoreApplication::translate("MeetingUI", "Unread Direct Messages and Pending Friend Requests List"));
        view->setFrameShape(QFrame::NoFrame);
        view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        view->setSelectionMode(QAbstractItemView::NoSelection);
        view->setMouseTracking(true);
        view->setAutoFillBackground(false);
        Style::setSurfaceRole(*view, Style::SurfaceRole::ContentTransparent);
        view->viewport()->setAutoFillBackground(false);
        Style::setSurfaceRole(*view->viewport(), Style::SurfaceRole::ContentTransparent);

        auto *model = new InboxListModel(std::move(entries), view);
        auto *del = new InboxItemDelegate(model, view);
        del->onRowClicked = [pop, onOpenDmThread, onOpenFriendRequests](const InboxEntry &item) {
            const bool isReq = item.isFriendRequest;
            const QString id = item.id;
            pop->retirePopup();
            if (isReq) {
                if (onOpenFriendRequests) onOpenFriendRequests();
            } else {
                if (onOpenDmThread) onOpenDmThread(id);
            }
        };
        view->setModel(model);
        view->setItemDelegate(del);
        lay->addWidget(view, 1);
    }

    pop->move(globalAnchor);
    pop->show();
}

// ---------------------------------------------------------------------------
// 6. KOOK-Style Channel / Category Settings Dialog (100% MVD) & Password Dialog
// ---------------------------------------------------------------------------

namespace {

enum class ChannelNavRowKind : int {
    GroupHeader = 0,
    TabItem = 1,
    Divider = 2,
    DangerAction = 3,
};

struct ChannelNavEntry {
    ChannelNavRowKind kind = ChannelNavRowKind::TabItem;
    QString label;
    ChannelSettingsTab tab = ChannelSettingsTab::Overview;
};

class ChannelSettingsNavModel final : public QAbstractListModel {
public:
    explicit ChannelSettingsNavModel(std::vector<ChannelNavEntry> entries, QObject *parent = nullptr)
        : QAbstractListModel(parent), _entries(std::move(entries)) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_entries.size());
    }

    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_entries.size())) {
            return Qt::NoItemFlags;
        }
        const auto k = _entries[static_cast<size_t>(idx.row())].kind;
        if (k == ChannelNavRowKind::GroupHeader || k == ChannelNavRowKind::Divider) {
            return Qt::NoItemFlags;
        }
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_entries.size())) return {};
        const auto &e = _entries[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return e.label;
        if (role == Qt::UserRole + 1) return static_cast<int>(e.kind);
        if (role == Qt::UserRole + 2) return static_cast<int>(e.tab);
        return {};
    }

    void setActiveTab(ChannelSettingsTab tab) {
        _activeTab = tab;
        if (!_entries.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_entries.size()) - 1, 0));
        }
    }

    ChannelSettingsTab activeTab() const noexcept { return _activeTab; }

    int rowForTab(ChannelSettingsTab tab) const {
        for (size_t i = 0; i < _entries.size(); ++i) {
            if (_entries[i].kind == ChannelNavRowKind::TabItem && _entries[i].tab == tab) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const ChannelNavEntry *entryAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_entries.size())) return nullptr;
        return &_entries[static_cast<size_t>(row)];
    }

private:
    std::vector<ChannelNavEntry> _entries;
    ChannelSettingsTab _activeTab = ChannelSettingsTab::Overview;
};

class ChannelSettingsNavDelegate final : public QStyledItemDelegate {
public:
    explicit ChannelSettingsNavDelegate(ChannelSettingsNavModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        const auto kind = static_cast<ChannelNavRowKind>(idx.data(Qt::UserRole + 1).toInt());
        if (kind == ChannelNavRowKind::GroupHeader) {
            return QSize(opt.rect.width(), idx.row() == 0 ? 26 : 38);
        }
        if (kind == ChannelNavRowKind::Divider) return QSize(opt.rect.width(), 16);
        return QSize(opt.rect.width(), 36);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto pal = ChannelUi::resolvePalette();
        const auto kind = static_cast<ChannelNavRowKind>(idx.data(Qt::UserRole + 1).toInt());
        const QString text = idx.data(Qt::DisplayRole).toString();
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        if (kind == ChannelNavRowKind::GroupHeader) {
            if (idx.row() > 0) {
                p->setPen(QPen(pal.borderSubtle, 1.0));
                const int divY = opt.rect.top() + 7;
                p->drawLine(opt.rect.left() + 8, divY, opt.rect.right() - 8, divY);
            }
            p->setFont(ChannelUi::pixelFont(11, QFont::Bold));
            p->setPen(Style::withOpacity(pal.textMuted, 0.88));
            const QRect headerRect(
                opt.rect.left() + 8,
                opt.rect.bottom() - 20,
                std::max(0, opt.rect.width() - 16),
                18);
            p->drawText(headerRect, Qt::AlignVCenter | Qt::AlignLeft, text);
            p->restore();
            return;
        }
        if (kind == ChannelNavRowKind::Divider) {
            p->setPen(QPen(pal.borderSubtle, 1.0));
            const int y = opt.rect.center().y();
            p->drawLine(opt.rect.left() + 8, y, opt.rect.right() - 8, y);
            p->restore();
            return;
        }

        const QRect pill = opt.rect.adjusted(8, 2, -4, -2);
        const bool active = (kind == ChannelNavRowKind::TabItem) &&
            (static_cast<ChannelSettingsTab>(idx.data(Qt::UserRole + 2).toInt()) == _model->activeTab());
        if (active || hovered) {
            p->setPen(Qt::NoPen);
            if (kind == ChannelNavRowKind::DangerAction) {
                p->setBrush(pal.dangerSoft);
            } else {
                p->setBrush(active ? pal.limeSoft : pal.hoverBg);
            }
            p->drawRoundedRect(QRectF(pill), 8.0, 8.0);
        }
        if (active) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.lime);
            const QRectF bar(pill.left() + 3.0, pill.center().y() - 8.0, 3.5, 16.0);
            p->drawRoundedRect(bar, 1.75, 1.75);
        }

        p->setFont(ChannelUi::pixelFont(13, active ? QFont::DemiBold : QFont::Medium));
        if (kind == ChannelNavRowKind::DangerAction) {
            p->setPen(pal.danger);
        } else {
            p->setPen(active ? pal.lime : pal.textPrimary);
        }
        p->drawText(pill.adjusted(12, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        p->restore();
    }

private:
    ChannelSettingsNavModel *_model = nullptr;
};

struct PermTargetItem {
    QString targetType; // "everyone" | "role" | "member"
    QString targetId;
    QString label;
    QString accentHex;
    bool removable = false;

    bool operator==(const PermTargetItem &) const = default;
};

class ChannelPermTargetModel final : public QAbstractListModel {
public:
    explicit ChannelPermTargetModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_items.size());
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_items.size())) return {};
        const auto &e = _items[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) return e.label;
        if (role == Qt::UserRole + 1) return e.targetType;
        if (role == Qt::UserRole + 2) return e.targetId;
        if (role == Qt::UserRole + 3) return e.accentHex;
        if (role == Qt::UserRole + 4) return e.removable;
        return {};
    }

    int rowForTarget(const QString &type, const QString &id) const {
        for (size_t i = 0; i < _items.size(); ++i) {
            if (_items[i].targetType == type && _items[i].targetId == id) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void setItems(std::vector<PermTargetItem> items) {
        if (_items == items) {
            return;
        }
        const int oldSize = static_cast<int>(_items.size());
        const int newSize = static_cast<int>(items.size());
        const int common = std::min(oldSize, newSize);

        int firstChanged = -1;
        int lastChanged = -1;
        for (int i = 0; i < common; ++i) {
            if (!(_items[static_cast<size_t>(i)] == items[static_cast<size_t>(i)])) {
                _items[static_cast<size_t>(i)] = items[static_cast<size_t>(i)];
                if (firstChanged < 0) {
                    firstChanged = i;
                }
                lastChanged = i;
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        if (newSize > oldSize) {
            beginInsertRows(QModelIndex(), oldSize, newSize - 1);
            _items.reserve(static_cast<size_t>(newSize));
            for (int i = oldSize; i < newSize; ++i) {
                _items.push_back(std::move(items[static_cast<size_t>(i)]));
            }
            endInsertRows();
        } else if (newSize < oldSize) {
            beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
            _items.resize(static_cast<size_t>(newSize));
            endRemoveRows();
        }
    }

    void setActiveTarget(const QString &type, const QString &id) {
        _activeType = type;
        _activeId = id;
        if (!_items.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_items.size()) - 1, 0));
        }
    }

    bool isActive(int row) const {
        if (row < 0 || row >= static_cast<int>(_items.size())) return false;
        const auto &e = _items[static_cast<size_t>(row)];
        return e.targetType == _activeType && e.targetId == _activeId;
    }

    const PermTargetItem *itemAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_items.size())) return nullptr;
        return &_items[static_cast<size_t>(row)];
    }

private:
    std::vector<PermTargetItem> _items;
    QString _activeType = QStringLiteral("everyone");
    QString _activeId = QStringLiteral("everyone");
};

class ChannelPermTargetDelegate final : public QStyledItemDelegate {
public:
    explicit ChannelPermTargetDelegate(ChannelPermTargetModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model) {}

    std::function<void(const QString &targetType, const QString &targetId)> onRemoveTarget;

    static QRect removeBtnRect(const QRect &itemRect) {
        const QRect pill = itemRect.adjusted(0, 2, -2, -2);
        return QRect(pill.right() - 22, pill.center().y() - 9, 18, 18);
    }

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override {
        return QSize(opt.rect.width(), 34);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto pal = ChannelUi::resolvePalette();
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
        const bool active = _model->isActive(idx.row());
        const bool hovered = (opt.state & QStyle::State_MouseOver) != 0;
        const bool removable = idx.data(Qt::UserRole + 4).toBool();
        const QString hex = idx.data(Qt::UserRole + 3).toString();
        const QString label = idx.data(Qt::DisplayRole).toString();
        const QRect pill = opt.rect.adjusted(0, 2, -2, -2);

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        if (active || hovered) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? pal.selectedBg : pal.hoverBg);
            p->drawRoundedRect(QRectF(pill), 6.0, 6.0);
        }

        int textLeft = pill.left() + 10;
        if (!hex.isEmpty()) {
            p->setPen(Qt::NoPen);
            p->setBrush(ChannelUi::parseHexColor(hex, pal.accent));
            p->drawEllipse(QRectF(textLeft, pill.center().y() - 4.0, 8.0, 8.0));
            textLeft += 14;
        }

        int textRight = pill.right() - 8;
        if (removable && hovered) {
            const QRect rmR = removeBtnRect(opt.rect);
            const QPixmap &cross = _icons.pixmap(ChannelUi::Glyph::CloseCross, 10, pal.textMuted, dpr);
            p->drawPixmap(rmR.center().x() - 5, rmR.center().y() - 5, cross);
            textRight = rmR.left() - 4;
        }

        p->setFont(ChannelUi::pixelFont(12, active ? QFont::DemiBold : QFont::Medium));
        p->setPen(active ? pal.textPrimary : pal.textSecondary);
        const QFontMetrics fm(p->font());
        p->drawText(
            QRect(textLeft, pill.top(), std::max(0, textRight - textLeft), pill.height()),
            Qt::AlignVCenter | Qt::AlignLeft,
            fm.elidedText(label, Qt::ElideRight, std::max(0, textRight - textLeft)));
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !idx.isValid() || !_model) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton && idx.data(Qt::UserRole + 4).toBool()) {
                if (removeBtnRect(opt.rect).contains(me->pos())) {
                    if (onRemoveTarget) {
                        onRemoveTarget(
                            idx.data(Qt::UserRole + 1).toString(),
                            idx.data(Qt::UserRole + 2).toString());
                    }
                    return true;
                }
            }
        }
        return false;
    }

private:
    ChannelPermTargetModel *_model = nullptr;
    mutable ChannelUi::IconBank _icons;
};

enum class PermTriState : int {
    Deny = -1,
    Inherit = 0,
    Allow = 1,
};

struct ChannelPermRow {
    bool isSectionHeader = false;
    QString title;
    QString description;
    qint64 permMask = 0;
};

class ChannelPermItemsModel final : public QAbstractListModel {
public:
    explicit ChannelPermItemsModel(bool isCategory, QObject *parent = nullptr)
        : QAbstractListModel(parent) {
        buildRows(isCategory);
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_rows.size());
    }

    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_rows.size())) {
            return Qt::NoItemFlags;
        }
        if (_rows[static_cast<size_t>(idx.row())].isSectionHeader) {
            return Qt::NoItemFlags;
        }
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    QVariant data(const QModelIndex &idx, int role = Qt::DisplayRole) const override {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= static_cast<int>(_rows.size())) return {};
        const auto &r = _rows[static_cast<size_t>(idx.row())];
        if (role == Qt::DisplayRole) return r.title;
        if (role == Qt::AccessibleTextRole) {
            if (r.isSectionHeader) return r.title;
            const auto st = triStateForMask(r.permMask);
            const QString stateTxt = st == PermTriState::Allow
                ? QCoreApplication::translate("MeetingUI", "Allow")
                : (st == PermTriState::Deny
                       ? QCoreApplication::translate("MeetingUI", "Deny")
                       : QCoreApplication::translate("MeetingUI", "Inherit"));
            return QStringLiteral("%1 (%2)").arg(r.title, stateTxt);
        }
        if (role == Qt::UserRole + 1) return r.isSectionHeader;
        if (role == Qt::UserRole + 2) return r.description;
        if (role == Qt::UserRole + 3) return static_cast<qlonglong>(r.permMask);
        if (role == Qt::UserRole + 4) return static_cast<int>(triStateForMask(r.permMask));
        return {};
    }

    void setTargetBitmasks(qint64 allowMask, qint64 denyMask, bool readOnly) {
        _allowMask = allowMask;
        _denyMask = denyMask;
        _readOnly = readOnly;
        if (!_rows.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_rows.size()) - 1, 0));
        }
    }

    bool isReadOnly() const noexcept { return _readOnly; }
    qint64 allowMask() const noexcept { return _allowMask; }
    qint64 denyMask() const noexcept { return _denyMask; }

    PermTriState triStateForMask(qint64 mask) const noexcept {
        if (mask == 0) return PermTriState::Inherit;
        if ((_allowMask & mask) == mask) return PermTriState::Allow;
        if ((_denyMask & mask) != 0) return PermTriState::Deny;
        return PermTriState::Inherit;
    }

    bool setRowTriState(int row, PermTriState nextState) {
        if (_readOnly || row < 0 || row >= static_cast<int>(_rows.size())) return false;
        const auto &r = _rows[static_cast<size_t>(row)];
        if (r.isSectionHeader || r.permMask == 0) return false;
        if (triStateForMask(r.permMask) == nextState) return false;
        switch (nextState) {
        case PermTriState::Allow:
            _allowMask |= r.permMask;
            _denyMask &= ~r.permMask;
            break;
        case PermTriState::Deny:
            _denyMask |= r.permMask;
            _allowMask &= ~r.permMask;
            break;
        case PermTriState::Inherit:
        default:
            _allowMask &= ~r.permMask;
            _denyMask &= ~r.permMask;
            break;
        }
        const QModelIndex idx = index(row, 0);
        emit dataChanged(idx, idx);
        return true;
    }

    const ChannelPermRow *rowAt(int row) const {
        if (row < 0 || row >= static_cast<int>(_rows.size())) return nullptr;
        return &_rows[static_cast<size_t>(row)];
    }

private:
    void buildRows(bool isCategory) {
        using namespace OpenMeeting;
        const qint64 manageChMask = GuildPerm::ManageTextCh | GuildPerm::ManageVoiceCh;
        _rows = {
            // 1. General Permissions
            {true, QCoreApplication::translate("MeetingUI", "General Permissions"), QString(), 0},
            {false,
             QCoreApplication::translate("MeetingUI", "Create Invite"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can create invite links."),
             GuildPerm::CreateInvite},
            {false,
             QCoreApplication::translate("MeetingUI", "Channel Management"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can create new channels and edit or delete existing channels (and categories)."),
             manageChMask},
            {false,
             QCoreApplication::translate("MeetingUI", "Manage Permissions"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can modify channel permissions."),
             GuildPerm::ManageRoles},
            {false,
             isCategory ? QCoreApplication::translate("MeetingUI", "Category Visible")
                        : QCoreApplication::translate("MeetingUI", "Channel Visible"),
             isCategory ? QCoreApplication::translate("MeetingUI", "Members with this permission can see this category.")
                        : QCoreApplication::translate("MeetingUI", "Members with this permission can see this channel."),
             GuildPerm::View},

            // 2. Text Permissions
            {true, QCoreApplication::translate("MeetingUI", "Text Permissions"), QString(), 0},
            {false,
             QCoreApplication::translate("MeetingUI", "Send Messages & Posts"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can send messages in text channels and publish posts."),
             GuildPerm::SendMsg},
            {false,
             QCoreApplication::translate("MeetingUI", "Manage Content"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can manage content sent by other members in text channels."),
             GuildPerm::ManageMsg},
            {false,
             QCoreApplication::translate("MeetingUI", "Upload Files"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can upload files (including images)."),
             GuildPerm::UploadFiles},
            {false,
             QCoreApplication::translate("MeetingUI", "Mention @everyone, @online and All Roles"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can mention @everyone or @online to notify all members in this channel."),
             GuildPerm::MentionEveryone},
            {false,
             QCoreApplication::translate("MeetingUI", "Add Reactions"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can add emoji reactions to messages."),
             GuildPerm::AddReactions},
            {false,
             QCoreApplication::translate("MeetingUI", "Reply to Posts"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can reply to posts in post channels."),
             GuildPerm::ReplyPosts},

            // 3. Voice Permissions
            {true, QCoreApplication::translate("MeetingUI", "Voice Permissions"), QString(), 0},
            {false,
             QCoreApplication::translate("MeetingUI", "Voice Connect"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can connect to voice channels."),
             GuildPerm::ConnectVoice},
            {false,
             QCoreApplication::translate("MeetingUI", "Passive Voice Connect"),
             QCoreApplication::translate("MeetingUI", "Members without Voice Connect permission can still be invited or moved into a voice channel."),
             GuildPerm::PassiveConnectVoice},
            {false,
             QCoreApplication::translate("MeetingUI", "Speak"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can speak in voice channels."),
             GuildPerm::SpeakVoice},
            {false,
             QCoreApplication::translate("MeetingUI", "Play Soundtrack"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can play music accompaniment in voice channels."),
             GuildPerm::PlaySoundtrack},
            {false,
             QCoreApplication::translate("MeetingUI", "Voice Management"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can adjust speaking mode, move members between channels, and kick members from voice."),
             GuildPerm::KickVoice},
            {false,
             QCoreApplication::translate("MeetingUI", "Server Deafen"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can restrict other members from hearing voice audio in the server."),
             GuildPerm::ServerDeafenMembers},
            {false,
             QCoreApplication::translate("MeetingUI", "Server Mute"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can restrict other members from speaking or playing audio in voice channels."),
             GuildPerm::ServerMuteMembers},
            {false,
             QCoreApplication::translate("MeetingUI", "Use Voice Activity"),
             QCoreApplication::translate("MeetingUI", "Members without this permission must use Push-to-Talk in this channel."),
             GuildPerm::UseVoiceActivity},
            {false,
             QCoreApplication::translate("MeetingUI", "Screen Share"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can share their screen with others in the channel."),
             GuildPerm::ShareScreen},
            {false,
             QCoreApplication::translate("MeetingUI", "Start Recording"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can start recording in the channel."),
             GuildPerm::StartRecording},
            {false,
             QCoreApplication::translate("MeetingUI", "Start Team Up"),
             QCoreApplication::translate("MeetingUI", "Members with this permission can start team-up sessions in the channel."),
             GuildPerm::StartTeamUp},
        };
    }

    std::vector<ChannelPermRow> _rows;
    qint64 _allowMask = 0;
    qint64 _denyMask = 0;
    bool _readOnly = false;
};

class ChannelPermItemsDelegate final : public QStyledItemDelegate {
public:
    ChannelPermItemsDelegate(ChannelPermItemsModel *model, QListView *view, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), _model(model), _view(view) {}

    std::function<void(int row, PermTriState nextState)> onStateSelected;

    static constexpr int kToggleWidth = 96;
    static constexpr int kToggleHeight = 30;

    static QRect triToggleRect(const QRect &itemRect) {
        return QRect(
            itemRect.right() - kToggleWidth - 10,
            itemRect.top() + 14,
            kToggleWidth,
            kToggleHeight);
    }

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        const int availW = (_view && _view->viewport() && _view->viewport()->width() > 160)
            ? _view->viewport()->width()
            : std::max(opt.rect.width(), 380);
        if (idx.data(Qt::UserRole + 1).toBool()) {
            return QSize(availW, idx.row() == 0 ? 32 : 44);
        }
        const QString desc = idx.data(Qt::UserRole + 2).toString();
        const int textW = std::max(140, availW - kToggleWidth - 36);
        const QFontMetrics dfm(ChannelUi::pixelFont(12, QFont::Normal));
        const int descH = dfm.boundingRect(QRect(0, 0, textW, 200), Qt::TextWordWrap, desc).height();
        return QSize(availW, std::max(64, 34 + descH + 16));
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        if (!p || !idx.isValid() || !_model) return;
        const auto pal = ChannelUi::resolvePalette();
        const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
        const bool isHeader = idx.data(Qt::UserRole + 1).toBool();

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        if (isHeader) {
            p->setFont(ChannelUi::pixelFont(14, QFont::Bold));
            p->setPen(pal.textPrimary);
            p->drawText(
                opt.rect.adjusted(6, idx.row() == 0 ? 2 : 14, -8, -4),
                Qt::AlignBottom | Qt::AlignLeft,
                idx.data(Qt::DisplayRole).toString());
            p->restore();
            return;
        }

        const QRect r = opt.rect;
        const QRect toggleR = triToggleRect(r);
        const int textLeft = r.left() + 6;
        const int textW = std::max(80, toggleR.left() - 18 - textLeft);

        // Title
        p->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        p->setPen(pal.textPrimary);
        p->drawText(
            QRect(textLeft, r.top() + 10, textW, 20),
            Qt::AlignVCenter | Qt::AlignLeft,
            idx.data(Qt::DisplayRole).toString());

        // Wrapped description
        p->setFont(ChannelUi::pixelFont(12, QFont::Normal));
        p->setPen(pal.textMuted);
        p->drawText(
            QRect(textLeft, r.top() + 33, textW, std::max(18, r.height() - 42)),
            Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap,
            idx.data(Qt::UserRole + 2).toString());

        // Tri-state [ ✕ | ／ | ✓ ] segmented pill (matching KOOK Screenshots 2 & 3)
        const auto curState = static_cast<PermTriState>(idx.data(Qt::UserRole + 4).toInt());
        const int segW = kToggleWidth / 3;
        const QRect denyR(toggleR.left(), toggleR.top(), segW, kToggleHeight);
        const QRect inhR(toggleR.left() + segW, toggleR.top(), segW, kToggleHeight);
        const QRect allowR(toggleR.left() + segW * 2, toggleR.top(), kToggleWidth - segW * 2, kToggleHeight);

        const QColor shellBg = pal.dark ? QColor(22, 24, 28, 220) : QColor(235, 240, 245, 235);
        p->setPen(QPen(pal.border, 1.0));
        p->setBrush(shellBg);
        p->drawRoundedRect(QRectF(toggleR), 6.0, 6.0);

        auto paintSeg = [&](const QRect &seg, bool active, const QColor &activeBg, ChannelUi::Glyph g, const QColor &inactiveFg, bool roundLeft, bool roundRight) {
            if (active) {
                QPainterPath path;
                const QRectF sf = QRectF(seg).adjusted(0.5, 0.5, -0.5, -0.5);
                if (roundLeft || roundRight) {
                    const qreal rad = 5.5;
                    path.moveTo(roundLeft ? sf.left() + rad : sf.left(), sf.top());
                    path.lineTo(roundRight ? sf.right() - rad : sf.right(), sf.top());
                    if (roundRight) path.quadTo(sf.right(), sf.top(), sf.right(), sf.top() + rad);
                    path.lineTo(sf.right(), roundRight ? sf.bottom() - rad : sf.bottom());
                    if (roundRight) path.quadTo(sf.right(), sf.bottom(), sf.right() - rad, sf.bottom());
                    path.lineTo(roundLeft ? sf.left() + rad : sf.left(), sf.bottom());
                    if (roundLeft) path.quadTo(sf.left(), sf.bottom(), sf.left(), sf.bottom() - rad);
                    path.lineTo(sf.left(), roundLeft ? sf.top() + rad : sf.top());
                    if (roundLeft) path.quadTo(sf.left(), sf.top(), sf.left() + rad, sf.top());
                    path.closeSubpath();
                } else {
                    path.addRect(sf);
                }
                p->fillPath(path, activeBg);
            }
            const QPixmap &pix = _icons.pixmap(g, 13, active ? Qt::white : inactiveFg, dpr);
            p->drawPixmap(seg.center().x() - 6, seg.center().y() - 6, pix);
        };

        const QColor inheritBg = pal.dark ? QColor(110, 115, 123) : QColor(138, 146, 158);
        const QColor allowBg = pal.dark ? QColor(59, 165, 93) : pal.lime;
        const QColor allowFg = pal.dark ? QColor(88, 200, 120) : pal.lime;
        paintSeg(denyR, curState == PermTriState::Deny, pal.danger, ChannelUi::Glyph::CloseCross, pal.danger, true, false);
        paintSeg(inhR, curState == PermTriState::Inherit, inheritBg, ChannelUi::Glyph::SlashLine, pal.textMuted, false, false);
        paintSeg(allowR, curState == PermTriState::Allow, allowBg, ChannelUi::Glyph::CheckMark, allowFg, false, true);

        // Segment hairline dividers
        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->drawLine(inhR.left(), toggleR.top() + 2, inhR.left(), toggleR.bottom() - 2);
        p->drawLine(allowR.left(), toggleR.top() + 2, allowR.left(), toggleR.bottom() - 2);

        // Bottom row divider
        p->setPen(QPen(pal.borderSubtle, 1.0));
        p->drawLine(textLeft, r.bottom(), toggleR.right(), r.bottom());

        if ((opt.state & QStyle::State_HasFocus) != 0) {
            Style::Primitives::drawFocusRing(*p, QRectF(r.adjusted(2, 2, -2, -2)), 6.0, pal.lime);
        }
        p->restore();
    }

    bool editorEvent(QEvent *ev, QAbstractItemModel *, const QStyleOptionViewItem &opt, const QModelIndex &idx) override {
        if (!ev || !idx.isValid() || !_model || _model->isReadOnly()) return false;
        if (idx.data(Qt::UserRole + 1).toBool()) return false;
        if (ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                const QRect toggleR = triToggleRect(opt.rect);
                if (toggleR.contains(me->pos())) {
                    const int segW = kToggleWidth / 3;
                    const int relX = me->pos().x() - toggleR.left();
                    PermTriState nextState = PermTriState::Inherit;
                    if (relX < segW) {
                        nextState = PermTriState::Deny;
                    } else if (relX >= segW * 2) {
                        nextState = PermTriState::Allow;
                    }
                    if (onStateSelected) {
                        onStateSelected(idx.row(), nextState);
                    }
                    return true;
                }
            }
        }
        return false;
    }

private:
    ChannelPermItemsModel *_model = nullptr;
    QListView *_view = nullptr;
    mutable ChannelUi::IconBank _icons;
};

} // namespace

ChannelSettingsDialog::ChannelSettingsDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        const QString &channelId,
        int initialTab,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(860, 600);
          opts.resizable = true;
          return opts;
      }())
    , _guildCatalog(guildCatalog)
    , _guildId(guildId)
    , _channelId(channelId) {
    setObjectName(QStringLiteral("channelChannelSettingsDialog"));
    setMinimumSize(740, 500);

    const auto chOpt = _guildCatalog ? _guildCatalog->findChannel(guildId, channelId) : std::nullopt;
    if (chOpt) {
        _channelKind = chOpt->kind;
        _isCategory = chOpt->isCategory();
        _isVoice = chOpt->isVoice();
        _initiallyLocked = chOpt->locked;
        _workingOverwrites = chOpt->overwrites;
    }
    if (_guildCatalog) {
        const qint64 manageFlag = _isVoice
            ? OpenMeeting::GuildPerm::ManageVoiceCh
            : OpenMeeting::GuildPerm::ManageTextCh;
        _canManageGeneral = _isCategory
            ? (_guildCatalog->hasChannelPermission(guildId, channelId, OpenMeeting::GuildPerm::ManageTextCh) ||
               _guildCatalog->hasChannelPermission(guildId, channelId, OpenMeeting::GuildPerm::ManageVoiceCh))
            : _guildCatalog->hasChannelPermission(guildId, channelId, manageFlag);
        _canManagePerms = _canManageGeneral ||
            _guildCatalog->hasChannelPermission(guildId, channelId, OpenMeeting::GuildPerm::ManageRoles);
        _canDelete = _canManageGeneral;
        _guildCatalog->refreshGuildMembers(guildId);
    }

    const QString chTitle = chOpt ? chOpt->name : QString();
    setDialogTitle(_isCategory
        ? QCoreApplication::translate("MeetingUI", "Edit Category · %1").arg(chTitle)
        : QCoreApplication::translate("MeetingUI", "Edit Channel · %1").arg(chTitle));

    auto *lay = contentLayout();
    lay->setContentsMargins(16, 10, 16, 10);
    lay->setSpacing(0);

    auto *bodyRow = new QHBoxLayout();
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(16);

    // 100% MVD Left Navigation (matching Screenshots 1 & 2)
    std::vector<ChannelNavEntry> navEntries;
    navEntries.push_back({ChannelNavRowKind::GroupHeader, QCoreApplication::translate("MeetingUI", "Basic Settings"), ChannelSettingsTab::Overview});
    if (_canManageGeneral) {
        navEntries.push_back({ChannelNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Overview"), ChannelSettingsTab::Overview});
    }
    if (_canManagePerms) {
        navEntries.push_back({ChannelNavRowKind::TabItem, QCoreApplication::translate("MeetingUI", "Role Permissions"), ChannelSettingsTab::Permissions});
    }
    if (_canDelete) {
        navEntries.push_back({ChannelNavRowKind::Divider, QString(), ChannelSettingsTab::Overview});
        navEntries.push_back({
            ChannelNavRowKind::DangerAction,
            _isCategory ? QCoreApplication::translate("MeetingUI", "Delete Category")
                        : QCoreApplication::translate("MeetingUI", "Delete Channel"),
            ChannelSettingsTab::Overview,
        });
    }

    _navView = new QListView(contentWidget());
    _navView->setObjectName(QStringLiteral("channelSettingsNavView"));
    _navView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Settings Navigation"));
    _navView->setFixedWidth(164);
    _navView->setFrameShape(QFrame::NoFrame);
    _navView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _navView->setSelectionMode(QAbstractItemView::SingleSelection);
    _navView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _navView->setMouseTracking(true);
    _navView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_navView, Style::SurfaceRole::ContentTransparent);
    _navView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_navView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *navModel = new ChannelSettingsNavModel(std::move(navEntries), _navView);
    auto *navDel = new ChannelSettingsNavDelegate(navModel, _navView);
    _navView->setModel(navModel);
    _navView->setItemDelegate(navDel);

    auto handleNav = [this, navModel](const QModelIndex &idx) {
        if (!idx.isValid()) return;
        const auto *entry = navModel->entryAt(idx.row());
        if (!entry) return;
        if (entry->kind == ChannelNavRowKind::DangerAction) {
            confirmDeleteChannelOrCategory();
            return;
        }
        if (entry->kind == ChannelNavRowKind::TabItem) {
            selectTab(entry->tab);
        }
    };
    connect(_navView, &QListView::clicked, this, handleNav);
    connect(_navView, &QListView::activated, this, handleNav);
    bodyRow->addWidget(_navView, 0);

    auto *sep = new QFrame(contentWidget());
    sep->setFrameShape(QFrame::VLine);
    sep->setFixedWidth(1);
    sep->setObjectName(QStringLiteral("channelSettingsNavDivider"));
    bodyRow->addWidget(sep, 0);

    _stack = new QStackedWidget(contentWidget());
    auto registerPage = [&](ChannelSettingsTab tab, QWidget *page) {
        const int idx = _stack->addWidget(page);
        _tabToPageIndex.insert(static_cast<int>(tab), idx);
    };
    if (_canManageGeneral) {
        registerPage(ChannelSettingsTab::Overview, buildOverviewPage());
    }
    if (_canManagePerms) {
        registerPage(ChannelSettingsTab::Permissions, buildPermissionsPage());
    }

    bodyRow->addWidget(_stack, 1);
    lay->addLayout(bodyRow, 1);

    auto *doneBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Done"), Style::ControlRole::Primary, true);
    connect(doneBtn, &QPushButton::clicked, this, [this] {
        if (_canManageGeneral && isOverviewDirty()) {
            saveOverviewChanges(/*closeOnSuccess=*/true);
            return;
        }
        accept();
    });

    if (_guildCatalog) {
        connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildUpdated,
                this, [this](const QString &gId) {
                    if (gId != _guildId) return;
                    if (!_guildCatalog->findChannel(_guildId, _channelId)) {
                        accept();
                        return;
                    }
                    syncFromCatalog();
                });
        connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildMembersChanged,
                this, [this](const QString &gId) {
                    if (gId == _guildId) syncFromCatalog();
                });
    }

    auto targetTab = static_cast<ChannelSettingsTab>(initialTab);
    if (!_tabToPageIndex.contains(static_cast<int>(targetTab))) {
        targetTab = _canManageGeneral ? ChannelSettingsTab::Overview : ChannelSettingsTab::Permissions;
    }
    syncFromCatalog();
    selectTab(targetTab);
    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
}

QWidget *ChannelSettingsDialog::buildOverviewPage() {
    auto *scroll = new QScrollArea(_stack);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setAutoFillBackground(false);
    Style::setSurfaceRole(*scroll, Style::SurfaceRole::ContentTransparent);
    scroll->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*scroll->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *page = new QWidget(scroll);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 8, 12);
    lay->setSpacing(14);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Overview"), page);
    title->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    lay->addWidget(title);

    auto *secTitle = new QLabel(QCoreApplication::translate("MeetingUI", "General Settings"), page);
    secTitle->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    lay->addWidget(secTitle);

    _generalCard = new QFrame(page);
    _generalCard->setObjectName(QStringLiteral("channelSettingsGeneralCard"));
    auto *cardLay = new QVBoxLayout(_generalCard);
    cardLay->setContentsMargins(18, 16, 18, 16);
    cardLay->setSpacing(14);

    auto addCardDivider = [&](QVBoxLayout *parentLay) {
        auto *d = new QFrame(_generalCard);
        d->setFrameShape(QFrame::HLine);
        d->setFixedHeight(1);
        d->setObjectName(QStringLiteral("channelSettingsCardDivider"));
        parentLay->addWidget(d);
    };

    // Row 1: Category Name / Channel Name
    auto *nameRow = new QHBoxLayout();
    nameRow->setSpacing(16);
    auto *nameLbl = new QLabel(
        _isCategory ? QCoreApplication::translate("MeetingUI", "Category Name")
                    : QCoreApplication::translate("MeetingUI", "Channel Name"),
        _generalCard);
    nameLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    _nameEdit = new QLineEdit(_generalCard);
    _nameEdit->setAccessibleName(nameLbl->text());
    _nameEdit->setMaxLength(64);
    _nameEdit->setFixedHeight(36);
    _nameEdit->setMinimumWidth(260);
    nameRow->addWidget(nameLbl, 1, Qt::AlignVCenter);
    nameRow->addWidget(_nameEdit, 1, Qt::AlignVCenter);
    cardLay->addLayout(nameRow);

    if (_isCategory) {
        addCardDivider(cardLay);
        auto *colRow = new QHBoxLayout();
        colRow->setSpacing(16);
        auto *colTxt = new QVBoxLayout();
        colTxt->setSpacing(4);
        auto *colTitle = new QLabel(
            QCoreApplication::translate("MeetingUI", "Collapse Category by Default"),
            _generalCard);
        colTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
        auto *colDesc = new QLabel(
            QCoreApplication::translate("MeetingUI", "When enabled, this category will be collapsed by default for newly joined server members."),
            _generalCard);
        colDesc->setWordWrap(true);
        colDesc->setFont(ChannelUi::pixelFont(12, QFont::Normal));
        colDesc->setObjectName(QStringLiteral("channelSettingsMutedHint"));
        colTxt->addWidget(colTitle);
        colTxt->addWidget(colDesc);
        _defaultCollapsedSwitch = new ChannelToggleSwitch(_generalCard);
        _defaultCollapsedSwitch->setAccessibleName(colTitle->text());
        _defaultCollapsedSwitch->setAccessibleDescription(colDesc->text());
        colRow->addLayout(colTxt, 1);
        colRow->addWidget(_defaultCollapsedSwitch, 0, Qt::AlignVCenter);
        cardLay->addLayout(colRow);
    } else {
        addCardDivider(cardLay);
        auto *topicRow = new QHBoxLayout();
        topicRow->setSpacing(16);
        auto *topicLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Channel Topic"), _generalCard);
        topicLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
        _topicEdit = new QLineEdit(_generalCard);
        _topicEdit->setAccessibleName(topicLbl->text());
        _topicEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Add a topic or notice for this channel (optional)"));
        _topicEdit->setMaxLength(160);
        _topicEdit->setFixedHeight(36);
        _topicEdit->setMinimumWidth(260);
        topicRow->addWidget(topicLbl, 1, Qt::AlignVCenter);
        topicRow->addWidget(_topicEdit, 1, Qt::AlignVCenter);
        cardLay->addLayout(topicRow);

        if (_isVoice) {
            addCardDivider(cardLay);
            auto *capRow = new QHBoxLayout();
            capRow->setSpacing(16);
            auto *capCol = new QVBoxLayout();
            capCol->setSpacing(2);
            auto *capTitle = new QLabel(QCoreApplication::translate("MeetingUI", "User Limit"), _generalCard);
            capTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
            auto *capDesc = new QLabel(QCoreApplication::translate("MeetingUI", "0 means unlimited participants"), _generalCard);
            capDesc->setFont(ChannelUi::pixelFont(12, QFont::Normal));
            capDesc->setObjectName(QStringLiteral("channelSettingsMutedHint"));
            capCol->addWidget(capTitle);
            capCol->addWidget(capDesc);
            _userLimitSpin = new QSpinBox(_generalCard);
            _userLimitSpin->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel User Limit"));
            _userLimitSpin->setRange(0, 99);
            _userLimitSpin->setFixedHeight(36);
            _userLimitSpin->setMinimumWidth(140);
            capRow->addLayout(capCol, 1);
            capRow->addWidget(_userLimitSpin, 0, Qt::AlignVCenter);
            cardLay->addLayout(capRow);

            addCardDivider(cardLay);
            auto *bitRow = new QHBoxLayout();
            bitRow->setSpacing(16);
            auto *bitLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Audio Bitrate"), _generalCard);
            bitLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
            _bitrateCombo = createAccessibleComboBox(_generalCard);
            _bitrateCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel Audio Bitrate"));
            _bitrateCombo->setMinimumHeight(36);
            _bitrateCombo->setMinimumWidth(160);
            for (int kbps : {32, 64, 96, 128}) {
                _bitrateCombo->addItem(QStringLiteral("%1 kbps").arg(kbps), kbps);
            }
            bitRow->addWidget(bitLbl, 1, Qt::AlignVCenter);
            bitRow->addWidget(_bitrateCombo, 0, Qt::AlignVCenter);
            cardLay->addLayout(bitRow);

            addCardDivider(cardLay);
            auto *presenceRow = new QHBoxLayout();
            presenceRow->setSpacing(16);
            auto *presenceTxt = new QVBoxLayout();
            presenceTxt->setSpacing(4);
            auto *presenceTitle = new QLabel(
                QCoreApplication::translate("MeetingUI", "Expose Voice Presence to All Members"),
                _generalCard);
            presenceTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
            auto *presenceDesc = new QLabel(
                QCoreApplication::translate(
                    "MeetingUI",
                    "When enabled, participants and screen share titles remain visible to the entire server even if this voice channel is hidden from regular members."),
                _generalCard);
            presenceDesc->setWordWrap(true);
            presenceDesc->setFont(ChannelUi::pixelFont(12, QFont::Normal));
            presenceDesc->setObjectName(QStringLiteral("channelSettingsMutedHint"));
            presenceTxt->addWidget(presenceTitle);
            presenceTxt->addWidget(presenceDesc);
            _exposeVoicePresenceSwitch = new ChannelToggleSwitch(_generalCard);
            _exposeVoicePresenceSwitch->setAccessibleName(presenceTitle->text());
            _exposeVoicePresenceSwitch->setAccessibleDescription(presenceDesc->text());
            presenceRow->addLayout(presenceTxt, 1);
            presenceRow->addWidget(_exposeVoicePresenceSwitch, 0, Qt::AlignVCenter);
            cardLay->addLayout(presenceRow);
        }

        // Channel Lock + Password Row
        addCardDivider(cardLay);
        auto *lockRow = new QHBoxLayout();
        lockRow->setSpacing(16);
        auto *lockTxt = new QVBoxLayout();
        lockTxt->setSpacing(4);
        auto *lockTitle = new QLabel(QCoreApplication::translate("MeetingUI", "Lock Channel"), _generalCard);
        lockTitle->setFont(ChannelUi::pixelFont(13, QFont::Medium));
        auto *lockDesc = new QLabel(
            QCoreApplication::translate(
                "MeetingUI",
                "When enabled, regular members must enter a password to enter this channel. The server creator and administrators can enter directly without a password."),
            _generalCard);
        lockDesc->setWordWrap(true);
        lockDesc->setFont(ChannelUi::pixelFont(12, QFont::Normal));
        lockDesc->setObjectName(QStringLiteral("channelSettingsMutedHint"));
        lockTxt->addWidget(lockTitle);
        lockTxt->addWidget(lockDesc);
        _lockSwitch = new ChannelToggleSwitch(_generalCard);
        _lockSwitch->setAccessibleName(lockTitle->text());
        _lockSwitch->setAccessibleDescription(lockDesc->text());
        lockRow->addLayout(lockTxt, 1);
        lockRow->addWidget(_lockSwitch, 0, Qt::AlignVCenter);
        cardLay->addLayout(lockRow);

        _passwordRowHost = new QWidget(_generalCard);
        auto *pwdWrapLay = new QVBoxLayout(_passwordRowHost);
        pwdWrapLay->setContentsMargins(0, 0, 0, 0);
        pwdWrapLay->setSpacing(12);
        addCardDivider(pwdWrapLay);

        auto *pwdRow = new QHBoxLayout();
        pwdRow->setSpacing(10);
        auto *pwdLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Channel Password"), _passwordRowHost);
        pwdLbl->setFont(ChannelUi::pixelFont(13, QFont::Medium));
        _passwordEdit = new QLineEdit(_passwordRowHost);
        _passwordEdit->setAccessibleName(pwdLbl->text());
        _passwordEdit->setEchoMode(QLineEdit::Password);
        _passwordEdit->setMaxLength(64);
        _passwordEdit->setFixedHeight(36);
        _passwordEdit->setMinimumWidth(220);

        _togglePwdVisBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Show"), _passwordRowHost);
        _togglePwdVisBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Show or hide channel password"));
        _togglePwdVisBtn->setCursor(Qt::PointingHandCursor);
        _togglePwdVisBtn->setFixedHeight(36);
        Style::setControlRole(*_togglePwdVisBtn, Style::ControlRole::Secondary);
        connect(_togglePwdVisBtn, &QPushButton::clicked, this, [this] {
            if (!_passwordEdit || !_togglePwdVisBtn) return;
            const bool masked = (_passwordEdit->echoMode() == QLineEdit::Password);
            _passwordEdit->setEchoMode(masked ? QLineEdit::Normal : QLineEdit::Password);
            _togglePwdVisBtn->setText(masked
                ? QCoreApplication::translate("MeetingUI", "Hide")
                : QCoreApplication::translate("MeetingUI", "Show"));
        });

        pwdRow->addWidget(pwdLbl, 1, Qt::AlignVCenter);
        pwdRow->addWidget(_passwordEdit, 1, Qt::AlignVCenter);
        pwdRow->addWidget(_togglePwdVisBtn, 0, Qt::AlignVCenter);
        pwdWrapLay->addLayout(pwdRow);
        cardLay->addWidget(_passwordRowHost);

        connect(_lockSwitch, &QAbstractButton::toggled, this, [this](bool checked) {
            if (_passwordRowHost) _passwordRowHost->setVisible(checked);
            if (_passwordEdit && checked) {
                _passwordEdit->setPlaceholderText(_initiallyLocked
                    ? QCoreApplication::translate("MeetingUI", "Locked — leave blank to keep current password")
                    : QCoreApplication::translate("MeetingUI", "Enter a password to lock this channel"));
            }
        });
    }

    lay->addWidget(_generalCard);

    auto *saveRow = new QHBoxLayout();
    saveRow->setSpacing(10);
    _saveOverviewBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Save Changes"), page);
    _saveOverviewBtn->setAccessibleName(_saveOverviewBtn->text());
    _saveOverviewBtn->setCursor(Qt::PointingHandCursor);
    _saveOverviewBtn->setFixedHeight(34);
    Style::setControlRole(*_saveOverviewBtn, Style::ControlRole::Primary);
    connect(_saveOverviewBtn, &QPushButton::clicked, this, [this] {
        saveOverviewChanges(/*closeOnSuccess=*/false);
    });
    saveRow->addWidget(_saveOverviewBtn, 0);

    _overviewStatusLbl = new QLabel(page);
    _overviewStatusLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _overviewStatusLbl->hide();
    saveRow->addWidget(_overviewStatusLbl, 1, Qt::AlignVCenter);
    lay->addLayout(saveRow);
    lay->addStretch(1);

    scroll->setWidget(page);
    return scroll;
}

QWidget *ChannelSettingsDialog::buildPermissionsPage() {
    auto *page = new QWidget(_stack);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(12);

    auto *headRow = new QHBoxLayout();
    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "Role Permissions"), page);
    title->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    headRow->addWidget(title, 1);

    _permStatusLbl = new QLabel(page);
    _permStatusLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _permStatusLbl->hide();
    headRow->addWidget(_permStatusLbl, 0, Qt::AlignVCenter);
    lay->addLayout(headRow);

    // Outer card matching KOOK Screenshots 2 & 3 (Left target list + Right tri-state MVD permission list)
    _permOuterCard = new QFrame(page);
    _permOuterCard->setObjectName(QStringLiteral("channelSettingsPermOuterCard"));
    auto *cardLay = new QHBoxLayout(_permOuterCard);
    cardLay->setContentsMargins(16, 16, 12, 16);
    cardLay->setSpacing(16);

    // Inner-Left: Targets Column (100% MVD)
    auto *leftCol = new QVBoxLayout();
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->setSpacing(8);

    auto *subHeader = new QLabel(QCoreApplication::translate("MeetingUI", "Role Permissions"), _permOuterCard);
    subHeader->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    leftCol->addWidget(subHeader);

    _addTargetBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Add Role or Member  +"),
        _permOuterCard);
    _addTargetBtn->setObjectName(QStringLiteral("channelSettingsAddPermTargetBtn"));
    _addTargetBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Add Role or Member"));
    _addTargetBtn->setCursor(Qt::PointingHandCursor);
    _addTargetBtn->setFlat(true);
    _addTargetBtn->setFixedHeight(28);
    _addTargetBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    connect(_addTargetBtn, &QPushButton::clicked, this, &ChannelSettingsDialog::openAddPermissionTargetMenu);
    leftCol->addWidget(_addTargetBtn, 0, Qt::AlignLeft);

    _permTargetsView = new QListView(_permOuterCard);
    _permTargetsView->setObjectName(QStringLiteral("channelSettingsPermTargetsView"));
    _permTargetsView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Permission Targets List"));
    _permTargetsView->setFixedWidth(168);
    _permTargetsView->setFrameShape(QFrame::NoFrame);
    _permTargetsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _permTargetsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _permTargetsView->setSelectionMode(QAbstractItemView::SingleSelection);
    _permTargetsView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _permTargetsView->setMouseTracking(true);
    _permTargetsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_permTargetsView, Style::SurfaceRole::ContentTransparent);
    _permTargetsView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_permTargetsView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *tModel = new ChannelPermTargetModel(_permTargetsView);
    auto *tDel = new ChannelPermTargetDelegate(tModel, _permTargetsView);
    tDel->onRemoveTarget = [this](const QString &tType, const QString &tId) {
        _workingOverwrites.erase(
            std::remove_if(_workingOverwrites.begin(), _workingOverwrites.end(),
                           [&](const OpenMeeting::ChannelPermOverwrite &ov) {
                               return ov.targetType == tType && ov.targetId == tId;
                           }),
            _workingOverwrites.end());
        if (_selectedTargetType == tType && _selectedTargetId == tId) {
            _selectedTargetType = QStringLiteral("everyone");
            _selectedTargetId = QStringLiteral("everyone");
        }
        syncFromCatalog();
        saveOverwritesImmediate();
    };
    _permTargetsView->setModel(tModel);
    _permTargetsView->setItemDelegate(tDel);

    auto selectTarget = [this, tModel](const QModelIndex &idx) {
        if (!idx.isValid()) return;
        const auto *item = tModel->itemAt(idx.row());
        if (!item) return;
        _selectedTargetType = item->targetType;
        _selectedTargetId = item->targetId;
        tModel->setActiveTarget(_selectedTargetType, _selectedTargetId);
        if (_permItemsView) {
            if (auto *pModel = static_cast<ChannelPermItemsModel *>(_permItemsView->model())) {
                qint64 allow = 0;
                qint64 deny = 0;
                for (const auto &ov : _workingOverwrites) {
                    if (ov.targetType == _selectedTargetType && ov.targetId == _selectedTargetId) {
                        allow = ov.allow;
                        deny = ov.deny;
                        break;
                    }
                }
                pModel->setTargetBitmasks(allow, deny, !_canManagePerms);
            }
        }
    };
    connect(_permTargetsView, &QListView::clicked, this, selectTarget);
    connect(_permTargetsView, &QListView::activated, this, selectTarget);
    leftCol->addWidget(_permTargetsView, 1);

    cardLay->addLayout(leftCol, 0);

    // Inner-Right: 21-item Tri-State Permissions List (100% MVD)
    _permItemsView = new QListView(_permOuterCard);
    _permItemsView->setObjectName(QStringLiteral("channelSettingsPermItemsView"));
    _permItemsView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Permission Overrides List"));
    _permItemsView->setFrameShape(QFrame::NoFrame);
    _permItemsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _permItemsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _permItemsView->setSelectionMode(QAbstractItemView::NoSelection);
    _permItemsView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _permItemsView->setUniformItemSizes(false);
    _permItemsView->setMouseTracking(true);
    _permItemsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_permItemsView, Style::SurfaceRole::ContentTransparent);
    _permItemsView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*_permItemsView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *pModel = new ChannelPermItemsModel(_isCategory, _permItemsView);
    auto *pDel = new ChannelPermItemsDelegate(pModel, _permItemsView, _permItemsView);
    pDel->onStateSelected = [this, pModel](int row, PermTriState nextState) {
        if (!pModel->setRowTriState(row, nextState)) return;
        const qint64 nextAllow = pModel->allowMask();
        const qint64 nextDeny = pModel->denyMask();
        auto it = std::find_if(_workingOverwrites.begin(), _workingOverwrites.end(),
                               [&](const OpenMeeting::ChannelPermOverwrite &ov) {
                                   return ov.targetType == _selectedTargetType &&
                                       ov.targetId == _selectedTargetId;
                               });
        if (it != _workingOverwrites.end()) {
            it->allow = nextAllow;
            it->deny = nextDeny;
        } else {
            OpenMeeting::ChannelPermOverwrite ov;
            ov.targetType = _selectedTargetType;
            ov.targetId = _selectedTargetId;
            ov.allow = nextAllow;
            ov.deny = nextDeny;
            _workingOverwrites.push_back(std::move(ov));
        }
        saveOverwritesImmediate();
    };
    _permItemsView->setModel(pModel);
    _permItemsView->setItemDelegate(pDel);
    _permItemsView->installEventFilter(this);

    cardLay->addWidget(_permItemsView, 1);
    lay->addWidget(_permOuterCard, 1);
    return page;
}

bool ChannelSettingsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _permItemsView && _permItemsView && event && event->type() == QEvent::KeyPress && _canManagePerms) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat()) {
            const QModelIndex idx = _permItemsView->currentIndex();
            if (idx.isValid() && !idx.data(Qt::UserRole + 1).toBool()) {
                auto *pModel = static_cast<ChannelPermItemsModel *>(_permItemsView->model());
                const auto cur = static_cast<PermTriState>(idx.data(Qt::UserRole + 4).toInt());
                std::optional<PermTriState> next;
                if (ke->key() == Qt::Key_1) next = PermTriState::Deny;
                else if (ke->key() == Qt::Key_2) next = PermTriState::Inherit;
                else if (ke->key() == Qt::Key_3) next = PermTriState::Allow;
                else if (ke->key() == Qt::Key_Left) {
                    next = (cur == PermTriState::Allow) ? PermTriState::Inherit : PermTriState::Deny;
                } else if (ke->key() == Qt::Key_Right) {
                    next = (cur == PermTriState::Deny) ? PermTriState::Inherit : PermTriState::Allow;
                }
                if (next && pModel && pModel->setRowTriState(idx.row(), *next)) {
                    const qint64 nextAllow = pModel->allowMask();
                    const qint64 nextDeny = pModel->denyMask();
                    auto it = std::find_if(_workingOverwrites.begin(), _workingOverwrites.end(),
                                           [&](const OpenMeeting::ChannelPermOverwrite &ov) {
                                               return ov.targetType == _selectedTargetType &&
                                                   ov.targetId == _selectedTargetId;
                                           });
                    if (it != _workingOverwrites.end()) {
                        it->allow = nextAllow;
                        it->deny = nextDeny;
                    } else {
                        _workingOverwrites.push_back({_selectedTargetType, _selectedTargetId, nextAllow, nextDeny});
                    }
                    saveOverwritesImmediate();
                    return true;
                }
            }
        }
    }
    return AppDialog::eventFilter(watched, event);
}

void ChannelSettingsDialog::selectTab(ChannelSettingsTab tab) {
    if (!_stack || !_tabToPageIndex.contains(static_cast<int>(tab))) {
        return;
    }
    _currentTab = tab;
    _stack->setCurrentIndex(_tabToPageIndex.value(static_cast<int>(tab)));
    if (_navView) {
        if (auto *navModel = static_cast<ChannelSettingsNavModel *>(_navView->model())) {
            navModel->setActiveTab(tab);
            const int row = navModel->rowForTab(tab);
            if (row >= 0) {
                _navView->setCurrentIndex(navModel->index(row, 0));
            }
        }
        _navView->viewport()->update();
    }
}

bool ChannelSettingsDialog::isOverviewDirty() const {
    if (!_canManageGeneral) return false;
    if (_nameEdit && _nameEdit->text().trimmed() != _savedName) return true;
    if (_isCategory) {
        if (_defaultCollapsedSwitch && _defaultCollapsedSwitch->isChecked() != _savedDefaultCollapsed) return true;
        return false;
    }
    if (_topicEdit && _topicEdit->text().trimmed() != _savedTopic) return true;
    if (_isVoice) {
        if (_userLimitSpin && _userLimitSpin->value() != _savedUserLimit) return true;
        if (_bitrateCombo && _bitrateCombo->currentData().toInt() != _savedBitrateKbps) return true;
        if (_exposeVoicePresenceSwitch && _exposeVoicePresenceSwitch->isChecked() != _savedExposeVoicePresence) return true;
    }
    if (_lockSwitch && _lockSwitch->isChecked() != _initiallyLocked) return true;
    if (_lockSwitch && _lockSwitch->isChecked() && _passwordEdit && !_passwordEdit->text().trimmed().isEmpty()) {
        return true;
    }
    return false;
}

void ChannelSettingsDialog::syncFromCatalog() {
    if (!_guildCatalog) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    const auto chOpt = _guildCatalog->findChannel(_guildId, _channelId);
    if (!guildOpt || !chOpt) return;

    const auto &ch = *chOpt;
    setDialogTitle(_isCategory
        ? QCoreApplication::translate("MeetingUI", "Edit Category · %1").arg(ch.name)
        : QCoreApplication::translate("MeetingUI", "Edit Channel · %1").arg(ch.name));

    const bool wasDirty = !_savedName.isEmpty() && isOverviewDirty();
    _savedName = ch.name;
    _savedTopic = ch.topic;
    _savedUserLimit = ch.userLimit;
    _savedBitrateKbps = ch.bitrateKbps > 0 ? ch.bitrateKbps : 64;
    _savedDefaultCollapsed = ch.defaultCollapsed;
    _savedExposeVoicePresence = ch.exposeVoicePresence;
    _initiallyLocked = ch.locked;

    if (!wasDirty) {
        _syncingControls = true;
        if (_nameEdit) _nameEdit->setText(ch.name);
        if (_defaultCollapsedSwitch) _defaultCollapsedSwitch->setChecked(ch.defaultCollapsed);
        if (_topicEdit) _topicEdit->setText(ch.topic);
        if (_userLimitSpin) _userLimitSpin->setValue(ch.userLimit);
        if (_bitrateCombo) {
            const int bIdx = _bitrateCombo->findData(_savedBitrateKbps);
            _bitrateCombo->setCurrentIndex(bIdx >= 0 ? bIdx : 1);
        }
        if (_exposeVoicePresenceSwitch) {
            _exposeVoicePresenceSwitch->setChecked(ch.exposeVoicePresence);
        }
        if (_lockSwitch) {
            _lockSwitch->setChecked(ch.locked);
        }
        if (_passwordRowHost) {
            _passwordRowHost->setVisible(ch.locked);
        }
        if (_passwordEdit) {
            _passwordEdit->setPlaceholderText(ch.locked
                ? QCoreApplication::translate("MeetingUI", "Locked — leave blank to keep current password")
                : QCoreApplication::translate("MeetingUI", "Enter a password to lock this channel"));
        }
        _syncingControls = false;
    }

    // Merge server overwrites while preserving any freshly added zero-bit target currently selected
    for (const auto &srvOv : ch.overwrites) {
        auto it = std::find_if(_workingOverwrites.begin(), _workingOverwrites.end(),
                               [&](const OpenMeeting::ChannelPermOverwrite &local) {
                                   return local.targetType == srvOv.targetType && local.targetId == srvOv.targetId;
                               });
        if (it == _workingOverwrites.end()) {
            _workingOverwrites.push_back(srvOv);
        }
    }

    // Rebuild left MVD targets list
    if (_permTargetsView) {
        std::vector<PermTargetItem> targets;
        targets.push_back({
            QStringLiteral("everyone"),
            QStringLiteral("everyone"),
            QCoreApplication::translate("MeetingUI", "@everyone"),
            QString(),
            false,
        });

        QHash<QString, OpenMeeting::GuildRole> roleById;
        for (const auto &r : guildOpt->roles) {
            roleById.insert(r.roleId, r);
        }
        QHash<QString, OpenMeeting::GuildMember> memberById;
        for (const auto &m : _guildCatalog->membersForGuild(_guildId)) {
            memberById.insert(m.userId, m);
        }

        QSet<QString> seen;
        seen.insert(QStringLiteral("everyone:everyone"));
        for (const auto &ov : _workingOverwrites) {
            const QString key = ov.targetType + QLatin1Char(':') + ov.targetId;
            if (seen.contains(key)) continue;
            seen.insert(key);
            if (ov.targetType == QStringLiteral("role")) {
                const auto rit = roleById.constFind(ov.targetId);
                const QString name = rit != roleById.cend() ? rit->name : ov.targetId;
                const QString hex = rit != roleById.cend() ? rit->colorHex : QStringLiteral("#5C8AFF");
                targets.push_back({ov.targetType, ov.targetId, name, hex, true});
            } else if (ov.targetType == QStringLiteral("member")) {
                const auto mit = memberById.constFind(ov.targetId);
                const QString name = mit != memberById.cend() ? mit->displayName() : ov.targetId;
                const QString hex = mit != memberById.cend() ? mit->highestRoleColor : QStringLiteral("#94A3B8");
                targets.push_back({ov.targetType, ov.targetId, name, hex, true});
            }
        }

        auto *tModel = static_cast<ChannelPermTargetModel *>(_permTargetsView->model());
        tModel->setItems(std::move(targets));
        tModel->setActiveTarget(_selectedTargetType, _selectedTargetId);
        const int activeRow = tModel->rowForTarget(_selectedTargetType, _selectedTargetId);
        if (activeRow >= 0) {
            _permTargetsView->setCurrentIndex(tModel->index(activeRow, 0));
        }
    }

    if (_permItemsView) {
        auto *pModel = static_cast<ChannelPermItemsModel *>(_permItemsView->model());
        qint64 allow = 0;
        qint64 deny = 0;
        for (const auto &ov : _workingOverwrites) {
            if (ov.targetType == _selectedTargetType && ov.targetId == _selectedTargetId) {
                allow = ov.allow;
                deny = ov.deny;
                break;
            }
        }
        pModel->setTargetBitmasks(allow, deny, !_canManagePerms);
    }
}

void ChannelSettingsDialog::saveOverviewChanges(bool closeOnSuccess) {
    if (!_guildCatalog || !_canManageGeneral || !_nameEdit) return;
    const QString name = _nameEdit->text().trimmed();
    if (name.isEmpty()) {
        if (_overviewStatusLbl) {
            _overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(ChannelUi::resolvePalette().danger.name()));
            _overviewStatusLbl->setText(_isCategory
                ? QCoreApplication::translate("MeetingUI", "Please enter a category name.")
                : QCoreApplication::translate("MeetingUI", "Please enter a channel name."));
            _overviewStatusLbl->show();
        }
        return;
    }

    OpenMeeting::UpdateGuildChannelRequest req;
    req.guildId = _guildId;
    req.channelId = _channelId;
    req.name = name;
    if (_isCategory) {
        if (_defaultCollapsedSwitch) {
            req.defaultCollapsed = _defaultCollapsedSwitch->isChecked();
        }
    } else {
        if (_topicEdit) req.topic = _topicEdit->text().trimmed();
        if (_isVoice) {
            if (_userLimitSpin) req.userLimit = _userLimitSpin->value();
            if (_bitrateCombo) req.bitrateKbps = _bitrateCombo->currentData().toInt();
            if (_exposeVoicePresenceSwitch) {
                req.exposeVoicePresence = _exposeVoicePresenceSwitch->isChecked();
            }
        }
        if (_lockSwitch) {
            const bool wantLock = _lockSwitch->isChecked();
            const QString typedPwd = _passwordEdit ? _passwordEdit->text().trimmed() : QString();
            if (wantLock) {
                if (!_initiallyLocked && typedPwd.isEmpty()) {
                    if (_overviewStatusLbl) {
                        _overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(ChannelUi::resolvePalette().danger.name()));
                        _overviewStatusLbl->setText(
                            QCoreApplication::translate("MeetingUI", "Please enter a password before locking this channel."));
                        _overviewStatusLbl->show();
                    }
                    if (_passwordEdit) _passwordEdit->setFocus();
                    return;
                }
                if (!typedPwd.isEmpty()) {
                    req.password = typedPwd;
                }
            } else if (_initiallyLocked) {
                req.password = QString();
            }
        }
    }

    if (_saveOverviewBtn) _saveOverviewBtn->setEnabled(false);
    if (_overviewStatusLbl) _overviewStatusLbl->hide();

    QPointer<ChannelSettingsDialog> self(this);
    _guildCatalog->updateChannel(
        req,
        [self, closeOnSuccess](bool ok, const OpenMeeting::GuildChannel &updated, const OpenMeeting::HttpError &err) {
            if (!self) return;
            if (self->_saveOverviewBtn) self->_saveOverviewBtn->setEnabled(true);
            if (!ok) {
                if (self->_overviewStatusLbl) {
                    self->_overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(ChannelUi::resolvePalette().danger.name()));
                    self->_overviewStatusLbl->setText(err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "Failed to save changes")
                        : err.message);
                    self->_overviewStatusLbl->show();
                }
                return;
            }
            self->_savedName = updated.name;
            self->_savedTopic = updated.topic;
            self->_savedUserLimit = updated.userLimit;
            self->_savedBitrateKbps = updated.bitrateKbps > 0 ? updated.bitrateKbps : 64;
            self->_savedDefaultCollapsed = updated.defaultCollapsed;
            self->_savedExposeVoicePresence = updated.exposeVoicePresence;
            self->_initiallyLocked = updated.locked;
            if (self->_passwordEdit) {
                self->_passwordEdit->clear();
                self->_passwordEdit->setPlaceholderText(updated.locked
                    ? QCoreApplication::translate("MeetingUI", "Locked — leave blank to keep current password")
                    : QCoreApplication::translate("MeetingUI", "Enter a password to lock this channel"));
            }
            if (closeOnSuccess) {
                self->accept();
                return;
            }
            if (self->_overviewStatusLbl) {
                self->_overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(ChannelUi::resolvePalette().lime.name()));
                self->_overviewStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Saved"));
                self->_overviewStatusLbl->show();
            }
        });
}

void ChannelSettingsDialog::saveOverwritesImmediate() {
    if (!_guildCatalog || !_canManagePerms) return;
    OpenMeeting::UpdateGuildChannelRequest req;
    req.guildId = _guildId;
    req.channelId = _channelId;
    std::vector<OpenMeeting::ChannelPermOverwrite> payload;
    payload.reserve(_workingOverwrites.size());
    for (const auto &ov : _workingOverwrites) {
        if (ov.allow != 0 || ov.deny != 0) {
            payload.push_back(ov);
        }
    }
    req.overwrites = std::move(payload);

    QPointer<ChannelSettingsDialog> self(this);
    _guildCatalog->updateChannel(
        req,
        [self](bool ok, const OpenMeeting::GuildChannel &, const OpenMeeting::HttpError &err) {
            if (!self || !self->_permStatusLbl) return;
            if (!ok) {
                self->_permStatusLbl->setText(err.message.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Failed to save permissions")
                    : err.message);
                self->_permStatusLbl->show();
                return;
            }
            self->_permStatusLbl->setText(QCoreApplication::translate("MeetingUI", "Permissions synced"));
            self->_permStatusLbl->show();
        });
}

void ChannelSettingsDialog::openAddPermissionTargetMenu() {
    if (!_guildCatalog || !_addTargetBtn) return;
    const auto guildOpt = _guildCatalog->findGuild(_guildId);
    if (!guildOpt) return;

    QSet<QString> existing;
    existing.insert(QStringLiteral("everyone:everyone"));
    for (const auto &ov : _workingOverwrites) {
        existing.insert(ov.targetType + QLatin1Char(':') + ov.targetId);
    }

    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    int addedCount = 0;
    for (const auto &role : guildOpt->roles) {
        const QString key = QStringLiteral("role:") + role.roleId;
        if (existing.contains(key)) continue;
        auto *act = menu->addAction(
            QCoreApplication::translate("MeetingUI", "Role · %1").arg(role.name));
        connect(act, &QAction::triggered, this, [this, roleId = role.roleId] {
            _workingOverwrites.push_back({QStringLiteral("role"), roleId, 0, 0});
            _selectedTargetType = QStringLiteral("role");
            _selectedTargetId = roleId;
            syncFromCatalog();
        });
        ++addedCount;
    }

    const auto members = _guildCatalog->membersForGuild(_guildId);
    bool addedMemberSep = false;
    for (const auto &m : members) {
        const QString key = QStringLiteral("member:") + m.userId;
        if (existing.contains(key)) continue;
        if (!addedMemberSep && addedCount > 0) {
            menu->addSeparator();
            addedMemberSep = true;
        }
        auto *act = menu->addAction(
            QCoreApplication::translate("MeetingUI", "Member · %1").arg(m.displayName()));
        connect(act, &QAction::triggered, this, [this, uid = m.userId] {
            _workingOverwrites.push_back({QStringLiteral("member"), uid, 0, 0});
            _selectedTargetType = QStringLiteral("member");
            _selectedTargetId = uid;
            syncFromCatalog();
        });
        ++addedCount;
    }

    if (addedCount == 0) {
        auto *noneAct = menu->addAction(QCoreApplication::translate("MeetingUI", "All roles and members already added"));
        noneAct->setEnabled(false);
    }

    menu->popup(_addTargetBtn->mapToGlobal(QPoint(0, _addTargetBtn->height() + 4)));
}

void ChannelSettingsDialog::confirmDeleteChannelOrCategory() {
    if (!_guildCatalog || !_canDelete) return;
    const auto chOpt = _guildCatalog->findChannel(_guildId, _channelId);
    const QString name = chOpt ? chOpt->name : _savedName;
    const QPointer<ChannelSettingsDialog> self(this);
    const bool ok = ChannelUi::showThemedConfirmBox(
        this,
        QMessageBox::Warning,
        _isCategory ? QCoreApplication::translate("MeetingUI", "Delete Category")
                    : QCoreApplication::translate("MeetingUI", "Delete Channel"),
        _isCategory
            ? QCoreApplication::translate("MeetingUI", "Are you sure you want to delete category \"%1\"? Channels inside it will be kept at top level.").arg(name)
            : QCoreApplication::translate("MeetingUI", "Are you sure you want to permanently delete channel \"%1\"? This action cannot be undone.").arg(name),
        _isCategory ? QCoreApplication::translate("MeetingUI", "Delete Category")
                    : QCoreApplication::translate("MeetingUI", "Delete Channel"),
        QCoreApplication::translate("MeetingUI", "Cancel"),
        QMessageBox::DestructiveRole);
    if (!ok || !self || !_guildCatalog) return;

    _guildCatalog->deleteChannel(_guildId, _channelId, [self](bool deleted, bool, const OpenMeeting::HttpError &) {
        if (self && deleted) {
            self->accept();
        }
    });
}

void ChannelSettingsDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    const QString cardQss = QStringLiteral(
        "QFrame#%1 { background: %2; border: 1px solid %3; border-radius: 10px; }")
        .arg(QStringLiteral("%1"), ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle));
    if (_generalCard) {
        _generalCard->setStyleSheet(cardQss.arg(QStringLiteral("channelSettingsGeneralCard")));
    }
    if (_permOuterCard) {
        _permOuterCard->setStyleSheet(cardQss.arg(QStringLiteral("channelSettingsPermOuterCard")));
    }
    for (auto *d : findChildren<QFrame *>(QStringLiteral("channelSettingsCardDivider"))) {
        d->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(ChannelUi::qss(pal.borderSubtle)));
    }
    for (auto *h : findChildren<QLabel *>(QStringLiteral("channelSettingsMutedHint"))) {
        h->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (auto *sep = findChild<QFrame *>(QStringLiteral("channelSettingsNavDivider"))) {
        sep->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(ChannelUi::qss(pal.borderSubtle)));
    }
    if (_addTargetBtn) {
        _addTargetBtn->setStyleSheet(QStringLiteral(
            "QPushButton { color: %1; background: transparent; border: none; padding: 2px 4px; text-align: left; }"
            "QPushButton:hover { color: %2; }")
            .arg(pal.textMuted.name(), pal.textPrimary.name()));
    }
    if (_overviewStatusLbl) {
        _overviewStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.lime.name()));
    }
    if (_permStatusLbl) {
        _permStatusLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.lime.name()));
    }
    if (contentWidget()) {
        AppTheme::styleChoiceControls(*contentWidget(), tone);
    }
    if (_exposeVoicePresenceSwitch) _exposeVoicePresenceSwitch->update();
    if (_defaultCollapsedSwitch) _defaultCollapsedSwitch->update();
    if (_lockSwitch) _lockSwitch->update();
    if (_navView && _navView->viewport()) _navView->viewport()->update();
    if (_permTargetsView && _permTargetsView->viewport()) _permTargetsView->viewport()->update();
    if (_permItemsView && _permItemsView->viewport()) _permItemsView->viewport()->update();
    update();
}

// ---------------------------------------------------------------------------
// 7. ChannelPasswordDialog (Prompt regular members entering a locked channel)
// ---------------------------------------------------------------------------

ChannelPasswordDialog::ChannelPasswordDialog(
        const QString &channelName,
        VerifyCallback verifyCallback,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(412, 232);
          opts.resizable = false;
          return opts;
      }())
    , _verifyCallback(std::move(verifyCallback)) {
    setObjectName(QStringLiteral("channelLockedPasswordDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Enter Locked Channel"));

    auto *lay = contentLayout();
    lay->setContentsMargins(22, 14, 22, 12);
    lay->setSpacing(10);

    _promptLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "Channel \"%1\" is locked. Enter the channel password to join:").arg(channelName),
        contentWidget());
    _promptLabel->setWordWrap(true);
    _promptLabel->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    lay->addWidget(_promptLabel);

    auto *pwdRow = new QHBoxLayout();
    pwdRow->setSpacing(8);
    _passwordEdit = new QLineEdit(contentWidget());
    _passwordEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Password"));
    _passwordEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter channel password"));
    _passwordEdit->setEchoMode(QLineEdit::Password);
    _passwordEdit->setMaxLength(64);
    _passwordEdit->setFixedHeight(36);
    connect(_passwordEdit, &QLineEdit::returnPressed, this, &ChannelPasswordDialog::submitPassword);
    pwdRow->addWidget(_passwordEdit, 1);

    _toggleVisBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Show"), contentWidget());
    _toggleVisBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Show or hide channel password"));
    _toggleVisBtn->setCursor(Qt::PointingHandCursor);
    _toggleVisBtn->setFixedHeight(36);
    Style::setControlRole(*_toggleVisBtn, Style::ControlRole::Secondary);
    connect(_toggleVisBtn, &QPushButton::clicked, this, [this] {
        if (!_passwordEdit || !_toggleVisBtn) return;
        const bool masked = (_passwordEdit->echoMode() == QLineEdit::Password);
        _passwordEdit->setEchoMode(masked ? QLineEdit::Normal : QLineEdit::Password);
        _toggleVisBtn->setText(masked
            ? QCoreApplication::translate("MeetingUI", "Hide")
            : QCoreApplication::translate("MeetingUI", "Show"));
    });
    pwdRow->addWidget(_toggleVisBtn, 0);
    lay->addLayout(pwdRow);

    _errorLabel = new QLabel(contentWidget());
    _errorLabel->setWordWrap(true);
    _errorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    lay->addWidget(_errorLabel);
    lay->addStretch(1);

    _cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
    connect(_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    _submitBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Join Channel"), Style::ControlRole::Primary, true);
    connect(_submitBtn, &QPushButton::clicked, this, &ChannelPasswordDialog::submitPassword);

    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
    _passwordEdit->setFocus();
}

QString ChannelPasswordDialog::enteredPassword() const {
    return _passwordEdit ? _passwordEdit->text().trimmed() : QString();
}

void ChannelPasswordDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    if (_promptLabel) {
        _promptLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textPrimary.name()));
    }
    if (_errorLabel) {
        _errorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
    }
    update();
}

void ChannelPasswordDialog::submitPassword() {
    const QString pwd = enteredPassword();
    if (pwd.isEmpty()) {
        if (_errorLabel) {
            _errorLabel->setText(QCoreApplication::translate("MeetingUI", "Please enter the channel password."));
        }
        return;
    }
    if (!_verifyCallback) {
        accept();
        return;
    }
    if (_errorLabel) _errorLabel->clear();
    if (_submitBtn) _submitBtn->setEnabled(false);
    if (_passwordEdit) _passwordEdit->setEnabled(false);

    QPointer<ChannelPasswordDialog> self(this);
    _verifyCallback(pwd, [self](bool ok, const QString &errorMessage) {
        if (!self) return;
        if (ok) {
            self->accept();
            return;
        }
        if (self->_submitBtn) self->_submitBtn->setEnabled(true);
        if (self->_passwordEdit) {
            self->_passwordEdit->setEnabled(true);
            self->_passwordEdit->setFocus();
            self->_passwordEdit->selectAll();
        }
        if (self->_errorLabel) {
            self->_errorLabel->setText(errorMessage.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Incorrect channel password.")
                : errorMessage);
        }
    });
}

} // namespace MeetingUI
