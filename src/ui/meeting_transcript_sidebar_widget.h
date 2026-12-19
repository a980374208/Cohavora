// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_transcript_types.h"
#include "src/net/session_manager.h"

#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QTextBrowser>
#include <QtWidgets/QWidget>

namespace MeetingUI::Window {
class AppSurfaceHost;
}

namespace OpenMeeting {

class MeetingTranscriptFilterProxyModel;
class MeetingTranscriptItemDelegate;
class MeetingTranscriptModel;

/**
 * @brief Real-time multi-party transcription and post-meeting structured minutes sidebar (strictly follows View + Delegate + Model architecture).
 */
class MeetingTranscriptSidebarWidget final : public QWidget {
    Q_OBJECT
public:
    explicit MeetingTranscriptSidebarWidget(QWidget *parent = nullptr);
    ~MeetingTranscriptSidebarWidget() override = default;

    void setMeetingInfo(const QString &meetingId, const QString &meetingTitle);
    void setTranscriptionStatus(bool localRunning, bool roomAgentOnline, const QString &agentName = QString());
    void setDisplayMode(LiveCaptionDisplayMode mode);

    void upsertTranscript(const MeetingTranscriptItem &item);
    void setPersistedArchive(const MeetingTranscriptArchive &archive);
    [[nodiscard]] MeetingTranscriptArchive buildArchiveSnapshot() const;

    void setMinutesDocument(const MeetingMinutesDocument &minutes);
    void setMinutesGenerating(bool generating);
    void showMinutesError(const QString &safeError);
    [[nodiscard]] const MeetingMinutesDocument &minutesDocument() const { return _minutes; }

    void switchToTranscriptTab();
    void switchToMinutesTab();
    void clearAll();

    [[nodiscard]] MeetingTranscriptModel *model() const { return _model; }
    [[nodiscard]] MeetingTranscriptFilterProxyModel *proxyModel() const { return _proxyModel; }
    [[nodiscard]] QListView *transcriptListView() const { return _listView; }

    [[nodiscard]] static QString renderMinutesMarkdownToHtml(const QString &markdown);

signals:
    void closeRequested();
    void toggleTranscriptionRequested();
    void generateMinutesRequested();
    void minutesEdited(const OpenMeeting::MeetingMinutesDocument &minutes);
    void archiveDirty();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void setupUi();
    void syncStandaloneSurfaceHost();
    [[nodiscard]] MeetingUI::Window::AppSurfaceHost *resolveActiveSurfaceHost() const;
    void syncSpeakerCombo();
    void syncThemeVisuals();
    void syncLeftEdgeShadowStrip();
    void refreshMinutesView();
    void updateTranscriptMeta();
    void onContextMenuRequested(const QPoint &pos);
    void onToggleEditMinutesClicked();
    void onExportTranscriptClicked();
    void onExportFullArchiveClicked();

    QString _meetingId;
    QString _meetingTitle;
    MeetingMinutesDocument _minutes;
    bool _localRunning = false;
    bool _roomAgentOnline = false;
    bool _minutesGenerating = false;
    bool _editingMinutes = false;
    bool _isAtBottom = true;

    QWidget *_header = nullptr;
    QLabel *_titleLabel = nullptr;
    QLabel *_statusBadgeLabel = nullptr;
    QPushButton *_toggleTranscribeBtn = nullptr;
    QPushButton *_closeBtn = nullptr;

    QPushButton *_transcriptTabBtn = nullptr;
    QPushButton *_minutesTabBtn = nullptr;
    QStackedWidget *_pageStack = nullptr;

    // Page 0: Live Transcript (MVD)
    QLineEdit *_searchEdit = nullptr;
    QComboBox *_speakerCombo = nullptr;
    QStackedWidget *_transcriptBodyStack = nullptr;
    QLabel *_emptyTranscriptHint = nullptr;
    MeetingTranscriptModel *_model = nullptr;
    MeetingTranscriptFilterProxyModel *_proxyModel = nullptr;
    MeetingTranscriptItemDelegate *_delegate = nullptr;
    QListView *_listView = nullptr;
    QLabel *_countLabel = nullptr;
    QPushButton *_generateMinutesBtn = nullptr;
    QPushButton *_exportTranscriptBtn = nullptr;
    QTimer *_relayoutTimer = nullptr;
    QWidget *_glassTint = nullptr;
    QWidget *_leftEdgeShadowStrip = nullptr;
    QPointer<MeetingUI::Window::AppSurfaceHost> _standaloneSurfaceHost;

    // Page 1: Structured Minutes
    QLabel *_minutesMetaLabel = nullptr;
    QPushButton *_refreshMinutesBtn = nullptr;
    QPushButton *_editMinutesBtn = nullptr;
    QPushButton *_exportMinutesBtn = nullptr;
    QStackedWidget *_minutesStack = nullptr;
    QTextBrowser *_minutesPreview = nullptr;
    QPlainTextEdit *_minutesEditor = nullptr;
};

} // namespace OpenMeeting
