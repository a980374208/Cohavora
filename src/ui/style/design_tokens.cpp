// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/style/design_tokens.h"

#include "src/ui/visual_mode.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtWidgets/QStyle>
#include <QtWidgets/QWidget>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace MeetingUI::Style {
namespace {

int g_previewGlassOpacityDelta = 0;
float g_activeBgMeanLuma = -1.f;
float g_activeBgVariance = 0.f;
Cohavora::Effects::GlassOverrides g_customGlassOverrides{};

QFont makePixelFont(int pixelSize, QFont::Weight weight) {
  QFont font;
#if defined(Q_OS_WIN)
  // Keep a single installed family on Windows; Qt 6.11 DirectWrite eagerly
  // populates system font fallbacks for multi-family lists or "sans-serif".
  font.setFamily(QStringLiteral("Microsoft YaHei"));
#else
  font.setFamily(QStringLiteral("Noto Sans CJK SC"));
  font.setFamilies({QStringLiteral("Noto Sans CJK SC"),
                    QStringLiteral("Segoe UI"),
                    QStringLiteral("sans-serif")});
#endif
  font.setPixelSize(pixelSize);
  font.setWeight(weight);
  return font;
}

double linearizeChannel(double c) {
  const double clamped = std::clamp(c, 0.0, 1.0);
  if (clamped <= 0.04045) {
    return clamped / 12.92;
  }
  return std::pow((clamped + 0.055) / 1.055, 2.4);
}

double encodeSrgbChannel(double lin) {
  const double clamped = std::clamp(lin, 0.0, 1.0);
  if (clamped <= 0.0031308) {
    return 12.92 * clamped;
  }
  return 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
}

double relativeLuminance(const QColor &color) {
  const double r = linearizeChannel(color.redF());
  const double g = linearizeChannel(color.greenF());
  const double b = linearizeChannel(color.blueF());
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

QColor grayFromLuminance(double luma) {
  const double srgb = encodeSrgbChannel(luma);
  QColor c;
  c.setRgbF(srgb, srgb, srgb, 1.0);
  return c;
}

QColor alphaBlendOver(const QColor &fg, const QColor &bg) {
  const double a = std::clamp(static_cast<double>(fg.alphaF()), 0.0, 1.0);
  const double invA = 1.0 - a;
  QColor out;
  out.setRgbF(
      std::clamp(fg.redF() * a + bg.redF() * invA, 0.0, 1.0),
      std::clamp(fg.greenF() * a + bg.greenF() * invA, 0.0, 1.0),
      std::clamp(fg.blueF() * a + bg.blueF() * invA, 0.0, 1.0),
      1.0);
  return out;
}

QColor withOpacityImpl(const QColor &base, double opacity) {
  QColor out = base;
  out.setAlphaF(std::clamp(opacity, 0.0, 1.0));
  return out;
}

template <typename EnumT>
EnumT readEnumProperty(const QWidget &widget, const char *propName,
                       EnumT fallback, int maxValidValue) {
  const QVariant value = widget.property(propName);
  if (!value.isValid()) {
    return fallback;
  }
  bool ok = false;
  const int raw = value.toInt(&ok);
  if (!ok || raw < 0 || raw > maxValidValue) {
    return fallback;
  }
  return static_cast<EnumT>(raw);
}

template <typename EnumT>
void writeEnumProperty(QWidget &widget, const char *propName, EnumT value,
                       EnumT fallback, int maxValidValue) {
  const int next = static_cast<int>(value);
  const QVariant current = widget.property(propName);
  bool ok = false;
  if (current.isValid() && current.toInt(&ok) == next && ok) {
    return;
  }
  const EnumT previous =
      readEnumProperty<EnumT>(widget, propName, fallback, maxValidValue);
  widget.setProperty(propName, next);
  if (previous != value &&
      (widget.isVisible() || widget.testAttribute(Qt::WA_WState_Polished))) {
    if (auto *style = widget.style()) {
      style->unpolish(&widget);
      style->polish(&widget);
    }
    if (widget.isVisible()) {
      widget.updateGeometry();
      widget.update();
    }
  }
}

} // namespace

ControlMetrics metricsFor(SizeVariant variant) {
  switch (variant) {
  case SizeVariant::Compact:
    return ControlMetrics{
        28,  // height
        7,   // radius
        14,  // iconSize
        8,   // hPad
        1,   // borderWidth
        2,   // focusWidth
        4,   // sliderTrackHeight
        14,  // sliderHandleSize
        8,   // scrollBarWidth
    };
  case SizeVariant::Large:
    return ControlMetrics{
        44,  // height
        11,  // radius
        20,  // iconSize
        16,  // hPad
        1,   // borderWidth
        2,   // focusWidth
        5,   // sliderTrackHeight
        18,  // sliderHandleSize
        12,  // scrollBarWidth
    };
  case SizeVariant::Normal:
  default:
    return ControlMetrics{
        36,  // height
        9,   // radius
        16,  // iconSize
        12,  // hPad
        1,   // borderWidth
        2,   // focusWidth
        4,   // sliderTrackHeight
        16,  // sliderHandleSize
        10,  // scrollBarWidth
    };
  }
}

namespace {

struct FontTokenCache {
  std::optional<std::array<QFont, 6>> fonts;
  QCoreApplication *boundApp = nullptr;
};

FontTokenCache g_fontTokenCache;

void clearFontTokenCache() {
  g_fontTokenCache.fonts.reset();
  g_fontTokenCache.boundApp = nullptr;
}

const std::array<QFont, 6> &ensureFontTokens() {
  QCoreApplication *app = QCoreApplication::instance();
  if (!g_fontTokenCache.fonts.has_value() || g_fontTokenCache.boundApp != app) {
    const QFont kCaption = makePixelFont(12, QFont::Normal);
    const QFont kBody = makePixelFont(13, QFont::Normal);
    const QFont kBodyMedium = makePixelFont(13, QFont::DemiBold);
    const QFont kSubtitle = makePixelFont(14, QFont::DemiBold);
    const QFont kTitle = makePixelFont(16, QFont::DemiBold);
    const QFont kHeadline = makePixelFont(20, QFont::Bold);
    g_fontTokenCache.fonts.emplace(std::array<QFont, 6>{
        kCaption,
        kBody,
        kBodyMedium,
        kSubtitle,
        kTitle,
        kHeadline,
    });
    if (app && g_fontTokenCache.boundApp != app) {
      // A later quit handler may need fonts again. Keep both hooks registered
      // until application teardown, when the post routine also clears any refill.
      g_fontTokenCache.boundApp = app;
      qAddPostRoutine(clearFontTokenCache);
      QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
        g_fontTokenCache.fonts.reset();
      });
    }
  }
  return *g_fontTokenCache.fonts;
}

} // namespace

const QFont &fontFor(TypographyRole role) {
  const auto &fonts = ensureFontTokens();
  switch (role) {
  case TypographyRole::Caption:
    return fonts[0];
  case TypographyRole::BodyMedium:
    return fonts[2];
  case TypographyRole::Subtitle:
    return fonts[3];
  case TypographyRole::Title:
    return fonts[4];
  case TypographyRole::Headline:
    return fonts[5];
  case TypographyRole::Body:
  default:
    return fonts[1];
  }
}

double contrastRatio(const QColor &fg, const QColor &bg) {
  const QColor effectiveBg = bg.alpha() < 255
      ? QColor::fromRgb(bg.red(), bg.green(), bg.blue())
      : bg;
  const QColor effectiveFg = fg.alpha() < 255
      ? alphaBlendOver(fg, effectiveBg)
      : fg;
  const double lFg = relativeLuminance(effectiveFg);
  const double lBg = relativeLuminance(effectiveBg);
  const double l1 = std::max(lFg, lBg);
  const double l2 = std::min(lFg, lBg);
  return (l1 + 0.05) / (l2 + 0.05);
}

GlassPalette resolveGlassPalette(float bgMeanLuma, float bgVariance) {
  const QColor baseWindow = AppTheme::color(AppTheme::ColorRole::Window);
  const QColor baseSurface = AppTheme::color(AppTheme::ColorRole::Surface);
  const QColor baseSurfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
  const QColor baseBorder = AppTheme::color(AppTheme::ColorRole::Border);
  const QColor baseText = AppTheme::color(AppTheme::ColorRole::Text);

  const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
  const bool forceOpaque =
      (AppTheme::visualMode() == AppTheme::VisualMode::Simple) ||
      AppTheme::isHighContrastActive() || !AppTheme::animationsEnabled();

  GlassPalette palette;
  palette.windowRoot = withOpacity(baseWindow, 1.0);

  if (forceOpaque) {
    palette.headerBar = withOpacity(baseSurface, 1.0);
    palette.sidebar = withOpacity(baseSurface, 1.0);
    palette.card = withOpacity(baseSurface, 1.0);
    palette.banner = withOpacity(baseSurfaceAlt, 1.0);
    palette.toolbar = withOpacity(baseSurface, 1.0);
    palette.messageBubble = withOpacity(baseSurface, 1.0);
    palette.inputField = withOpacity(baseSurface, 1.0);
    palette.popup = withOpacity(baseSurface, 1.0);
    palette.border = withOpacity(baseBorder, 1.0);
    palette.borderSubtle = withOpacity(baseBorder, 1.0);
    palette.highlightInner = QColor(0, 0, 0, 0);
    palette.scrim = QColor(0, 0, 0, 0);
    return palette;
  }

  const double delta =
      std::clamp(static_cast<double>(g_previewGlassOpacityDelta), -40.0, 40.0) /
      100.0;
  const auto adjusted = [delta](double initial, double minVal, double maxVal) {
    return std::clamp(initial + delta, minVal, maxVal);
  };

  const auto resolvedBase = [](float overrideVal, double fallback) {
    return overrideVal >= 0.f
        ? std::clamp(static_cast<double>(overrideVal), 0.0, 1.0)
        : fallback;
  };
  const double headerBase =
      resolvedBase(g_customGlassOverrides.headerOpacity, isDark ? 0.40 : 0.42);
  const double sidebarBase =
      resolvedBase(g_customGlassOverrides.sidebarOpacity, isDark ? 0.55 : 0.58);
  const double cardBase =
      resolvedBase(g_customGlassOverrides.cardOpacity, isDark ? 0.70 : 0.72);
  const double bannerBase =
      resolvedBase(g_customGlassOverrides.headerOpacity, isDark ? 0.48 : 0.52);
  const double toolbarBase =
      resolvedBase(g_customGlassOverrides.cardOpacity, isDark ? 0.70 : 0.72);
  const double bubbleBase =
      resolvedBase(g_customGlassOverrides.bubbleOpacity, isDark ? 0.80 : 0.84);
  const double inputBase =
      resolvedBase(g_customGlassOverrides.inputOpacity, isDark ? 0.84 : 0.88);
  const double popupBase =
      resolvedBase(g_customGlassOverrides.popupOpacity, 0.98);

  const double headerAlpha = adjusted(headerBase, 0.20, 0.96);
  const double sidebarAlpha = adjusted(sidebarBase, 0.25, 0.96);
  const double cardAlpha = adjusted(cardBase, 0.30, 0.96);
  const double bannerAlpha = adjusted(bannerBase, 0.25, 0.96);
  const double toolbarAlpha = adjusted(toolbarBase, 0.30, 0.96);
  const double bubbleAlpha = adjusted(bubbleBase, 0.35, 0.96);
  const double inputAlpha = adjusted(inputBase, 0.40, 0.96);
  const double popupAlpha = std::clamp(popupBase + delta * 0.25, 0.88, 0.99);

  palette.headerBar = withOpacity(baseSurface, headerAlpha);
  palette.sidebar = withOpacity(baseSurface, sidebarAlpha);
  palette.card = withOpacity(baseSurface, cardAlpha);
  palette.banner = withOpacity(baseSurfaceAlt, bannerAlpha);
  palette.toolbar = withOpacity(baseSurface, toolbarAlpha);
  palette.messageBubble = withOpacity(baseSurface, bubbleAlpha);
  palette.inputField = withOpacity(baseSurface, inputAlpha);
  palette.popup = withOpacity(baseSurface, popupAlpha);
  palette.border = withOpacity(baseBorder, isDark ? 0.85 : 0.94);
  palette.borderSubtle = withOpacity(baseBorder, isDark ? 0.58 : 0.78);
  palette.highlightInner = QColor(255, 255, 255, isDark ? 26 : 165);

  double effectiveLuma = static_cast<double>(bgMeanLuma);
  double effectiveVar = static_cast<double>(bgVariance);
  if (effectiveLuma < 0.0) {
    if (g_activeBgMeanLuma >= 0.f) {
      effectiveLuma = static_cast<double>(g_activeBgMeanLuma);
      effectiveVar = static_cast<double>(g_activeBgVariance);
    } else {
      effectiveLuma = relativeLuminance(baseWindow);
      effectiveVar = 0.0;
    }
  }
  effectiveLuma = std::clamp(effectiveLuma, 0.0, 1.0);
  effectiveVar = std::clamp(effectiveVar, 0.0, 1.0);

  const double shift = std::min(0.5, effectiveVar);
  const QColor bgDarkWorst =
      grayFromLuminance(std::max(0.0, effectiveLuma - shift));
  const QColor bgBrightWorst =
      grayFromLuminance(std::min(1.0, effectiveLuma + shift));

  const QColor scrimBase = isDark ? baseWindow : baseSurface;
  double scrimAlpha = 0.0;

  const auto solveSurfaceContrast = [&](QColor &surfaceColor) {
    double alpha = surfaceColor.alphaF();
    const double initialAlpha = alpha;
    const auto surfaceAloneContrast = [&](double sAlpha) {
      const QColor s = withOpacity(surfaceColor, sAlpha);
      return std::min(contrastRatio(baseText, alphaBlendOver(s, bgDarkWorst)),
                      contrastRatio(baseText, alphaBlendOver(s, bgBrightWorst)));
    };
    const auto compositedContrast = [&](double sAlpha, double scAlpha) {
      const QColor s = withOpacity(surfaceColor, sAlpha);
      const QColor sc = withOpacity(scrimBase, scAlpha);
      const QColor overDark = alphaBlendOver(s, alphaBlendOver(sc, bgDarkWorst));
      const QColor overBright =
          alphaBlendOver(s, alphaBlendOver(sc, bgBrightWorst));
      return std::min(contrastRatio(baseText, overDark),
                      contrastRatio(baseText, overBright));
    };

    if (surfaceAloneContrast(alpha) >= 4.5) {
      return;
    }

    while (alpha < 0.96 && surfaceAloneContrast(alpha) < 4.5) {
      alpha = std::min(0.96, alpha + 0.02);
    }
    if (alpha > initialAlpha) {
      scrimAlpha = std::max(scrimAlpha, std::min(0.45, (alpha - initialAlpha) * 0.5));
    }
    while (scrimAlpha < 0.85 && compositedContrast(alpha, scrimAlpha) < 4.5) {
      scrimAlpha = std::min(0.85, scrimAlpha + 0.04);
    }
    surfaceColor.setAlphaF(alpha);
  };

  solveSurfaceContrast(palette.card);
  solveSurfaceContrast(palette.headerBar);
  solveSurfaceContrast(palette.sidebar);
  solveSurfaceContrast(palette.messageBubble);
  solveSurfaceContrast(palette.inputField);
  solveSurfaceContrast(palette.toolbar);
  solveSurfaceContrast(palette.banner);

  palette.scrim = withOpacity(scrimBase, scrimAlpha);
  return palette;
}

void setPreviewGlassOpacityDelta(int deltaPercent) {
  g_previewGlassOpacityDelta = std::clamp(deltaPercent, -100, 100);
}

int previewGlassOpacityDelta() {
  return g_previewGlassOpacityDelta;
}

void setActiveBackgroundLuminance(float meanLuma, float variance) {
  g_activeBgMeanLuma =
      (meanLuma < 0.f) ? -1.f : std::clamp(meanLuma, 0.0f, 1.0f);
  g_activeBgVariance = std::max(0.0f, variance);
}

float activeBackgroundMeanLuma() {
  return g_activeBgMeanLuma;
}

float activeBackgroundVariance() {
  return g_activeBgVariance;
}

void setActiveCustomGlassOverrides(
    const Cohavora::Effects::GlassOverrides &overrides) {
  auto clampOpt = [](float v) {
    return (v < 0.f) ? -1.f : std::clamp(v, 0.0f, 1.0f);
  };
  g_customGlassOverrides.headerOpacity = clampOpt(overrides.headerOpacity);
  g_customGlassOverrides.sidebarOpacity = clampOpt(overrides.sidebarOpacity);
  g_customGlassOverrides.cardOpacity = clampOpt(overrides.cardOpacity);
  g_customGlassOverrides.bubbleOpacity = clampOpt(overrides.bubbleOpacity);
  g_customGlassOverrides.inputOpacity = clampOpt(overrides.inputOpacity);
  g_customGlassOverrides.popupOpacity = clampOpt(overrides.popupOpacity);
}

void clearActiveCustomGlassOverrides() {
  g_customGlassOverrides = Cohavora::Effects::GlassOverrides{};
}

Cohavora::Effects::GlassOverrides activeCustomGlassOverrides() {
  return g_customGlassOverrides;
}

void setSurfaceRole(QWidget &widget, SurfaceRole role) {
  writeEnumProperty(widget, kPropSurfaceRole, role, SurfaceRole::None,
                    static_cast<int>(SurfaceRole::MediaCanvasExcluded));
}

SurfaceRole surfaceRole(const QWidget &widget) {
  return readEnumProperty(widget, kPropSurfaceRole, SurfaceRole::None,
                          static_cast<int>(SurfaceRole::MediaCanvasExcluded));
}

void setControlRole(QWidget &widget, ControlRole role) {
  writeEnumProperty(widget, kPropControlRole, role, ControlRole::Default,
                    static_cast<int>(ControlRole::Success));
}

ControlRole controlRole(const QWidget &widget) {
  return readEnumProperty(widget, kPropControlRole, ControlRole::Default,
                          static_cast<int>(ControlRole::Success));
}

void setSizeVariant(QWidget &widget, SizeVariant variant) {
  writeEnumProperty(widget, kPropSizeVariant, variant, SizeVariant::Normal,
                    static_cast<int>(SizeVariant::Large));
}

SizeVariant sizeVariant(const QWidget &widget) {
  return readEnumProperty(widget, kPropSizeVariant, SizeVariant::Normal,
                          static_cast<int>(SizeVariant::Large));
}

void setTypographyRole(QWidget &widget, TypographyRole role) {
  writeEnumProperty(widget, kPropTypographyRole, role, TypographyRole::Body,
                    static_cast<int>(TypographyRole::Headline));
}

TypographyRole typographyRole(const QWidget &widget) {
  return readEnumProperty(widget, kPropTypographyRole, TypographyRole::Body,
                          static_cast<int>(TypographyRole::Headline));
}

void setSemanticState(QWidget &widget, SemanticState state) {
  writeEnumProperty(widget, kPropSemanticState, state, SemanticState::Normal,
                    static_cast<int>(SemanticState::Accent));
}

SemanticState semanticState(const QWidget &widget) {
  return readEnumProperty(widget, kPropSemanticState, SemanticState::Normal,
                          static_cast<int>(SemanticState::Accent));
}

QColor avatarPaletteColor(uint32_t hash) {
  static constexpr std::array<QRgb, 8> kAvatarPalette = {
      0xFF4F46E5u, 0xFF059669u, 0xFFD97706u, 0xFFDC2626u,
      0xFF7C3AEDu, 0xFF0891B2u, 0xFFDB2777u, 0xFF2563EBu,
  };
  return QColor::fromRgb(kAvatarPalette[hash % kAvatarPalette.size()]);
}

QColor fileExtensionBadgeColor(const QString &extUpper) {
  if (extUpper == QLatin1String("PDF"))
    return QColor::fromRgb(0xFFDC2626u);
  if (extUpper == QLatin1String("DOC") || extUpper == QLatin1String("DOCX"))
    return QColor::fromRgb(0xFF2563EBu);
  if (extUpper == QLatin1String("XLS") || extUpper == QLatin1String("XLSX"))
    return QColor::fromRgb(0xFF059669u);
  return QColor::fromRgb(0xFFD97706u);
}

GradientPair virtualBgPresetColors(const QString &presetKey) {
  const QString key = presetKey.trimmed().toLower();
  if (key == QLatin1String("ocean") || key == QLatin1String("studio")) {
    return {QColor::fromRgb(0xFF234E70u), QColor::fromRgb(0xFF4C86B5u)};
  }
  if (key == QLatin1String("sunset") || key == QLatin1String("warm")) {
    return {QColor::fromRgb(0xFF6A4C3Bu), QColor::fromRgb(0xFFC28E6Bu)};
  }
  if (key == QLatin1String("forest") || key == QLatin1String("nature")) {
    return {QColor::fromRgb(0xFF1D5B4Fu), QColor::fromRgb(0xFF56AB91u)};
  }
  if (key == QLatin1String("aurora") || key == QLatin1String("indigo")) {
    return {QColor::fromRgb(0xFF2D3A5Cu), QColor::fromRgb(0xFF4F6399u)};
  }
  if (key == QLatin1String("slate") || key == QLatin1String("minimal")) {
    return {QColor::fromRgb(0xFF354759u), QColor::fromRgb(0xFF617992u)};
  }
  return {QColor::fromRgb(0xFF2C3E50u), QColor::fromRgb(0xFF4CA1AFu)};
}

PreviewSwatch themePreviewSwatch(AppTheme::Theme theme) {
  switch (theme) {
  case AppTheme::Theme::Dark:
    return {QColor::fromRgb(0xFF171A20u), QColor::fromRgb(0xFF242831u),
            QColor::fromRgb(0xFF65B5FFu), QColor::fromRgb(0xFF454F60u)};
  case AppTheme::Theme::Teal:
    return {QColor::fromRgb(0xFFEAF4F0u), QColor::fromRgb(0xFFFBFFFDu),
            QColor::fromRgb(0xFF087F65u), QColor::fromRgb(0xFFBBD2C7u)};
  case AppTheme::Theme::Light:
  case AppTheme::Theme::System:
  default:
    return {QColor::fromRgb(0xFFF5F7FAu), QColor::fromRgb(0xFFFFFFFFu),
            QColor::fromRgb(0xFF0969DAu), QColor::fromRgb(0xFFDFE3E8u)};
  }
}

EffectThumbPalette effectThumbPalette(AppTheme::VisualMode mode,
                                      AppTheme::Theme theme) {
  const bool dark = theme == AppTheme::Theme::Dark;
  const bool teal = theme == AppTheme::Theme::Teal;
  const QColor darkStar = QColor::fromRgb(0xFFEDFFFFu);
  switch (mode) {
  case AppTheme::VisualMode::Nebula:
    if (dark) {
      return {QColor::fromRgb(0xFF171A20u), QColor::fromRgb(0xFF121820u),
              QColor::fromRgb(0xFF65B5FFu), QColor::fromRgb(0xFF6CE6F9u),
              QColor(), QColor(), darkStar};
    }
    if (teal) {
      return {QColor::fromRgb(0xFFEAF4F0u), QColor::fromRgb(0xFFD4EFE7u),
              QColor::fromRgb(0xFF087F65u), QColor::fromRgb(0xFF1EBFBDu),
              QColor(), QColor(), QColor()};
    }
    return {QColor::fromRgb(0xFFF5F7FAu), QColor::fromRgb(0xFFE5F1FFu),
            QColor::fromRgb(0xFF0969DAu), QColor::fromRgb(0xFF40BDE9u),
            QColor(), QColor(), QColor()};
  case AppTheme::VisualMode::Tide:
    if (dark) {
      return {QColor::fromRgb(0xFF041120u), QColor::fromRgb(0xFF041120u),
              QColor::fromRgb(0xFF73CFFFu), QColor::fromRgb(0xFFA5ABFFu),
              QColor::fromRgb(0xFFFFD3A0u), QColor::fromRgb(0xFFDEFFFFu),
              darkStar};
    }
    if (teal) {
      return {QColor::fromRgb(0xFFEDF9F4u), QColor::fromRgb(0xFFEDF9F4u),
              QColor::fromRgb(0xFF009387u), QColor::fromRgb(0xFF3C98A0u),
              QColor::fromRgb(0xFFCD9332u), QColor::fromRgb(0xFF198361u),
              QColor()};
    }
    return {QColor::fromRgb(0xFFEFF6FFu), QColor::fromRgb(0xFFEFF6FFu),
            QColor::fromRgb(0xFF1769CDu), QColor::fromRgb(0xFF7568CFu),
            QColor::fromRgb(0xFFD18A40u), QColor::fromRgb(0xFF098ECBu),
            QColor()};
  case AppTheme::VisualMode::Aurora:
    if (dark) {
      return {QColor::fromRgb(0xFF061934u), QColor::fromRgb(0xFF061934u),
              QColor::fromRgb(0xFF33F5C7u), QColor::fromRgb(0xFF388CFFu),
              QColor::fromRgb(0xFFC88AFFu), QColor(), darkStar};
    }
    if (teal) {
      return {QColor::fromRgb(0xFFEDF9EFu), QColor::fromRgb(0xFFEDF9EFu),
              QColor::fromRgb(0xFF009375u), QColor::fromRgb(0xFF43ABBAu),
              QColor::fromRgb(0xFFDA9935u), QColor(), QColor()};
    }
    return {QColor::fromRgb(0xFFF1F7FFu), QColor::fromRgb(0xFFF1F7FFu),
            QColor::fromRgb(0xFF197DDDu), QColor::fromRgb(0xFF8769DBu),
            QColor::fromRgb(0xFFEE9160u), QColor(), QColor()};
  case AppTheme::VisualMode::Bokeh:
    if (dark) {
      return {QColor::fromRgb(0xFF201633u), QColor::fromRgb(0xFF201633u),
              QColor::fromRgb(0xFFFF947Cu), QColor::fromRgb(0xFF9881FFu),
              QColor::fromRgb(0xFF56D4F5u), QColor(), darkStar};
    }
    if (teal) {
      return {QColor::fromRgb(0xFFEEF9F5u), QColor::fromRgb(0xFFEEF9F5u),
              QColor::fromRgb(0xFF009375u), QColor::fromRgb(0xFF43ABBAu),
              QColor::fromRgb(0xFFDA9935u), QColor(), QColor()};
    }
    return {QColor::fromRgb(0xFFF5F4FFu), QColor::fromRgb(0xFFF5F4FFu),
            QColor::fromRgb(0xFF197DDDu), QColor::fromRgb(0xFF8769DBu),
            QColor::fromRgb(0xFFEE9160u), QColor(), QColor()};
  case AppTheme::VisualMode::Contours:
    if (dark) {
      return {QColor::fromRgb(0xFF06252Eu), QColor::fromRgb(0xFF06252Eu),
              QColor::fromRgb(0xFF28D2BDu), QColor::fromRgb(0xFF84CDD9u),
              QColor::fromRgb(0xFFF7CA84u), QColor(), darkStar};
    }
    if (teal) {
      return {QColor::fromRgb(0xFFEAF6F2u), QColor::fromRgb(0xFFEAF6F2u),
              QColor::fromRgb(0xFF009375u), QColor::fromRgb(0xFF43ABBAu),
              QColor::fromRgb(0xFFDA9935u), QColor(), QColor()};
    }
    return {QColor::fromRgb(0xFFEFF7FAu), QColor::fromRgb(0xFFEFF7FAu),
            QColor::fromRgb(0xFF197DDDu), QColor::fromRgb(0xFF8769DBu),
            QColor::fromRgb(0xFFEE9160u), QColor(), QColor()};
  default: {
    const PreviewSwatch s = themePreviewSwatch(theme);
    return {s.window, s.surface, s.accent, s.border, s.accent, s.accent,
            dark ? darkStar : s.accent};
  }
  }
}

QColor withOpacity(const QColor &base, double opacity) {
  return withOpacityImpl(base, opacity);
}

QColor contrastTextOn(const QColor &background) {
  const double lBg = relativeLuminance(background);
  const QColor white(Qt::white);
  const QColor black(0x18, 0x1B, 0x20);
  const double whiteRatio = (1.0 + 0.05) / (lBg + 0.05);
  const double blackRatio = (lBg + 0.05) / (relativeLuminance(black) + 0.05);
  return whiteRatio >= blackRatio ? white : black;
}

} // namespace MeetingUI::Style
