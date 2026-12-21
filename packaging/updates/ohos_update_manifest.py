# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Create or verify the signed Cohavora HarmonyOS NEXT direct-distribution manifest."""

import argparse
import base64
import datetime as dt
import json
import re
import subprocess
import sys
import zipfile
from pathlib import Path
from urllib.parse import urlsplit

from update_manifest import (
    MAX_ENVELOPE_BYTES,
    MAX_INSTALLER_BYTES,
    MAX_PAYLOAD_BYTES,
    MAX_URLS,
    ManifestError,
    atomic_write,
    decode_base64,
    installer_identity,
    load_json,
    public_key_hex,
    reject_private_key_in_repository,
    resolve_optional_expires_at,
    sign_payload,
    validate_notes,
    validate_optional_expires_at,
    validate_timestamp,
    validate_url,
    validate_version,
    verify_signature,
)

BUNDLE_NAME = "com.cohavora.ohos"
MAX_VERSION_CODE = 2_100_000_000
HAP_SIG_BLOCK_MAGIC_V2 = b"HAP Sig Block 42"
HAP_SIG_BLOCK_MAGIC_V3 = b"OHOS Sig Block 3"
REQUIRED_ABIS = ("arm64-v8a", "x86_64")
ABI_TARGET_KEYS = {
    "arm64-v8a": "ohos-arm64",
    "x86_64": "ohos-x86_64",
}
TARGET_KEY_ABIS = {target_key: abi for abi, target_key in ABI_TARGET_KEYS.items()}
BASE_ROOT_FIELDS = {
    "schema",
    "product",
    "channel",
    "version",
    "notes",
    "force_update",
    "published_at",
}


def validate_payload(payload: object) -> dict:
    if not isinstance(payload, dict):
        raise ManifestError("invalid HarmonyOS update payload fields")
    keys = set(payload)
    target_keys = keys & set(TARGET_KEY_ABIS)
    extra_keys = keys - BASE_ROOT_FIELDS - {"expires_at"} - set(TARGET_KEY_ABIS)
    if not BASE_ROOT_FIELDS.issubset(keys) or extra_keys or not target_keys:
        raise ManifestError("invalid HarmonyOS update payload fields")
    if (
        type(payload["schema"]) is not int
        or payload["schema"] != 3
        or (payload["product"], payload["channel"]) != ("Cohavora", "stable")
        or type(payload["force_update"]) is not bool
    ):
        raise ManifestError("invalid HarmonyOS update schema, product or channel")
    validate_version(payload["version"])
    notes = validate_notes(payload["notes"])
    if any(128 <= ord(c) <= 159 for c in notes):
        raise ManifestError("notes contain unsupported control characters")
    published_at = validate_timestamp(payload["published_at"])
    validate_optional_expires_at(payload, published_at)
    for target_key in sorted(target_keys):
        hap = payload[target_key]
        if not isinstance(hap, dict) or set(hap) != {
            "bundle_name",
            "version_code",
            "abi",
            "size",
            "sha256",
            "urls",
        }:
            raise ManifestError("invalid HarmonyOS HAP fields")
        if (
            hap["bundle_name"] != BUNDLE_NAME
            or type(hap["version_code"]) is not int
            or not 1 <= hap["version_code"] <= MAX_VERSION_CODE
        ):
            raise ManifestError("invalid bundle_name or version_code")
        if hap["abi"] not in REQUIRED_ABIS or hap["abi"] != TARGET_KEY_ABIS[target_key]:
            raise ManifestError("invalid HarmonyOS ABI")
        if type(hap["size"]) is not int or not 1 <= hap["size"] <= MAX_INSTALLER_BYTES:
            raise ManifestError("HAP size must be between 1 byte and 2 GiB")
        if not isinstance(hap["sha256"], str) or not re.fullmatch("[a-f0-9]{64}", hap["sha256"]):
            raise ManifestError("invalid sha256")
        urls = hap["urls"]
        if not isinstance(urls, list) or not 1 <= len(urls) <= MAX_URLS:
            raise ManifestError("invalid HAP URL count")
        for url in urls:
            validate_url(url)
            if not url.isascii() or urlsplit(url).scheme != "https":
                raise ManifestError("HarmonyOS HAP URLs must use HTTPS with ASCII URL syntax")
        if len(set(urls)) != len(urls):
            raise ManifestError("duplicate HAP URLs")
    return payload


def has_hap_signing_block(hap_path: Path) -> bool:
    overlap = b""
    with hap_path.open("rb") as stream:
        while True:
            chunk = stream.read(65536)
            if not chunk:
                break
            window = overlap + chunk
            if HAP_SIG_BLOCK_MAGIC_V2 in window or HAP_SIG_BLOCK_MAGIC_V3 in window:
                return True
            overlap = window[-32:]
    return False


def hap_metadata(hap_path: Path, expected_abi: str, allow_unsigned: bool = False) -> tuple[str, int, str, int, str]:
    before = hap_path.stat()
    size, digest = installer_identity(hap_path)
    if not allow_unsigned and not has_hap_signing_block(hap_path):
        raise ManifestError("HAP archive does not contain an OHOS/HAP signing block")
    try:
        with zipfile.ZipFile(hap_path, "r") as zf:
            names = set(zf.namelist())
            bundle_name = ""
            version_code = 0
            version_name = ""
            if "pack.info" in names:
                pack_info = json.loads(zf.read("pack.info").decode("utf-8"))
                app_info = pack_info.get("summary", {}).get("app", {})
                bundle_name = str(app_info.get("bundleName", "")).strip()
                ver_info = app_info.get("version", {})
                version_code = int(ver_info.get("code", 0))
                version_name = str(ver_info.get("name", "")).strip()
            if (not bundle_name or version_code <= 0 or not version_name) and "module.json" in names:
                mod_info = json.loads(zf.read("module.json").decode("utf-8"))
                app_info = mod_info.get("app", {})
                bundle_name = bundle_name or str(app_info.get("bundleName", "")).strip()
                version_code = version_code or int(app_info.get("versionCode", 0))
                version_name = version_name or str(app_info.get("versionName", "")).strip()
            if bundle_name != BUNDLE_NAME or version_code <= 0 or not version_name:
                raise ManifestError(
                    f"expected a Cohavora HarmonyOS HAP ({BUNDLE_NAME}) with valid version metadata"
                )
            lib_prefix = f"libs/{expected_abi}/"
            if not any(name.startswith(lib_prefix) and name.endswith(".so") for name in names):
                raise ManifestError(f"HAP is missing native libraries for ABI '{expected_abi}'")
    except (zipfile.BadZipFile, json.JSONDecodeError, KeyError, TypeError, ValueError) as exc:
        raise ManifestError(f"failed to inspect HAP metadata: {exc}") from exc

    after = hap_path.stat()
    if (before.st_mtime_ns, before.st_size) != (after.st_mtime_ns, after.st_size):
        raise ManifestError("HAP changed during inspection")
    return version_name, version_code, expected_abi, size, digest


def create(args: argparse.Namespace) -> None:
    key = args.private_key.resolve()
    reject_private_key_in_repository(key)
    inputs = {key, args.hap.resolve()}
    if args.notes_file:
        inputs.add(args.notes_file.resolve())
    if args.output.resolve() in inputs:
        raise ManifestError("output must not replace a signing input")
    version, version_code, abi, size, digest = hap_metadata(
        args.hap, args.abi, allow_unsigned=args.allow_unsigned
    )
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
    target_key = ABI_TARGET_KEYS[abi]
    raw_payload = {
        "schema": 3,
        "product": "Cohavora",
        "channel": "stable",
        "version": version,
        "notes": release_notes,
        "force_update": args.force_update,
        "published_at": published_at,
        target_key: {
            "bundle_name": BUNDLE_NAME,
            "version_code": version_code,
            "abi": abi,
            "size": size,
            "sha256": digest,
            "urls": args.url,
        },
    }
    if expires_at is not None:
        raw_payload["expires_at"] = expires_at
    payload = validate_payload(raw_payload)
    content = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if len(content) > MAX_PAYLOAD_BYTES:
        raise ManifestError("payload exceeds 48 KiB")
    signature = sign_payload(args.openssl, key, content)
    verify_signature(args.openssl, public_key_hex(args.openssl, key), content, signature)
    envelope = {
        "payload": base64.b64encode(content).decode("ascii"),
        "signature": base64.b64encode(signature).decode("ascii"),
    }
    atomic_write(args.output, (json.dumps(envelope, separators=(",", ":")) + "\n").encode("utf-8"))
    print(f"Created signed HarmonyOS manifest for {version} ({version_code}, {abi})")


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
    preferred_key = ABI_TARGET_KEYS.get(getattr(args, "abi", None) or "")
    if preferred_key is not None and preferred_key in payload:
        hap = payload[preferred_key]
    elif "ohos-arm64" in payload:
        hap = payload["ohos-arm64"]
    else:
        hap = payload["ohos-x86_64"]
    inspected = hap_metadata(args.hap, hap["abi"], allow_unsigned=args.allow_unsigned)
    if inspected != (payload["version"], hap["version_code"], hap["abi"], hap["size"], hap["sha256"]):
        raise ManifestError("local HAP differs from the signed manifest")
    print(f"Verified signed HarmonyOS manifest and HAP for {payload['version']} ({hap['version_code']})")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openssl", default="openssl")
    subcommands = parser.add_subparsers(dest="command", required=True)

    create_cmd = subcommands.add_parser("create")
    create_cmd.add_argument("--hap", required=True, type=Path)
    create_cmd.add_argument("--abi", default="arm64-v8a", choices=REQUIRED_ABIS)
    create_cmd.add_argument("--private-key", required=True, type=Path)
    create_cmd.add_argument("--url", required=True, action="append")
    create_cmd.add_argument("--notes-file", type=Path)
    create_cmd.add_argument("--force-update", action="store_true")
    create_cmd.add_argument("--published-at")
    create_cmd.add_argument("--expires-at")
    create_cmd.add_argument("--expires-in-hours", type=int)
    create_cmd.add_argument("--allow-unsigned", action="store_true")
    create_cmd.add_argument("--output", required=True, type=Path)

    verify_cmd = subcommands.add_parser("verify")
    verify_cmd.add_argument("--hap", required=True, type=Path)
    verify_cmd.add_argument("--manifest", required=True, type=Path)
    verify_cmd.add_argument("--public-key-hex", required=True)
    verify_cmd.add_argument("--allow-unsigned", action="store_true")
    verify_cmd.add_argument("--abi", choices=REQUIRED_ABIS)

    args = parser.parse_args()
    try:
        (create if args.command == "create" else verify)(args)
    except (ManifestError, OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f"HarmonyOS update: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
