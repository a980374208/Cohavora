// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/app/automation_ws_options.h"

#include <QtCore/QByteArray>
#include <QtCore/QDir>

#include <algorithm>
#include <cstring>

namespace MeetingApp {

bool NativeAutomationWsOptionEnabled(int argc, char *const argv[]) noexcept {
	for (int i = 1; i < argc; ++i) {
		const char *argument = argv[i];
		if (!argument) {
			continue;
		}
		if (!std::strcmp(argument, "-u") || !std::strcmp(argument, "--username") ||
			!std::strcmp(argument, "-p") || !std::strcmp(argument, "--password")) {
			if (i + 1 < argc) {
				++i;
			}
			continue;
		}
		if (!std::strcmp(argument, "--automation-ws-port") ||
			std::strncmp(argument, "--automation-ws-port=", 21) == 0) {
			return true;
		}
	}
	return qEnvironmentVariableIsSet("COHAVORA_AUTOMATION_WS_PORT") &&
		!qEnvironmentVariableIsEmpty("COHAVORA_AUTOMATION_WS_PORT");
}
namespace {

bool ParsePrefixedArg(
	const QStringList &arguments,
	int &index,
	const QString &flag,
	bool &seen,
	QString &outValue,
	QString &outError) {
	const QString &arg = arguments.at(index);
	const QString eqPrefix = flag + QLatin1Char('=');
	if (arg == flag) {
		if (seen) {
			outError = QStringLiteral("Duplicate automation WS option: %1").arg(flag);
			return false;
		}
		seen = true;
		if (index + 1 >= arguments.size()) {
			outError = QStringLiteral("Automation WS option requires a value: %1").arg(flag);
			return false;
		}
		outValue = arguments.at(++index);
		return true;
	}
	if (arg.startsWith(eqPrefix)) {
		if (seen) {
			outError = QStringLiteral("Duplicate automation WS option: %1").arg(flag);
			return false;
		}
		seen = true;
		outValue = arg.mid(eqPrefix.size());
		return true;
	}
	return true;
}

} // namespace

void AutomationWsOptions::clearSecret() noexcept {
	if (!secret.empty()) {
		volatile char *p = secret.data();
		for (std::size_t i = 0; i < secret.size(); ++i) {
			p[i] = '\0';
		}
	}
	std::string{}.swap(secret);
}

AutomationWsOptions ParseAutomationWsOptions(
	const QStringList &arguments,
	bool debugEnabled) {
	AutomationWsOptions result;

	bool portSeen = false;
	bool readySeen = false;
	QString portRaw;
	QString readyRaw;

	for (int i = 1; i < arguments.size(); ++i) {
		const QString &arg = arguments.at(i);
		if (arg == QStringLiteral("-u") || arg == QStringLiteral("--username") ||
			arg == QStringLiteral("-p") || arg == QStringLiteral("--password")) {
			if (i + 1 < arguments.size()) {
				++i;
			}
			continue;
		}
		if (!ParsePrefixedArg(
				arguments, i, QStringLiteral("--automation-ws-port"),
				portSeen, portRaw, result.error)) {
			result.status = AutomationWsOptionStatus::Invalid;
			return result;
		}
		if (!ParsePrefixedArg(
				arguments, i, QStringLiteral("--automation-ws-ready-file"),
				readySeen, readyRaw, result.error)) {
			result.status = AutomationWsOptionStatus::Invalid;
			return result;
		}
	}

	if (!portSeen && debugEnabled) {
		const QString envPort = qEnvironmentVariable("COHAVORA_AUTOMATION_WS_PORT").trimmed();
		if (!envPort.isEmpty()) {
			portSeen = true;
			portRaw = envPort;
		}
	}
	if (!readySeen && debugEnabled) {
		const QString envReady = qEnvironmentVariable("COHAVORA_AUTOMATION_WS_READY_FILE").trimmed();
		if (!envReady.isEmpty()) {
			readySeen = true;
			readyRaw = envReady;
		}
	}

	QByteArray rawSecret = qgetenv("COHAVORA_AUTOMATION_WS_SECRET");
	if (!rawSecret.isEmpty() || qEnvironmentVariableIsSet("COHAVORA_AUTOMATION_WS_SECRET")) {
		qunsetenv("COHAVORA_AUTOMATION_WS_SECRET");
	}
	auto scrubRawSecret = [&]() {
		if (!rawSecret.isEmpty()) {
			rawSecret.fill('\0');
			rawSecret.clear();
		}
	};

	if (!portSeen && !readySeen) {
		scrubRawSecret();
		return result;
	}

	if (readySeen && !portSeen) {
		scrubRawSecret();
		result.status = AutomationWsOptionStatus::Invalid;
		result.error = QStringLiteral("--automation-ws-ready-file requires --automation-ws-port.");
		return result;
	}

#if !defined(COHAVORA_ENABLE_AUTOMATION_WS)
	scrubRawSecret();
	result.status = AutomationWsOptionStatus::Invalid;
	result.error = QStringLiteral("Automation WebSocket support is disabled in this build.");
	return result;
#else
	bool ok = false;
	const uint parsedPort = portRaw.trimmed().toUInt(&ok);
	if (!ok || parsedPort > 65535u) {
		scrubRawSecret();
		result.status = AutomationWsOptionStatus::Invalid;
		result.error = QStringLiteral("Invalid --automation-ws-port value (expected 0..65535).");
		return result;
	}

	if (rawSecret.isEmpty()) {
		scrubRawSecret();
		result.status = AutomationWsOptionStatus::Invalid;
		result.error = QStringLiteral("COHAVORA_AUTOMATION_WS_SECRET must be set and non-empty when automation WS is enabled.");
		return result;
	}

	const QString trimmedReady = readyRaw.trimmed();
	if (!trimmedReady.isEmpty() && !QDir::isAbsolutePath(trimmedReady)) {
		scrubRawSecret();
		result.status = AutomationWsOptionStatus::Invalid;
		result.error = QStringLiteral("--automation-ws-ready-file must be an absolute path.");
		return result;
	}

	result.status = AutomationWsOptionStatus::Enabled;
	result.port = static_cast<std::uint16_t>(parsedPort);
	result.readyFilePath = trimmedReady;
	result.secret.assign(rawSecret.constData(), static_cast<std::size_t>(rawSecret.size()));
	scrubRawSecret();
	return result;
#endif
}

} // namespace MeetingApp
