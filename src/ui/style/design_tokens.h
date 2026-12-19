// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/app_theme.h"
#include "src/ui/visual_mode.h"
#include "src/visual_effects/theme_package.h"

#include <QtGui/QColor>
#include <QtGui/QFont>
#include <cstdint>

class QWidget;

namespace MeetingUI::Style {

enum class SizeVariant : int {
  Compact = 0,
  Normal = 1,
  Large = 2,
};

enum class TypographyRole : int {
  Caption = 0,    // 12px Regular
  Body = 1,       // 13px Regular
  BodyMedium = 2, // 13px DemiBold
  Subtitle = 3,   // 14px DemiBold
  Title = 4,      // 16px DemiBold
  Headline = 5,   // 20px Bold
};

enum class SurfaceRole : int {
  None = 0,
  WindowRoot,
  HeaderBar,
  Sidebar,
  ContentTransparent,
  Card,
  Banner,
  Toolbar,
  MessageBubble,
  InputField,
  Popup,
  Scrim,
  MediaCanvasExcluded,
};

enum class ControlRole : int {
  Default = 0,
  Primary,
  Secondary,
  Danger,
  Ghost,
  Link,
  Switch,
  SegmentedTab,
  CompactChoice,
  IconButton,
  StatusBadge,
  Success,
};

enum class SemanticState : int {
  Normal = 0,
  Success,
  Warning,
  Danger,
  Muted,
  Accent,
};

struct ControlMetrics {
  int height = 36;
  int radius = 9;
  int iconSize = 16;
  int hPad = 12;
  int borderWidth = 1;
  int focusWidth = 2;
  int sliderTrackHeight = 4;
  int sliderHandleSize = 16;
  int scrollBarWidth = 10;
};

struct GlassPalette {
  QColor windowRoot;
  QColor headerBar;
  QColor sidebar;
  QColor card;
  QColor banner;
  QColor toolbar;
  QColor messageBubble;
  QColor inputField;
  QColor popup;
  QColor border;
  QColor borderSubtle;
  QColor highlightInner;
  QColor scrim;
};

inline constexpr const char *kPropSurfaceRole = "cohavoraSurfaceRole";
inline constexpr const char *kPropControlRole = "cohavoraControlRole";
inline constexpr const char *kPropSizeVariant = "cohavoraSizeVariant";
inline constexpr const char *kPropTypographyRole = "cohavoraTypographyRole";
inline constexpr const char *kPropSemanticState = "cohavoraSemanticState";

struct GradientPair {
  QColor start;
  QColor end;
};

struct PreviewSwatch {
  QColor window;
  QColor surface;
  QColor accent;
  QColor border;
};

struct EffectThumbPalette {
  QColor baseA;
  QColor baseB;
  QColor primary;
  QColor secondary;
  QColor tertiary;
  QColor highlight;
  QColor star;
};

QColor avatarPaletteColor(uint32_t hash);
QColor fileExtensionBadgeColor(const QString &extUpper);
GradientPair virtualBgPresetColors(const QString &presetKey);
PreviewSwatch themePreviewSwatch(AppTheme::Theme theme);
EffectThumbPalette effectThumbPalette(AppTheme::VisualMode mode,
                                      AppTheme::Theme theme);
QColor contrastTextOn(const QColor &background);
QColor withOpacity(const QColor &base, double opacity);

ControlMetrics metricsFor(SizeVariant variant);
// Fixed discrete pixel-sized fonts; never derive via font().pointSizeF().
const QFont &fontFor(TypographyRole role);
double contrastRatio(const QColor &fg, const QColor &bg);
GlassPalette resolveGlassPalette(float bgMeanLuma = -1.f, float bgVariance = 0.f);

void setPreviewGlassOpacityDelta(int deltaPercent);
int previewGlassOpacityDelta();
void setActiveBackgroundLuminance(float meanLuma, float variance);
float activeBackgroundMeanLuma();
float activeBackgroundVariance();
void setActiveCustomGlassOverrides(const Cohavora::Effects::GlassOverrides &overrides);
void clearActiveCustomGlassOverrides();
Cohavora::Effects::GlassOverrides activeCustomGlassOverrides();

void setSurfaceRole(QWidget &widget, SurfaceRole role);
SurfaceRole surfaceRole(const QWidget &widget);

void setControlRole(QWidget &widget, ControlRole role);
ControlRole controlRole(const QWidget &widget);

void setSizeVariant(QWidget &widget, SizeVariant variant);
SizeVariant sizeVariant(const QWidget &widget);

void setTypographyRole(QWidget &widget, TypographyRole role);
TypographyRole typographyRole(const QWidget &widget);

void setSemanticState(QWidget &widget, SemanticState state);
SemanticState semanticState(const QWidget &widget);

} // namespace MeetingUI::Style
