// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/sip_dtmf_keypad_dialog.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include "src/core/meeting_coordinator.h"
#include "src/ui/app_theme.h"
#include "src/ui/frameless_dialog_frame.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>

namespace MeetingUI {
namespace Theme = AppTheme;

namespace {

struct DtmfKeySpec {
	const char *digit;
	const char *subLabel;
	quint32 code;
};

class DtmfKeyButton final : public QPushButton {
public:
	DtmfKeyButton(const QString &digit, const QString &subLabel, QWidget *parent = nullptr)
		: QPushButton(parent)
		, _digit(digit)
		, _subLabel(subLabel) {
		setAccessibleName(subLabel.isEmpty() ? digit : QStringLiteral("%1 (%2)").arg(digit, subLabel));
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.setRenderHint(QPainter::TextAntialiasing, true);

		if (!isEnabled()) {
			p.setOpacity(0.45);
		}

		const bool hovered = isEnabled() && underMouse();
		const bool pressed = isEnabled() && isDown();
		const QColor fill = pressed
			? Theme::color(Theme::ColorRole::AccentSoft)
			: Theme::color(hovered ? Theme::ColorRole::Hover : Theme::ColorRole::Surface);
		const QColor border = (hovered || pressed)
			? Theme::color(Theme::ColorRole::Accent)
			: Theme::color(Theme::ColorRole::Border);

		const QRectF rf = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		p.setPen(QPen(border, pressed ? 1.4 : 1.0));
		p.setBrush(fill);
		p.drawRoundedRect(rf, 10.0, 10.0);

		QFont digitFont = font();
		digitFont.setPixelSize(_subLabel.isEmpty() && height() <= 44 ? 15 : 18);
		digitFont.setBold(true);
		p.setFont(digitFont);
		p.setPen(Theme::color(pressed ? Theme::ColorRole::Accent : Theme::ColorRole::Text));

		if (_subLabel.isEmpty() && height() <= 44) {
			p.drawText(rect(), Qt::AlignCenter, _digit);
		} else {
			const QRect digitRect(0, 6, width(), 24);
			p.drawText(digitRect, Qt::AlignHCenter | Qt::AlignVCenter, _digit);
			if (!_subLabel.isEmpty()) {
				QFont subFont = font();
				subFont.setPixelSize(10);
				subFont.setBold(true);
				subFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
				p.setFont(subFont);
				p.setPen(Theme::color(Theme::ColorRole::TextSecondary));
				const QRect subRect(0, 30, width(), 16);
				p.drawText(subRect, Qt::AlignHCenter | Qt::AlignTop, _subLabel);
			}
		}
	}

private:
	QString _digit;
	QString _subLabel;
};

bool isRoomE2eeBlocked(const std::shared_ptr<OpenMeeting::MeetingCoordinator> &coordinator) {
	if (!coordinator) {
		return false;
	}
	if (coordinator->requiresEncryption()) {
		return true;
	}
	const auto room = coordinator->room();
	if (!room) {
		return false;
	}
	const auto manager = room->e2ee_manager();
	return manager && manager->enabled() &&
		manager->encryption_type() != livekit::EncryptionType::NONE;
}

} // namespace

SipDtmfKeypadDialog::SipDtmfKeypadDialog(
		std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator,
		QWidget *parent)
	: QDialog(parent)
	, _coordinator(std::move(coordinator)) {
	setObjectName(QStringLiteral("sipDtmfKeypadDialog"));
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
	setAttribute(Qt::WA_DeleteOnClose, false);
	setMinimumWidth(332);

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(20, 18, 20, 18);
	root->setSpacing(12);

	auto *headerRow = new QHBoxLayout();
	headerRow->setSpacing(8);
	_titleLabel = new QLabel(this);
	_titleLabel->setObjectName(QStringLiteral("dtmfTitleLabel"));
	_extToggleBtn = new QPushButton(this);
	_extToggleBtn->setObjectName(QStringLiteral("dtmfSecondaryBtn"));
	_extToggleBtn->setCheckable(true);
	_extToggleBtn->setFixedHeight(28);
	_extToggleBtn->setCursor(Qt::PointingHandCursor);
	headerRow->addWidget(_titleLabel);
	headerRow->addStretch(1);
	headerRow->addWidget(_extToggleBtn);
	root->addLayout(headerRow);

	_targetRow = new QWidget(this);
	auto *targetLayout = new QHBoxLayout(_targetRow);
	targetLayout->setContentsMargins(0, 0, 0, 0);
	targetLayout->setSpacing(8);
	_targetLabel = new QLabel(_targetRow);
	_targetLabel->setObjectName(QStringLiteral("dtmfFieldLabel"));
	_targetCombo = createAccessibleComboBox(_targetRow);
	_targetCombo->setObjectName(QStringLiteral("dtmfTargetCombo"));
	targetLayout->addWidget(_targetLabel);
	targetLayout->addWidget(_targetCombo, 1);
	_targetRow->hide();
	root->addWidget(_targetRow);

	auto *displayFrame = new QFrame(this);
	displayFrame->setObjectName(QStringLiteral("dtmfDisplayFrame"));
	auto *displayRow = new QHBoxLayout(displayFrame);
	displayRow->setContentsMargins(12, 6, 8, 6);
	displayRow->setSpacing(8);
	_maskedDisplay = new QLabel(displayFrame);
	_maskedDisplay->setObjectName(QStringLiteral("dtmfMaskedDisplay"));
	_maskedDisplay->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	_maskedDisplay->setMinimumHeight(30);
	_maskedDisplay->setTextFormat(Qt::PlainText);
	_clearBtn = new QPushButton(displayFrame);
	_clearBtn->setObjectName(QStringLiteral("dtmfSecondaryBtn"));
	_clearBtn->setFixedHeight(28);
	_clearBtn->setCursor(Qt::PointingHandCursor);
	connect(_clearBtn, &QPushButton::clicked, this, [this] { clearDisplay(); });
	displayRow->addWidget(_maskedDisplay, 1);
	displayRow->addWidget(_clearBtn);
	root->addWidget(displayFrame);

	auto *grid = new QGridLayout();
	grid->setHorizontalSpacing(10);
	grid->setVerticalSpacing(10);

	const std::array<DtmfKeySpec, 12> primaryKeys{{
		{"1", "", 1},
		{"2", "ABC", 2},
		{"3", "DEF", 3},
		{"4", "GHI", 4},
		{"5", "JKL", 5},
		{"6", "MNO", 6},
		{"7", "PQRS", 7},
		{"8", "TUV", 8},
		{"9", "WXYZ", 9},
		{"*", "", 10},
		{"0", "+", 0},
		{"#", "", 11},
	}};

	const auto makeKeyButton = [this](const DtmfKeySpec &spec) {
		const QString digit = QString::fromLatin1(spec.digit);
		const QString subLabel = QString::fromLatin1(spec.subLabel);
		auto *btn = new DtmfKeyButton(digit, subLabel, this);
		btn->setObjectName(QStringLiteral("dtmfKey_%1").arg(digit));
		btn->setMinimumSize(74, 54);
		btn->setCursor(Qt::PointingHandCursor);
		btn->setAutoDefault(false);
		const quint32 code = spec.code;
		connect(btn, &QPushButton::clicked, this, [this, digit, code] {
			sendDigit(digit, code);
		});
		_keyButtons.push_back(btn);
		return btn;
	};

	for (int i = 0; i < static_cast<int>(primaryKeys.size()); ++i) {
		auto *btn = makeKeyButton(primaryKeys[i]);
		grid->addWidget(btn, i / 3, i % 3);
	}
	root->addLayout(grid);

	_extRow = new QWidget(this);
	auto *extLayout = new QHBoxLayout(_extRow);
	extLayout->setContentsMargins(0, 0, 0, 0);
	extLayout->setSpacing(10);
	const std::array<DtmfKeySpec, 4> extKeys{{
		{"A", "", 12},
		{"B", "", 13},
		{"C", "", 14},
		{"D", "", 15},
	}};
	for (const auto &spec : extKeys) {
		auto *btn = makeKeyButton(spec);
		btn->setParent(_extRow);
		btn->setMinimumSize(58, 40);
		extLayout->addWidget(btn);
	}
	_extRow->hide();
	root->addWidget(_extRow);

	connect(_extToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
		if (_extRow) _extRow->setVisible(checked);
		adjustSize();
	});

	_statusLabel = new QLabel(this);
	_statusLabel->setObjectName(QStringLiteral("dtmfStatusLabel"));
	_statusLabel->setWordWrap(true);
	_statusLabel->setTextFormat(Qt::PlainText);
	root->addWidget(_statusLabel);

	auto *footerRow = new QHBoxLayout();
	footerRow->addStretch(1);
	_closeBtn = new QPushButton(this);
	_closeBtn->setObjectName(QStringLiteral("dtmfCloseBtn"));
	_closeBtn->setFixedHeight(34);
	_closeBtn->setMinimumWidth(88);
	_closeBtn->setCursor(Qt::PointingHandCursor);
	connect(_closeBtn, &QPushButton::clicked, this, &QDialog::accept);
	footerRow->addWidget(_closeBtn);
	root->addLayout(footerRow);

	if (_coordinator) {
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantsUpdated,
			this, [this](const std::vector<OpenMeeting::ParticipantInfo> &) {
				syncRoomState();
			});
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::encryptionMediaStatusChanged,
			this, [this](const livekit::MediaEncryptionStatus &) {
				syncRoomState();
			});
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::stateChanged,
			this, [this](OpenMeeting::MeetingState state, const QString &) {
				if (state == OpenMeeting::MeetingState::Leaving ||
					state == OpenMeeting::MeetingState::Failed) {
					reject();
				} else {
					syncRoomState();
				}
			});
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingDisconnected,
			this, [this](livekit::RoomDisconnectReason) { reject(); });
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingLeft,
			this, [this] { reject(); });
	}

	retranslateUi();
	applyTheme();
	Theme::observeChanges(*this, [this] { applyTheme(); });
	Theme::makeDialogAdaptive(*this, QSize(350, 488));
	installNativeDialogDecoration(*this);
	clearDisplay();
	syncRoomState();
}

SipDtmfKeypadDialog::~SipDtmfKeypadDialog() {
	clearDisplay();
}

void SipDtmfKeypadDialog::done(int r) {
	clearDisplay();
	QDialog::done(r);
}

void SipDtmfKeypadDialog::changeEvent(QEvent *event) {
	QDialog::changeEvent(event);
	if (event && event->type() == QEvent::LanguageChange) {
		retranslateUi();
		syncRoomState();
	}
}

void SipDtmfKeypadDialog::retranslateUi() {
	setWindowTitle(QCoreApplication::translate("MeetingUI", "Keypad (DTMF)"));
	if (_titleLabel) {
		_titleLabel->setText(QCoreApplication::translate("MeetingUI", "SIP Dialpad (RFC 4733)"));
	}
	if (_extToggleBtn) {
		_extToggleBtn->setText(QCoreApplication::translate("MeetingUI", "A-D"));
	}
	if (_targetLabel) {
		_targetLabel->setText(QCoreApplication::translate("MeetingUI", "Target"));
		_targetCombo->setAccessibleName(_targetLabel->text());
	}
	if (_clearBtn) {
		_clearBtn->setText(QCoreApplication::translate("MeetingUI", "Clear"));
	}
	if (_closeBtn) {
		_closeBtn->setText(QCoreApplication::translate("MeetingUI", "Close"));
	}
}

void SipDtmfKeypadDialog::applyTheme() {
	const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
		? Theme::Tone::Dark
		: Theme::Tone::Light;
	Theme::setTone(*this, tone);
	Theme::styleChoiceControls(*this, tone);

	const auto bg = Theme::color(Theme::ColorRole::Window).name();
	const auto surface = Theme::color(Theme::ColorRole::Surface).name();
	const auto surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt).name();
	const auto border = Theme::color(Theme::ColorRole::Border).name();
	const auto hover = Theme::color(Theme::ColorRole::Hover).name();
	const auto text = Theme::color(Theme::ColorRole::Text).name();
	const auto textSec = Theme::color(Theme::ColorRole::TextSecondary).name();
	const auto accent = Theme::color(Theme::ColorRole::Accent).name();
	const auto accentSoft = Theme::color(Theme::ColorRole::AccentSoft).name();

	setStyleSheet(QStringLiteral(
		"QDialog#sipDtmfKeypadDialog { background: %1; color: %6; }"
		"QLabel#dtmfTitleLabel { color: %6; font-size: 15px; font-weight: 600; }"
		"QLabel#dtmfFieldLabel { color: %7; font-size: 12px; font-weight: 600; }"
		"QFrame#dtmfDisplayFrame { background: %3; border: 1px solid %4; border-radius: 10px; }"
		"QLabel#dtmfMaskedDisplay { background: transparent; color: %6; border: none; padding: 2px 6px; font-size: 17px; font-weight: 600; letter-spacing: 2px; }"
		"QLabel#dtmfStatusLabel { background: %3; color: %7; border: 1px solid %4; border-radius: 8px; padding: 7px 10px; font-size: 12px; }"
		"QPushButton#dtmfSecondaryBtn, QPushButton#dtmfCloseBtn {"
		"  background: %2; color: %6; border: 1px solid %4; border-radius: 8px; padding: 0 12px; font-size: 12px; font-weight: 600;"
		"}"
		"QPushButton#dtmfSecondaryBtn:hover:enabled, QPushButton#dtmfCloseBtn:hover:enabled {"
		"  background: %5; border-color: %8;"
		"}"
		"QPushButton#dtmfSecondaryBtn:checked { background: %9; border-color: %8; color: %8; }")
		.arg(bg, surface, surfaceAlt, border, hover, text, textSec, accent, accentSoft));
	for (auto *btn : _keyButtons) {
		if (btn) btn->update();
	}
}

void SipDtmfKeypadDialog::syncRoomState() {
	if (!_coordinator) {
		for (auto *btn : _keyButtons) {
			if (btn) btn->setEnabled(false);
		}
		if (_targetCombo) _targetCombo->clear();
		if (_targetRow) _targetRow->setVisible(false);
		return;
	}
	_e2eeBlocked = isRoomE2eeBlocked(_coordinator);

	const QString currentTarget = _targetCombo ? _targetCombo->currentData().toString().trimmed() : QString();
	QVector<OpenMeeting::ParticipantInfo> sipParticipants;
	for (const auto &p : _coordinator->participants()) {
		if (!p.isLocal && p.kind == livekit::ParticipantKind::Sip && !p.identity.trimmed().isEmpty()) {
			sipParticipants.push_back(p);
		}
	}
	if (_targetRow && _targetCombo) {
		const bool wasHidden = _targetRow->isHidden();
		_targetCombo->clear();
		for (const auto &p : sipParticipants) {
			const QString id = p.identity.trimmed();
			const QString label = p.name.trimmed().isEmpty() ? id : p.name.trimmed();
			_targetCombo->addItem(label, id);
		}
		if (sipParticipants.size() == 1) {
			_targetCombo->setCurrentIndex(0);
		} else if (sipParticipants.size() > 1) {
			const int idx = _targetCombo->findData(currentTarget);
			_targetCombo->setCurrentIndex(idx >= 0 ? idx : 0);
		}
		const bool showTargetRow = sipParticipants.size() > 1;
		_targetRow->setVisible(showTargetRow);
		if (isVisible() && wasHidden == showTargetRow) {
			adjustSize();
		}
	}

	const bool hasSipTarget = !sipParticipants.isEmpty();
	const bool ready = _coordinator->isMeetingReady() && !_e2eeBlocked && hasSipTarget;
	for (auto *btn : _keyButtons) {
		if (btn) btn->setEnabled(ready);
	}

	if (_statusLabel) {
		if (_e2eeBlocked) {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "DTMF tones are unavailable in end-to-end encrypted (E2EE) meetings."));
		} else if (!_coordinator->isMeetingReady()) {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "Waiting for meeting connection before sending DTMF tones..."));
		} else if (!hasSipTarget) {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "No SIP phone participant is currently in the room; DTMF keypad is disabled."));
		} else {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "Press keys to send masked DTMF tones."));
		}
	}
}

QString SipDtmfKeypadDialog::selectedSipTargetIdentity() const {
	if (!_coordinator || !_targetCombo) {
		return QString();
	}
	const QString targetId = _targetCombo->currentData().toString().trimmed();
	if (targetId.isEmpty()) {
		return QString();
	}
	for (const auto &p : _coordinator->participants()) {
		if (!p.isLocal && p.kind == livekit::ParticipantKind::Sip && p.identity.trimmed() == targetId) {
			return targetId;
		}
	}
	return QString();
}

void SipDtmfKeypadDialog::clearDisplay() {
	_toneCount = 0;
	if (_maskedDisplay) {
		_maskedDisplay->setText(QString());
	}
}

void SipDtmfKeypadDialog::sendDigit(const QString &digit, quint32 code) {
	if (!_coordinator || !_coordinator->isMeetingReady() || _e2eeBlocked) {
		return;
	}
	const QString targetId = selectedSipTargetIdentity();
	if (targetId.isEmpty()) {
		syncRoomState();
		return;
	}
	const QStringList destinations{targetId};
	const auto status = _coordinator->sendSipDtmf(code, digit, destinations);
	switch (status) {
	case livekit::Room::PublishDtmfStatus::Accepted:
		++_toneCount;
		if (_maskedDisplay) {
			_maskedDisplay->setText(QString(std::min(_toneCount, 24), QChar(0x2022)));
		}
		if (_statusLabel) {
			_statusLabel->setText(QCoreApplication::translate("MeetingUI", "DTMF tone sent."));
		}
		break;
	case livekit::Room::PublishDtmfStatus::EncryptionUnsupported:
		_e2eeBlocked = true;
		for (auto *btn : _keyButtons) {
			if (btn) btn->setEnabled(false);
		}
		if (_statusLabel) {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "DTMF tones are unavailable in end-to-end encrypted (E2EE) meetings."));
		}
		break;
	case livekit::Room::PublishDtmfStatus::InvalidArgument:
		if (_statusLabel) {
			_statusLabel->setText(QCoreApplication::translate("MeetingUI", "Unsupported DTMF key."));
		}
		break;
	case livekit::Room::PublishDtmfStatus::Unavailable:
		if (_statusLabel) {
			_statusLabel->setText(QCoreApplication::translate(
				"MeetingUI", "Meeting connection is not ready for DTMF."));
		}
		break;
	}
}

void SipDtmfKeypadDialog::keyPressEvent(QKeyEvent *event) {
	if (!event) {
		QDialog::keyPressEvent(event);
		return;
	}
	const QString text = event->text().toUpper();
	if (text.size() == 1) {
		const QChar ch = text.at(0);
		if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) {
			sendDigit(QString(ch), static_cast<quint32>(ch.unicode() - '0'));
			return;
		}
		if (ch == QLatin1Char('*')) {
			sendDigit(QStringLiteral("*"), 10);
			return;
		}
		if (ch == QLatin1Char('#')) {
			sendDigit(QStringLiteral("#"), 11);
			return;
		}
		if (ch >= QLatin1Char('A') && ch <= QLatin1Char('D')) {
			sendDigit(QString(ch), static_cast<quint32>(12 + (ch.unicode() - 'A')));
			return;
		}
	}
	if (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) {
		clearDisplay();
		return;
	}
	QDialog::keyPressEvent(event);
}

} // namespace MeetingUI
