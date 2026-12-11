// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <cstdint>
#include <vector>

namespace MeetingUI {

struct PluginCatalogItem {
    QString pluginId;
    QString displayName;
    QString version;
    QString moduleLabel;
    QString statusDetail;
    std::uint32_t capabilitiesMask = 0;
    bool isBuiltin = false;
    bool isSignedVerified = false;
    bool isQuarantined = false;
    bool safeModeBlocked = false;
    bool isPack = false;
    bool active = false;

    bool operator==(const PluginCatalogItem &other) const = default;
};

class PluginCatalogModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        PluginIdRole = Qt::UserRole + 1,
        DisplayNameRole,
        VersionRole,
        ModuleLabelRole,
        StatusDetailRole,
        CapabilitiesMaskRole,
        IsBuiltinRole,
        IsSignedVerifiedRole,
        IsQuarantinedRole,
        SafeModeBlockedRole,
        IsPackRole,
        ActiveRole,
        E2eeRequiredRole,
        ToggleAllowedRole,
    };

    explicit PluginCatalogModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void setE2eeRequired(bool required);
    bool isE2eeRequired() const { return _e2eeRequired; }

    void setExcludeAudioOnlyPlugins(bool exclude);
    bool excludesAudioOnlyPlugins() const noexcept { return _excludeAudioOnlyPlugins; }

    // Incremental diff-based catalog sync (keyed by pluginId).
    void syncCatalogEntries(std::vector<PluginCatalogItem> items);

    // Parses JSON array emitted by PluginHost::ListCatalogJson() / cohavora_media_plugin_list_catalog_json.
    bool loadFromCatalogJson(
        const QString &catalogJson,
        bool globalSafeMode = false,
        const QStringList &quarantinedPluginIds = {});

    void setPluginActiveState(const QString &pluginId, bool active);
    const PluginCatalogItem *itemAt(int row) const;
    int rowForPluginId(const QString &pluginId) const;
    bool isToggleAllowed(const PluginCatalogItem &item) const;

signals:
    void pluginActiveToggled(const QString &pluginId, bool active);
    void pluginToggleBlocked(const QString &pluginId, const QString &reason);

private:
    std::vector<PluginCatalogItem> _items;
    bool _e2eeRequired = false;
    bool _excludeAudioOnlyPlugins = false;
};

} // namespace MeetingUI
