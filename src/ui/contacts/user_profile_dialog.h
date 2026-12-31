// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"
#include "src/ui/window/app_dialog.h"

class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QWidget;

namespace OpenMeeting {
class ContactCatalogController;
class SessionManager;
}

namespace MeetingUI {

class OrgHistoryItemDelegate;
class OrgHistoryListModel;

class UserProfileDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    UserProfileDialog(
        OpenMeeting::ContactCatalogController &catalog,
        OpenMeeting::SessionManager &session,
        QWidget *parent = nullptr);
    ~UserProfileDialog() override;

    void done(int r) override;

private:
    void applyThemeStyles();
    void populateFromCatalog(bool overwriteInputs);
    void handleChooseAvatar();
    void handleResetAvatar();
    void handleSave();
    void handleChangePassword();
    void wipePasswordInputs();

    OpenMeeting::ContactCatalogController &_catalog;
    OpenMeeting::SessionManager &_session;
    quint64 _expectedAuthGeneration = 0;

    QWidget *_avatarPreviewWidget = nullptr;
    QPushButton *_changeAvatarBtn = nullptr;
    QPushButton *_resetAvatarBtn = nullptr;
    QString _currentAvatarUrl;
    bool _uploadingAvatar = false;

    QLabel *_accountValue = nullptr;
    QLabel *_employeeNoValue = nullptr;
    QLabel *_deptValue = nullptr;
    QLabel *_jobTitleValue = nullptr;

    QLineEdit *_nicknameEdit = nullptr;
    QLineEdit *_emailEdit = nullptr;
    QLineEdit *_phoneEdit = nullptr;
    QLineEdit *_signatureEdit = nullptr;
    QLabel *_statusLabel = nullptr;
    QPushButton *_saveBtn = nullptr;

    QWidget *_passwordCard = nullptr;
    QPushButton *_passwordToggleBtn = nullptr;
    QWidget *_passwordBody = nullptr;
    QLineEdit *_currentPasswordEdit = nullptr;
    QLineEdit *_newPasswordEdit = nullptr;
    QLineEdit *_confirmPasswordEdit = nullptr;
    QLabel *_passwordStatusLabel = nullptr;
    QPushButton *_passwordSubmitBtn = nullptr;

    QWidget *_historySection = nullptr;
    QListView *_historyListView = nullptr;
    OrgHistoryListModel *_historyModel = nullptr;
    OrgHistoryItemDelegate *_historyDelegate = nullptr;

    bool _inputsDirty = false;
    bool _saving = false;
    bool _updatingPassword = false;
};

} // namespace MeetingUI
