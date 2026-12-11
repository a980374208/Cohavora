// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/danmaku/danmaku_composer_bar.h"

#include "src/ui/app_icons.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QShowEvent>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

void setFixedPixelFont(QWidget *w, int px, bool bold = false) {
    if (!w) {
        return;
    }
    QFont f = w->font();
    f.setPixelSize(px);
    f.setBold(bold);
    w->setFont(f);
}

} // namespace

DanmakuComposerBar::DanmakuComposerBar(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("danmakuComposerBar"));
    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    buildUi();
    retranslateUi();
    updateControlStates();
    updateColorSwatchStyles();
    updateVisibilityButtonVisual();
    applyToneStyles();

    Theme::observeChanges(*this, [this]() {
        const auto nextTone = Theme::effectiveTheme() == Theme::Theme::Dark
            ? Theme::Tone::Dark
            : Theme::Tone::Light;
        setTone(nextTone);
    });
}

void DanmakuComposerBar::buildUi() {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);

    _surface = new QFrame(this);
    _surface->setObjectName(QStringLiteral("danmakuComposerSurface"));
    _surface->setFrameShape(QFrame::StyledPanel);
    outer->addWidget(_surface);

    auto *mainLayout = new QVBoxLayout(_surface);
    mainLayout->setContentsMargins(10, 8, 10, 8);
    mainLayout->setSpacing(6);

    // Top options row: visibility toggle, 8-color palette, size tier, host TopPinned & policy controls.
    auto *topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(6);

    _visibilityBtn = new QToolButton(_surface);
    _visibilityBtn->setCheckable(true);
    _visibilityBtn->setChecked(_localVisible);
    _visibilityBtn->setFixedSize(26, 26);
    _visibilityBtn->setIconSize(QSize(14, 14));
    _visibilityBtn->setCursor(Qt::PointingHandCursor);
    connect(_visibilityBtn, &QToolButton::toggled, this, [this](bool checked) {
        if (_localVisible == checked) {
            return;
        }
        _localVisible = checked;
        updateVisibilityButtonVisual();
        emit localVisibilityChanged(_localVisible);
    });
    topRow->addWidget(_visibilityBtn);

    for (std::int32_t i = 0; i < cohavora::danmaku::kPaletteSize; ++i) {
        auto *btn = new QPushButton(_surface);
        btn->setFixedSize(18, 18);
        btn->setCheckable(true);
        btn->setChecked(i == _colorIndex);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(QStringLiteral("Color %1").arg(i));
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            _colorIndex = i;
            updateColorSwatchStyles();
        });
        _colorButtons[static_cast<std::size_t>(i)] = btn;
        topRow->addWidget(btn);
    }

    _sizeBtn = new QPushButton(_surface);
    _sizeBtn->setCheckable(true);
    _sizeBtn->setFixedHeight(24);
    _sizeBtn->setCursor(Qt::PointingHandCursor);
    setFixedPixelFont(_sizeBtn, 12, true);
    connect(_sizeBtn, &QPushButton::toggled, this, [this](bool large) {
        _sizeTier = large
            ? cohavora::danmaku::DanmakuSizeTier::Large
            : cohavora::danmaku::DanmakuSizeTier::Normal;
        retranslateUi();
    });
    topRow->addWidget(_sizeBtn);

    _pinBtn = new QPushButton(_surface);
    _pinBtn->setCheckable(true);
    _pinBtn->setFixedHeight(24);
    _pinBtn->setCursor(Qt::PointingHandCursor);
    setFixedPixelFont(_pinBtn, 12, true);
    connect(_pinBtn, &QPushButton::toggled, this, [this](bool pinned) {
        _style = pinned
            ? cohavora::danmaku::DanmakuStyle::TopPinned
            : cohavora::danmaku::DanmakuStyle::Scroll;
    });
    topRow->addWidget(_pinBtn);

    topRow->addStretch(1);

    _hostEnableCheck = new QCheckBox(_surface);
    _hostEnableCheck->setChecked(_policyEnabled);
    setFixedPixelFont(_hostEnableCheck, 11);
    connect(_hostEnableCheck, &QCheckBox::toggled, this, [this](bool checked) {
        _policyEnabled = checked;
        updateControlStates();
        emit hostPolicyChangeRequested(_policyEnabled, _hostOnly);
    });
    topRow->addWidget(_hostEnableCheck);

    _hostOnlyCheck = new QCheckBox(_surface);
    _hostOnlyCheck->setChecked(_hostOnly);
    setFixedPixelFont(_hostOnlyCheck, 11);
    connect(_hostOnlyCheck, &QCheckBox::toggled, this, [this](bool checked) {
        _hostOnly = checked;
        updateControlStates();
        emit hostPolicyChangeRequested(_policyEnabled, _hostOnly);
    });
    topRow->addWidget(_hostOnlyCheck);

    _closeBtn = new QToolButton(_surface);
    _closeBtn->setFixedSize(22, 22);
    _closeBtn->setIconSize(QSize(13, 13));
    _closeBtn->setCursor(Qt::PointingHandCursor);
    connect(_closeBtn, &QToolButton::clicked, this, &DanmakuComposerBar::closeRequested);
    topRow->addWidget(_closeBtn);

    mainLayout->addLayout(topRow);

    // Bottom input row: QLineEdit + Send button
    auto *inputRow = new QHBoxLayout();
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->setSpacing(6);

    _inputEdit = new QLineEdit(_surface);
    _inputEdit->setMaxLength(160); // Server/runtime enforces 1..80 Unicode codepoints cleanly
    _inputEdit->setMinimumHeight(30);
    setFixedPixelFont(_inputEdit, 13);
    connect(_inputEdit, &QLineEdit::returnPressed, this, &DanmakuComposerBar::onSendTriggered);
    inputRow->addWidget(_inputEdit, 1);

    _sendBtn = new QPushButton(_surface);
    _sendBtn->setFixedHeight(30);
    _sendBtn->setMinimumWidth(68);
    _sendBtn->setCursor(Qt::PointingHandCursor);
    setFixedPixelFont(_sendBtn, 12, true);
    connect(_sendBtn, &QPushButton::clicked, this, &DanmakuComposerBar::onSendTriggered);
    inputRow->addWidget(_sendBtn);

    mainLayout->addLayout(inputRow);

    _hintLabel = new QLabel(_surface);
    setFixedPixelFont(_hintLabel, 11);
    _hintLabel->setWordWrap(false);
    _hintLabel->hide();
    mainLayout->addWidget(_hintLabel);

    _hintTimer = new QTimer(this);
    _hintTimer->setSingleShot(true);
    _hintTimer->setInterval(2600);
    connect(_hintTimer, &QTimer::timeout, this, [this]() {
        if (_hintLabel) {
            _hintLabel->clear();
            _hintLabel->hide();
        }
    });
}

void DanmakuComposerBar::setPolicyState(bool enabled, bool hostOnly) {
    _policyEnabled = enabled;
    _hostOnly = hostOnly;
    if (_hostEnableCheck) {
        const QSignalBlocker b(_hostEnableCheck);
        _hostEnableCheck->setChecked(enabled);
    }
    if (_hostOnlyCheck) {
        const QSignalBlocker b(_hostOnlyCheck);
        _hostOnlyCheck->setChecked(hostOnly);
    }
    updateControlStates();
}

void DanmakuComposerBar::setLocalAuthority(bool isAuthority) {
    _localIsAuthority = isAuthority;
    if (!isAuthority && _style == cohavora::danmaku::DanmakuStyle::TopPinned) {
        _style = cohavora::danmaku::DanmakuStyle::Scroll;
        if (_pinBtn) {
            const QSignalBlocker b(_pinBtn);
            _pinBtn->setChecked(false);
        }
    }
    updateControlStates();
}

void DanmakuComposerBar::setLocalVisible(bool visible) {
    _localVisible = visible;
    if (_visibilityBtn) {
        const QSignalBlocker b(_visibilityBtn);
        _visibilityBtn->setChecked(visible);
    }
    updateVisibilityButtonVisual();
}

void DanmakuComposerBar::setTone(AppTheme::Tone tone) {
    if (_tone == tone) {
        return;
    }
    _tone = tone;
    applyToneStyles();
}

void DanmakuComposerBar::showRateLimitHint(int retryAfterMs) {
    const double secs = std::max(0.1, std::ceil(retryAfterMs / 100.0) / 10.0);
    showStatusHint(
        QCoreApplication::translate("MeetingUI", "Please wait %1s before sending again")
            .arg(QString::number(secs, 'f', 1)));
}

void DanmakuComposerBar::showStatusHint(const QString &message) {
    if (!_hintLabel || message.trimmed().isEmpty()) {
        return;
    }
    _hintLabel->setText(message);
    _hintLabel->show();
    if (_hintTimer) {
        _hintTimer->start();
    }
}

void DanmakuComposerBar::focusInput() {
    if (_inputEdit && _inputEdit->isEnabled()) {
        _inputEdit->setFocus(Qt::OtherFocusReason);
    }
}

void DanmakuComposerBar::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    applyToneStyles();
}

void DanmakuComposerBar::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void DanmakuComposerBar::onSendTriggered() {
    if (!_inputEdit) {
        return;
    }
    if (!_policyEnabled) {
        showStatusHint(QCoreApplication::translate("MeetingUI", "Danmaku is disabled by host"));
        return;
    }
    if (_hostOnly && !_localIsAuthority) {
        showStatusHint(QCoreApplication::translate("MeetingUI", "Only host or co-host can send danmaku"));
        return;
    }

    const QString raw = _inputEdit->text();
    const QByteArray utf8 = raw.toUtf8();
    const auto sanitized = cohavora::danmaku::SanitizeDanmakuText(
        std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    if (!sanitized.ok) {
        showStatusHint(
            QCoreApplication::translate("MeetingUI", "Enter 1 to 80 characters"));
        return;
    }

    // Measure with the exact fixed pixel font so TrackAllocator speed is accurate.
    QFont measureFont = _inputEdit->font();
    measureFont.setPixelSize(_sizeTier == cohavora::danmaku::DanmakuSizeTier::Large ? 18 : 14);
    measureFont.setBold(_style == cohavora::danmaku::DanmakuStyle::TopPinned);
    const QFontMetrics fm(measureFont);
    const QString cleanQt = QString::fromUtf8(
        sanitized.text.data(), static_cast<int>(sanitized.text.size()));
    const float measuredWidth = static_cast<float>(fm.horizontalAdvance(cleanQt) + 24);

    cohavora::danmaku::DanmakuSendInput input;
    input.style = _localIsAuthority ? _style : cohavora::danmaku::DanmakuStyle::Scroll;
    input.color_index = _colorIndex;
    input.size_tier = _sizeTier;
    input.text = sanitized.text;
    input.measured_width_px = measuredWidth;

    _inputEdit->clear();
    emit sendRequested(input);
}

void DanmakuComposerBar::updateControlStates() {
    const bool canSend = _policyEnabled && (!_hostOnly || _localIsAuthority);
    if (_inputEdit) {
        _inputEdit->setEnabled(canSend);
    }
    if (_sendBtn) {
        _sendBtn->setEnabled(canSend);
    }
    if (_pinBtn) {
        _pinBtn->setVisible(_localIsAuthority);
        _pinBtn->setEnabled(_localIsAuthority && canSend);
    }
    if (_hostEnableCheck) {
        _hostEnableCheck->setVisible(_localIsAuthority);
    }
    if (_hostOnlyCheck) {
        _hostOnlyCheck->setVisible(_localIsAuthority);
        _hostOnlyCheck->setEnabled(_localIsAuthority && _policyEnabled);
    }
    retranslateUi();
}

void DanmakuComposerBar::updateColorSwatchStyles() {
    const QString accentHex = Theme::color(Theme::ColorRole::Accent).name();
    const QString borderHex = Theme::color(Theme::ColorRole::Border).name(QColor::HexArgb);
    for (std::int32_t i = 0; i < cohavora::danmaku::kPaletteSize; ++i) {
        auto *btn = _colorButtons[static_cast<std::size_t>(i)];
        if (!btn) {
            continue;
        }
        const QSignalBlocker b(btn);
        btn->setChecked(i == _colorIndex);
        const auto hexSv = cohavora::danmaku::PaletteHexColor(i);
        const QString hex = QString::fromLatin1(hexSv.data(), static_cast<int>(hexSv.size()));
        const QString border = (i == _colorIndex)
            ? QStringLiteral("2px solid %1").arg(accentHex)
            : QStringLiteral("1px solid %1").arg(borderHex);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: %2; border-radius: 9px; padding: 0px; }")
            .arg(hex, border));
    }
}

void DanmakuComposerBar::updateVisibilityButtonVisual() {
    if (!_visibilityBtn) {
        return;
    }
    const auto role = _localVisible ? Theme::ColorRole::Accent : Theme::ColorRole::TextSecondary;
    _visibilityBtn->setIcon(Theme::icon(
        _localVisible ? Theme::Icon::Eye : Theme::Icon::EyeOff, role));
    _visibilityBtn->setToolTip(_localVisible
        ? QCoreApplication::translate("MeetingUI", "Hide danmaku overlay")
        : QCoreApplication::translate("MeetingUI", "Show danmaku overlay"));
}

void DanmakuComposerBar::applyToneStyles() {
    Theme::setTone(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);
    QColor bg = Theme::color(Theme::ColorRole::Surface);
    bg.setAlpha(_tone == Theme::Tone::Dark ? 236 : 246);
    const QColor surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt);
    const QColor border = Theme::color(Theme::ColorRole::Border);
    const QColor hover = Theme::color(Theme::ColorRole::Hover);
    const QColor text = Theme::color(Theme::ColorRole::Text);
    const QColor muted = Theme::color(Theme::ColorRole::TextSecondary);
    const QColor accent = Theme::color(Theme::ColorRole::Accent);
    const QColor accentHover = Theme::color(Theme::ColorRole::AccentHover);
    const QColor accentSoft = Theme::color(Theme::ColorRole::AccentSoft);
    const QColor onAccent = Theme::color(Theme::ColorRole::OnAccent);

    if (_surface) {
        _surface->setStyleSheet(QStringLiteral(
            "QFrame#danmakuComposerSurface { background: %1; border: 1px solid %2; border-radius: 10px; }"
            "QFrame#danmakuComposerSurface QToolButton { background: transparent; border: none; border-radius: 6px; }"
            "QFrame#danmakuComposerSurface QToolButton:hover { background: %3; }")
            .arg(bg.name(QColor::HexArgb), border.name(QColor::HexArgb), hover.name(QColor::HexArgb)));
    }
    if (_inputEdit) {
        _inputEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 4px 10px; }"
            "QLineEdit:focus { border-color: %4; background: %5; }")
            .arg(surfaceAlt.name(), text.name(), border.name(QColor::HexArgb), accent.name(),
                 Theme::color(Theme::ColorRole::Surface).name()));
    }
    if (_hintLabel) {
        _hintLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
            .arg(Theme::color(Theme::ColorRole::Warning).name()));
    }
    if (_closeBtn) {
        _closeBtn->setIcon(Theme::icon(Theme::Icon::Close, Theme::ColorRole::TextSecondary));
    }
    if (_sendBtn) {
        _sendBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 0 14px; }"
            "QPushButton:hover:enabled { background: %3; }"
            "QPushButton:disabled { background: %4; color: %5; }")
            .arg(accent.name(), onAccent.name(), accentHover.name(),
                 surfaceAlt.name(), Theme::color(Theme::ColorRole::TextMuted).name()));
    }
    const QString pillBtnQss = QStringLiteral(
        "QPushButton { color: %1; border: 1px solid %2; border-radius: 6px; padding: 0 8px; background: transparent; }"
        "QPushButton:hover:enabled { background: %3; border-color: %4; }"
        "QPushButton:checked { background: %5; border-color: %4; color: %4; }")
        .arg(text.name(), border.name(QColor::HexArgb), hover.name(QColor::HexArgb),
             accent.name(), accentSoft.name(QColor::HexArgb));
    if (_sizeBtn) {
        _sizeBtn->setStyleSheet(pillBtnQss);
    }
    if (_pinBtn) {
        _pinBtn->setStyleSheet(pillBtnQss);
    }
    if (_hostEnableCheck) {
        _hostEnableCheck->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(muted.name()));
    }
    if (_hostOnlyCheck) {
        _hostOnlyCheck->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(muted.name()));
    }
    updateColorSwatchStyles();
    updateVisibilityButtonVisual();
}

void DanmakuComposerBar::retranslateUi() {
    if (_sizeBtn) {
        _sizeBtn->setText(_sizeTier == cohavora::danmaku::DanmakuSizeTier::Large
            ? QCoreApplication::translate("MeetingUI", "Large")
            : QCoreApplication::translate("MeetingUI", "Normal"));
        _sizeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Toggle danmaku font size"));
    }
    if (_pinBtn) {
        _pinBtn->setText(QCoreApplication::translate("MeetingUI", "Pin Top"));
        _pinBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Pin danmaku at top of stage (host only)"));
    }
    if (_hostEnableCheck) {
        _hostEnableCheck->setText(QCoreApplication::translate("MeetingUI", "Enable"));
    }
    if (_hostOnlyCheck) {
        _hostOnlyCheck->setText(QCoreApplication::translate("MeetingUI", "Host Only"));
    }
    if (_sendBtn) {
        _sendBtn->setText(QCoreApplication::translate("MeetingUI", "Send"));
    }
    if (_closeBtn) {
        _closeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
    }
    if (_inputEdit) {
        if (!_policyEnabled) {
            _inputEdit->setPlaceholderText(
                QCoreApplication::translate("MeetingUI", "Danmaku disabled by host"));
        } else if (_hostOnly && !_localIsAuthority) {
            _inputEdit->setPlaceholderText(
                QCoreApplication::translate("MeetingUI", "Only host or co-host can send danmaku"));
        } else {
            _inputEdit->setPlaceholderText(
                QCoreApplication::translate("MeetingUI", "Send a danmaku (max 80 chars)..."));
        }
    }
    updateVisibilityButtonVisual();
}

} // namespace MeetingUI
