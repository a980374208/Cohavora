// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/visual_mode.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPixmap>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Cohavora::Effects {
struct ThemePackage;
}

namespace MeetingUI {

struct ThemeGalleryEntry {
  AppTheme::VisualMode mode = AppTheme::VisualMode::Nebula;
  QString id;
  QString title;
  QString subtitle;
  bool isCustom = false;
  bool isAction = false;
};

class ThemeGalleryModel final : public QAbstractListModel {
  Q_OBJECT
public:
  enum Roles {
    ModeRole = Qt::UserRole + 1,
    IdRole,
    SubtitleRole,
    IsCustomRole,
    IsActionRole,
    ActiveRole,
    ThumbnailRole,
    HasCustomPackageRole,
    CustomBackgroundColorRole,
    CustomAccentColorRole,
  };

  explicit ThemeGalleryModel(QObject *parent = nullptr);
  ~ThemeGalleryModel() override;

  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex &index) const override;

  void rebuild();
  void refreshActiveMode();
  int rowForMode(AppTheme::VisualMode mode) const;
  AppTheme::VisualMode modeAt(int row) const;

private:
  void syncCustomPosterThumbnail();

  std::vector<ThemeGalleryEntry> entries_;
  QPixmap customPosterPixmap_;
  std::weak_ptr<const Cohavora::Effects::ThemePackage> cachedPkgWeak_;
  std::array<uint8_t, 32> cachedPkgSha256_{};
  size_t cachedPosterBytes_ = 0;
  bool hasCachedPackageMeta_ = false;
  QColor cachedCustomBgColor_;
  QColor cachedCustomAccentColor_;
};

} // namespace MeetingUI
