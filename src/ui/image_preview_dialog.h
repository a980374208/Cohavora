// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/app_theme.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtGui/QImage>
#include <QtGui/QPalette>
#include <QtGui/QPixmap>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

inline void showImagePreviewDialog(
	const QImage &img,
	const QString &title,
	QWidget *parent,
	const QString &saveDialogObjectName = QStringLiteral("imagePreviewSaveDialog")) {
	if (img.isNull()) {
		return;
	}
	QWidget *hostWindow = parent ? (parent->window() ? parent->window() : parent) : nullptr;
	const QSize targetSize(
		std::min(1000, std::max(400, img.width() + 40)),
		std::min(800, std::max(300, img.height() + 100)));

	Window::AppDialogOptions opts;
	opts.preferredSize = targetSize;
	opts.resizable = true;
	opts.showCloseButton = true;
	opts.useBuiltInTitleBar = true;
	opts.adaptiveScroll = false;
	opts.enableEffectBackdrop = true;
	opts.effectScene = Cohavora::Effects::Scene::Panel;
	auto *dlg = new Window::AppDialog(hostWindow, opts);
	const bool isDark = hostWindow
		? (hostWindow->palette().color(QPalette::Window).lightness() < 128)
		: (AppTheme::effectiveTheme() == AppTheme::Theme::Dark);
	const auto tone = isDark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
	AppTheme::setTone(*dlg, tone);
	dlg->setDialogTitle(title.isEmpty()
		? QCoreApplication::translate("MeetingUI", "Image Preview")
		: title);
	AppTheme::setStyleVariant(*dlg, "meeting-chat-sidebar-widget-dlg");

	auto *scroll = new QScrollArea(dlg->contentWidget());
	AppTheme::setStyleVariant(*scroll, "meeting-chat-sidebar-widget-scroll");
	Style::setSurfaceRole(*scroll, Style::SurfaceRole::ContentTransparent);
	scroll->setAutoFillBackground(false);
	scroll->setFrameShape(QFrame::NoFrame);
	if (scroll->viewport()) {
		Style::setSurfaceRole(*scroll->viewport(), Style::SurfaceRole::ContentTransparent);
		scroll->viewport()->setAutoFillBackground(false);
	}
	scroll->setAlignment(Qt::AlignCenter);

	auto *imgLabel = new QLabel(scroll);
	imgLabel->setPixmap(QPixmap::fromImage(img).scaled(
		targetSize - QSize(60, 120),
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation));
	scroll->setWidget(imgLabel);
	dlg->contentLayout()->addWidget(scroll, 1);

	auto *saveBtn = dlg->addActionButton(
		QCoreApplication::translate("MeetingUI", "Save As..."),
		Style::ControlRole::Secondary,
		false);
	AppTheme::setStyleVariant(*saveBtn, "meeting-chat-sidebar-widget-savebtn");
	QPointer<Window::AppDialog> dlgGuard(dlg);
	QObject::connect(saveBtn, &QPushButton::clicked, dlg,
		[dlgGuard, img, title, tone, saveDialogObjectName] {
			if (!dlgGuard) return;
			if (auto *existing = dlgGuard->findChild<QFileDialog *>(saveDialogObjectName)) {
				existing->raise();
				existing->activateWindow();
				return;
			}
			const QString defaultName = title.isEmpty() ? QStringLiteral("image.png") : title;
			auto *fileDlg = new QFileDialog(
				dlgGuard,
				QCoreApplication::translate("MeetingUI", "Save Image"));
			fileDlg->setObjectName(saveDialogObjectName);
			fileDlg->setAttribute(Qt::WA_DeleteOnClose);
			fileDlg->setWindowModality(Qt::WindowModal);
			fileDlg->setOption(QFileDialog::DontUseNativeDialog);
			fileDlg->setAcceptMode(QFileDialog::AcceptSave);
			fileDlg->setNameFilter(QCoreApplication::translate(
				"MeetingUI",
				"PNG Images (*.png);;JPEG Images (*.jpg *.jpeg);;All Files (*.*)"));
			fileDlg->selectFile(defaultName);
			AppTheme::setTone(*fileDlg, tone);
			AppTheme::styleChoiceControls(*fileDlg, tone);
			QPointer<QFileDialog> fileGuard(fileDlg);
			QObject::connect(fileDlg, &QDialog::finished, dlgGuard,
				[dlgGuard, fileGuard, img, tone](int result) {
					if (!dlgGuard || !fileGuard || result != QDialog::Accepted) return;
					const QStringList files = fileGuard->selectedFiles();
					if (files.isEmpty() || files.front().isEmpty()) return;
					const QString savePath = files.front();
					const bool savedOk = img.save(savePath);
					auto *notice = new QMessageBox(
						savedOk ? QMessageBox::Information : QMessageBox::Critical,
						savedOk
							? QCoreApplication::translate("MeetingUI", "Saved")
							: QCoreApplication::translate("MeetingUI", "Save Failed"),
						savedOk
							? QCoreApplication::translate("MeetingUI", "Image saved to:\n%1").arg(savePath)
							: QCoreApplication::translate("MeetingUI", "Unable to save image to:\n%1").arg(savePath),
						QMessageBox::Ok,
						dlgGuard);
					notice->setAttribute(Qt::WA_DeleteOnClose);
					notice->setWindowModality(Qt::WindowModal);
					AppTheme::setTone(*notice, tone);
					notice->open();
					const bool excludeCapture = dlgGuard->property("cohavoraExcludeFromCapture").toBool() ||
						(dlgGuard->parentWidget() &&
							dlgGuard->parentWidget()->property("cohavoraExcludeFromCapture").toBool());
					prepareSharePopup(*notice, excludeCapture);
				});
			fileDlg->open();
			const bool excludeCapture = dlgGuard->property("cohavoraExcludeFromCapture").toBool() ||
				(dlgGuard->parentWidget() &&
					dlgGuard->parentWidget()->property("cohavoraExcludeFromCapture").toBool());
			prepareSharePopup(*fileDlg, excludeCapture);
		});

	auto *closeBtn = dlg->addActionButton(
		QCoreApplication::translate("MeetingUI", "Close"),
		Style::ControlRole::Primary,
		true);
	AppTheme::setStyleVariant(*closeBtn, "meeting-chat-sidebar-widget-closebtn");
	QObject::connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);

	const bool excludeCapture = hostWindow && hostWindow->property("cohavoraExcludeFromCapture").toBool();
	if (excludeCapture) {
		dlg->setProperty("cohavoraExcludeFromCapture", true);
	}
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->show();
	prepareSharePopup(*dlg, excludeCapture);
}

} // namespace MeetingUI
