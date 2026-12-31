// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/poll/poll_protocol.h"

#include <QtCore/QPoint>
#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

#include <vector>

class QMenu;

namespace MeetingUI {

class PollItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit PollItemDelegate(QObject *parent = nullptr);
    ~PollItemDelegate() override = default;
    void populateActions(QMenu &menu, const QModelIndex &footer, const QPoint &globalPos);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    bool editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;
    bool helpEvent(
        QHelpEvent *event,
        QAbstractItemView *view,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;

signals:
    void optionToggled(const QString &pollId, int optionIndex);
    void submitVoteRequested(const QString &pollId);
    void manageActionRequested(const QString &pollId, cohavora::poll::PollManageAction action);
    void detailRequested(const QString &pollId);
    void exportRequested(const QString &pollId, const QPoint &globalPos);
    void historyToggleRequested();

private:
    enum class FooterButtonKind {
        SubmitVote = 0,
        ClosePoll,
        PublishPoll,
        UnpublishPoll,
        CancelPoll,
        ArchivePoll,
        ShowVoters,
        ExportMenu,
    };

    struct FooterButton {
        FooterButtonKind kind = FooterButtonKind::ExportMenu;
        QString label;
        QRect rect;
        bool primary = false;
        bool danger = false;
        bool enabled = true;
    };

    int effectiveWidth(const QStyleOptionViewItem &option) const;
    std::vector<FooterButton> footerActions(const QModelIndex &index) const;
    void invokeAction(FooterButtonKind kind, const QString &pollId, const QPoint &globalPos);
    QFont fixedFont(const QFont &base, int px, bool bold = false) const;
    std::vector<FooterButton> computeFooterButtons(
        const QRect &cardRect,
        const QFont &baseFont,
        const QModelIndex &index,
        int *outTotalHeight = nullptr) const;
    QString formatCountdown(qint64 deadlineMs) const;
};

} // namespace MeetingUI
