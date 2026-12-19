// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/virtual_bg_list_model.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>

#include <algorithm>
#include <utility>

namespace MeetingUI {
namespace {

QString makeCustomImageId(const QString &filePath) {
    return QStringLiteral("custom:") + filePath;
}

std::vector<VirtualBgItem> builtinDefaultPresets() {
    const auto studio = MeetingUI::Style::virtualBgPresetColors(QStringLiteral("studio"));
    const auto warm = MeetingUI::Style::virtualBgPresetColors(QStringLiteral("warm"));
    const auto nature = MeetingUI::Style::virtualBgPresetColors(QStringLiteral("nature"));
    return {
        VirtualBgItem{
            QStringLiteral("preset:studio_blue"),
            VirtualBgItemKind::Image,
            QCoreApplication::translate("MeetingUI", "Soft Studio"),
            QStringLiteral("preset://studio_blue"),
            {},
            studio.start,
            studio.end,
            false,
            true,
            false,
        },
        VirtualBgItem{
            QStringLiteral("preset:warm_office"),
            VirtualBgItemKind::Image,
            QCoreApplication::translate("MeetingUI", "Warm Office"),
            QStringLiteral("preset://warm_office"),
            {},
            warm.start,
            warm.end,
            false,
            true,
            false,
        },
        VirtualBgItem{
            QStringLiteral("preset:mint_glass"),
            VirtualBgItemKind::Image,
            QCoreApplication::translate("MeetingUI", "Mint Glass"),
            QStringLiteral("preset://mint_glass"),
            {},
            nature.start,
            nature.end,
            false,
            true,
            false,
        },
    };
}

} // namespace

VirtualBgListModel::VirtualBgListModel(QObject *parent)
    : QAbstractListModel(parent) {
    _thumbnailCache.reserve(kMaxThumbnailCacheEntries);
    if (auto *app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, &VirtualBgListModel::clearThumbnailCache);
    }
    resetWithDefaults();
}

VirtualBgListModel::~VirtualBgListModel() {
    clearThumbnailCache();
}

int VirtualBgListModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(_items.size());
}

QVariant VirtualBgListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return {};
    }
    const auto &item = _items[static_cast<std::size_t>(index.row())];
    switch (role) {
        case Qt::DisplayRole:
        case TitleRole:
            return item.title;
        case Qt::ToolTipRole:
            return item.imagePath.isEmpty() ? item.title : item.imagePath;
        case IdRole:
            return item.id;
        case KindRole:
            return static_cast<int>(item.kind);
        case ImagePathRole:
            return item.imagePath;
        case PluginIdRole:
            return item.pluginId;
        case ThumbnailRole:
            return resolveThumbnail(item);
        case SwatchStartRole:
            return item.swatchStart;
        case SwatchEndRole:
            return item.swatchEnd;
        case IsCustomRole:
            return item.isCustom;
        case AvailableRole:
            return item.available;
        case SelectedRole:
            return item.selected;
        default:
            return {};
    }
}

bool VirtualBgListModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return false;
    }
    if (role == SelectedRole && value.toBool()) {
        return selectRow(index.row());
    }
    return false;
}

Qt::ItemFlags VirtualBgListModel::flags(const QModelIndex &index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return Qt::NoItemFlags;
    }
    const auto &item = _items[static_cast<std::size_t>(index.row())];
    if (!item.available) {
        return Qt::ItemIsEnabled;
    }
    if (item.kind == VirtualBgItemKind::AddCustom) {
        return Qt::ItemIsEnabled;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

void VirtualBgListModel::resetWithDefaults(const std::vector<VirtualBgItem> &presets) {
    beginResetModel();
    clearThumbnailCache();
    _items.clear();

    _items.push_back(VirtualBgItem{
        QStringLiteral("off"),
        VirtualBgItemKind::Off,
        QCoreApplication::translate("MeetingUI", "None"),
        {},
        {},
        {},
        {},
        false,
        true,
        true,
    });
    const auto blurColors = MeetingUI::Style::virtualBgPresetColors(QStringLiteral("slate"));
    _items.push_back(VirtualBgItem{
        QStringLiteral("blur"),
        VirtualBgItemKind::Blur,
        QCoreApplication::translate("MeetingUI", "Blur"),
        {},
        {},
        blurColors.start,
        blurColors.end,
        false,
        true,
        false,
    });

    const auto sourcePresets = presets.empty() ? builtinDefaultPresets() : presets;
    for (const auto &preset : sourcePresets) {
        VirtualBgItem copy = preset;
        if (copy.id.isEmpty()) {
            copy.id = QStringLiteral("preset:") + copy.imagePath;
        }
        copy.selected = false;
        _items.push_back(std::move(copy));
    }

    _items.push_back(VirtualBgItem{
        QStringLiteral("action:add_custom"),
        VirtualBgItemKind::AddCustom,
        QCoreApplication::translate("MeetingUI", "Add Image"),
        {},
        {},
        {},
        {},
        false,
        true,
        false,
    });
    endResetModel();
}

int VirtualBgListModel::upsertCustomImage(const QString &filePath, const QString &title) {
    const QString trimmed = filePath.trimmed();
    if (trimmed.isEmpty()) {
        return -1;
    }
    const QString id = makeCustomImageId(trimmed);
    const QFileInfo fi(trimmed);
    const QString resolvedTitle = !title.trimmed().isEmpty()
        ? title.trimmed()
        : (!fi.completeBaseName().isEmpty()
               ? fi.completeBaseName()
               : QCoreApplication::translate("MeetingUI", "Custom"));

    const int existing = findRowById(id);
    if (existing >= 0) {
        auto &entry = _items[static_cast<std::size_t>(existing)];
        entry.title = resolvedTitle;
        entry.imagePath = trimmed;
        entry.available = true;
        purgeThumbnailKey(id);
        const QModelIndex idx = index(existing, 0);
        emit dataChanged(idx, idx, {TitleRole, ImagePathRole, ThumbnailRole, AvailableRole});
        return existing;
    }

    int insertRow = addActionAnchorRow();
    if (insertRow < 0) {
        insertRow = static_cast<int>(_items.size());
    }
    VirtualBgItem item;
    item.id = id;
    item.kind = VirtualBgItemKind::Image;
    item.title = resolvedTitle;
    item.imagePath = trimmed;
    item.isCustom = true;
    item.available = true;
    item.selected = false;

    beginInsertRows(QModelIndex(), insertRow, insertRow);
    _items.insert(_items.begin() + insertRow, std::move(item));
    endInsertRows();
    return insertRow;
}

bool VirtualBgListModel::removeCustomImageById(const QString &id) {
    const int row = findRowById(id);
    if (row < 0) {
        return false;
    }
    const auto &target = _items[static_cast<std::size_t>(row)];
    if (!target.isCustom) {
        return false;
    }
    const bool wasSelected = target.selected;
    const QString removedPath = target.imagePath;

    beginRemoveRows(QModelIndex(), row, row);
    _items.erase(_items.begin() + row);
    endRemoveRows();

    purgeThumbnailKey(id);
    emit customImageRemoved(id, removedPath);

    if (wasSelected && !_items.empty()) {
        selectRow(0);
    }
    return true;
}

void VirtualBgListModel::setActivePluginEntry(const QString &pluginId, const QString &title, bool available) {
    const QString trimmedId = pluginId.trimmed();
    if (trimmedId.isEmpty()) {
        clearActivePluginEntry();
        return;
    }
    const QString displayTitle = title.trimmed().isEmpty() ? trimmedId : title.trimmed();
    const int existingRow = findRowByKind(VirtualBgItemKind::Plugin);
    if (existingRow >= 0) {
        auto &entry = _items[static_cast<std::size_t>(existingRow)];
        const bool changed = entry.pluginId != trimmedId ||
                             entry.title != displayTitle ||
                             entry.available != available;
        entry.pluginId = trimmedId;
        entry.title = displayTitle;
        entry.available = available;
        if (changed) {
            const QModelIndex idx = index(existingRow, 0);
            emit dataChanged(idx, idx, {PluginIdRole, TitleRole, AvailableRole, Qt::DisplayRole});
        }
        return;
    }

    int insertRow = addActionAnchorRow();
    if (insertRow < 0) {
        insertRow = static_cast<int>(_items.size());
    }
    VirtualBgItem pluginItem;
    pluginItem.id = QStringLiteral("plugin:active");
    pluginItem.kind = VirtualBgItemKind::Plugin;
    pluginItem.title = displayTitle;
    pluginItem.pluginId = trimmedId;
    const auto pluginColors = MeetingUI::Style::virtualBgPresetColors(QStringLiteral("aurora"));
    pluginItem.swatchStart = pluginColors.start;
    pluginItem.swatchEnd = pluginColors.end;
    pluginItem.available = available;
    pluginItem.selected = false;

    beginInsertRows(QModelIndex(), insertRow, insertRow);
    _items.insert(_items.begin() + insertRow, std::move(pluginItem));
    endInsertRows();
}

void VirtualBgListModel::clearActivePluginEntry() {
    const int row = findRowByKind(VirtualBgItemKind::Plugin);
    if (row < 0) {
        return;
    }
    const bool wasSelected = _items[static_cast<std::size_t>(row)].selected;
    beginRemoveRows(QModelIndex(), row, row);
    _items.erase(_items.begin() + row);
    endRemoveRows();
    if (wasSelected && !_items.empty()) {
        selectRow(0);
    }
}

bool VirtualBgListModel::selectRow(int row) {
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    const auto &target = _items[static_cast<std::size_t>(row)];
    if (!target.available || target.kind == VirtualBgItemKind::AddCustom) {
        return false;
    }
    const int prevRow = selectedRow();
    if (prevRow == row) {
        return true;
    }
    if (prevRow >= 0) {
        _items[static_cast<std::size_t>(prevRow)].selected = false;
        const QModelIndex prevIdx = index(prevRow, 0);
        emit dataChanged(prevIdx, prevIdx, {SelectedRole});
    }
    _items[static_cast<std::size_t>(row)].selected = true;
    const QModelIndex nextIdx = index(row, 0);
    emit dataChanged(nextIdx, nextIdx, {SelectedRole});
    emit selectionChanged(_items[static_cast<std::size_t>(row)]);
    return true;
}

bool VirtualBgListModel::selectByMode(
    VirtualBgItemKind kind,
    const QString &imagePath,
    const QString &pluginId) {
    if (kind == VirtualBgItemKind::Image) {
        const QString trimmed = imagePath.trimmed();
        for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
            const auto &item = _items[static_cast<std::size_t>(i)];
            if (item.kind == VirtualBgItemKind::Image && item.imagePath == trimmed) {
                return selectRow(i);
            }
        }
        if (!trimmed.isEmpty() && !trimmed.startsWith(QStringLiteral("preset://"))) {
            const int row = upsertCustomImage(trimmed);
            if (row >= 0) {
                return selectRow(row);
            }
        }
        return false;
    }

    if (kind == VirtualBgItemKind::Plugin) {
        if (!pluginId.trimmed().isEmpty()) {
            setActivePluginEntry(pluginId, pluginId, true);
        }
        const int row = findRowByKind(VirtualBgItemKind::Plugin);
        return row >= 0 && selectRow(row);
    }

    const int row = findRowByKind(kind);
    return row >= 0 && selectRow(row);
}

int VirtualBgListModel::selectedRow() const {
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        if (_items[static_cast<std::size_t>(i)].selected) {
            return i;
        }
    }
    return -1;
}

const VirtualBgItem *VirtualBgListModel::selectedItem() const {
    const int row = selectedRow();
    return itemAt(row);
}

const VirtualBgItem *VirtualBgListModel::itemAt(int row) const {
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return nullptr;
    }
    return &_items[static_cast<std::size_t>(row)];
}

int VirtualBgListModel::rowForId(const QString &id) const {
    return findRowById(id);
}

void VirtualBgListModel::clearThumbnailCache() {
    std::vector<ThumbnailCacheSlot>{}.swap(_thumbnailCache);
    _cacheTick = 0;
}

QPixmap VirtualBgListModel::resolveThumbnail(const VirtualBgItem &item) const {
    if (item.kind != VirtualBgItemKind::Image) {
        return {};
    }

    const QString cacheKey = item.id + QLatin1Char('|') + item.imagePath;
    for (auto &slot : _thumbnailCache) {
        if (slot.key == cacheKey) {
            slot.lastUsedTick = ++_cacheTick;
            return slot.pixmap;
        }
    }

    QPixmap pix;
    if (!item.imagePath.isEmpty() && !item.imagePath.startsWith(QStringLiteral("preset://"))) {
        QImageReader reader(item.imagePath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && !orig.isEmpty()) {
            const QSize scaled = orig.scaled(kThumbnailDecodeSize, Qt::KeepAspectRatioByExpanding);
            reader.setScaledSize(scaled);
        } else {
            reader.setScaledSize(kThumbnailDecodeSize);
        }
        const QImage decoded = reader.read();
        if (!decoded.isNull()) {
            pix = QPixmap::fromImage(decoded);
        }
    }

    if (pix.isNull()) {
        pix = generateSwatchPixmap(item);
    }

    if (_thumbnailCache.size() >= kMaxThumbnailCacheEntries) {
        auto victim = std::min_element(
            _thumbnailCache.begin(),
            _thumbnailCache.end(),
            [](const ThumbnailCacheSlot &a, const ThumbnailCacheSlot &b) {
                return a.lastUsedTick < b.lastUsedTick;
            });
        if (victim != _thumbnailCache.end()) {
            *victim = ThumbnailCacheSlot{cacheKey, pix, ++_cacheTick};
            return pix;
        }
    }

    _thumbnailCache.push_back(ThumbnailCacheSlot{cacheKey, pix, ++_cacheTick});
    return pix;
}

QPixmap VirtualBgListModel::generateSwatchPixmap(const VirtualBgItem &item) const {
    QPixmap pix(kThumbnailDecodeSize);
    pix.fill(Qt::transparent);

    const auto fallbackColors = MeetingUI::Style::virtualBgPresetColors(QString());
    const QColor start = item.swatchStart.isValid() ? item.swatchStart : fallbackColors.start;
    const QColor end = item.swatchEnd.isValid() ? item.swatchEnd : fallbackColors.end;

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient grad(0, 0, pix.width(), pix.height());
    grad.setColorAt(0.0, start);
    grad.setColorAt(1.0, end);
    painter.fillRect(pix.rect(), grad);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 28));
    painter.drawEllipse(QRectF(pix.width() * 0.55, -pix.height() * 0.25, pix.width() * 0.65, pix.width() * 0.65));
    painter.setBrush(QColor(255, 255, 255, 18));
    painter.drawEllipse(QRectF(-pix.width() * 0.15, pix.height() * 0.45, pix.width() * 0.55, pix.width() * 0.55));
    return pix;
}

int VirtualBgListModel::findRowById(const QString &id) const {
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        if (_items[static_cast<std::size_t>(i)].id == id) {
            return i;
        }
    }
    return -1;
}

int VirtualBgListModel::findRowByKind(VirtualBgItemKind kind) const {
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        if (_items[static_cast<std::size_t>(i)].kind == kind) {
            return i;
        }
    }
    return -1;
}

int VirtualBgListModel::addActionAnchorRow() const {
    return findRowByKind(VirtualBgItemKind::AddCustom);
}

void VirtualBgListModel::purgeThumbnailKey(const QString &key) {
    _thumbnailCache.erase(
        std::remove_if(
            _thumbnailCache.begin(),
            _thumbnailCache.end(),
            [&key](const ThumbnailCacheSlot &slot) {
                return slot.key.startsWith(key + QLatin1Char('|'));
            }),
        _thumbnailCache.end());
}

} // namespace MeetingUI
