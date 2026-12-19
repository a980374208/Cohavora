// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/style/style_animator.h"

#include "src/ui/app_theme.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimerEvent>
#include <QtWidgets/QWidget>
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace MeetingUI::Style {
namespace {

constexpr int kTimerIntervalMs = 16;

qint64 monotonicClockMs() {
  static QElapsedTimer timer = [] {
    QElapsedTimer t;
    t.start();
    return t;
  }();
  return timer.elapsed();
}

struct SettledState {
  QPointer<QWidget> widget;
  std::array<qreal, 4> values{0.0, 0.0, 0.0, 0.0};

  bool isAllZero() const {
    return std::abs(values[0]) < 0.0005 && std::abs(values[1]) < 0.0005 &&
           std::abs(values[2]) < 0.0005 && std::abs(values[3]) < 0.0005;
  }
};

std::unordered_map<const StyleAnimator *, std::vector<SettledState>> &
settledStore() {
  static std::unordered_map<const StyleAnimator *, std::vector<SettledState>>
      store;
  return store;
}

size_t channelIndex(StyleAnimator::Channel ch) {
  return static_cast<size_t>(ch);
}

qreal lookupSettled(const StyleAnimator *self, const QWidget *widget,
                    StyleAnimator::Channel ch) {
  const auto &store = settledStore();
  const auto it = store.find(self);
  if (it == store.end()) {
    return 0.0;
  }
  const size_t idx = channelIndex(ch);
  for (const auto &s : it->second) {
    if (!s.widget.isNull() && s.widget.data() == widget) {
      return s.values[idx];
    }
  }
  return 0.0;
}

void writeSettled(const StyleAnimator *self, QWidget *widget,
                  StyleAnimator::Channel ch, qreal value) {
  if (!widget) {
    return;
  }
  auto &vec = settledStore()[self];
  std::erase_if(vec, [](const SettledState &s) { return s.widget.isNull(); });
  const size_t idx = channelIndex(ch);
  for (auto it = vec.begin(); it != vec.end(); ++it) {
    if (it->widget.data() == widget) {
      it->values[idx] = value;
      if (it->isAllZero()) {
        vec.erase(it);
      }
      return;
    }
  }
  if (std::abs(value) >= 0.0005) {
    SettledState s;
    s.widget = widget;
    s.values[idx] = value;
    vec.push_back(std::move(s));
  }
}

void eraseSettled(const StyleAnimator *self, const QWidget *widget) {
  auto &store = settledStore();
  const auto it = store.find(self);
  if (it == store.end()) {
    return;
  }
  std::erase_if(it->second, [widget](const SettledState &s) {
    return s.widget.isNull() || s.widget.data() == widget;
  });
}

qreal easeOutCubic(qreal t) {
  const qreal inv = 1.0 - std::clamp(t, 0.0, 1.0);
  return 1.0 - inv * inv * inv;
}

qreal evaluateTransition(qreal start, qreal target, qint64 startMs,
                         int durationMs, qint64 nowMs) {
  if (durationMs <= 0) {
    return target;
  }
  const qint64 elapsed = std::max<qint64>(0, nowMs - startMs);
  const qreal t = std::min<qreal>(1.0, static_cast<qreal>(elapsed) /
                                           static_cast<qreal>(durationMs));
  return start + (target - start) * easeOutCubic(t);
}

} // namespace

StyleAnimator::StyleAnimator(QObject *parent)
    : QObject(parent), clockBaseMs_(monotonicClockMs()) {}

StyleAnimator::~StyleAnimator() {
  timer_.stop();
  entries_.clear();
  settledStore().erase(this);
}

int StyleAnimator::durationFor(Channel ch) {
  switch (ch) {
  case Channel::Hover:
    return 140;
  case Channel::Focus:
    return 150;
  case Channel::Press:
    return 90;
  case Channel::Check:
    return 160;
  }
  return 140;
}

void StyleAnimator::ensureTimerState() {
  if (entries_.empty()) {
    if (timer_.isActive()) {
      timer_.stop();
    }
  } else {
    if (!timer_.isActive()) {
      timer_.start(kTimerIntervalMs, this);
    }
  }
}

qreal StyleAnimator::progress(QWidget *widget, Channel channel, qreal target) {
  const qreal clampedTarget = std::clamp(target, 0.0, 1.0);
  if (!widget) {
    return clampedTarget;
  }

  const qint64 now = monotonicClockMs() - clockBaseMs_;

  if (!AppTheme::animationsEnabled()) {
    std::erase_if(entries_, [widget, channel](const ActiveTransition &e) {
      return e.widget.isNull() ||
             (e.widget.data() == widget && e.channel == channel);
    });
    writeSettled(this, widget, channel, clampedTarget);
    ensureTimerState();
    return clampedTarget;
  }

  for (auto it = entries_.begin(); it != entries_.end(); ++it) {
    if (it->widget.isNull()) {
      continue;
    }
    if (it->widget.data() == widget && it->channel == channel) {
      const qreal currentVal = evaluateTransition(it->start, it->target,
                                                it->startMs, it->durationMs, now);
      it->current = currentVal;
      if (std::abs(it->target - clampedTarget) > 0.0005) {
        it->start = currentVal;
        it->target = clampedTarget;
        it->startMs = now;
        const int baseDur = durationFor(channel);
        it->durationMs = std::max(
            16, static_cast<int>(std::round(
                    baseDur * std::abs(clampedTarget - currentVal))));
      }
      return currentVal;
    }
  }

  const qreal resting = lookupSettled(this, widget, channel);
  if (std::abs(resting - clampedTarget) <= 0.0005) {
    return resting;
  }

  ActiveTransition next;
  next.widget = widget;
  next.channel = channel;
  next.current = resting;
  next.start = resting;
  next.target = clampedTarget;
  next.startMs = now;
  const int baseDur = durationFor(channel);
  next.durationMs = std::max(
      16, static_cast<int>(std::round(
              baseDur * std::abs(clampedTarget - resting))));
  entries_.push_back(std::move(next));
  ensureTimerState();
  return resting;
}

qreal StyleAnimator::peek(const QWidget *widget, Channel channel,
                          qreal fallback) const {
  if (!widget) {
    return fallback;
  }
  const qint64 now = monotonicClockMs() - clockBaseMs_;
  for (const auto &entry : entries_) {
    if (!entry.widget.isNull() && entry.widget.data() == widget &&
        entry.channel == channel) {
      return evaluateTransition(entry.start, entry.target, entry.startMs,
                                entry.durationMs, now);
    }
  }
  const auto &store = settledStore();
  const auto it = store.find(this);
  if (it != store.end()) {
    const size_t idx = channelIndex(channel);
    for (const auto &s : it->second) {
      if (!s.widget.isNull() && s.widget.data() == widget) {
        return s.values[idx];
      }
    }
  }
  return fallback;
}

void StyleAnimator::detach(const QWidget *widget) {
  std::erase_if(entries_, [widget](const ActiveTransition &e) {
    return e.widget.isNull() || (widget && e.widget.data() == widget);
  });
  if (widget) {
    eraseSettled(this, widget);
  }
  ensureTimerState();
}

void StyleAnimator::timerEvent(QTimerEvent *event) {
  if (!event || event->timerId() != timer_.timerId()) {
    QObject::timerEvent(event);
    return;
  }

  const qint64 now = monotonicClockMs() - clockBaseMs_;
  std::vector<QPointer<QWidget>> toUpdate;
  toUpdate.reserve(entries_.size());

  const auto queueUpdate = [&toUpdate](QWidget *w) {
    if (!w || !w->isVisible()) {
      return;
    }
    for (const auto &existing : toUpdate) {
      if (existing.data() == w) {
        return;
      }
    }
    toUpdate.emplace_back(w);
  };

  for (auto &entry : entries_) {
    if (entry.widget.isNull()) {
      continue;
    }
    const qint64 elapsed = std::max<qint64>(0, now - entry.startMs);
    if (elapsed >= entry.durationMs) {
      entry.current = entry.target;
      writeSettled(this, entry.widget.data(), entry.channel, entry.target);
    } else {
      entry.current = evaluateTransition(entry.start, entry.target,
                                           entry.startMs, entry.durationMs, now);
    }
    queueUpdate(entry.widget.data());
  }

  std::erase_if(entries_, [now](const ActiveTransition &e) {
    if (e.widget.isNull()) {
      return true;
    }
    return (now - e.startMs) >= e.durationMs;
  });

  ensureTimerState();

  for (const auto &w : toUpdate) {
    if (w) {
      w->update();
    }
  }
}

} // namespace MeetingUI::Style
