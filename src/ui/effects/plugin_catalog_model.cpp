// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/plugin_catalog_model.h"

#include "src/plugin/api/cohavora_plugin_api.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>

#include <utility>

namespace MeetingUI {
namespace {

QString friendlyPluginName(const QString &pluginId, const QString &explicitName) {
    if (!explicitName.trimmed().isEmpty()) {
        return explicitName.trimmed();
    }
    if (pluginId == QLatin1String("builtin.audio_denoise") ||
        pluginId == QLatin1String("cohavora.builtin.audio_denoise")) {
        return QCoreApplication::translate("MeetingUI", "Built-in AI Audio Denoise (RNNoise / GTCRN)");
    }
    if (pluginId == QLatin1String("builtin.video_effect") ||
        pluginId == QLatin1String("cohavora.builtin.video_effect")) {
        return QCoreApplication::translate("MeetingUI", "Built-in Video Effects (Beauty, Reshape & Virtual BG)");
    }
    return pluginId;
}

} // namespace

PluginCatalogModel::PluginCatalogModel(QObject *parent)
    : QAbstractListModel(parent) {}

int PluginCatalogModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(_items.size());
}

QVariant PluginCatalogModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return {};
    }
    const auto &item = _items[static_cast<std::size_t>(index.row())];
    switch (role) {
        case Qt::DisplayRole:
        case DisplayNameRole:
            return item.displayName;
        case Qt::ToolTipRole:
            return item.statusDetail.isEmpty() ? item.pluginId : item.statusDetail;
        case PluginIdRole:
            return item.pluginId;
        case VersionRole:
            return item.version;
        case ModuleLabelRole:
            return item.moduleLabel;
        case StatusDetailRole:
            return item.statusDetail;
        case CapabilitiesMaskRole:
            return static_cast<uint>(item.capabilitiesMask);
        case IsBuiltinRole:
            return item.isBuiltin;
        case IsSignedVerifiedRole:
            return item.isSignedVerified;
        case IsQuarantinedRole:
            return item.isQuarantined;
        case SafeModeBlockedRole:
            return item.safeModeBlocked;
        case IsPackRole:
            return item.isPack;
        case ActiveRole:
            return item.active;
        case E2eeRequiredRole:
            return _e2eeRequired;
        case ToggleAllowedRole:
            return isToggleAllowed(item);
        default:
            return {};
    }
}

bool PluginCatalogModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return false;
    }
    if (role != ActiveRole) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(index.row())];
    const bool nextActive = value.toBool();
    if (nextActive && !isToggleAllowed(item)) {
        QString reason;
        if (item.isQuarantined) {
            reason = QCoreApplication::translate("MeetingUI", "Plugin is quarantined after repeated failures.");
        } else if (item.safeModeBlocked) {
            reason = QCoreApplication::translate("MeetingUI", "External plugins are disabled in Safe Mode.");
        } else if (_e2eeRequired && !item.isBuiltin && !item.isSignedVerified) {
            reason = QCoreApplication::translate("MeetingUI", "Unsigned external plugins are blocked in E2EE-required meetings.");
        }
        emit pluginToggleBlocked(item.pluginId, reason);
        return false;
    }
    if (item.active == nextActive) {
        return true;
    }
    item.active = nextActive;
    emit dataChanged(index, index, {ActiveRole});
    emit pluginActiveToggled(item.pluginId, nextActive);
    return true;
}

Qt::ItemFlags PluginCatalogModel::flags(const QModelIndex &index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

void PluginCatalogModel::setE2eeRequired(bool required) {
    if (_e2eeRequired == required) {
        return;
    }
    _e2eeRequired = required;
    if (!_items.empty()) {
        emit dataChanged(
            index(0, 0),
            index(static_cast<int>(_items.size()) - 1, 0),
            {E2eeRequiredRole, ToggleAllowedRole});
    }
}

void PluginCatalogModel::setExcludeAudioOnlyPlugins(bool exclude) {
    _excludeAudioOnlyPlugins = exclude;
}

void PluginCatalogModel::syncCatalogEntries(std::vector<PluginCatalogItem> items) {
    QSet<QString> incomingIds;
    for (const auto &it : items) {
        incomingIds.insert(it.pluginId);
    }

    // Remove items no longer present.
    for (int row = static_cast<int>(_items.size()) - 1; row >= 0; --row) {
        if (!incomingIds.contains(_items[static_cast<std::size_t>(row)].pluginId)) {
            beginRemoveRows(QModelIndex(), row, row);
            _items.erase(_items.begin() + row);
            endRemoveRows();
        }
    }

    // Update existing items in place or append new ones.
    std::vector<PluginCatalogItem> toInsert;
    for (const auto &incoming : items) {
        const int existingRow = rowForPluginId(incoming.pluginId);
        if (existingRow >= 0) {
            auto &cur = _items[static_cast<std::size_t>(existingRow)];
            if (!(cur == incoming)) {
                cur = incoming;
                const QModelIndex idx = index(existingRow, 0);
                emit dataChanged(idx, idx);
            }
        } else {
            toInsert.push_back(incoming);
        }
    }

    if (!toInsert.empty()) {
        const int first = static_cast<int>(_items.size());
        const int last = first + static_cast<int>(toInsert.size()) - 1;
        beginInsertRows(QModelIndex(), first, last);
        _items.insert(_items.end(), toInsert.begin(), toInsert.end());
        endInsertRows();
    }
}

bool PluginCatalogModel::loadFromCatalogJson(
    const QString &catalogJson,
    bool globalSafeMode,
    const QStringList &quarantinedPluginIds) {
    const QJsonDocument doc = QJsonDocument::fromJson(catalogJson.toUtf8());
    if (!doc.isArray()) {
        return false;
    }

    QSet<QString> quarantinedSet;
    for (const QString &id : quarantinedPluginIds) {
        quarantinedSet.insert(id);
    }

    const QJsonArray arr = doc.array();
    std::vector<PluginCatalogItem> parsed;
    parsed.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString pluginId = obj.value(QStringLiteral("plugin_id")).toString().trimmed();
        if (pluginId.isEmpty()) {
            continue;
        }
        PluginCatalogItem item;
        item.pluginId = pluginId;
        item.displayName = friendlyPluginName(
            pluginId,
            obj.value(QStringLiteral("display_name")).toString());
        item.version = obj.value(QStringLiteral("version")).toString(QStringLiteral("1.0.0"));
        item.moduleLabel = obj.value(QStringLiteral("module_label")).toString();
        item.statusDetail = obj.value(QStringLiteral("status_detail")).toString();
        item.capabilitiesMask = static_cast<std::uint32_t>(
            obj.value(QStringLiteral("capabilities_mask")).toInt(0));
        item.isBuiltin = obj.value(QStringLiteral("is_builtin")).toBool(false);
        item.isSignedVerified = obj.value(QStringLiteral("is_signed_verified")).toBool(false);
        item.isPack = obj.value(QStringLiteral("is_pack")).toBool(false);
        if (_excludeAudioOnlyPlugins) {
            const bool isBuiltinAudio =
                pluginId == QLatin1String("builtin.audio_denoise") ||
                pluginId == QLatin1String("cohavora.builtin.audio_denoise");
            const bool audioOnlyByCaps = !item.isPack &&
                ((item.capabilitiesMask & COHAVORA_PLUGIN_CAP_AUDIO_EFFECT) != 0) &&
                ((item.capabilitiesMask &
                  (COHAVORA_PLUGIN_CAP_VIDEO_EFFECT | COHAVORA_PLUGIN_CAP_INFERENCE_PROVIDER)) == 0);
            if (isBuiltinAudio || audioOnlyByCaps) {
                continue;
            }
        }
        item.isQuarantined = obj.value(QStringLiteral("quarantined")).toBool(false) ||
                             quarantinedSet.contains(pluginId);
        item.safeModeBlocked = obj.value(QStringLiteral("safe_mode_blocked")).toBool(false) ||
                               (globalSafeMode && !item.isBuiltin && !item.isPack);
        item.active = obj.value(QStringLiteral("active")).toBool(false);
        parsed.push_back(std::move(item));
    }

    syncCatalogEntries(std::move(parsed));
    return true;
}

void PluginCatalogModel::setPluginActiveState(const QString &pluginId, bool active) {
    const int row = rowForPluginId(pluginId);
    if (row < 0) {
        return;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.active == active) {
        return;
    }
    item.active = active;
    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx, {ActiveRole});
}

const PluginCatalogItem *PluginCatalogModel::itemAt(int row) const {
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return nullptr;
    }
    return &_items[static_cast<std::size_t>(row)];
}

int PluginCatalogModel::rowForPluginId(const QString &pluginId) const {
    for (int i = 0; i < static_cast<int>(_items.size()); ++i) {
        if (_items[static_cast<std::size_t>(i)].pluginId == pluginId) {
            return i;
        }
    }
    return -1;
}

bool PluginCatalogModel::isToggleAllowed(const PluginCatalogItem &item) const {
    if (item.isQuarantined || item.safeModeBlocked) {
        return false;
    }
    if (_e2eeRequired && !item.isBuiltin && !item.isSignedVerified) {
        return false;
    }
    return true;
}

} // namespace MeetingUI
