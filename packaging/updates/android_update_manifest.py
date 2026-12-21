# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Create or verify the signed Cohavora Android direct-distribution manifest."""

import argparse
import base64
import datetime as dt
import json
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import urlsplit

from update_manifest import (
    MAX_ENVELOPE_BYTES, MAX_INSTALLER_BYTES, MAX_PAYLOAD_BYTES, MAX_URLS,
    ManifestError, atomic_write, decode_base64, installer_identity, load_json,
    public_key_hex, reject_private_key_in_repository, resolve_optional_expires_at,
    sign_payload, validate_notes, validate_optional_expires_at,
    validate_timestamp, validate_url, validate_version, verify_signature,
)

PACKAGE = "com.cohavora.android"
MAX_VERSION_CODE = 2_100_000_000
BASE_ROOT_FIELDS = {
    "schema", "product", "channel", "version", "notes", "force_update", "published_at", "android-arm64",
}


def validate_payload(payload: object) -> dict:
    if not isinstance(payload, dict) or set(payload) not in (BASE_ROOT_FIELDS, BASE_ROOT_FIELDS | {"expires_at"}):
        raise ManifestError("invalid Android update payload fields")
    if type(payload["schema"]) is not int or payload["schema"] != 3 or (
        payload["product"], payload["channel"]
    ) != ("Cohavora", "stable") or type(payload["force_update"]) is not bool:
        raise ManifestError("invalid Android update schema, product or channel")
    validate_version(payload["version"])
    notes = validate_notes(payload["notes"])
    if any(128 <= ord(c) <= 159 for c in notes):
        raise ManifestError("notes contain unsupported control characters")
    published_at = validate_timestamp(payload["published_at"])
    validate_optional_expires_at(payload, published_at)
    apk = payload["android-arm64"]
    if not isinstance(apk, dict) or set(apk) != {"package", "version_code", "signer_sha256", "size", "sha256", "urls"}:
        raise ManifestError("invalid Android APK fields")
    if apk["package"] != PACKAGE or type(apk["version_code"]) is not int or not 1 <= apk["version_code"] <= MAX_VERSION_CODE:
        raise ManifestError("invalid package or versionCode")
    if type(apk["size"]) is not int or not 1 <= apk["size"] <= MAX_INSTALLER_BYTES:
        raise ManifestError("APK size must be between 1 byte and 2 GiB")
    for field in ("signer_sha256", "sha256"):
        if not isinstance(apk[field], str) or not re.fullmatch("[a-f0-9]{64}", apk[field]):
            raise ManifestError(f"invalid {field}")
    urls = apk["urls"]
    if not isinstance(urls, list) or not 1 <= len(urls) <= MAX_URLS:
        raise ManifestError("invalid APK URL count")
    for url in urls:
        validate_url(url)
        if not url.isascii() or urlsplit(url).scheme != "https":
            raise ManifestError("Android APK URLs must use HTTPS with ASCII URL syntax")
    if len(set(urls)) != len(urls):
        raise ManifestError("duplicate APK URLs")
    return payload


def tool_output(*args: str) -> str:
    result = subprocess.run(args, capture_output=True, encoding="utf-8", errors="replace", timeout=180, check=False)
    if result.returncode:
        raise ManifestError("Android SDK package inspection failed")
    return result.stdout


def apk_metadata(args: argparse.Namespace) -> tuple[str, int, str, int, str]:
    before = args.apk.stat()
    size, digest = installer_identity(args.apk)
    badging = tool_output(args.aapt, "dump", "badging", str(args.apk.resolve()))
    package = re.search(r"^package: name='([^']+)' versionCode='([0-9]+)' versionName='([^']+)'(.*)$", badging, re.M)
    if not package or package[1] != PACKAGE or " split=" in package[4]:
        raise ManifestError("expected a standalone Cohavora Android APK")
    if re.findall(r"^native-code: (.*)$", badging, re.M) != ["'arm64-v8a'"]:
        raise ManifestError("expected the arm64-v8a APK")
    signing = tool_output(args.java, "-jar", str(args.apksigner_jar.resolve()), "verify",
                          "--print-certs", str(args.apk.resolve()))
    signers = re.findall(r"^Signer #([0-9]+) certificate SHA-256 digest: ([0-9A-Fa-f]{64})$", signing, re.M)
    if len(signers) != 1 or signers[0][0] != "1":
        raise ManifestError("APK must have exactly one verified signer")
    after = args.apk.stat()
    if (before.st_mtime_ns, before.st_size) != (after.st_mtime_ns, after.st_size):
        raise ManifestError("APK changed during inspection")
    return package[3], int(package[2]), signers[0][1].lower(), size, digest


def create(args: argparse.Namespace) -> None:
    key = args.private_key.resolve()
    reject_private_key_in_repository(key)
    inputs = {key, args.apk.resolve()}
    if args.notes_file:
        inputs.add(args.notes_file.resolve())
    if args.output.resolve() in inputs:
        raise ManifestError("output must not replace a signing input")
    version, version_code, signer, size, digest = apk_metadata(args)
    if signer != args.signer_sha256.replace(":", "").lower():
        raise ManifestError("APK signer differs from the configured direct channel signer")
    release_notes = ""
    if args.notes_file:
        with args.notes_file.open("rb") as notes:
            release_notes = notes.read(8193).decode("utf-8")
    published_at = getattr(args, "published_at", None) or dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    expires_at = resolve_optional_expires_at(
        published_at,
        expires_at=getattr(args, "expires_at", None),
        expires_in_hours=getattr(args, "expires_in_hours", None),
    )
    raw_payload = {
        "schema": 3, "product": "Cohavora", "channel": "stable", "version": version,
        "notes": release_notes, "force_update": args.force_update,
        "published_at": published_at,
        "android-arm64": {"package": PACKAGE, "version_code": version_code, "signer_sha256": signer,
                          "size": size, "sha256": digest, "urls": args.url},
    }
    if expires_at is not None:
        raw_payload["expires_at"] = expires_at
    payload = validate_payload(raw_payload)
    content = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if len(content) > MAX_PAYLOAD_BYTES:
        raise ManifestError("payload exceeds 48 KiB")
    signature = sign_payload(args.openssl, key, content)
    verify_signature(args.openssl, public_key_hex(args.openssl, key), content, signature)
    envelope = {"payload": base64.b64encode(content).decode("ascii"),
                "signature": base64.b64encode(signature).decode("ascii")}
    atomic_write(args.output, (json.dumps(envelope, separators=(",", ":")) + "\n").encode("utf-8"))
    print(f"Created signed Android manifest for {version} ({version_code})")


def verify(args: argparse.Namespace) -> None:
    with args.manifest.open("rb") as stream:
        content = stream.read(MAX_ENVELOPE_BYTES + 1)
    if len(content) > MAX_ENVELOPE_BYTES:
        raise ManifestError("manifest exceeds 96 KiB")
    envelope = load_json(content)
    if not isinstance(envelope, dict) or set(envelope) != {"payload", "signature"}:
        raise ManifestError("invalid envelope")
    payload_bytes = decode_base64(envelope["payload"], "payload")
    signature = decode_base64(envelope["signature"], "signature")
    if not 0 < len(payload_bytes) <= MAX_PAYLOAD_BYTES or len(signature) != 64:
        raise ManifestError("invalid payload or signature length")
    verify_signature(args.openssl, args.public_key_hex, payload_bytes, signature)
    payload = validate_payload(load_json(payload_bytes))
    apk = payload["android-arm64"]
    if apk_metadata(args) != (payload["version"], apk["version_code"], apk["signer_sha256"], apk["size"], apk["sha256"]):
        raise ManifestError("local APK differs from the signed manifest")
    print(f"Verified signed Android manifest and APK for {payload['version']} ({apk['version_code']})")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl")
    parser.add_argument("--java", default="java")
    parser.add_argument("--aapt", required=True)
    parser.add_argument("--apksigner-jar", required=True, type=Path)
    subcommands = parser.add_subparsers(dest="command", required=True)
    create_cmd = subcommands.add_parser("create")
    create_cmd.add_argument("--apk", required=True, type=Path)
    create_cmd.add_argument("--private-key", required=True, type=Path)
    create_cmd.add_argument("--signer-sha256", required=True)
    create_cmd.add_argument("--url", required=True, action="append")
    create_cmd.add_argument("--notes-file", type=Path)
    create_cmd.add_argument("--force-update", action="store_true")
    create_cmd.add_argument("--published-at")
    create_cmd.add_argument("--expires-at")
    create_cmd.add_argument("--expires-in-hours", type=int)
    create_cmd.add_argument("--output", required=True, type=Path)
    verify_cmd = subcommands.add_parser("verify")
    verify_cmd.add_argument("--apk", required=True, type=Path)
    verify_cmd.add_argument("--manifest", required=True, type=Path)
    verify_cmd.add_argument("--public-key-hex", required=True)
    args = parser.parse_args()
    try:
        (create if args.command == "create" else verify)(args)
    except (ManifestError, OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f"Android update: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
