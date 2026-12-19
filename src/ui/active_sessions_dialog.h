// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/http_types.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QList>
#include <QtWidgets/QStyledItemDelegate>

class QLabel;
class QListView;
class QPushButton;

namespace OpenMeeting {
class SessionManager;
}

namespace MeetingUI {

class ActiveSessionsModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        SessionIdRole = Qt::UserRole + 1,
        DeviceNameRole,
        PlatformRole,
        AppVersionRole,
        LastActiveMsRole,
        CreatedAtMsRole,
        IsCurrentRole,
        OnlineRole,
    };

    explicit ActiveSessionsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setSessions(const QList<OpenMeeting::ActiveSessionInfo> &sessions);
    int sessionCount() const { return static_cast<int>(_items.size()); }

private:
    QList<OpenMeeting::ActiveSessionInfo> _items;
};

class ActiveSessionItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ActiveSessionItemDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event,
                     QAbstractItemModel *model,
                     const QStyleOptionViewItem &option,
                     const QModelIndex &index) override;

    static QString platformDisplayName(const QString &platform);

signals:
    void revokeRequested(const QString &sessionId);

private:
    static QRect cardRectForItem(const QRect &itemRect);
    static QRect revokeButtonRect(const QRect &cardRect);

    int _hoveredRow = -1;
};

class ActiveSessionsDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    explicit ActiveSessionsDialog(OpenMeeting::SessionManager &session, QWidget *parent = nullptr);

protected:
    void retranslateUi() override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshFromServer();
    void syncModel(const QList<OpenMeeting::ActiveSessionInfo> &sessions);
    void handleRevokeSession(const QString &sessionId);
    void revokeSelectedSession();
    void updateRevokeSelectedButtonState();
    void applyTheme();

    OpenMeeting::SessionManager &_session;
    ActiveSessionsModel *_model = nullptr;
    ActiveSessionItemDelegate *_delegate = nullptr;
    QListView *_listView = nullptr;
    QLabel *_titleLabel = nullptr;
    QLabel *_summaryLabel = nullptr;
    QLabel *_statusLabel = nullptr;
    QPushButton *_refreshButton = nullptr;
    QPushButton *_revokeSelectedButton = nullptr;
    QPushButton *_closeButton = nullptr;
    bool _revoking = false;
};

} // namespace MeetingUI
