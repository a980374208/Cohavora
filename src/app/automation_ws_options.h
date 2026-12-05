// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <cstdint>
#include <string>

namespace MeetingApp {

enum class AutomationWsOptionStatus {
	Disabled,
	Enabled,
	Invalid,
};

struct AutomationWsOptions {
	AutomationWsOptionStatus status = AutomationWsOptionStatus::Disabled;
	std::uint16_t port = 0;
	QString readyFilePath;
	std::string secret;
	QString error;

	void clearSecret() noexcept;
};

[[nodiscard]] bool NativeAutomationWsOptionEnabled(
	int argc,
	char *const argv[]) noexcept;

[[nodiscard]] AutomationWsOptions ParseAutomationWsOptions(
	const QStringList &arguments,
	bool debugEnabled);

} // namespace MeetingApp
