// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry_chart_widgets.h"
#include "app_theme.h"
#include <QtGui/QPainter>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QToolTip>
#include <QCoreApplication>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <map>

namespace MeetingUI {
QString TelemetryMetricLabel(MetricId id) {
    return QCoreApplication::translate("MeetingUI",TelemetryMetric(id).label);
}
QString TelemetryAvailabilityText(livekit::telemetry::Availability state) {
    using A=livekit::telemetry::Availability;
    switch(state) {
    case A::Valid:return QCoreApplication::translate("MeetingUI", "Valid");
    case A::WarmingUp:return QCoreApplication::translate("MeetingUI", "Warming up");
    case A::NotExpected:return QCoreApplication::translate("MeetingUI", "N/A");
    case A::Unsupported:return QCoreApplication::translate("MeetingUI", "Unsupported");
    case A::Timeout:return QCoreApplication::translate("MeetingUI", "Timeout");
    case A::Stale:return QCoreApplication::translate("MeetingUI", "Stale");
    case A::Invalid:return QCoreApplication::translate("MeetingUI", "Missing valid value");
    default:return QCoreApplication::translate("MeetingUI", "Waiting for data");
    }
}
QString TelemetryReadingText(MetricId id,const MetricReading &r) {
    auto v=r.PlotValue(id);
    if(!v) return QStringLiteral("— · ")+TelemetryAvailabilityText(r.display);
    if(id==MetricId::StallActive) return *v!=0?QCoreApplication::translate("MeetingUI", "Stalled"):QCoreApplication::translate("MeetingUI", "Not stalled");
    QString value;
    if(TelemetryMetric(id).scale==1 && std::holds_alternative<std::uint64_t>(r.value))
        value=QString::number(std::get<std::uint64_t>(r.value));
    else if(TelemetryMetric(id).scale==1 && std::holds_alternative<std::int64_t>(r.value))
        value=QString::number(std::get<std::int64_t>(r.value));
    else value=QString::number(*v,'f',2);
    return (id==MetricId::RenderBindings
        ? QCoreApplication::translate("MeetingUI", "%1 video streams").arg(value)
        : value+QStringLiteral(" ")+QString::fromUtf8(TelemetryMetric(id).unit))
        +(r.partial?QCoreApplication::translate("MeetingUI", " · Partial"):QString());
}
TelemetryTimeSeriesWidget::TelemetryTimeSeriesWidget(QWidget *parent):QWidget(parent) {
    AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);
    setMinimumHeight(160); setMouseTracking(true); setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Telemetry time series chart; click legend to toggle series"));
    Rebuild();
}
QString TelemetryTimeSeriesWidget::YAxisLabel(double value) const {
    const auto unit=frame_ && !frame_->series.empty()
        ? QString::fromUtf8(TelemetryMetric(frame_->series.front().id).unit) : QString();
    return QString::number(value,'g',3)+(unit.isEmpty()?QString():QStringLiteral(" ")+unit);
}
QRectF TelemetryTimeSeriesWidget::PlotRect() const {
    return plotRect_;
}
double TelemetryTimeSeriesWidget::X(TelemetryClock::time_point time) const {
    const auto span=std::chrono::duration<double>(frame_->end-frame_->begin).count();
    return PlotRect().left()+PlotRect().width()*std::chrono::duration<double>(time-frame_->begin).count()/std::max(0.001,span);
}
void TelemetryTimeSeriesWidget::SetFrame(ChartFramePtr frame) { frame_=std::move(frame);Rebuild();update(); }
void TelemetryTimeSeriesWidget::SetSeriesVisible(MetricId id,bool visible) {
    if(visible) hidden_.erase(id);else hidden_.insert(id);Rebuild();update();
}
void TelemetryTimeSeriesWidget::resizeEvent(QResizeEvent*) { Rebuild(); }
void TelemetryTimeSeriesWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange) {
        Rebuild();update();
    }
}
void TelemetryTimeSeriesWidget::Rebuild() {
    paths_.clear();fills_.clear();legends_.clear();maximum_=1;
    bool percentBounded=frame_ && !frame_->series.empty();
    double dataMax=0;
    if(frame_) for(const auto &series:frame_->series) {
        const auto id=series.id;
        percentBounded&=(id==MetricId::Loss || id==MetricId::Retransmit || id==MetricId::Concealment || id==MetricId::Cpu);
        if(hidden_.count(id))continue;
        for(const auto &point:series.points) if(point.value) dataMax=std::max(dataMax,*point.value);
    }
    maximum_=std::max(1.0,dataMax*1.1);
    if(percentBounded && dataMax<=100.0) maximum_=std::min(100.0,maximum_);
    // Axis layout is shared by every sample in this frame, including hit testing.
    maximumLabel_=YAxisLabel(maximum_);zeroLabel_=YAxisLabel(0);
    const auto margin=std::max(54,std::max(fontMetrics().horizontalAdvance(maximumLabel_),
        fontMetrics().horizontalAdvance(zeroLabel_))+12);
    plotRect_=QRectF(margin,36,std::max(1,width()-margin-18),std::max(1,height()-68));
    if(!frame_)return;
    int left=8;
    for(const auto &series:frame_->series) {
        const auto label=TelemetryMetricLabel(series.id);
        const int w=fontMetrics().horizontalAdvance(label)+24;
        legends_.push_back(QRect(left,4,w,25));left+=w+6;
        QPainterPath path, area;
        QPointF last;
        bool active = false;
        const auto finish = [&] {
            if (!active) return;
            area.lineTo(last.x(),PlotRect().bottom());
            area.closeSubpath();
            path.addEllipse(last,1.8,1.8);
            active = false;
        };
        if (!hidden_.count(series.id)) for (const auto &point : series.points) {
            if (!point.value || point.breakBefore) finish();
            if (!point.value) continue;
            last = QPointF(X(point.time),PlotRect().bottom()-*point.value/maximum_*PlotRect().height());
            if (!active) {
                area.moveTo(last.x(),PlotRect().bottom());
                path.moveTo(last);
            } else path.lineTo(last);
            area.lineTo(last);
            active = true;
        }
        finish();
        fills_.push_back(std::move(area));
        paths_.push_back(std::move(path));
    }
}
void TelemetryTimeSeriesWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),palette().base());
    p.setPen(palette().mid().color());
    p.setBrush(palette().alternateBase());
    p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),10,10);
    p.setBrush(Qt::NoBrush);
    const auto bounds = PlotRect();
    for (int i=0;i<=4;++i) {
        const auto y = bounds.top()+bounds.height()*i/4;
        p.drawLine(QPointF(bounds.left(),y),QPointF(bounds.right(),y));
    }
    p.setPen(palette().text().color());
    const auto plot=PlotRect();
    p.drawText(QRectF(0,plot.top()-11,plot.left()-6,22),Qt::AlignRight|Qt::AlignVCenter,maximumLabel_);
    p.drawText(QRectF(0,plot.bottom()-11,plot.left()-6,22),Qt::AlignRight|Qt::AlignVCenter,zeroLabel_);
    if(!frame_)return;
    const auto elapsed = [&](TelemetryClock::time_point time) {
        return QCoreApplication::translate("MeetingUI", "%1 s").arg(std::max(0.0,
            std::chrono::duration<double>(time-frame_->timeOrigin).count()),0,'f',1);
    };
    const QRectF axis(plot.left(),plot.bottom()+4,plot.width(),24);
    p.drawText(axis,Qt::AlignLeft|Qt::AlignVCenter,elapsed(frame_->begin));
    p.drawText(axis,Qt::AlignCenter,QCoreApplication::translate("MeetingUI", "Elapsed capture time"));
    p.drawText(axis,Qt::AlignRight|Qt::AlignVCenter,elapsed(frame_->end));
    bool hasPoint=false;
    for(size_t i=0;i<frame_->series.size();++i) {
        const auto id=frame_->series[i].id;
        QColor color=property(i%2?"chartSecondaryColor":"chartPrimaryColor").value<QColor>();
        p.setPen(QPen(hidden_.count(id)?palette().mid().color():color,2));
        p.drawText(legends_[i],Qt::AlignCenter,TelemetryMetricLabel(id));
        if(!hidden_.count(id)) {
            QLinearGradient fade(0,plot.top(),0,plot.bottom());
            auto tint=color;
            tint.setAlpha(52);fade.setColorAt(0,tint);
            tint.setAlpha(3);fade.setColorAt(1,tint);
            p.fillPath(fills_[i],fade);
            p.drawPath(paths_[i]);
            hasPoint|=!paths_[i].isEmpty();
        }
    }
    if(!hasPoint) {p.setPen(palette().text().color());p.drawText(PlotRect(),Qt::AlignCenter,QCoreApplication::translate("MeetingUI", "No valid samples in this range"));}
}
void TelemetryTimeSeriesWidget::mousePressEvent(QMouseEvent *event) {
    if(!frame_)return;
    for(size_t i=0;i<legends_.size();++i) if(legends_[i].contains(event->pos()))
        SetSeriesVisible(frame_->series[i].id,hidden_.count(frame_->series[i].id)!=0);
}
void TelemetryTimeSeriesWidget::mouseMoveEvent(QMouseEvent *event) {
    if(!frame_ || !PlotRect().contains(event->pos())) {QToolTip::hideText();return;}
    QStringList lines;
    for(const auto &series:frame_->series) {
        if(hidden_.count(series.id))continue;
        const SeriesPoint *nearest=nullptr;double distance=1e9;
        for(const auto &point:series.points) {double d=std::abs(X(point.time)-event->pos().x());if(d<distance) {nearest=&point;distance=d;}}
        if(!nearest)continue;
        const double elapsed=std::max(0.0,std::chrono::duration<double>(nearest->time-frame_->timeOrigin).count());
        lines << QCoreApplication::translate("MeetingUI", "%1 · +%2 s: %3 %4").arg(TelemetryMetricLabel(series.id))
            .arg(elapsed,0,'f',1).arg(nearest->value?QString::number(*nearest->value,'f',2):QCoreApplication::translate("MeetingUI", "Missing"))
            .arg(QString::fromUtf8(TelemetryMetric(series.id).unit));
    }
    if(!lines.isEmpty())QToolTip::showText(event->globalPos(),lines.join('\n'),this);
}
void TelemetryTimeSeriesWidget::leaveEvent(QEvent*) {QToolTip::hideText();}
namespace {
void PaintPanel(QPainter &p, const QWidget &widget) {
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(widget.rect(),widget.palette().base());
    p.setPen(widget.palette().mid().color());
    p.setBrush(widget.palette().alternateBase());
    p.drawRoundedRect(QRectF(widget.rect()).adjusted(1,1,-1,-1),10,10);
    p.setBrush(Qt::NoBrush);
}
}
TelemetryStageBarsWidget::TelemetryStageBarsWidget(QWidget *parent):QWidget(parent) {
    AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);
    setMinimumHeight(190);
}
void TelemetryStageBarsWidget::SetFrame(StageBarsFramePtr frame) {frame_=std::move(frame);update();}
void TelemetryStageBarsWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);PaintPanel(p,*this);if(!frame_)return;
    double maximum=1;
    for(size_t i=0;i<4;++i) {auto v=frame_->readings[i].PlotValue(static_cast<MetricId>(size_t(MetricId::Convert)+i));if(v)maximum=std::max(maximum,*v);}
    for(size_t i=0;i<4;++i) {
        auto id=static_cast<MetricId>(size_t(MetricId::Convert)+i);const auto &r=frame_->readings[i];
        const int y=12+int(i)*43;p.setPen(palette().text().color());
        p.drawText(10,y+13,TelemetryMetricLabel(id)+QCoreApplication::translate("MeetingUI", ": ")+TelemetryReadingText(id,r));
        if(auto v=r.PlotValue(id))p.fillRect(QRectF(10,y+20,(width()-20)*(*v/maximum),8),property("chartPrimaryColor").value<QColor>());
    }
}
namespace {
const QStringList coarseBuckets={QStringLiteral("≤16"),QStringLiteral("16–25"),QStringLiteral("25–34"),
    QStringLiteral("34–50"),QStringLiteral("50–100"),QStringLiteral("100–250"),QStringLiteral("250–500"),
    QStringLiteral("500–1000"),QStringLiteral(">1000")};
QString BucketLabel(size_t i,bool fine) {
    return fine?(i==1000?QStringLiteral(">999"):QStringLiteral("≤%1").arg(i)):coarseBuckets[int(i)];
}
QString Quantile(const std::vector<std::uint64_t>& counts,double q,bool fine) {
    const auto total=std::accumulate(counts.begin(),counts.end(),std::uint64_t{});
    if(!total)return QStringLiteral("—");
    const auto rank=static_cast<std::uint64_t>(std::ceil(total*q));std::uint64_t seen=0;
    for(size_t i=0;i<counts.size();++i)if((seen+=counts[i])>=rank)return BucketLabel(i,fine)+QCoreApplication::translate("MeetingUI", " ms bucket");
    return QStringLiteral("—");
}
QString BoundaryText(const std::string& boundary) {
    if(boundary=="open")return QCoreApplication::translate("MeetingUI", "Ongoing");
    if(boundary=="recovered")return QCoreApplication::translate("MeetingUI", "Submit recovered");
    if(boundary=="hidden")return QCoreApplication::translate("MeetingUI", "Hidden (truncated)");
    if(boundary=="rebound")return QCoreApplication::translate("MeetingUI", "Rebound (truncated)");
    if(boundary=="stopped")return QCoreApplication::translate("MeetingUI", "Left meeting (truncated)");
    return QCoreApplication::translate("MeetingUI", "Inactive (truncated at observation)");
}
}
TelemetryHistogramWidget::TelemetryHistogramWidget(QWidget *parent):QWidget(parent) {
    AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);setMinimumHeight(250);setMouseTracking(true);
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Frame interval histogram; quantiles are estimated from bucket ranges"));
}
void TelemetryHistogramWidget::SetFrame(HistogramFrame frame) {frame_=std::move(frame);update();}
void TelemetryHistogramWidget::SetMode(bool fine,bool percentage) {fine_=fine;percentage_=percentage;update();}
void TelemetryHistogramWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);PaintPanel(p,*this);p.setPen(palette().text().color());
    if(frame_.availability!=livekit::telemetry::Availability::Valid) {
        p.drawText(rect().adjusted(12,12,-12,-12),Qt::AlignCenter,QCoreApplication::translate("MeetingUI", "Frame interval: ")+TelemetryAvailabilityText(frame_.availability));return;
    }
    if(fine_ && frame_.fine.empty()) {p.drawText(rect(),Qt::AlignCenter,QCoreApplication::translate("MeetingUI", "Fine buckets not enabled or no usable intervals yet; please select coarse buckets"));return;}
    const std::vector<std::uint64_t> counts=fine_?frame_.fine:std::vector<std::uint64_t>(frame_.counts.begin(),frame_.counts.end());
    const auto total=std::accumulate(counts.begin(),counts.end(),std::uint64_t{});
    const auto begin=fine_?frame_.fineBegin:frame_.begin,end=fine_?frame_.fineEnd:frame_.end;
    p.drawText(12,20,QCoreApplication::translate("MeetingUI", "%1 intervals · Span %2 s · Bindings %3 (Fine %4)%5")
        .arg(qulonglong(total)).arg(std::max(0.0,std::chrono::duration<double>(end-begin).count()),0,'f',1).arg(frame_.bindings).arg(frame_.fineBindings)
        .arg(frame_.partial?QCoreApplication::translate("MeetingUI", " · Partial"):QString()));
    p.drawText(12,41,QStringLiteral("P50 %1    P95 %2    P99 %3").arg(Quantile(counts,.5,fine_),Quantile(counts,.95,fine_),Quantile(counts,.99,fine_)));
    p.drawText(12,62,fine_?QCoreApplication::translate("MeetingUI", "Fine buckets merged every 5 s; only complete aggregation boundaries counted, coverage may be shorter than selected window"):
        QCoreApplication::translate("MeetingUI", "Current stable binding range only; counted at sample window end, left boundary may include cross-boundary intervals"));
    const double maximum=std::max(1.0,double(*std::max_element(counts.begin(),counts.end())));
    const auto maxLabel=percentage_?QStringLiteral("%1 %").arg(total?maximum*100/total:0,0,'f',1):QCoreApplication::translate("MeetingUI", "%1").arg(qulonglong(maximum));
    const int left=std::max(65,fontMetrics().horizontalAdvance(maxLabel)+12);
    plot_=QRectF(left,85,std::max(1,width()-left-14),std::max(1,height()-120));
    p.drawText(4,94,maxLabel);p.drawText(4,int(plot_.bottom()),percentage_?QStringLiteral("0 %"):QCoreApplication::translate("MeetingUI", "0"));
    p.setPen(palette().mid().color());p.drawLine(plot_.bottomLeft(),plot_.bottomRight());
    const double cell=plot_.width()/counts.size();
    auto color=property("chartPrimaryColor").value<QColor>();if(!color.isValid())color=palette().highlight().color();
    for(size_t i=0;i<counts.size();++i) {
        const double h=plot_.height()*counts[i]/maximum;
        p.fillRect(QRectF(plot_.left()+i*cell,plot_.bottom()-h,std::max(.3,cell*.85),h),color);
        if(!fine_ || i%250==0) {
            p.setPen(palette().text().color());
            const double labelWidth=std::min(plot_.width(),fine_?70:cell);
            const double x=std::clamp(plot_.left()+i*cell-(fine_?25:0),plot_.left(),plot_.right()-labelWidth);
            p.drawText(QRectF(x,plot_.bottom()+5,labelWidth,20),Qt::AlignCenter,BucketLabel(i,fine_));
        }
    }
    p.drawText(QRectF(0,height()-18,width(),18),Qt::AlignRight,QCoreApplication::translate("MeetingUI", "Frame interval ms  "));
}
void TelemetryHistogramWidget::mouseMoveEvent(QMouseEvent *e) {
    if(!plot_.contains(e->pos()))return;
    const auto count=fine_?frame_.fine.size():frame_.counts.size();if(!count)return;
    const auto i=std::min(count-1,size_t((e->pos().x()-plot_.left())/plot_.width()*count));
    const auto value=fine_?frame_.fine[i]:frame_.counts[i];
    QToolTip::showText(e->globalPos(),BucketLabel(i,fine_)+QCoreApplication::translate("MeetingUI", " ms: %1 intervals").arg(value),this);
}
namespace {
QString FormatDurationCompact(std::uint64_t durationUs) {
    const double ms = double(durationUs) / 1000.0;
    if (ms >= 1000.0) return QStringLiteral("%1 s").arg(ms / 1000.0, 0, 'f', 2);
    if (ms >= 100.0) return QStringLiteral("%1 ms").arg(qulonglong(std::llround(ms)));
    return QStringLiteral("%1 ms").arg(ms, 0, 'f', 1);
}
QString MeasurementPointLabel(const std::string &point) {
    if (point == "first_decoded") return QCoreApplication::translate("MeetingUI", "First frame decoded");
    if (point == "first_pcm") return QCoreApplication::translate("MeetingUI", "First PCM");
    if (point == "first_render_submit") return QCoreApplication::translate("MeetingUI", "First render submit");
    return QString::fromStdString(point);
}
} // namespace

TelemetryStallWidget::TelemetryStallWidget(QWidget *parent):QWidget(parent) {
    AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);setMinimumHeight(140);setMouseTracking(true);
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Per-binding stall intervals and global concurrency heatmap; hidden, rebound, and left-meeting are truncations, not recoveries"));
}
void TelemetryStallWidget::SetFrame(TimelineFramePtr frame,TelemetryClock::time_point begin,
    TelemetryClock::time_point end,TelemetryClock::time_point origin) {
    frame_=std::move(frame);begin_=begin;end_=end;origin_=origin;
    RebuildData();
    update();
}
void TelemetryStallWidget::resizeEvent(QResizeEvent*) {
    RebuildGeometry();
    update();
}
void TelemetryStallWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange) {
        RebuildGeometry();
        update();
    }
}
void TelemetryStallWidget::RebuildData() {
    rows_.clear();
    heatSlots_.clear();
    peakConcurrent_=0;
    peakTimeUs_=0;
    totalIntervals_=0;
    hoveredHit_=-1;
    if(!frame_) { RebuildGeometry(); return; }
    const auto micros=[](auto t){return std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count();};
    const auto rawBegin=std::max<std::int64_t>(0, micros(begin_));
    const auto rawEnd=std::max<std::int64_t>(rawBegin+1, micros(end_));
    const auto winBegin=std::uint64_t(rawBegin);
    const auto winEnd=std::uint64_t(rawEnd);
    std::map<std::string, size_t> rowIndex;
    for(const auto &event : frame_->events) {
        if(event.event_name!="render.stall.interval" || !event.begin_us || event.begin_us>winEnd) continue;
        const auto finish=event.end_us ? event.end_us : winEnd;
        if(finish<winBegin) continue;
        const auto clippedBegin=std::max(event.begin_us, winBegin);
        const auto clippedEnd=std::min(finish, winEnd);
        const auto clippedDur=clippedEnd>=clippedBegin ? clippedEnd-clippedBegin : 0;
        const auto binding=event.endpoint_id+":"+std::to_string(event.room_generation)+":"+std::to_string(event.binding_epoch);
        auto [it, inserted]=rowIndex.emplace(binding, rows_.size());
        if(inserted) {
            BindingRow row;
            row.key=binding;
            row.shortLabel=QString::fromStdString(event.endpoint_id.substr(0,5))+QStringLiteral(" / %1").arg(event.binding_epoch);
            rows_.push_back(std::move(row));
        }
        auto &row=rows_[it->second];
        IntervalEntry entry;
        entry.beginUs=event.begin_us;
        entry.endUs=finish;
        entry.clippedDurationUs=clippedDur;
        entry.thresholdUs=event.threshold_us;
        entry.roomGeneration=event.room_generation;
        entry.bindingEpoch=event.binding_epoch;
        entry.hasEnd=event.end_us!=0;
        entry.endpointId=event.endpoint_id;
        entry.boundary=event.boundary;
        if(event.boundary=="open") row.hasOpen=true;
        row.maxDurationUs=std::max(row.maxDurationUs, clippedDur);
        row.latestEndUs=std::max(row.latestEndUs, clippedEnd);
        ++row.intervalCount;
        ++totalIntervals_;
        row.intervals.push_back(std::move(entry));
    }
    // Each merged half-open interval contributes one binding at most.
    std::vector<std::pair<std::uint64_t, int>> changes;
    changes.reserve(totalIntervals_ * 2);
    for(auto &row : rows_) {
        std::sort(row.intervals.begin(), row.intervals.end(), [](const IntervalEntry &a, const IntervalEntry &b) {
            return a.beginUs<b.beginUs;
        });
        // Merge intervals only within a single binding to compute in-window duration; never sum across bindings.
        std::uint64_t merged=0, curBegin=0, curEnd=0;
        bool hasCur=false;
        const auto finishInterval = [&] {
            merged += curEnd - curBegin;
            changes.emplace_back(curBegin, 1);
            changes.emplace_back(curEnd, -1);
        };
        for(const auto &iv : row.intervals) {
            const auto cb=std::max(iv.beginUs, winBegin);
            const auto ce=std::min(iv.endUs, winEnd);
            if(ce<=cb) continue;
            if(!hasCur) { curBegin=cb; curEnd=ce; hasCur=true; }
            else if(cb<=curEnd) { curEnd=std::max(curEnd, ce); }
            else { finishInterval(); curBegin=cb; curEnd=ce; }
        }
        if(hasCur) finishInterval();
        row.totalDurationUs=merged;
    }
    std::sort(rows_.begin(), rows_.end(), [](const BindingRow &a, const BindingRow &b) {
        if(a.hasOpen!=b.hasOpen) return a.hasOpen>b.hasOpen;
        if(a.totalDurationUs!=b.totalDurationUs) return a.totalDurationUs>b.totalDurationUs;
        if(a.intervalCount!=b.intervalCount) return a.intervalCount>b.intervalCount;
        if(a.latestEndUs!=b.latestEndUs) return a.latestEndUs>b.latestEndUs;
        return a.key<b.key;
    });
    if(rows_.size()<=kDefaultTopK) expanded_=false;

    constexpr size_t kSlotCount=160;
    const double span=double(winEnd-winBegin);
    heatSlots_.resize(kSlotCount);
    for(size_t s=0; s<kSlotCount; ++s) {
        heatSlots_[s].beginUs=winBegin+std::uint64_t(span*double(s)/double(kSlotCount));
        heatSlots_[s].endUs=winBegin+std::uint64_t(span*double(s+1)/double(kSlotCount));
    }
    // Buckets retain interval classifications. Their intensity is the actual
    // simultaneous peak, not the number of bindings seen anywhere in a bucket.
    for(const auto &row : rows_) {
        for(const auto &iv : row.intervals) {
            auto slot = std::upper_bound(heatSlots_.begin(), heatSlots_.end(), iv.beginUs,
                [](std::uint64_t begin, const HeatSlot &s) { return begin < s.endUs; });
            for(; slot != heatSlots_.end() && slot->beginUs < iv.endUs; ++slot) {
                if(slot->beginUs == slot->endUs || iv.beginUs >= iv.endUs) continue;
                if(iv.boundary=="open") ++slot->openCount;
                else if(iv.boundary=="recovered") ++slot->recoveredCount;
                else ++slot->truncatedCount;
            }
        }
    }
    std::sort(changes.begin(), changes.end()); // Ends before starts at the same microsecond.
    auto change = changes.begin();
    std::size_t active = 0;
    for(auto &slot : heatSlots_) {
        if(slot.beginUs == slot.endUs) continue;
        while(change != changes.end() && change->first <= slot.beginUs) {
            if(change->second == 1) ++active; else --active;
            ++change;
        }
        slot.concurrentBindings = active;
        auto peakAt = slot.beginUs;
        while(change != changes.end() && change->first < slot.endUs) {
            if(change->second == 1) ++active; else --active;
            if(active > slot.concurrentBindings) {
                slot.concurrentBindings = active;
                peakAt = change->first;
            }
            ++change;
        }
        if(slot.concurrentBindings > peakConcurrent_) {
            peakConcurrent_ = slot.concurrentBindings;
            peakTimeUs_ = peakAt;
        }
    }
    RebuildGeometry();
}
void TelemetryStallWidget::RebuildGeometry() {
    hits_.clear();
    toggleRect_=QRectF();
    const int labelCol=188;
    const double plotLeft=double(labelCol);
    const double plotWidth=std::max(40.0, double(width()-labelCol-18));
    heatRect_=QRectF(plotLeft, 36.0, plotWidth, 24.0);

    const auto micros=[](auto t){return std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count();};
    const auto rawBegin=std::max<std::int64_t>(0, micros(begin_));
    const auto rawEnd=std::max<std::int64_t>(rawBegin+1, micros(end_));
    const auto originUs=micros(origin_);
    const double span=double(rawEnd-rawBegin);
    const auto x=[&](std::uint64_t time) {
        return plotLeft+plotWidth*std::clamp((double(time)-double(rawBegin))/span, 0.0, 1.0);
    };

    if(!heatSlots_.empty() && peakConcurrent_>0) {
        const double slotW=plotWidth/double(heatSlots_.size());
        for(size_t s=0; s<heatSlots_.size(); ++s) {
            const auto &slot=heatSlots_[s];
            if(slot.concurrentBindings==0) continue;
            const QRectF visual(plotLeft+double(s)*slotW, heatRect_.top()+2.0, std::max(2.0, slotW), heatRect_.height()-4.0);
            const QRectF hit=visual.adjusted(-4.0, -3.0, 4.0, 3.0);
            const double ratioPct=rows_.empty()?0.0:100.0*double(slot.concurrentBindings)/double(rows_.size());
            const QString tip=QCoreApplication::translate("MeetingUI", "Global Concurrent Stall Heatmap\nWindow: %1 s -> %2 s\nConcurrent stalled bindings: %3 (%5% of %4 stalled bindings in window)\nIntervals: Ongoing %6 · Submit recovered %7 · Truncated %8")
                .arg(QString::number(std::max(0.0, (double(slot.beginUs)-double(originUs))/1e6), 'f', 2),
                     QString::number(std::max(0.0, (double(slot.endUs)-double(originUs))/1e6), 'f', 2))
                .arg(slot.concurrentBindings).arg(rows_.size()).arg(ratioPct, 0, 'f', 0)
                .arg(slot.openCount).arg(slot.recoveredCount).arg(slot.truncatedCount);
            hits_.push_back({visual, hit, tip, true});
        }
    }

    const size_t visibleCount=expanded_ ? rows_.size() : std::min(rows_.size(), kDefaultTopK);
    constexpr int kRowsTop=74;
    constexpr int kRowStep=28;
    for(size_t r=0; r<visibleCount; ++r) {
        const auto &row=rows_[r];
        const double y=double(kRowsTop+int(r)*kRowStep);
        for(const auto &iv : row.intervals) {
            const double x0=x(iv.beginUs);
            const double x1=x(iv.endUs);
            const QRectF bar(x0, y+5.0, std::max(3.0, x1-x0), 16.0);
            // Expand hit area for very narrow stall bars so hover tooltips are easy to read.
            const QRectF hit=bar.adjusted(-7.0, -5.0, 7.0, 5.0);
            const auto durUs=iv.endUs>=iv.beginUs ? iv.endUs-iv.beginUs : 0;
            const auto text=QCoreApplication::translate("MeetingUI", "%1\n%2 s -> %3 (duration %4)\nRoom gen %5 · Binding %6 · Threshold %7 ms")
                .arg(QString::fromStdString(iv.endpointId),
                     QString::number((double(iv.beginUs)-double(originUs))/1e6,'f',3),
                     iv.hasEnd ? QString::number((double(iv.endUs)-double(originUs))/1e6,'f',3)+QCoreApplication::translate("MeetingUI", " s · ")+BoundaryText(iv.boundary)
                               : BoundaryText(iv.boundary),
                     FormatDurationCompact(durUs))
                .arg(iv.roomGeneration).arg(iv.bindingEpoch).arg(iv.thresholdUs/1000);
            hits_.push_back({bar, hit, text, false});
        }
    }

    int bottomY=kRowsTop+int(visibleCount)*kRowStep;
    if(rows_.empty()) bottomY=kRowsTop+30;
    if(rows_.size()>kDefaultTopK) {
        toggleRect_=QRectF(12.0, double(bottomY+4), std::max(140.0, double(width()-24)), 26.0);
        bottomY+=34;
    }
    const int desired=std::max(140, bottomY+30);
    if(minimumHeight()!=desired) setMinimumHeight(desired);
}
int TelemetryStallWidget::FindHitIndex(const QPoint &pos) const {
    int best=-1;
    double bestDist=1e18;
    bool bestDirect=false;
    for(size_t i=0; i<hits_.size(); ++i) {
        if(!hits_[i].hitRect.contains(pos)) continue;
        const bool direct=hits_[i].visualRect.contains(pos);
        const double dist=std::abs(double(pos.x())-hits_[i].visualRect.center().x())
            + std::abs(double(pos.y())-hits_[i].visualRect.center().y())*0.25;
        if(best<0 || (direct && !bestDirect) || (direct==bestDirect && dist<bestDist)) {
            best=int(i);
            bestDist=dist;
            bestDirect=direct;
        }
    }
    return best;
}
void TelemetryStallWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    PaintPanel(p,*this);
    p.setPen(palette().text().color());
    p.drawText(12,22,QCoreApplication::translate("MeetingUI", "Stall Intervals · Per-binding, overlapping durations are not additive"));
    if(!frame_) {p.drawText(12,56,QCoreApplication::translate("MeetingUI", "Waiting for session events"));return;}

    const auto micros=[](auto t){return std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count();};
    const auto originUs=micros(origin_);
    const QColor primaryColor=property("chartPrimaryColor").value<QColor>().isValid()
        ? property("chartPrimaryColor").value<QColor>() : AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor warnColor=AppTheme::color(AppTheme::ColorRole::Warning);
    const QColor dangerColor=AppTheme::color(AppTheme::ColorRole::Danger);
    const QColor borderColor=palette().mid().color();
    QColor mutedText=palette().text().color();
    mutedText.setAlpha(165);

    if(peakConcurrent_>0) {
        const QString summary=QCoreApplication::translate("MeetingUI", "Peak concurrency %1 (@ %2 s) · %3 bindings / %4 stalls")
            .arg(peakConcurrent_)
            .arg(std::max(0.0, (double(peakTimeUs_)-double(originUs))/1e6), 0, 'f', 1)
            .arg(rows_.size()).arg(totalIntervals_);
        const double summaryW=std::max(40.0, double(width()-278));
        p.setPen(mutedText);
        p.drawText(QRectF(260, 6, summaryW, 22), Qt::AlignRight|Qt::AlignVCenter,
            p.fontMetrics().elidedText(summary, Qt::ElideRight, int(summaryW)));
    }

    // Top global concurrent stall heatmap strip
    p.setPen(palette().text().color());
    p.drawText(QRectF(12, heatRect_.top(), 82, heatRect_.height()), Qt::AlignLeft|Qt::AlignVCenter, QCoreApplication::translate("MeetingUI", "Concurrency"));
    p.setPen(mutedText);
    p.drawText(QRectF(72, heatRect_.top(), heatRect_.left()-80, heatRect_.height()), Qt::AlignRight|Qt::AlignVCenter,
        peakConcurrent_>0 ? QCoreApplication::translate("MeetingUI", "Peak %1").arg(peakConcurrent_) : QCoreApplication::translate("MeetingUI", "0"));

    QColor trackBg=borderColor;
    trackBg.setAlpha(32);
    p.setPen(QPen(borderColor, 1.0));
    p.setBrush(trackBg);
    p.drawRoundedRect(heatRect_, 4.0, 4.0);
    p.setBrush(Qt::NoBrush);

    if(!heatSlots_.empty() && peakConcurrent_>0) {
        const double slotW=heatRect_.width()/double(heatSlots_.size());
        for(size_t s=0; s<heatSlots_.size(); ++s) {
            const auto &slot=heatSlots_[s];
            if(slot.concurrentBindings==0) continue;
            const double ratio=double(slot.concurrentBindings)/double(peakConcurrent_);
            QColor slotColor=primaryColor;
            if(slot.openCount>0 || (slot.concurrentBindings>=2 && ratio>=0.55)) {
                slotColor=dangerColor;
                slotColor.setAlpha(int(175+70*ratio));
            } else if(slot.concurrentBindings>=2) {
                slotColor=warnColor;
                slotColor.setAlpha(int(155+75*ratio));
            } else {
                slotColor.setAlpha(155);
            }
            const double barH=std::max(6.0, (heatRect_.height()-4.0)*(0.38+0.62*ratio));
            const QRectF cell(heatRect_.left()+double(s)*slotW, heatRect_.bottom()-2.0-barH, std::max(2.0, slotW), barH);
            p.fillRect(cell, slotColor);
        }
    }

    // Divider between the heatmap strip and per-binding rows
    QColor divider=borderColor;
    divider.setAlpha(120);
    p.setPen(QPen(divider, 1.0));
    p.drawLine(QPointF(12.0, 67.0), QPointF(width()-18.0, 67.0));

    // Top-K sorted per-binding rows
    const auto rawBegin=std::max<std::int64_t>(0, micros(begin_));
    const auto rawEnd=std::max<std::int64_t>(rawBegin+1, micros(end_));
    const double span=double(rawEnd-rawBegin);
    const auto x=[&](std::uint64_t time) {
        return heatRect_.left()+heatRect_.width()*std::clamp((double(time)-double(rawBegin))/span, 0.0, 1.0);
    };

    const size_t visibleCount=expanded_ ? rows_.size() : std::min(rows_.size(), kDefaultTopK);
    constexpr int kRowsTop=74;
    constexpr int kRowStep=28;
    for(size_t r=0; r<visibleCount; ++r) {
        const auto &row=rows_[r];
        const double y=double(kRowsTop+int(r)*kRowStep);
        if(r%2==1) {
            QColor stripe=borderColor;
            stripe.setAlpha(16);
            p.fillRect(QRectF(10.0, y+1.0, double(width()-24), double(kRowStep-2)), stripe);
        }
        double labelX=12.0;
        if(row.hasOpen) {
            p.setPen(Qt::NoPen);
            p.setBrush(dangerColor);
            p.drawEllipse(QPointF(labelX+4.0, y+13.0), 3.5, 3.5);
            p.setBrush(Qt::NoBrush);
            labelX+=11.0;
        }
        p.setPen(palette().text().color());
        p.setFont(font());
        const double idWidth=std::max(24.0, 96.0-labelX);
        p.drawText(QRectF(labelX, y, idWidth, double(kRowStep)), Qt::AlignLeft|Qt::AlignVCenter,
            p.fontMetrics().elidedText(row.shortLabel, Qt::ElideRight, int(idWidth)));
        p.setPen(row.hasOpen ? dangerColor : mutedText);
        const QString statText=QCoreApplication::translate("MeetingUI", "%1x · %2").arg(row.intervalCount).arg(FormatDurationCompact(row.totalDurationUs));
        const double statWidth=std::max(24.0, heatRect_.left()-106.0);
        p.drawText(QRectF(98.0, y, statWidth, double(kRowStep)), Qt::AlignRight|Qt::AlignVCenter,
            p.fontMetrics().elidedText(statText, Qt::ElideRight, int(statWidth)));

        for(const auto &iv : row.intervals) {
            const double x0=x(iv.beginUs);
            const double x1=x(iv.endUs);
            const QRectF bar(x0, y+5.0, std::max(3.0, x1-x0), 16.0);
            QColor color=primaryColor;
            if(iv.boundary=="open") color=dangerColor;
            else if(iv.boundary!="recovered") color=palette().mid().color();
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(bar, 1.5, 1.5);
            if(iv.boundary=="open") {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(palette().text().color(), 1.2));
                p.drawRoundedRect(bar, 1.5, 1.5);
            }
        }
    }

    // Hover highlight outline
    if(hoveredHit_>=0 && size_t(hoveredHit_)<hits_.size()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(palette().text().color(), 1.5));
        p.drawRoundedRect(hits_[size_t(hoveredHit_)].visualRect.adjusted(-1.0, -1.0, 1.0, 1.0), 2.5, 2.5);
    }

    // Top-K collapse / expand interactive bar
    if(!toggleRect_.isEmpty()) {
        QColor btnBg=borderColor;
        btnBg.setAlpha(toggleHovered_ ? 55 : 28);
        p.setPen(QPen(borderColor, 1.0));
        p.setBrush(btnBg);
        p.drawRoundedRect(toggleRect_, 6.0, 6.0);
        p.setBrush(Qt::NoBrush);
        p.setPen(palette().text().color());
        const size_t hiddenCount=rows_.size()-std::min(rows_.size(), kDefaultTopK);
        const QString toggleText=expanded_
            ? QCoreApplication::translate("MeetingUI", "▾ Collapse to top %1 worst bindings (showing all %2)").arg(kDefaultTopK).arg(rows_.size())
            : QCoreApplication::translate("MeetingUI", "▸ %1 more bindings collapsed (sorted by severity, click to expand all %2)").arg(hiddenCount).arg(rows_.size());
        p.drawText(toggleRect_, Qt::AlignCenter, toggleText);
    }

    if(rows_.empty()) {
        p.setPen(mutedText);
        p.drawText(QRectF(12, kRowsTop, double(width()-24), 24), Qt::AlignLeft|Qt::AlignVCenter,
            QCoreApplication::translate("MeetingUI", "No recorded stalls in current range (does not imply zero loss)"));
    }
    const auto axis=QCoreApplication::translate("MeetingUI", "%1 s -> %2 s    Omitted %3 · Pipeline drops %4")
        .arg(std::max(0.0,std::chrono::duration<double>(begin_-origin_).count()),0,'f',1)
        .arg(std::max(0.0,std::chrono::duration<double>(end_-origin_).count()),0,'f',1).arg(frame_->omitted).arg(frame_->admissionDrops);
    p.setPen(mutedText);
    p.drawText(12,height()-10,axis);
}
void TelemetryStallWidget::mouseMoveEvent(QMouseEvent *e) {
    const bool overToggle=!toggleRect_.isEmpty() && toggleRect_.contains(e->pos());
    if(overToggle) {
        if(!toggleHovered_ || hoveredHit_!=-1) {
            toggleHovered_=true;
            hoveredHit_=-1;
            setCursor(Qt::PointingHandCursor);
            QToolTip::hideText();
            update();
        }
        return;
    }
    if(toggleHovered_) {
        toggleHovered_=false;
        unsetCursor();
        update();
    }
    const int hit=FindHitIndex(e->pos());
    if(hit!=hoveredHit_) {
        hoveredHit_=hit;
        update();
    }
    if(hit>=0) {
        QToolTip::showText(e->globalPos(), hits_[size_t(hit)].tip, this);
    } else {
        QToolTip::hideText();
    }
}
void TelemetryStallWidget::mousePressEvent(QMouseEvent *e) {
    if(e->button()==Qt::LeftButton && !toggleRect_.isEmpty() && toggleRect_.contains(e->pos())) {
        expanded_=!expanded_;
        hoveredHit_=-1;
        RebuildGeometry();
        update();
        return;
    }
    QWidget::mousePressEvent(e);
}
void TelemetryStallWidget::leaveEvent(QEvent*) {
    bool dirty=false;
    if(hoveredHit_!=-1) { hoveredHit_=-1; dirty=true; }
    if(toggleHovered_) { toggleHovered_=false; unsetCursor(); dirty=true; }
    QToolTip::hideText();
    if(dirty) update();
}

TelemetryTimelineWidget::TelemetryTimelineWidget(QWidget *parent):QWidget(parent) {
    AppTheme::applySurfacePalette(*this,AppTheme::Tone::Dark);setMinimumHeight(300);setMouseTracking(true);
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Session operation swimlanes; first frames shown as batch-clustered capsules, select to view measurement point and safe reason"));
}
void TelemetryTimelineWidget::SetFrame(TimelineView frame) {
    frame_=std::move(frame);
    hoveredBox_=-1;
    selectedBox_=-1;
    RebuildLayout();
    update();
}
void TelemetryTimelineWidget::resizeEvent(QResizeEvent*) {
    RebuildLayout();
    update();
}
void TelemetryTimelineWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange) {
        RebuildLayout();
        update();
    }
}
QString TelemetryTimelineWidget::ClusterBadgeText(const TimelineVisualItem &item) const {
    if(!frame_.source || item.first>=frame_.source->events.size()) return QString();
    const auto &first=frame_.source->events[item.first];
    const auto count=item.members.empty() ? size_t{1} : item.members.size();
    if(first.measurement_point=="first_decoded") return QCoreApplication::translate("MeetingUI", "Decode ×%1").arg(count);
    if(first.measurement_point=="first_render_submit") return QCoreApplication::translate("MeetingUI", "Render ×%1").arg(count);
    if(first.measurement_point=="first_pcm") return QCoreApplication::translate("MeetingUI", "Audio ×%1").arg(count);
    return QCoreApplication::translate("MeetingUI", "First frame ×%1").arg(count);
}
void TelemetryTimelineWidget::RebuildLayout() {
    boxes_.clear();
    const double left=110.0;
    const double right=std::max(left+40.0, double(width()-28));
    const double span=std::max(1.0, double(frame_.end-frame_.begin));
    const auto x=[&](std::uint64_t time){return left+(right-left)*std::clamp(double(time-frame_.begin)/span, 0.0, 1.0);};

    const QFontMetrics badgeFm=fontMetrics();

    struct LaneRow {
        double endPx = -1e9;
        int height = 14;
        int yOffset = 0;
    };
    std::array<std::vector<LaneRow>, 6> laneRows;
    struct PendingPlacement {
        size_t itemIndex = 0;
        size_t lane = 0;
        size_t row = 0;
        double x0 = 0, x1 = 0;
        double spanX0 = 0, spanX1 = 0;
        int itemH = 8;
        QString label;
    };
    std::vector<PendingPlacement> placed;
    placed.reserve(frame_.items.size());

    for(size_t i=0; i<frame_.items.size(); ++i) {
        const auto &item=frame_.items[i];
        if(!item.begin) continue; // Unknown time remains in the event table, never at t=0.
        const size_t lane=size_t(item.lane);
        const double sx0=x(item.begin);
        const double sx1=std::max(sx0, x(item.end));
        double vx0=sx0, vx1=sx1;
        int itemH=9, rowH=15;
        QString label;
        double reserveEnd=vx1;
        if(item.isCluster) {
            label=ClusterBadgeText(item);
            const double minW=double(badgeFm.horizontalAdvance(label))+16.0;
            const double w=std::min(right-left, std::max(sx1-sx0, minW));
            vx0=sx0;
            if(vx0+w>right) vx0=std::max(left, right-w);
            vx1=vx0+w;
            reserveEnd=vx1;
            itemH=19;
            rowH=24;
        } else if(item.milestone) {
            vx0=sx0-3.0;
            vx1=sx0+5.0;
            reserveEnd=vx1;
            itemH=9;
            rowH=15;
        } else {
            vx1=std::max(vx0+6.0, sx1);
            reserveEnd=vx1+((!item.hasBegin || !item.hasEnd) ? 12.0 : 0.0); // Reserve horizontal spacing for -> / ? markers without widening the bar itself
            itemH=9;
            rowH=15;
        }

        auto &rows=laneRows[lane];
        size_t rowIdx=rows.size();
        for(size_t r=0; r<rows.size(); ++r) {
            if(rows[r].endPx+4.0<=vx0) {
                rowIdx=r;
                break;
            }
        }
        if(rowIdx==rows.size()) {
            rows.push_back({reserveEnd, rowH, 0});
        } else {
            rows[rowIdx].endPx=reserveEnd;
            rows[rowIdx].height=std::max(rows[rowIdx].height, rowH);
        }
        placed.push_back({i, lane, rowIdx, vx0, vx1, sx0, sx1, itemH, std::move(label)});
    }

    int y=34;
    for(size_t lane=0; lane<6; ++lane) {
        laneY_[lane]=y;
        int offset=4;
        for(auto &row : laneRows[lane]) {
            row.yOffset=offset;
            offset+=row.height;
        }
        laneHeight_[lane]=std::max(46, offset+16);
        y+=laneHeight_[lane];
    }

    boxes_.reserve(placed.size());
    for(const auto &pl : placed) {
        const auto &row=laneRows[pl.lane][pl.row];
        const double topY=double(laneY_[pl.lane]+row.yOffset+(row.height-pl.itemH)/2);
        const QRectF visual(pl.x0, topY, std::max(5.0, pl.x1-pl.x0), double(pl.itemH));
        const QRectF spanRect(pl.spanX0, visual.bottom()-2.0, std::max(2.0, pl.spanX1-pl.spanX0), 2.5);
        const QRectF hit=visual.adjusted(-4.0, -4.0, 4.0, 4.0);
        boxes_.push_back({pl.itemIndex, visual, spanRect, hit, pl.label});
    }
    const int desired=std::max(300, y+34);
    if(minimumHeight()!=desired) setMinimumHeight(desired);
}
int TelemetryTimelineWidget::FindHitIndex(const QPoint &pos) const {
    int best=-1;
    double bestDist=1e18;
    bool bestDirect=false;
    for(size_t i=0; i<boxes_.size(); ++i) {
        if(!boxes_[i].hitRect.contains(pos)) continue;
        const bool direct=boxes_[i].visualRect.contains(pos);
        const double dist=std::abs(double(pos.x())-boxes_[i].visualRect.center().x())
            + std::abs(double(pos.y())-boxes_[i].visualRect.center().y());
        if(best<0 || (direct && !bestDirect) || (direct==bestDirect && dist<=bestDist)) {
            best=int(i);
            bestDist=dist;
            bestDirect=direct;
        }
    }
    return best;
}
QString TelemetryTimelineWidget::Description(size_t index) const {
    const auto &item=frame_.items[index];
    const auto &first=frame_.source->events[item.first];
    const auto &last=frame_.source->events[item.last];
    if(item.isCluster && !item.members.empty()) {
        std::set<std::string> endpoints;
        QStringList sampleEndpoints;
        for(const auto memberIdx : item.members) {
            const auto &ev=frame_.source->events[memberIdx];
            if(!ev.endpoint_id.empty() && endpoints.insert(ev.endpoint_id).second && sampleEndpoints.size()<5) {
                sampleEndpoints << QString::fromStdString(ev.endpoint_id.substr(0, std::min<size_t>(8, ev.endpoint_id.size())));
            }
        }
        const auto medianIdx=item.members[item.members.size()/2];
        const auto medianUs=frame_.source->events[medianIdx].source_monotonic_us;
        const double relFirst=double(item.begin-frame_.begin)/1e6;
        const double relLast=double(item.end-frame_.begin)/1e6;
        const double relMedian=medianUs>=frame_.begin ? double(medianUs-frame_.begin)/1e6 : relFirst;
        const double spanMs=double(item.end-item.begin)/1000.0;
        const QString endpointLine=sampleEndpoints.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Endpoints: none")
            : QCoreApplication::translate("MeetingUI", "Sample endpoints: %1%2").arg(sampleEndpoints.join(QStringLiteral(", ")),
                endpoints.size()>size_t(sampleEndpoints.size())
                    ? QCoreApplication::translate("MeetingUI", " (%1 total)").arg(endpoints.size()) : QString());
        return QCoreApplication::translate("MeetingUI", "First-frame batch cluster · %1 (%2 events / %3 endpoints)\nRelative time: %4 s -> %5 s (span %6 ms · median %7 s)\nOutcome %8 · Session %9 / Room %10 / Recovery %11\nparent %12\n%13\nRetained omitted %14 · Pipeline drops %15 (see event table below for individual raw records)")
            .arg(MeasurementPointLabel(first.measurement_point))
            .arg(item.members.size()).arg(endpoints.size())
            .arg(relFirst, 0, 'f', 3).arg(relLast, 0, 'f', 3).arg(spanMs, 0, 'f', 1).arg(relMedian, 0, 'f', 3)
            .arg(QString::fromStdString(last.outcome))
            .arg(last.session_generation).arg(last.room_generation).arg(last.recovery_epoch)
            .arg(QString::fromStdString(first.parent_operation_id.empty() ? std::string("none") : first.parent_operation_id))
            .arg(endpointLine)
            .arg(frame_.source->omitted).arg(frame_.source->admissionDrops);
    }
    const auto duration=item.hasBegin && item.hasEnd
        ?QCoreApplication::translate("MeetingUI", "%1 ms (event source delta)").arg(double(item.end-item.begin)/1000,0,'f',1)
        :item.milestone?QCoreApplication::translate("MeetingUI", "Standalone observation point, no stage duration"):item.hasBegin?QCoreApplication::translate("MeetingUI", "End not observed; duration not estimated"):QCoreApplication::translate("MeetingUI", "Start missing; duration not estimated");
    return QCoreApplication::translate("MeetingUI", "%1 -> %2\n%3 · Outcome %4 · Reason %5 / %6\nMeasurement point %7 · Session %8 / Room %9 / Recovery %10\noperation %11\nparent %12\nRetained omitted %13 · Pipeline drops %14; first frame is native observation, other lifecycle events are enqueued observations")
        .arg(QString::fromStdString(first.event_name),QString::fromStdString(last.event_name),duration,
            QString::fromStdString(last.outcome),QString::fromStdString(last.error_code),QString::fromStdString(last.error_layer),
            QString::fromStdString(last.measurement_point)).arg(last.session_generation).arg(last.room_generation).arg(last.recovery_epoch)
        .arg(QString::fromStdString(first.operation_id),QString::fromStdString(first.parent_operation_id))
        .arg(frame_.source->omitted).arg(frame_.source->admissionDrops);
}
void TelemetryTimelineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    PaintPanel(p,*this);
    p.setPen(palette().text().color());
    const QStringList names={QCoreApplication::translate("MeetingUI", "Join / Startup"),QCoreApplication::translate("MeetingUI", "Signaling"),QCoreApplication::translate("MeetingUI", "Local Publish"),
        QCoreApplication::translate("MeetingUI", "Receive / First Frame"),QCoreApplication::translate("MeetingUI", "Reconnect"),QCoreApplication::translate("MeetingUI", "Other Events")};
    const double left=110.0, right=std::max(left+40.0, double(width()-28));
    QColor divider=palette().mid().color();
    divider.setAlpha(120);
    for(int lane=0;lane<6;++lane) {
        const int top=laneY_[lane];
        p.setPen(QPen(divider, 1.0));
        p.drawLine(QPointF(left,top+laneHeight_[lane]-8),QPointF(right,top+laneHeight_[lane]-8));
        p.setPen(palette().text().color());
        p.drawText(QRect(8,top,96,laneHeight_[lane]-8),Qt::AlignVCenter|Qt::TextWordWrap,names[lane]);
    }
    if(!frame_.source || frame_.items.empty()) {
        const QString emptyText=frame_.excludedStallCount>0
            ? QCoreApplication::translate("MeetingUI", "No swimlane stages for selected operation (%1 render stalls routed to Video Diagnostics)").arg(frame_.excludedStallCount)
            : QCoreApplication::translate("MeetingUI", "No retained events for selected operation");
        p.drawText(rect(),Qt::AlignCenter,emptyText);
        return;
    }

    const QColor primaryColor=property("chartPrimaryColor").value<QColor>().isValid()
        ? property("chartPrimaryColor").value<QColor>() : AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor secondaryColor=property("chartSecondaryColor").value<QColor>().isValid()
        ? property("chartSecondaryColor").value<QColor>() : AppTheme::color(AppTheme::ColorRole::Success);
    const QColor warnColor=AppTheme::color(AppTheme::ColorRole::Warning);
    const QColor dangerColor=AppTheme::color(AppTheme::ColorRole::Danger);

    for(size_t idx=0; idx<boxes_.size(); ++idx) {
        const auto &box=boxes_[idx];
        const auto &item=frame_.items[box.itemIndex];
        const auto &first=frame_.source->events[item.first];
        const auto &last=frame_.source->events[item.last];
        const bool isError=(last.outcome=="failure" || last.outcome=="timeout");
        const bool isActive=(int(idx)==hoveredBox_ || int(idx)==selectedBox_);

        QColor color=primaryColor;
        if(isError) color=dangerColor;
        else if(item.isCluster) {
            if(first.measurement_point=="first_render_submit") color=secondaryColor;
            else if(first.measurement_point=="first_pcm") color=warnColor;
        }

        if(item.isCluster) {
            // Thin bottom tick bar marking the actual start-to-end span of this cluster
            QColor spanColor=color;
            spanColor.setAlpha(210);
            p.fillRect(box.spanRect, spanColor);

            QColor fill=color;
            fill.setAlpha(isActive ? 68 : 38);
            QColor stroke=color;
            stroke.setAlpha(isActive ? 255 : 205);
            p.setBrush(fill);
            p.setPen(QPen(stroke, isActive ? 2.0 : 1.2));
            p.drawRoundedRect(box.visualRect, 9.0, 9.0);
            p.setBrush(Qt::NoBrush);
            p.setPen(palette().text().color());
            p.drawText(box.visualRect, Qt::AlignCenter, box.label);
        } else if(item.hasBegin && item.hasEnd) {
            p.setPen(isActive ? QPen(palette().text().color(), 1.5) : Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(box.visualRect, 2.0, 2.0);
            p.setBrush(Qt::NoBrush);
        } else if(item.milestone) {
            p.setPen(QPen(color, isActive ? 2.2 : 1.5));
            p.setBrush(isActive ? color : Qt::NoBrush);
            p.drawEllipse(box.visualRect.center(), 3.5, 3.5);
            p.setBrush(Qt::NoBrush);
        } else {
            p.setPen(QPen(color, isActive ? 2.0 : 1.2));
            p.drawRect(box.visualRect);
            p.drawText(QPointF(box.visualRect.right()+2, box.visualRect.bottom()), item.hasBegin?QStringLiteral("→"):QStringLiteral("?"));
        }
    }

    QColor mutedText=palette().text().color();
    mutedText.setAlpha(175);
    p.setPen(mutedText);
    p.drawText(QRectF(left,5,right-left,23),Qt::AlignLeft,QCoreApplication::translate("MeetingUI", "0 s"));
    p.drawText(QRectF(left,5,right-left,23),Qt::AlignRight,QCoreApplication::translate("MeetingUI", "%1 s (selected event span)").arg(double(frame_.end-frame_.begin)/1e6,0,'f',3));
    const auto unknown=std::count_if(frame_.items.begin(),frame_.items.end(),[](const auto &item){return !item.begin;});
    QString legend=QCoreApplication::translate("MeetingUI", "Solid: paired stage · Capsule: first-frame cluster · Dot: milestone · ->/?: missing end/start · Unknown time: %1").arg(unknown);
    if(frame_.excludedStallCount>0) {
        legend+=QCoreApplication::translate("MeetingUI", " · %1 stalls routed to Video Diagnostics").arg(frame_.excludedStallCount);
    }
    p.drawText(10,height()-12,p.fontMetrics().elidedText(legend, Qt::ElideRight, std::max(80, width()-20)));
}
void TelemetryTimelineWidget::mousePressEvent(QMouseEvent *event) {
    const int hit=FindHitIndex(event->pos());
    if(hit>=0) {
        selectedBox_=hit;
        const auto text=Description(boxes_[size_t(hit)].itemIndex);
        setAccessibleDescription(text);
        if(selected_) selected_(text);
        update();
    }
}
void TelemetryTimelineWidget::mouseMoveEvent(QMouseEvent *event) {
    const int hit=FindHitIndex(event->pos());
    if(hit!=hoveredBox_) {
        hoveredBox_=hit;
        update();
    }
    if(hit>=0) {
        QToolTip::showText(event->globalPos(), Description(boxes_[size_t(hit)].itemIndex), this);
    } else {
        QToolTip::hideText();
    }
}
void TelemetryTimelineWidget::leaveEvent(QEvent*) {
    if(hoveredBox_!=-1) {
        hoveredBox_=-1;
        update();
    }
    QToolTip::hideText();
}
} // namespace MeetingUI
