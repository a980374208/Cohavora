// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "meeting_encryption_dialog.h"
#include "src/e2ee/media_encryption_status.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/visual_mode.h"
#include <QtCore/QAbstractTableModel>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QFontMetrics>
#include <QtGui/QLinearGradient>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QTableView>
#include <algorithm>
#include <array>
#include <functional>
#include <utility>
#include <vector>

namespace MeetingUI {

class EncryptionTracksTableModel final : public QAbstractTableModel {
public:
    using Row = std::array<QString, 5>;

    explicit EncryptionTracksTableModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent) {}

    void setHeaders(const QStringList& headers) {
        if (headers_ == headers) return;
        headers_ = headers;
        if (!headers_.isEmpty()) {
            emit headerDataChanged(Qt::Horizontal, 0, headers_.size() - 1);
        }
    }

    void setRows(std::vector<Row> rows) {
        const int oldCount = static_cast<int>(rows_.size());
        const int newCount = static_cast<int>(rows.size());
        const int common = std::min(oldCount, newCount);
        for (int row = 0; row < common; ++row) {
            auto& existing = rows_[static_cast<std::size_t>(row)];
            const auto& incoming = rows[static_cast<std::size_t>(row)];
            int minCol = 5;
            int maxCol = -1;
            for (int col = 0; col < 5; ++col) {
                if (existing[static_cast<std::size_t>(col)] != incoming[static_cast<std::size_t>(col)]) {
                    minCol = std::min(minCol, col);
                    maxCol = std::max(maxCol, col);
                }
            }
            if (maxCol >= minCol) {
                existing = incoming;
                emit dataChanged(index(row, minCol), index(row, maxCol),
                    {Qt::DisplayRole, Qt::EditRole, Qt::ToolTipRole});
            }
        }
        if (newCount < oldCount) {
            beginRemoveRows(QModelIndex(), newCount, oldCount - 1);
            rows_.resize(static_cast<std::size_t>(newCount));
            endRemoveRows();
        } else if (newCount > oldCount) {
            beginInsertRows(QModelIndex(), oldCount, newCount - 1);
            rows_.reserve(static_cast<std::size_t>(newCount));
            for (int row = oldCount; row < newCount; ++row) {
                rows_.push_back(std::move(rows[static_cast<std::size_t>(row)]));
            }
            endInsertRows();
        }
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : 5;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()
            || index.column() < 0 || index.column() >= 5) {
            return {};
        }
        const auto& val = rows_[static_cast<std::size_t>(index.row())][static_cast<std::size_t>(index.column())];
        if (role == Qt::DisplayRole || role == Qt::EditRole || role == Qt::ToolTipRole) {
            return val;
        }
        return {};
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole
            && section >= 0 && section < headers_.size()) {
            return headers_.at(section);
        }
        return QAbstractTableModel::headerData(section, orientation, role);
    }

private:
    QStringList headers_;
    std::vector<Row> rows_;
};

class EncryptionTracksItemDelegate final : public QStyledItemDelegate {
public:
    explicit EncryptionTracksItemDelegate(QObject* parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QFont& bodyFont = Style::fontFor(Style::TypographyRole::Body);
        const QSize base = QStyledItemDelegate::sizeHint(opt, index);
        const QFontMetrics fm(bodyFont);
        const int minW = fm.horizontalAdvance(opt.text) + kPadX * 2 + 6;
        const int minH = std::max(28, fm.height() + kPadY * 2);
        return QSize(std::max(base.width(), minW), std::max(base.height(), minH));
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        painter->save();
        painter->setRenderHint(QPainter::TextAntialiasing, true);

        const bool selected = opt.state.testFlag(QStyle::State_Selected);
        const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
        const bool focused = opt.state.testFlag(QStyle::State_HasFocus);
        const bool alternate = opt.features.testFlag(QStyleOptionViewItem::Alternate);
        const bool disabled = !opt.state.testFlag(QStyle::State_Enabled);
        const QPalette::ColorGroup cg = disabled ? QPalette::Disabled : QPalette::Active;

        if (selected) {
            Style::Primitives::drawPillSelection(
                *painter, QRectF(opt.rect).adjusted(2.0, 1.0, -2.0, -1.0), 5.0,
                AppTheme::color(AppTheme::ColorRole::AccentSoft));
        } else if (hovered) {
            Style::Primitives::drawPillSelection(
                *painter, QRectF(opt.rect).adjusted(2.0, 1.0, -2.0, -1.0), 5.0,
                AppTheme::color(AppTheme::ColorRole::Hover));
        } else if (alternate) {
            QColor altBg = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
            altBg.setAlphaF(0.45);
            painter->fillRect(opt.rect, altBg);
        }
        if (focused) {
            Style::Primitives::drawFocusRing(
                *painter, QRectF(opt.rect).adjusted(2.0, 1.0, -2.0, -1.0), 5.0,
                AppTheme::color(AppTheme::ColorRole::Accent), 0.72);
        }

        const QColor fg = disabled
            ? AppTheme::color(AppTheme::ColorRole::TextMuted)
            : (selected ? AppTheme::color(AppTheme::ColorRole::Accent)
                        : opt.palette.color(cg, QPalette::Text));
        const QFont& bodyFont = Style::fontFor(Style::TypographyRole::Body);
        painter->setFont(bodyFont);
        painter->setPen(fg);

        const QRect textRect = opt.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);
        if (textRect.isValid() && !opt.text.isEmpty()) {
            const QFontMetrics fm(bodyFont);
            const QString elided = fm.elidedText(opt.text, Qt::ElideRight, std::max(0, textRect.width()));
            painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, elided);
        }

        painter->restore();
    }

private:
    static constexpr int kPadX = 8;
    static constexpr int kPadY = 5;
};

// Policy and recovery UI. Installation alone never renders a verified/green lock.
class EncryptionBannerShadowOverlay final : public QWidget {
public:
    explicit EncryptionBannerShadowOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("meetingEncryptionPanelShadow"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
        setFixedHeight(8);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (width() <= 0 || height() <= 0) {
            return;
        }
        QPainter painter(this);
        const bool dark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
        painter.fillRect(
            0, 0, width(), 1,
            dark ? QColor(255, 255, 255, 24) : QColor(15, 23, 42, 20));
        QLinearGradient grad(0.0, 0.0, 0.0, static_cast<qreal>(height()));
        if (dark) {
            grad.setColorAt(0.0, QColor(0, 0, 0, 88));
            grad.setColorAt(0.45, QColor(0, 0, 0, 32));
            grad.setColorAt(1.0, QColor(0, 0, 0, 0));
        } else {
            grad.setColorAt(0.0, QColor(15, 23, 42, 34));
            grad.setColorAt(0.45, QColor(15, 23, 42, 12));
            grad.setColorAt(1.0, QColor(15, 23, 42, 0));
        }
        painter.fillRect(rect(), grad);
    }
};

class MeetingEncryptionPanel final : public QWidget {
public:
    static constexpr int kUnencryptedNoticeTimeoutMs = 3500;

    explicit MeetingEncryptionPanel(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("meetingEncryptionPanel"));
        unencryptedNoticeTimer_ = new QTimer(this);
        unencryptedNoticeTimer_->setObjectName(QStringLiteral("unencryptedNoticeTimer"));
        unencryptedNoticeTimer_->setSingleShot(true);
        unencryptedNoticeTimer_->setTimerType(Qt::PreciseTimer);
        unencryptedNoticeTimer_->setInterval(kUnencryptedNoticeTimeoutMs);
        connect(unencryptedNoticeTimer_, &QTimer::timeout, this, [this] {
            if (required_ || !connected_) return;
            unencryptedNoticeDismissed_ = true;
            hide();
        });
        setAutoFillBackground(false);
        setAttribute(Qt::WA_StyledBackground, false);
        Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(12, 4, 12, 4);
        label_ = new QLabel(this);
        label_->setObjectName(QStringLiteral("encryptionPolicyStatus"));
        label_->setAutoFillBackground(false);
        Style::setSemanticState(*label_, Style::SemanticState::Normal);
        label_->setWordWrap(true);
        row->addWidget(label_, 1);
        media_ = new QLabel(this);
        media_->setObjectName(QStringLiteral("encryptionMediaStatus"));
        media_->setAutoFillBackground(false);
        Style::setSemanticState(*media_, Style::SemanticState::Normal);
        media_->setWordWrap(true);
        row->addWidget(media_, 1);
        syncTextColors();
        AppTheme::observeChanges(*this, [this] {
            syncTextColors();
            update();
        });
        details_ = new QPushButton(trText("Protection details"), this);
        details_->setObjectName(QStringLiteral("encryptionProtectionDetails"));
        Style::setControlRole(*details_, Style::ControlRole::Secondary);
        Style::setSizeVariant(*details_, Style::SizeVariant::Compact);
        row->addWidget(details_);
        connect(details_, &QPushButton::clicked, this, [this] {
            if (!required_ || !connected_) return;
            if (detailsDialog_) { detailsDialog_->raise(); detailsDialog_->activateWindow(); return; }
            Window::AppDialogOptions opts;
            opts.preferredSize = QSize(820, 360);
            opts.resizable = true;
            opts.showMinimizeButton = true;
            opts.showMaximizeButton = true;
            opts.adaptiveScroll = false;
            opts.effectScene = Cohavora::Effects::Scene::Panel;
            auto* dialog = new Window::AppDialog(this, opts);
            detailsDialog_ = dialog;
            dialog->setObjectName(QStringLiteral("encryptionProtectionDetailsDialog"));
            dialog->setWindowFlags((dialog->windowFlags() & ~Qt::WindowType_Mask) | Qt::Window);
            dialog->setModal(false);
            dialog->setWindowModality(Qt::NonModal);
            dialog->setDialogTitle(trText("Protection details"));
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            connect(dialog, &QDialog::finished, this, [this, dialog](int) {
                if (detailsDialog_ == dialog) { detailsDialog_.clear(); table_.clear(); tableModel_.clear(); }
            });
            AppTheme::setTone(*dialog, AppTheme::effectiveTheme() == AppTheme::Theme::Dark
                ? AppTheme::Tone::Dark : AppTheme::Tone::Light);
            auto* layout = dialog->contentLayout();
            layout->setContentsMargins(16, 14, 16, 14);
            layout->setSpacing(10);
            auto* scope = new QLabel(trText("Only this client's active media is shown. This does not verify every participant or the whole room."), dialog->contentWidget());
            Style::setTypographyRole(*scope, Style::TypographyRole::Caption);
            Style::setSemanticState(*scope, Style::SemanticState::Muted);
            scope->setWordWrap(true);
            layout->addWidget(scope);
            table_ = new QTableView(dialog->contentWidget());
            table_->setObjectName(QStringLiteral("encryptionProtectionTracks"));
            table_->setFrameShape(QFrame::NoFrame);
            table_->setAutoFillBackground(false);
            Style::setSurfaceRole(*table_, Style::SurfaceRole::ContentTransparent);
            if (auto* vp = table_->viewport()) {
                vp->setAutoFillBackground(false);
                Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
            }
            tableModel_ = new EncryptionTracksTableModel(table_);
            tableModel_->setHeaders({trText("Participant"), trText("Track"), trText("Direction"), trText("Media"), trText("Protection")});
            table_->setModel(tableModel_);
            table_->setItemDelegate(new EncryptionTracksItemDelegate(table_));
            table_->setMouseTracking(true);
            table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table_->setSelectionBehavior(QAbstractItemView::SelectRows);
            table_->setAlternatingRowColors(true);
            table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
            table_->horizontalHeader()->setStretchLastSection(true);
            table_->verticalHeader()->hide();
            layout->addWidget(table_, 1);
            populateDetails();
            dialog->show();
        });
        recover_ = new QPushButton(trText("Re-enter encryption key"), this);
        recover_->setObjectName(QStringLiteral("reenterEncryptionKey"));
        recover_->setProperty("meetingUiRole", "secondary");
        Style::setControlRole(*recover_, Style::ControlRole::Secondary);
        Style::setSizeVariant(*recover_, Style::SizeVariant::Compact);
        row->addWidget(recover_);
        connect(recover_, &QPushButton::clicked, this, [this] {
            if (!canRecover_ || dialog_) return;
            dialog_ = new MeetingEncryptionDialog(this, true);
            dialog_->setAttribute(Qt::WA_DeleteOnClose);
            recover_->setEnabled(false);
            const auto dialog = dialog_;
            connect(dialog, &QDialog::finished, this, [this, dialog](int result) {
                dialog_.clear();
                auto request = dialog ? dialog->takeRequest() : std::nullopt;
                if (result != QDialog::Accepted || !request) {
                    recover_->setEnabled(canRecover_);
                    return;
                }
                if (!canRecover_ || !handler_) {
                    request->Revoke();
                    recover_->setEnabled(canRecover_);
                    return;
                }
                canRecover_ = false;
                clearMediaStatus();
                label_->setText(trText("Installing encryption key..."));
                // The callback may synchronously destroy this panel.
                const auto handler = handler_;
                handler(std::move(request->secret));
            });
            dialog_->open();
        });
        setSession(false, false, false);
    }
    void setRecoveryHandler(std::function<void(std::shared_ptr<livekit::MeetingSecretHandle>)> handler) {
        handler_ = std::move(handler);
    }
    void setSession(bool required, bool connected, bool canRecover) {
        const bool changed = !initialized_ || required_ != required || connected_ != connected;
        initialized_ = true;
        required_ = required;
        connected_ = connected;
        if (changed) clearMediaStatus();
        canRecover_ = required && connected && canRecover;
        if ((!required || !connected) && dialog_) dialog_->reject();
        recover_->setVisible(required);
        details_->setVisible(required);
        details_->setEnabled(required && connected);
        recover_->setEnabled(canRecover_ && !dialog_);
        if (changed) label_->setText(!required ? trText("End-to-end encryption is off.") :
            connected ? trText("End-to-end encryption required; media verification pending.") :
                        trText("Waiting for connection; encryption verification pending."));
        if (changed) {
            unencryptedNoticeTimer_->stop();
            restoreDismissedNotice();
            // Start once on meeting entry. Participant/media refreshes must not
            // extend the deadline, and encrypted/recovery states never expire.
            if (!required && connected) unencryptedNoticeTimer_->start();
        }
    }
    void setInstallResult(bool installed, bool canRecover) {
        unencryptedNoticeTimer_->stop();
        restoreDismissedNotice();
        canRecover_ = canRecover;
        recover_->setEnabled(canRecover_ && !dialog_);
        label_->setText(installed ? trText("Key installed; media verification pending.") :
            trText("Key could not be installed. Re-enter the shared key."));
    }
    [[nodiscard]] QString policyStatusText() const { return label_ ? label_->text() : QString(); }
    [[nodiscard]] QString mediaStatusText() const { return media_ ? media_->text() : QString(); }
    [[nodiscard]] bool recoverButtonVisible() const { return recover_ && recover_->isVisibleTo(const_cast<MeetingEncryptionPanel*>(this)); }
    void setMediaStatus(const livekit::MediaEncryptionStatus& status) {
        if (!required_ || !connected_) return;
        mediaStatus_ = status;
        populateDetails();
        if (!status.enabled) {
            label_->setText(trText("End-to-end encryption required; media verification pending."));
            media_->setText(trText("Media encryption is unavailable."));
            return;
        }
        unsigned sending = 0, receiving = 0, waiting = 0, failed = 0;
        unsigned protectedSending = 0, protectedReceiving = 0;
        for (const auto& track : status.tracks) {
            track.receiving ? ++receiving : ++sending;
            const bool error = track.report == livekit::MediaCryptorReport::MissingKey ||
                track.report == livekit::MediaCryptorReport::Failed;
            if (error) ++failed;
            if (!error && track.protected_after_current_install)
                track.receiving ? ++protectedReceiving : ++protectedSending;
            else ++waiting;
        }
        label_->setText(!status.tracks.empty() && !waiting && !failed ?
            trText("End-to-end protection observed on this client's active media.") :
            trText("End-to-end encryption required; media verification pending."));
        media_->setText(trText("Media protection: sending %1/%2, receiving %3/%4; pending %5; errors %6.")
            .arg(protectedSending).arg(sending).arg(protectedReceiving).arg(receiving).arg(waiting).arg(failed));
    }
    void clearMediaStatus() {
        mediaStatus_ = {};
        media_->clear();
        populateDetails();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto gp = Style::resolveGlassPalette();
        const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
        const bool roomFxOn = AppTheme::inMeetingVisualEffectsEnabled()
            && AppTheme::visualMode() != AppTheme::VisualMode::Simple;
        bool hasParentFx = false;
        if (const auto* parent = parentWidget()) {
            if (const auto* bg = parent->findChild<QWidget*>(
                    QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly);
                bg && bg->isVisible()) {
                hasParentFx = true;
            }
        }
        if (roomFxOn && hasParentFx) {
            QColor tint = gp.banner;
            tint.setAlpha(isDark ? 58 : 84);
            p.fillRect(rect(), tint);
            p.setPen(gp.borderSubtle.isValid() ? gp.borderSubtle : gp.border);
            p.drawLine(0, height() - 1, width(), height() - 1);
        } else {
            p.fillRect(rect(), AppTheme::color(AppTheme::ColorRole::Surface));
            p.setPen(AppTheme::color(AppTheme::ColorRole::Border));
            p.drawLine(0, height() - 1, width(), height() - 1);
        }
    }
private:
    void syncTextColors() {
        const QColor primary = AppTheme::color(AppTheme::ColorRole::Text);
        const QColor secondary = AppTheme::color(AppTheme::ColorRole::TextSecondary);
        if (label_) {
            QPalette pal = label_->palette();
            pal.setColor(QPalette::WindowText, primary);
            pal.setColor(QPalette::Text, primary);
            label_->setPalette(pal);
        }
        if (media_) {
            QPalette pal = media_->palette();
            pal.setColor(QPalette::WindowText, secondary);
            pal.setColor(QPalette::Text, secondary);
            media_->setPalette(pal);
        }
    }
    void restoreDismissedNotice() {
        if (!unencryptedNoticeDismissed_) return;
        unencryptedNoticeDismissed_ = false;
        show();
    }
    void populateDetails() {
        if (!table_ || !tableModel_) return;
        std::vector<EncryptionTracksTableModel::Row> rows;
        rows.reserve(mediaStatus_.tracks.size());
        for (const auto& track : mediaStatus_.tracks) {
            const char* protection = track.report == livekit::MediaCryptorReport::MissingKey ? "Missing key" :
                track.report == livekit::MediaCryptorReport::Failed ? "Protection failed" :
                track.protected_after_current_install ? "Protected frame observed" : "Verification pending";
            rows.push_back({
                QString::fromStdString(track.participant_identity),
                QString::fromStdString(track.track_id),
                trText(track.receiving ? "Receiving" : "Sending"),
                trText(track.video ? "Video" : "Audio"),
                trText(protection),
            });
        }
        tableModel_->setRows(std::move(rows));
    }
    static QString trText(const char* text) { return QCoreApplication::translate("MeetingUI", text); }
    QLabel* label_ = nullptr;
    QLabel* media_ = nullptr;
    QPushButton* recover_ = nullptr;
    QPushButton* details_ = nullptr;
    QTimer* unencryptedNoticeTimer_ = nullptr;
    QPointer<QDialog> detailsDialog_;
    QPointer<QTableView> table_;
    QPointer<EncryptionTracksTableModel> tableModel_;
    livekit::MediaEncryptionStatus mediaStatus_;
    QPointer<MeetingEncryptionDialog> dialog_;
    bool canRecover_ = false;
    bool initialized_ = false;
    bool required_ = false;
    bool connected_ = false;
    bool unencryptedNoticeDismissed_ = false;
    std::function<void(std::shared_ptr<livekit::MeetingSecretHandle>)> handler_;
};
}
