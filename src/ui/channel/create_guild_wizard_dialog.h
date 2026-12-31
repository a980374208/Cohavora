// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QAbstractListModel>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyledItemDelegate>

#include <vector>

namespace OpenMeeting {
class GuildCatalogController;
} // namespace OpenMeeting

namespace MeetingUI {

struct TemplatePreviewRow {
    enum class Kind : int {
        SectionTitle = 0,
        CategoryHeader = 1,
        TextChannel = 2,
        VoiceChannel = 3,
        RoleItem = 4,
    };
    Kind kind = Kind::TextChannel;
    QString title;
    QString subtitle;
    QString colorHex;

    bool operator==(const TemplatePreviewRow &) const = default;
};

class TemplatePreviewListModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit TemplatePreviewListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void setRows(std::vector<TemplatePreviewRow> rows);
    const TemplatePreviewRow *rowAt(int row) const;

private:
    std::vector<TemplatePreviewRow> _rows;
};

class TemplatePreviewDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit TemplatePreviewDelegate(TemplatePreviewListModel *model, QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    TemplatePreviewListModel *_model = nullptr;
    mutable ChannelUi::IconBank _icons;
};

// Two-column Oopz "选择服务器模板" wizard dialog inheriting MeetingUI::Window::AppDialog.
// Parses GuildCatalogController::templatesCatalogJson to preview template channels & management roles.
class CreateGuildWizardDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    explicit CreateGuildWizardDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                                     QWidget *parent = nullptr);

signals:
    void guildCreatedOrJoined(const QString &guildId);

private:
    struct ParsedChannel {
        QString kind;
        QString category;
        QString name;
        QString topic;
    };
    struct ParsedRole {
        QString key;
        QString name;
        QString colorHex;
        QString description;
    };
    struct ParsedTemplate {
        QString key;
        QString displayTitle;
        QString description;
        QString iconText;
        QString iconColor;
        std::vector<ParsedChannel> channels;
        std::vector<ParsedRole> roles;
    };

    void applyTheme();
    void parseTemplatesCatalog();
    void selectTemplateByKey(const QString &key);
    void refreshTemplateSelectionStyles();
    void goToCustomizeStep();
    void goToJoinInviteStep();
    void pickCustomGuildIcon();
    void clearCustomGuildIcon();
    void updateIconPreview();
    void submitCreateGuild();
    void submitJoinByInvite();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    std::vector<ParsedTemplate> _templates;
    QString _selectedTemplateKey = QStringLiteral("free");

    QStackedWidget *_stepStack = nullptr;

    // Step 0: Two-Column Template Picker
    QWidget *_templateStepPage = nullptr;
    QLabel *_step0TitleLbl = nullptr;
    QLabel *_step0DescLbl = nullptr;
    QLabel *_step0SubTitleLbl = nullptr;
    QFrame *_rightPreviewFrame = nullptr;
    QPushButton *_freeTemplateBtn = nullptr;
    std::vector<std::pair<QString, QPushButton *>> _presetButtons;
    QPushButton *_goJoinLinkBtn = nullptr;
    QListView *_previewListView = nullptr;
    TemplatePreviewListModel *_previewModel = nullptr;
    TemplatePreviewDelegate *_previewDelegate = nullptr;
    QPushButton *_cancelStep0Btn = nullptr;
    QPushButton *_chooseTemplateBtn = nullptr;

    // Step 1: Customize Name & Create
    QWidget *_customizeStepPage = nullptr;
    QLabel *_customizeHeaderLabel = nullptr;
    QLabel *_customizeSummaryLabel = nullptr;
    QLabel *_iconFieldLbl = nullptr;
    QWidget *_iconPreviewBadge = nullptr;
    QPushButton *_uploadIconBtn = nullptr;
    QPushButton *_clearIconBtn = nullptr;
    QString _uploadedIconUrl;
    QLabel *_nameFieldLbl = nullptr;
    QLabel *_regionFieldLbl = nullptr;
    QLineEdit *_guildNameEdit = nullptr;
    QLineEdit *_regionTagEdit = nullptr;
    QLabel *_createErrorLabel = nullptr;
    QPushButton *_backFromCreateBtn = nullptr;
    QPushButton *_confirmCreateBtn = nullptr;

    // Step 2: Join Existing Server by Invite Code or ID
    QWidget *_joinStepPage = nullptr;
    QLabel *_joinTitleLbl = nullptr;
    QLabel *_joinHintLbl = nullptr;
    QLineEdit *_inviteCodeEdit = nullptr;
    QLabel *_joinErrorLabel = nullptr;
    QPushButton *_backFromJoinBtn = nullptr;
    QPushButton *_confirmJoinBtn = nullptr;
};

} // namespace MeetingUI
