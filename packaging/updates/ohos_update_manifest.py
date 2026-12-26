# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Create or verify the signed Cohavora HarmonyOS NEXT direct-distribution manifest."""

import argparse
import base64
import datetime as dt
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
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

BUNDLE_NAME = "com.cohavora.app"
MAX_VERSION_CODE = 2_100_000_000
HAP_SIG_BLOCK_MAGIC_BLOCK = b"<hap sign block>"
HAP_SIG_BLOCK_MAGIC_V2 = b"HAP Sig Block 42"
HAP_SIG_BLOCK_MAGIC_V3 = b"OHOS Sig Block 3"
HAP_APP_SIGNATURE_BLOCK_ID = 0x20000000
MAX_EOCD_TAIL_BYTES = 22 + 65535
MAX_CENTRAL_DIR_BYTES = 16 * 1024 * 1024
_BASIC_CONSTRAINTS_CA_TRUE_RE = re.compile(
    rb"\x06\x03\x55\x1d\x13(?:\x01\x01[\x00\xff])?\x04[\x01-\x7f]\x30[\x01-\x7f]\x01\x01\xff",
    flags=re.S,
)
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
        required_hap_keys = {
            "bundle_name",
            "version_code",
            "abi",
            "size",
            "sha256",
            "urls",
        }
        if not isinstance(hap, dict) or set(hap) not in (
            required_hap_keys,
            required_hap_keys | {"signer_sha256"},
        ):
            raise ManifestError("invalid HarmonyOS HAP fields")
        if "signer_sha256" in hap:
            pin = hap["signer_sha256"]
            if (
                not isinstance(pin, str)
                or not re.fullmatch("[a-f0-9]{64}", pin)
                or pin == "0" * 64
            ):
                raise ManifestError("invalid HarmonyOS signer_sha256")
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


def _locate_zip_central_dir(stream, file_size: int) -> tuple[int, int, int]:
    if file_size < 22:
        raise ManifestError("HAP archive is too small to be a valid ZIP container")
    tail_len = min(file_size, MAX_EOCD_TAIL_BYTES)
    stream.seek(file_size - tail_len)
    tail = stream.read(tail_len)
    if len(tail) != tail_len:
        raise ManifestError("failed reading HAP ZIP trailer")
    eocd_rel = -1
    for off in range(tail_len - 22, -1, -1):
        if tail[off : off + 4] == b"PK\x05\x06":
            (comment_len,) = struct.unpack_from("<H", tail, off + 20)
            if off + 22 + comment_len == tail_len:
                eocd_rel = off
                break
    if eocd_rel < 0:
        raise ManifestError("HAP archive is missing a valid ZIP End of Central Directory")
    disk_num, cd_disk, entries_disk, total_entries, cd_size, cd_offset = struct.unpack_from(
        "<HHHHII", tail, eocd_rel + 4
    )
    eocd_abs = (file_size - tail_len) + eocd_rel
    if (
        disk_num != 0
        or cd_disk != 0
        or entries_disk != total_entries
        or total_entries == 0xFFFF
        or cd_size in (0, 0xFFFFFFFF)
        or cd_offset == 0xFFFFFFFF
        or cd_size > MAX_CENTRAL_DIR_BYTES
        or cd_offset + cd_size > eocd_abs
    ):
        raise ManifestError("invalid HAP ZIP Central Directory bounds")
    return cd_offset, cd_size, total_entries


def _inspect_hap_signing_block_stream(stream, file_size: int) -> tuple[bool, list[bytes]]:
    cd_offset, cd_size, total_entries = _locate_zip_central_dir(stream, file_size)
    sig_block_start = -1
    app_sig_blobs: list[bytes] = []
    if cd_offset >= 32:
        stream.seek(cd_offset - 32)
        footer32 = stream.read(32)
        if len(footer32) == 32:
            block_count, block_size = struct.unpack_from("<IQ", footer32, 0)
            magic16 = footer32[12:28]
            (version,) = struct.unpack_from("<I", footer32, 28)
            if magic16 in (HAP_SIG_BLOCK_MAGIC_BLOCK, HAP_SIG_BLOCK_MAGIC_V2, HAP_SIG_BLOCK_MAGIC_V3):
                min_size = 32 + block_count * 12
                if (
                    not (1 <= block_count <= 64)
                    or (magic16 == HAP_SIG_BLOCK_MAGIC_BLOCK and version < 3)
                    or block_size < min_size
                    or block_size > cd_offset
                ):
                    return False, []
                candidate_start = cd_offset - block_size
                stream.seek(candidate_start)
                dir_bytes = stream.read(block_count * 12)
                if len(dir_bytes) != block_count * 12:
                    return False, []
                payload_limit = block_size - 32
                sig_entries: list[tuple[int, int]] = []
                for idx in range(block_count):
                    btype, blen, boff = struct.unpack_from("<III", dir_bytes, idx * 12)
                    if boff < block_count * 12 or boff + blen > payload_limit:
                        return False, []
                    if btype == HAP_APP_SIGNATURE_BLOCK_ID and blen > 0:
                        sig_entries.append((boff, blen))
                for boff, blen in sig_entries:
                    stream.seek(candidate_start + boff)
                    blob = stream.read(blen)
                    if len(blob) != blen:
                        return False, []
                    app_sig_blobs.append(blob)
                sig_block_start = candidate_start
    if sig_block_start < 0 and cd_offset >= 32:
        stream.seek(cd_offset - 24)
        footer24 = stream.read(24)
        if len(footer24) == 24 and footer24[8:24] in (HAP_SIG_BLOCK_MAGIC_V2, HAP_SIG_BLOCK_MAGIC_V3):
            (size_of_block,) = struct.unpack_from("<Q", footer24, 0)
            total_bytes = size_of_block + 8
            if size_of_block < 24 or total_bytes > cd_offset:
                return False, []
            candidate_start = cd_offset - total_bytes
            stream.seek(candidate_start)
            head8 = stream.read(8)
            if len(head8) != 8 or struct.unpack("<Q", head8)[0] != size_of_block:
                return False, []
            pairs_end = cd_offset - 24
            cursor = candidate_start + 8
            while cursor + 12 <= pairs_end:
                stream.seek(cursor)
                hdr = stream.read(12)
                if len(hdr) != 12:
                    break
                entry_len, entry_id = struct.unpack("<QI", hdr)
                if entry_len < 4 or cursor + 8 + entry_len > pairs_end:
                    break
                val_len = entry_len - 4
                if entry_id == HAP_APP_SIGNATURE_BLOCK_ID and val_len > 0:
                    blob = stream.read(val_len)
                    if len(blob) == val_len:
                        app_sig_blobs.append(blob)
                cursor += 8 + entry_len
            sig_block_start = candidate_start
    if sig_block_start < 0:
        return False, []

    stream.seek(cd_offset)
    cd_bytes = stream.read(cd_size)
    if len(cd_bytes) != cd_size:
        return False, []
    pos = 0
    parsed = 0
    while pos < cd_size:
        if pos + 46 > cd_size or cd_bytes[pos : pos + 4] != b"PK\x01\x02":
            return False, []
        comp_size = struct.unpack_from("<I", cd_bytes, pos + 20)[0]
        name_len, extra_len, comment_len = struct.unpack_from("<HHH", cd_bytes, pos + 28)
        lfh_offset = struct.unpack_from("<I", cd_bytes, pos + 42)[0]
        if lfh_offset + 30 + name_len + comp_size > sig_block_start:
            return False, []
        pos += 46 + name_len + extra_len + comment_len
        parsed += 1
    return parsed == total_entries, app_sig_blobs


def has_hap_signing_block(hap_path: Path) -> bool:
    file_size = hap_path.stat().st_size
    with hap_path.open("rb") as stream:
        ok, _ = _inspect_hap_signing_block_stream(stream, file_size)
        return ok


def _extract_leaf_signer_sha256_from_pem_bytes(raw_chain: bytes) -> str:
    pem_blocks = re.findall(
        r"-----BEGIN CERTIFICATE-----\s*(.*?)\s*-----END CERTIFICATE-----",
        raw_chain.decode("utf-8", errors="ignore"),
        flags=re.S,
    )
    ders = [base64.b64decode(re.sub(r"\s+", "", b)) for b in pem_blocks if b.strip()] or [raw_chain]
    non_ca = [d for d in ders if d and d[0] == 0x30 and not _BASIC_CONSTRAINTS_CA_TRUE_RE.search(d)]
    if len(non_ca) != 1:
        raise ManifestError("unable to extract unique leaf signer certificate from HAP certificate chain")
    return hashlib.sha256(non_ca[0]).hexdigest().lower()


def extract_hap_signer_sha256_via_openssl(hap_path: Path, openssl_bin: str = "openssl") -> str:
    with hap_path.open("rb") as stream:
        file_size = os.fstat(stream.fileno()).st_size
        ok, blobs = _inspect_hap_signing_block_stream(stream, file_size)
    if not ok or not blobs:
        raise ManifestError(
            "HAP archive lacks a readable PKCS#7 application signature block; pass --hap-sign-tool for full verification"
        )
    for blob in blobs:
        proc = subprocess.run(
            [openssl_bin, "pkcs7", "-inform", "DER", "-print_certs"],
            input=blob,
            capture_output=True,
            timeout=30,
        )
        if proc.returncode == 0 and b"BEGIN CERTIFICATE" in proc.stdout:
            return _extract_leaf_signer_sha256_from_pem_bytes(proc.stdout)
    raise ManifestError("failed to extract signer certificate chain from HAP PKCS#7 block via OpenSSL")


def normalize_signer_sha256(raw: str) -> str:
    cleaned = raw.strip().replace(":", "").lower()
    if not re.fullmatch(r"[0-9a-f]{64}", cleaned) or cleaned == "0" * 64:
        raise ManifestError("signer_sha256 must be 64 non-zero hexadecimal characters")
    return cleaned


def verify_hap_with_sign_tool(
    hap_path: Path,
    hap_sign_tool: Path,
    java_bin: Path | None = None,
) -> str:
    if not hap_sign_tool.is_file():
        raise ManifestError(f"hap-sign-tool.jar not found: {hap_sign_tool}")
    resolved_java = str(java_bin) if java_bin else (os.environ.get("COHAVORA_JAVA_BIN", "").strip() or shutil.which("java") or "")
    if not resolved_java:
        raise ManifestError("Java runtime required for --hap-sign-tool verification was not found")
    with tempfile.TemporaryDirectory(prefix="cohavora-ohos-sig-") as tmp:
        tmp_dir = Path(tmp)
        chain_file = tmp_dir / "chain.cer"
        profile_file = tmp_dir / "profile.p7b"
        proc = subprocess.run(
            [
                resolved_java,
                "-jar",
                str(hap_sign_tool),
                "verify-app",
                "-inFile",
                str(hap_path),
                "-outCertChain",
                str(chain_file),
                "-outProfile",
                str(profile_file),
            ],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=60,
        )
        if proc.returncode != 0 or not chain_file.is_file():
            detail = (proc.stderr or proc.stdout or "").strip()
            raise ManifestError(f"hap-sign-tool verify-app failed: {detail or proc.returncode}")
        raw_chain = chain_file.read_bytes()
        return _extract_leaf_signer_sha256_from_pem_bytes(raw_chain)


def hap_metadata(hap_path: Path, expected_abi: str, allow_unsigned: bool = False) -> tuple[str, int, str, int, str]:
    with hap_path.open("rb") as stream:
        before = os.fstat(stream.fileno())
        hasher = hashlib.sha256()
        size = 0
        while True:
            chunk = stream.read(1024 * 1024)
            if not chunk:
                break
            size += len(chunk)
            if size > MAX_INSTALLER_BYTES:
                raise ManifestError("HAP exceeds 2 GiB")
            hasher.update(chunk)
        if size <= 0:
            raise ManifestError("HAP is empty")
        digest = hasher.hexdigest()

        if not allow_unsigned:
            has_sig, _ = _inspect_hap_signing_block_stream(stream, size)
            if not has_sig:
                raise ManifestError("HAP archive does not contain an OHOS/HAP signing block")

        stream.seek(0)
        try:
            with zipfile.ZipFile(stream, "r") as zf:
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

        after_fd = os.fstat(stream.fileno())
    after_path = hap_path.stat()
    if (
        (before.st_mtime_ns, before.st_size) != (after_fd.st_mtime_ns, after_fd.st_size)
        or (before.st_mtime_ns, before.st_size) != (after_path.st_mtime_ns, after_path.st_size)
    ):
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
    explicit_signer = normalize_signer_sha256(args.signer_sha256) if getattr(args, "signer_sha256", None) else None
    sign_tool_arg = getattr(args, "hap_sign_tool", None)
    verified_signer = None
    if sign_tool_arg is not None:
        if args.allow_unsigned:
            raise ManifestError("--hap-sign-tool cannot be combined with --allow-unsigned")
        verified_signer = verify_hap_with_sign_tool(args.hap, sign_tool_arg, getattr(args, "java", None))
        if explicit_signer and explicit_signer != verified_signer:
            raise ManifestError(
                f"--signer-sha256 ({explicit_signer}) does not match HAP embedded signer ({verified_signer})"
            )
    effective_signer = verified_signer or explicit_signer
    if not args.allow_unsigned and effective_signer is None and not getattr(args, "allow_unpinned_signer", False):
        raise ManifestError(
            "release HarmonyOS manifests require --hap-sign-tool or --signer-sha256 "
            "(pass --allow-unpinned-signer to opt out explicitly)"
        )
    target_artifact = {
        "bundle_name": BUNDLE_NAME,
        "version_code": version_code,
        "abi": abi,
        "size": size,
        "sha256": digest,
        "urls": args.url,
    }
    if effective_signer is not None:
        target_artifact["signer_sha256"] = effective_signer
    raw_payload = {
        "schema": 3,
        "product": "Cohavora",
        "channel": "stable",
        "version": version,
        "notes": release_notes,
        "force_update": args.force_update,
        "published_at": published_at,
        target_key: target_artifact,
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
    expected_signer = normalize_signer_sha256(args.signer_sha256) if getattr(args, "signer_sha256", None) else None
    manifest_signer = hap.get("signer_sha256")
    if expected_signer and manifest_signer and expected_signer != manifest_signer:
        raise ManifestError("manifest signer_sha256 does not match --signer-sha256")
    sign_tool_arg = getattr(args, "hap_sign_tool", None)
    if sign_tool_arg is not None:
        actual_signer = verify_hap_with_sign_tool(args.hap, sign_tool_arg, getattr(args, "java", None))
        for pinned in (manifest_signer, expected_signer):
            if pinned and actual_signer != pinned:
                raise ManifestError(f"HAP signer certificate SHA-256 ({actual_signer}) does not match expected ({pinned})")
    elif manifest_signer or expected_signer:
        if args.allow_unsigned:
            raise ManifestError("cannot verify pinned signer_sha256 with --allow-unsigned")
        actual_signer = extract_hap_signer_sha256_via_openssl(args.hap, getattr(args, "openssl", "openssl"))
        for pinned in (manifest_signer, expected_signer):
            if pinned and actual_signer != pinned:
                raise ManifestError(f"HAP signer certificate SHA-256 ({actual_signer}) does not match expected ({pinned})")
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
    create_cmd.add_argument("--signer-sha256", help="optional 64-hex leaf signer certificate SHA-256 pin")
    create_cmd.add_argument("--hap-sign-tool", type=Path, help="optional path to hap-sign-tool.jar to cryptographically verify HAP and extract signer_sha256")
    create_cmd.add_argument("--java", type=Path, help="optional java executable for --hap-sign-tool")
    create_cmd.add_argument("--allow-unsigned", action="store_true")
    create_cmd.add_argument(
        "--allow-unpinned-signer",
        action="store_true",
        help="explicitly opt out of pinning signer_sha256 in a signed release manifest",
    )
    create_cmd.add_argument("--output", required=True, type=Path)

    verify_cmd = subcommands.add_parser("verify")
    verify_cmd.add_argument("--hap", required=True, type=Path)
    verify_cmd.add_argument("--manifest", required=True, type=Path)
    verify_cmd.add_argument("--public-key-hex", required=True)
    verify_cmd.add_argument("--signer-sha256", help="optional expected 64-hex leaf signer certificate SHA-256")
    verify_cmd.add_argument("--hap-sign-tool", type=Path, help="optional path to hap-sign-tool.jar for cryptographic HAP signature verification")
    verify_cmd.add_argument("--java", type=Path, help="optional java executable for --hap-sign-tool")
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
