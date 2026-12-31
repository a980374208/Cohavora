// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/contacts/user_profile_dialog.h"

#include "src/core/contact_catalog_controller.h"
#include "src/net/account_credentials_policy.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/ui/app_theme.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/contacts/org_history_item_delegate.h"
#include "src/ui/contacts/org_history_list_model.h"
#include "src/ui/detail/settings_ui_helpers.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

class ProfileAvatarPreviewWidget final : public QWidget {
public:
    explicit ProfileAvatarPreviewWidget(QWidget *parent = nullptr)
        : QWidget(parent) {
        setFixedSize(64, 64);
    }

    void setUser(const QString &userId, const QString &displayName) {
        _userId = userId;
        _displayName = displayName;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        InitialsAvatarPainter::paintAvatar(
            p,
            QRectF(2.0, 2.0, width() - 4.0, height() - 4.0),
            _userId.isEmpty() ? QStringLiteral("self") : _userId,
            _displayName.isEmpty() ? QStringLiteral("?") : _displayName);
    }

private:
    QString _userId;
    QString _displayName;
};

QString resolveDeptText(const OpenMeeting::UserProfile &profile, const std::vector<OpenMeeting::OrgDepartment> &depts) {
    if (!profile.departmentNames.isEmpty()) {
        return profile.departmentNames.join(QStringLiteral(" / "));
    }
    if (profile.primaryDeptIds.isEmpty()) return {};
    QStringList names;
    for (const auto &id : profile.primaryDeptIds) {
        for (const auto &d : depts) {
            if (d.deptId == id && !d.name.isEmpty()) {
                names.push_back(d.name);
                break;
            }
        }
    }
    return names.join(QStringLiteral(" / "));
}

void setStatusSemanticState(QLabel *label, Style::SemanticState state) {
    if (!label) return;
    Style::setSemanticState(*label, state);
    if (auto *s = label->style()) {
        s->unpolish(label);
        s->polish(label);
    }
    label->update();
}

} // namespace

UserProfileDialog::UserProfileDialog(
        OpenMeeting::ContactCatalogController &catalog,
        OpenMeeting::SessionManager &session,
        QWidget *parent)
    : AppDialog(parent, [] {
        Window::AppDialogOptions opts;
        opts.preferredSize = QSize(520, 560);
        opts.cornerRadius = 12;
        opts.resizable = true;
        opts.adaptiveScroll = true;
        opts.enableEffectBackdrop = true;
        return opts;
    }())
    , _catalog(catalog)
    , _session(session)
    , _expectedAuthGeneration(session.authGeneration()) {
    setObjectName(QStringLiteral("userProfileDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Personal Profile"));
    setModal(true);
    setMinimumWidth(480);
    resize(520, 560);

    auto *body = contentWidget();
    auto *root = contentLayout();
    root->setContentsMargins(20, 12, 20, 12);
    root->setSpacing(14);

    // 1. Read-only Org / Identity card
    auto *orgCard = new QFrame(body);
    orgCard->setObjectName(QStringLiteral("profileOrgCard"));
    Style::setSurfaceRole(*orgCard, Style::SurfaceRole::Card);
    auto *orgForm = new QFormLayout(orgCard);
    orgForm->setContentsMargins(16, 14, 16, 14);
    orgForm->setHorizontalSpacing(18);
    orgForm->setVerticalSpacing(8);

    auto makeReadOnlyLabel = [orgCard]() {
        auto *lbl = new QLabel(orgCard);
        lbl->setTextFormat(Qt::PlainText);
        lbl->setWordWrap(true);
        lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return lbl;
    };
    _accountValue = makeReadOnlyLabel();
    _employeeNoValue = makeReadOnlyLabel();
    _deptValue = makeReadOnlyLabel();
    _jobTitleValue = makeReadOnlyLabel();

    orgForm->addRow(QCoreApplication::translate("MeetingUI", "Account"), _accountValue);
    orgForm->addRow(QCoreApplication::translate("MeetingUI", "Employee No."), _employeeNoValue);
    orgForm->addRow(QCoreApplication::translate("MeetingUI", "Department"), _deptValue);
    orgForm->addRow(QCoreApplication::translate("MeetingUI", "Job Title"), _jobTitleValue);

    auto *orgHint = new QLabel(
        QCoreApplication::translate("MeetingUI", "Employee No. is assigned automatically upon joining an organization and cannot be changed. Job title can only be modified by the organization founder."),
        orgCard);
    orgHint->setObjectName(QStringLiteral("profileHintLabel"));
    orgHint->setWordWrap(true);
    Style::setTypographyRole(*orgHint, Style::TypographyRole::Caption);
    Style::setSemanticState(*orgHint, Style::SemanticState::Muted);
    orgForm->addRow(orgHint);
    root->addWidget(orgCard);

    // 2. Editable Personal Information card (available whether in org or not)
    auto *editCard = new QFrame(body);
    editCard->setObjectName(QStringLiteral("profileEditCard"));
    Style::setSurfaceRole(*editCard, Style::SurfaceRole::Card);
    auto *editForm = new QFormLayout(editCard);
    editForm->setContentsMargins(16, 14, 16, 14);
    editForm->setHorizontalSpacing(18);
    editForm->setVerticalSpacing(10);

    // Avatar row
    auto *avatarRowWidget = new QWidget(editCard);
    auto *avatarRow = new QHBoxLayout(avatarRowWidget);
    avatarRow->setContentsMargins(0, 0, 0, 4);
    avatarRow->setSpacing(14);

    auto *preview = new ProfileAvatarPreviewWidget(avatarRowWidget);
    preview->setObjectName(QStringLiteral("profileAvatarPreview"));
    _avatarPreviewWidget = preview;
    avatarRow->addWidget(preview, 0, Qt::AlignVCenter);

    auto *avatarCol = new QVBoxLayout();
    avatarCol->setContentsMargins(0, 0, 0, 0);
    avatarCol->setSpacing(6);

    auto *avatarBtnsRow = new QHBoxLayout();
    avatarBtnsRow->setContentsMargins(0, 0, 0, 0);
    avatarBtnsRow->setSpacing(8);

    _changeAvatarBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Change Avatar..."), avatarRowWidget);
    _changeAvatarBtn->setObjectName(QStringLiteral("profileChangeAvatarBtn"));
    _changeAvatarBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_changeAvatarBtn, Style::ControlRole::Secondary);
    connect(_changeAvatarBtn, &QPushButton::clicked, this, [this] { handleChooseAvatar(); });
    avatarBtnsRow->addWidget(_changeAvatarBtn);

    _resetAvatarBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Reset Avatar"), avatarRowWidget);
    _resetAvatarBtn->setObjectName(QStringLiteral("profileResetAvatarBtn"));
    _resetAvatarBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_resetAvatarBtn, Style::ControlRole::Secondary);
    connect(_resetAvatarBtn, &QPushButton::clicked, this, [this] { handleResetAvatar(); });
    avatarBtnsRow->addWidget(_resetAvatarBtn);
    avatarBtnsRow->addStretch(1);
    avatarCol->addLayout(avatarBtnsRow);

    auto *avatarHint = new QLabel(
        QCoreApplication::translate("MeetingUI", "Supports PNG / JPG / WebP (automatically cropped to 256×256)"),
        avatarRowWidget);
    avatarHint->setWordWrap(true);
    Style::setTypographyRole(*avatarHint, Style::TypographyRole::Caption);
    Style::setSemanticState(*avatarHint, Style::SemanticState::Muted);
    avatarCol->addWidget(avatarHint);

    avatarRow->addLayout(avatarCol, 1);
    editForm->addRow(QCoreApplication::translate("MeetingUI", "Avatar"), avatarRowWidget);

    InitialsAvatarPainter::setImageFetcher(
        [](const QString &url, std::function<void(bool, const QByteArray &)> cb) {
            OpenMeeting::SessionManager::instance().httpClient().downloadMediaBytes(
                url,
                [cb = std::move(cb)](bool ok, const QByteArray &bytes, const OpenMeeting::HttpError &) {
                    if (cb) cb(ok, bytes);
                });
        });
    InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] {
        if (_avatarPreviewWidget) _avatarPreviewWidget->update();
    });

    _nicknameEdit = new QLineEdit(editCard);
    _nicknameEdit->setMaxLength(64);
    _nicknameEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter display name"));

    _emailEdit = new QLineEdit(editCard);
    _emailEdit->setMaxLength(128);
    _emailEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter email address (optional)"));

    _phoneEdit = new QLineEdit(editCard);
    _phoneEdit->setMaxLength(32);
    _phoneEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter phone number (optional)"));

    _signatureEdit = new QLineEdit(editCard);
    _signatureEdit->setMaxLength(128);
    _signatureEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Write a short bio (optional)"));

    auto markDirty = [this] { _inputsDirty = true; };
    connect(_nicknameEdit, &QLineEdit::textEdited, this, markDirty);
    connect(_emailEdit, &QLineEdit::textEdited, this, markDirty);
    connect(_phoneEdit, &QLineEdit::textEdited, this, markDirty);
    connect(_signatureEdit, &QLineEdit::textEdited, this, markDirty);

    editForm->addRow(QCoreApplication::translate("MeetingUI", "Nickname"), _nicknameEdit);
    editForm->addRow(QCoreApplication::translate("MeetingUI", "Email"), _emailEdit);
    editForm->addRow(QCoreApplication::translate("MeetingUI", "Phone"), _phoneEdit);
    editForm->addRow(QCoreApplication::translate("MeetingUI", "Bio"), _signatureEdit);
    root->addWidget(editCard);

    // 2.5 Account Password Security Card (collapsible; hidden for guest sessions)
    auto *pwdCard = new QFrame(body);
    pwdCard->setObjectName(QStringLiteral("profilePasswordCard"));
    Style::setSurfaceRole(*pwdCard, Style::SurfaceRole::Card);
    _passwordCard = pwdCard;
    auto *pwdRoot = new QVBoxLayout(pwdCard);
    pwdRoot->setContentsMargins(16, 12, 16, 12);
    pwdRoot->setSpacing(10);

    auto *pwdHeader = new QHBoxLayout();
    pwdHeader->setSpacing(8);
    auto *pwdTitle = new QLabel(
        QCoreApplication::translate("MeetingUI", "Account Security"), pwdCard);
    pwdTitle->setObjectName(QStringLiteral("profileSectionTitle"));
    Style::setTypographyRole(*pwdTitle, Style::TypographyRole::BodyMedium);
    _passwordToggleBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Change Login Password"), pwdCard);
    _passwordToggleBtn->setObjectName(QStringLiteral("profileChangePwdToggle"));
    _passwordToggleBtn->setCheckable(true);
    _passwordToggleBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_passwordToggleBtn, Style::ControlRole::Secondary);
    pwdHeader->addWidget(pwdTitle);
    pwdHeader->addStretch(1);
    pwdHeader->addWidget(_passwordToggleBtn);
    pwdRoot->addLayout(pwdHeader);

    _passwordBody = new QWidget(pwdCard);
    auto *pwdForm = new QFormLayout(_passwordBody);
    pwdForm->setContentsMargins(0, 4, 0, 0);
    pwdForm->setHorizontalSpacing(18);
    pwdForm->setVerticalSpacing(10);

    const auto makePasswordField = [this](const QString &objName, const QString &placeholder) {
        auto *edit = new QLineEdit(_passwordBody);
        edit->setObjectName(objName);
        edit->setEchoMode(QLineEdit::Password);
        edit->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
        edit->setContextMenuPolicy(Qt::NoContextMenu);
        edit->setMaxLength(OpenMeeting::kMaxPasswordLength);
        edit->setPlaceholderText(placeholder);
        return edit;
    };
    _currentPasswordEdit = makePasswordField(
        QStringLiteral("profileCurrentPasswordEdit"),
        QCoreApplication::translate("MeetingUI", "Enter current password"));
    _newPasswordEdit = makePasswordField(
        QStringLiteral("profileNewPasswordEdit"),
        QCoreApplication::translate("MeetingUI", "Enter new password (%1-%2 characters)")
            .arg(OpenMeeting::kMinPasswordLength).arg(OpenMeeting::kMaxPasswordLength));
    _confirmPasswordEdit = makePasswordField(
        QStringLiteral("profileConfirmPasswordEdit"),
        QCoreApplication::translate("MeetingUI", "Re-enter new password"));

    pwdForm->addRow(QCoreApplication::translate("MeetingUI", "Current Password"), _currentPasswordEdit);
    pwdForm->addRow(QCoreApplication::translate("MeetingUI", "New Password"), _newPasswordEdit);
    pwdForm->addRow(QCoreApplication::translate("MeetingUI", "Confirm Password"), _confirmPasswordEdit);

    _passwordStatusLabel = new QLabel(_passwordBody);
    _passwordStatusLabel->setObjectName(QStringLiteral("profilePasswordStatusLabel"));
    _passwordStatusLabel->setWordWrap(true);
    _passwordStatusLabel->setTextFormat(Qt::PlainText);
    Style::setTypographyRole(*_passwordStatusLabel, Style::TypographyRole::Caption);
    _passwordStatusLabel->hide();
    pwdForm->addRow(QString(), _passwordStatusLabel);

    auto *pwdSubmitRow = new QHBoxLayout();
    pwdSubmitRow->addStretch(1);
    _passwordSubmitBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Update Password"), _passwordBody);
    _passwordSubmitBtn->setObjectName(QStringLiteral("profilePwdSubmitBtn"));
    _passwordSubmitBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_passwordSubmitBtn, Style::ControlRole::Primary);
    pwdSubmitRow->addWidget(_passwordSubmitBtn);
    pwdForm->addRow(QString(), pwdSubmitRow);

    _passwordBody->hide();
    pwdRoot->addWidget(_passwordBody);
    pwdCard->setVisible(!_session.isGuestSession());
    root->addWidget(pwdCard);

    connect(_passwordToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
        if (_passwordBody) _passwordBody->setVisible(checked);
        if (!checked) {
            wipePasswordInputs();
            if (_passwordStatusLabel) _passwordStatusLabel->hide();
        } else if (_currentPasswordEdit) {
            _currentPasswordEdit->setFocus();
        }
    });
    connect(_passwordSubmitBtn, &QPushButton::clicked, this, [this] { handleChangePassword(); });
    const auto syncPasswordCard = [this] {
        if (!_passwordCard) return;
        const bool visible = !_session.isGuestSession();
        _passwordCard->setVisible(visible);
        if (!visible) {
            wipePasswordInputs();
        }
    };
    connect(&_session, &OpenMeeting::SessionManager::loggedIn, this, syncPasswordCard);
    connect(&_session, &OpenMeeting::SessionManager::loggedOut, this, [this] {
        wipePasswordInputs();
        reject();
    });
    connect(&_session, &OpenMeeting::SessionManager::authenticationReset, this, [this] {
        wipePasswordInputs();
        reject();
    });

    // 3. Self-only Historical Employee Numbers & Org Removal Records (View + Delegate + Model)
    _historySection = new QWidget(body);
    auto *histLayout = new QVBoxLayout(_historySection);
    histLayout->setContentsMargins(0, 0, 0, 0);
    histLayout->setSpacing(6);

    auto *histTitle = new QLabel(
        QCoreApplication::translate("MeetingUI", "My Employee No. & Organization History (Only Visible to You)"),
        _historySection);
    histTitle->setObjectName(QStringLiteral("profileSectionTitle"));
    Style::setTypographyRole(*histTitle, Style::TypographyRole::BodyMedium);
    histLayout->addWidget(histTitle);

    _historyModel = new OrgHistoryListModel(this);
    _historyDelegate = new OrgHistoryItemDelegate(this);
    _historyListView = new QListView(_historySection);
    _historyListView->setObjectName(QStringLiteral("profileOrgHistoryView"));
    _historyListView->setModel(_historyModel);
    _historyListView->setItemDelegate(_historyDelegate);
    _historyListView->setSelectionMode(QAbstractItemView::NoSelection);
    _historyListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _historyListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _historyListView->setFrameShape(QFrame::NoFrame);
    _historyListView->setMinimumHeight(110);
    Style::setSurfaceRole(*_historyListView, Style::SurfaceRole::Card);
    if (auto *vp = _historyListView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    histLayout->addWidget(_historyListView, 1);

    _historySection->hide();
    root->addWidget(_historySection, 1);

    // Status + Footer Buttons
    _statusLabel = new QLabel(body);
    _statusLabel->setWordWrap(true);
    _statusLabel->setTextFormat(Qt::PlainText);
    Style::setTypographyRole(*_statusLabel, Style::TypographyRole::Caption);
    _statusLabel->hide();
    root->addWidget(_statusLabel);

    auto *closeBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Close"),
        Style::ControlRole::Secondary, false);
    closeBtn->setObjectName(QStringLiteral("profileCloseBtn"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    _saveBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Save Changes"),
        Style::ControlRole::Primary, true);
    _saveBtn->setObjectName(QStringLiteral("profileSaveBtn"));
    _saveBtn->setCursor(Qt::PointingHandCursor);
    connect(_saveBtn, &QPushButton::clicked, this, [this] { handleSave(); });

    connect(&_catalog, &OpenMeeting::ContactCatalogController::selfProfileChanged, this, [this] {
        populateFromCatalog(!_inputsDirty);
    });
    connect(&_catalog, &OpenMeeting::ContactCatalogController::orgTreeChanged, this, [this] {
        populateFromCatalog(false);
    });
    connect(&_session, &OpenMeeting::SessionManager::sessionInvalidated,
            this, [this](OpenMeeting::SessionInvalidationReason) {
                wipePasswordInputs();
                reject();
            });
    connect(&_session, &OpenMeeting::SessionManager::authenticationReset,
            this, [this]() {
                wipePasswordInputs();
                reject();
            });
    connect(&_session, &OpenMeeting::SessionManager::loggedOut,
            this, [this]() {
                wipePasswordInputs();
                reject();
            });

    applyThemeStyles();
    Theme::observeChanges(*this, [this] { applyThemeStyles(); });

    populateFromCatalog(true);
    _catalog.fetchUserProfile(_session.userId());
}

void UserProfileDialog::applyThemeStyles() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark : Theme::Tone::Light;
    Theme::setTone(*this, tone);
    Theme::styleChoiceControls(*this, tone);

    if (_historyListView && _historyListView->viewport()) {
        _historyListView->viewport()->update();
    }
    update();
}

void UserProfileDialog::populateFromCatalog(bool overwriteInputs) {
    OpenMeeting::UserProfile prof;
    if (_catalog.selfProfile()) {
        prof = *_catalog.selfProfile();
    } else if (const auto cached = _catalog.findProfile(_session.userId())) {
        prof = *cached;
    } else {
        prof.userId = _session.userId();
        prof.nickname = _session.nickname();
        prof.account = _session.savedAccount();
    }

    _accountValue->setText(prof.account.isEmpty() ? QStringLiteral("—") : prof.account);
    _employeeNoValue->setText(prof.employeeNo.isEmpty() ? QStringLiteral("—") : prof.employeeNo);
    const QString deptText = resolveDeptText(prof, _catalog.departments());
    _deptValue->setText(deptText.isEmpty() ? QStringLiteral("—") : deptText);
    _jobTitleValue->setText(prof.jobTitle.isEmpty() ? QStringLiteral("—") : prof.jobTitle);

    if (overwriteInputs) {
        _nicknameEdit->setText(prof.nickname);
        _emailEdit->setText(prof.email);
        _phoneEdit->setText(prof.phone);
        _signatureEdit->setText(prof.signature);
        _inputsDirty = false;
    }

    _currentAvatarUrl = prof.avatarUrl.trimmed();
    if (!prof.userId.isEmpty()) {
        InitialsAvatarPainter::setUserAvatarUrl(prof.userId, _currentAvatarUrl);
    }
    if (auto *preview = static_cast<ProfileAvatarPreviewWidget *>(_avatarPreviewWidget)) {
        preview->setUser(
            prof.userId.isEmpty() ? _session.userId() : prof.userId,
            prof.displayName());
    }
    if (_resetAvatarBtn) {
        _resetAvatarBtn->setEnabled(!_uploadingAvatar && !_currentAvatarUrl.isEmpty());
    }
    if (_changeAvatarBtn) {
        _changeAvatarBtn->setEnabled(!_uploadingAvatar && !_session.isLocalOnlyGuestSession());
    }

    const auto &history = _catalog.selfOrgHistory();
    _historyModel->setRecords(history);
    _historySection->setVisible(!history.empty());
}

void UserProfileDialog::handleChooseAvatar() {
    if (_uploadingAvatar || _session.isLocalOnlyGuestSession()) return;
    if (!_session.isLoggedIn() || _session.authGeneration() != _expectedAuthGeneration) {
        reject();
        return;
    }
    const QPointer<UserProfileDialog> self(this);
    const quint64 expectedAuthGen = _session.authGeneration();
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Choose Avatar Image"),
        QString(),
        QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp)"));
    if (!self || !_session.isLoggedIn() || _session.authGeneration() != expectedAuthGen) {
        return;
    }
    if (filePath.isEmpty() || _uploadingAvatar || _session.isLocalOnlyGuestSession()) return;

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        setStatusSemanticState(_statusLabel, Style::SemanticState::Danger);
        _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Failed to read the selected image file."));
        _statusLabel->show();
        return;
    }

    const int side = std::min(img.width(), img.height());
    const QRect crop((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    const QImage scaled = img.copy(crop).scaled(
        256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QByteArray encoded;
    QString mimeType = QStringLiteral("image/png");
    {
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "PNG");
    }
    if (encoded.size() > 512 * 1024) {
        encoded.clear();
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "JPEG", 90);
        mimeType = QStringLiteral("image/jpeg");
    }

    _uploadingAvatar = true;
    if (_changeAvatarBtn) _changeAvatarBtn->setEnabled(false);
    if (_resetAvatarBtn) _resetAvatarBtn->setEnabled(false);
    setStatusSemanticState(_statusLabel, Style::SemanticState::Muted);
    _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Uploading avatar..."));
    _statusLabel->show();

    _session.httpClient().uploadMedia(
        encoded, mimeType, scaled.width(), scaled.height(),
        [self, expectedAuthGen](bool ok, const OpenMeeting::UploadedMediaInfo &info, const OpenMeeting::HttpError &err) {
            if (!self || !self->_session.isLoggedIn() ||
                self->_session.authGeneration() != expectedAuthGen) {
                return;
            }
            if (!ok || info.url.trimmed().isEmpty()) {
                self->_uploadingAvatar = false;
                if (self->_changeAvatarBtn) self->_changeAvatarBtn->setEnabled(true);
                if (self->_resetAvatarBtn) self->_resetAvatarBtn->setEnabled(!self->_currentAvatarUrl.isEmpty());
                setStatusSemanticState(self->_statusLabel, Style::SemanticState::Danger);
                self->_statusLabel->setText(OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to upload avatar.")));
                self->_statusLabel->show();
                return;
            }
            const QString newUrl = info.url.trimmed();
            self->_catalog.updateSelfProfile(
                std::nullopt, std::nullopt, std::nullopt, std::nullopt, newUrl,
                [self, expectedAuthGen, newUrl](bool saveOk, const OpenMeeting::UserProfile &prof, const OpenMeeting::HttpError &saveErr) {
                    if (!self || !self->_session.isLoggedIn() ||
                        self->_session.authGeneration() != expectedAuthGen) {
                        return;
                    }
                    self->_uploadingAvatar = false;
                    if (self->_changeAvatarBtn) self->_changeAvatarBtn->setEnabled(true);
                    if (saveOk) {
                        self->_currentAvatarUrl = prof.avatarUrl.trimmed().isEmpty() ? newUrl : prof.avatarUrl.trimmed();
                        InitialsAvatarPainter::setUserAvatarUrl(self->_session.userId(), self->_currentAvatarUrl);
                        if (self->_resetAvatarBtn) self->_resetAvatarBtn->setEnabled(!self->_currentAvatarUrl.isEmpty());
                        if (self->_avatarPreviewWidget) self->_avatarPreviewWidget->update();
                        setStatusSemanticState(self->_statusLabel, Style::SemanticState::Accent);
                        self->_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Avatar updated."));
                        self->_statusLabel->show();
                    } else {
                        if (self->_resetAvatarBtn) self->_resetAvatarBtn->setEnabled(!self->_currentAvatarUrl.isEmpty());
                        setStatusSemanticState(self->_statusLabel, Style::SemanticState::Danger);
                        self->_statusLabel->setText(OpenMeeting::localizedServerErrorMessage(
                            saveErr, QCoreApplication::translate("MeetingUI", "Failed to save avatar.")));
                        self->_statusLabel->show();
                    }
                });
        });
}

void UserProfileDialog::handleResetAvatar() {
    if (_uploadingAvatar || _currentAvatarUrl.isEmpty()) return;
    if (!_session.isLoggedIn() || _session.authGeneration() != _expectedAuthGeneration) {
        reject();
        return;
    }
    _uploadingAvatar = true;
    if (_changeAvatarBtn) _changeAvatarBtn->setEnabled(false);
    if (_resetAvatarBtn) _resetAvatarBtn->setEnabled(false);
    setStatusSemanticState(_statusLabel, Style::SemanticState::Muted);
    _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Resetting avatar..."));
    _statusLabel->show();

    const QPointer<UserProfileDialog> self(this);
    const std::uint64_t expectedAuthGen = _expectedAuthGeneration;
    _catalog.updateSelfProfile(
        std::nullopt, std::nullopt, std::nullopt, std::nullopt, QString(),
        [self, expectedAuthGen](bool ok, const OpenMeeting::UserProfile &, const OpenMeeting::HttpError &err) {
            if (!self) return;
            self->_uploadingAvatar = false;
            if (!self->_session.isLoggedIn() || self->_session.authGeneration() != expectedAuthGen) {
                self->reject();
                return;
            }
            if (self->_changeAvatarBtn) self->_changeAvatarBtn->setEnabled(true);
            if (ok) {
                self->_currentAvatarUrl.clear();
                InitialsAvatarPainter::setUserAvatarUrl(self->_session.userId(), QString());
                if (self->_resetAvatarBtn) self->_resetAvatarBtn->setEnabled(false);
                if (self->_avatarPreviewWidget) self->_avatarPreviewWidget->update();
                setStatusSemanticState(self->_statusLabel, Style::SemanticState::Accent);
                self->_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Avatar reset to default."));
                self->_statusLabel->show();
            } else {
                if (self->_resetAvatarBtn) self->_resetAvatarBtn->setEnabled(!self->_currentAvatarUrl.isEmpty());
                setStatusSemanticState(self->_statusLabel, Style::SemanticState::Danger);
                self->_statusLabel->setText(OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to reset avatar.")));
                self->_statusLabel->show();
            }
        });
}

void UserProfileDialog::handleSave() {
    if (_saving) return;
    if (!_session.isLoggedIn() || _session.authGeneration() != _expectedAuthGeneration) {
        reject();
        return;
    }
    const QString nickname = _nicknameEdit->text().trimmed();
    if (nickname.isEmpty()) {
        setStatusSemanticState(_statusLabel, Style::SemanticState::Danger);
        _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Nickname cannot be empty."));
        _statusLabel->show();
        return;
    }

    _saving = true;
    _saveBtn->setEnabled(false);
    setStatusSemanticState(_statusLabel, Style::SemanticState::Muted);
    _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Saving profile..."));
    _statusLabel->show();

    const QPointer<UserProfileDialog> self(this);
    _catalog.updateSelfProfile(
        nickname,
        _signatureEdit->text().trimmed(),
        _emailEdit->text().trimmed(),
        _phoneEdit->text().trimmed(),
        [self](bool ok, const OpenMeeting::UserProfile &, const OpenMeeting::HttpError &err) {
            if (!self) return;
            self->_saving = false;
            self->_saveBtn->setEnabled(true);
            if (ok) {
                self->_inputsDirty = false;
                setStatusSemanticState(self->_statusLabel, Style::SemanticState::Accent);
                self->_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Personal profile saved."));
                self->_statusLabel->show();
                self->populateFromCatalog(true);
            } else {
                setStatusSemanticState(self->_statusLabel, Style::SemanticState::Danger);
                self->_statusLabel->setText(OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to save profile.")));
                self->_statusLabel->show();
            }
        });
}

UserProfileDialog::~UserProfileDialog() {
    wipePasswordInputs();
}

void UserProfileDialog::done(int r) {
    wipePasswordInputs();
    AppDialog::done(r);
}

void UserProfileDialog::wipePasswordInputs() {
    wipeAndClearLineEdit(_currentPasswordEdit);
    wipeAndClearLineEdit(_newPasswordEdit);
    wipeAndClearLineEdit(_confirmPasswordEdit);
}

void UserProfileDialog::handleChangePassword() {
    if (_updatingPassword || _session.isGuestSession()) return;
    if (!_session.isLoggedIn() || _session.authGeneration() != _expectedAuthGeneration) {
        wipePasswordInputs();
        reject();
        return;
    }
    if (!_currentPasswordEdit || !_newPasswordEdit || !_confirmPasswordEdit) return;

    QString currentPwd = _currentPasswordEdit->text();
    QString newPwd = _newPasswordEdit->text();
    QString confirmPwd = _confirmPasswordEdit->text();
    const auto validation = OpenMeeting::validatePasswordUpdate(currentPwd, newPwd, confirmPwd);
    wipeQString(confirmPwd);

    if (validation != OpenMeeting::PasswordUpdateValidationError::None) {
        wipeQString(currentPwd);
        wipeQString(newPwd);
        setStatusSemanticState(_passwordStatusLabel, Style::SemanticState::Danger);
        _passwordStatusLabel->setText(OpenMeeting::passwordUpdateValidationMessage(validation));
        _passwordStatusLabel->show();
        return;
    }

    _updatingPassword = true;
    _passwordSubmitBtn->setEnabled(false);
    _currentPasswordEdit->setEnabled(false);
    _newPasswordEdit->setEnabled(false);
    _confirmPasswordEdit->setEnabled(false);
    setStatusSemanticState(_passwordStatusLabel, Style::SemanticState::Muted);
    _passwordStatusLabel->setText(QCoreApplication::translate("MeetingUI", "Updating login password..."));
    _passwordStatusLabel->show();

    const QPointer<UserProfileDialog> self(this);
    _session.updateUserPassword(
        currentPwd,
        newPwd,
        [self](bool ok, const QString &errMsg) {
            if (!self) return;
            self->_updatingPassword = false;
            self->wipePasswordInputs();
            self->_passwordSubmitBtn->setEnabled(true);
            self->_currentPasswordEdit->setEnabled(true);
            self->_newPasswordEdit->setEnabled(true);
            self->_confirmPasswordEdit->setEnabled(true);
            if (ok) {
                setStatusSemanticState(self->_passwordStatusLabel, Style::SemanticState::Accent);
                self->_passwordStatusLabel->setText(QCoreApplication::translate(
                    "MeetingUI", "Login password updated. Keep your new password safe."));
                self->_passwordStatusLabel->show();
                self->accept();
            } else {
                setStatusSemanticState(self->_passwordStatusLabel, Style::SemanticState::Danger);
                self->_passwordStatusLabel->setText(errMsg.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Failed to update password.")
                    : errMsg);
                self->_passwordStatusLabel->show();
                self->_currentPasswordEdit->setFocus();
            }
        });
    wipeQString(currentPwd);
    wipeQString(newPwd);
}

} // namespace MeetingUI
