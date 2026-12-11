// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QVector>
#include <QtWidgets/QDialog>

#include <memory>

class QComboBox;
class QKeyEvent;
class QLabel;
class QPushButton;
class QWidget;

namespace OpenMeeting {
class MeetingCoordinator;
}

namespace MeetingUI {

class SipDtmfKeypadDialog final : public QDialog {
	Q_OBJECT
public:
	explicit SipDtmfKeypadDialog(
		std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator,
		QWidget *parent = nullptr);
	~SipDtmfKeypadDialog() override;

	void done(int r) override;
	void syncRoomState();

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	void applyTheme();
	void retranslateUi();
	[[nodiscard]] QString selectedSipTargetIdentity() const;
	void sendDigit(const QString &digit, quint32 code);
	void clearDisplay();

	std::shared_ptr<OpenMeeting::MeetingCoordinator> _coordinator;
	QLabel *_titleLabel = nullptr;
	QLabel *_targetLabel = nullptr;
	QLabel *_maskedDisplay = nullptr;
	QLabel *_statusLabel = nullptr;
	QWidget *_targetRow = nullptr;
	QComboBox *_targetCombo = nullptr;
	QWidget *_extRow = nullptr;
	QPushButton *_extToggleBtn = nullptr;
	QPushButton *_clearBtn = nullptr;
	QPushButton *_closeBtn = nullptr;
	QVector<QPushButton *> _keyButtons;
	int _toneCount = 0;
	bool _e2eeBlocked = false;
};

} // namespace MeetingUI
