// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QBasicTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <vector>

class QWidget;

namespace MeetingUI::Style {

class StyleAnimator final : public QObject {
  Q_OBJECT
public:
  enum class Channel : uint8_t {
    Hover = 0,
    Focus = 1,
    Press = 2,
    Check = 3,
  };

  explicit StyleAnimator(QObject *parent = nullptr);
  ~StyleAnimator() override;

  // Returns current animated value in [0.0, 1.0], updating target if changed.
  qreal progress(QWidget *widget, Channel channel, qreal target);
  // Queries existing value without starting a new transition.
  qreal peek(const QWidget *widget, Channel channel, qreal fallback) const;
  void detach(const QWidget *widget);
  int activeCount() const { return static_cast<int>(entries_.size()); }
  bool timerActive() const { return timer_.isActive(); }

protected:
  void timerEvent(QTimerEvent *event) override;

private:
  struct ActiveTransition {
    QPointer<QWidget> widget;
    Channel channel = Channel::Hover;
    qreal current = 0.0;
    qreal start = 0.0;
    qreal target = 0.0;
    qint64 startMs = 0;
    int durationMs = 140;
  };

  void ensureTimerState();
  static int durationFor(Channel ch);

  std::vector<ActiveTransition> entries_;
  QBasicTimer timer_;
  qint64 clockBaseMs_ = 0;
};

} // namespace MeetingUI::Style
