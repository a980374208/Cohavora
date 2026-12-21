// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtGui/QFocusEvent>
#include <QtGui/QHideEvent>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCursor>
#include <QtGui/QTextDocument>
#include <QtGui/QTextLayout>
#include <QtWidgets/QPlainTextEdit>

namespace MeetingUI {

// Qt's QPlainTextEditPrivate::placeHolderTextToBeShown() only checks
// document()->isEmpty() && !placeholderText().isEmpty(), ignoring active IME
// preedit text (observed in Qt 5.15.18 and Qt 6.11.0). Suppress the native
// placeholder while composing so it never overlaps preedit text, and keep the
// real string here so retranslation and state restoration stay consistent.
class ImePlaceholderPlainTextEdit : public QPlainTextEdit {
public:
	explicit ImePlaceholderPlainTextEdit(QWidget *parent = nullptr)
		: QPlainTextEdit(parent) {
		connect(this, &QPlainTextEdit::textChanged, this, [this] {
			syncPlaceholderForPreedit();
		});
	}

	void setManagedPlaceholderText(const QString &text) {
		_managedPlaceholderText = text;
		syncPlaceholderForPreedit();
	}

	void syncPlaceholderForPreedit() {
		const QString desired = hasActivePreedit() ? QString() : _managedPlaceholderText;
		if (QPlainTextEdit::placeholderText() != desired) {
			QPlainTextEdit::setPlaceholderText(desired);
			if (viewport()) {
				viewport()->update();
			}
		}
	}

protected:
	void inputMethodEvent(QInputMethodEvent *e) override {
		if (e && !e->preeditString().isEmpty() && !isReadOnly() && isEnabled() &&
			!QPlainTextEdit::placeholderText().isEmpty()) {
			QPlainTextEdit::setPlaceholderText(QString());
			if (viewport()) {
				viewport()->update();
			}
		}
		QPlainTextEdit::inputMethodEvent(e);
		syncPlaceholderForPreedit();
	}

	void focusOutEvent(QFocusEvent *e) override {
		QPlainTextEdit::focusOutEvent(e);
		syncPlaceholderForPreedit();
	}

	void hideEvent(QHideEvent *e) override {
		QPlainTextEdit::hideEvent(e);
		syncPlaceholderForPreedit();
	}

private:
	bool hasActivePreedit() const {
		const QTextBlock cursorBlock = textCursor().block();
		if (cursorBlock.isValid() && cursorBlock.layout() &&
			!cursorBlock.layout()->preeditAreaText().isEmpty()) {
			return true;
		}
		const QTextDocument *doc = document();
		if (doc && doc->isEmpty()) {
			const QTextBlock firstBlock = doc->firstBlock();
			if (firstBlock.isValid() && firstBlock.layout() &&
				!firstBlock.layout()->preeditAreaText().isEmpty()) {
				return true;
			}
		}
		return false;
	}

	QString _managedPlaceholderText;
};

} // namespace MeetingUI
