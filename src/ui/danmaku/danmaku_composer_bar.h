// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/danmaku/danmaku_runtime.h"
#include "src/ui/app_theme.h"

#include <QtCore/QString>
#include <QtWidgets/QWidget>

#include <array>
#include <cstdint>

class QCheckBox;
class QEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QTimer;
class QToolButton;

namespace MeetingUI {

class DanmakuComposerBar final : public QWidget {
    Q_OBJECT
public:
    explicit DanmakuComposerBar(QWidget *parent = nullptr);
    ~DanmakuComposerBar() override = default;

    void setPolicyState(bool enabled, bool hostOnly);
    void setLocalAuthority(bool isAuthority);
    void setLocalVisible(bool visible);
    void setTone(AppTheme::Tone tone);

    void showRateLimitHint(int retryAfterMs);
    void showStatusHint(const QString &message);
    void focusInput();

    [[nodiscard]] bool isLocalVisible() const noexcept { return _localVisible; }
    [[nodiscard]] std::int32_t selectedColorIndex() const noexcept { return _colorIndex; }
    [[nodiscard]] cohavora::danmaku::DanmakuSizeTier selectedSizeTier() const noexcept { return _sizeTier; }
    [[nodiscard]] cohavora::danmaku::DanmakuStyle selectedStyle() const noexcept { return _style; }

signals:
    void sendRequested(const cohavora::danmaku::DanmakuSendInput &input);
    void localVisibilityChanged(bool visible);
    void hostPolicyChangeRequested(bool enabled, bool hostOnly);
    void closeRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void buildUi();
    void onSendTriggered();
    void updateControlStates();
    void updateColorSwatchStyles();
    void updateVisibilityButtonVisual();
    void applyToneStyles();
    void retranslateUi();

    AppTheme::Tone _tone = AppTheme::Tone::Dark;
    bool _policyEnabled = true;
    bool _hostOnly = false;
    bool _localIsAuthority = false;
    bool _localVisible = true;
    std::int32_t _colorIndex = 0;
    cohavora::danmaku::DanmakuSizeTier _sizeTier = cohavora::danmaku::DanmakuSizeTier::Normal;
    cohavora::danmaku::DanmakuStyle _style = cohavora::danmaku::DanmakuStyle::Scroll;

    QFrame *_surface = nullptr;
    QToolButton *_visibilityBtn = nullptr;
    std::array<QPushButton *, cohavora::danmaku::kPaletteSize> _colorButtons{};
    QPushButton *_sizeBtn = nullptr;
    QPushButton *_pinBtn = nullptr;
    QCheckBox *_hostEnableCheck = nullptr;
    QCheckBox *_hostOnlyCheck = nullptr;
    QLineEdit *_inputEdit = nullptr;
    QPushButton *_sendBtn = nullptr;
    QToolButton *_closeBtn = nullptr;
    QLabel *_hintLabel = nullptr;
    QTimer *_hintTimer = nullptr;
};

} // namespace MeetingUI
