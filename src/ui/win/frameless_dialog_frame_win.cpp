// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/frameless_dialog_frame.h"
#include "src/ui/app_theme.h"

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QObject>
#include <QtCore/QOperatingSystemVersion>
#include <QtCore/QPointer>
#include <QtCore/QtMath>
#include <QtWidgets/QStyle>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <optional>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

namespace MeetingUI {
namespace {

constexpr DWORD kDwmwaNcRenderingPolicy = 2;
constexpr DWORD kDwmncrpEnabled = 2;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpRound = 2;

bool supportsHardwareRoundCorners() {
	return QOperatingSystemVersion::current() >=
		QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22000);
}

void syncSquareFallbackBorder(QWidget &window, bool squareFallback) {
	if (window.property("framelessSquareBorder").toBool() != squareFallback) {
		window.setProperty("framelessSquareBorder", squareFallback);
	}
	const auto children = window.findChildren<QWidget *>();
	for (auto *child : children) {
		if (!child || !child->property("linuxWindowFrameSurface").toBool()) {
			continue;
		}
		if (child->property("framelessSquareBorder").toBool() == squareFallback) {
			continue;
		}
		child->setProperty("framelessSquareBorder", squareFallback);
		if (auto *st = child->style()) {
			st->unpolish(child);
			st->polish(child);
		}
		child->update();
	}
}

class WinFramelessDialogFrame final : public QObject, public QAbstractNativeEventFilter {
public:
	WinFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options)
		: QObject(&window)
		, window_(&window)
		, options_(std::move(options)) {
		setObjectName(QStringLiteral("winFramelessDialogFrame"));
		options_.radius = std::max(0, options_.radius);
		options_.resizeMargin = options_.resizable ? std::max(1, options_.resizeMargin) : 0;

		window.setAttribute(Qt::WA_TranslucentBackground, false);
		window.setProperty("nativeOpaqueFrameless", true);
		syncSquareFallbackBorder(window, !supportsHardwareRoundCorners());

		window.installEventFilter(this);
		if (auto *app = QCoreApplication::instance()) {
			app->installNativeEventFilter(this);
			installedNativeFilter_ = true;
		}

		AppTheme::observeChanges(*this, [this] {
			applyDwmThemeAndCorners();
		});

		if (window.testAttribute(Qt::WA_WState_Created)) {
			syncNativeWindow();
		}
	}

	~WinFramelessDialogFrame() override {
		if (installedNativeFilter_) {
			if (auto *app = QCoreApplication::instance()) {
				app->removeNativeEventFilter(this);
			}
			installedNativeFilter_ = false;
		}
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == window_ && window_) {
			switch (event->type()) {
			case QEvent::WinIdChange:
				hwnd_ = window_->testAttribute(Qt::WA_WState_Created)
					? reinterpret_cast<HWND>(window_->internalWinId())
					: nullptr;
				if (hwnd_) {
					syncNativeWindow();
				}
				break;
			case QEvent::Show:
			case QEvent::WindowStateChange:
				syncNativeWindow();
				break;
			default:
				break;
			}
		}
		return QObject::eventFilter(watched, event);
	}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override {
#else
	bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override {
#endif
		if (!window_ || !message || !result || eventType != QByteArrayLiteral("windows_generic_MSG")) {
			return false;
		}
		const auto *msg = static_cast<const MSG *>(message);
		// Never touch or consume WM_DESTROY so ScopedUiaWindowCleanup always runs.
		if (!msg->hwnd || msg->message == WM_DESTROY) {
			return false;
		}
		if (!hwnd_ && window_->testAttribute(Qt::WA_WState_Created)) {
			hwnd_ = reinterpret_cast<HWND>(window_->internalWinId());
		}
		const HWND handle = hwnd_;
		if (!handle) {
			return false;
		}

		if (options_.resizable && msg->message == WM_NCHITTEST &&
				msg->hwnd != handle && ::IsChild(handle, msg->hwnd)) {
			if (hitTestResizeEdges(handle, msg->lParam) != HTCLIENT) {
				*result = HTTRANSPARENT;
				return true;
			}
			return false;
		}

		if (msg->hwnd != handle) {
			return false;
		}

		if (msg->message == WM_ERASEBKGND) {
			if (!firstPainted_ && msg->wParam) {
				HDC hdc = reinterpret_cast<HDC>(msg->wParam);
				RECT client{};
				if (::GetClientRect(handle, &client)) {
					const QColor bg = AppTheme::color(AppTheme::ColorRole::Window);
					if (HBRUSH brush = ::CreateSolidBrush(RGB(bg.red(), bg.green(), bg.blue()))) {
						::FillRect(hdc, &client, brush);
						::DeleteObject(brush);
					}
				}
			}
			*result = 1;
			return true;
		}

		if (msg->message == WM_PAINT) {
			firstPainted_ = true;
			return false;
		}

		if (msg->message == WM_NCACTIVATE) {
			*result = ::DefWindowProcW(handle, msg->message, msg->wParam, static_cast<LPARAM>(-1));
			return true;
		}

		if (msg->message == WM_NCCALCSIZE) {
			if (msg->wParam == TRUE && ::IsZoomed(handle)) {
				auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
				if (HMONITOR monitor = ::MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST)) {
					MONITORINFO mi{};
					mi.cbSize = sizeof(mi);
					if (::GetMonitorInfoW(monitor, &mi)) {
						params->rgrc[0] = mi.rcWork;
					}
				}
			}
			*result = 0;
			return true;
		}

		if (msg->message == WM_NCHITTEST) {
			POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
			RECT client{};
			if (!::ScreenToClient(handle, &pt) || !::GetClientRect(handle, &client) ||
					!::PtInRect(&client, pt)) {
				return false;
			}
			if (options_.resizable && !window_->isMaximized() && !window_->isFullScreen()) {
				const int edgeHit = hitTestResizeEdges(handle, msg->lParam);
				if (edgeHit != HTCLIENT) {
					*result = edgeHit;
					return true;
				}
			}
			const qreal dpr = std::max<qreal>(1.0, window_->devicePixelRatioF());
			const QPoint logicalPt(qRound(pt.x / dpr), qRound(pt.y / dpr));
			if (options_.captionHitTest && options_.captionHitTest(logicalPt)) {
				*result = HTCAPTION;
				return true;
			}
			*result = HTCLIENT;
			return true;
		}

		return false;
	}

private:
	void syncNativeWindow() {
		if (!window_ || !window_->isWindow() || !window_->testAttribute(Qt::WA_WState_Created)) {
			return;
		}
		const HWND handle = reinterpret_cast<HWND>(window_->internalWinId());
		if (!handle) {
			return;
		}
		hwnd_ = handle;
		if (!installedNativeFilter_) {
			if (auto *app = QCoreApplication::instance()) {
				app->installNativeEventFilter(this);
				installedNativeFilter_ = true;
			}
		}

		const LONG_PTR oldExStyle = ::GetWindowLongPtrW(handle, GWL_EXSTYLE);
		if (oldExStyle & LONG_PTR(WS_EX_CONTEXTHELP)) {
			::SetWindowLongPtrW(handle, GWL_EXSTYLE, oldExStyle & ~LONG_PTR(WS_EX_CONTEXTHELP));
		}

		const LONG_PTR oldStyle = ::GetWindowLongPtrW(handle, GWL_STYLE);
		LONG_PTR style = oldStyle & ~LONG_PTR(WS_CAPTION);
		if (options_.toolPopup) {
			style &= ~LONG_PTR(WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU);
			style |= LONG_PTR(WS_POPUP | WS_CLIPCHILDREN);
		} else {
			style |= LONG_PTR(WS_THICKFRAME | WS_SYSMENU | WS_CLIPCHILDREN);
			if (!options_.resizable) {
				style &= ~LONG_PTR(WS_MAXIMIZEBOX | WS_MINIMIZEBOX);
			} else {
				if (window_->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)) {
					style |= LONG_PTR(WS_MAXIMIZEBOX);
				} else {
					style &= ~LONG_PTR(WS_MAXIMIZEBOX);
				}
				if (window_->windowFlags().testFlag(Qt::WindowMinimizeButtonHint)) {
					style |= LONG_PTR(WS_MINIMIZEBOX);
				} else {
					style &= ~LONG_PTR(WS_MINIMIZEBOX);
				}
			}
		}

		const bool styleChanged = (style != oldStyle);
		if (styleChanged) {
			::SetWindowLongPtrW(handle, GWL_STYLE, style);
		}

		applyDwmAttributesToHandle(handle);

		if (styleChanged || lastFramedHwnd_ != handle) {
			if (lastFramedHwnd_ != handle) {
				firstPainted_ = false;
			}
			lastFramedHwnd_ = handle;
			::SetWindowPos(
				handle,
				nullptr,
				0,
				0,
				0,
				0,
				SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}

	void applyDwmThemeAndCorners() {
		if (!window_ || !window_->isWindow() || !window_->testAttribute(Qt::WA_WState_Created)) {
			return;
		}
		const HWND handle = reinterpret_cast<HWND>(window_->internalWinId());
		if (!handle) {
			return;
		}
		applyDwmAttributesToHandle(handle);
	}

	void applyDwmAttributesToHandle(HWND handle) {
		DWORD ncrp = kDwmncrpEnabled;
		::DwmSetWindowAttribute(handle, kDwmwaNcRenderingPolicy, &ncrp, sizeof(ncrp));

		const MARGINS margins = {1, 1, 1, 1};
		::DwmExtendFrameIntoClientArea(handle, &margins);

		DWORD preference = kDwmwcpRound;
		const HRESULT hrRound = ::DwmSetWindowAttribute(
			handle,
			kDwmwaWindowCornerPreference,
			&preference,
			sizeof(preference));
		if (window_) {
			syncSquareFallbackBorder(*window_, !SUCCEEDED(hrRound));
		}

		const BOOL dark = (AppTheme::effectiveTheme() == AppTheme::Theme::Dark) ? TRUE : FALSE;
		::DwmSetWindowAttribute(handle, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
	}

	int hitTestResizeEdges(HWND handle, LPARAM lParam) const {
		if (!window_ || !options_.resizable || options_.resizeMargin <= 0 ||
				window_->isMaximized() || window_->isFullScreen()) {
			return HTCLIENT;
		}
		POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
		RECT client{};
		if (!::ScreenToClient(handle, &pt) || !::GetClientRect(handle, &client) ||
				!::PtInRect(&client, pt)) {
			return HTCLIENT;
		}
		const int edge = std::max(
			1,
			qRound(options_.resizeMargin * std::max<qreal>(1.0, window_->devicePixelRatioF())));
		const bool canResizeX = window_->minimumWidth() < window_->maximumWidth();
		const bool canResizeY = window_->minimumHeight() < window_->maximumHeight();
		const bool left = canResizeX && (pt.x < edge);
		const bool right = canResizeX && (pt.x >= client.right - edge);
		const bool top = canResizeY && (pt.y < edge);
		const bool bottom = canResizeY && (pt.y >= client.bottom - edge);
		if (top && left) return HTTOPLEFT;
		if (top && right) return HTTOPRIGHT;
		if (bottom && left) return HTBOTTOMLEFT;
		if (bottom && right) return HTBOTTOMRIGHT;
		if (left) return HTLEFT;
		if (right) return HTRIGHT;
		if (top) return HTTOP;
		if (bottom) return HTBOTTOM;
		return HTCLIENT;
	}

	QPointer<QWidget> window_;
	FramelessDialogFrameOptions options_;
	HWND hwnd_ = nullptr;
	HWND lastFramedHwnd_ = nullptr;
	bool installedNativeFilter_ = false;
	bool firstPainted_ = false;
};

class WinNativeDialogDecoration final : public QObject {
public:
	explicit WinNativeDialogDecoration(QWidget &window)
		: QObject(&window)
		, window_(&window) {
		setObjectName(QStringLiteral("winNativeDialogDecoration"));
		window.installEventFilter(this);
		AppTheme::observeChanges(*this, [this] {
			applyAttributes();
		});
		if (window.testAttribute(Qt::WA_WState_Created)) {
			applyAttributes();
		}
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == window_ && window_) {
			if (event->type() == QEvent::Show || event->type() == QEvent::WinIdChange) {
				applyAttributes();
			}
		}
		return QObject::eventFilter(watched, event);
	}

private:
	void applyAttributes() {
		if (!window_ || !window_->isWindow() ||
				window_->testAttribute(Qt::WA_TranslucentBackground) ||
				!window_->testAttribute(Qt::WA_WState_Created)) {
			return;
		}
		if (window_->findChild<QObject *>(QStringLiteral("winFramelessDialogFrame"), Qt::FindDirectChildrenOnly)) {
			return;
		}
		const HWND handle = reinterpret_cast<HWND>(window_->internalWinId());
		if (!handle) {
			return;
		}
		DWORD preference = kDwmwcpRound;
		::DwmSetWindowAttribute(
			handle,
			kDwmwaWindowCornerPreference,
			&preference,
			sizeof(preference));
		const bool isDark = (AppTheme::effectiveTheme() == AppTheme::Theme::Dark);
		const BOOL dark = isDark ? TRUE : FALSE;
		::DwmSetWindowAttribute(
			handle,
			kDwmwaUseImmersiveDarkMode,
			&dark,
			sizeof(dark));
		if (lastDark_.has_value() && *lastDark_ != isDark && window_->isVisible()) {
			::SetWindowPos(
				handle,
				nullptr,
				0,
				0,
				0,
				0,
				SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		lastDark_ = isDark;
	}

	QPointer<QWidget> window_;
	std::optional<bool> lastDark_;
};

} // namespace

void installFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options) {
	if (window.findChild<QObject *>(QStringLiteral("winFramelessDialogFrame"), Qt::FindDirectChildrenOnly)) {
		return;
	}
	new WinFramelessDialogFrame(window, std::move(options));
}

void installNativeDialogDecoration(QWidget &window) {
	if (window.findChild<QObject *>(QStringLiteral("winNativeDialogDecoration"), Qt::FindDirectChildrenOnly)) {
		return;
	}
	new WinNativeDialogDecoration(window);
}

} // namespace MeetingUI
