// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <array>
#include <cstdint>
#include <optional>

namespace Cohavora::Update {

inline constexpr qint64 MaxManifestBytes = 96 * 1024;
inline constexpr qint64 MaxInstallerBytes = 2LL * 1024 * 1024 * 1024;
enum class Artifact { WindowsInstaller, Ubuntu2404Amd64Deb };

struct Release {
    QString version;
    QString notes;
    QByteArray sha256;
    qint64 size = 0;
    QList<QUrl> urls;
    // Authenticated release metadata only; client enforcement is deferred.
    bool forceUpdate = false;
    Artifact artifact = Artifact::WindowsInstaller;
    QString packageVersion;
    qint64 publishedAtEpochSec = 0;
    std::optional<qint64> expiresAtEpochSec;
    QList<QByteArray> signerSha256s;
    std::array<std::uint8_t, 32> manifestDigest{};
};

bool IsSecureUrl(const QUrl &url);
// HTTPS, or the designated Alibaba Web server on HTTP port 80 with a
// canonical static object path below /downloads/ and no query string.
bool IsAllowedUpdateUrl(const QUrl &url);
// Validate original HTTP spelling before QUrl normalizes unreserved escapes
// or ports; HTTP permits no percent encoding and only the exact :80 spelling.
bool IsAllowedUpdateUrlText(const QString &text);
bool IsValidVersion(const QString &version);
bool IsNewerVersion(const QString &candidate, const QString &current);
bool IsManifestFresh(
    const Release &release,
    qint64 nowEpochSec,
    qint64 maxAgeSeconds = 0,
    qint64 maxFutureSkewSeconds = 300);

// publicKey is the 32-byte Ed25519 trust anchor. Parse authenticates the exact
// payload bytes before interpreting release fields; every failure is closed.
std::optional<Release> ParseManifest(
    const QByteArray &envelope,
    const QByteArray &publicKey);
// Separate schema and trust configuration; never accepts a Windows manifest.
std::optional<Release> ParseLinuxManifest(const QByteArray &envelope, const QByteArray &publicKey);

} // namespace Cohavora::Update
