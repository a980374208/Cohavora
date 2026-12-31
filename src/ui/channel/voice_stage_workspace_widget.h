// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/video_demand_types.h"
#include "src/net/guild_types.h"
#include "src/render/render_diagnostics.h"
#include "src/render/video_render_session.h"
#include "src/ui/channel/channel_message_view.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/render/video_canvas.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <atomic>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace OpenMeeting {
class ChannelChatController;
class ChannelVoiceSessionController;
class GuildCatalogController;
class MeetingCoordinator;
} // namespace OpenMeeting

namespace MeetingUI {

enum class VoiceStageLayoutMode : int {
    FreeMode = 0,
    ShareFocus = 1,
    GridView = 2,
};

struct VoiceStageMemberEntry {
    QString userId;
    QString displayName;
    QString roleBadge;
    bool isSelf = false;
    bool speaking = false;
    bool selfMuted = false;
    bool selfDeafened = false;
    bool serverMuted = false;
    bool locallyMuted = false;
    bool screenSharing = false;
    QString shareTitle;
    bool cameraOn = false;

    bool operator==(const VoiceStageMemberEntry &) const = default;
};

enum VoiceStageTileRole : int {
    StageMemberUserIdRole = Qt::UserRole + 1,
    StageMemberDisplayNameRole,
    StageMemberRoleBadgeRole,
    StageMemberIsSelfRole,
    StageMemberSpeakingRole,
    StageMemberSelfMutedRole,
    StageMemberSelfDeafenedRole,
    StageMemberServerMutedRole,
    StageMemberLocallyMutedRole,
    StageMemberScreenSharingRole,
    StageMemberShareTitleRole,
    StageMemberCameraOnRole,
    StageMemberIsFocusedStreamRole,
};

class VoiceStageTileModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit VoiceStageTileModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setMembers(std::vector<VoiceStageMemberEntry> members, const QString &focusedUserId);
    void setFocusedUserId(const QString &focusedUserId);
    const std::vector<VoiceStageMemberEntry> &members() const noexcept { return _members; }

private:
    std::vector<VoiceStageMemberEntry> _members;
    QString _focusedUserId;
};

class VoiceStageTileDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit VoiceStageTileDelegate(bool gridFullSize, QObject *parent = nullptr);

    void setGridFullSize(bool fullSize) noexcept { _gridFullSize = fullSize; }
    static QRect watchButtonRect(const QRect &cardRect, bool gridFullSize);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void tileDoubleClicked(const QString &userId);
    void watchStreamToggled(const QString &userId);

private:
    bool _gridFullSize = false;
    mutable ChannelUi::IconBank _icons;
};

class VoiceStageDrawerDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit VoiceStageDrawerDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void memberContextMenuRequested(const QString &userId,
                                    const QString &displayName,
                                    const QPoint &globalPos);

private:
    mutable ChannelUi::IconBank _icons;
};

// Lightweight QPainter-only Dual Hero Cards shown in pure voice state (zero VideoCanvas / GPU swapchain!).
class PureVoiceDualHeroWidget final : public QWidget {
    Q_OBJECT
public:
    explicit PureVoiceDualHeroWidget(QWidget *parent = nullptr);

    void setMembers(const std::vector<VoiceStageMemberEntry> &members);
    void refreshTheme();
    void retranslateUi();

signals:
    void inviteFriendsClicked();
    void startScreenShareClicked();
    void memberContextMenuRequested(const QString &userId,
                                    const QString &displayName,
                                    const QPoint &globalPos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct CardLayout {
        QRect leftHeroCard;
        QRect rightActionCard;
        QRect invitePillBtn;
        QRect sharePillBtn;
    };
    CardLayout computeCards() const;
    void layoutActionButtons();

    std::vector<VoiceStageMemberEntry> _members;
    QPushButton *_inviteBtn = nullptr;
    QPushButton *_shareBtn = nullptr;
    ChannelUi::IconBank _icons;
};

// CPU fallback video frame surface (used only if GPU VideoCanvas is unavailable on the host)
class CpuFallbackVideoViewport final : public QWidget {
    Q_OBJECT
public:
    explicit CpuFallbackVideoViewport(QWidget *parent = nullptr);

    void setFrame(const QImage &frame);
    void clearFrame();

signals:
    void viewportResized();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QImage _frame;
};

// Workspace View C: Fig.2 Dark Voice & Screen Share Stage + 316px Collapsible Voice Text Chat
class VoiceStageWorkspaceWidget final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kVoiceChatColumnWidth = 316;

    VoiceStageWorkspaceWidget(OpenMeeting::GuildCatalogController *guildCatalog,
                              OpenMeeting::ChannelChatController *channelChat,
                              OpenMeeting::ChannelVoiceSessionController *voiceSession,
                              QWidget *parent = nullptr);
    ~VoiceStageWorkspaceWidget() override;

    void setViewedVoiceChannel(const QString &guildId,
                               const QString &voiceChannelId,
                               const QString &lastTextChannelId,
                               const QString &lastTextChannelName);
    void setLastTextChannelAnchor(const QString &textChannelId, const QString &textChannelName);

    void syncStageState(const QSet<QString> &speakingUserIds,
                        const QSet<QString> &locallyMutedUserIds);
    void handleBackgroundVoiceUpdate(const QSet<QString> &speakingUserIds,
                                     const QSet<QString> &locallyMutedUserIds,
                                     bool inVoiceChannel);
    void syncVoiceChannelChat();
    void insertMentionIntoVoiceChat(const QString &displayName, const QString &userId = {});
    bool isVoiceChatVisible() const noexcept { return _voiceChatVisible; }
    void setVoiceChatVisible(bool visible);
    void focusVoiceChatInput();
    void watchMemberStream(const QString &userId);
    void clearWatchedStream();
    void toggleWatchMemberStream(const QString &userId);
    const QString &watchedStreamUserId() const noexcept { return _focusedStreamUserId; }

    // Exposed for tests / verification: strictly nullptr in idle and pure-voice states!
    livekit::render::VideoCanvas *activeVideoCanvasForInspection() const noexcept { return _videoCanvas; }

    void refreshTheme();
    void retranslateUi();

signals:
    void returnToTextChannelRequested(const QString &guildId, const QString &textChannelId);
    void inviteToVoiceChannelRequested(const QString &guildId,
                                       const QString &voiceChannelId,
                                       const QString &voiceChannelName);
    void screenShareActionRequested();
    void joinVoiceChannelRequested(const QString &guildId, const QString &voiceChannelId);
    void memberContextMenuRequested(const QString &guildId,
                                    const QString &userId,
                                    const QString &displayName,
                                    const QString &voiceChannelId,
                                    const QPoint &globalPos);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    struct ActiveStreamTarget {
        bool valid = false;
        bool isLocalScreenShare = false;
        bool isLocalCamera = false;
        bool isScreenShare = false;
        bool awaitingRemoteSubscription = false;
        bool hasSystemAudio = false;
        QString userId;
        QString displayName;
        QString title;
        QString qualityText;
        std::string renderKey;
        livekit::TrackKey remoteTrackKey;
        livekit::TrackTicket remoteTrackTicket;
        livekit::MediaBindingKey remoteBindingKey;
        livekit::MediaBindingTicket remoteBindingTicket;
        std::shared_ptr<livekit::Track> remoteTrack;
    };

    ActiveStreamTarget resolveActiveStreamTarget(const std::vector<VoiceStageMemberEntry> &members) const;
    void ensureVideoPipeline();
    void teardownVideoPipeline();
    void submitViewportIntentIfChanged(OpenMeeting::MeetingCoordinator *coord, livekit::ViewportIntent intent);
    void submitHiddenViewportIntent();
    void syncVideoCanvasGeometryAndTiles();
    void activateGpuBackendOnCanvasReady();
    void fallbackToCpuVideoBackend();
    void syncVideoPipelineBindings(const ActiveStreamTarget &target);
    void onVideoRenderTick();
    void layoutFloatingStageAnchors();
    void setLayoutMode(VoiceStageLayoutMode mode);
    void markVoiceChatReadIfVisible(qint64 minSeq = 0);
    void updateChatToggleButtonIcon();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    OpenMeeting::ChannelChatController *_channelChat = nullptr;
    OpenMeeting::ChannelVoiceSessionController *_voiceSession = nullptr;

    QString _guildId;
    QString _voiceChannelId;
    QString _voiceChannelName;
    QString _lastTextChannelId;
    QString _lastTextChannelName;
    QString _focusedStreamUserId;
    QSet<QString> _lastSpeakingUserIds;
    QSet<QString> _lastLocallyMutedUserIds;
    bool _remoteViewportSubscribed = false;
    bool _wasLocalShareActive = false;
    bool _wasLocalCamActive = false;
    uint64_t _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();

    VoiceStageLayoutMode _layoutMode = VoiceStageLayoutMode::FreeMode;
    bool _voiceChatVisible = true;
    bool _voiceChatHasUnread = false;
    bool _allMembersDrawerVisible = false;

    // Stage Center Column
    QWidget *_stageCenterCol = nullptr;
    QLabel *_stageSpeakerIconLabel = nullptr;
    QLabel *_stageTitleLabel = nullptr;
    QPushButton *_modeFreeBtn = nullptr;
    QPushButton *_modeFocusBtn = nullptr;
    QPushButton *_modeGridBtn = nullptr;
    QPushButton *_topShareBtn = nullptr;
    QPushButton *_topChatToggleBtn = nullptr;

    QWidget *_stageBodyHost = nullptr;
    PureVoiceDualHeroWidget *_pureVoiceHero = nullptr;

    // Video / Screen Share container (shown ONLY when active stream exists)
    QWidget *_videoShareSection = nullptr;
    QWidget *_hudOverlayBar = nullptr;
    QLabel *_hudLiveBadge = nullptr;
    QLabel *_hudStreamTitleLabel = nullptr;
    QLabel *_hudProcessAudioTag = nullptr;
    QLabel *_hudQualityTag = nullptr;
    QSlider *_hudStreamVolumeSlider = nullptr;
    QLabel *_hudStreamVolumeValLabel = nullptr;
    QPushButton *_hudStopWatchingBtn = nullptr;
    QString _hudBoundSharerUserId;

    CpuFallbackVideoViewport *_videoViewportHost = nullptr;
    livekit::render::VideoCanvas *_videoCanvas = nullptr; // strictly nullptr when pure voice / idle!
    livekit::render::RenderDiagnostics _renderDiagnostics;
    std::unique_ptr<livekit::render::VideoRenderSession> _renderSession;
    std::atomic<bool> _usingGpuBackend{false};
    QTimer _renderPullTimer;
    std::string _activeRenderKey;
    bool _localSharePreviewDelivered = false;
    uint64_t _localSharePreviewGeneration = 0;
    uint64_t _viewportViewRevision = 1;
    uint64_t _selectionPolicyRevision = 1;
    std::optional<livekit::ViewportIntent> _lastSubmittedViewport;

    // Member card strip / grid (100% MVD)
    QListView *_tileListView = nullptr;
    VoiceStageTileModel *_tileModel = nullptr;
    VoiceStageTileDelegate *_tileDelegate = nullptr;

    // Floating bottom anchors & expandable All-Members MVD drawer
    QPushButton *_backToTextPillBtn = nullptr;
    QPushButton *_allMembersDrawerBtn = nullptr;
    QFrame *_allMembersDrawerFrame = nullptr;
    QListView *_drawerListView = nullptr;
    VoiceStageDrawerDelegate *_drawerDelegate = nullptr;

    // Right 316px Collapsible Voice-Channel Collaboration Chat Column
    QWidget *_voiceChatCol = nullptr;
    QLabel *_voiceChatTitleLabel = nullptr;
    QPushButton *_voiceChatCloseBtn = nullptr;
    QLabel *_voiceChatHintLabel = nullptr;
    QListView *_voiceChatListView = nullptr;
    ChannelMessageListModel *_voiceChatModel = nullptr;
    ChannelMessageItemDelegate *_voiceChatDelegate = nullptr;
    ChannelChatComposerWidget *_voiceChatComposer = nullptr;

    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
