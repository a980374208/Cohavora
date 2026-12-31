// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <functional>

class QWidget;

namespace MeetingUI {

class MainShellWindowInterface {
public:
	virtual ~MainShellWindowInterface() = default;

	virtual void setQuitRequestedHandler(std::function<void()> handler) = 0;
	virtual void setRestartRequestedHandler(std::function<void()> handler) = 0;
	virtual void setSkipSpontaneousCloseConfirmation(bool skip) = 0;
	virtual void setSessionEndPending(bool pending) = 0;
	virtual void prepareForQuit() = 0;
	[[nodiscard]] virtual bool isMinimizedToTray() const = 0;
	virtual void restoreFromTray() = 0;
	[[nodiscard]] virtual QWidget *asWidget() noexcept = 0;
};

} // namespace MeetingUI
