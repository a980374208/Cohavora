// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPixmap>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace MeetingUI {

enum class VirtualBgItemKind {
    Off = 0,
    Blur = 1,
    Image = 2,
    Plugin = 3,
    AddCustom = 4,
};

struct VirtualBgItem {
    QString id;
    VirtualBgItemKind kind = VirtualBgItemKind::Off;
    QString title;
    QString imagePath;
    QString pluginId;
    QColor swatchStart;
    QColor swatchEnd;
    bool isCustom = false;
    bool available = true;
    bool selected = false;
};

class VirtualBgListModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        KindRole,
        TitleRole,
        ImagePathRole,
        PluginIdRole,
        ThumbnailRole,
        SwatchStartRole,
        SwatchEndRole,
        IsCustomRole,
        AvailableRole,
        SelectedRole,
    };

    static constexpr std::size_t kMaxThumbnailCacheEntries = 24;
    static constexpr QSize kThumbnailDecodeSize{160, 96};

    explicit VirtualBgListModel(QObject *parent = nullptr);
    ~VirtualBgListModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void resetWithDefaults(const std::vector<VirtualBgItem> &presets = {});

    // Incremental item mutations (avoid beginResetModel).
    int upsertCustomImage(const QString &filePath, const QString &title = {});
    bool removeCustomImageById(const QString &id);
    void setActivePluginEntry(const QString &pluginId, const QString &title, bool available);
    void clearActivePluginEntry();

    // Incremental selection updates.
    bool selectRow(int row);
    bool selectByMode(VirtualBgItemKind kind, const QString &imagePath = {}, const QString &pluginId = {});
    int selectedRow() const;
    const VirtualBgItem *selectedItem() const;
    const VirtualBgItem *itemAt(int row) const;
    int rowForId(const QString &id) const;

    void clearThumbnailCache();

signals:
    void selectionChanged(const VirtualBgItem &item);
    void customImageRemoved(const QString &id, const QString &filePath);

private:
    struct ThumbnailCacheSlot {
        QString key;
        QPixmap pixmap;
        std::uint64_t lastUsedTick = 0;
    };

    QPixmap resolveThumbnail(const VirtualBgItem &item) const;
    QPixmap generateSwatchPixmap(const VirtualBgItem &item) const;
    int findRowById(const QString &id) const;
    int findRowByKind(VirtualBgItemKind kind) const;
    int addActionAnchorRow() const;
    void purgeThumbnailKey(const QString &key);

    std::vector<VirtualBgItem> _items;
    mutable std::vector<ThumbnailCacheSlot> _thumbnailCache;
    mutable std::uint64_t _cacheTick = 0;
};

} // namespace MeetingUI
