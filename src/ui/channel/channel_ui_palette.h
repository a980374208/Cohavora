// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_theme.h"

#include <QtCore/QHash>
#include <QtCore/QModelIndex>
#include <QtCore/QPoint>
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtCore/QScopeGuard>
#include <QtCore/QString>
#include <QtGui/QCloseEvent>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QMessageBox>

#include <utility>

namespace MeetingUI::ChannelUi {

inline QPoint mouseGlobalPos(const QMouseEvent *e) {
    if (!e) return {};
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->globalPosition().toPoint();
#else
    return e->globalPos();
#endif
}

struct Palette {
    bool dark = true;
    QColor headerBg;
    QColor railBg;
    QColor sidebarBg;
    QColor consoleBg;
    QColor workspaceBg;
    QColor stageBg;
    QColor cardBg;
    QColor cardAltBg;
    QColor inputBg;
    QColor hoverBg;
    QColor selectedBg;
    QColor border;
    QColor borderSubtle;
    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;
    QColor lime;
    QColor limeHover;
    QColor limeInk;
    QColor limeSoft;
    QColor accent;
    QColor accentSoft;
    QColor danger;
    QColor dangerSoft;
    QColor warning;
    QColor success;
};

// Resolves theme-aware Channel Mode colors for Dark, Light, Teal, and Glass themes.
Palette resolvePalette();

// Formats a QColor for Qt Style Sheets while preserving alpha transparency.
inline QString qss(const QColor &c) {
    return c.alpha() >= 255 ? c.name(QColor::HexRgb) : c.name(QColor::HexArgb);
}

// Discrete pixel-sized font helper (strictly avoids font().pointSizeF() arithmetic
// to prevent QFontCache eviction churn under pixel-sized stylesheets).
// Allowed discrete sizes: 10, 11, 12, 13, 14, 16, 20.
QFont pixelFont(int discretePixelSize, QFont::Weight weight = QFont::Normal);

// Parses "#RRGGBB" color strings safely with fallback.
QColor parseHexColor(const QString &hex, const QColor &fallback);

enum class Glyph : int {
    ChatBubble = 0,
    Hash,
    Speaker,
    MicOpen,
    MicMuted,
    HeadsetOpen,
    Deafened,
    Bell,
    BellOff,
    StarFilled,
    StarOutline,
    Plus,
    Search,
    Pin,
    Users,
    MenuBars,
    PowerOff,
    ScreenShare,
    CameraOn,
    CameraOff,
    RecordDot,
    ShieldAi,
    OverlayLayers,
    ActivityPulse,
    EmojiSmile,
    ReplyArrow,
    MoreDots,
    ChevronDown,
    ChevronRight,
    ChevronLeft,
    ChevronUp,
    PhoneCall,
    VideoCall,
    UserPlus,
    SignalBars,
    Sliders,
    CloseCross,
    CopilotSparkle,
    InboxTray,
    SettingsGear,
    EditPen,
    EyeOff,
    FolderGroup,
    LeaveDoor,
    Lock,
    CheckMark,
    SlashLine,
    Crown,
    PictureImage,
    QrCode,
};

// Instance-owned finite-state icon cache. Never use process-global static QPixmap/QIcon.
class IconBank final {
public:
    IconBank() = default;

    const QPixmap &pixmap(Glyph glyph, int logicalSize, const QColor &color, qreal dpr);
    void clear() { _cache.clear(); }

private:
    struct Key {
        int glyph = 0;
        int logicalSize = 16;
        QRgb rgba = 0;
        int dprPercent = 100;

        bool operator==(const Key &o) const noexcept {
            return glyph == o.glyph &&
                logicalSize == o.logicalSize &&
                rgba == o.rgba &&
                dprPercent == o.dprPercent;
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        friend size_t qHash(const Key &k, size_t seed = 0) noexcept {
            return qHashMulti(seed, k.glyph, k.logicalSize, k.rgba, k.dprPercent);
        }
#else
        friend uint qHash(const Key &k, uint seed = 0) noexcept {
            return ::qHash(k.glyph, seed) ^ ::qHash(k.logicalSize) ^ ::qHash(k.rgba) ^ ::qHash(k.dprPercent);
        }
#endif
    };

    static QPixmap renderGlyph(Glyph glyph, int logicalSize, const QColor &color, qreal dpr);
    QHash<Key, QPixmap> _cache;
};

// Draws side-by-side MicMuted and Deafened icons (never mutually exclusive ternary!).
// Returns the total horizontal width consumed (including spacing).
int paintDualAudioStatusIcons(
    QPainter &painter,
    IconBank &icons,
    int rightEdgeX,
    int centerY,
    int iconSize,
    bool muted,
    bool deafened,
    const QColor &dangerColor,
    qreal dpr);

// Draws a rounded pill badge (e.g. unread red badge or "LIVE" tag) and returns its width.
int paintPillBadge(
    QPainter &painter,
    int rightEdgeX,
    int centerY,
    const QString &text,
    const QColor &bg,
    const QColor &fg,
    int heightPx = 16,
    int fontPx = 10);

// Resolves context menu target index & global position for MVD views, falling back to
// currentIndex() and visualRect(currentIndex()).center() when triggered via keyboard
// or when pos lies outside the viewport.
inline std::pair<QModelIndex, QPoint> resolveContextMenuTarget(
        QAbstractItemView *view,
        const QPoint &pos) {
    if (!view || !view->viewport()) {
        return {{}, {}};
    }
    if (view->viewport()->rect().contains(pos)) {
        const QModelIndex hit = view->indexAt(pos);
        if (!hit.isValid()) {
            return {{}, {}};
        }
        return {hit, view->viewport()->mapToGlobal(pos)};
    }
    QModelIndex idx = view->currentIndex();
    if (!idx.isValid()) {
        return {{}, {}};
    }
    const QRect vr = view->visualRect(idx);
    const QPoint localAnchor = vr.isValid() ? vr.center() : view->viewport()->rect().center();
    return {idx, view->viewport()->mapToGlobal(localAnchor)};
}

// Centralized UI-thread modal stack tracking for Channel Mode primary & secondary modals.
// Ensures zero stack-allocated QDialog/QMessageBox instances are ever parented into a
// QWidget children tree, and guarantees LIFO (reverse) unwind on quit / session invalidation.
void registerTrackedModal(QDialog *dialog);
void unregisterTrackedModal(QDialog *dialog) noexcept;
void dismissAllTrackedModals();

template <typename DialogT>
class ScopedHeapDialog final {
public:
    template <typename... Args>
    explicit ScopedHeapDialog(Args &&...args)
        : _dlg(new DialogT(std::forward<Args>(args)...)) {
        registerTrackedModal(_dlg.data());
    }

    ~ScopedHeapDialog() {
        retire();
    }

    ScopedHeapDialog(const ScopedHeapDialog &) = delete;
    ScopedHeapDialog &operator=(const ScopedHeapDialog &) = delete;

    [[nodiscard]] DialogT *get() const noexcept { return _dlg.data(); }
    [[nodiscard]] DialogT *operator->() const noexcept { return _dlg.data(); }
    [[nodiscard]] DialogT &operator*() const noexcept { return *_dlg.data(); }
    [[nodiscard]] explicit operator bool() const noexcept { return !_dlg.isNull(); }

    int exec(QPointer<QDialog> *activeSlot = nullptr) {
        if (!_dlg) {
            return QDialog::Rejected;
        }
        const QPointer<QDialog> prevSlot = activeSlot ? *activeSlot : QPointer<QDialog>();
        const QPointer<QDialog> selfPtr(_dlg.data());
        if (activeSlot) {
            *activeSlot = selfPtr;
        }
        const auto slotGuard = qScopeGuard([activeSlot, selfPtr, prevSlot] {
            if (activeSlot && *activeSlot == selfPtr) {
                *activeSlot = prevSlot;
            }
        });
        return _dlg->exec();
    }

    void retire() noexcept {
        if (!_dlg) {
            return;
        }
        QDialog *raw = _dlg.data();
        _dlg.clear();
        unregisterTrackedModal(raw);
        raw->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(raw);
        raw->deleteLater();
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }

private:
    QPointer<DialogT> _dlg;
};

// AppTheme-decorated accessible modal notice box (heap-allocated + tracked + focus restoration).
void showThemedNoticeBox(QWidget *parent,
                         QMessageBox::Icon icon,
                         const QString &title,
                         const QString &body,
                         const QString &objectName = {},
                         QPointer<QDialog> *activeDialogSlot = nullptr);

// AppTheme-decorated accessible modal confirmation box (returns true if confirm button clicked).
bool showThemedConfirmBox(QWidget *parent,
                          QMessageBox::Icon icon,
                          const QString &title,
                          const QString &body,
                          const QString &confirmText,
                          const QString &cancelText,
                          QMessageBox::ButtonRole confirmRole = QMessageBox::AcceptRole,
                          const QString &objectName = {},
                          QPointer<QDialog> *activeDialogSlot = nullptr);

// Transient Qt::Popup QFrame with true transparent rounded corners (WA_TranslucentBackground
// + antialiased custom rounded card/shadow paint) and safe UIA provider disconnection.
class ChannelPopupFrame final : public QFrame {
public:
    static constexpr int kShadowMargin = 4;

    explicit ChannelPopupFrame(QWidget *parent = nullptr)
        : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
        setAttribute(Qt::WA_DeleteOnClose, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAutoFillBackground(false);
        setFrameShape(QFrame::NoFrame);
    }

    ~ChannelPopupFrame() override {
        retireUiaOnce();
    }

    void setCornerRadius(qreal radius) noexcept {
        _cornerRadius = radius;
    }

    void retirePopup() {
        hide();
        retireUiaOnce();
        deleteLater();
    }

    void retireUiaOnce() noexcept {
        if (_uiaRetired) {
            return;
        }
        _uiaRetired = true;
        MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }

protected:
    void paintEvent(QPaintEvent *event) override;

    void closeEvent(QCloseEvent *event) override {
        retireUiaOnce();
        QFrame::closeEvent(event);
    }

private:
    qreal _cornerRadius = 11.0;
    bool _uiaRetired = false;
};

} // namespace MeetingUI::ChannelUi
