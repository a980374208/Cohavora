// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/uia_window_cleanup.h"
#include "telemetry_live_dialog.h"
#include "src/ui/window/app_dialog.h"
#include "src/ui/style/design_tokens.h"
#include "src/core/room.h"
#include "src/telemetry/frame_trace_controller.h"
#include "frame_trace_table.h"
#include "telemetry_panel_controller.h"
#include "telemetry_chart_widgets.h"
#include "telemetry_dialogs.h"
#include "telemetry_mvd_models.h"
#include "app_theme.h"
#include "whiteboard/accessible_combo_box.h"
#include "core/meeting_coordinator.h"
#include "src/core/telemetry_safe_summary.h"
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QTableView>
#include <QtWidgets/QHeaderView>
#include <QtGui/QShowEvent>
#include <QtGui/QHideEvent>
#include <QtGui/QCloseEvent>
#include <set>
#include <limits>
#include <algorithm>
#include <QtCore/QCoreApplication>
#include <QtCore/QSignalBlocker>

namespace MeetingUI {
QString PipelineStreamLabel(bool local, const QString &user, livekit::TrackSource source) {
    auto label = local ? QCoreApplication::translate("MeetingUI", "Local") : user.simplified();
    if (label.isEmpty()) label = QCoreApplication::translate("MeetingUI", "Remote video");
    if (source == livekit::TrackSource::Camera)
        label += QStringLiteral("-") + QCoreApplication::translate("MeetingUI", "Camera");
    else if (source == livekit::TrackSource::ScreenShareVideo)
        label += QStringLiteral("-") + QCoreApplication::translate("MeetingUI", "Share");
    return label;
}

namespace {
class LiveTelemetryDialog final : public MeetingUI::Window::AppDialog {
public:
    LiveTelemetryDialog(QWidget *parent,SessionKey key,
        std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store, std::function<void()> openSettings, std::weak_ptr<livekit::Room> room)
    :AppDialog(parent, [] {
        Window::AppDialogOptions opts;
        opts.preferredSize = QSize(1040, 760);
        opts.cornerRadius = 12;
        opts.resizable = true;
        opts.showMinimizeButton = false;
        opts.showMaximizeButton = true;
        opts.showCloseButton = true;
        opts.useBuiltInTitleBar = true;
        opts.adaptiveScroll = false;
        opts.enableEffectBackdrop = true;
        return opts;
    }()),key_(std::move(key)),room_(std::move(room)) {
        setObjectName(QStringLiteral("telemetryLiveDialog"));setAttribute(Qt::WA_DeleteOnClose);
        setWindowFlags((windowFlags() & ~Qt::WindowType_Mask) | Qt::Window);
        setModal(false);
        setWindowModality(Qt::NonModal);
        AppTheme::setTone(*this,AppTheme::Tone::Dark);
        AppTheme::setStyleVariant(*this,"telemetry-panel");
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Meeting Telemetry · Live"));resize(1040,760);setMinimumSize(680,480);
        auto *body=contentWidget();
        auto *layout=contentLayout();
        layout->setContentsMargins(16,12,16,14);
        layout->setSpacing(10);
        auto *header = new QFrame(body);
        header->setObjectName(QStringLiteral("telemetryHealth"));
        Style::setSurfaceRole(*header, Style::SurfaceRole::Banner);
        auto *headline = new QHBoxLayout(header);
        headline->setContentsMargins(16,12,16,12);
        badge_ = new QLabel(header);
        badge_->setObjectName(QStringLiteral("telemetryBadge"));
        Style::setSurfaceRole(*badge_, Style::SurfaceRole::Banner);
        Style::setSizeVariant(*badge_, Style::SizeVariant::Compact);
        Style::setTypographyRole(*badge_, Style::TypographyRole::Caption);
        headline->addWidget(badge_);
        summary_=new QLabel(header);
        summary_->setWordWrap(true);
        summary_->setObjectName(QStringLiteral("telemetryLiveSummary"));
        Style::setTypographyRole(*summary_, Style::TypographyRole::Body);
        headline->addWidget(summary_,1);
        settings_ = new QPushButton(QCoreApplication::translate("MeetingUI", "General settings"),header);
        settings_->setObjectName(QStringLiteral("telemetrySamplingSettings"));
        settings_->setAutoDefault(false);
        Style::setControlRole(*settings_, Style::ControlRole::Secondary);
        settings_->setEnabled(bool(openSettings));
        if (openSettings) connect(settings_, &QPushButton::clicked, this, std::move(openSettings));
        headline->addWidget(settings_);
        layout->addWidget(header);
        auto *toolbar=new QHBoxLayout;
        range_=createAccessibleComboBox(body);range_->setObjectName(QStringLiteral("telemetryTimeWindow"));
        range_->addItem(QCoreApplication::translate("MeetingUI", "Default"),0);
        range_->addItem(QCoreApplication::translate("MeetingUI", "60 seconds"),60);range_->addItem(QCoreApplication::translate("MeetingUI", "5 minutes"),300);
        range_->setToolTip(QCoreApplication::translate("MeetingUI", "Default uses the existing history cache; fixed durations use dedicated chart caches that accumulate over time."));
        range_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Telemetry time range"));toolbar->addWidget(range_);
        persistent_=new QCheckBox(QCoreApplication::translate("MeetingUI", "Persist"),body);
        persistent_->setObjectName(QStringLiteral("telemetryPersistHistory"));
        persistent_->setToolTip(QCoreApplication::translate("MeetingUI", "This meeting only: continue sampling after closing this window and keep the selected range and charts until leaving; never saved to disk."));
        toolbar->addWidget(persistent_);
        retained_=new QLabel(body);retained_->setObjectName(QStringLiteral("telemetryRetainedHistory"));
        Style::setTypographyRole(*retained_, Style::TypographyRole::Caption);
        Style::setSemanticState(*retained_, Style::SemanticState::Muted);
        toolbar->addWidget(retained_,1);
        filter_ = createElidedAccessibleComboBox(body);
        filter_->setObjectName(QStringLiteral("telemetryStreamFilter"));
        filter_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Pipeline stream"));
        filter_->setMinimumContentsLength(12);
        filter_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        filter_->hide();
        toolbar->addWidget(filter_);
        auto *legacy=new QPushButton(QCoreApplication::translate("MeetingUI", "Full Metrics, Export & History..."),body);
        Style::setControlRole(*legacy, Style::ControlRole::Secondary);
        auto *footer=new QHBoxLayout;
        auto *copy=new QPushButton(QCoreApplication::translate("MeetingUI", "Copy safe summary"),body);
        copy->setObjectName(QStringLiteral("telemetryCopySummary"));
        copy->setAutoDefault(false);
        Style::setControlRole(*copy, Style::ControlRole::Secondary);
        footer->addWidget(copy);
        auto *notice = new QLabel(body);
        notice->setObjectName(QStringLiteral("telemetryCopyStatus"));
        Style::setTypographyRole(*notice, Style::TypographyRole::Caption);
        Style::setSemanticState(*notice, Style::SemanticState::Muted);
        footer->addWidget(notice,1);
        footer->addWidget(legacy);
        connect(copy,&QPushButton::clicked,this,[this,notice] {
            const auto record=lastFrame_ ? lastFrame_->sourceRecord : nullptr;
            if (!record) { notice->setText(QCoreApplication::translate("MeetingUI", "Waiting for session samples")); return; }
            const auto summary=OpenMeeting::SafeTelemetrySummary(OpenMeeting::ProjectTelemetrySnapshot(record->snapshot));
            QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(summary).toJson(QJsonDocument::Compact)));
            notice->setText(QCoreApplication::translate("MeetingUI", "Safe JSON copied"));
            Platform::NotifyUiaStatus(notice,notice->text());
            QTimer::singleShot(3000,notice,&QLabel::clear);
        });
        legacy->setObjectName(QStringLiteral("telemetryShowSnapshot"));
        auto *closeButton=new QPushButton(QCoreApplication::translate("MeetingUI", "Close"),body);
        closeButton->setObjectName(QStringLiteral("telemetryLiveClose"));
        closeButton->setAutoDefault(false);
        Style::setControlRole(*closeButton, Style::ControlRole::Secondary);
        connect(closeButton,&QPushButton::clicked,this,&QDialog::close);
        auto *freeze = new QPushButton(QCoreApplication::translate("MeetingUI", "Freeze view"),body);
        freeze->setObjectName(QStringLiteral("telemetryFreeze"));
        freeze->setCheckable(true);
        freeze->setAutoDefault(false);
        Style::setControlRole(*freeze, Style::ControlRole::Secondary);
        toolbar->addWidget(freeze);
        footer->addWidget(closeButton);
        layout->addLayout(toolbar);
        tabs_=new QTabWidget(body);tabs_->setObjectName(QStringLiteral("telemetryLiveTabs"));layout->addWidget(tabs_,1);
        auto *overview = new QScrollArea(tabs_);
        overview->setFrameShape(QFrame::NoFrame);
        overview->setWidgetResizable(true);
        overview->viewport()->setAutoFillBackground(false);
        Style::setSurfaceRole(*overview->viewport(), Style::SurfaceRole::ContentTransparent);
        auto *bodyOverview = new QWidget(overview);
        bodyOverview->setAutoFillBackground(false);
        Style::setSurfaceRole(*bodyOverview, Style::SurfaceRole::ContentTransparent);
        auto *overviewGrid = new QGridLayout(bodyOverview);
        overviewGrid->setSpacing(12);
        overview->setWidget(bodyOverview);
        tabs_->addTab(overview, QCoreApplication::translate("MeetingUI", "Overview"));
        auto *cards = new QGridLayout;
        cards->setSpacing(10);
        overviewGrid->addLayout(cards,0,0,1,2);
        const QStringList labels = {QCoreApplication::translate("MeetingUI", "Session duration"),QCoreApplication::translate("MeetingUI", "Admission to usable meeting"),
            QCoreApplication::translate("MeetingUI", "Reconnect episodes"),QCoreApplication::translate("MeetingUI", "Process CPU"),QCoreApplication::translate("MeetingUI", "Private memory"),QCoreApplication::translate("MeetingUI", "UI probe delay")};
        for (int i=0;i<labels.size();++i)
            cards->addWidget(Card(bodyOverview,labels[i],overviewValues_[i]),i/3,i%3);
        for (int i=0;i<3;++i) cards->setColumnStretch(i,1);
        const auto trend = [&](std::initializer_list<MetricId> ids,int row,int column,int span) {
            auto *widget = new TelemetryTimeSeriesWidget(bodyOverview);
            overviewGrid->addWidget(widget,row,column,1,span);
            charts_.push_back({-1,widget,std::vector<MetricId>(ids)});
        };
        trend({MetricId::Receive,MetricId::Send},1,0,2);
        trend({MetricId::Cpu},2,0,1);
        trend({MetricId::PrivateMemory},2,1,1);
        overviewGrid->setRowStretch(2,1);
        overviewGrid->setColumnStretch(0,1);
        overviewGrid->setColumnStretch(1,1);
        const QStringList names={
            QCoreApplication::translate("MeetingUI", "Network"),
            QCoreApplication::translate("MeetingUI", "Audio"),
            QCoreApplication::translate("MeetingUI", "Resources"),
            QCoreApplication::translate("MeetingUI", "Video Diagnostics"),
            QCoreApplication::translate("MeetingUI", "Session Timeline")};
        for(int page=0;page<5;++page) {
            auto *scroll=new QScrollArea(tabs_);scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
            scroll->viewport()->setAutoFillBackground(false);
            Style::setSurfaceRole(*scroll->viewport(), Style::SurfaceRole::ContentTransparent);
            auto *content=new QWidget(scroll);content->setAutoFillBackground(false);
            Style::setSurfaceRole(*content, Style::SurfaceRole::ContentTransparent);
            auto *vertical=new QVBoxLayout(content);auto *grid=new QGridLayout;
            grid->setSpacing(10);
            if (page>=1 && page<=4) {
                auto *cards=new QHBoxLayout;
                const std::array<QStringList,4> titles{{
                    {QCoreApplication::translate("MeetingUI", "Actual Buffer Delay"),QCoreApplication::translate("MeetingUI", "Target Buffer Delay"),QCoreApplication::translate("MeetingUI", "Audio Concealment Ratio")},
                    {QCoreApplication::translate("MeetingUI", "Process CPU"),QCoreApplication::translate("MeetingUI", "Private memory"),QCoreApplication::translate("MeetingUI", "Threads"),QCoreApplication::translate("MeetingUI", "Handles")},
                    {QCoreApplication::translate("MeetingUI", "Window Total Submit Rate"),QCoreApplication::translate("MeetingUI", "Continuous Video Bindings"),QCoreApplication::translate("MeetingUI", "Cumulative Stall Count")},
                    {QCoreApplication::translate("MeetingUI", "Session events"),QCoreApplication::translate("MeetingUI", "Trimmed events"),QCoreApplication::translate("MeetingUI", "Dropped events")}
                }};
                const auto &names=titles[page-1];
                for (int i=0;i<names.size();++i)
                    cards->addWidget(Card(content,names[i],pageValues_[page-1][i]),1);
                vertical->addLayout(cards);
            }
            vertical->addLayout(grid,1);
            if(page==4) {
                timelineStatus_=new QLabel(content);
                timelineStatus_->setWordWrap(true);
                timelineStatus_->setObjectName(QStringLiteral("telemetryTimelineStatus"));grid->addWidget(timelineStatus_,0,0);
                timelineFilter_=createAccessibleComboBox(content);timelineFilter_->setObjectName(QStringLiteral("telemetryTimelineFilter"));
                timelineFilter_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Timeline scope"));
                timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Entire retained session"),QString());grid->addWidget(timelineFilter_,1,0);
                timelineLanes_=new TelemetryTimelineWidget(content);timelineLanes_->setObjectName(QStringLiteral("telemetryTimelineLanes"));grid->addWidget(timelineLanes_,2,0);
                timelineDetail_=new QLabel(QCoreApplication::translate("MeetingUI", "Click a lane phase or event row to inspect measurement points, parent linkage, and safe reasons"),content);
                timelineDetail_->setObjectName(QStringLiteral("telemetryTimelineDetail"));timelineDetail_->setWordWrap(true);grid->addWidget(timelineDetail_,3,0);
                timelineLanes_->SetSelectionHandler([this](const QString &text){timelineDetail_->setText(text);});
                connect(timelineFilter_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){timelineSequence_=~std::uint64_t{};PresentTimeline(timelineSource_);});
                timelineModel_=new TelemetryTableModel(content);
                timelineModel_->setHeaders({
                    QCoreApplication::translate("MeetingUI", "Relative time"),
                    QCoreApplication::translate("MeetingUI", "Event"),
                    QCoreApplication::translate("MeetingUI", "Operation"),
                    QCoreApplication::translate("MeetingUI", "Parent operation"),
                    QCoreApplication::translate("MeetingUI", "Status")});
                timelineTable_=CreateTelemetryTableView(content);timelineTable_->setShowGrid(false);timelineTable_->setObjectName(QStringLiteral("telemetryTimeline"));
                timelineTable_->setModel(timelineModel_);
                timelineTable_->setItemDelegate(new TelemetryTableItemDelegate(timelineTable_));
                timelineTable_->setMouseTracking(true);
                timelineTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);timelineTable_->verticalHeader()->hide();
                timelineTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
                timelineTable_->setAlternatingRowColors(true);
                auto *timelineHeader=timelineTable_->horizontalHeader();
                timelineHeader->setSectionResizeMode(QHeaderView::Interactive);
                timelineHeader->setStretchLastSection(true);
                timelineTable_->setColumnWidth(0,96);
                timelineTable_->setColumnWidth(1,170);
                timelineTable_->setColumnWidth(2,120);
                timelineTable_->setColumnWidth(3,120);
                timelineTable_->setMinimumHeight(440);grid->addWidget(timelineTable_,4,0);
                connect(timelineTable_,&QTableView::clicked,this,[this](const QModelIndex &index){if(index.isValid())timelineDetail_->setText(index.data(Qt::ToolTipRole).toString());});
                auto *note=new QLabel(QCoreApplication::translate("MeetingUI", "Browse the entire retained session by event; parallel operations are linked via parent operations without summing phase durations.\nDurations are omitted when start or end events are missing. Closing keeps session evidence in memory until leave; trimming does not mean events never occurred."),content);
                note->setWordWrap(true);grid->addWidget(note,5,0);
                scroll->setWidget(content);tabs_->addTab(scroll,names[page]);continue;
            }
            auto chart=[&](std::initializer_list<MetricId> ids,int row,int column,int span) {
                auto *widget=new TelemetryTimeSeriesWidget(content);
                grid->addWidget(widget,row,column,1,span);charts_.push_back({page,widget,std::vector<MetricId>(ids)});
            };
            if(page==0) {
                auto *networkCards = new QHBoxLayout;
                vertical->insertLayout(0,networkCards);
                for (int i=0;i<4;++i) {
                    const auto id = static_cast<MetricId>(int(MetricId::Rtt)+i);
                    networkCards->addWidget(Card(content,TelemetryMetricLabel(id),networkValues_[i]),1);
                }
                networkEmpty_ = new QLabel(content);
                networkEmpty_->setWordWrap(true);
                networkEmpty_->setAlignment(Qt::AlignCenter);
                networkEmpty_->setObjectName(QStringLiteral("telemetryNetworkEmpty"));
                grid->addWidget(networkEmpty_,0,0,1,2);
                networkEmpty_->setMinimumHeight(92);
                chart({MetricId::Cpu},1,0,1);
                chart({MetricId::PrivateMemory},1,1,1);
                networkEmpty_->hide();
                chart({MetricId::Receive,MetricId::Send},0,0,2);
                chart({MetricId::Rtt,MetricId::Jitter},1,0,1);chart({MetricId::Loss,MetricId::Retransmit},1,1,1);
            } else if(page==1) {
                audioEmpty_=new QLabel(QCoreApplication::translate("MeetingUI", "Audio buffer and concealment statistics require WebRTC sampling."),content);
                audioEmpty_->setObjectName(QStringLiteral("telemetryAudioEmpty"));
                audioEmpty_->setAlignment(Qt::AlignCenter);
                audioEmpty_->setWordWrap(true);
                grid->addWidget(audioEmpty_,0,0,2,2);
                audioEmpty_->hide();
                chart({MetricId::AudioDelay,MetricId::AudioTarget},0,0,2);chart({MetricId::Concealment},1,0,2);
            } else if(page==2) {
                chart({MetricId::Cpu},0,0,1);chart({MetricId::UiLag},0,1,1);
                chart({MetricId::PrivateMemory,MetricId::WorkingSet},1,0,2);
            } else {
                video_=new QLabel(content);video_->setWordWrap(true);grid->addWidget(video_,0,0,1,2);
                chart({MetricId::WindowSubmitFps},1,0,2);
                histogramMode_=createAccessibleComboBox(content);histogramMode_->setObjectName(QStringLiteral("telemetryHistogramMode"));
                histogramMode_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Histogram display mode"));
                histogramMode_->addItems({
                    QCoreApplication::translate("MeetingUI", "Coarse bins · Count"),
                    QCoreApplication::translate("MeetingUI", "Coarse bins · Ratio"),
                    QCoreApplication::translate("MeetingUI", "Fine bins · Count"),
                    QCoreApplication::translate("MeetingUI", "Fine bins · Ratio")});
                grid->addWidget(histogramMode_,2,0,1,2);
                histogram_=new TelemetryHistogramWidget(content);histogram_->setObjectName(QStringLiteral("telemetryHistogram"));grid->addWidget(histogram_,3,0,1,2);
                connect(histogramMode_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int mode){histogram_->SetMode(mode>=2,mode%2!=0);});
                stalls_=new TelemetryStallWidget(content);stalls_->setObjectName(QStringLiteral("telemetryStalls"));grid->addWidget(stalls_,4,0,1,2);
                bars_=new TelemetryStageBarsWidget(content);bars_->setObjectName(QStringLiteral("telemetryStageBars"));grid->addWidget(bars_,5,0,1,2);
                auto *note=new QLabel(QCoreApplication::translate("MeetingUI", "Stages are independent cumulative maxima and must not be summed; CPU submit/block time does not equal GPU execution.\nDX11 may combine Render + Present; unsampled stages show as missing."),content);
                note->setWordWrap(true);grid->addWidget(note,6,0,1,2);
            }
            auto *detailsModel=new TelemetryTableModel(content);
            detailsModel->setHeaders({
                QCoreApplication::translate("MeetingUI", "Metric"),
                QCoreApplication::translate("MeetingUI", "Current value"),
                QCoreApplication::translate("MeetingUI", "Status / Age"),
                QCoreApplication::translate("MeetingUI", "Definition")});
            auto *details=CreateTelemetryTableView(content);
            details->setModel(detailsModel);
            details->setShowGrid(false);
            details->setItemDelegate(new TelemetryTableItemDelegate(details));
            details->setMouseTracking(true);
            details->setEditTriggers(QAbstractItemView::NoEditTriggers);details->verticalHeader()->hide();
            details->setSelectionBehavior(QAbstractItemView::SelectRows);
            details->setAlternatingRowColors(true);
            details->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
            details->horizontalHeader()->setStretchLastSection(true);details->setMinimumHeight(240);
            details->setObjectName(QStringLiteral("telemetryLiveDetails%1").arg(page));
            const int start=page==0?0:page==1?7:page==2?10:17;
            const int end=page==0?7:page==1?10:page==2?17:int(MetricId::Count);
            std::vector<std::vector<TelemetryTableCell>> initRows;
            initRows.reserve(static_cast<std::size_t>(end-start));
            for(int id=start;id<end;++id) {
                const auto &metric=TelemetryMetric(static_cast<MetricId>(id));
                initRows.push_back({
                    {TelemetryMetricLabel(static_cast<MetricId>(id)),QString()},
                    {QString(),QString()},
                    {QString(),QString()},
                    {QString::fromUtf8(metric.semantics),QString()},
                });
            }
            detailsModel->setRows(std::move(initRows));
            detailTables_[page]=details;
            detailModels_[page]=detailsModel;
            auto *toggle=new QPushButton(QCoreApplication::translate("MeetingUI", "Show Metric Definitions"),content);toggle->setCheckable(true);
            Style::setControlRole(*toggle, Style::ControlRole::Secondary);
            connect(toggle,&QPushButton::toggled,details,&QWidget::setVisible);
            connect(toggle,&QPushButton::toggled,this,[this,toggle](bool shown){
                toggle->setText(shown
                    ? QCoreApplication::translate("MeetingUI", "Hide Metric Definitions")
                    : QCoreApplication::translate("MeetingUI", "Show Metric Definitions"));
                if(shown && lastFrame_)Present(lastFrame_);
            });details->hide();
            vertical->addWidget(toggle);vertical->addWidget(details);
            scroll->setWidget(content);tabs_->addTab(scroll,names[page]);
        }
        pipelineTable_ = MakePipelineLatencyTable(tabs_);
        pipelineTable_->setObjectName(QStringLiteral("telemetryPipelineLatency"));
        tabs_->addTab(pipelineTable_, pipelineTable_->accessibleName());

        auto *ftScroll = new QScrollArea(tabs_);
        ftScroll->setWidgetResizable(true);
        ftScroll->setFrameShape(QFrame::NoFrame);
        ftScroll->setObjectName(QStringLiteral("telemetryFrameTracePage"));
        ftScroll->viewport()->setAutoFillBackground(false);
        Style::setSurfaceRole(*ftScroll->viewport(), Style::SurfaceRole::ContentTransparent);
        auto *ftContent = new QWidget(ftScroll);
        ftContent->setAutoFillBackground(false);
        Style::setSurfaceRole(*ftContent, Style::SurfaceRole::ContentTransparent);
        auto *ftLayout = new QVBoxLayout(ftContent);
        ftLayout->setSpacing(10);

        auto *ftControls = new QHBoxLayout;
        ftControls->setSpacing(8);
        auto *ftModeLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Sampling mode"), ftContent);
        ftControls->addWidget(ftModeLabel);
        frameTraceMode_ = createAccessibleComboBox(ftContent);
        frameTraceMode_->setObjectName(QStringLiteral("telemetryFrameTraceMode"));
        frameTraceMode_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Frame trace sampling mode"));
        frameTraceMode_->addItem(QCoreApplication::translate("MeetingUI", "Off"), 0);
        frameTraceMode_->addItem(QCoreApplication::translate("MeetingUI", "Normal (1 Hz)"), 1);
        frameTraceMode_->addItem(QCoreApplication::translate("MeetingUI", "Diagnostic (5 Hz, 30 s)"), 2);
        ftModeLabel->setBuddy(frameTraceMode_);
        ftControls->addWidget(frameTraceMode_);

        auto *ftTrackLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Target track"), ftContent);
        ftControls->addWidget(ftTrackLabel);
        frameTraceTrack_ = createElidedAccessibleComboBox(ftContent);
        frameTraceTrack_->setObjectName(QStringLiteral("telemetryFrameTraceTrack"));
        frameTraceTrack_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Frame trace target track"));
        frameTraceTrack_->setMinimumContentsLength(12);
        frameTraceTrack_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        frameTraceTrack_->addItem(QCoreApplication::translate("MeetingUI", "No remote tracks"), QString());
        ftTrackLabel->setBuddy(frameTraceTrack_);
        ftControls->addWidget(frameTraceTrack_);

        frameTraceNextJoinTrailer_ = new QCheckBox(
            QCoreApplication::translate("MeetingUI", "Packet trailer on next join"), ftContent);
        frameTraceNextJoinTrailer_->setObjectName(QStringLiteral("telemetryFrameTraceNextJoinTrailer"));
        frameTraceNextJoinTrailer_->setToolTip(QCoreApplication::translate(
            "MeetingUI",
            "Opt in to LKTS frame-ID packet trailers on the next meeting join. Default stays off; mid-meeting changes take effect on next join."));
        frameTraceNextJoinTrailer_->setChecked(OpenMeeting::FrameTracePacketTrailerEnabledForNextSession());
        ftControls->addWidget(frameTraceNextJoinTrailer_);
        ftControls->addStretch(1);

        frameTraceRefresh_ = new QPushButton(QCoreApplication::translate("MeetingUI", "Refresh"), ftContent);
        frameTraceRefresh_->setObjectName(QStringLiteral("telemetryFrameTraceRefresh"));
        frameTraceRefresh_->setAutoDefault(false);
        Style::setControlRole(*frameTraceRefresh_, Style::ControlRole::Secondary);
        ftControls->addWidget(frameTraceRefresh_);

        frameTraceExport_ = new QPushButton(QCoreApplication::translate("MeetingUI", "Save JSON"), ftContent);
        frameTraceExport_->setObjectName(QStringLiteral("telemetryFrameTraceExport"));
        frameTraceExport_->setAutoDefault(false);
        Style::setControlRole(*frameTraceExport_, Style::ControlRole::Secondary);
        frameTraceExport_->setEnabled(false);
        ftControls->addWidget(frameTraceExport_);
        ftLayout->addLayout(ftControls);

        auto *ftCards = new QHBoxLayout;
        ftCards->setSpacing(10);
        const std::array<QString, 4> ftCardTitles{
            QCoreApplication::translate("MeetingUI", "Mode"),
            QCoreApplication::translate("MeetingUI", "Clock sync"),
            QCoreApplication::translate("MeetingUI", "E2E T01→T19"),
            QCoreApplication::translate("MeetingUI", "E2E T01→T20"),
        };
        for (int i = 0; i < 4; ++i) {
            ftCards->addWidget(Card(ftContent, ftCardTitles[static_cast<std::size_t>(i)], frameTraceCards_[static_cast<std::size_t>(i)]), 1);
        }
        ftLayout->addLayout(ftCards);

        frameTraceBanner_ = new QLabel(ftContent);
        frameTraceBanner_->setObjectName(QStringLiteral("telemetryFrameTraceBanner"));
        frameTraceBanner_->setWordWrap(true);
        ftLayout->addWidget(frameTraceBanner_);

        frameTraceMeta_ = new QLabel(ftContent);
        frameTraceMeta_->setObjectName(QStringLiteral("telemetryFrameTraceMeta"));
        frameTraceMeta_->setWordWrap(true);
        frameTraceMeta_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ftLayout->addWidget(frameTraceMeta_);

        frameTraceTable_ = MakeFrameTraceTable(ftContent);
        frameTraceTable_->setObjectName(QStringLiteral("telemetryFrameTraceTable"));
        frameTraceTable_->setMinimumHeight(320);
        ftLayout->addWidget(frameTraceTable_, 1);

        frameTraceStatus_ = new QLabel(ftContent);
        frameTraceStatus_->setObjectName(QStringLiteral("telemetryFrameTraceStatus"));
        frameTraceStatus_->setWordWrap(true);
        ftLayout->addWidget(frameTraceStatus_);

        auto *ftNote = new QLabel(FrameTraceUnavailableNote(), ftContent);
        ftNote->setObjectName(QStringLiteral("telemetryFrameTraceNote"));
        ftNote->setWordWrap(true);
        ftLayout->addWidget(ftNote);

        ftScroll->setWidget(ftContent);
        tabs_->addTab(ftScroll, QCoreApplication::translate("MeetingUI", "Frame Trace"));

        const bool hasRoom = !room_.expired();
        frameTraceMode_->setEnabled(hasRoom);
        frameTraceRefresh_->setEnabled(hasRoom);

        layout->addLayout(footer);
        connect(filter_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){
            if (Page()==5 && lastFrame_) PresentPipeline();
        });
        connect(frameTraceMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            auto room = room_.lock();
            if (!room) {
                return;
            }
            const int modeInt = frameTraceMode_->currentData().toInt();
            livekit::telemetry::FrameTraceConfig cfg;
            if (modeInt == 1) cfg.mode = livekit::telemetry::FrameTraceMode::Normal;
            else if (modeInt == 2) cfg.mode = livekit::telemetry::FrameTraceMode::Diagnostic;
            else cfg.mode = livekit::telemetry::FrameTraceMode::Off;
            if (room->SetFrameTraceConfig(cfg)) {
                frameTraceActive_ = (modeInt != 0);
                RefreshFrameTrace(true);
                if (modeInt != 0) {
                    const auto seq = ++frameTraceReqSeq_;
                    QTimer::singleShot(300, this, [this, seq] {
                        if (seq == frameTraceReqSeq_ && isVisible() && !isMinimized() &&
                            Page() == 6 && !frozen_) {
                            RefreshFrameTrace(true);
                        }
                    });
                } else {
                    ++frameTraceReqSeq_;
                }
            }
        });
        connect(frameTraceTrack_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            RenderFrameTrace(true);
        });
        connect(frameTraceNextJoinTrailer_, &QCheckBox::toggled, this, [](bool checked) {
            OpenMeeting::SetFrameTracePacketTrailerEnabledForNextSession(checked);
        });
        connect(frameTraceRefresh_, &QPushButton::clicked, this, [this] {
            RefreshFrameTrace(true);
        });
        connect(frameTraceExport_, &QPushButton::clicked, this, [this] {
            if (!frozen_) {
                if (auto room = room_.lock()) {
                    lastFrameTraceRaw_ = room->FrameTraceSnapshotJson();
                    frameTraceLoaded_ = true;
                    RenderFrameTrace(false);
                }
            }
            SaveSanitizedFrameTraceJson(this, lastFrameTraceRaw_, frameTraceStatus_);
        });
        for (auto *choice : {range_, filter_, timelineFilter_, histogramMode_, frameTraceMode_, frameTraceTrack_})
            if (choice) AppTheme::setStyleVariant(*choice, "compact-choice");
        AppTheme::styleChoiceControls(*this,AppTheme::Tone::Dark);
        controller_=new TelemetryPanelController(std::move(store),this);controller_->BindSession(key_);
        connect(freeze,&QPushButton::toggled,this,[this,freeze](bool frozen) {
            frozen_ = frozen;
            range_->setEnabled(!frozen);
            if (frameTraceRefresh_) frameTraceRefresh_->setEnabled(!frozen && !room_.expired());
            freeze->setText(frozen ? QCoreApplication::translate("MeetingUI", "Resume live") : QCoreApplication::translate("MeetingUI", "Freeze view"));
            controller_->SetFrozen(frozen);
        });
        connect(persistent_,&QCheckBox::toggled,this,[this](bool checked) {
            setAttribute(Qt::WA_DeleteOnClose,!checked);
            controller_->SetKeepCollecting(checked);
        });
        connect(controller_,&TelemetryPanelController::FrameReady,this,[this](PanelFramePtr frame){Present(std::move(frame));});
        auto view=[this] {
            histogramPublished_=false;
            const int page = Page();
            range_->setVisible(page < 4);
            filter_->setVisible(page==5);
            controller_->SetView(static_cast<TelemetryPage>(page), range_->currentData().toInt());
            if (page == 6 && !frozen_ && (!frameTraceLoaded_ || frameTraceActive_)) {
                RefreshFrameTrace(true);
            }
        };
        view();
        connect(tabs_,&QTabWidget::currentChanged,this,[view](int){view();});
        connect(range_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[view](int){view();});
        connect(legacy,&QPushButton::clicked,this,[this] {
            QVariantMap projection;
            if (lastFrame_ && lastFrame_->sourceRecord)
                projection = OpenMeeting::ProjectTelemetrySnapshot(lastFrame_->sourceRecord->snapshot);
            projection.insert(QStringLiteral("pipelineLatency"), PipelineValue());
            QString ftJson;
            if (!frozen_) {
                if (auto room = room_.lock()) {
                    ftJson = QString::fromStdString(room->FrameTraceSnapshotJson());
                } else if (!lastFrameTraceRaw_.empty()) {
                    ftJson = QString::fromStdString(lastFrameTraceRaw_);
                }
            } else if (!lastFrameTraceRaw_.empty()) {
                ftJson = QString::fromStdString(lastFrameTraceRaw_);
            }
            auto *dialog=OpenTelemetryDetailsDialog(
                this, projection, ftJson, QString::fromStdString(key_.anonymousId));
            dialog->setWindowTitle(QCoreApplication::translate("MeetingUI", "Full Telemetry Snapshot · Export & History (At Open)"));
        });
    }
    ~LiveTelemetryDialog() override {
        MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }
    void EndSession() {
        frameTraceActive_ = false;
        ++frameTraceReqSeq_;
        std::string{}.swap(lastFrameTraceRaw_);
        frameTraceLoaded_ = false;
        if (frameTraceTable_ && frameTraceTable_->model()) {
            static_cast<TelemetryTableModel *>(frameTraceTable_->model())->clear();
        }
        persistent_->setChecked(false);
        controller_->Stop();
        close();
        if (testAttribute(Qt::WA_DeleteOnClose)) {
            deleteLater();
        }
    }
protected:
    void showEvent(QShowEvent *e) override {
        AppDialog::showEvent(e);
        controller_->SetPresentationVisible(!isMinimized());
        if (!isMinimized() && Page() == 6 && !frozen_ && (!frameTraceLoaded_ || frameTraceActive_)) {
            RefreshFrameTrace(true);
        }
    }
    void hideEvent(QHideEvent *e) override {controller_->SetPresentationVisible(false);AppDialog::hideEvent(e);}
    void changeEvent(QEvent *e) override {
        AppDialog::changeEvent(e);
        if(controller_ && e->type()==QEvent::WindowStateChange)controller_->SetPresentationVisible(isVisible()&&!isMinimized());
    }
    void closeEvent(QCloseEvent *e) override {if(!persistent_->isChecked())controller_->Stop();AppDialog::closeEvent(e);}
    void done(int result) override {if(!persistent_->isChecked())controller_->Stop();AppDialog::done(result);}
private:
    int Page() const { return tabs_->currentIndex()-1; }
    static QWidget *Card(QWidget *parent,const QString &title,QLabel *&value) {
        auto *card = new QFrame(parent);
        card->setObjectName(QStringLiteral("telemetryCard"));
        Style::setSurfaceRole(*card, Style::SurfaceRole::Card);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(14,10,14,10);
        layout->setSpacing(4);
        auto *label = new QLabel(title,card);
        label->setObjectName(QStringLiteral("telemetryCaption"));
        Style::setTypographyRole(*label, Style::TypographyRole::Caption);
        Style::setSemanticState(*label, Style::SemanticState::Muted);
        layout->addWidget(label);
        value = new QLabel(QStringLiteral("—"),card);
        value->setObjectName(QStringLiteral("telemetryValue"));
        Style::setTypographyRole(*value, Style::TypographyRole::Title);
        label->setBuddy(value);
        layout->addWidget(value);
        return card;
    }
    QVariantMap PipelineValue() const {
        if (!lastFrame_ || !lastFrame_->sourceRecord) return {};
        return OpenMeeting::ProjectPipelineLatency(lastFrame_->sourceRecord->snapshot, lastFrame_->end);
    }

    void PresentPipeline() {
        auto projection=PipelineValue();
        const auto rows=projection.value("rows").toList();
        QStringList names{QCoreApplication::translate("MeetingUI", "All streams")};
        QStringList scopes{QString()};
        // Resolve display labels only here. The diagnostic projection stays anonymous.
        std::unordered_map<uint64_t,livekit::Room::PipelineDisplayInfo> labels;
        if (auto room=room_.lock(); room && !rows.empty()) {
            const auto &window=lastFrame_->sourceRecord->snapshot.pipeline_latency;
            if (window) labels=room->PipelineDisplayNames(window->room_generation);
        }
        for (const auto &row : rows) {
            const auto sample=row.toMap();
            if (sample.value("kind")=="room_audio") continue;
            const int index=sample.value("trackIndex").toInt();
            if (index<=0) continue;
            const auto scope=(sample.value("local").toBool() ? QCoreApplication::translate("MeetingUI", "Local video") : QCoreApplication::translate("MeetingUI", "Remote video"))
                +QStringLiteral(" #%1").arg(index);
            if (scopes.contains(scope)) continue;
            scopes.push_back(scope);
            const auto it=labels.find(index);
            const auto *info=it==labels.end() ? nullptr : &it->second;
            names.push_back(PipelineStreamLabel(sample.value("local").toBool(),
                info ? QString::fromStdString(info->name) : QString(),
                info ? info->source : livekit::TrackSource::Unknown));
        }
        if (names!=streamNames_ || scopes!=streamScopes_) {
            const QSignalBlocker blocker(filter_);
            const auto selected=streamScopes_.value(filter_->currentIndex());
            filter_->clear();
            filter_->addItems(names);
            filter_->setCurrentIndex(std::max<int>(0,static_cast<int>(scopes.indexOf(selected))));
            streamScopes_=scopes;
            streamNames_=names;
        }
        ShowPipelineLatency(pipelineTable_,projection);
        auto *model=pipelineTable_->model();
        bool matching=true;
        for (int i=0;i<model->rowCount();++i) {
            const auto scope=model->index(i,3).data().toString();
            if (scopes.indexOf(scope)>0) matching=scope==scopes.value(filter_->currentIndex());
            const bool hide=filter_->currentIndex()>0 && !matching &&
                scope!=QCoreApplication::translate("MeetingUI", "Room") &&
                scope!=QCoreApplication::translate("MeetingUI", "Canvas");
            if (pipelineTable_->isRowHidden(i)!=hide) pipelineTable_->setRowHidden(i,hide);
        }
    }
    void Present(PanelFramePtr frame) {
        lastFrame_=frame;
        auto text=[&](MetricId id){return TelemetryReadingText(id,frame->readings[static_cast<size_t>(id)]);};
        using A = livekit::telemetry::Availability;
        const bool disabled = !frame->waiting && !frame->samplingEnabled;
        const auto *s = frame->sourceRecord ? &frame->sourceRecord->snapshot : nullptr;
        const auto dash = QStringLiteral("—");
        const auto value = [&](MetricId id) {
            const auto &r = frame->readings[static_cast<size_t>(id)];
            return r.PlotValue(id) ? text(id) : dash;
        };
        const bool stalled = frame->readings[size_t(MetricId::StallActive)].PlotValue(MetricId::StallActive).value_or(0)>0;
        const bool timeout = !disabled && s && s->availability == A::Timeout;
        const bool stale = !disabled && frame->readings[size_t(MetricId::Receive)].display == A::Stale;
        badge_->setText(stalled ? QCoreApplication::translate("MeetingUI", "Render stalled") : disabled ? QCoreApplication::translate("MeetingUI", "Sampling off")
            : timeout ? QCoreApplication::translate("MeetingUI", "Sampling timeout") : stale ? QCoreApplication::translate("MeetingUI", "Stale")
            : frame->waiting ? QCoreApplication::translate("MeetingUI", "Waiting for data") : QCoreApplication::translate("MeetingUI", "Sampling on"));
        AppTheme::setStyleVariant(*badge_,stalled ? "critical" : (timeout || stale) ? "caution" : "neutral");
        Style::setSemanticState(*badge_, stalled ? Style::SemanticState::Danger
            : (timeout || stale) ? Style::SemanticState::Warning
            : Style::SemanticState::Success);
        settings_->setVisible(disabled);
        summary_->setText(disabled
            ? QCoreApplication::translate("MeetingUI", "WebRTC sampling is off. Enable “Continuously collect WebRTC stats every second” in General settings. Resource monitoring continues.")
            : frame->waiting ? QCoreApplication::translate("MeetingUI", "Waiting for session samples")
            : QCoreApplication::translate("MeetingUI", "Receive %1    Send %2    RTT %3    Loss %4")
                .arg(value(MetricId::Receive),value(MetricId::Send),value(MetricId::Rtt),value(MetricId::Loss)));
        if (Page()==-1) {
            const auto duration = s ? s->session_duration_ms : -1;
            overviewValues_[0]->setText(duration < 0 ? dash :
                QStringLiteral("%1:%2:%3").arg(duration/3600000,2,10,QChar('0'))
                    .arg(duration/60000%60,2,10,QChar('0')).arg(duration/1000%60,2,10,QChar('0')));
            overviewValues_[1]->setText(s && s->admission_to_usable_availability==A::Valid && s->admission_to_usable_ms>=0
                ? QString::number(s->admission_to_usable_ms)+QStringLiteral(" ms") : dash);
            overviewValues_[2]->setText(s ? QString::number(s->reconnect_episodes) : dash);
            overviewValues_[3]->setText(value(MetricId::Cpu));
            overviewValues_[4]->setText(value(MetricId::PrivateMemory));
            overviewValues_[5]->setText(value(MetricId::UiLag));
        }
        if (Page()==0) {
            networkEmpty_->setVisible(disabled || frame->waiting);
            networkEmpty_->setText(disabled
                ? QCoreApplication::translate("MeetingUI", "No network samples while WebRTC sampling is off. After enabling it, allow two samples for bitrate and loss.")
                : QCoreApplication::translate("MeetingUI", "Waiting for session samples"));
            for (int i=0;i<4;++i) {
                networkValues_[i]->parentWidget()->setVisible(!disabled && !frame->waiting);
                networkValues_[i]->setText(disabled ? dash : value(static_cast<MetricId>(int(MetricId::Rtt)+i)));
            }
        }
        if(Page()>=1 && Page()<=3) {
            static constexpr MetricId ids[][4] = {
                {MetricId::AudioDelay,MetricId::AudioTarget,MetricId::Concealment},
                {MetricId::Cpu,MetricId::PrivateMemory,MetricId::Threads,MetricId::Handles},
                {MetricId::WindowSubmitFps,MetricId::RenderBindings,MetricId::StallCount}};
            for (int i=0;i<4;++i) {
                auto *label=pageValues_[Page()-1][i];
                if (label) label->setText(Page()==1 && disabled ? dash : value(ids[Page()-1][i]));
            }
            if (Page()==1) audioEmpty_->setVisible(disabled);
        }
        if (Page()==4) {
            const auto &events=frame->timeline;
            pageValues_[3][0]->setText(events ? QString::number(events->events.size()) : dash);
            pageValues_[3][1]->setText(events ? QString::number(events->omitted) : dash);
            pageValues_[3][2]->setText(events ? QString::number(events->admissionDrops) : dash);
        }
        retained_->setText(frame->waiting?QCoreApplication::translate("MeetingUI", "Waiting for session samples"):
            (range_->currentData().toInt()==0
                ?QCoreApplication::translate("MeetingUI", "Retained %1 s · Revision %2").arg(frame->retainedSeconds).arg(frame->sourceRevision)
                :QCoreApplication::translate("MeetingUI", "Chart retained %1 s · Window %2 s").arg(frame->retainedSeconds).arg(range_->currentData().toInt())));
        if(Page()==4)retained_->setText(QCoreApplication::translate("MeetingUI", "Session evidence · Independent of chart window"));
        if(Page()==6)retained_->setText(QCoreApplication::translate("MeetingUI", "Sampled frames · Independent of rolling window"));
        for(const auto &chart:charts_) if(chart.page==Page()) {
            const bool network = chart.ids.front() <= MetricId::Retransmit;
            const bool hide = (Page()==1 && disabled) || (network && (disabled || frame->waiting)) ||
                (Page()==0 && !network && !disabled);
            if (chart.widget->isHidden() != hide) chart.widget->setVisible(!hide);
            if (hide) continue;
            auto data=std::make_shared<ChartFrame>();data->begin=frame->begin;data->end=frame->end;
            data->timeOrigin=frame->timeOrigin;
            for(auto id:chart.ids)data->series.push_back(frame->series[static_cast<size_t>(id)]);
            chart.widget->SetFrame(data);
        }
        if(Page()==3) {
            video_->setText(QCoreApplication::translate("MeetingUI", "Render state %1    Total stall time %2    Dropped observations %3")
                .arg(text(MetricId::StallActive),text(MetricId::StallDuration)).arg(frame->renderEventDrops));
            video_->setToolTip(QCoreApplication::translate("MeetingUI", "Window submit rate: %1 · Continuous bindings: %2\nCumulative avg submit rate: %3 (not display FPS)\nState: %4 · Cumulative stalls: %5 / %6\nNative stall events dropped: %7 (unobserved intervals not interpolated)")
                .arg(text(MetricId::WindowSubmitFps),text(MetricId::RenderBindings),text(MetricId::SubmitFps),
                    text(MetricId::StallActive),text(MetricId::StallCount),text(MetricId::StallDuration)).arg(frame->renderEventDrops));
            if(!histogramPublished_ || histogramScope_!=frame->histogram.scope || histogramAvailability_!=frame->histogram.availability
                || frame->end-histogramPublishedAt_>=std::chrono::seconds(5)) {
                histogram_->SetFrame(frame->histogram);histogramPublished_=true;histogramPublishedAt_=frame->end;
                histogramScope_=frame->histogram.scope;histogramAvailability_=frame->histogram.availability;
            }
            stalls_->SetFrame(frame->timeline,frame->begin,frame->end,frame->timeOrigin);
            auto data=std::make_shared<StageBarsFrame>();for(size_t i=0;i<4;++i)data->readings[i]=frame->readings[size_t(MetricId::Convert)+i];bars_->SetFrame(data);
        }
        if(Page()==4) PresentTimeline(frame->timeline);
        if(Page()==5) PresentPipeline();
        if(Page()==6 && !frozen_ && frameTraceActive_) RefreshFrameTrace(false);
        for(int page=0;page<4;++page) {
            int start=page==0?0:page==1?7:page==2?10:17;
            auto *table=detailTables_[page];auto *model=detailModels_[page];
            if(!table || !model || page!=Page() || !table->isVisible())continue;
            for(int row=0;row<model->rowCount();++row) {
                auto id=static_cast<MetricId>(start+row);const auto &r=frame->readings[start+row];
                const auto valueText=disabled && page<2 ? QStringLiteral("—") : text(id);
                model->setCell(row,1,valueText);
                auto age=r.freshnessAt==TelemetryClock::time_point{}?QStringLiteral("—"):
                    QCoreApplication::translate("MeetingUI", "%1 s").arg(QString::number(std::chrono::duration<double>(frame->end-r.freshnessAt).count(),'f',1));
                auto statusText=disabled && page<2 ? QCoreApplication::translate("MeetingUI", "Sampling off")
                    : TelemetryAvailabilityText(r.display)+QStringLiteral(" / ")+age;
                if(id==MetricId::Threads && r.sampledAt!=TelemetryClock::time_point{})
                    statusText=QCoreApplication::translate("MeetingUI", "%1 / Cache age %2 s")
                        .arg(TelemetryAvailabilityText(r.display))
                        .arg(std::chrono::duration<double>(frame->end-r.sampledAt).count(),0,'f',1);
                const auto tipText=QCoreApplication::translate("MeetingUI", "Native status: %1; %2; rev %3").arg(TelemetryAvailabilityText(r.native),
                    r.observedTime
                        ? QCoreApplication::translate("MeetingUI", "First observed time")
                        : QCoreApplication::translate("MeetingUI", "Source sample time")).arg(r.sourceRevision);
                model->setCell(row,2,statusText,tipText);
            }
        }
    }
    void PresentTimeline(TimelineFramePtr frame) {
        timelineSource_=frame;
        if(!frame) {
            timelineStatus_->setText(QCoreApplication::translate("MeetingUI", "No session events yet"));timelineModel_->clear();
            timelineLanes_->SetFrame({});timelineDetail_->setText(QCoreApplication::translate("MeetingUI", "No operation details"));
            QSignalBlocker blocked(timelineFilter_);timelineFilter_->clear();timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Entire retained session"),QString());
            timelineSequence_=~std::uint64_t{};return;
        }
        const auto last=frame->events.empty()?0:frame->events.back().event_sequence;
        if(last==timelineSequence_ && timelineNativeDrops_==(lastFrame_?lastFrame_->renderEventDrops:0) && frame->events.size()==timelineCount_ && frame->omitted==timelineOmitted_ && frame->admissionDrops==timelineDrops_)return;
        timelineNativeDrops_=lastFrame_?lastFrame_->renderEventDrops:0;
        timelineSequence_=last;timelineCount_=frame->events.size();timelineOmitted_=frame->omitted;timelineDrops_=frame->admissionDrops;
        {
            QSignalBlocker blocked(timelineFilter_);const auto selected=timelineFilter_->currentData().toString();
            timelineFilter_->clear();timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Entire retained session"),QString());
            int reconnect=0;std::set<std::string> options;
            for(const auto &e:frame->events) {
                if((e.event_name=="admission.started" || e.event_name=="admission.terminal") && options.insert(e.operation_id).second)
                    timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Join"),QString::fromStdString(e.operation_id));
                else if((e.event_name=="reconnect.episode.started" || e.event_name=="reconnect.episode.terminal") && options.insert(e.operation_id).second)
                    timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Retained reconnect %1").arg(++reconnect),QString::fromStdString(e.operation_id));
            }
            auto index=timelineFilter_->findData(selected);
            if(index<0 && !selected.isEmpty()) {timelineFilter_->addItem(QCoreApplication::translate("MeetingUI", "Selected operation trimmed"),selected);index=timelineFilter_->count()-1;}
            timelineFilter_->setCurrentIndex(std::max(0,index));
        }
        auto view=BuildTimelineView(frame,timelineFilter_->currentData().toString().toStdString());
        const auto visible=view.tableEvents;
        timelineLanes_->SetFrame(std::move(view));
        QString admission=QCoreApplication::translate("MeetingUI", "Join -> Ready: incomplete evidence");
        for(const auto &terminal:frame->events) {
            if(terminal.event_name!="startup.terminal")continue;
            const auto start=std::find_if(frame->events.begin(),frame->events.end(),[&](const auto &e){return e.event_name=="admission.started" && e.operation_id==terminal.parent_operation_id;});
            if(start==frame->events.end())continue;
            if((terminal.outcome=="success" || terminal.outcome=="degraded_success") && terminal.source_monotonic_us>=start->source_monotonic_us)
                admission=QCoreApplication::translate("MeetingUI", "Join -> Ready: %1 ms (lifecycle enqueue time, not first frame)").arg(double(terminal.source_monotonic_us-start->source_monotonic_us)/1000,0,'f',1);
            else admission=QCoreApplication::translate("MeetingUI", "Join -> Ready: %1").arg(QString::fromStdString(terminal.outcome));
        }
        timelineStatus_->setText(admission);
        timelineStatus_->setToolTip(admission+QStringLiteral("\n")+QCoreApplication::translate("MeetingUI", "Session events: %1 · Trimmed: %2 · Pipeline dropped: %3 (process totals)\nLive view shows accepted events; check export for disk completeness. Times are relative to the earliest retained event.\nNative stall drops: %4; unrecorded intervals cannot be estimated.")
            .arg(frame->events.size()).arg(frame->omitted).arg(frame->admissionDrops).arg(lastFrame_?lastFrame_->renderEventDrops:0));
        std::uint64_t origin=(std::numeric_limits<std::uint64_t>::max)();std::set<std::string> starts;
        for(const auto &e:frame->events) {if(e.source_monotonic_us)origin=std::min(origin,e.source_monotonic_us);if(e.event_name.ends_with(".started"))starts.insert(e.operation_id);}
        std::vector<std::vector<TelemetryTableCell>> rows;
        rows.reserve(visible.size());
        for(const auto index:visible) {
            const auto &e=frame->events[index];
            QString name=QString::fromStdString(e.event_name);
            if(e.event_name=="admission.started")name=QCoreApplication::translate("MeetingUI", "Admission accepted");
            else if(e.event_name=="admission.terminal")name=QCoreApplication::translate("MeetingUI", "Admission ended");
            else if(e.event_name=="room.connect.started")name=QCoreApplication::translate("MeetingUI", "Room connect started");
            else if(e.event_name=="room.connect.terminal")name=QCoreApplication::translate("MeetingUI", "Room connect ended");
            else if(e.event_name=="startup.terminal")name=QCoreApplication::translate("MeetingUI", "Media startup ended");
            else if(e.event_name=="reconnect.episode.started")name=QCoreApplication::translate("MeetingUI", "Reconnect started");
            else if(e.event_name=="reconnect.episode.terminal")name=QCoreApplication::translate("MeetingUI", "Reconnect ended");
            else if(e.event_name=="media.first_observed")name=e.measurement_point=="first_decoded"?QCoreApplication::translate("MeetingUI", "First frame decoded"):
                e.measurement_point=="first_pcm"?QCoreApplication::translate("MeetingUI", "First PCM audio"):QCoreApplication::translate("MeetingUI", "First render submit");
            else if(e.event_name=="render.stall.interval")name=QCoreApplication::translate("MeetingUI", "Stall · %1").arg(QString::fromStdString(e.boundary));
            QString state=QString::fromStdString(e.outcome);
            if((e.event_name.ends_with(".terminal") || e.event_name.ends_with(".completed")) && !starts.count(e.operation_id))state+=QCoreApplication::translate("MeetingUI", " · Missing start");
            if(e.event_name.ends_with(".started")) {
                const bool terminal=std::any_of(frame->events.begin(),frame->events.end(),[&](const auto &other){return other.operation_id==e.operation_id && (other.event_name.ends_with(".terminal") || other.event_name.ends_with(".completed"));});
                if(!terminal)state+=QCoreApplication::translate("MeetingUI", " · Missing end");
            }
            const QString timeStr=e.source_monotonic_us?QCoreApplication::translate("MeetingUI", "%1 s").arg(double(e.source_monotonic_us-origin)/1e6,0,'f',3):QCoreApplication::translate("MeetingUI", "Unknown time");
            const QString opStr=QString::fromStdString(e.operation_id.substr(0,12));
            const QString parentStr=QString::fromStdString(e.parent_operation_id.substr(0,12));
            const QString tip=QCoreApplication::translate("MeetingUI", "operation: %1\nparent: %2\nsession gen %3 · room gen %4 · binding %5 · event %6\nsafe reason %7 / %8 · outcome %9\nmeasurement point %10 · recovery epoch %11")
                .arg(QString::fromStdString(e.operation_id),QString::fromStdString(e.parent_operation_id))
                .arg(e.session_generation).arg(e.room_generation).arg(e.binding_epoch).arg(e.event_sequence)
                .arg(QString::fromStdString(e.error_code),QString::fromStdString(e.error_layer),QString::fromStdString(e.outcome),QString::fromStdString(e.measurement_point)).arg(e.recovery_epoch);
            rows.push_back({{timeStr,tip},{name,tip},{opStr,tip},{parentStr,tip},{state,tip}});
        }
        timelineModel_->setRows(std::move(rows));
    }
    void RefreshFrameTrace(bool forceFetch) {
        if (!isVisible() && !forceFetch) {
            return;
        }
        if (auto room = room_.lock()) {
            lastFrameTraceRaw_ = room->FrameTraceSnapshotJson();
        } else {
            lastFrameTraceRaw_.clear();
        }
        frameTraceLoaded_ = true;
        RenderFrameTrace(false);
    }

    void RenderFrameTrace(bool forceResize) {
        if (!frameTraceTable_) {
            return;
        }
        const QString preferredSid = frameTraceTrack_ ? frameTraceTrack_->currentData().toString() : QString();
        const auto vm = BuildFrameTraceView(lastFrameTraceRaw_, preferredSid);
        frameTraceActive_ = (vm.mode != QLatin1String("off"));
        if (frameTraceMode_) {
            const int targetMode = (vm.mode == QLatin1String("normal")) ? 1
                : (vm.mode == QLatin1String("diagnostic")) ? 2 : 0;
            if (frameTraceMode_->currentData().toInt() != targetMode) {
                const QSignalBlocker blocker(frameTraceMode_);
                const int idx = frameTraceMode_->findData(targetMode);
                if (idx >= 0) {
                    frameTraceMode_->setCurrentIndex(idx);
                }
            }
        }
        if (frameTraceTrack_) {
            QStringList expected = vm.trackSids;
            if (expected.isEmpty()) {
                expected.push_back(QString());
            }
            if (expected != frameTraceTrackSids_) {
                const QSignalBlocker blocker(frameTraceTrack_);
                frameTraceTrack_->clear();
                if (vm.trackSids.isEmpty()) {
                    frameTraceTrack_->addItem(QCoreApplication::translate("MeetingUI", "No remote tracks"), QString());
                } else {
                    for (const auto &sid : vm.trackSids) {
                        frameTraceTrack_->addItem(sid, sid);
                    }
                    const int idx = frameTraceTrack_->findData(vm.selectedTrackSid);
                    frameTraceTrack_->setCurrentIndex(std::max(0, idx));
                }
                frameTraceTrackSids_ = expected;
            }
        }
        const std::array<QString, 4> nextCards{vm.modeCard, vm.clockCard, vm.submitCard, vm.displayCard};
        for (std::size_t i = 0; i < 4; ++i) {
            if (frameTraceCards_[i] && frameTraceCards_[i]->text() != nextCards[i]) {
                frameTraceCards_[i]->setText(nextCards[i]);
            }
        }
        if (frameTraceBanner_ && frameTraceBanner_->text() != vm.bannerText) {
            frameTraceBanner_->setText(vm.bannerText);
        }
        if (frameTraceMeta_ && frameTraceMeta_->text() != vm.metaText) {
            frameTraceMeta_->setText(vm.metaText);
        }
        if (frameTraceExport_) {
            frameTraceExport_->setEnabled(vm.hasData);
        }
        const bool resizeCols = forceResize || (!frameTraceTableHasValues_ && vm.hasData) ||
            (frameTraceLastTrack_ != vm.selectedTrackSid);
        ShowFrameTraceTable(frameTraceTable_, vm.stageRows, resizeCols);
        frameTraceTableHasValues_ = vm.hasData;
        frameTraceLastTrack_ = vm.selectedTrackSid;
    }

    struct Chart {int page;TelemetryTimeSeriesWidget *widget;std::vector<MetricId> ids;};
    PanelFramePtr lastFrame_;
    TimelineFramePtr timelineSource_;
    TelemetryTimelineWidget *timelineLanes_=nullptr;
    QComboBox *timelineFilter_=nullptr;QLabel *timelineDetail_=nullptr;
    bool histogramPublished_=false;
    TelemetryClock::time_point histogramPublishedAt_{};
    std::uint64_t histogramScope_=0;
    livekit::telemetry::Availability histogramAvailability_=livekit::telemetry::Availability::Unknown;
    SessionKey key_;
    std::weak_ptr<livekit::Room> room_;
    QStringList streamScopes_;
    QTableView *pipelineTable_ = nullptr;
    QComboBox *frameTraceMode_ = nullptr;
    QComboBox *frameTraceTrack_ = nullptr;
    QCheckBox *frameTraceNextJoinTrailer_ = nullptr;
    QPushButton *frameTraceRefresh_ = nullptr;
    QPushButton *frameTraceExport_ = nullptr;
    std::array<QLabel *, 4> frameTraceCards_{};
    QLabel *frameTraceBanner_ = nullptr;
    QLabel *frameTraceMeta_ = nullptr;
    QLabel *frameTraceStatus_ = nullptr;
    QTableView *frameTraceTable_ = nullptr;
    QStringList frameTraceTrackSids_;
    QString frameTraceLastTrack_;
    std::string lastFrameTraceRaw_;
    std::uint64_t frameTraceReqSeq_ = 0;
    bool frameTraceActive_ = false;
    bool frameTraceLoaded_ = false;
    bool frameTraceTableHasValues_ = false;
    bool frozen_ = false;
    TelemetryPanelController *controller_=nullptr;
    QTabWidget *tabs_=nullptr;QComboBox *range_=nullptr;
    QCheckBox *persistent_=nullptr;
    std::array<QLabel*,6> overviewValues_{};
    std::array<QLabel*,4> networkValues_{};
    std::array<std::array<QLabel*,4>,4> pageValues_{};
    QLabel *audioEmpty_=nullptr;
    QComboBox *filter_=nullptr;
    QStringList streamNames_;
    QLabel *badge_=nullptr,*networkEmpty_=nullptr;
    QPushButton *settings_=nullptr;
    QLabel *summary_=nullptr,*retained_=nullptr,*video_=nullptr;
    TelemetryStageBarsWidget *bars_=nullptr;
    TelemetryHistogramWidget *histogram_=nullptr;TelemetryStallWidget *stalls_=nullptr;
    QComboBox *histogramMode_=nullptr;QTableView *timelineTable_=nullptr;TelemetryTableModel *timelineModel_=nullptr;QLabel *timelineStatus_=nullptr;
    std::uint64_t timelineSequence_=~std::uint64_t{},timelineOmitted_=0,timelineDrops_=0,timelineNativeDrops_=0;
    size_t timelineCount_=0;
    std::array<QTableView*,4> detailTables_{};
    std::array<TelemetryTableModel*,4> detailModels_{};
    std::vector<Chart> charts_;
};
}
QDialog *OpenLiveTelemetryDialog(QWidget *parent,SessionKey key,
    std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store, std::function<void()> openSettings, std::weak_ptr<livekit::Room> room) {
    auto *dialog=new LiveTelemetryDialog(parent,std::move(key),std::move(store),std::move(openSettings),std::move(room));dialog->show();return dialog;
}
void CloseLiveTelemetryDialog(QDialog *dialog) {
    if(auto *live=dynamic_cast<LiveTelemetryDialog*>(dialog)) live->EndSession();
}
} // namespace MeetingUI
