// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/poll/poll_protocol.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <cstdint>
#include <optional>
#include <vector>

namespace MeetingUI {

struct PollOptionRowData {
    int index = 0;
    QString text;
    int count = 0;
    double percentage = 0.0;
    QStringList voters;

    bool operator==(const PollOptionRowData &other) const noexcept {
        return index == other.index &&
               text == other.text &&
               count == other.count &&
               qFuzzyCompare(1.0 + percentage, 1.0 + other.percentage) &&
               voters == other.voters;
    }
};

struct PollCardData {
    QString pollId;
    quint64 revision = 0;
    QString title;
    cohavora::poll::PollStatus status = cohavora::poll::PollStatus::Open;
    cohavora::poll::PollChoiceMode choiceMode = cohavora::poll::PollChoiceMode::SingleChoice;
    int minChoices = 1;
    int maxChoices = 1;
    bool anonymous = false;
    bool allowChangeVote = false;
    cohavora::poll::PollResultVisibility visibility = cohavora::poll::PollResultVisibility::LivePublic;
    bool publishOnClose = false;
    qint64 createdAtMs = 0;
    qint64 deadlineMs = 0;
    QString creatorIdentity;
    int totalVoters = 0;
    int totalVotes = 0;
    bool countsVisible = true;
    bool hasVoted = false;
    std::vector<std::int32_t> myOptions;
    std::vector<PollOptionRowData> options;
};

enum class PollRowKind {
    PollHeader = 0,
    PollOption = 1,
    PollFooter = 2,
    HistorySectionHeader = 3,
};

struct PollFlatRow {
    QString rowKey;
    PollRowKind kind = PollRowKind::PollHeader;
    QString pollId;
    int optionIndex = -1;

    QString title;
    QString optionText;
    cohavora::poll::PollStatus status = cohavora::poll::PollStatus::Open;
    cohavora::poll::PollChoiceMode choiceMode = cohavora::poll::PollChoiceMode::SingleChoice;
    int minChoices = 1;
    int maxChoices = 1;
    bool anonymous = false;
    bool allowChangeVote = false;
    cohavora::poll::PollResultVisibility visibility = cohavora::poll::PollResultVisibility::LivePublic;
    qint64 deadlineMs = 0;
    int totalVoters = 0;
    bool countsVisible = true;
    bool hasVoted = false;
    bool localIsAuthority = false;

    int optionCount = 0;
    double optionPercentage = 0.0;
    bool isMyOption = false;
    bool isDraftSelected = false;
    bool canInteractOption = false;
    bool canSubmitVote = false;
    bool isSubmitUpdate = false;
    QStringList sampleVoters;

    int historyCount = 0;
    bool historyExpanded = false;

    bool operator==(const PollFlatRow &other) const noexcept {
        return rowKey == other.rowKey &&
               kind == other.kind &&
               pollId == other.pollId &&
               optionIndex == other.optionIndex &&
               title == other.title &&
               optionText == other.optionText &&
               status == other.status &&
               choiceMode == other.choiceMode &&
               minChoices == other.minChoices &&
               maxChoices == other.maxChoices &&
               anonymous == other.anonymous &&
               allowChangeVote == other.allowChangeVote &&
               visibility == other.visibility &&
               deadlineMs == other.deadlineMs &&
               totalVoters == other.totalVoters &&
               countsVisible == other.countsVisible &&
               hasVoted == other.hasVoted &&
               localIsAuthority == other.localIsAuthority &&
               optionCount == other.optionCount &&
               qFuzzyCompare(1.0 + optionPercentage, 1.0 + other.optionPercentage) &&
               isMyOption == other.isMyOption &&
               isDraftSelected == other.isDraftSelected &&
               canInteractOption == other.canInteractOption &&
               canSubmitVote == other.canSubmitVote &&
               isSubmitUpdate == other.isSubmitUpdate &&
               sampleVoters == other.sampleVoters &&
               historyCount == other.historyCount &&
               historyExpanded == other.historyExpanded;
    }

    bool operator!=(const PollFlatRow &other) const noexcept {
        return !(*this == other);
    }
};

class MeetingPollModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        RowKindRole = Qt::UserRole + 1,
        PollIdRole,
        OptionIndexRole,
        TitleRole,
        OptionTextRole,
        StatusRole,
        ChoiceModeRole,
        MinChoicesRole,
        MaxChoicesRole,
        AnonymousRole,
        AllowChangeVoteRole,
        VisibilityRole,
        DeadlineMsRole,
        TotalVotersRole,
        CountsVisibleRole,
        HasVotedRole,
        LocalIsAuthorityRole,
        OptionCountRole,
        OptionPercentageRole,
        IsMyOptionRole,
        IsDraftSelectedRole,
        CanInteractOptionRole,
        CanSubmitVoteRole,
        IsSubmitUpdateRole,
        SampleVotersRole,
        HistoryCountRole,
        HistoryExpandedRole,
    };

    explicit MeetingPollModel(QObject *parent = nullptr);
    ~MeetingPollModel() override = default;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    bool applyStateJson(const QString &stateJson);
    void setPolls(std::vector<PollCardData> polls, bool localIsHost, bool localIsAuthority);
    void setLocalAuthority(bool localIsHost, bool localIsAuthority);
    bool updateParticipantNames(QHash<QString, QString> names);
    [[nodiscard]] QString participantDisplayName(const QString &identity) const;
    void clear();

    bool toggleDraftOption(const QString &pollId, int optionIndex);
    void clearDraftSelection(const QString &pollId);
    [[nodiscard]] std::vector<std::int32_t> draftSelection(const QString &pollId) const;
    [[nodiscard]] bool canSubmitVote(const QString &pollId) const;

    void toggleHistoryExpanded();
    [[nodiscard]] bool isHistoryExpanded() const noexcept { return _historyExpanded; }

    void refreshOpenCountdowns();
    [[nodiscard]] bool hasActiveTimedOpenPoll() const noexcept;
    [[nodiscard]] int openUnvotedCount() const noexcept;
    [[nodiscard]] bool hasUnvotedOpenPoll() const noexcept { return openUnvotedCount() > 0; }
    [[nodiscard]] std::optional<PollCardData> findPoll(const QString &pollId) const;
    [[nodiscard]] std::optional<PollCardData> latestPublishedPoll() const;
    [[nodiscard]] const std::vector<PollCardData> &polls() const noexcept { return _polls; }

signals:
    void pollsUpdated();
    void openUnvotedCountChanged(int count);

private:
    std::vector<PollFlatRow> buildTargetRows() const;
    void reconcileRows(std::vector<PollFlatRow> nextRows);
    const PollCardData *findPollPtr(const QString &pollId) const noexcept;
    static bool isHistoryStatus(cohavora::poll::PollStatus status) noexcept;
    static bool isOptionInteractive(const PollCardData &poll) noexcept;
    bool computeCanSubmit(const PollCardData &poll, const std::vector<std::int32_t> &draft) const;

    std::vector<PollCardData> _polls;
    std::vector<PollFlatRow> _rows;
    QHash<QString, QString> _participantNames;
    QHash<QString, std::vector<std::int32_t>> _draftSelections;
    bool _localIsHost = false;
    bool _localIsAuthority = false;
    bool _historyExpanded = false;
    int _lastOpenUnvotedCount = 0;
};

} // namespace MeetingUI
