// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/uia_window_cleanup.h"
#include "telemetry_live_dialog.h"
#include "telemetry_panel_controller.h"
#include "telemetry_chart_widgets.h"
#include "telemetry_dialogs.h"
#include "telemetry_mvd_models.h"
#include "app_theme.h"
#include "whiteboard/accessible_combo_box.h"
#include "core/meeting_coordinator.h"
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
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

namespace MeetingUI {
namespace {
class LiveTelemetryDialog final : public QDialog {
public:
    LiveTelemetryDialog(QWidget *parent,SessionKey key,
        std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store,
        std::weak_ptr<livekit::Room> room)
    :QDialog(parent),key_(std::move(key)),store_(std::move(store)),room_(std::move(room)) {
        setObjectName(QStringLiteral("telemetryLiveDialog"));setAttribute(Qt::WA_DeleteOnClose);
        AppTheme::configureModelessWindow(*this);AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);
        setWindowFlag(Qt::WindowMinimizeButtonHint,false);
        AppTheme::setStyleVariant(*this,"telemetry-panel");
        setWindowTitle(QCoreApplication::translate("MeetingUI", "Meeting Telemetry · Live"));resize(960,740);setMinimumSize(680,480);
        auto *layout=new QVBoxLayout(this);
        summary_=new QLabel(this);summary_->setWordWrap(true);summary_->setObjectName(QStringLiteral("telemetryLiveSummary"));layout->addWidget(summary_);
        auto *toolbar=new QHBoxLayout;
        range_=createAccessibleComboBox(this);range_->setObjectName(QStringLiteral("telemetryTimeWindow"));
        range_->addItem(QCoreApplication::translate("MeetingUI", "Default"),0);
        range_->addItem(QCoreApplication::translate("MeetingUI", "60 seconds"),60);range_->addItem(QCoreApplication::translate("MeetingUI", "5 minutes"),300);
        range_->setToolTip(QCoreApplication::translate("MeetingUI", "Default uses the existing history cache; fixed durations use dedicated chart caches that accumulate over time."));
        range_->setAccessibleName(QCoreApplication::translate("MeetingUI", "Telemetry time range"));toolbar->addWidget(range_);
        persistent_=new QCheckBox(QCoreApplication::translate("MeetingUI", "Persist"),this);
        persistent_->setObjectName(QStringLiteral("telemetryPersistHistory"));
        persistent_->setToolTip(QCoreApplication::translate("MeetingUI", "This meeting only: continue sampling after closing this window and keep the selected range and charts until leaving; never saved to disk."));
        toolbar->addWidget(persistent_);
        retained_=new QLabel(this);retained_->setObjectName(QStringLiteral("telemetryRetainedHistory"));toolbar->addWidget(retained_,1);
        auto *legacy=new QPushButton(QCoreApplication::translate("MeetingUI", "Full Metrics, Export & History..."),this);toolbar->addWidget(legacy);
        auto *closeButton=new QPushButton(QCoreApplication::translate("MeetingUI", "Close"),this);
        closeButton->setObjectName(QStringLiteral("telemetryLiveClose"));
        closeButton->setAutoDefault(false);
        connect(closeButton,&QPushButton::clicked,this,&QDialog::close);
        toolbar->addWidget(closeButton);
        layout->addLayout(toolbar);
        tabs_=new QTabWidget(this);tabs_->setObjectName(QStringLiteral("telemetryLiveTabs"));layout->addWidget(tabs_,1);
        const QStringList names={
            QCoreApplication::translate("MeetingUI", "Network"),
            QCoreApplication::translate("MeetingUI", "Audio"),
            QCoreApplication::translate("MeetingUI", "Resources"),
            QCoreApplication::translate("MeetingUI", "Video Diagnostics"),
            QCoreApplication::translate("MeetingUI", "Session Timeline")};
        for(int page=0;page<5;++page) {
            auto *scroll=new QScrollArea(tabs_);scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
            auto *content=new QWidget(scroll);auto *vertical=new QVBoxLayout(content);auto *grid=new QGridLayout;
            vertical->addLayout(grid,1);
            if(page==4) {
                timelineStatus_=new QLabel(content);timelineStatus_->setWordWrap(true);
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
                timelineTable_=new QTableView(content);timelineTable_->setObjectName(QStringLiteral("telemetryTimeline"));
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
                chart({MetricId::Receive,MetricId::Send},0,0,2);
                chart({MetricId::Rtt,MetricId::Jitter},1,0,1);chart({MetricId::Loss,MetricId::Retransmit},1,1,1);
            } else if(page==1) {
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
            auto *details=new QTableView(content);
            details->setModel(detailsModel);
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
                    {QString::fromUtf8(metric.label),QString()},
                    {QString(),QString()},
                    {QString(),QString()},
                    {QString::fromUtf8(metric.semantics),QString()},
                });
            }
            detailsModel->setRows(std::move(initRows));
            detailTables_[page]=details;
            detailModels_[page]=detailsModel;
            auto *toggle=new QPushButton(QCoreApplication::translate("MeetingUI", "Show Metric Definitions"),content);toggle->setCheckable(true);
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
        auto *pipelineTable = new QTableView(tabs_);
        pipelineTable->setObjectName(QStringLiteral("telemetryPipelineLatency"));
        pipelineModel_ = new TelemetryTableModel(pipelineTable);
        pipelineModel_->setHeaders({
            QCoreApplication::translate("MeetingUI", "Metric"),
            QCoreApplication::translate("MeetingUI", "Value"),
            QCoreApplication::translate("MeetingUI", "Video track")});
        pipelineTable->setModel(pipelineModel_);
        pipelineTable->setItemDelegate(new TelemetryTableItemDelegate(pipelineTable));
        pipelineTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        pipelineTable->setColumnWidth(0, 260);
        pipelineTable->setColumnWidth(1, 180);
        pipelineTable->horizontalHeader()->setStretchLastSection(true);
        tabs_->addTab(pipelineTable, QCoreApplication::translate("MeetingUI", "Pipeline latency"));
        AppTheme::styleChoiceControls(*this,AppTheme::Tone::Dark);
        controller_=new TelemetryPanelController(store_,this);controller_->BindSession(key_);
        connect(persistent_,&QCheckBox::toggled,this,[this](bool checked) {
            setAttribute(Qt::WA_DeleteOnClose,!checked);
            controller_->SetKeepCollecting(checked);
        });
        connect(controller_,&TelemetryPanelController::FrameReady,this,[this](PanelFramePtr frame){Present(std::move(frame));});
        auto view=[this] {
            histogramPublished_=false;
            const int page = tabs_->currentIndex();
            range_->setVisible(page < 4);
            controller_->SetView(static_cast<TelemetryPage>(page == 5 ? 3 : page), range_->currentData().toInt());
        };
        connect(tabs_,&QTabWidget::currentChanged,this,[view](int){view();});
        connect(range_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[view](int){view();});
        connect(legacy,&QPushButton::clicked,this,[this] {
            QVariantMap projection;
            if(auto store=store_.lock()) {
                const auto records=store->CurrentRecords();
                for(auto it=records.rbegin();it!=records.rend();++it) {
                    if((*it)->anonymous_session_id==key_.anonymousId && (*it)->snapshot.session_generation==key_.generation) {
                        projection=OpenMeeting::ProjectTelemetrySnapshot((*it)->snapshot);break;
                    }
                }
            }
            projection.insert(QStringLiteral("pipelineLatency"), PipelineValue());
            auto *dialog=OpenTelemetryDetailsDialog(this,projection);
            dialog->setWindowTitle(QCoreApplication::translate("MeetingUI", "Full Telemetry Snapshot · Export & History (At Open)"));
        });
    }
    ~LiveTelemetryDialog() override {
        MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }
    void EndSession() {
        persistent_->setChecked(false);
        controller_->Stop();
        close();
    }
protected:
    void showEvent(QShowEvent *e) override {QDialog::showEvent(e);controller_->SetPresentationVisible(!isMinimized());}
    void hideEvent(QHideEvent *e) override {controller_->SetPresentationVisible(false);QDialog::hideEvent(e);}
    void changeEvent(QEvent *e) override {
        QDialog::changeEvent(e);
        if(controller_ && e->type()==QEvent::WindowStateChange)controller_->SetPresentationVisible(isVisible()&&!isMinimized());
    }
    void closeEvent(QCloseEvent *e) override {if(!persistent_->isChecked())controller_->Stop();QDialog::closeEvent(e);}
    void done(int result) override {if(!persistent_->isChecked())controller_->Stop();QDialog::done(result);}
private:
    QVariantList PipelineValue() const {
        const auto room = room_.lock();
        if (!room) return {};
        const auto json = QByteArray::fromStdString(room->PipelineLatencySnapshotJson());
        return QJsonDocument::fromJson(json).array().toVariantList();
    }

    void PresentPipeline() {
        std::vector<std::vector<TelemetryTableCell>> cells;
        for (const auto& row : PipelineLatencyTableRows(PipelineValue())) {
            cells.push_back({{row[0], {}, {}}, {row[1], {}, {}}, {row[3], {}, {}}});
        }
        if (cells.empty()) {
            cells.push_back({{QCoreApplication::translate("MeetingUI", "Waiting for video samples"), {}, {}}, {}, {}});
        }
        pipelineModel_->setRows(std::move(cells));
    }

    void Present(PanelFramePtr frame) {
        lastFrame_=frame;
        auto text=[&](MetricId id){return TelemetryReadingText(id,frame->readings[static_cast<size_t>(id)]);};
        summary_->setText(QCoreApplication::translate("MeetingUI", "Rx %1    Tx %2    RTT %3\nCPU %4    Private Memory %5 (memory updates every 5s)")
            .arg(text(MetricId::Receive),text(MetricId::Send),text(MetricId::Rtt),text(MetricId::Cpu),text(MetricId::PrivateMemory)));
        retained_->setText(frame->waiting?QCoreApplication::translate("MeetingUI", "Waiting for session samples"):
            (range_->currentData().toInt()==0
                ?QCoreApplication::translate("MeetingUI", "Retained %1 s · Revision %2").arg(frame->retainedSeconds).arg(frame->sourceRevision)
                :QCoreApplication::translate("MeetingUI", "Chart retained %1 s · Window %2 s").arg(frame->retainedSeconds).arg(range_->currentData().toInt())));
        if(tabs_->currentIndex()==4)retained_->setText(QCoreApplication::translate("MeetingUI", "Session evidence · Independent of chart window"));
        for(const auto &chart:charts_) if(chart.page==tabs_->currentIndex()) {
            auto data=std::make_shared<ChartFrame>();data->begin=frame->begin;data->end=frame->end;
            data->timeOrigin=frame->timeOrigin;
            for(auto id:chart.ids)data->series.push_back(frame->series[static_cast<size_t>(id)]);
            chart.widget->SetFrame(data);
        }
        if(tabs_->currentIndex()==3) {
            video_->setText(QCoreApplication::translate("MeetingUI", "Window submit rate: %1 · Continuous bindings: %2\nCumulative avg submit rate: %3 (not display FPS)\nState: %4 · Cumulative stalls: %5 / %6\nNative stall events dropped: %7 (unobserved intervals not interpolated)")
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
        if(tabs_->currentIndex()==4) PresentTimeline(frame->timeline);
        if(tabs_->currentIndex()==5) PresentPipeline();
        for(int page=0;page<4;++page) {
            int start=page==0?0:page==1?7:page==2?10:17;
            auto *table=detailTables_[page];auto *model=detailModels_[page];
            if(!table || !model || page!=tabs_->currentIndex() || !table->isVisible())continue;
            for(int row=0;row<model->rowCount();++row) {
                auto id=static_cast<MetricId>(start+row);const auto &r=frame->readings[start+row];
                const auto valueText=text(id);
                model->setCell(row,1,valueText);
                auto age=r.freshnessAt==TelemetryClock::time_point{}?QStringLiteral("—"):
                    QCoreApplication::translate("MeetingUI", "%1 s").arg(QString::number(std::chrono::duration<double>(frame->end-r.freshnessAt).count(),'f',1));
                auto statusText=TelemetryAvailabilityText(r.display)+QStringLiteral(" / ")+age;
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
        timelineStatus_->setText(admission+QStringLiteral("\n")+QCoreApplication::translate("MeetingUI", "Session events: %1 · Trimmed: %2 · Pipeline dropped: %3 (process totals)\nLive view shows accepted events; check export for disk completeness. Times are relative to the earliest retained event.\nNative stall drops: %4; unrecorded intervals cannot be estimated.")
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
    std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store_;
    std::weak_ptr<livekit::Room> room_;
    TelemetryTableModel *pipelineModel_ = nullptr;
    TelemetryPanelController *controller_=nullptr;
    QTabWidget *tabs_=nullptr;QComboBox *range_=nullptr;
    QCheckBox *persistent_=nullptr;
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
    std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store, std::weak_ptr<livekit::Room> room) {
    auto *dialog=new LiveTelemetryDialog(parent,std::move(key),std::move(store),std::move(room));dialog->show();return dialog;
}
void CloseLiveTelemetryDialog(QDialog *dialog) {
    if(auto *live=dynamic_cast<LiveTelemetryDialog*>(dialog)) live->EndSession();
}
} // namespace MeetingUI
