// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import com.cohavora.kernel.UpdateManifestNative
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrlOrNull
import org.json.JSONArray
import org.json.JSONObject
import java.net.URI
import java.text.SimpleDateFormat
import java.util.Locale
import java.util.TimeZone

internal const val MAX_UPDATE_ENVELOPE = 96 * 1024
private const val MAX_APK_BYTES = 2L * 1024 * 1024 * 1024
private val SHA256 = Regex("[a-f0-9]{64}")
private val VERSION = Regex("(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)")
private val UTC = Regex("[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z")

internal fun updateUrl(raw: String): HttpUrl {
    require(raw.length <= 4096 && raw.all { it in '!'..'~' && it != '\\' })
    val uri = URI(raw)
    require(uri.scheme.equals("https", true) && !uri.host.isNullOrBlank() &&
        uri.rawUserInfo == null && uri.rawFragment == null && (uri.port == -1 || uri.port == 443))
    return requireNotNull(raw.toHttpUrlOrNull())
}

internal fun ByteArray.updateHex(): String = joinToString("") { "%02x".format(Locale.ROOT, it.toInt() and 0xff) }

internal data class AndroidUpdateManifest(
    val version: String,
    val versionCode: Long,
    val notes: String,
    val forceUpdate: Boolean,
    val signer: String,
    val size: Long,
    val sha256: String,
    val urls: List<HttpUrl>,
    val publishedAtEpochSec: Long = 0L,
    val expiresAtEpochSec: Long? = null,
) {
    companion object {
        private val BASE_ROOT_KEYS = setOf(
            "schema", "product", "channel", "version", "notes", "force_update", "published_at", "android-arm64",
        )

        fun authenticate(
            envelope: ByteArray,
            key: ByteArray,
            packageName: String,
            nowEpochSec: Long = System.currentTimeMillis() / 1000L,
        ): AndroidUpdateManifest {
            val payload = requireNotNull(UpdateManifestNative.authenticate(envelope, key))
            val root = JSONObject(payload.toString(Charsets.UTF_8))
            val rootKeys = root.keys().asSequence().toSet()
            require(rootKeys == BASE_ROOT_KEYS || rootKeys == BASE_ROOT_KEYS + "expires_at")
            require(root.integer("schema") == 3L && root.opt("product") == "Cohavora" && root.opt("channel") == "stable")
            val version = root.string("version")
            require(VERSION.matches(version) && version.split('.').all { it.toIntOrNull() != null })
            val notes = root.string("notes")
            require(notes.toByteArray(Charsets.UTF_8).size <= 8192 &&
                notes.none { it.isISOControl() && it != '\n' && it != '\r' && it != '\t' })
            val publishedAtEpochSec = parseUtcEpochSec(root.string("published_at"))
            val expiresAtEpochSec = if (root.has("expires_at")) {
                parseUtcEpochSec(root.string("expires_at")).also { exp ->
                    require(exp > publishedAtEpochSec && nowEpochSec <= exp)
                }
            } else {
                null
            }
            val apk = root.opt("android-arm64") as? JSONObject ?: error("APK object")
            require(apk.keys().asSequence().toSet() == setOf("package", "version_code", "signer_sha256", "size", "sha256", "urls"))
            require(apk.opt("package") == packageName)
            val urls = apk.opt("urls") as? JSONArray ?: error("APK URLs")
            require(urls.length() in 1..8)
            val mirrors = List(urls.length()) { updateUrl(urls.opt(it) as? String ?: error("APK URL")) }
            require(mirrors.distinct().size == mirrors.size)
            return AndroidUpdateManifest(
                version, apk.integer("version_code").also { require(it in 1L..2_100_000_000L) },
                notes, root.opt("force_update") as? Boolean ?: error("Force update flag"),
                apk.string("signer_sha256").also { require(SHA256.matches(it)) },
                apk.integer("size").also { require(it in 1..MAX_APK_BYTES) },
                apk.string("sha256").also { require(SHA256.matches(it)) }, mirrors,
                publishedAtEpochSec, expiresAtEpochSec,
            )
        }

        private fun parseUtcEpochSec(raw: String): Long {
            require(UTC.matches(raw))
            val format = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.ROOT).apply {
                isLenient = false
                timeZone = TimeZone.getTimeZone("UTC")
            }
            val parsed = requireNotNull(format.parse(raw))
            return parsed.time / 1000L
        }

        private fun JSONObject.string(name: String): String = opt(name) as? String ?: error(name)
        private fun JSONObject.integer(name: String): Long = when (val value = opt(name)) {
            is Int -> value.toLong()
            is Long -> value
            else -> error(name)
        }
    }
}
