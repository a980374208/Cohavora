// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "base/qt_connection.h"
#include "src/ui/meeting_room_window.h"

namespace MeetingUI {

// The stage owns the widget. Each binding owns only its subscriptions and the
// right to dispatch to this window, including when the same canvas is rebound.
class MeetingRoomWindow::VideoCanvasBinding final : public QObject {
	using Canvas = livekit::render::VideoCanvas;

public:
	explicit VideoCanvasBinding(MeetingRoomWindow &window)
	: _window(&window)
	, _canvas(window._videoCanvas) {
		// Deliver to the window so that a callback may retire its own binding.
		// A queued invocation can survive disconnect(), but not this identity.
		const auto current = [binding = QPointer<VideoCanvasBinding>(this)]() -> MeetingRoomWindow * {
			if (!binding || !binding->_window || !binding->_canvas) return nullptr;
			auto *owner = binding->_window.data();
			if (owner->_videoCanvasBinding.get() != binding.data()
				|| owner->_videoCanvas != binding->_canvas.data()) return nullptr;
			return owner;
		};
		const auto interactive = [current]() -> MeetingRoomWindow * {
			auto *owner = current();
			if (!owner || !owner->_usingGpuBackend.load(std::memory_order_acquire)
				|| !owner->_sessionRunning.load(std::memory_order_acquire)
				|| !owner->_videoCanvas->rendererReady()) return nullptr;
			return owner;
		};
		_initialized.reset(connect(_canvas.data(), &Canvas::rendererInitialized,
			&window, [current] {
				if (auto *owner = current()) owner->tryActivateGpuBackend();
			}, Qt::QueuedConnection));
		_unavailable.reset(connect(_canvas.data(), &Canvas::rendererUnavailable,
			&window, [current] {
				if (auto *owner = current()) owner->fallBackToQtCpuBackend();
			}, Qt::QueuedConnection));
		_doubleClick.reset(connect(_canvas.data(), &Canvas::tileDoubleClicked,
			&window, [interactive](const QString &key) {
				if (auto *owner = interactive()) owner->togglePinForRenderKey(key);
			}));
		_menu.reset(connect(_canvas.data(), &Canvas::tilePinRequested,
			&window, [interactive](const QString &key) {
				if (auto *owner = interactive()) owner->showVideoTileMenu(key);
			}));
	}

	// Invalidate pending delivery before the session or its surfaces start to
	// unwind. The render session can still need the canvas until deactivation.
	void revoke() {
		_window.clear();
		_initialized.reset();
		_unavailable.reset();
		_doubleClick.reset();
		_menu.reset();
	}

	void retire() {
		revoke();
		const auto canvas = _canvas;
		_canvas.clear();
		if (canvas) canvas->shutdownRenderer();
		if (canvas) canvas->hide();
	}

private:
	QPointer<MeetingRoomWindow> _window;
	QPointer<Canvas> _canvas;
	base::qt_connection _initialized;
	base::qt_connection _unavailable;
	base::qt_connection _doubleClick;
	base::qt_connection _menu;
};

} // namespace MeetingUI
