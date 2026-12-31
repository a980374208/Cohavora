// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QSortFilterProxyModel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QStyledItemDelegate>

#include <vector>

namespace OpenMeeting {
class ContactCatalogController;
class DirectMessageController;
class GuildCatalogController;
} // namespace OpenMeeting

namespace MeetingUI {

enum class QuickSwitchTargetKind : int {
    Friend = 0,
    DmThread = 1,
    TextChannel = 2,
    VoiceChannel = 3,
    Guild = 4,
};

struct QuickSwitchEntry {
    QuickSwitchTargetKind kind = QuickSwitchTargetKind::TextChannel;
    QString primaryId;   // userId / threadId / channelId / guildId
    QString secondaryId; // guildId for channels
    QString title;
    QString subtitle;
};

class QuickSwitcherModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit QuickSwitcherModel(std::vector<QuickSwitchEntry> entries, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    const QuickSwitchEntry *entryAt(int row) const;

private:
    std::vector<QuickSwitchEntry> _entries;
};

class QuickSwitcherProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit QuickSwitcherProxyModel(QObject *parent = nullptr);
    void setQuery(const QString &query);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString _query;
};

class QuickSwitcherDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit QuickSwitcherDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    mutable ChannelUi::IconBank _icons;
};

// Ctrl+K Global Quick Switcher Dialog (100% MVD: QListView + QSortFilterProxyModel)
class QuickSwitcherDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    QuickSwitcherDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                        OpenMeeting::DirectMessageController *directMessages,
                        OpenMeeting::ContactCatalogController *contacts,
                        QWidget *parent = nullptr);

    QuickSwitchEntry selectedTarget() const noexcept { return _chosenTarget; }
    bool hasSelectedTarget() const noexcept { return _hasChosen; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyTheme();
    void activateProxyIndex(const QModelIndex &proxyIdx);

    QLineEdit *_searchEdit = nullptr;
    QListView *_listView = nullptr;
    QuickSwitcherModel *_model = nullptr;
    QuickSwitcherProxyModel *_proxy = nullptr;
    QuickSwitcherDelegate *_delegate = nullptr;

    QuickSwitchEntry _chosenTarget;
    bool _hasChosen = false;
};

} // namespace MeetingUI
