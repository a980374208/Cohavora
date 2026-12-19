// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/theme_gallery_model.h"

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/visual_effects/theme_package.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QImage>

namespace MeetingUI {

namespace {

constexpr int kPosterThumbMaxW = 256;
constexpr int kPosterThumbMaxH = 144;

QString customModeTitle() {
  if (AppTheme::hasSavedCustomTheme()) {
    const QString name = AppTheme::customThemeDisplayName().trimmed();
    if (!name.isEmpty()) {
      return name;
    }
  }
  return QCoreApplication::translate("MeetingUI", "Custom");
}

QString customModeSubtitle() {
  if (AppTheme::hasSavedCustomTheme()) {
    return QCoreApplication::translate("MeetingUI", "Custom theme package");
  }
  return QCoreApplication::translate("MeetingUI", "Import or wallpaper");
}

} // namespace

ThemeGalleryModel::ThemeGalleryModel(QObject *parent)
    : QAbstractListModel(parent) {
  rebuild();
}

ThemeGalleryModel::~ThemeGalleryModel() = default;

int ThemeGalleryModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(entries_.size());
}

Qt::ItemFlags ThemeGalleryModel::flags(const QModelIndex &index) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= static_cast<int>(entries_.size())) {
    return Qt::NoItemFlags;
  }
  return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant ThemeGalleryModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= static_cast<int>(entries_.size())) {
    return {};
  }
  const auto &e = entries_[static_cast<size_t>(index.row())];
  const bool active = e.mode == AppTheme::visualMode();
  switch (role) {
  case Qt::DisplayRole:
  case Qt::AccessibleTextRole:
    return e.title;
  case Qt::AccessibleDescriptionRole:
    return active
        ? QStringLiteral("%1, %2").arg(
              e.subtitle, QCoreApplication::translate("MeetingUI", "Selected"))
        : e.subtitle;
  case Qt::ToolTipRole:
    return e.subtitle.isEmpty()
        ? e.title
        : QStringLiteral("%1 — %2").arg(e.title, e.subtitle);
  case ModeRole:
    return static_cast<int>(e.mode);
  case IdRole:
    return e.id;
  case SubtitleRole:
    return e.subtitle;
  case IsCustomRole:
    return e.isCustom;
  case IsActionRole:
    return e.isAction;
  case ActiveRole:
    return active;
  case ThumbnailRole:
    if (e.isCustom && !customPosterPixmap_.isNull()) {
      return customPosterPixmap_;
    }
    return {};
  case HasCustomPackageRole:
    return e.isCustom && AppTheme::hasSavedCustomTheme();
  case CustomBackgroundColorRole:
    if (e.isCustom && cachedCustomBgColor_.isValid()) {
      return cachedCustomBgColor_;
    }
    return {};
  case CustomAccentColorRole:
    if (e.isCustom && cachedCustomAccentColor_.isValid()) {
      return cachedCustomAccentColor_;
    }
    return {};
  default:
    return {};
  }
}

void ThemeGalleryModel::rebuild() {
  beginResetModel();
  syncCustomPosterThumbnail();
  entries_ = {
      {AppTheme::VisualMode::Simple,
       QStringLiteral("simple"),
       QCoreApplication::translate("MeetingUI", "Simple"),
       QCoreApplication::translate("MeetingUI", "Clean solid tint"),
       false,
       false},
      {AppTheme::VisualMode::Nebula,
       QStringLiteral("nebula"),
       QCoreApplication::translate("MeetingUI", "Nebula"),
       QCoreApplication::translate("MeetingUI", "Soft luminous mist"),
       false,
       false},
      {AppTheme::VisualMode::Tide,
       QStringLiteral("tide"),
       QCoreApplication::translate("MeetingUI", "Tide"),
       QCoreApplication::translate("MeetingUI", "Diagonal starlight stream"),
       false,
       false},
      {AppTheme::VisualMode::Aurora,
       QStringLiteral("aurora"),
       QCoreApplication::translate("MeetingUI", "Aurora"),
       QCoreApplication::translate("MeetingUI", "Polar curtain glow"),
       false,
       false},
      {AppTheme::VisualMode::Orbit,
       QStringLiteral("orbit"),
       QCoreApplication::translate("MeetingUI", "Orbit"),
       QCoreApplication::translate("MeetingUI", "Layered glass rings"),
       false,
       false},
      {AppTheme::VisualMode::Bokeh,
       QStringLiteral("bokeh"),
       QCoreApplication::translate("MeetingUI", "Bokeh"),
       QCoreApplication::translate("MeetingUI", "Soft optical bokeh discs"),
       false,
       false},
      {AppTheme::VisualMode::Contours,
       QStringLiteral("contours"),
       QCoreApplication::translate("MeetingUI", "Contours"),
       QCoreApplication::translate("MeetingUI", "Topographic ridge lines"),
       false,
       false},
      {AppTheme::VisualMode::Custom,
       QStringLiteral("custom"),
       customModeTitle(),
       customModeSubtitle(),
       true,
       false},
  };
  endResetModel();
}

void ThemeGalleryModel::refreshActiveMode() {
  syncCustomPosterThumbnail();
  if (entries_.empty()) {
    rebuild();
    return;
  }
  const int customRow = rowForMode(AppTheme::VisualMode::Custom);
  if (customRow >= 0) {
    auto &customEntry = entries_[static_cast<size_t>(customRow)];
    customEntry.title = customModeTitle();
    customEntry.subtitle = customModeSubtitle();
  }
  emit dataChanged(
      index(0, 0),
      index(static_cast<int>(entries_.size()) - 1, 0),
      {Qt::DisplayRole,
       Qt::AccessibleTextRole,
       Qt::AccessibleDescriptionRole,
       Qt::ToolTipRole,
       SubtitleRole,
       ActiveRole,
       ThumbnailRole,
       HasCustomPackageRole,
       CustomBackgroundColorRole,
       CustomAccentColorRole});
}

int ThemeGalleryModel::rowForMode(AppTheme::VisualMode mode) const {
  for (size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].mode == mode) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

AppTheme::VisualMode ThemeGalleryModel::modeAt(int row) const {
  if (row < 0 || row >= static_cast<int>(entries_.size())) {
    return AppTheme::VisualMode::Nebula;
  }
  return entries_[static_cast<size_t>(row)].mode;
}

void ThemeGalleryModel::syncCustomPosterThumbnail() {
  if (!AppTheme::hasSavedCustomTheme()) {
    customPosterPixmap_ = QPixmap();
    cachedPkgWeak_.reset();
    cachedPkgSha256_.fill(0);
    cachedPosterBytes_ = 0;
    hasCachedPackageMeta_ = false;
    cachedCustomBgColor_ = QColor();
    cachedCustomAccentColor_ = QColor();
    return;
  }

  const auto pkg = AppTheme::activeThemePackage();
  if (!pkg) {
    // Active mode is currently non-Custom while a saved package still exists;
    // preserve any already decoded bounded thumbnail until cleared or replaced.
    return;
  }

  const std::vector<uint8_t> &webpBytes =
      !pkg->posterWebp.empty() ? pkg->posterWebp : pkg->bgDesktopWebp;
  if (hasCachedPackageMeta_ && cachedPkgWeak_.lock().get() == pkg.get() &&
      cachedPkgSha256_ == pkg->sha256 &&
      cachedPosterBytes_ == webpBytes.size()) {
    return;
  }

  cachedPkgWeak_ = pkg;
  cachedPkgSha256_ = pkg->sha256;
  cachedPosterBytes_ = webpBytes.size();
  hasCachedPackageMeta_ = true;

  cachedCustomBgColor_ = QColor::fromRgb(pkg->backgroundRgb);
  cachedCustomBgColor_.setAlpha(255);
  cachedCustomAccentColor_ = Style::themePreviewSwatch(AppTheme::effectiveTheme()).accent;
  for (const auto &layer : pkg->layers) {
    const uint32_t c = layer.colorStart != 0u ? layer.colorStart : layer.colorEnd;
    if (c != 0u) {
      cachedCustomAccentColor_ = QColor::fromRgb(c);
      cachedCustomAccentColor_.setAlpha(255);
      break;
    }
  }

  customPosterPixmap_ = QPixmap();
  if (!webpBytes.empty()) {
    std::vector<uint8_t> rgba;
    int outW = 0;
    int outH = 0;
    if (Cohavora::Effects::decodeWebpToRgbaBounded(
            webpBytes.data(),
            webpBytes.size(),
            kPosterThumbMaxW,
            kPosterThumbMaxH,
            rgba,
            outW,
            outH) &&
        outW > 0 && outH > 0 &&
        rgba.size() >= static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4u) {
      const QImage decoded(
          rgba.data(), outW, outH, outW * 4, QImage::Format_RGBA8888);
      customPosterPixmap_ = QPixmap::fromImage(decoded);
    }
    // Immediately free decoded CPU RGBA bytes after QPixmap upload.
    std::vector<uint8_t>{}.swap(rgba);
  }
}

} // namespace MeetingUI
