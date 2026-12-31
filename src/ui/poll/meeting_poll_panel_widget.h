// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/poll/poll_protocol.h"
#include "src/ui/app_theme.h"
#include "src/ui/poll/meeting_poll_model.h"

#include <QtCore/QPersistentModelIndex>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtWidgets/QWidget>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QEvent;
class QHideEvent;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSpinBox;
class QStackedWidget;
class QTimer;
class QToolButton;

namespace MeetingUI {

class PollDraftOptionDelegate;
class PollDraftOptionsModel;
class PollItemDelegate;

class MeetingPollPanelWidget final : public QWidget {
    Q_OBJECT
public:
    using ExportSnapshotFn = std::function<void(
        const QString &pollId,
        cohavora::poll::PollExportFormat format,
        std::function<void(std::optional<QString>)> onDone)>;

    explicit MeetingPollPanelWidget(QWidget *parent = nullptr);
    ~MeetingPollPanelWidget() override = default;

    void setExportProvider(ExportSnapshotFn provider);
    void setTone(AppTheme::Tone tone);
    void setEmbeddedMode(bool embedded);
    [[nodiscard]] bool isEmbeddedMode() const noexcept { return _embeddedMode; }
    void setWindowModeToggleVisible(bool visible);
    void updateParticipantNames(QHash<QString, QString> names);
    [[nodiscard]] QWidget *headerBar() const noexcept { return _headerBar; }
    void clear();
    void revealPoll(const QString &pollId);

    [[nodiscard]] MeetingPollModel *model() const noexcept { return _model; }
    [[nodiscard]] QListView *listView() const noexcept { return _listView; }
    [[nodiscard]] int openUnvotedCount() const noexcept {
        return _model ? _model->openUnvotedCount() : 0;
    }
    [[nodiscard]] bool localIsAuthority() const noexcept { return _localIsAuthority; }

public slots:
    void onStateJson(const QString &stateJson, quint64 revision = 0);
    void onAuthorityChanged(const QString &hostIdentity, bool localIsAuthority);
    void onActionResult(bool ok, const QString &errorCode, const QString &pollId = {});
    void onDetailResult(
        quint64 requestId,
        bool ok,
        const QString &pollId,
        const QString &detailJson,
        const QString &errorCode = {});
    void presentExportSaveDialog(
        const QString &pollId,
        cohavora::poll::PollExportFormat format,
        const QString &content);
    void openCreatePollDialog();

signals:
    void createPollRequested(const QString &createSpecJson);
    void castVoteRequested(const QString &pollId, const std::vector<std::int32_t> &optionIndices);
    void managePollRequested(const QString &pollId, cohavora::poll::PollManageAction action);
    void detailRequested(const QString &pollId, std::uint32_t offset, quint64 requestId);
    void exportSnapshotRequested(const QString &pollId, cohavora::poll::PollExportFormat format);
    void openUnvotedCountChanged(int count);
    void publishedPollBannerReady(const MeetingUI::PollCardData &poll);
    void detachWindowRequested();
    void embedWindowRequested();
    void closeRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    enum class SubPage {
        PollList = 0,
        CreatePoll = 1,
        VoterDetail = 2,
    };

    void buildUi();
    QWidget *buildListPage();
    QWidget *buildCreatePollPage();
    QWidget *buildVoterDetailPage();
    void switchSubPage(SubPage page);
    void resetCreateDraftForm();
    void syncDraftOptionBounds();
    void submitCreateDraft();
    void syncLeftEdgeShadowStrip();
    void updateWindowModeButtonVisual();
    void updateEmptyState();
    void syncCountdownTimer();
    void showFeedback(const QString &message, bool isError);
    void triggerExportMenu(const QString &pollId, const QPoint &globalPos);
    QModelIndex footerFor(const QString &pollId) const;
    void showPollActions(const QModelIndex &index);
    void triggerExportFormat(const QString &pollId, cohavora::poll::PollExportFormat format);
    struct ExportRequest;
    void retireExport();
    void showExportDialog(std::shared_ptr<const ExportRequest> request, cohavora::poll::PollExportFormat format,
                          const QString &content);
    void requestVoterPage();
    void resetVoterDetail();
    void refreshVoterRows();
    void refreshVoterPageButton();
    void applyToneStyles();
    void retranslateUi();

    AppTheme::Tone _tone = AppTheme::Tone::Light;
    bool _embeddedMode = true;
    bool _windowModeToggleVisible = true;
    bool _localIsAuthority = false;
    SubPage _subPage = SubPage::PollList;
    quint64 _lastRevision = 0;
    QString _lastBannerPollId;
    quint64 _lastBannerRev = 0;
    QString _detailPollId;
    QPersistentModelIndex _detailFooter;
    std::vector<QStringList> _detailVoterIds;
    quint64 _detailRequestId = 0;
    std::uint32_t _detailOffset = 0;
    bool _detailLoading = false;
    bool _detailHasMore = false;
    bool _detailFailed = false;
    int _lastLayoutWidth = -1;

    ExportSnapshotFn _exportProvider;
    std::shared_ptr<const ExportRequest> _exportRequest;

    QWidget *_glassTint = nullptr;
    QWidget *_leftEdgeShadowStrip = nullptr;
    QWidget *_headerBar = nullptr;
    QToolButton *_backBtn = nullptr;
    QLabel *_titleLabel = nullptr;
    QPushButton *_createBtn = nullptr;
    QToolButton *_windowModeBtn = nullptr;
    QToolButton *_closeBtn = nullptr;
    QLabel *_feedbackLabel = nullptr;
    QTimer *_feedbackTimer = nullptr;

    QStackedWidget *_pageStack = nullptr;

    // SubPage::PollList
    QListView *_listView = nullptr;
    MeetingPollModel *_model = nullptr;
    PollItemDelegate *_delegate = nullptr;
    QLabel *_emptyLabel = nullptr;

    // SubPage::CreatePoll (embedded form, MVD options list)
    QLabel *_draftQuestionLabel = nullptr;
    QLineEdit *_draftTitleEdit = nullptr;
    QLabel *_draftOptionsLabel = nullptr;
    QPushButton *_draftAddOptionBtn = nullptr;
    PollDraftOptionsModel *_draftOptionsModel = nullptr;
    PollDraftOptionDelegate *_draftOptionsDelegate = nullptr;
    QListView *_draftOptionsView = nullptr;
    QLabel *_draftModeLabel = nullptr;
    QComboBox *_draftChoiceModeCombo = nullptr;
    QWidget *_draftMultiBoundsRow = nullptr;
    QLabel *_draftMinLabel = nullptr;
    QSpinBox *_draftMinSpin = nullptr;
    QLabel *_draftMaxLabel = nullptr;
    QSpinBox *_draftMaxSpin = nullptr;
    QLabel *_draftVisLabel = nullptr;
    QComboBox *_draftVisibilityCombo = nullptr;
    QLabel *_draftDurationLabel = nullptr;
    QComboBox *_draftDurationCombo = nullptr;
    QCheckBox *_draftAnonymousCheck = nullptr;
    QCheckBox *_draftAllowChangeCheck = nullptr;
    QCheckBox *_draftPublishOnCloseCheck = nullptr;
    QLabel *_draftErrorLabel = nullptr;
    QPushButton *_draftCancelBtn = nullptr;
    QPushButton *_draftSubmitBtn = nullptr;

    // SubPage::VoterDetail (embedded MVD voter list)
    QLabel *_detailSubtitleLabel = nullptr;
    QListView *_detailListView = nullptr;
    QPushButton *_detailMoreBtn = nullptr;

    QTimer *_countdownTimer = nullptr;
    QTimer *_relayoutTimer = nullptr;
};

} // namespace MeetingUI
