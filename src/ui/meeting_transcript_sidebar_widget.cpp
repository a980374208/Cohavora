// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_transcript_sidebar_widget.h"

#include "src/core/meeting_transcript_store.h"
#include "src/ui/app_theme.h"
#include "src/ui/meeting_transcript_item_delegate.h"
#include "src/ui/meeting_transcript_model.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtGui/QClipboard>
#include <QtGui/QResizeEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;

namespace {

QString formatInlineMarkdownHtml(const QString &escapedText) {
    QString out = escapedText;
    static const QRegularExpression codeRx(QStringLiteral("`([^`]+)`"));
    out.replace(codeRx, QStringLiteral(
        "<code style=\"padding:1px 4px;border-radius:3px;font-family:Consolas,monospace;\">\\1</code>"));
    static const QRegularExpression boldRx(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    out.replace(boldRx, QStringLiteral("<b>\\1</b>"));
    return out;
}

} // namespace

MeetingTranscriptSidebarWidget::MeetingTranscriptSidebarWidget(QWidget *parent)
    : QWidget(parent) {
    setupUi();
    Theme::observeChanges(*this, [this]() { syncThemeVisuals(); });
    syncThemeVisuals();
}

void MeetingTranscriptSidebarWidget::setupUi() {
    setMinimumWidth(300);
    setObjectName(QStringLiteral("MeetingTranscriptSidebarWidget"));
    Theme::setStyleVariant(*this, "meeting-chat-sidebar-widget-this-3");

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(2, 0, 0, 0);
    rootLayout->setSpacing(0);

    // 1. Header
    auto *headerWidget = new QWidget(this);
    headerWidget->setMinimumHeight(44);
    auto *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(14, 6, 10, 6);
    headerLayout->setSpacing(6);

    _titleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Transcript & Minutes"), headerWidget);
    _titleLabel->setObjectName(QStringLiteral("ChatTitle"));
    headerLayout->addWidget(_titleLabel);

    _statusBadgeLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Idle"), headerWidget);
    _statusBadgeLabel->setObjectName(QStringLiteral("TranscriptStatusBadge"));
    Theme::setStyleVariant(*_statusBadgeLabel, "meeting-chat-sidebar-widget-timelabel");
    headerLayout->addWidget(_statusBadgeLabel);

    headerLayout->addStretch();

    _toggleTranscribeBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Start"), headerWidget);
    _toggleTranscribeBtn->setObjectName(QStringLiteral("MediaBtn"));
    _toggleTranscribeBtn->setCursor(Qt::PointingHandCursor);
    _toggleTranscribeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Start or stop live transcription"));
    connect(_toggleTranscribeBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::toggleTranscriptionRequested);
    headerLayout->addWidget(_toggleTranscribeBtn);

    _closeBtn = new QPushButton(QStringLiteral("✕"), headerWidget);
    _closeBtn->setObjectName(QStringLiteral("CloseBtn"));
    _closeBtn->setCursor(Qt::PointingHandCursor);
    connect(_closeBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::closeRequested);
    headerLayout->addWidget(_closeBtn);

    rootLayout->addWidget(headerWidget);

    // 2. Mode tab bar
    auto *tabRow = new QWidget(this);
    auto *tabLayout = new QHBoxLayout(tabRow);
    tabLayout->setContentsMargins(12, 4, 12, 6);
    tabLayout->setSpacing(6);

    _transcriptTabBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Live Transcript"), tabRow);
    _transcriptTabBtn->setObjectName(QStringLiteral("TranscriptTabBtn"));
    _transcriptTabBtn->setCheckable(true);
    _transcriptTabBtn->setChecked(true);
    _transcriptTabBtn->setCursor(Qt::PointingHandCursor);
    connect(_transcriptTabBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::switchToTranscriptTab);
    tabLayout->addWidget(_transcriptTabBtn, 1);

    _minutesTabBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Structured Minutes"), tabRow);
    _minutesTabBtn->setObjectName(QStringLiteral("MinutesTabBtn"));
    _minutesTabBtn->setCheckable(true);
    _minutesTabBtn->setCursor(Qt::PointingHandCursor);
    connect(_minutesTabBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::switchToMinutesTab);
    tabLayout->addWidget(_minutesTabBtn, 1);

    rootLayout->addWidget(tabRow);

    // 3. Stacked pages
    _pageStack = new QStackedWidget(this);
    rootLayout->addWidget(_pageStack, 1);

    // ---- Page 0: Live Transcript (MVD) ----
    auto *transcriptPage = new QWidget(_pageStack);
    auto *transcriptLayout = new QVBoxLayout(transcriptPage);
    transcriptLayout->setContentsMargins(0, 0, 0, 0);
    transcriptLayout->setSpacing(6);

    auto *filterBar = new QWidget(transcriptPage);
    auto *filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(12, 2, 12, 2);
    filterLayout->setSpacing(6);

    _searchEdit = new QLineEdit(filterBar);
    _searchEdit->setObjectName(QStringLiteral("TranscriptSearchEdit"));
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search transcript..."));
    _searchEdit->setClearButtonEnabled(true);
    filterLayout->addWidget(_searchEdit, 1);

    _speakerCombo = new QComboBox(filterBar);
    _speakerCombo->setObjectName(QStringLiteral("TranscriptSpeakerCombo"));
    _speakerCombo->setMinimumWidth(96);
    _speakerCombo->setMaximumWidth(140);
    _speakerCombo->addItem(QCoreApplication::translate("MeetingUI", "All Speakers"), QString());
    filterLayout->addWidget(_speakerCombo);

    transcriptLayout->addWidget(filterBar);

    _emptyTranscriptHint = new QLabel(
        QCoreApplication::translate(
            "MeetingUI",
            "Live multi-speaker transcripts will appear here once speech recognition is active."),
        transcriptPage);
    _emptyTranscriptHint->setWordWrap(true);
    _emptyTranscriptHint->setAlignment(Qt::AlignCenter);
    _emptyTranscriptHint->setContentsMargins(20, 24, 20, 24);
    Theme::setStyleVariant(*_emptyTranscriptHint, "meeting-chat-sidebar-widget-timelabel");
    transcriptLayout->addWidget(_emptyTranscriptHint);

    _model = new MeetingTranscriptModel(this);
    _proxyModel = new MeetingTranscriptFilterProxyModel(this);
    _proxyModel->setSourceModel(_model);

    _listView = new QListView(transcriptPage);
    _listView->setObjectName(QStringLiteral("TranscriptListView"));
    _listView->setModel(_proxyModel);
    _listView->setUniformItemSizes(false);
    _listView->setLayoutMode(QListView::SinglePass);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setResizeMode(QListView::Adjust);
    _listView->setMouseTracking(true);
    _listView->setContextMenuPolicy(Qt::CustomContextMenu);
    _delegate = new MeetingTranscriptItemDelegate(_listView);
    _listView->setItemDelegate(_delegate);
    transcriptLayout->addWidget(_listView, 1);

    auto *transcriptFooter = new QWidget(transcriptPage);
    transcriptFooter->setObjectName(QStringLiteral("BottomInputPanel"));
    auto *footerLayout = new QHBoxLayout(transcriptFooter);
    footerLayout->setContentsMargins(12, 8, 12, 10);
    footerLayout->setSpacing(6);

    _countLabel = new QLabel(QCoreApplication::translate("MeetingUI", "0 segments"), transcriptFooter);
    Theme::setStyleVariant(*_countLabel, "meeting-chat-sidebar-widget-timelabel");
    footerLayout->addWidget(_countLabel);
    footerLayout->addStretch();

    _exportTranscriptBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Export .md"), transcriptFooter);
    _exportTranscriptBtn->setObjectName(QStringLiteral("MediaBtn"));
    _exportTranscriptBtn->setCursor(Qt::PointingHandCursor);
    connect(_exportTranscriptBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::onExportTranscriptClicked);
    footerLayout->addWidget(_exportTranscriptBtn);

    _generateMinutesBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Generate Minutes"), transcriptFooter);
    _generateMinutesBtn->setObjectName(QStringLiteral("SendBtn"));
    _generateMinutesBtn->setCursor(Qt::PointingHandCursor);
    _generateMinutesBtn->setEnabled(false);
    connect(_generateMinutesBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::generateMinutesRequested);
    footerLayout->addWidget(_generateMinutesBtn);

    transcriptLayout->addWidget(transcriptFooter);
    _pageStack->addWidget(transcriptPage);

    // ---- Page 1: Structured Minutes ----
    auto *minutesPage = new QWidget(_pageStack);
    auto *minutesLayout = new QVBoxLayout(minutesPage);
    minutesLayout->setContentsMargins(12, 4, 12, 10);
    minutesLayout->setSpacing(8);

    _minutesMetaLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "No meeting minutes generated yet."), minutesPage);
    _minutesMetaLabel->setWordWrap(true);
    Theme::setStyleVariant(*_minutesMetaLabel, "meeting-chat-sidebar-widget-timelabel");
    minutesLayout->addWidget(_minutesMetaLabel);

    auto *minutesToolbar = new QHBoxLayout();
    minutesToolbar->setSpacing(6);

    _refreshMinutesBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Generate / Refresh"), minutesPage);
    _refreshMinutesBtn->setObjectName(QStringLiteral("SendBtn"));
    _refreshMinutesBtn->setCursor(Qt::PointingHandCursor);
    connect(_refreshMinutesBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::generateMinutesRequested);
    minutesToolbar->addWidget(_refreshMinutesBtn);

    _editMinutesBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Edit"), minutesPage);
    _editMinutesBtn->setObjectName(QStringLiteral("MediaBtn"));
    _editMinutesBtn->setCursor(Qt::PointingHandCursor);
    connect(_editMinutesBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::onToggleEditMinutesClicked);
    minutesToolbar->addWidget(_editMinutesBtn);

    minutesToolbar->addStretch();

    _exportMinutesBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Export .md"), minutesPage);
    _exportMinutesBtn->setObjectName(QStringLiteral("MediaBtn"));
    _exportMinutesBtn->setCursor(Qt::PointingHandCursor);
    connect(_exportMinutesBtn, &QPushButton::clicked,
        this, &MeetingTranscriptSidebarWidget::onExportFullArchiveClicked);
    minutesToolbar->addWidget(_exportMinutesBtn);

    minutesLayout->addLayout(minutesToolbar);

    _minutesStack = new QStackedWidget(minutesPage);
    _minutesPreview = new QTextBrowser(_minutesStack);
    _minutesPreview->setObjectName(QStringLiteral("MinutesPreviewView"));
    _minutesPreview->setReadOnly(true);
    _minutesPreview->setOpenExternalLinks(false);
    _minutesPreview->setFrameShape(QFrame::NoFrame);
    _minutesStack->addWidget(_minutesPreview);

    _minutesEditor = new QPlainTextEdit(_minutesStack);
    _minutesEditor->setObjectName(QStringLiteral("MinutesEditorView"));
    _minutesEditor->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Edit meeting minutes in Markdown..."));
    _minutesStack->addWidget(_minutesEditor);

    minutesLayout->addWidget(_minutesStack, 1);
    _pageStack->addWidget(minutesPage);

    // Wire signals
    connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &q) {
        if (_proxyModel) {
            _proxyModel->setSearchQuery(q);
        }
    });
    connect(_speakerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_proxyModel && _speakerCombo) {
            _proxyModel->setSpeakerFilter(_speakerCombo->itemData(idx).toString());
        }
    });
    connect(_model, &MeetingTranscriptModel::speakersChanged,
        this, &MeetingTranscriptSidebarWidget::syncSpeakerCombo);
    connect(_listView, &QListView::customContextMenuRequested,
        this, &MeetingTranscriptSidebarWidget::onContextMenuRequested);
    if (auto *vBar = _listView->verticalScrollBar()) {
        connect(vBar, &QScrollBar::valueChanged, this, [this, vBar](int value) {
            _isAtBottom = (value >= vBar->maximum() - 48);
        });
    }

    _relayoutTimer = new QTimer(this);
    _relayoutTimer->setSingleShot(true);
    connect(_relayoutTimer, &QTimer::timeout, this, [this]() {
        if (_listView) {
            _listView->doItemsLayout();
            if (_isAtBottom) {
                _listView->scrollToBottom();
            }
        }
    });

    updateTranscriptMeta();
    refreshMinutesView();
}

void MeetingTranscriptSidebarWidget::setMeetingInfo(
    const QString &meetingId, const QString &meetingTitle) {
    _meetingId = meetingId.trimmed();
    _meetingTitle = meetingTitle.trimmed();
}

void MeetingTranscriptSidebarWidget::setTranscriptionStatus(
    bool localRunning, bool roomAgentOnline, const QString &agentName) {
    _localRunning = localRunning;
    _roomAgentOnline = roomAgentOnline;
    if (_statusBadgeLabel) {
        if (localRunning) {
            _statusBadgeLabel->setText(QCoreApplication::translate("MeetingUI", "Transcribing"));
        } else if (roomAgentOnline) {
            _statusBadgeLabel->setText(agentName.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Room Agent")
                : agentName.trimmed());
        } else {
            _statusBadgeLabel->setText(QCoreApplication::translate("MeetingUI", "Idle"));
        }
    }
    if (_toggleTranscribeBtn) {
        _toggleTranscribeBtn->setText(localRunning
            ? QCoreApplication::translate("MeetingUI", "Stop")
            : QCoreApplication::translate("MeetingUI", "Start"));
    }
}

void MeetingTranscriptSidebarWidget::setDisplayMode(LiveCaptionDisplayMode mode) {
    if (_model) {
        _model->setDisplayMode(mode);
        if (_relayoutTimer) {
            _relayoutTimer->start(20);
        }
    }
}

void MeetingTranscriptSidebarWidget::upsertTranscript(const MeetingTranscriptItem &item) {
    if (!_model) {
        return;
    }
    _model->upsertEntry(item);
    updateTranscriptMeta();
    if (_isAtBottom && _listView) {
        QTimer::singleShot(0, _listView, &QListView::scrollToBottom);
    }
}

void MeetingTranscriptSidebarWidget::setPersistedArchive(const MeetingTranscriptArchive &archive) {
    if (!_model) {
        return;
    }
    if (!archive.meetingId.trimmed().isEmpty()) {
        _meetingId = archive.meetingId.trimmed();
    }
    if (!archive.meetingTitle.trimmed().isEmpty()) {
        _meetingTitle = archive.meetingTitle.trimmed();
    }
    QVector<MeetingTranscriptItem> merged = archive.entries;
    if (!_model->entries().isEmpty()) {
        QHash<QString, QHash<QString, int>> rowBySegAndSpeaker;
        for (int i = 0; i < merged.size(); ++i) {
            const QString seg = merged.at(i).segmentId.trimmed();
            if (!seg.isEmpty()) {
                rowBySegAndSpeaker[seg].insert(merged.at(i).speakerIdentity.trimmed(), i);
            }
        }
        for (const auto &liveItem : _model->entries()) {
            const QString seg = liveItem.segmentId.trimmed();
            const QString spk = liveItem.speakerIdentity.trimmed();
            if (!seg.isEmpty()) {
                auto &speakers = rowBySegAndSpeaker[seg];
                int matchIdx = -1;
                if (speakers.contains(spk)) {
                    matchIdx = speakers.value(spk);
                } else if (!speakers.isEmpty() && spk.isEmpty()) {
                    matchIdx = speakers.constBegin().value();
                } else if (speakers.contains(QString{})) {
                    matchIdx = speakers.value(QString{});
                }
                if (matchIdx >= 0) {
                    auto &existing = merged[matchIdx];
                    if (!existing.isFinal && liveItem.isFinal) {
                        const qint64 originalTs = existing.timestampMs;
                        existing = liveItem;
                        if (originalTs > 0) {
                            existing.timestampMs = originalTs;
                        }
                        if (!spk.isEmpty()) {
                            speakers.remove(QString{});
                            speakers.insert(spk, matchIdx);
                        }
                    }
                    continue;
                }
                speakers.insert(spk, merged.size());
            }
            merged.push_back(liveItem);
        }
    }
    _model->setEntries(merged);
    if (!archive.minutes.isEmpty()) {
        _minutes = archive.minutes;
        _editingMinutes = false;
        refreshMinutesView();
    }
    updateTranscriptMeta();
    if (_isAtBottom && _listView) {
        QTimer::singleShot(0, _listView, &QListView::scrollToBottom);
    }
}

MeetingTranscriptArchive MeetingTranscriptSidebarWidget::buildArchiveSnapshot() const {
    MeetingTranscriptArchive archive;
    archive.schemaVersion = 1;
    archive.meetingId = _meetingId;
    archive.meetingTitle = _meetingTitle;
    archive.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    if (_model) {
        archive.entries = _model->entries();
    }
    archive.minutes = _minutes;
    return archive;
}

void MeetingTranscriptSidebarWidget::setMinutesDocument(const MeetingMinutesDocument &minutes) {
    _minutes = minutes;
    if (_minutes.meetingId.trimmed().isEmpty()) {
        _minutes.meetingId = _meetingId;
    }
    if (_minutes.meetingTitle.trimmed().isEmpty()) {
        _minutes.meetingTitle = _meetingTitle;
    }
    _editingMinutes = false;
    _minutesGenerating = false;
    refreshMinutesView();
}

void MeetingTranscriptSidebarWidget::setMinutesGenerating(bool generating) {
    _minutesGenerating = generating;
    if (_refreshMinutesBtn) {
        _refreshMinutesBtn->setEnabled(!generating && _model && !_model->entries().isEmpty());
        _refreshMinutesBtn->setText(generating
            ? QCoreApplication::translate("MeetingUI", "Generating...")
            : QCoreApplication::translate("MeetingUI", "Generate / Refresh"));
    }
    if (generating && _minutesMetaLabel) {
        _minutesMetaLabel->setText(QCoreApplication::translate("MeetingUI", "Generating structured minutes..."));
    } else if (!generating) {
        refreshMinutesView();
    }
}

void MeetingTranscriptSidebarWidget::showMinutesError(const QString &safeError) {
    _minutesGenerating = false;
    if (_refreshMinutesBtn) {
        _refreshMinutesBtn->setEnabled(_model && !_model->entries().isEmpty());
        _refreshMinutesBtn->setText(QCoreApplication::translate("MeetingUI", "Generate / Refresh"));
    }
    if (_minutesMetaLabel && !safeError.trimmed().isEmpty()) {
        _minutesMetaLabel->setText(safeError.trimmed());
    }
}

void MeetingTranscriptSidebarWidget::switchToTranscriptTab() {
    if (_pageStack) _pageStack->setCurrentIndex(0);
    if (_transcriptTabBtn) _transcriptTabBtn->setChecked(true);
    if (_minutesTabBtn) _minutesTabBtn->setChecked(false);
    syncThemeVisuals();
}

void MeetingTranscriptSidebarWidget::switchToMinutesTab() {
    if (_pageStack) _pageStack->setCurrentIndex(1);
    if (_transcriptTabBtn) _transcriptTabBtn->setChecked(false);
    if (_minutesTabBtn) _minutesTabBtn->setChecked(true);
    syncThemeVisuals();
}

void MeetingTranscriptSidebarWidget::clearAll() {
    if (_model) {
        _model->clear();
    }
    _minutes = MeetingMinutesDocument{};
    _editingMinutes = false;
    _minutesGenerating = false;
    updateTranscriptMeta();
    refreshMinutesView();
}

void MeetingTranscriptSidebarWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (_relayoutTimer) {
        _relayoutTimer->start(24);
    }
}

void MeetingTranscriptSidebarWidget::syncSpeakerCombo() {
    if (!_speakerCombo || !_model) {
        return;
    }
    const QString prevKey = _speakerCombo->currentData().toString();
    _speakerCombo->blockSignals(true);
    _speakerCombo->clear();
    _speakerCombo->addItem(QCoreApplication::translate("MeetingUI", "All Speakers"), QString());
    for (const auto &sp : _model->distinctSpeakers()) {
        _speakerCombo->addItem(sp.second, sp.first);
    }
    const int restoreIdx = prevKey.isEmpty() ? 0 : std::max(0, _speakerCombo->findData(prevKey));
    _speakerCombo->setCurrentIndex(restoreIdx);
    _speakerCombo->blockSignals(false);
    if (_proxyModel) {
        _proxyModel->setSpeakerFilter(_speakerCombo->currentData().toString());
    }
}

void MeetingTranscriptSidebarWidget::updateTranscriptMeta() {
    const int count = _model ? _model->entries().size() : 0;
    if (_emptyTranscriptHint) {
        _emptyTranscriptHint->setVisible(count == 0);
    }
    if (_listView) {
        _listView->setVisible(count > 0);
    }
    if (_countLabel) {
        _countLabel->setText(QCoreApplication::translate("MeetingUI", "%1 segment(s)").arg(count));
    }
    if (_generateMinutesBtn) {
        _generateMinutesBtn->setEnabled(count > 0 && !_minutesGenerating);
    }
    if (_exportTranscriptBtn) {
        _exportTranscriptBtn->setEnabled(count > 0);
    }
    if (_refreshMinutesBtn) {
        _refreshMinutesBtn->setEnabled(count > 0 && !_minutesGenerating);
    }
}

void MeetingTranscriptSidebarWidget::refreshMinutesView() {
    const bool hasMinutes = !_minutes.isEmpty();
    if (_minutesMetaLabel && !_minutesGenerating) {
        if (!hasMinutes) {
            _minutesMetaLabel->setText(QCoreApplication::translate(
                "MeetingUI", "Click Generate / Refresh to summarize the transcript into structured minutes."));
        } else {
            const QString when = _minutes.generatedAtMs > 0
                ? QDateTime::fromMSecsSinceEpoch(_minutes.generatedAtMs).toString(QStringLiteral("HH:mm:ss"))
                : QString();
            const QString src = _minutes.isAiGenerated
                ? QCoreApplication::translate("MeetingUI", "AI (%1)").arg(_minutes.generatorModel)
                : QCoreApplication::translate("MeetingUI", "Local Summary");
            _minutesMetaLabel->setText(when.isEmpty() ? src : QStringLiteral("%1 · %2").arg(src, when));
        }
    }
    if (_minutesStack) {
        _minutesStack->setCurrentIndex(_editingMinutes ? 1 : 0);
    }
    if (_editMinutesBtn) {
        _editMinutesBtn->setEnabled(hasMinutes || _editingMinutes);
        _editMinutesBtn->setText(_editingMinutes
            ? QCoreApplication::translate("MeetingUI", "Save")
            : QCoreApplication::translate("MeetingUI", "Edit"));
    }
    if (_exportMinutesBtn) {
        _exportMinutesBtn->setEnabled(hasMinutes || (_model && !_model->entries().isEmpty()));
    }
    if (_minutesPreview && !_editingMinutes) {
        if (hasMinutes) {
            _minutesPreview->setHtml(renderMinutesMarkdownToHtml(_minutes.toMarkdown()));
        } else {
            _minutesPreview->setHtml(renderMinutesMarkdownToHtml(
                QCoreApplication::translate("MeetingUI", "*No minutes generated yet.*")));
        }
    }
}

void MeetingTranscriptSidebarWidget::onToggleEditMinutesClicked() {
    if (!_editingMinutes) {
        _editingMinutes = true;
        if (_minutesEditor) {
            _minutesEditor->setPlainText(_minutes.isEmpty() ? QString() : _minutes.toMarkdown());
        }
        refreshMinutesView();
        return;
    }
    if (_minutesEditor) {
        _minutes.rawMarkdown = _minutesEditor->toPlainText().trimmed();
        _minutes.generatedAtMs = QDateTime::currentMSecsSinceEpoch();
        if (_minutes.meetingId.trimmed().isEmpty()) {
            _minutes.meetingId = _meetingId;
        }
        if (_minutes.meetingTitle.trimmed().isEmpty()) {
            _minutes.meetingTitle = _meetingTitle;
        }
    }
    _editingMinutes = false;
    refreshMinutesView();
    emit minutesEdited(_minutes);
    emit archiveDirty();
}

void MeetingTranscriptSidebarWidget::onContextMenuRequested(const QPoint &pos) {
    if (!_listView || !_proxyModel) {
        return;
    }
    const QModelIndex proxyIdx = _listView->indexAt(pos);
    QMenu menu(this);
    Theme::styleMenu(
        menu,
        Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light);

    if (proxyIdx.isValid()) {
        const auto item = proxyIdx.data(TranscriptEntryRole).value<MeetingTranscriptItem>();
        const QString speakerName = proxyIdx.data(TranscriptSpeakerNameRole).toString();
        const QString speakerKey = item.speakerIdentity.trimmed().isEmpty()
            ? speakerName
            : item.speakerIdentity.trimmed();

        QAction *copyLine = menu.addAction(QCoreApplication::translate("MeetingUI", "Copy Segment"));
        connect(copyLine, &QAction::triggered, this, [item, speakerName]() {
            const QString body = item.sourceText.trimmed().isEmpty()
                ? item.text.trimmed()
                : (item.isTranslated && !item.text.trimmed().isEmpty() && item.sourceText.trimmed() != item.text.trimmed()
                    ? QStringLiteral("%1 (%2)").arg(item.sourceText.trimmed(), item.text.trimmed())
                    : item.sourceText.trimmed());
            QApplication::clipboard()->setText(QStringLiteral("%1: %2").arg(speakerName, body));
        });

        QAction *filterSpeaker = menu.addAction(
            QCoreApplication::translate("MeetingUI", "Filter by %1").arg(speakerName));
        connect(filterSpeaker, &QAction::triggered, this, [this, speakerKey]() {
            if (_speakerCombo) {
                const int idx = _speakerCombo->findData(speakerKey);
                if (idx >= 0) {
                    _speakerCombo->setCurrentIndex(idx);
                }
            }
        });
        menu.addSeparator();
    }

    QAction *copyAll = menu.addAction(QCoreApplication::translate("MeetingUI", "Copy Full Transcript"));
    copyAll->setEnabled(_model && !_model->entries().isEmpty());
    connect(copyAll, &QAction::triggered, this, [this]() {
        if (!_model) return;
        QApplication::clipboard()->setText(
            MeetingTranscriptStore::exportTranscriptMarkdown(_meetingTitle, _meetingId, _model->entries()));
    });

    menu.exec(_listView->viewport()->mapToGlobal(pos));
}

void MeetingTranscriptSidebarWidget::onExportTranscriptClicked() {
    if (!_model || _model->entries().isEmpty()) {
        return;
    }
    const QString savePath = QFileDialog::getSaveFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Export Live Transcript"),
        QStringLiteral("meeting_transcript_%1.md").arg(_meetingId.isEmpty() ? QStringLiteral("export") : _meetingId),
        QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"),
        nullptr,
        QFileDialog::DontUseNativeDialog);
    if (savePath.isEmpty()) {
        return;
    }
    const QString md = MeetingTranscriptStore::exportTranscriptMarkdown(
        _meetingTitle, _meetingId, _model->entries());
    QSaveFile out(savePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(md.toUtf8()) < 0 || !out.commit()) {
        QMessageBox::critical(
            this,
            QCoreApplication::translate("MeetingUI", "Export Failed"),
            QCoreApplication::translate("MeetingUI", "Unable to write transcript to the selected file."));
    }
}

void MeetingTranscriptSidebarWidget::onExportFullArchiveClicked() {
    const MeetingTranscriptArchive archive = buildArchiveSnapshot();
    if (archive.isEmpty()) {
        return;
    }
    const QString savePath = QFileDialog::getSaveFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Export Meeting Minutes"),
        QStringLiteral("meeting_minutes_%1.md").arg(_meetingId.isEmpty() ? QStringLiteral("export") : _meetingId),
        QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"),
        nullptr,
        QFileDialog::DontUseNativeDialog);
    if (savePath.isEmpty()) {
        return;
    }
    const QString md = MeetingTranscriptStore::exportFullArchiveMarkdown(archive);
    QSaveFile out(savePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(md.toUtf8()) < 0 || !out.commit()) {
        QMessageBox::critical(
            this,
            QCoreApplication::translate("MeetingUI", "Export Failed"),
            QCoreApplication::translate("MeetingUI", "Unable to write minutes to the selected file."));
    }
}

void MeetingTranscriptSidebarWidget::syncThemeVisuals() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    if (_speakerCombo) {
        Theme::styleChoiceControls(*_speakerCombo, tone);
    }
    const auto styleTab = [](QPushButton *btn, bool selected) {
        if (!btn) return;
        const QColor bg = selected ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::SurfaceAlt);
        const QColor fg = selected ? Theme::color(Theme::ColorRole::OnAccent) : Theme::color(Theme::ColorRole::TextSecondary);
        const QColor border = Theme::color(selected ? Theme::ColorRole::Accent : Theme::ColorRole::Border);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 6px 10px; font-size: 12px; font-weight: 600; }")
            .arg(bg.name(QColor::HexArgb), fg.name(QColor::HexArgb), border.name(QColor::HexArgb)));
    };
    const int page = _pageStack ? _pageStack->currentIndex() : 0;
    styleTab(_transcriptTabBtn, page == 0);
    styleTab(_minutesTabBtn, page == 1);

    if (_minutesPreview) {
        _minutesPreview->setStyleSheet(QStringLiteral(
            "QTextBrowser { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 8px; padding: 10px; }")
            .arg(Theme::color(Theme::ColorRole::Surface).name(QColor::HexArgb),
                 Theme::color(Theme::ColorRole::Text).name(QColor::HexArgb),
                 Theme::color(Theme::ColorRole::Border).name(QColor::HexArgb)));
        if (!_editingMinutes) {
            _minutesPreview->setHtml(renderMinutesMarkdownToHtml(
                _minutes.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "*No minutes generated yet.*")
                    : _minutes.toMarkdown()));
        }
    }
    if (_minutesEditor) {
        _minutesEditor->setStyleSheet(QStringLiteral(
            "QPlainTextEdit { background-color: %1; color: %2; border: 1px solid %3; "
            "border-radius: 8px; padding: 10px; font-family: Consolas, monospace; font-size: 12px; }")
            .arg(Theme::color(Theme::ColorRole::Surface).name(QColor::HexArgb),
                 Theme::color(Theme::ColorRole::Text).name(QColor::HexArgb),
                 Theme::color(Theme::ColorRole::Border).name(QColor::HexArgb)));
    }
}

QString MeetingTranscriptSidebarWidget::renderMinutesMarkdownToHtml(const QString &markdown) {
    const QColor text = Theme::color(Theme::ColorRole::Text);
    const QColor muted = Theme::color(Theme::ColorRole::TextSecondary);
    const QColor accent = Theme::color(Theme::ColorRole::Accent);
    const QColor border = Theme::color(Theme::ColorRole::Border);

    QStringList html;
    html.push_back(QStringLiteral(
        "<div style=\"color:%1;font-size:13px;line-height:1.5;\">").arg(text.name()));

    bool inList = false;
    const auto closeList = [&]() {
        if (inList) {
            html.push_back(QStringLiteral("</ul>"));
            inList = false;
        }
    };

    const QStringList lines = markdown.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            closeList();
            continue;
        }
        if (line.startsWith(QStringLiteral("# "))) {
            closeList();
            html.push_back(QStringLiteral("<h2 style=\"margin:4px 0 8px 0;font-size:16px;\">%1</h2>")
                .arg(formatInlineMarkdownHtml(line.mid(2).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("## "))) {
            closeList();
            html.push_back(QStringLiteral(
                "<h3 style=\"margin:12px 0 4px 0;font-size:13px;color:%1;border-bottom:1px solid %2;padding-bottom:2px;\">%3</h3>")
                .arg(accent.name(), border.name(), formatInlineMarkdownHtml(line.mid(3).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("### "))) {
            closeList();
            html.push_back(QStringLiteral("<h4 style=\"margin:8px 0 4px 0;font-size:13px;\">%1</h4>")
                .arg(formatInlineMarkdownHtml(line.mid(4).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("- [x] ")) || line.startsWith(QStringLiteral("- [X] "))) {
            if (!inList) {
                html.push_back(QStringLiteral("<ul style=\"margin:4px 0 6px 16px;padding-left:4px;\">"));
                inList = true;
            }
            html.push_back(QStringLiteral("<li>&#9745; %1</li>")
                .arg(formatInlineMarkdownHtml(line.mid(6).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("- [ ] "))) {
            if (!inList) {
                html.push_back(QStringLiteral("<ul style=\"margin:4px 0 6px 16px;padding-left:4px;\">"));
                inList = true;
            }
            html.push_back(QStringLiteral("<li>&#9744; %1</li>")
                .arg(formatInlineMarkdownHtml(line.mid(6).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("- ")) || line.startsWith(QStringLiteral("* "))) {
            if (!inList) {
                html.push_back(QStringLiteral("<ul style=\"margin:4px 0 6px 16px;padding-left:4px;\">"));
                inList = true;
            }
            html.push_back(QStringLiteral("<li>%1</li>")
                .arg(formatInlineMarkdownHtml(line.mid(2).toHtmlEscaped())));
        } else if (line.startsWith(QStringLiteral("> "))) {
            closeList();
            html.push_back(QStringLiteral(
                "<div style=\"margin:2px 0 4px 8px;padding-left:8px;border-left:2px solid %1;color:%2;\">%3</div>")
                .arg(accent.name(), muted.name(), formatInlineMarkdownHtml(line.mid(2).toHtmlEscaped())));
        } else {
            closeList();
            html.push_back(QStringLiteral("<p style=\"margin:4px 0;\">%1</p>")
                .arg(formatInlineMarkdownHtml(line.toHtmlEscaped())));
        }
    }
    closeList();
    html.push_back(QStringLiteral("</div>"));
    return html.join(QLatin1Char('\n'));
}

} // namespace OpenMeeting
