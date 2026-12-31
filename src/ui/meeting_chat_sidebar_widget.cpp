// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_chat_sidebar_widget.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include "src/core/chat_attachment_core.h"
#include "src/core/meeting_chat_store.h"
#include "base/platform/base_platform_file_utilities.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/image_preview_dialog.h"
#include "src/ui/meeting_chat_item_delegate.h"
#include "src/ui/meeting_chat_model.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/window/app_surface_host.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QEvent>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QDesktopServices>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QResizeEvent>
#include <QtGui/QShowEvent>
#include <QtGui/QTextDocument>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QSizePolicy>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <vector>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;
namespace Style = MeetingUI::Style;

namespace {

constexpr qint64 kRecallWindowMs = 120 * 1000;

bool canRecall(const ChatMessageItem &item) {
    return !item.id.isEmpty() && !item.isRecalled && item.isMine && item.status == MessageSendStatus::Sent &&
        (item.timestamp <= 0 || QDateTime::currentMSecsSinceEpoch() - item.timestamp <= kRecallWindowMs);
}
constexpr qint64 kMaxMediaFileBytes = 15LL * 1024 * 1024;

struct ConfirmFileEntry {
    QString name;
    QString sizeText;
    QString kindIcon;
    bool oversize = false;
};

class ConfirmFileListModel final : public QAbstractListModel {
public:
    explicit ConfirmFileListModel(std::vector<ConfirmFileEntry> entries, QObject *parent = nullptr)
        : QAbstractListModel(parent), _entries(std::move(entries)) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_entries.size());
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_entries.size())) {
            return {};
        }
        const auto &e = _entries[static_cast<std::size_t>(index.row())];
        switch (role) {
        case Qt::DisplayRole:
            return e.name;
        case Qt::UserRole + 1:
            return e.sizeText;
        case Qt::UserRole + 2:
            return e.kindIcon;
        case Qt::UserRole + 3:
            return e.oversize;
        default:
            return {};
        }
    }

private:
    std::vector<ConfirmFileEntry> _entries;
};

class ConfirmFileItemDelegate final : public QStyledItemDelegate {
public:
    explicit ConfirmFileItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return QSize(std::max(240, option.rect.width()), 34);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        if (!painter || !index.isValid()) return;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect r = option.rect.adjusted(4, 2, -4, -2);
        const bool oversize = index.data(Qt::UserRole + 3).toBool();
        QColor bg = Theme::color(Theme::ColorRole::Surface);
        QColor border = Theme::color(Theme::ColorRole::Border);
        if (oversize) {
            bg = Theme::color(Theme::ColorRole::Danger);
            bg.setAlpha(38);
            border = Theme::color(Theme::ColorRole::Danger);
        }
        painter->setPen(QPen(border, 1));
        painter->setBrush(bg);
        painter->drawRoundedRect(r, 4, 4);

        const QString icon = index.data(Qt::UserRole + 2).toString();
        const QString name = index.data(Qt::DisplayRole).toString();
        const QString sizeText = index.data(Qt::UserRole + 1).toString();

        QFontMetrics fm(option.font);
        const int sizeW = std::min(120, fm.horizontalAdvance(sizeText) + 12);
        const QRect iconRect(r.left() + 8, r.top(), 20, r.height());
        const QRect sizeRect(r.right() - sizeW - 8, r.top(), sizeW, r.height());
        const QRect nameRect(iconRect.right() + 6, r.top(), std::max(40, sizeRect.left() - iconRect.right() - 12), r.height());

        painter->setPen(Theme::color(Theme::ColorRole::Text));
        painter->drawText(iconRect, Qt::AlignCenter, icon);
        painter->setPen(oversize ? Theme::color(Theme::ColorRole::Danger) : Theme::color(Theme::ColorRole::Text));
        painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(name, Qt::ElideMiddle, nameRect.width()));
        painter->setPen(oversize ? Theme::color(Theme::ColorRole::Danger) : Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(sizeRect, Qt::AlignRight | Qt::AlignVCenter, sizeText);

        painter->restore();
    }
};

class ChatGlassTint final : public QWidget {
public:
    explicit ChatGlassTint(QWidget *parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("ChatGlassTint"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        const auto *parent = parentWidget();
        const auto *bg = parent
            ? parent->findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)
            : nullptr;
        if (!bg || !bg->isVisible()) {
            return;
        }
        QPainter p(this);
        p.fillRect(rect(), Style::resolveGlassPalette().sidebar);
    }
};

class ChatLeftEdgeShadowStrip final : public QWidget {
public:
    explicit ChatLeftEdgeShadowStrip(QWidget *parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("ChatLeftEdgeShadow"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        if (width() <= 0 || height() <= 0) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);

        const QColor borderColor = Theme::color(Theme::ColorRole::Border);
        p.setPen(QPen(borderColor, 1));
        p.drawLine(0, 0, 0, height());
        p.drawLine(1, 0, 1, height());

        QLinearGradient shadow(2, 0, 10, 0);
        shadow.setColorAt(0.0, QColor(0, 0, 0, 45));
        shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(QRect(2, 0, 8, height()), shadow);
    }
};

class ChatAccessibleDecoration final : public QAccessibleWidget {
public:
    explicit ChatAccessibleDecoration(QWidget *widget)
        : QAccessibleWidget(widget, QAccessible::NoRole) {}
    int childCount() const override { return 0; }
    QAccessibleInterface *child(int) const override { return nullptr; }
    int indexOfChild(const QAccessibleInterface *) const override { return -1; }
    QAccessibleInterface *childAt(int, int) const override { return nullptr; }
    QRect rect() const override { return {}; }
    QAccessible::State state() const override {
        QAccessible::State s;
        s.invisible = true;
        return s;
    }
};

QAccessibleInterface *chatDecorationFactory(const QString &, QObject *object) {
    if (auto *tint = dynamic_cast<ChatGlassTint *>(object)) {
        return new ChatAccessibleDecoration(tint);
    }
    if (auto *strip = dynamic_cast<ChatLeftEdgeShadowStrip *>(object)) {
        return new ChatAccessibleDecoration(strip);
    }
    return nullptr;
}

void ensureChatAccessibleFactory() {
    static const bool installed = [] {
        QAccessible::installFactory(chatDecorationFactory);
        return true;
    }();
    Q_UNUSED(installed);
}

class ConfirmCardWidget final : public QWidget {
public:
    explicit ConfirmCardWidget(QWidget *parent = nullptr)
        : QWidget(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Card);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0,
            gp.card, gp.borderSubtle, gp.highlightInner);
    }
};

class FileExtBadgeWidget final : public QWidget {
public:
    FileExtBadgeWidget(QString label, QColor fill, QWidget *parent = nullptr)
        : QWidget(parent), label_(std::move(label)), fill_(fill) {
        setFixedSize(44, 44);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(fill_);
        p.drawRoundedRect(rect(), 8, 8);
        p.setFont(Style::fontFor(Style::TypographyRole::Caption));
        p.setPen(Style::contrastTextOn(fill_));
        p.drawText(rect(), Qt::AlignCenter, label_);
    }

private:
    QString label_;
    QColor fill_;
};

class DropOverlayBanner final : public QLabel {
public:
    explicit DropOverlayBanner(QWidget *parent = nullptr)
        : QLabel(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Popup);
        Style::setTypographyRole(*this, Style::TypographyRole::Subtitle);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        QColor fill = gp.popup;
        fill.setAlpha(235);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 10.0,
            fill, Theme::color(Theme::ColorRole::Accent), gp.highlightInner);
        QLabel::paintEvent(event);
    }
};

} // namespace

// ----------------------------------------------------
// ChatInputEdit implementation
// ----------------------------------------------------
ChatInputEdit::ChatInputEdit(QWidget *parent)
    : MeetingUI::ImePlaceholderPlainTextEdit(parent) {
    setManagedPlaceholderText(QCoreApplication::translate("MeetingUI", "Type a message... (Enter to send, Shift+Enter for a new line, Ctrl+V to paste an image)"));
    setMinimumHeight(56);
    setMaximumHeight(112);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    Style::setSurfaceRole(*this, Style::SurfaceRole::InputField);
    Style::setTypographyRole(*this, Style::TypographyRole::Body);
}

QSize ChatInputEdit::sizeHint() const {
    return QSize(240, 68);
}

void ChatInputEdit::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (!(e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) {
            emit sendTriggered();
            e->accept();
            return;
        }
    }
    MeetingUI::ImePlaceholderPlainTextEdit::keyPressEvent(e);
}

bool ChatInputEdit::canInsertFromMimeData(const QMimeData *source) const {
    if (!source) return false;
    return source->hasImage() || MeetingUI::ImePlaceholderPlainTextEdit::canInsertFromMimeData(source);
}

void ChatInputEdit::insertFromMimeData(const QMimeData *source) {
    if (source && source->hasImage()) {
        QImage img = qvariant_cast<QImage>(source->imageData());
        if (!img.isNull()) {
            emit imagePasted(img);
            return;
        }
    }
    MeetingUI::ImePlaceholderPlainTextEdit::insertFromMimeData(source);
}

// ----------------------------------------------------
// SendConfirmDialog implementation (MVD multi-file confirmation list)
// ----------------------------------------------------
SendConfirmDialog::SendConfirmDialog(const QStringList &filePaths, QWidget *parent)
    : MeetingUI::Window::AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(420, 360);
          opts.resizable = false;
          opts.adaptiveScroll = true;
          return opts;
      }()) {
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Confirm Send"));
    setupUi(filePaths);
}

void SendConfirmDialog::setupUi(const QStringList &filePaths) {
    auto *layout = contentLayout();
    layout->setContentsMargins(20, 16, 20, 12);
    layout->setSpacing(12);

    auto *titleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "📤 Send these files to the meeting chat?"), contentWidget());
    Style::setTypographyRole(*titleLabel, Style::TypographyRole::Subtitle);
    layout->addWidget(titleLabel);

    bool hasOversize = false;
    qint64 totalSize = 0;
    static const QStringList imgExts = {"png", "jpg", "jpeg", "bmp", "gif", "webp"};

    if (filePaths.size() == 1) {
        const QString path = filePaths.first();
        QFileInfo fi(path);
        totalSize = fi.size();
        if (totalSize > kMaxMediaFileBytes) {
            hasOversize = true;
        }

        const QString ext = fi.suffix().toLower();
        bool isImg = imgExts.contains(ext);

        if (isImg) {
            QImage img(path);
            if (!img.isNull()) {
                auto *imgCard = new ConfirmCardWidget(contentWidget());
                auto *cardLayout = new QVBoxLayout(imgCard);
                cardLayout->setContentsMargins(12, 12, 12, 12);
                cardLayout->setSpacing(8);

                auto *previewLabel = new QLabel(imgCard);
                previewLabel->setAlignment(Qt::AlignCenter);
                QPixmap pix = QPixmap::fromImage(img);
                previewLabel->setPixmap(pix.scaled(320, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                cardLayout->addWidget(previewLabel);

                auto *infoLabel = new QLabel(
                    QString::fromUtf8("%1\n%2 × %3  •  %4")
                        .arg(fi.fileName())
                        .arg(img.width())
                        .arg(img.height())
                        .arg(formatChatFileSize(fi.size())),
                    imgCard);
                infoLabel->setAlignment(Qt::AlignCenter);
                Style::setTypographyRole(*infoLabel, Style::TypographyRole::Caption);
                Style::setSemanticState(*infoLabel, Style::SemanticState::Muted);
                cardLayout->addWidget(infoLabel);
                layout->addWidget(imgCard);
            } else {
                isImg = false;
            }
        }

        if (!isImg) {
            auto *fileCard = new ConfirmCardWidget(contentWidget());
            auto *cardLayout = new QHBoxLayout(fileCard);
            cardLayout->setContentsMargins(14, 14, 14, 14);
            cardLayout->setSpacing(12);

            const QString extUpper = ext.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "FILE")
                : ext.left(4).toUpper();
            QColor badgeColor = Style::fileExtensionBadgeColor(ext.toUpper());
            if (!badgeColor.isValid()) {
                badgeColor = Theme::color(Theme::ColorRole::Accent);
            }
            auto *badge = new FileExtBadgeWidget(extUpper, badgeColor, fileCard);
            cardLayout->addWidget(badge);

            auto *textCol = new QVBoxLayout();
            textCol->setSpacing(4);
            auto *nameLabel = new QLabel(fi.fileName(), fileCard);
            Style::setTypographyRole(*nameLabel, Style::TypographyRole::BodyMedium);
            textCol->addWidget(nameLabel);

            auto *sizeLabel = new QLabel(formatChatFileSize(fi.size()), fileCard);
            Style::setTypographyRole(*sizeLabel, Style::TypographyRole::Caption);
            Style::setSemanticState(*sizeLabel, Style::SemanticState::Muted);
            textCol->addWidget(sizeLabel);

            cardLayout->addLayout(textCol, 1);
            layout->addWidget(fileCard);
        }
    } else {
        std::vector<ConfirmFileEntry> entries;
        entries.reserve(static_cast<std::size_t>(filePaths.size()));
        for (const QString &path : filePaths) {
            QFileInfo fi(path);
            totalSize += fi.size();
            const bool isItemOversize = (fi.size() > kMaxMediaFileBytes);
            if (isItemOversize) {
                hasOversize = true;
            }
            const QString ext = fi.suffix().toLower();
            entries.push_back({
                fi.fileName(),
                isItemOversize
                    ? QCoreApplication::translate("MeetingUI", "%1 (Too Large)").arg(formatChatFileSize(fi.size()))
                    : formatChatFileSize(fi.size()),
                isItemOversize ? QStringLiteral("❌") : (imgExts.contains(ext) ? QStringLiteral("🖼️") : QStringLiteral("📄")),
                isItemOversize,
            });
        }

        auto *fileListView = new QListView(contentWidget());
        fileListView->setObjectName(QStringLiteral("ConfirmFileListView"));
        fileListView->setFrameShape(QFrame::NoFrame);
        fileListView->setAutoFillBackground(false);
        Style::setSurfaceRole(*fileListView, Style::SurfaceRole::ContentTransparent);
        if (auto *vp = fileListView->viewport()) {
            vp->setAutoFillBackground(false);
            Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
        }
        fileListView->setModel(new ConfirmFileListModel(std::move(entries), fileListView));
        fileListView->setItemDelegate(new ConfirmFileItemDelegate(fileListView));
        fileListView->setUniformItemSizes(true);
        fileListView->setSelectionMode(QAbstractItemView::NoSelection);
        fileListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        fileListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        fileListView->setMaximumHeight(220);
        layout->addWidget(fileListView);

        auto *summaryLbl = new QLabel(
            QCoreApplication::translate("MeetingUI", "Files: %1 · Total size: %2")
                .arg(filePaths.size())
                .arg(formatChatFileSize(totalSize)),
            contentWidget());
        Style::setTypographyRole(*summaryLbl, Style::TypographyRole::Caption);
        Style::setSemanticState(*summaryLbl, Style::SemanticState::Muted);
        layout->addWidget(summaryLbl);
    }

    if (hasOversize) {
        const QString warnText = (filePaths.size() == 1)
            ? QCoreApplication::translate("MeetingUI", "❌ This file exceeds the 15 MB limit (size: %1) and cannot be sent.").arg(formatChatFileSize(totalSize))
            : QCoreApplication::translate("MeetingUI", "❌ The list contains files larger than the 15 MB per-file limit. Sending is disabled.");
        auto *warnLbl = new QLabel(warnText, contentWidget());
        warnLbl->setWordWrap(true);
        Style::setTypographyRole(*warnLbl, Style::TypographyRole::Caption);
        Style::setSemanticState(*warnLbl, Style::SemanticState::Danger);
        layout->addWidget(warnLbl);
    }

    auto *cancelBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Cancel"),
        Style::ControlRole::Secondary,
        false);
    cancelBtn->setObjectName("CancelBtn");
    cancelBtn->setCursor(Qt::PointingHandCursor);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *sendBtn = addActionButton(
        QCoreApplication::translate("MeetingUI", "Send Files"),
        Style::ControlRole::Primary,
        !hasOversize);
    sendBtn->setObjectName("SendBtn");
    sendBtn->setCursor(Qt::PointingHandCursor);
    if (hasOversize) {
        sendBtn->setEnabled(false);
        sendBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Files larger than 15 MB cannot be sent"));
    }
    connect(sendBtn, &QPushButton::clicked, this, &QDialog::accept);
}

// ----------------------------------------------------
// MeetingChatSidebarWidget implementation
// ----------------------------------------------------
MeetingChatSidebarWidget::MeetingChatSidebarWidget(QWidget *parent)
    : QWidget(parent) {
    ensureChatAccessibleFactory();
    Theme::setTone(*this, Theme::Tone::Dark);
    setupUi();
    Theme::observeChanges(*this, [this]() { syncThemeVisuals(); });
    syncThemeVisuals();
    syncStandaloneSurfaceHost();
}

void MeetingChatSidebarWidget::showImagePreviewDialog(const QImage &img, const QString &title, QWidget *parent) {
    MeetingUI::showImagePreviewDialog(img, title, parent, QStringLiteral("chatPreviewSaveDialog"));
}

void MeetingChatSidebarWidget::setupUi() {
    setMinimumWidth(280);
    Style::setSurfaceRole(*this, Style::SurfaceRole::Sidebar);
    setObjectName("ChatSidebar");

    _glassTint = new ChatGlassTint(this);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(2, 0, 0, 0);
    rootLayout->setSpacing(0);

    // 1. Top Header (title + search toggle + export + close)
    auto *headerWidget = new QWidget(this);
    headerWidget->setObjectName(QStringLiteral("ChatHeader"));
    Style::setSurfaceRole(*headerWidget, Style::SurfaceRole::ContentTransparent);
    headerWidget->setMinimumHeight(56);
    headerWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(16, 6, 10, 6);
    headerLayout->setSpacing(6);

    _titleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Meeting Chat"), headerWidget);
    _titleLabel->setObjectName("ChatTitle");
    _titleLabel->setWordWrap(false);
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Subtitle);
    headerLayout->addWidget(_titleLabel);

    headerLayout->addStretch(1);

    _searchToggleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Search"), headerWidget);
    _searchToggleBtn->setObjectName(QStringLiteral("ChatHeaderActionBtn"));
    _searchToggleBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Search chat messages"));
    _searchToggleBtn->setCursor(Qt::PointingHandCursor);
    _searchToggleBtn->setCheckable(true);
    Style::setControlRole(*_searchToggleBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_searchToggleBtn, Style::SizeVariant::Compact);
    connect(_searchToggleBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::onSearchToggleClicked);
    headerLayout->addWidget(_searchToggleBtn);

    _exportBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Export"), headerWidget);
    _exportBtn->setObjectName(QStringLiteral("ChatHeaderActionBtn"));
    _exportBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Export chat history to Markdown"));
    _exportBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_exportBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_exportBtn, Style::SizeVariant::Compact);
    connect(_exportBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::onExportMarkdownClicked);
    headerLayout->addWidget(_exportBtn);

    _closeBtn = new QPushButton("✕", headerWidget);
    _closeBtn->setObjectName("CloseBtn");
    _closeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close"));
    _closeBtn->setToolTip(_closeBtn->accessibleName());
    _closeBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_closeBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeBtn, Style::SizeVariant::Compact);
    connect(_closeBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::closeRequested);
    headerLayout->addWidget(_closeBtn);

    rootLayout->addWidget(headerWidget);

    // 1.5 Collapsible search bar
    _searchBarWidget = new QWidget(this);
    _searchBarWidget->setObjectName(QStringLiteral("ChatSearchBar"));
    Style::setSurfaceRole(*_searchBarWidget, Style::SurfaceRole::ContentTransparent);
    _searchBarWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *searchLayout = new QHBoxLayout(_searchBarWidget);
    searchLayout->setContentsMargins(12, 8, 12, 8);
    _searchEdit = new QLineEdit(_searchBarWidget);
    _searchEdit->setObjectName(QStringLiteral("ChatSearchEdit"));
    _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search messages or senders..."));
    _searchEdit->setClearButtonEnabled(true);
    Style::setSurfaceRole(*_searchEdit, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*_searchEdit, Style::SizeVariant::Normal);
    searchLayout->addWidget(_searchEdit);
    _searchBarWidget->hide();
    rootLayout->addWidget(_searchBarWidget);

    // 2. Message MVD list viewport (QListView + MeetingChatModel + Proxy + Delegate)
    _model = new MeetingChatModel(this);
    _proxyModel = new MeetingChatFilterProxyModel(this);
    _proxyModel->setSourceModel(_model);

    _listView = new QListView(this);
    _listView->setObjectName("MessageListView");
    _listView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Meeting Chat"));
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_listView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _listView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    _listView->setModel(_proxyModel);
    _listView->setUniformItemSizes(false);
    _listView->setLayoutMode(QListView::SinglePass);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setResizeMode(QListView::Adjust);
    _listView->setMouseTracking(true);
    _listView->setContextMenuPolicy(Qt::CustomContextMenu);

    _delegate = new MeetingChatItemDelegate(this);
    _listView->setItemDelegate(_delegate);
    rootLayout->addWidget(_listView, 1);

    _emptyStateLabel = new QLabel(
        QCoreApplication::translate(
            "MeetingUI",
            "No messages yet. Send text, images, or files to start the conversation."),
        this);
    _emptyStateLabel->setObjectName(QStringLiteral("ChatEmptyStateLabel"));
    Style::setTypographyRole(*_emptyStateLabel, Style::TypographyRole::Body);
    Style::setSemanticState(*_emptyStateLabel, Style::SemanticState::Muted);
    _emptyStateLabel->setWordWrap(true);
    _emptyStateLabel->setAlignment(Qt::AlignCenter);
    _emptyStateLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    _emptyStateLabel->setFocusPolicy(Qt::NoFocus);

    connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (_proxyModel) {
            _proxyModel->setSearchKeyword(text);
        }
    });
    connect(_delegate, &MeetingChatItemDelegate::retryClicked, this, [this](const QString &id) {
        const auto item = findMessage(id);
        if (!MeetingChatItemDelegate::canInvoke(MeetingChatItemDelegate::Action::Retry, item)) return;
        if (!retryRecipientAvailable(item)) {
            recipientUnavailable();
            return;
        }
        emit retryRequested(id);
    });
    connect(_delegate, &MeetingChatItemDelegate::imagePreviewRequested, this, &MeetingChatSidebarWidget::openImagePreviewForId);
    connect(_delegate, &MeetingChatItemDelegate::fileActionRequested, this, &MeetingChatSidebarWidget::handleFileActionForId);
    connect(_listView, &QListView::customContextMenuRequested, this, &MeetingChatSidebarWidget::onContextMenuRequested);

    if (auto *vBar = _listView->verticalScrollBar()) {
        connect(vBar, &QScrollBar::valueChanged, this, [this, vBar](int value) {
            _isAtBottom = (value >= vBar->maximum() - 25);
            if (_scrollToBottomBtn) {
                _scrollToBottomBtn->setVisible(!_isAtBottom && messageCount() > 0);
            }
        });
    }

    _relayoutTimer = new QTimer(this);
    _relayoutTimer->setSingleShot(true);
    connect(_relayoutTimer, &QTimer::timeout, this, [this]() {
        if (_listView) {
            _listView->doItemsLayout();
            if (_isAtBottom) {
                scrollToBottom();
            }
        }
    });

    // 3. Bottom input control area (including private-chat target selector)
    _inputContainer = new QWidget(this);
    _inputContainer->setObjectName("BottomInputPanel");
    Style::setSurfaceRole(*_inputContainer, Style::SurfaceRole::ContentTransparent);
    _inputContainer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *inputColLayout = new QVBoxLayout(_inputContainer);
    inputColLayout->setContentsMargins(12, 10, 12, 10);
    inputColLayout->setSpacing(8);

    auto *recipientRow = new QHBoxLayout();
    recipientRow->setContentsMargins(0, 0, 0, 0);
    recipientRow->setSpacing(6);
    auto *recipientLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Send to:"), _inputContainer);
    Style::setTypographyRole(*recipientLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*recipientLabel, Style::SemanticState::Muted);
    recipientRow->addWidget(recipientLabel);

    _recipientCombo = MeetingUI::createAccessibleComboBox(_inputContainer);
    _recipientCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send to:"));
    Style::setControlRole(*_recipientCombo, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*_recipientCombo, Style::SizeVariant::Compact);
    _recipientCombo->setObjectName(QStringLiteral("ChatRecipientCombo"));
    _recipientCombo->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Send to:"));
    _recipientCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    _recipientCombo->addItem(QCoreApplication::translate("MeetingUI", "Everyone"), QString());
    _recipientCombo->setCurrentIndex(0);
    recipientRow->addWidget(_recipientCombo, 1);
    inputColLayout->addLayout(recipientRow);

    _recipientNoticeLabel = new QLabel(_inputContainer);
    _recipientNoticeLabel->setObjectName(QStringLiteral("ChatRecipientNotice"));
    _recipientNoticeLabel->setWordWrap(true);
    Style::setTypographyRole(*_recipientNoticeLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_recipientNoticeLabel, Style::SemanticState::Muted);
    _recipientNoticeLabel->hide();
    inputColLayout->addWidget(_recipientNoticeLabel);

    _recipientNoticeTimer = new QTimer(this);
    _recipientNoticeTimer->setSingleShot(true);
    connect(_recipientNoticeTimer, &QTimer::timeout, this, [this]() {
        if (_recipientNoticeLabel) {
            _recipientNoticeLabel->hide();
        }
    });

    _inputEdit = new ChatInputEdit(_inputContainer);
    connect(_inputEdit, &ChatInputEdit::sendTriggered, this, &MeetingChatSidebarWidget::onSendClicked);
    connect(_inputEdit, &QPlainTextEdit::textChanged, this, &MeetingChatSidebarWidget::onTextChanged);
    connect(_inputEdit, &ChatInputEdit::imagePasted, this, &MeetingChatSidebarWidget::onImagePasted);
    inputColLayout->addWidget(_inputEdit);

    _scrollToBottomBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "New Messages ↓"), _inputContainer);
    _scrollToBottomBtn->setObjectName("ScrollDownBtn");
    _scrollToBottomBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_scrollToBottomBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_scrollToBottomBtn, Style::SizeVariant::Compact);
    _scrollToBottomBtn->hide();
    connect(_scrollToBottomBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::scrollToBottom);
    inputColLayout->addWidget(_scrollToBottomBtn, 0, Qt::AlignHCenter);

    auto *btnRowLayout = new QHBoxLayout();
    btnRowLayout->setContentsMargins(0, 0, 0, 0);
    btnRowLayout->setSpacing(6);

    _imageBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Image"), _inputContainer);
    _imageBtn->setObjectName("MediaBtn");
    _imageBtn->setProperty("composerAction", true);
    _imageBtn->setIconSize(QSize(14, 14));
    _imageBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Send an image"));
    _imageBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_imageBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_imageBtn, Style::SizeVariant::Compact);
    connect(_imageBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::onChooseImageClicked);
    btnRowLayout->addWidget(_imageBtn);

    _fileBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "File"), _inputContainer);
    _fileBtn->setObjectName("MediaBtn");
    _fileBtn->setProperty("composerAction", true);
    _fileBtn->setIconSize(QSize(14, 14));
    _fileBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Send an attachment"));
    _fileBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_fileBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_fileBtn, Style::SizeVariant::Compact);
    connect(_fileBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::onChooseFileClicked);
    btnRowLayout->addWidget(_fileBtn);

    btnRowLayout->addStretch();

    _sendBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Send"), _inputContainer);
    _sendBtn->setObjectName("SendBtn");
    _sendBtn->setMinimumWidth(64);
    _sendBtn->setCursor(Qt::PointingHandCursor);
    _sendBtn->setEnabled(false);
    Style::setControlRole(*_sendBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_sendBtn, Style::SizeVariant::Compact);
    connect(_sendBtn, &QPushButton::clicked, this, &MeetingChatSidebarWidget::onSendClicked);
    connect(_recipientCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        _recipientNoticeLabel->hide();
        onTextChanged();
    });
    btnRowLayout->addWidget(_sendBtn);

    inputColLayout->addLayout(btnRowLayout);
    rootLayout->addWidget(_inputContainer);

    // 4. Drag-and-drop receiver and floating hint overlay
    setAcceptDrops(true);
    _listView->setAcceptDrops(true);
    _listView->viewport()->setAcceptDrops(true);
    _inputContainer->setAcceptDrops(true);
    _inputEdit->setAcceptDrops(true);
    _inputEdit->viewport()->setAcceptDrops(true);

    _listView->installEventFilter(this);
    _listView->viewport()->installEventFilter(this);
    _inputContainer->installEventFilter(this);
    _inputEdit->installEventFilter(this);
    // QAbstractScrollArea delivers drag/drop to its viewport, not the editor.
    _inputEdit->viewport()->installEventFilter(this);

    _dropOverlay = new DropOverlayBanner(this);
    _dropOverlay->setObjectName("DropOverlay");
    _dropOverlay->setAlignment(Qt::AlignCenter);
    _dropOverlay->setWordWrap(true);
    _dropOverlay->setText(QCoreApplication::translate("MeetingUI", "📥 Drop to send files or images"));
    _dropOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    _dropOverlay->hide();

    _leftEdgeShadowStrip = new ChatLeftEdgeShadowStrip(this);
    updateInputEditHeight();
    updateEmptyState();
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::refreshHeaderTitle() {
    if (!_titleLabel) return;
    const int count = messageCount();
    if (count > 0) {
        _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting Chat (%1)").arg(count));
    } else {
        _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Meeting Chat"));
    }
    updateEmptyState();
}

void MeetingChatSidebarWidget::appendMessage(const ChatMessageItem &msg, const RemoteChatOrigin &origin) {
    if (!_model) return;
    // Remember the original addressee before insertion can notify direct slots.
    // Updating the row or merging history cannot grant a new retry target.
    if (msg.isMine && msg.isPrivate && !msg.id.isEmpty() && !_model->indexForMessage(msg.id).isValid()) {
        _privateTargets.insert(msg.id, SendTarget{_meetingId, msg.recipientIdentity,
                                                   availableRecipient(msg.recipientIdentity)});
    }
    _model->appendMessage(msg, origin);
    refreshHeaderTitle();

    if (_isAtBottom) {
        QTimer::singleShot(0, this, &MeetingChatSidebarWidget::scrollToBottom);
    } else if (_scrollToBottomBtn) {
        _scrollToBottomBtn->show();
    }
}

void MeetingChatSidebarWidget::setPersistedMessages(const QVector<ChatMessageItem> &messages) {
    if (!_model) return;
    _model->mergePersistedMessages(messages);
    refreshHeaderTitle();
    if (_isAtBottom) {
        QTimer::singleShot(0, this, &MeetingChatSidebarWidget::scrollToBottom);
    }
}

void MeetingChatSidebarWidget::updateMessageStatus(
    const QString &messageId,
    MessageSendStatus status,
    int progress,
    const QString &errorMessage) {
    if (!_model) return;
    _model->updateMessageStatus(messageId, status, progress, errorMessage);
}

void MeetingChatSidebarWidget::startReceivingMedia(
    const QString &transferId,
    const QString &senderId,
    const QString &senderName,
    const QString &mediaType,
    const QString &fileName,
    qint64 totalSize,
    int64_t seq,
    bool isPrivate,
    const QString &recipientIdentity,
    const QString &recipientName,
    uint64_t displayOrder,
    const RemoteChatSender &sender) {
    if (!_model) return;
    if (!transferId.isEmpty() && !_model->findMessage(transferId).id.isEmpty()) {
        return;
    }

    ChatMessageItem item;
    item.id = transferId;
    item.senderIdentity = senderId;
    item.senderName = senderName;
    item.type = (mediaType == QLatin1String("image")) ? ChatMessageType::Image : ChatMessageType::File;
    item.fileName = fileName;
    item.fileSize = totalSize;
    item.timestamp = QDateTime::currentMSecsSinceEpoch();
    item.seq = (seq > 0) ? seq : item.timestamp;
    item.displayOrder = displayOrder;
    item.isMine = false;
    item.status = MessageSendStatus::Receiving;
    item.progress = 0;
    item.isPrivate = isPrivate;
    item.recipientIdentity = recipientIdentity;
    item.recipientName = recipientName;

    appendMessage(item, {sender, RemoteChatOrigin::attachmentWireId(seq)});
}

void MeetingChatSidebarWidget::updateReceivingProgress(const QString &transferId, int progress) {
    if (_model) {
        _model->updateReceivingProgress(transferId, progress);
    }
}

void MeetingChatSidebarWidget::completeReceivingMedia(
    const QString &transferId,
    const QString & /*mediaType*/,
    const QString & /*fileName*/,
    const QByteArray &data) {
    if (_model) {
        _model->completeReceivingMedia(transferId, data);
    }
}

void MeetingChatSidebarWidget::failReceivingMedia(const QString &transferId, const QString &reason) {
    if (_model) {
        _model->failReceivingMedia(transferId, reason);
    }
}

QString MeetingChatSidebarWidget::takePendingLocalFilePath() {
    QString path = std::move(_pendingLocalFilePath);
    _pendingLocalFilePath.clear();
    return path;
}

bool MeetingChatSidebarWidget::setMessageLocalFilePath(const QString &messageId, const QString &localFilePath) {
    return _model ? _model->setMessageLocalFilePath(messageId, localFilePath) : false;
}

bool MeetingChatSidebarWidget::markMessageRecalled(
    const QString &messageId,
    const QString &actorIdentity,
    const QString &actorName,
    bool bypassSenderCheck) {
    if (!_model) {
        return false;
    }
    const QPointer<QListView> list(_listView);
    const bool updated = _model->markRecalled(messageId, actorIdentity, actorName, bypassSenderCheck);
    if (updated && list) list->doItemsLayout();
    return updated;
}

ChatRecallResult MeetingChatSidebarWidget::markRemoteRecalled(
    const RemoteChatOrigin &origin, bool isPrivate, const QString &recipientIdentity,
    const QString &actorName) {
    if (!_model) return {};
    const QPointer<QListView> list(_listView);
    const auto result = _model->markRemoteRecalled(origin, isPrivate, recipientIdentity, actorName);
    if (result.updated && list) list->doItemsLayout();
    return result;
}

MeetingChatSidebarWidget::Recipient MeetingChatSidebarWidget::availableRecipient(const QString &identity) const {
    const auto binding = _recipients.value(identity);
    if (!binding || !binding->native) return binding;
    const auto member = binding->ticket.lock();
    if (!member || !member->active.load(std::memory_order_acquire) || member->key.identity != identity.toStdString())
        return {};
    return binding;
}

MeetingChatSidebarWidget::Recipient MeetingChatSidebarWidget::messageRecipient(const ChatMessageItem &item) const {
    if (item.isMine || item.isRecalled || item.senderIdentity.isEmpty()) return {};
    const auto binding = availableRecipient(item.senderIdentity);
    const auto sender = _model->remoteSenderFor(item.id);
    if (!binding || !binding->native) return sender.valid() ? Recipient{} : binding;
    const auto member = binding->ticket.lock();
    if (!member || !sender.valid() || sender.identity != item.senderIdentity ||
        sender.room != member->key.native_room_generation || sender.incarnation != member->key.incarnation ||
        sender.sid != QString::fromStdString(member->key.sid)) return {};
    return binding;
}

bool MeetingChatSidebarWidget::retryRecipientAvailable(const ChatMessageItem &item) const {
    const auto target = _privateTargets.constFind(item.id);
    if (!item.isPrivate) return item.recipientIdentity.isEmpty() && target == _privateTargets.cend();
    const auto current = availableRecipient(item.recipientIdentity);
    if (!current) return false;
    if (target == _privateTargets.cend()) return !current->native;
    return target->meeting == _meetingId && target->identity == item.recipientIdentity &&
        (target->binding ? target->binding == current : !current->native);
}

MeetingChatSidebarWidget::SendTarget MeetingChatSidebarWidget::sendTarget() const {
    const auto id = currentRecipientIdentity();
    return {_meetingId, id, availableRecipient(id)};
}

bool MeetingChatSidebarWidget::confirmTarget(const SendTarget &target) {
    if (!_recipientCombo->signalsBlocked() && _meetingId == target.meeting &&
        (target.identity.isEmpty() ? _recipientCombo->currentIndex() == 0
            : target.binding && target.identity == currentRecipientIdentity() &&
              target.binding == availableRecipient(target.identity))) return true;
    recipientUnavailable();
    return false;
}

void MeetingChatSidebarWidget::recipientUnavailable() {
    showTransientStatusHint(QCoreApplication::translate(
        "MeetingUI", "Private recipient unavailable. Select a recipient before sending."));
}

void MeetingChatSidebarWidget::setParticipants(const std::vector<ParticipantInfo> &participants) {
    if (!_recipientCombo) return;
    const auto previous = sendTarget();
    int restoredIndex = _recipientCombo->currentIndex() == 0 ? 0 : -1;
    QHash<QString, Recipient> next;

    QSignalBlocker blocker(_recipientCombo);
    _recipientCombo->clear();
    _recipientCombo->addItem(QCoreApplication::translate("MeetingUI", "Everyone"), QString());

    for (const auto &p : participants) {
        if (p.isLocal || p.isAgent || p.identity.trimmed().isEmpty() || next.contains(p.identity)) continue;
        const livekit::ParticipantTicket empty;
        const bool native = p.participantKey != livekit::ParticipantKey{} ||
            p.participantTicket.owner_before(empty) || empty.owner_before(p.participantTicket);
        if (native && (p.participantKey.identity != p.identity.toStdString() ||
                       !livekit::IsParticipantTicketActive(p.participantTicket, p.participantKey))) continue;
        // Identity-only rosters have no native ticket. Keep a choice only for
        // uninterrupted membership, never across disappearance and re-entry.
        auto binding = availableRecipient(p.identity);
        if (!binding || binding->native != native || binding->ticket.owner_before(p.participantTicket) ||
            p.participantTicket.owner_before(binding->ticket)) {
            binding = std::make_shared<RecipientBinding>(RecipientBinding{p.participantTicket, native});
        }
        next.insert(p.identity, binding);
        const QString display = p.name.trimmed().isEmpty() ? p.identity : p.name.trimmed();
        _recipientCombo->addItem(
            QCoreApplication::translate("MeetingUI", "Private: %1").arg(display),
            p.identity);
        _recipientCombo->setItemData(_recipientCombo->count() - 1, display, Qt::UserRole + 1);
        if (previous.identity == p.identity && previous.binding == binding) {
            restoredIndex = _recipientCombo->count() - 1;
        }
    }
    _recipients.swap(next);
    _recipientCombo->setCurrentIndex(restoredIndex);
    blocker.unblock();
    _sendBtn->setEnabled(restoredIndex >= 0 && !_inputEdit->toPlainText().trimmed().isEmpty());
    if (restoredIndex < 0 && !previous.identity.isEmpty()) recipientUnavailable();
}

void MeetingChatSidebarWidget::setMeetingInfo(const QString &meetingId, const QString &meetingTitle) {
    _meetingId = meetingId;
    _meetingTitle = meetingTitle;
}

void MeetingChatSidebarWidget::setPrivateRecipient(const QString &identity) {
    if (!_recipientCombo) return;
    const int index = _recipientCombo->findData(identity);
    if (identity.trimmed().isEmpty() || index <= 0 || !availableRecipient(identity)) {
        recipientUnavailable();
        return;
    }
    _recipientCombo->setCurrentIndex(index);
}

QString MeetingChatSidebarWidget::currentRecipientIdentity() const {
    if (!_recipientCombo || _recipientCombo->currentIndex() <= 0) {
        return {};
    }
    return _recipientCombo->currentData(Qt::UserRole).toString();
}

QString MeetingChatSidebarWidget::currentRecipientName() const {
    if (!_recipientCombo || _recipientCombo->currentIndex() <= 0) {
        return {};
    }
    return _recipientCombo->currentData(Qt::UserRole + 1).toString();
}

void MeetingChatSidebarWidget::clearMessages() {
    _privateTargets.clear();
    if (_model) {
        _model->clear();
    }
    refreshHeaderTitle();
    if (_scrollToBottomBtn) {
        _scrollToBottomBtn->hide();
    }
}

int MeetingChatSidebarWidget::messageCount() const {
    return _model ? _model->rowCount() : 0;
}

ChatMessageItem MeetingChatSidebarWidget::findMessage(const QString &messageId) const {
    return _model ? _model->findMessage(messageId) : ChatMessageItem{};
}

QVector<ChatMessageItem> MeetingChatSidebarWidget::allMessages() const {
    return _model ? _model->toVector() : QVector<ChatMessageItem>{};
}

void MeetingChatSidebarWidget::scrollToBottom() {
    if (!_listView) return;
    _listView->scrollToBottom();
    if (auto *vBar = _listView->verticalScrollBar()) {
        vBar->setValue(vBar->maximum());
    }
    _isAtBottom = true;
    if (_scrollToBottomBtn) {
        _scrollToBottomBtn->hide();
    }
}

void MeetingChatSidebarWidget::onTextChanged() {
    if (!_inputEdit || !_sendBtn) return;
    const QString text = _inputEdit->toPlainText().trimmed();
    _sendBtn->setEnabled(!text.isEmpty() && _recipientCombo->currentIndex() >= 0);
    updateInputEditHeight();
}

void MeetingChatSidebarWidget::onSendClicked() {
    if (!_inputEdit || _sendingText) return;
    const QString text = _inputEdit->toPlainText().trimmed();
    if (text.isEmpty() || !confirmTarget(sendTarget())) return;

    const QPointer<MeetingChatSidebarWidget> self(this);
    const auto revision = _inputEdit->document()->revision();
    _sendingText = true;
    emit messageSent(text);
    if (!self) return;
    if (_inputEdit->document()->revision() == revision) _inputEdit->clear();
    if (!self) return;
    _sendingText = false;
    _inputEdit->syncPlaceholderForPreedit();
}

void MeetingChatSidebarWidget::onChooseImageClicked() {
    const auto target = sendTarget();
    if (!confirmTarget(target)) return;
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("chatChooseImageDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    auto *dlg = new QFileDialog(this, QCoreApplication::translate("MeetingUI", "Select an Image to Send"));
    dlg->setObjectName(QStringLiteral("chatChooseImageDialog"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptOpen);
    dlg->setFileMode(QFileDialog::ExistingFile);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.bmp *.gif);;All Files (*.*)"));
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<MeetingChatSidebarWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, tone, target](int result) {
        if (!self || !dlgGuard || result != QDialog::Accepted || !self->confirmTarget(target)) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty() || files.front().isEmpty()) return;
        const QString path = files.front();
        QFileInfo fi(path);
        const auto showWarn = [self, tone](const QString &title, const QString &body) {
            auto *box = new QMessageBox(QMessageBox::Warning, title, body, QMessageBox::Ok, self);
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->setWindowModality(Qt::WindowModal);
            Theme::setTone(*box, tone);
            box->open();
        };
        if (fi.size() > kMaxMediaFileBytes) {
            showWarn(
                QCoreApplication::translate("MeetingUI", "Cannot Send"),
                QCoreApplication::translate("MeetingUI", "Image \"%1\" is %2 and exceeds the 15 MB limit. It cannot be sent.")
                    .arg(fi.fileName())
                    .arg(formatChatFileSize(fi.size())));
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            showWarn(
                QCoreApplication::translate("MeetingUI", "Open Failed"),
                QCoreApplication::translate("MeetingUI", "Unable to read the selected image."));
            return;
        }
        const QByteArray data = file.readAll();
        file.close();
        self->_pendingLocalFilePath = fi.absoluteFilePath();
        emit self->imageSent(fi.fileName(), data);
        if (self) self->_pendingLocalFilePath.clear();
    });
    dlg->open();
    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    MeetingUI::prepareSharePopup(*dlg, excludeCapture);
}

void MeetingChatSidebarWidget::onChooseFileClicked() {
    const auto target = sendTarget();
    if (!confirmTarget(target)) return;
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("chatChooseFileDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    auto *dlg = new QFileDialog(this, QCoreApplication::translate("MeetingUI", "Select Files to Send"));
    dlg->setObjectName(QStringLiteral("chatChooseFileDialog"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptOpen);
    dlg->setFileMode(QFileDialog::ExistingFile);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "All Files (*.*)"));
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<MeetingChatSidebarWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, tone, target](int result) {
        if (!self || !dlgGuard || result != QDialog::Accepted || !self->confirmTarget(target)) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty() || files.front().isEmpty()) return;
        const QString path = files.front();
        QFileInfo fi(path);
        const auto showWarn = [self, tone](const QString &title, const QString &body) {
            auto *box = new QMessageBox(QMessageBox::Warning, title, body, QMessageBox::Ok, self);
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->setWindowModality(Qt::WindowModal);
            Theme::setTone(*box, tone);
            box->open();
        };
        if (fi.size() > kMaxMediaFileBytes) {
            showWarn(
                QCoreApplication::translate("MeetingUI", "Cannot Send"),
                QCoreApplication::translate("MeetingUI", "File \"%1\" is %2 and exceeds the 15 MB limit. It cannot be sent.")
                    .arg(fi.fileName())
                    .arg(formatChatFileSize(fi.size())));
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            showWarn(
                QCoreApplication::translate("MeetingUI", "Open Failed"),
                QCoreApplication::translate("MeetingUI", "Unable to read the selected file."));
            return;
        }
        const QByteArray data = file.readAll();
        file.close();
        self->_pendingLocalFilePath = fi.absoluteFilePath();
        emit self->fileSent(fi.fileName(), data);
        if (self) self->_pendingLocalFilePath.clear();
    });
    dlg->open();
    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    MeetingUI::prepareSharePopup(*dlg, excludeCapture);
}

void MeetingChatSidebarWidget::onImagePasted(const QImage &image) {
    if (image.isNull() || !confirmTarget(sendTarget())) return;
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    const QString fileName = QString("screenshot_%1.png").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    emit imageSent(fileName, data);
}

void MeetingChatSidebarWidget::onSearchToggleClicked() {
    if (!_searchBarWidget || !_searchEdit) return;
    const bool visible = !_searchBarWidget->isVisible();
    _searchBarWidget->setVisible(visible);
    if (_searchToggleBtn) {
        _searchToggleBtn->setChecked(visible);
    }
    if (visible) {
        _searchEdit->setFocus();
    } else {
        _searchEdit->clear();
    }
}

void MeetingChatSidebarWidget::onExportMarkdownClicked() {
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("chatExportMarkdownDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const QString defaultName = _meetingId.trimmed().isEmpty()
        ? QStringLiteral("meeting_chat.md")
        : QStringLiteral("meeting_chat_%1.md").arg(_meetingId.trimmed());
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    auto *dlg = new QFileDialog(this, QCoreApplication::translate("MeetingUI", "Export Chat History"));
    dlg->setObjectName(QStringLiteral("chatExportMarkdownDialog"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptSave);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "Markdown Files (*.md);;All Files (*.*)"));
    dlg->setDefaultSuffix(QStringLiteral("md"));
    dlg->selectFile(defaultName);
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<MeetingChatSidebarWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, tone](int result) {
        if (!self || !dlgGuard || result != QDialog::Accepted) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty() || files.front().isEmpty()) return;
        const QString savePath = files.front();
        const QString md = MeetingChatStore::exportToMarkdown(self->_meetingTitle, self->_meetingId, self->allMessages());
        QSaveFile out(savePath);
        const bool ok = out.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            out.write(md.toUtf8()) >= 0 && out.commit();
        auto *notice = new QMessageBox(
            ok ? QMessageBox::Information : QMessageBox::Critical,
            ok
                ? QCoreApplication::translate("MeetingUI", "Exported")
                : QCoreApplication::translate("MeetingUI", "Export Failed"),
            ok
                ? QCoreApplication::translate("MeetingUI", "Chat history saved to:\n%1").arg(savePath)
                : QCoreApplication::translate("MeetingUI", "Unable to write chat history to the selected file."),
            QMessageBox::Ok,
            self);
        notice->setAttribute(Qt::WA_DeleteOnClose);
        notice->setWindowModality(Qt::WindowModal);
        Theme::setTone(*notice, tone);
        notice->open();
    });
    dlg->open();
    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    MeetingUI::prepareSharePopup(*dlg, excludeCapture);
}

void MeetingChatSidebarWidget::onContextMenuRequested(const QPoint &pos) {
    if (!_listView || !_proxyModel || !_model) return;
    showMessageMenu(_listView->indexAt(pos), pos, false);
}

void MeetingChatSidebarWidget::showMessageMenu(const QModelIndex &proxyIdx, const QPoint &pos, bool keyboard) {
    if (!proxyIdx.isValid()) return;
    const QModelIndex srcIdx = _proxyModel->mapToSource(proxyIdx);
    if (!srcIdx.isValid()) return;

    const ChatMessageItem item = srcIdx.data(ItemRole).value<ChatMessageItem>();
    if (item.id.isEmpty() || item.isRecalled) return;

    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("chatMessageMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    Theme::styleMenu(*menu, tone);

    const QPointer<MeetingChatSidebarWidget> self(this);
    // Invalidate even if a new meeting or model reset reuses the message ID.
    const auto current = [self, row = QPersistentModelIndex(srcIdx), id = item.id, meeting = _meetingId] {
        if (!self || self->_meetingId != meeting || !row.isValid() || row.model() != self->_model)
            return ChatMessageItem{};
        const auto latest = row.data(ItemRole).value<ChatMessageItem>();
        return !latest.isRecalled && latest.id == id ? latest : ChatMessageItem{};
    };
    using Action = MeetingChatItemDelegate::Action;
    const auto addAction = [&](Action action, const QString &label) {
        if (!MeetingChatItemDelegate::canInvoke(action, item)) return;
        const bool open = item.isMine && !item.localFilePath.isEmpty();
        auto *entry = menu->addAction(label);
        if (action == Action::Retry) entry->setEnabled(retryRecipientAvailable(item));
        connect(entry, &QAction::triggered, this, [self, current, action, open] {
            const auto latest = current();
            if (action == Action::File && open != (latest.isMine && !latest.localFilePath.isEmpty())) return;
            if (self) self->_delegate->invoke(action, latest);
        });
    };
    addAction(Action::Retry, QCoreApplication::translate("MeetingUI", "Retry"));
    if (item.type == ChatMessageType::Text && !item.text.isEmpty()) {
        QAction *copyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy"));
        connect(copyAct, &QAction::triggered, this, [current] {
            const auto latest = current();
            if (latest.type == ChatMessageType::Text && !latest.text.isEmpty())
                QApplication::clipboard()->setText(latest.text);
        });
    }

    addAction(Action::Preview, QCoreApplication::translate("MeetingUI", "Preview Image"));
    addAction(Action::File, item.isMine && !item.localFilePath.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Open File")
        : QCoreApplication::translate("MeetingUI", "Save File As..."));

    if (!item.isMine && !item.senderIdentity.isEmpty()) {
        const QString who = item.senderName.isEmpty() ? item.senderIdentity : item.senderName;
        QAction *privateAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Send Private Message to %1").arg(who));
        const auto recipient = messageRecipient(item);
        privateAct->setEnabled(bool(recipient));
        const QString senderId = item.senderIdentity;
        connect(privateAct, &QAction::triggered, this, [self, senderId, current, recipient] {
            const auto latest = current();
            if (!self) return;
            if (!recipient || latest.senderIdentity != senderId || self->messageRecipient(latest) != recipient) {
                self->recipientUnavailable();
                return;
            }
            self->setPrivateRecipient(senderId);
            if (self && self->currentRecipientIdentity() == senderId &&
                self->availableRecipient(senderId) == recipient && self->_inputEdit) self->_inputEdit->setFocus();
        });
    }

    if (canRecall(item)) {
        QAction *recallAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Recall"));
        connect(recallAct, &QAction::triggered, this, [self, current] {
            const auto latest = current();
            if (self && canRecall(latest)) emit self->recallRequested(latest.id, latest.recipientIdentity);
        });
    }

    if (menu->actions().isEmpty() || !_listView || !_listView->viewport()) {
        menu->deleteLater();
        return;
    }

    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    if (!MeetingUI::prepareSharePopup(*menu, excludeCapture)) {
        menu->deleteLater();
        return;
    }
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    const QPointer<QMenu> guard(menu);
    menu->popup(_listView->viewport()->mapToGlobal(pos));
    if (keyboard && guard && guard->isVisible()) guard->setActiveAction(guard->actions().first());
}

void MeetingChatSidebarWidget::openImagePreviewForId(const QString &messageId) {
    const ChatMessageItem item = findMessage(messageId);
    if (item.id.isEmpty() || item.isRecalled) return;
    QImage img;
    if (!item.fileData.isEmpty()) {
        img.loadFromData(item.fileData);
    } else if (!item.localFilePath.isEmpty()) {
        img.load(item.localFilePath);
    }
    if (!img.isNull()) {
        showImagePreviewDialog(img, item.fileName, window() ? window() : this);
    }
}

void MeetingChatSidebarWidget::handleFileActionForId(const QString &messageId) {
    const ChatMessageItem item = findMessage(messageId);
    if (item.id.isEmpty() || item.isRecalled) return;
    const auto isBlockedDirectOpen = [](const QString &fileName, const QString &path) -> bool {
        const QByteArray nameUtf8 = fileName.toUtf8();
        const QByteArray pathUtf8 = path.toUtf8();
        return cohavora::chat::IsDirectOpenBlockedAttachment(
                   std::string_view(nameUtf8.constData(), static_cast<std::size_t>(nameUtf8.size())))
            || cohavora::chat::IsDirectOpenBlockedAttachment(
                   std::string_view(pathUtf8.constData(), static_cast<std::size_t>(pathUtf8.size())));
    };
    const auto showBlockedFileNotice = [this](const QString &targetPath) {
        auto *box = new QMessageBox(
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Direct Open Blocked"),
            QCoreApplication::translate(
                "MeetingUI",
                "For your security, executable or script attachments cannot be opened directly from chat.\n\nFile location:\n%1")
                .arg(targetPath),
            QMessageBox::Close,
            this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::WindowModal);
        box->setObjectName(QStringLiteral("chatBlockedAttachmentBox"));
        box->setAccessibleName(QCoreApplication::translate("MeetingUI", "Direct Open Blocked"));
        auto *revealBtn = box->addButton(
            QCoreApplication::translate("MeetingUI", "Show in Folder"),
            QMessageBox::ActionRole);
        revealBtn->setObjectName(QStringLiteral("chatBlockedAttachmentRevealButton"));
        box->setDefaultButton(QMessageBox::Close);
        box->setEscapeButton(QMessageBox::Close);
        QPointer<QMessageBox> boxGuard(box);
        QPointer<QAbstractButton> revealGuard(revealBtn);
        connect(box, &QMessageBox::finished, box, [boxGuard, revealGuard, targetPath](int) {
            if (boxGuard && revealGuard && boxGuard->clickedButton() == revealGuard) {
                base::Platform::ShowInFolder(targetPath);
            }
            if (boxGuard) {
                boxGuard->deleteLater();
            }
        });
        box->open();
    };
    const bool hasLocalCopy = !item.localFilePath.isEmpty() && QFileInfo::exists(item.localFilePath);
    if (item.isMine && hasLocalCopy) {
        if (isBlockedDirectOpen(item.fileName, item.localFilePath)) {
            showBlockedFileNotice(item.localFilePath);
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(item.localFilePath));
        return;
    }
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    if (item.fileData.isEmpty() && !hasLocalCopy) {
        auto *warn = new QMessageBox(
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "File Unavailable"),
            QCoreApplication::translate("MeetingUI", "The file has no local data or the transfer was interrupted."),
            QMessageBox::Ok,
            this);
        warn->setAttribute(Qt::WA_DeleteOnClose);
        warn->setWindowModality(Qt::WindowModal);
        Theme::setTone(*warn, tone);
        warn->open();
        return;
    }
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("chatSaveAttachmentDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto *dlg = new QFileDialog(this, QCoreApplication::translate("MeetingUI", "Save File As"));
    dlg->setObjectName(QStringLiteral("chatSaveAttachmentDialog"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptSave);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "All Files (*.*)"));
    dlg->selectFile(item.fileName);
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<MeetingChatSidebarWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    const QString msgId = item.id;
    const QString origFileName = item.fileName;
    const QPersistentModelIndex row(_model->indexForMessage(msgId));
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, msgId, origFileName, isBlockedDirectOpen, showBlockedFileNotice, tone,
                                          row, meeting = _meetingId](int result) {
        if (!self || !dlgGuard || result != QDialog::Accepted || self->_meetingId != meeting || !row.isValid()) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty() || files.front().isEmpty()) return;
        const QString savePath = files.front();
        const auto latest = row.data(ItemRole).value<ChatMessageItem>();
        if (latest.id != msgId || !MeetingChatItemDelegate::canInvoke(MeetingChatItemDelegate::Action::File, latest)) return;
        QByteArray payload = latest.fileData;
        if (payload.isEmpty() && !latest.localFilePath.isEmpty() && QFileInfo::exists(latest.localFilePath)) {
            QFile src(latest.localFilePath);
            if (src.open(QIODevice::ReadOnly)) {
                payload = src.readAll();
            }
        }
        QSaveFile file(savePath);
        if (!payload.isEmpty() && file.open(QIODevice::WriteOnly) &&
            file.write(payload) == payload.size() && file.commit()) {
            QByteArray{}.swap(payload);
            self->setMessageLocalFilePath(msgId, savePath);
            if (!self) return;
            if (isBlockedDirectOpen(origFileName, savePath)) {
                showBlockedFileNotice(savePath);
                return;
            }
            auto *openBox = new QMessageBox(
                QMessageBox::Information,
                QCoreApplication::translate("MeetingUI", "Saved"),
                QCoreApplication::translate("MeetingUI", "File saved to:\n%1\n\nOpen it now?").arg(savePath),
                QMessageBox::Yes | QMessageBox::No,
                self);
            openBox->setAttribute(Qt::WA_DeleteOnClose);
            openBox->setWindowModality(Qt::WindowModal);
            Theme::setTone(*openBox, tone);
            connect(openBox, &QMessageBox::finished, self, [savePath](int answer) {
                if (answer == QMessageBox::Yes) {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(savePath));
                }
            });
            openBox->open();
        } else {
            auto *errBox = new QMessageBox(
                QMessageBox::Critical,
                QCoreApplication::translate("MeetingUI", "Save Failed"),
                QCoreApplication::translate("MeetingUI", "Unable to write to the selected file."),
                QMessageBox::Ok,
                self);
            errBox->setAttribute(Qt::WA_DeleteOnClose);
            errBox->setWindowModality(Qt::WindowModal);
            Theme::setTone(*errBox, tone);
            errBox->open();
        }
    });
    dlg->open();
    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    MeetingUI::prepareSharePopup(*dlg, excludeCapture);
}

void MeetingChatSidebarWidget::showTransientStatusHint(const QString &text) {
    if (!_recipientNoticeLabel || !_recipientNoticeTimer) return;
    _recipientNoticeLabel->setText(text);
    _recipientNoticeLabel->show();
    _recipientNoticeTimer->start(4000);
}

void MeetingChatSidebarWidget::paintEvent(QPaintEvent *e) {
    Q_UNUSED(e);
    QPainter p(this);
    p.fillRect(rect(), Theme::color(Theme::ColorRole::Surface));
}

void MeetingChatSidebarWidget::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    if (_dropOverlay && _dropOverlay->isVisible()) {
        _dropOverlay->setGeometry(rect().adjusted(10, 48, -10, -10));
    }
    if (width() != _lastLayoutWidth && _relayoutTimer) {
        _lastLayoutWidth = width();
        _relayoutTimer->start(16);
    }
    updateInputEditHeight();
    updateEmptyState();
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    syncStandaloneSurfaceHost();
    updateInputEditHeight();
    updateEmptyState();
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if (e && e->type() == QEvent::ParentChange) {
        syncStandaloneSurfaceHost();
    }
}

void MeetingChatSidebarWidget::syncStandaloneSurfaceHost() {
    if (parentWidget() != nullptr) {
        if (_standaloneSurfaceHost) {
            _standaloneSurfaceHost->retire();
            _standaloneSurfaceHost->deleteLater();
            _standaloneSurfaceHost.clear();
        }
    } else if (!_standaloneSurfaceHost) {
        _standaloneSurfaceHost = new MeetingUI::Window::AppSurfaceHost(
            this,
            Cohavora::Effects::Scene::FullSidebar,
            MeetingUI::Window::SurfaceCoverage::FullSidebar,
            this);
    }
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::syncThemeVisuals() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    if (_recipientCombo) {
        Theme::styleChoiceControls(*_recipientCombo, tone);
    }
    if (_imageBtn) {
        _imageBtn->setIcon(Theme::icon(Theme::Icon::WbImage, Theme::ColorRole::TextSecondary));
    }
    if (_fileBtn) {
        _fileBtn->setIcon(Theme::icon(Theme::Icon::Details, Theme::ColorRole::TextSecondary));
    }
    syncLeftEdgeShadowStrip();
    update();
}

void MeetingChatSidebarWidget::syncLeftEdgeShadowStrip() {
    if (_glassTint) {
        _glassTint->setGeometry(rect());
        _glassTint->lower();
        if (auto *bg = findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)) {
            bg->lower();
        }
        _glassTint->update();
    }
    if (!_leftEdgeShadowStrip) {
        return;
    }
    constexpr int kShadowStripWidth = 10;
    _leftEdgeShadowStrip->setGeometry(0, 0, kShadowStripWidth, height());
    _leftEdgeShadowStrip->raise();
    _leftEdgeShadowStrip->update();
    if (_dropOverlay && _dropOverlay->isVisible()) {
        _dropOverlay->raise();
    }
}

void MeetingChatSidebarWidget::updateEmptyState() {
    if (!_emptyStateLabel || !_listView) {
        return;
    }
    const bool showEmpty = (messageCount() == 0 && !_isDraggingOver);
    _emptyStateLabel->setGeometry(_listView->geometry().adjusted(24, 24, -24, -24));
    _emptyStateLabel->setVisible(showEmpty);
    if (showEmpty) {
        _emptyStateLabel->raise();
    }
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::updateInputEditHeight() {
    if (!_inputEdit) {
        return;
    }
    int target = 68;
    if (!_inputEdit->toPlainText().isEmpty()) {
        int docHeight = 0;
        if (auto *doc = _inputEdit->document()) {
            const int lineCount = std::max(1, qRound(doc->size().height()));
            docHeight = lineCount * _inputEdit->fontMetrics().lineSpacing() + 22;
        }
        target = std::min(112, std::max(68, docHeight));
    }
    if (_inputEdit->height() != target || _inputEdit->minimumHeight() != target) {
        _inputEdit->setFixedHeight(target);
    }
}

bool MeetingChatSidebarWidget::eventFilter(QObject *watched, QEvent *event) {
    if (_listView && (watched == _listView || watched == _listView->viewport()) &&
        (event->type() == QEvent::KeyPress || event->type() == QEvent::ContextMenu)) {
        bool context = false, activate = false;
        if (event->type() == QEvent::ContextMenu) {
            context = static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Keyboard;
        } else {
            const auto *key = static_cast<QKeyEvent *>(event);
            context = key->key() == Qt::Key_Menu ||
                (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier);
            activate = (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier) &&
                (key->key() == Qt::Key_Space || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter);
            if ((context || activate) && key->isAutoRepeat()) return true;
        }
        if (context || activate) {
            const auto index = _listView->currentIndex();
            if (!index.isValid()) return true;
            if (activate) {
                const auto item = index.data(ItemRole).value<ChatMessageItem>();
                using Action = MeetingChatItemDelegate::Action;
                for (auto action : {Action::Retry, Action::Preview, Action::File}) {
                    if (_delegate->invoke(action, item)) return true;
                }
            }
            if (!QApplication::activePopupWidget()) {
                const auto rect = _listView->visualRect(index).intersected(_listView->viewport()->rect());
                showMessageMenu(index, rect.center(), true);
            }
            return true;
        }
    }
    if (watched == _listView && event->type() == QEvent::Resize) {
        updateEmptyState();
    }
    if (event->type() == QEvent::DragEnter) {
        auto *de = static_cast<QDragEnterEvent *>(event);
        if (de->mimeData() && (de->mimeData()->hasUrls() || de->mimeData()->hasImage())) {
            de->acceptProposedAction();
            setDropOverlayVisible(true);
            return true;
        }
    } else if (event->type() == QEvent::DragMove) {
        auto *dm = static_cast<QDragMoveEvent *>(event);
        if (dm->mimeData() && (dm->mimeData()->hasUrls() || dm->mimeData()->hasImage())) {
            dm->acceptProposedAction();
            setDropOverlayVisible(true);
            return true;
        }
    } else if (event->type() == QEvent::DragLeave) {
        // Leave also ends a cancelled/transferred drag while the cursor is
        // still inside the sidebar. A subsequent enter/move restores the hint.
        setDropOverlayVisible(false);
        return true;
    } else if (event->type() == QEvent::Drop) {
        auto *dp = static_cast<QDropEvent *>(event);
        setDropOverlayVisible(false);
        if (dp->mimeData() && (dp->mimeData()->hasUrls() || dp->mimeData()->hasImage())) {
            dp->acceptProposedAction();
            handleDropMimeData(dp->mimeData());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MeetingChatSidebarWidget::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData() && (e->mimeData()->hasUrls() || e->mimeData()->hasImage())) {
        e->acceptProposedAction();
        setDropOverlayVisible(true);
    }
}

void MeetingChatSidebarWidget::dragMoveEvent(QDragMoveEvent *e) {
    if (e->mimeData() && (e->mimeData()->hasUrls() || e->mimeData()->hasImage())) {
        e->acceptProposedAction();
        setDropOverlayVisible(true);
    }
}

void MeetingChatSidebarWidget::dragLeaveEvent(QDragLeaveEvent *e) {
    Q_UNUSED(e);
    setDropOverlayVisible(false);
}

void MeetingChatSidebarWidget::dropEvent(QDropEvent *e) {
    setDropOverlayVisible(false);
    if (e->mimeData()) {
        e->acceptProposedAction();
        handleDropMimeData(e->mimeData());
    }
}

void MeetingChatSidebarWidget::setDropOverlayVisible(bool visible) {
    _isDraggingOver = visible;
    updateEmptyState();
    if (!_dropOverlay) return;
    if (visible) {
        _dropOverlay->setGeometry(rect().adjusted(10, 48, -10, -10));
        _dropOverlay->raise();
    }
    _dropOverlay->setVisible(visible);
    syncLeftEdgeShadowStrip();
}

void MeetingChatSidebarWidget::handleDropMimeData(const QMimeData *mimeData) {
    if (!mimeData) return;

    QStringList filePaths;
    if (mimeData->hasUrls()) {
        for (const QUrl &url : mimeData->urls()) {
            if (url.isLocalFile()) {
                const QString path = url.toLocalFile();
                QFileInfo fi(path);
                if (fi.exists() && fi.isFile()) {
                    filePaths.append(path);
                }
            }
        }
    }

    if (filePaths.isEmpty() && mimeData->hasImage()) {
        QImage img = qvariant_cast<QImage>(mimeData->imageData());
        if (!img.isNull()) {
            onImagePasted(img);
            return;
        }
    }

    if (filePaths.isEmpty()) return;
    handleDroppedFiles(filePaths);
}

void MeetingChatSidebarWidget::handleDroppedFiles(const QStringList &filePaths) {
    const auto target = sendTarget();
    if (filePaths.isEmpty() || !confirmTarget(target)) return;

    if (filePaths.size() == 1) {
        QFileInfo fi(filePaths.first());
        if (fi.size() > kMaxMediaFileBytes) {
            auto *warn = new QMessageBox(
                QMessageBox::Warning,
                QCoreApplication::translate("MeetingUI", "Cannot Send"),
                QCoreApplication::translate("MeetingUI", "File \"%1\" is %2 and exceeds the 15 MB limit. It cannot be sent.")
                    .arg(fi.fileName())
                    .arg(formatChatFileSize(fi.size())),
                QMessageBox::Ok,
                this);
            warn->setAttribute(Qt::WA_DeleteOnClose);
            warn->setWindowModality(Qt::WindowModal);
            Theme::setTone(*warn, Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light);
            warn->open();
            return;
        }
    } else {
        bool allOversize = true;
        for (const QString &path : filePaths) {
            if (QFileInfo(path).size() <= kMaxMediaFileBytes) {
                allOversize = false;
                break;
            }
        }
        if (allOversize) {
            auto *warn = new QMessageBox(
                QMessageBox::Warning,
                QCoreApplication::translate("MeetingUI", "Cannot Send"),
                QCoreApplication::translate("MeetingUI", "All selected files exceed the 15 MB limit and cannot be sent."),
                QMessageBox::Ok,
                this);
            warn->setAttribute(Qt::WA_DeleteOnClose);
            warn->setWindowModality(Qt::WindowModal);
            Theme::setTone(*warn, Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light);
            warn->open();
            return;
        }
    }

    auto *dlg = new SendConfirmDialog(filePaths, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    QPointer<MeetingChatSidebarWidget> self(this);
    QPointer<SendConfirmDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, filePaths, target](int result) {
        if (result == QDialog::Accepted && self) {
            static const QStringList imgExts = {"png", "jpg", "jpeg", "bmp", "gif", "webp"};

            for (const QString &path : filePaths) {
                if (!self || !self->confirmTarget(target)) break;
                QFileInfo fi(path);
                if (!fi.exists() || !fi.isFile()) continue;
                if (fi.size() > kMaxMediaFileBytes) continue;

                QFile file(path);
                if (!file.open(QIODevice::ReadOnly)) continue;
                const QByteArray data = file.readAll();
                file.close();

                const QString ext = fi.suffix().toLower();
                self->_pendingLocalFilePath = fi.absoluteFilePath();
                if (imgExts.contains(ext)) {
                    emit self->imageSent(fi.fileName(), data);
                } else {
                    emit self->fileSent(fi.fileName(), data);
                }
                if (self) self->_pendingLocalFilePath.clear();
            }
        }
        if (dlgGuard) {
            dlgGuard->deleteLater();
        }
    });
    dlg->open();
}

} // namespace OpenMeeting
