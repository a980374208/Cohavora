// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/meeting_poll_model.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>

#include <algorithm>
#include <utility>

namespace MeetingUI {

MeetingPollModel::MeetingPollModel(QObject *parent)
    : QAbstractListModel(parent) {}

int MeetingPollModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_rows.size());
}

QVariant MeetingPollModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_rows.size())) {
        return {};
    }
    const PollFlatRow &r = _rows[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
        return r.kind == PollRowKind::PollOption ? r.optionText : r.title;
    case Qt::AccessibleTextRole:
        if (r.kind == PollRowKind::HistorySectionHeader) {
            const auto state = r.historyExpanded ? QCoreApplication::translate("MeetingUI", "Expanded")
                                                 : QCoreApplication::translate("MeetingUI", "Collapsed");
            return QCoreApplication::translate("MeetingUI", "History (%1)").arg(r.historyCount)
                + QStringLiteral(" · ") + state;
        }
        if (r.kind == PollRowKind::PollFooter) {
            const auto action = r.canSubmitVote
                ? (r.isSubmitUpdate ? QCoreApplication::translate("MeetingUI", "Update Vote")
                                    : QCoreApplication::translate("MeetingUI", "Submit Vote"))
                : QCoreApplication::translate("MeetingUI", "More actions");
            return r.title + QStringLiteral(" · ") + action;
        }
        if (r.kind == PollRowKind::PollOption) {
            auto text = r.optionText;
            if (r.isDraftSelected || (!r.canInteractOption && r.isMyOption))
                text += QStringLiteral(" · ") + QCoreApplication::translate("MeetingUI", "Selected");
            if (r.countsVisible)
                text += QStringLiteral(" · %1 (%2%)").arg(r.optionCount).arg(QString::number(r.optionPercentage, 'f', 0));
            else if (r.isMyOption)
                text += QStringLiteral(" · ") + QCoreApplication::translate("MeetingUI", "Voted");
            return text;
        }
        return r.title;
    case RowKindRole:
        return static_cast<int>(r.kind);
    case PollIdRole:
        return r.pollId;
    case OptionIndexRole:
        return r.optionIndex;
    case TitleRole:
        return r.title;
    case OptionTextRole:
        return r.optionText;
    case StatusRole:
        return static_cast<int>(r.status);
    case ChoiceModeRole:
        return static_cast<int>(r.choiceMode);
    case MinChoicesRole:
        return r.minChoices;
    case MaxChoicesRole:
        return r.maxChoices;
    case AnonymousRole:
        return r.anonymous;
    case AllowChangeVoteRole:
        return r.allowChangeVote;
    case VisibilityRole:
        return static_cast<int>(r.visibility);
    case DeadlineMsRole:
        return r.deadlineMs;
    case TotalVotersRole:
        return r.totalVoters;
    case CountsVisibleRole:
        return r.countsVisible;
    case HasVotedRole:
        return r.hasVoted;
    case LocalIsAuthorityRole:
        return r.localIsAuthority;
    case OptionCountRole:
        return r.optionCount;
    case OptionPercentageRole:
        return r.optionPercentage;
    case IsMyOptionRole:
        return r.isMyOption;
    case IsDraftSelectedRole:
        return r.isDraftSelected;
    case CanInteractOptionRole:
        return r.canInteractOption;
    case CanSubmitVoteRole:
        return r.canSubmitVote;
    case IsSubmitUpdateRole:
        return r.isSubmitUpdate;
    case SampleVotersRole:
        return r.sampleVoters;
    case HistoryCountRole:
        return r.historyCount;
    case HistoryExpandedRole:
        return r.historyExpanded;
    default:
        return {};
    }
}

Qt::ItemFlags MeetingPollModel::flags(const QModelIndex &index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled;
}

bool MeetingPollModel::applyStateJson(const QString &stateJson) {
    if (stateJson.trimmed().isEmpty()) {
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(stateJson.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }

    const QJsonObject root = doc.object();
    const bool isHost = root.value(QStringLiteral("local_is_host")).toBool(false);
    const bool isAuthority = root.value(QStringLiteral("local_is_authority")).toBool(isHost);

    std::vector<PollCardData> parsedPolls;
    const QJsonArray arr = root.value(QStringLiteral("polls")).toArray();
    parsedPolls.reserve(static_cast<std::size_t>(arr.size()));

    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject p = val.toObject();
        PollCardData card;
        card.pollId = p.value(QStringLiteral("poll_id")).toString();
        if (card.pollId.isEmpty()) {
            continue;
        }
        card.revision = static_cast<quint64>(p.value(QStringLiteral("rev")).toVariant().toULongLong());
        card.title = p.value(QStringLiteral("title")).toString();
        card.status = static_cast<cohavora::poll::PollStatus>(
            p.value(QStringLiteral("status_code")).toInt(0));
        card.choiceMode = static_cast<cohavora::poll::PollChoiceMode>(
            p.value(QStringLiteral("choice_mode")).toInt(0));
        card.minChoices = std::max(1, p.value(QStringLiteral("min_choices")).toInt(1));
        card.maxChoices = std::max(1, p.value(QStringLiteral("max_choices")).toInt(1));
        card.anonymous = p.value(QStringLiteral("anonymous")).toBool(false);
        card.allowChangeVote = p.value(QStringLiteral("allow_change_vote")).toBool(false);
        card.visibility = static_cast<cohavora::poll::PollResultVisibility>(
            p.value(QStringLiteral("visibility")).toInt(0));
        card.publishOnClose = p.value(QStringLiteral("publish_on_close")).toBool(false);
        card.createdAtMs = p.value(QStringLiteral("created_at_ms")).toVariant().toLongLong();
        card.deadlineMs = p.value(QStringLiteral("deadline_ms")).toVariant().toLongLong();
        if (!card.anonymous) {
            card.creatorIdentity = p.value(QStringLiteral("creator_identity")).toString();
        }
        card.totalVoters = p.value(QStringLiteral("total_voters")).toInt(0);
        card.totalVotes = p.value(QStringLiteral("total_votes")).toInt(0);
        card.countsVisible = p.value(QStringLiteral("counts_visible")).toBool(true);
        card.hasVoted = p.value(QStringLiteral("has_voted")).toBool(false);

        const QJsonArray myArr = p.value(QStringLiteral("my_options")).toArray();
        for (const QJsonValue &mv : myArr) {
            card.myOptions.push_back(mv.toInt(-1));
        }

        const QJsonArray optsArr = p.value(QStringLiteral("options")).toArray();
        card.options.reserve(static_cast<std::size_t>(optsArr.size()));
        for (const QJsonValue &ov : optsArr) {
            if (!ov.isObject()) {
                continue;
            }
            const QJsonObject o = ov.toObject();
            PollOptionRowData opt;
            opt.index = o.value(QStringLiteral("index")).toInt(static_cast<int>(card.options.size()));
            opt.text = o.value(QStringLiteral("text")).toString();
            opt.count = o.value(QStringLiteral("count")).toInt(0);
            opt.percentage = o.value(QStringLiteral("percentage")).toDouble(0.0);
            if (!card.anonymous && card.countsVisible) {
                const QJsonArray votersArr = o.value(QStringLiteral("voters")).toArray();
                for (const QJsonValue &vv : votersArr) {
                    const QString name = vv.toString();
                    if (!name.isEmpty()) {
                        opt.voters.push_back(name);
                    }
                }
            }
            card.options.push_back(std::move(opt));
        }
        parsedPolls.push_back(std::move(card));
    }

    setPolls(std::move(parsedPolls), isHost, isAuthority);
    return true;
}

void MeetingPollModel::setPolls(
    std::vector<PollCardData> polls,
    bool localIsHost,
    bool localIsAuthority) {
    _localIsHost = localIsHost;
    _localIsAuthority = localIsAuthority;
    _polls = std::move(polls);

    // Prune draft selections for polls that no longer exist or are no longer interactive.
    for (auto it = _draftSelections.begin(); it != _draftSelections.end();) {
        const PollCardData *p = findPollPtr(it.key());
        if (!p || !isOptionInteractive(*p)) {
            it = _draftSelections.erase(it);
        } else {
            // Seed or keep draft only if valid indices; if user hasn't edited, keep synced with myOptions.
            ++it;
        }
    }

    reconcileRows(buildTargetRows());

    const int unvoted = openUnvotedCount();
    if (unvoted != _lastOpenUnvotedCount) {
        _lastOpenUnvotedCount = unvoted;
        emit openUnvotedCountChanged(unvoted);
    }
    emit pollsUpdated();
}

void MeetingPollModel::setLocalAuthority(bool localIsHost, bool localIsAuthority) {
    if (_localIsHost == localIsHost && _localIsAuthority == localIsAuthority) {
        return;
    }
    _localIsHost = localIsHost;
    _localIsAuthority = localIsAuthority;
    reconcileRows(buildTargetRows());
    emit pollsUpdated();
}

bool MeetingPollModel::updateParticipantNames(QHash<QString, QString> names) {
    // Preserve names for past voters while always admitting the current roster.
    constexpr qsizetype rememberedNameLimit = 512;
    for (auto it = _participantNames.cbegin();
         it != _participantNames.cend() && names.size() < rememberedNameLimit; ++it) {
        if (!names.contains(it.key())) {
            names.insert(it.key(), it.value());
        }
    }
    if (names == _participantNames) {
        return false;
    }
    _participantNames = std::move(names);
    reconcileRows(buildTargetRows());
    return true;
}

QString MeetingPollModel::participantDisplayName(const QString &identity) const {
    return _participantNames.value(identity, identity);
}

void MeetingPollModel::clear() {
    _polls.clear();
    _participantNames.clear();
    _draftSelections.clear();
    if (!_rows.empty()) {
        beginResetModel();
        _rows.clear();
        endResetModel();
    }
    if (_lastOpenUnvotedCount != 0) {
        _lastOpenUnvotedCount = 0;
        emit openUnvotedCountChanged(0);
    }
    emit pollsUpdated();
}

bool MeetingPollModel::toggleDraftOption(const QString &pollId, int optionIndex) {
    const PollCardData *poll = findPollPtr(pollId);
    if (!poll || !isOptionInteractive(*poll)) {
        return false;
    }
    const bool validIdx = std::any_of(
        poll->options.begin(),
        poll->options.end(),
        [optionIndex](const PollOptionRowData &o) { return o.index == optionIndex; });
    if (!validIdx) {
        return false;
    }

    std::vector<std::int32_t> draft = draftSelection(pollId);
    if (poll->choiceMode == cohavora::poll::PollChoiceMode::SingleChoice) {
        draft = {optionIndex};
    } else {
        const auto found = std::find(draft.begin(), draft.end(), optionIndex);
        if (found != draft.end()) {
            draft.erase(found);
        } else {
            if (static_cast<int>(draft.size()) >= std::max(1, poll->maxChoices)) {
                return false;
            }
            draft.push_back(optionIndex);
            std::sort(draft.begin(), draft.end());
        }
    }
    _draftSelections.insert(pollId, std::move(draft));
    reconcileRows(buildTargetRows());
    return true;
}

void MeetingPollModel::clearDraftSelection(const QString &pollId) {
    if (_draftSelections.remove(pollId)) {
        reconcileRows(buildTargetRows());
    }
}

std::vector<std::int32_t> MeetingPollModel::draftSelection(const QString &pollId) const {
    const auto it = _draftSelections.constFind(pollId);
    if (it != _draftSelections.constEnd()) {
        return it.value();
    }
    if (const PollCardData *poll = findPollPtr(pollId)) {
        return poll->myOptions;
    }
    return {};
}

bool MeetingPollModel::canSubmitVote(const QString &pollId) const {
    const PollCardData *poll = findPollPtr(pollId);
    if (!poll) {
        return false;
    }
    return computeCanSubmit(*poll, draftSelection(pollId));
}

void MeetingPollModel::toggleHistoryExpanded() {
    _historyExpanded = !_historyExpanded;
    reconcileRows(buildTargetRows());
}

void MeetingPollModel::refreshOpenCountdowns() {
    for (std::size_t i = 0; i < _rows.size(); ++i) {
        const PollFlatRow &r = _rows[i];
        if (r.kind == PollRowKind::PollHeader &&
            r.status == cohavora::poll::PollStatus::Open &&
            r.deadlineMs > 0) {
            const QModelIndex idx = index(static_cast<int>(i));
            emit dataChanged(idx, idx, {DeadlineMsRole});
        }
    }
}

bool MeetingPollModel::hasActiveTimedOpenPoll() const noexcept {
    return std::any_of(
        _polls.begin(),
        _polls.end(),
        [](const PollCardData &p) {
            return p.status == cohavora::poll::PollStatus::Open && p.deadlineMs > 0;
        });
}

int MeetingPollModel::openUnvotedCount() const noexcept {
    int count = 0;
    for (const PollCardData &p : _polls) {
        if (p.status == cohavora::poll::PollStatus::Open && !p.hasVoted) {
            ++count;
        }
    }
    return count;
}

std::optional<PollCardData> MeetingPollModel::findPoll(const QString &pollId) const {
    if (const PollCardData *p = findPollPtr(pollId)) {
        return *p;
    }
    return std::nullopt;
}

std::optional<PollCardData> MeetingPollModel::latestPublishedPoll() const {
    const PollCardData *best = nullptr;
    for (const PollCardData &p : _polls) {
        if (p.status == cohavora::poll::PollStatus::Published) {
            if (!best || p.revision >= best->revision) {
                best = &p;
            }
        }
    }
    return best ? std::optional<PollCardData>(*best) : std::nullopt;
}

const PollCardData *MeetingPollModel::findPollPtr(const QString &pollId) const noexcept {
    for (const PollCardData &p : _polls) {
        if (p.pollId == pollId) {
            return &p;
        }
    }
    return nullptr;
}

bool MeetingPollModel::isHistoryStatus(cohavora::poll::PollStatus status) noexcept {
    return status == cohavora::poll::PollStatus::Archived ||
           status == cohavora::poll::PollStatus::Cancelled;
}

bool MeetingPollModel::isOptionInteractive(const PollCardData &poll) noexcept {
    return poll.status == cohavora::poll::PollStatus::Open &&
           (!poll.hasVoted || poll.allowChangeVote);
}

bool MeetingPollModel::computeCanSubmit(
    const PollCardData &poll,
    const std::vector<std::int32_t> &draft) const {
    if (!isOptionInteractive(poll)) {
        return false;
    }
    const int minC = poll.choiceMode == cohavora::poll::PollChoiceMode::SingleChoice
        ? 1
        : std::max(1, poll.minChoices);
    const int maxC = poll.choiceMode == cohavora::poll::PollChoiceMode::SingleChoice
        ? 1
        : std::max(minC, poll.maxChoices);
    const int count = static_cast<int>(draft.size());
    if (count < minC || count > maxC) {
        return false;
    }
    if (poll.hasVoted) {
        std::vector<std::int32_t> sortedDraft = draft;
        std::vector<std::int32_t> sortedMine = poll.myOptions;
        std::sort(sortedDraft.begin(), sortedDraft.end());
        std::sort(sortedMine.begin(), sortedMine.end());
        return sortedDraft != sortedMine;
    }
    return true;
}

std::vector<PollFlatRow> MeetingPollModel::buildTargetRows() const {
    std::vector<PollFlatRow> out;
    std::vector<const PollCardData *> activePolls;
    std::vector<const PollCardData *> historyPolls;

    // Order newest first within active and history groups.
    for (auto it = _polls.rbegin(); it != _polls.rend(); ++it) {
        if (isHistoryStatus(it->status)) {
            historyPolls.push_back(&(*it));
        } else {
            activePolls.push_back(&(*it));
        }
    }

    auto appendCard = [this, &out](const PollCardData &poll) {
        const std::vector<std::int32_t> draft = draftSelection(poll.pollId);
        const bool interactive = isOptionInteractive(poll);
        const bool canSubmit = computeCanSubmit(poll, draft);

        PollFlatRow hdr;
        hdr.rowKey = QStringLiteral("H:") + poll.pollId;
        hdr.kind = PollRowKind::PollHeader;
        hdr.pollId = poll.pollId;
        hdr.title = poll.title;
        hdr.status = poll.status;
        hdr.choiceMode = poll.choiceMode;
        hdr.minChoices = poll.minChoices;
        hdr.maxChoices = poll.maxChoices;
        hdr.anonymous = poll.anonymous;
        hdr.allowChangeVote = poll.allowChangeVote;
        hdr.visibility = poll.visibility;
        hdr.deadlineMs = poll.deadlineMs;
        hdr.totalVoters = poll.totalVoters;
        hdr.countsVisible = poll.countsVisible;
        hdr.hasVoted = poll.hasVoted;
        hdr.localIsAuthority = _localIsAuthority;
        out.push_back(std::move(hdr));

        for (const PollOptionRowData &opt : poll.options) {
            PollFlatRow row;
            row.rowKey = QStringLiteral("O:%1:%2").arg(poll.pollId).arg(opt.index);
            row.kind = PollRowKind::PollOption;
            row.pollId = poll.pollId;
            row.optionIndex = opt.index;
            row.optionText = opt.text;
            row.status = poll.status;
            row.choiceMode = poll.choiceMode;
            row.anonymous = poll.anonymous;
            row.countsVisible = poll.countsVisible;
            row.hasVoted = poll.hasVoted;
            row.optionCount = opt.count;
            row.optionPercentage = opt.percentage;
            row.isMyOption = std::find(
                poll.myOptions.begin(), poll.myOptions.end(), opt.index) != poll.myOptions.end();
            row.isDraftSelected = std::find(
                draft.begin(), draft.end(), opt.index) != draft.end();
            row.canInteractOption = interactive;
            row.sampleVoters.reserve(opt.voters.size());
            for (const auto &identity : opt.voters) {
                row.sampleVoters.push_back(participantDisplayName(identity));
            }
            out.push_back(std::move(row));
        }

        PollFlatRow footer;
        footer.rowKey = QStringLiteral("F:") + poll.pollId;
        footer.kind = PollRowKind::PollFooter;
        footer.pollId = poll.pollId;
        footer.title = poll.title;
        footer.status = poll.status;
        footer.anonymous = poll.anonymous;
        footer.countsVisible = poll.countsVisible;
        footer.totalVoters = poll.totalVoters;
        footer.hasVoted = poll.hasVoted;
        footer.localIsAuthority = _localIsAuthority;
        footer.canInteractOption = interactive;
        footer.canSubmitVote = canSubmit;
        footer.isSubmitUpdate = poll.hasVoted && poll.allowChangeVote;
        out.push_back(std::move(footer));
    };

    for (const PollCardData *p : activePolls) {
        appendCard(*p);
    }

    if (!historyPolls.empty()) {
        PollFlatRow histHdr;
        histHdr.rowKey = QStringLiteral("HIST_HDR");
        histHdr.kind = PollRowKind::HistorySectionHeader;
        histHdr.historyCount = static_cast<int>(historyPolls.size());
        histHdr.historyExpanded = _historyExpanded;
        out.push_back(std::move(histHdr));

        if (_historyExpanded) {
            for (const PollCardData *p : historyPolls) {
                appendCard(*p);
            }
        }
    }

    return out;
}

void MeetingPollModel::reconcileRows(std::vector<PollFlatRow> nextRows) {
    if (_rows.empty() && nextRows.empty()) {
        return;
    }
    if (_rows.empty()) {
        beginInsertRows(QModelIndex(), 0, static_cast<int>(nextRows.size()) - 1);
        _rows = std::move(nextRows);
        endInsertRows();
        return;
    }
    if (nextRows.empty()) {
        beginRemoveRows(QModelIndex(), 0, static_cast<int>(_rows.size()) - 1);
        _rows.clear();
        endRemoveRows();
        return;
    }

    // Check if the surviving keys maintain relative order (e.g., vote updates,
    // new poll insertion, history expand/collapse, poll removal).
    QSet<QString> nextKeys;
    nextKeys.reserve(static_cast<int>(nextRows.size()));
    for (const PollFlatRow &r : nextRows) {
        nextKeys.insert(r.rowKey);
    }

    QHash<QString, int> nextOrder;
    nextOrder.reserve(static_cast<int>(nextRows.size()));
    for (int i = 0; i < static_cast<int>(nextRows.size()); ++i) {
        nextOrder.insert(nextRows[static_cast<std::size_t>(i)].rowKey, i);
    }

    int lastIdx = -1;
    bool orderPreserved = true;
    for (const PollFlatRow &oldRow : _rows) {
        const auto it = nextOrder.constFind(oldRow.rowKey);
        if (it == nextOrder.constEnd()) {
            continue;
        }
        if (it.value() < lastIdx) {
            orderPreserved = false;
            break;
        }
        lastIdx = it.value();
    }

    if (!orderPreserved) {
        beginResetModel();
        _rows = std::move(nextRows);
        endResetModel();
        return;
    }

    // Step 1: Remove contiguous runs of vanished rows from back to front.
    int rowIdx = static_cast<int>(_rows.size()) - 1;
    while (rowIdx >= 0) {
        if (!nextKeys.contains(_rows[static_cast<std::size_t>(rowIdx)].rowKey)) {
            int runStart = rowIdx;
            while (runStart > 0 &&
                   !nextKeys.contains(_rows[static_cast<std::size_t>(runStart - 1)].rowKey)) {
                --runStart;
            }
            beginRemoveRows(QModelIndex(), runStart, rowIdx);
            _rows.erase(_rows.begin() + runStart, _rows.begin() + rowIdx + 1);
            endRemoveRows();
            rowIdx = runStart - 1;
        } else {
            --rowIdx;
        }
    }

    // Step 2: Walk target rows, updating matching slots in place and inserting new runs.
    std::size_t cursor = 0;
    while (cursor < nextRows.size()) {
        if (cursor < _rows.size() && _rows[cursor].rowKey == nextRows[cursor].rowKey) {
            if (_rows[cursor] != nextRows[cursor]) {
                _rows[cursor] = nextRows[cursor];
                const QModelIndex qIdx = index(static_cast<int>(cursor));
                emit dataChanged(qIdx, qIdx);
            }
            ++cursor;
            continue;
        }

        std::size_t runEnd = cursor + 1;
        while (runEnd < nextRows.size() &&
               (cursor >= _rows.size() || nextRows[runEnd].rowKey != _rows[cursor].rowKey)) {
            ++runEnd;
        }
        beginInsertRows(
            QModelIndex(),
            static_cast<int>(cursor),
            static_cast<int>(runEnd) - 1);
        _rows.insert(
            _rows.begin() + static_cast<std::ptrdiff_t>(cursor),
            nextRows.begin() + static_cast<std::ptrdiff_t>(cursor),
            nextRows.begin() + static_cast<std::ptrdiff_t>(runEnd));
        endInsertRows();
        cursor = runEnd;
    }
}

} // namespace MeetingUI
