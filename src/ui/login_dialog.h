// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/window/app_dialog.h"
#include <QtWidgets/QFrame>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QTabWidget>
#include <array>

class QKeyEvent;
class QVariantAnimation;
class QVBoxLayout;

namespace OpenMeeting { class SessionManager; }

namespace MeetingUI {

class LoginDialog : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    explicit LoginDialog(QWidget *parent = nullptr);
    explicit LoginDialog(OpenMeeting::SessionManager &session, QWidget *parent = nullptr);
    ~LoginDialog() override;
    void reject() override;

protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void changeEvent(QEvent *e) override;
    void retranslateUi() override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onLoginClicked();
    void onRegisterClicked();
    void onGuestLoginClicked();
    void toggleAdvancedSettings();
    void togglePasswordVisibility();
    void toggleRegPasswordVisibility();

private:
    void initUI();
    void loadSavedData();
    void updateSavedSessionAction();
    void refreshPersistenceState();
    void updateEndpointOptions();
    bool effectiveAllowInsecureHttp() const;
    void refreshThemeVisuals();
    void syncSegmentButtons(int index);
    void syncServerSummary();
    void scheduleFormFit();
    void fitFormToScreen();
    void cancelLogin();
    void acceptAuthenticatedSession();
    void setLoading(bool loading, const QString &text = QString());
    void showError(const QString &msg, QLineEdit *endpointInput = nullptr);
    void showSuccess(const QString &msg);

    QWidget *_brandBadge = nullptr;
    QPushButton *_closeBtn = nullptr;
    QVBoxLayout *_bodyLayout = nullptr;
    QVBoxLayout *_footerLayout = nullptr;
    QFrame *_footerBar = nullptr;
    QFrame *_transportBadge = nullptr;
    QWidget *_transportGlyph = nullptr;
    QLabel *_transportBadgeLabel = nullptr;
    QFrame *_segmentBar = nullptr;
    std::array<QPushButton *, 3> _segmentButtons{};
    QTabWidget *_tabWidget = nullptr;

    // Account password sign-in
    QFrame *_savedSessionCard = nullptr;
    QLabel *_savedAvatarLabel = nullptr;
    QLabel *_savedAccountLabel = nullptr;
    QLineEdit *_accountInput = nullptr;
    QFrame *_pwdBox = nullptr;
    QLineEdit *_passwordInput = nullptr;
    QPushButton *_togglePwdBtn = nullptr;
    QCheckBox *_rememberBox = nullptr;
    QCheckBox *_autoLoginBox = nullptr;
    QPushButton *_loginBtn = nullptr;
    QPushButton *_resumeBtn = nullptr;
    OpenMeeting::SessionManager &_session;
    bool _loginInFlight = false;
    bool _loading = false;
    quint64 _loginGeneration = 0;

    // User registration
    QLineEdit *_regAccountInput = nullptr;
    QLineEdit *_regNicknameInput = nullptr;
    QFrame *_regPwdBox = nullptr;
    QLineEdit *_regPasswordInput = nullptr;
    QLineEdit *_regConfirmPwdInput = nullptr;
    QPushButton *_toggleRegPwdBtn = nullptr;
    QPushButton *_registerBtn = nullptr;

    // Advanced settings
    QWidget *_advancedWidget = nullptr;
    QLineEdit *_serverUrlInput = nullptr;
    QLineEdit *_registrationServerUrlInput = nullptr;
    QCheckBox *_allowInsecureHttpBox = nullptr;
    QLabel *_allowInsecureHttpHint = nullptr;
    QPushButton *_advancedToggleBtn = nullptr;

    // Guest join
    QLineEdit *_guestNicknameInput = nullptr;
    QPushButton *_guestBtn = nullptr;

    // Status feedback
    QLabel *_errorLabel = nullptr;
    QLineEdit *_endpointErrorInput = nullptr;
    bool _formFitPending = false;
    bool _initialFitDone = false;
    enum class TransportBadgeState {
        Unknown,
        Hidden,
        Warning,
        Secure,
    };
    TransportBadgeState _transportBadgeState = TransportBadgeState::Unknown;

    // Window dragging
    QPoint _dragPosition;
    bool _isDragging = false;
    QWidget *_loginSpinner = nullptr;
    QWidget *_registerSpinner = nullptr;
    QVariantAnimation *_errorShakeAnim = nullptr;
    int _errorShakeBaseX = 0;
    void updateButtonSpinnerLayout();
    void stopFeedbackAnimations();
    void startErrorShake();
};

} // namespace MeetingUI
