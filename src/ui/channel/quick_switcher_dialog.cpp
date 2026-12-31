// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/quick_switcher_dialog.h"

#include "src/core/contact_catalog_controller.h"
#include "src/core/dm/direct_message_controller.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

namespace {
enum SwitcherRole : int {
    SwKindRole = Qt::UserRole + 1,
    SwPrimaryIdRole,
    SwSecondaryIdRole,
    SwTitleRole,
    SwSubtitleRole,
};
} // namespace

QuickSwitcherModel::QuickSwitcherModel(std::vector<QuickSwitchEntry> entries, QObject *parent)
    : QAbstractListModel(parent)
    , _entries(std::move(entries)) {}

int QuickSwitcherModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_entries.size());
}

const QuickSwitchEntry *QuickSwitcherModel::entryAt(int row) const {
    if (row < 0 || row >= static_cast<int>(_entries.size())) return nullptr;
    return &_entries[static_cast<size_t>(row)];
}

QVariant QuickSwitcherModel::data(const QModelIndex &index, int role) const {
    const auto *e = entryAt(index.row());
    if (!e) return {};
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
        return QStringLiteral("%1 (%2)").arg(e->title, e->subtitle);
    case SwKindRole:
        return static_cast<int>(e->kind);
    case SwPrimaryIdRole:
        return e->primaryId;
    case SwSecondaryIdRole:
        return e->secondaryId;
    case SwTitleRole:
        return e->title;
    case SwSubtitleRole:
        return e->subtitle;
    default:
        return {};
    }
}

QuickSwitcherProxyModel::QuickSwitcherProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {}

void QuickSwitcherProxyModel::setQuery(const QString &query) {
    const QString trimmed = query.trimmed();
    if (_query == trimmed) return;
    _query = trimmed;
    invalidateFilter();
}

bool QuickSwitcherProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const {
    if (_query.isEmpty()) return true;
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) return false;
    const QString title = idx.data(SwTitleRole).toString();
    const QString sub = idx.data(SwSubtitleRole).toString();
    return title.contains(_query, Qt::CaseInsensitive) ||
        sub.contains(_query, Qt::CaseInsensitive);
}

QuickSwitcherDelegate::QuickSwitcherDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize QuickSwitcherDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), 40);
}

void QuickSwitcherDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) return;
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect r = option.rect.adjusted(4, 2, -4, -2);
    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (selected || hovered) {
        painter->setPen(selected ? QPen(pal.lime, 1.2) : Qt::NoPen);
        painter->setBrush(selected ? pal.limeSoft : pal.hoverBg);
        painter->drawRoundedRect(QRectF(r), 8.0, 8.0);
    }
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(r), 8.0, pal.lime);
    }

    const auto kind = static_cast<QuickSwitchTargetKind>(index.data(SwKindRole).toInt());
    ChannelUi::Glyph glyph = ChannelUi::Glyph::Hash;
    if (kind == QuickSwitchTargetKind::VoiceChannel) glyph = ChannelUi::Glyph::Speaker;
    else if (kind == QuickSwitchTargetKind::DmThread) glyph = ChannelUi::Glyph::ChatBubble;
    else if (kind == QuickSwitchTargetKind::Friend) glyph = ChannelUi::Glyph::Users;
    else if (kind == QuickSwitchTargetKind::Guild) glyph = ChannelUi::Glyph::SignalBars;

    const QPixmap &ico = _icons.pixmap(glyph, 15, selected ? pal.lime : pal.textSecondary, dpr);
    painter->drawPixmap(r.left() + 10, r.center().y() - 7, ico);

    const QString sub = index.data(SwSubtitleRole).toString();
    painter->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    painter->setPen(pal.textMuted);
    const QFontMetrics sfm(painter->font());
    const int subW = std::min(160, sfm.horizontalAdvance(sub));
    const QRect subRect(r.right() - 10 - subW, r.top(), subW, r.height());
    painter->drawText(subRect, Qt::AlignVCenter | Qt::AlignRight,
                      sfm.elidedText(sub, Qt::ElideRight, subW));

    painter->setFont(ChannelUi::pixelFont(13, selected ? QFont::Bold : QFont::DemiBold));
    painter->setPen(pal.textPrimary);
    const int textLeft = r.left() + 34;
    const int titleW = std::max(0, subRect.left() - 10 - textLeft);
    const QFontMetrics tfm(painter->font());
    painter->drawText(QRect(textLeft, r.top(), titleW, r.height()),
                      Qt::AlignVCenter | Qt::AlignLeft,
                      tfm.elidedText(index.data(SwTitleRole).toString(), Qt::ElideRight, titleW));

    painter->restore();
}

// ---------------------------------------------------------------------------
// QuickSwitcherDialog
// ---------------------------------------------------------------------------

QuickSwitcherDialog::QuickSwitcherDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::DirectMessageController *directMessages,
        OpenMeeting::ContactCatalogController *contacts,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(540, 420);
          opts.resizable = false;
          return opts;
      }()) {
    setObjectName(QStringLiteral("channelQuickSwitcherDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Quick Switcher (Ctrl+K)"));
    setFooterVisible(false);

    std::vector<QuickSwitchEntry> entries;

    if (directMessages) {
        for (const auto &t : directMessages->threads()) {
            entries.push_back({
                QuickSwitchTargetKind::DmThread,
                t.threadId,
                t.peerUserId,
                t.displayName(),
                QCoreApplication::translate("MeetingUI", "Direct Message"),
            });
        }
    }

    if (contacts) {
        for (const auto &c : contacts->contacts()) {
            if (c.isBlocked || c.targetUserId.isEmpty()) continue;
            entries.push_back({
                QuickSwitchTargetKind::Friend,
                c.targetUserId,
                {},
                c.effectiveDisplayName(),
                QCoreApplication::translate("MeetingUI", "Friend"),
            });
        }
    }

    if (guildCatalog) {
        for (const auto &g : guildCatalog->guilds()) {
            entries.push_back({
                QuickSwitchTargetKind::Guild,
                g.guildId,
                {},
                g.name,
                QCoreApplication::translate("MeetingUI", "Server"),
            });
            for (const auto &ch : g.channels) {
                if (ch.isText()) {
                    entries.push_back({
                        QuickSwitchTargetKind::TextChannel,
                        ch.channelId,
                        g.guildId,
                        QStringLiteral("# %1").arg(ch.name),
                        g.name,
                    });
                } else if (ch.isVoice()) {
                    entries.push_back({
                        QuickSwitchTargetKind::VoiceChannel,
                        ch.channelId,
                        g.guildId,
                        ch.name,
                        QCoreApplication::translate("MeetingUI", "%1 · Voice Channel").arg(g.name),
                    });
                }
            }
        }
    }

    auto *lay = contentLayout();
    lay->setContentsMargins(18, 12, 18, 16);
    lay->setSpacing(10);

    _searchEdit = new QLineEdit(contentWidget());
    _searchEdit->setObjectName(QStringLiteral("quickSwitcherSearchInput"));
    _searchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search friends, direct messages, text channels, voice channels, or servers"));
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Type to search friends, DMs, text/voice channels, or servers..."));
    _searchEdit->setFixedHeight(40);
    _searchEdit->setFont(ChannelUi::pixelFont(14, QFont::Normal));
    _searchEdit->installEventFilter(this);
    lay->addWidget(_searchEdit);

    _listView = new QListView(contentWidget());
    _listView->setObjectName(QStringLiteral("quickSwitcherListView"));
    _listView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Quick Switcher Search Results"));
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setSelectionMode(QAbstractItemView::SingleSelection);
    _listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _listView->setMouseTracking(true);
    _listView->viewport()->setAutoFillBackground(false);

    _model = new QuickSwitcherModel(std::move(entries), _listView);
    _proxy = new QuickSwitcherProxyModel(_listView);
    _proxy->setSourceModel(_model);
    _delegate = new QuickSwitcherDelegate(_listView);
    _listView->setModel(_proxy);
    _listView->setItemDelegate(_delegate);

    if (_proxy->rowCount() > 0) {
        _listView->setCurrentIndex(_proxy->index(0, 0));
    }

    connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &q) {
        _proxy->setQuery(q);
        if (_proxy->rowCount() > 0) {
            _listView->setCurrentIndex(_proxy->index(0, 0));
        }
    });
    connect(_listView, &QListView::clicked, this, &QuickSwitcherDialog::activateProxyIndex);
    connect(_listView, &QListView::activated, this, &QuickSwitcherDialog::activateProxyIndex);

    lay->addWidget(_listView, 1);
    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });
    _searchEdit->setFocus();
}

void QuickSwitcherDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    if (_searchEdit) {
        _searchEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 0 12px; }")
            .arg(ChannelUi::qss(pal.inputBg), pal.textPrimary.name(), pal.lime.name()));
    }
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
    update();
}

bool QuickSwitcherDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _searchEdit && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const int count = _proxy ? _proxy->rowCount() : 0;
        if (ke->key() == Qt::Key_Down && count > 0) {
            const int cur = _listView->currentIndex().isValid() ? _listView->currentIndex().row() : -1;
            const int next = std::min(count - 1, cur + 1);
            _listView->setCurrentIndex(_proxy->index(next, 0));
            return true;
        }
        if (ke->key() == Qt::Key_Up && count > 0) {
            const int cur = _listView->currentIndex().isValid() ? _listView->currentIndex().row() : 0;
            const int prev = std::max(0, cur - 1);
            _listView->setCurrentIndex(_proxy->index(prev, 0));
            return true;
        }
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (_listView->currentIndex().isValid()) {
                activateProxyIndex(_listView->currentIndex());
            }
            return true;
        }
    }
    return AppDialog::eventFilter(watched, event);
}

void QuickSwitcherDialog::activateProxyIndex(const QModelIndex &proxyIdx) {
    if (!proxyIdx.isValid() || !_proxy || !_model) return;
    const QModelIndex srcIdx = _proxy->mapToSource(proxyIdx);
    const auto *entry = _model->entryAt(srcIdx.row());
    if (!entry) return;
    _chosenTarget = *entry;
    _hasChosen = true;
    accept();
}

} // namespace MeetingUI
