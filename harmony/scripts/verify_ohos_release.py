#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Cryptographically verify HarmonyOS Release HAP signature, signer identity, profile, and Ed25519 update key."""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from ohos_json5 import strip_comments_preserving_strings as strip_ets_comments_preserving_strings
from ohos_json5 import strip_json5_comments


DEFAULT_DEVECO_ROOT = Path(r"C:\Program Files\Huawei\DevEco Studio")
RELEASE_BUNDLE_NAME = "com.cohavora.app"
UPDATE_PUBKEY_METADATA_NAME = "cohavora.update.ed25519PublicKeyHex"
HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
ALL_ZERO_HEX64_RE = re.compile(r"^0{64}$")

DEBUG_CERT_MARKERS = (
    "cohavora debug app",
    "cohavora dev",
    "openharmonyprofiledebug",
    "openharmony application debug",
    "openharmony application ca",
    "openharmony application root ca",
    "android debug",
)

HAP_SIG_BLOCK_MAGIC_V2 = b"HAP Sig Block 42"
HAP_SIG_BLOCK_MAGIC_V3 = b"OHOS Sig Block 3"


def validate_update_pubkey_hex(raw_hex: str) -> Tuple[bool, str]:
    cleaned = raw_hex.strip().lower()
    if not cleaned:
        return False, "Update Ed25519 public key hex is empty."
    if not HEX64_RE.fullmatch(cleaned):
        return False, f"Update Ed25519 public key hex must be 64 hex chars, got length={len(cleaned)}."
    if ALL_ZERO_HEX64_RE.fullmatch(cleaned):
        return False, "Update Ed25519 public key hex must not be all zeros."
    return True, cleaned


def normalize_sha256_hex(raw_hex: str) -> Tuple[bool, str]:
    cleaned = raw_hex.strip().replace(":", "").lower()
    if not cleaned:
        return False, "Certificate SHA-256 fingerprint hex is empty."
    if not HEX64_RE.fullmatch(cleaned):
        return False, f"Certificate SHA-256 fingerprint must be 64 hex chars, got length={len(cleaned)}."
    if ALL_ZERO_HEX64_RE.fullmatch(cleaned):
        return False, "Certificate SHA-256 fingerprint must not be all zeros."
    return True, cleaned


def extract_pem_certs(text: str) -> List[bytes]:
    blocks = re.findall(
        r"-----BEGIN CERTIFICATE-----\s*(.*?)\s*-----END CERTIFICATE-----",
        text,
        flags=re.S,
    )
    out: List[bytes] = []
    for blk in blocks:
        b64 = re.sub(r"\s+", "", blk)
        if b64:
            out.append(base64.b64decode(b64))
    return out


def parse_cert_ders(cert_path: Path) -> Tuple[Optional[List[bytes]], str]:
    if not cert_path.is_file():
        return None, f"Certificate file not found: {cert_path}"
    raw_bytes = cert_path.read_bytes()
    if not raw_bytes:
        return None, f"Certificate file is empty: {cert_path}"
    text_repr = raw_bytes.decode("utf-8", errors="ignore")
    pem_certs = extract_pem_certs(text_repr)
    der_list: List[bytes] = pem_certs if pem_certs else [raw_bytes]
    for idx, der in enumerate(der_list):
        if not der or der[0] != 0x30:
            return None, f"Certificate #{idx} is neither valid PEM nor ASN.1 DER: {cert_path}"
    return der_list, ""


_BASIC_CONSTRAINTS_CA_TRUE_RE = re.compile(
    rb"\x06\x03\x55\x1d\x13(?:\x01\x01[\x00\xff])?\x04[\x01-\x7f]\x30[\x01-\x7f]\x01\x01\xff",
    flags=re.S,
)


def is_ca_certificate_der(der_bytes: bytes) -> bool:
    """Return True if X.509 DER contains BasicConstraints (2.5.29.19) with cA=TRUE."""
    return bool(_BASIC_CONSTRAINTS_CA_TRUE_RE.search(der_bytes))


def select_leaf_cert_der(der_list: List[bytes], source_label: str) -> Tuple[Optional[bytes], str]:
    """Deterministically extract the unique non-CA end-entity leaf certificate from a cert or chain."""
    if not der_list:
        return None, f"No certificates found in {source_label}."
    if len(der_list) == 1:
        if is_ca_certificate_der(der_list[0]):
            return None, f"Single certificate in {source_label} is a CA certificate, not an app leaf signer."
        return der_list[0], ""
    non_ca = [d for d in der_list if not is_ca_certificate_der(d)]
    if len(non_ca) == 1:
        return non_ca[0], ""
    if not non_ca:
        return None, f"Certificate chain in {source_label} contains no end-entity leaf certificate."
    return None, f"Certificate chain in {source_label} contains multiple ({len(non_ca)}) non-CA certificates."


def extract_ascii_strings_from_der(der_bytes: bytes) -> str:
    """Extract printable ASCII runs from DER X.509 certificate for subject/issuer screening."""
    runs = re.findall(rb"[ -~]{4,}", der_bytes)
    return " | ".join(r.decode("ascii", errors="ignore") for r in runs)


def check_cert_text_is_non_debug(cert_desc: str) -> Tuple[bool, str]:
    lowered = cert_desc.lower()
    for marker in DEBUG_CERT_MARKERS:
        if marker in lowered:
            return False, f"Debug/local-CA certificate marker detected: {marker!r}"
    if not cert_desc.strip():
        return False, "Certificate description is empty."
    return True, "Non-debug certificate verified."


def inspect_cert_file(cert_path: Path, keytool_path: Optional[Path] = None) -> Tuple[bool, str]:
    der_list, err = parse_cert_ders(cert_path)
    if der_list is None:
        return False, err

    if keytool_path and keytool_path.is_file():
        proc = subprocess.run(
            [str(keytool_path), "-printcert", "-file", str(cert_path)],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if proc.returncode == 0 and proc.stdout.strip():
            ok, msg = check_cert_text_is_non_debug(proc.stdout)
            if not ok:
                return False, msg

    combined_ascii = " || ".join(extract_ascii_strings_from_der(d) for d in der_list)
    return check_cert_text_is_non_debug(combined_ascii)


def resolve_signing_tools(
    java_path: Optional[Path] = None,
    hap_sign_tool_path: Optional[Path] = None,
    deveco_home: Optional[Path] = None,
    keytool_path: Optional[Path] = None,
) -> Tuple[Optional[Path], Optional[Path], Optional[Path], List[str]]:
    errors: List[str] = []
    deveco = deveco_home or Path(os.environ.get("DEVECO_HOME", str(DEFAULT_DEVECO_ROOT)))
    ohos_sdk_env = os.environ.get("OHOS_SDK_HOME", "").strip()

    java_candidates: List[Path] = []
    if java_path:
        java_candidates.append(java_path)
    else:
        env_java = os.environ.get("COHAVORA_JAVA_BIN", "").strip()
        if env_java:
            java_candidates.append(Path(env_java))
        java_candidates.extend([
            deveco / "jbr" / "bin" / "java.exe",
            deveco / "jbr" / "bin" / "java",
        ])
        which_java = shutil.which("java")
        if which_java:
            java_candidates.append(Path(which_java))

    resolved_java: Optional[Path] = None
    for cand in java_candidates:
        if cand.is_file():
            resolved_java = cand
            break
    if java_path and not java_path.is_file():
        errors.append(f"Explicit java binary not found: {java_path}")
    elif resolved_java is None:
        errors.append("Java runtime required for HAP cryptographic verification was not found.")

    sign_tool_candidates: List[Path] = []
    if hap_sign_tool_path:
        sign_tool_candidates.append(hap_sign_tool_path)
    else:
        env_tool = os.environ.get("COHAVORA_OHOS_HAP_SIGN_TOOL", "").strip()
        if env_tool:
            sign_tool_candidates.append(Path(env_tool))
        sign_tool_candidates.append(
            deveco / "sdk" / "default" / "openharmony" / "toolchains" / "lib" / "hap-sign-tool.jar"
        )
        if ohos_sdk_env:
            sdk_root = Path(ohos_sdk_env)
            sign_tool_candidates.extend([
                sdk_root / "toolchains" / "lib" / "hap-sign-tool.jar",
                sdk_root / "default" / "openharmony" / "toolchains" / "lib" / "hap-sign-tool.jar",
            ])

    resolved_sign_tool: Optional[Path] = None
    for cand in sign_tool_candidates:
        if cand.is_file():
            resolved_sign_tool = cand
            break
    if hap_sign_tool_path and not hap_sign_tool_path.is_file():
        errors.append(f"Explicit hap-sign-tool.jar not found: {hap_sign_tool_path}")
    elif resolved_sign_tool is None:
        errors.append(
            "OpenHarmony hap-sign-tool.jar required for cryptographic HAP verification was not found "
            "(set --hap-sign-tool, COHAVORA_OHOS_HAP_SIGN_TOOL, or DEVECO_HOME)."
        )

    resolved_keytool: Optional[Path] = None
    if keytool_path:
        if keytool_path.is_file():
            resolved_keytool = keytool_path
        else:
            errors.append(f"Explicit keytool binary not found: {keytool_path}")
    elif resolved_java is not None:
        for kt in (resolved_java.parent / "keytool.exe", resolved_java.parent / "keytool"):
            if kt.is_file():
                resolved_keytool = kt
                break
        if resolved_keytool is None:
            which_kt = shutil.which("keytool")
            if which_kt:
                resolved_keytool = Path(which_kt)

    return resolved_java, resolved_sign_tool, resolved_keytool, errors


def extract_profile_payload_json(verify_profile_out: Path) -> Tuple[Optional[Dict[str, object]], str]:
    if not verify_profile_out.is_file():
        return None, "verify-profile did not produce an output JSON file."
    try:
        raw = json.loads(verify_profile_out.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        return None, f"Failed to parse verify-profile output JSON: {exc}"
    if not isinstance(raw, dict):
        return None, "verify-profile output root is not a JSON object."
    content = raw.get("content")
    if isinstance(content, dict):
        return content, ""
    if isinstance(content, str):
        try:
            parsed = json.loads(content)
            if isinstance(parsed, dict):
                return parsed, ""
        except json.JSONDecodeError as exc:
            return None, f"Failed to parse verify-profile nested content JSON: {exc}"
    if "bundle-info" in raw or "type" in raw:
        return raw, ""
    return None, "verify-profile output lacks provision profile content."


def check_hap_size_and_hygiene(hap_path: Path, deveco_home: Optional[Path] = None) -> List[str]:
    """Fail-closed checks ensuring Release HAP drops simulator ABIs, sourceMaps, debug info, and leaked exports."""
    errors: List[str] = []
    if not hap_path.is_file():
        return [f"Release HAP not found: {hap_path}"]
    deveco = deveco_home or Path(os.environ.get("DEVECO_HOME", str(DEFAULT_DEVECO_ROOT)))
    readelf_candidates = [
        deveco / "sdk" / "default" / "openharmony" / "native" / "llvm" / "bin" / ("llvm-readelf.exe" if os.name == "nt" else "llvm-readelf"),
    ]
    env_ndk = os.environ.get("OHOS_SDK_NATIVE", "").strip()
    if env_ndk:
        readelf_candidates.insert(0, Path(env_ndk) / "llvm" / "bin" / ("llvm-readelf.exe" if os.name == "nt" else "llvm-readelf"))
    readelf = next((p for p in readelf_candidates if p.is_file()), None)

    with zipfile.ZipFile(hap_path, "r") as zf:
        names = zf.namelist()
        x86_entries = [n for n in names if n.startswith("libs/x86_64/")]
        if x86_entries:
            errors.append(f"Release HAP must not contain x86_64 simulator libs: {x86_entries}")
        if "ets/sourceMaps.map" in names:
            errors.append("Release HAP must not embed ets/sourceMaps.map.")
        napi_entry = "libs/arm64-v8a/libcohavora_ohos_napi.so"
        if napi_entry in names and readelf is not None:
            with tempfile.TemporaryDirectory(prefix="cohavora_hap_elf_") as tmp:
                so_path = Path(tmp) / "libcohavora_ohos_napi.so"
                so_path.write_bytes(zf.read(napi_entry))
                sec_out = subprocess.run(
                    [str(readelf), "-S", "-d", "--dyn-syms", "-W", str(so_path)],
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                )
                if sec_out.returncode == 0:
                    text = sec_out.stdout
                    if re.search(r"\s\.debug_info\s", text):
                        errors.append(f"{napi_entry} must be stripped (found .debug_info section).")
                    needs_libcxx = bool(re.search(r"\(NEEDED\).*\[libc\+\+_shared\.so\]", text))
                    if not needs_libcxx and "libs/arm64-v8a/libc++_shared.so" in names:
                        errors.append("Release HAP bundles unused libs/arm64-v8a/libc++_shared.so.")
                    leaked_ossl = [
                        line for line in text.splitlines()
                        if re.match(r"\s*\d+:\s+[0-9a-f]+\s+\d+\s+\S+\s+(?:GLOBAL|WEAK)\s+\S+\s+(?!UND\b)\S+\s+(?:OSSL_|ossl_|EVP_|SSL_|X509_)", line)
                    ]
                    if leaked_ossl:
                        errors.append(f"{napi_entry} leaks {len(leaked_ossl)} OpenSSL dynamic symbol(s).")
    return errors


def verify_hap_archive(
    hap_path: Path,
    expected_pubkey_hex: Optional[str] = None,
    cert_path: Optional[Path] = None,
    expected_cert_sha256: Optional[str] = None,
    require_trusted_signer: bool = True,
    keytool_path: Optional[Path] = None,
    java_path: Optional[Path] = None,
    hap_sign_tool_path: Optional[Path] = None,
    deveco_home: Optional[Path] = None,
) -> List[str]:
    errors: List[str] = []
    if not hap_path.is_file():
        return [f"Release HAP not found: {hap_path}"]
    if hap_path.name.endswith("-unsigned.hap"):
        errors.append(f"Release HAP must be signed (got unsigned filename: {hap_path.name}).")
    errors.extend(check_hap_size_and_hygiene(hap_path, deveco_home=deveco_home))

    try:
        with zipfile.ZipFile(hap_path, "r") as zf:
            if "module.json" not in zf.namelist():
                errors.append(f"HAP archive missing module.json: {hap_path}")
                return errors
            mod_raw = zf.read("module.json").decode("utf-8")
    except (zipfile.BadZipFile, UnicodeDecodeError) as exc:
        return [f"Failed to read HAP module.json from {hap_path}: {exc}"]

    try:
        mod_data = json.loads(mod_raw)
    except json.JSONDecodeError as exc:
        return [f"Invalid module.json inside HAP {hap_path}: {exc}"]

    bundle_name_in_hap = ""
    app_obj = mod_data.get("app", {})
    if isinstance(app_obj, dict):
        bundle_name_in_hap = str(app_obj.get("bundleName", "")).strip()
        if app_obj.get("debug") is True:
            errors.append("Release HAP module.json has app.debug=true.")
        prov_type = str(app_obj.get("appProvisionType", "")).strip().lower()
        if prov_type == "debug":
            errors.append("Release HAP module.json has app.appProvisionType='debug'.")

    module_obj = mod_data.get("module", {})
    metadata = module_obj.get("metadata", []) if isinstance(module_obj, dict) else []
    injected_key: Optional[str] = None
    if isinstance(metadata, list):
        for entry in metadata:
            if isinstance(entry, dict) and entry.get("name") == UPDATE_PUBKEY_METADATA_NAME:
                injected_key = str(entry.get("value", ""))
                break

    if injected_key is None:
        errors.append(f"HAP module.json missing metadata '{UPDATE_PUBKEY_METADATA_NAME}'.")
    else:
        ok_key, key_msg = validate_update_pubkey_hex(injected_key)
        if not ok_key:
            errors.append(f"HAP metadata '{UPDATE_PUBKEY_METADATA_NAME}' invalid: {key_msg}")
        elif expected_pubkey_hex:
            ok_exp, exp_norm = validate_update_pubkey_hex(expected_pubkey_hex)
            if not ok_exp:
                errors.append(f"Expected pubkey hex invalid: {exp_norm}")
            elif key_msg != exp_norm:
                errors.append(
                    f"HAP metadata '{UPDATE_PUBKEY_METADATA_NAME}' mismatch: "
                    f"got {key_msg[:12]}..., expected {exp_norm[:12]}..."
                )

    if require_trusted_signer and cert_path is None and not (expected_cert_sha256 and expected_cert_sha256.strip()):
        errors.append(
            "Release verification requires a trusted signer identity "
            "(--cert / COHAVORA_OHOS_CERTPATH or --expected-cert-sha256 / COHAVORA_OHOS_EXPECTED_CERT_SHA256)."
        )

    expected_leaf_sha256: Optional[str] = None
    if expected_cert_sha256 and expected_cert_sha256.strip():
        ok_fp, fp_msg = normalize_sha256_hex(expected_cert_sha256)
        if not ok_fp:
            errors.append(fp_msg)
        else:
            expected_leaf_sha256 = fp_msg

    if cert_path is not None:
        ok_cert, cert_msg = inspect_cert_file(cert_path, keytool_path=keytool_path)
        if not ok_cert:
            errors.append(f"Expected signer certificate check failed: {cert_msg}")
        else:
            exp_ders, der_err = parse_cert_ders(cert_path)
            if exp_ders is None:
                errors.append(der_err)
            else:
                exp_leaf, leaf_err = select_leaf_cert_der(exp_ders, str(cert_path))
                if exp_leaf is None:
                    errors.append(leaf_err)
                else:
                    cert_file_sha = hashlib.sha256(exp_leaf).hexdigest().lower()
                    if expected_leaf_sha256 and expected_leaf_sha256 != cert_file_sha:
                        errors.append(
                            f"Conflicting expected signer certificate and --expected-cert-sha256: "
                            f"cert={cert_file_sha[:16]}..., arg={expected_leaf_sha256[:16]}..."
                        )
                    expected_leaf_sha256 = cert_file_sha

    resolved_java, resolved_sign_tool, resolved_keytool, tool_errors = resolve_signing_tools(
        java_path=java_path,
        hap_sign_tool_path=hap_sign_tool_path,
        deveco_home=deveco_home,
        keytool_path=keytool_path,
    )
    if tool_errors:
        errors.extend(tool_errors)
        return errors

    assert resolved_java is not None and resolved_sign_tool is not None
    with tempfile.TemporaryDirectory(prefix="cohavora_ohos_verify_") as tmp:
        tmp_dir = Path(tmp)
        verified_chain_path = tmp_dir / "verified_chain.cer"
        verified_profile_p7b = tmp_dir / "verified_profile.p7b"
        verified_profile_json = tmp_dir / "verified_profile.json"

        verify_cmd = [
            str(resolved_java),
            "-jar",
            str(resolved_sign_tool),
            "verify-app",
            "-inFile",
            str(hap_path),
            "-outCertChain",
            str(verified_chain_path),
            "-outProfile",
            str(verified_profile_p7b),
        ]
        proc = subprocess.run(
            verify_cmd,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if proc.returncode != 0 or not verified_chain_path.is_file() or not verified_profile_p7b.is_file():
            detail = (proc.stderr or proc.stdout or "").strip().splitlines()
            tail = detail[-1] if detail else f"exit={proc.returncode}"
            errors.append(f"Cryptographic HAP signature verification failed (hap-sign-tool verify-app): {tail}")
            return errors

        ok_chain, chain_msg = inspect_cert_file(verified_chain_path, keytool_path=resolved_keytool)
        if not ok_chain:
            errors.append(f"Embedded HAP signing certificate chain rejected: {chain_msg}")

        actual_ders, actual_err = parse_cert_ders(verified_chain_path)
        if actual_ders is None:
            errors.append(f"Failed to parse verified signing certificate chain: {actual_err}")
            return errors

        actual_leaf, actual_leaf_err = select_leaf_cert_der(actual_ders, "HAP embedded certificate chain")
        if actual_leaf is None:
            errors.append(actual_leaf_err)
            return errors

        actual_leaf_sha256 = hashlib.sha256(actual_leaf).hexdigest().lower()
        if expected_leaf_sha256 and actual_leaf_sha256 != expected_leaf_sha256:
            errors.append(
                f"HAP signer certificate SHA-256 mismatch: "
                f"actual={actual_leaf_sha256}, expected={expected_leaf_sha256}"
            )

        prof_proc = subprocess.run(
            [
                str(resolved_java),
                "-jar",
                str(resolved_sign_tool),
                "verify-profile",
                "-inFile",
                str(verified_profile_p7b),
                "-outFile",
                str(verified_profile_json),
            ],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if prof_proc.returncode != 0:
            detail = (prof_proc.stderr or prof_proc.stdout or "").strip().splitlines()
            tail = detail[-1] if detail else f"exit={prof_proc.returncode}"
            errors.append(f"Embedded HAP provision profile cryptographic verification failed: {tail}")
            return errors

        prof_payload, prof_err = extract_profile_payload_json(verified_profile_json)
        if prof_payload is None:
            errors.append(prof_err)
        else:
            prof_type = str(prof_payload.get("type", "")).strip().lower()
            if prof_type != "release":
                errors.append(f"Embedded provision profile type must be 'release', got {prof_type!r}.")
            bundle_info = prof_payload.get("bundle-info", {})
            if isinstance(bundle_info, dict):
                prof_bundle = str(bundle_info.get("bundle-name", "")).strip()
                if bundle_name_in_hap and prof_bundle and prof_bundle != bundle_name_in_hap:
                    errors.append(
                        f"Provision profile bundle-name ({prof_bundle!r}) does not match HAP bundleName ({bundle_name_in_hap!r})."
                    )
                dist_cert_pem = str(bundle_info.get("distribution-certificate", "")).strip()
                if not dist_cert_pem:
                    errors.append("Release provision profile missing bundle-info.distribution-certificate.")
                else:
                    dist_ders = extract_pem_certs(dist_cert_pem)
                    if not dist_ders:
                        errors.append("Release provision profile distribution-certificate is not valid PEM.")
                    else:
                        dist_sha256 = hashlib.sha256(dist_ders[0]).hexdigest().lower()
                        if dist_sha256 != actual_leaf_sha256:
                            errors.append(
                                "Provision profile distribution-certificate does not match HAP signing leaf certificate."
                            )

    return errors


def verify_app_archive(
    app_path: Path,
    cert_path: Optional[Path] = None,
    expected_cert_sha256: Optional[str] = None,
    require_trusted_signer: bool = True,
    keytool_path: Optional[Path] = None,
    java_path: Optional[Path] = None,
    hap_sign_tool_path: Optional[Path] = None,
    deveco_home: Optional[Path] = None,
) -> List[str]:
    """Cryptographically verify a signed HarmonyOS .app archive, non-CA leaf cert, and release profile."""
    errors: List[str] = []
    if not app_path.is_file():
        return [f"Signed .app not found: {app_path}"]
    if "unsigned" in app_path.name.lower():
        errors.append(f".app has unsigned filename: {app_path.name}")
    try:
        with zipfile.ZipFile(app_path, "r") as zf:
            haps = [n for n in zf.namelist() if n.endswith(".hap")]
            if not haps:
                errors.append(f"Signed .app archive contains no .hap payload: {app_path}")
    except zipfile.BadZipFile as exc:
        return [f"Signed .app is not a valid ZIP archive: {exc}"]

    expected_leaf_sha256: Optional[str] = None
    if expected_cert_sha256:
        ok_sha, norm_sha = normalize_sha256_hex(expected_cert_sha256)
        if not ok_sha:
            errors.append(f"Invalid --expected-cert-sha256: {norm_sha}")
        else:
            expected_leaf_sha256 = norm_sha

    resolved_java, resolved_sign_tool, resolved_keytool, tool_errors = resolve_signing_tools(
        keytool_path=keytool_path,
        java_path=java_path,
        hap_sign_tool_path=hap_sign_tool_path,
        deveco_home=deveco_home,
    )
    if cert_path is not None:
        ok_cert, cert_msg = inspect_cert_file(cert_path, keytool_path=resolved_keytool)
        if not ok_cert:
            errors.append(f"Release certificate rejected: {cert_msg}")
        else:
            ders, parse_err = parse_cert_ders(cert_path)
            if ders is None:
                errors.append(f"Failed to parse release certificate: {parse_err}")
            else:
                leaf_der, leaf_err = select_leaf_cert_der(ders, str(cert_path))
                if leaf_der is None:
                    errors.append(leaf_err)
                else:
                    cert_leaf_sha = hashlib.sha256(leaf_der).hexdigest().lower()
                    if expected_leaf_sha256 and cert_leaf_sha != expected_leaf_sha256:
                        errors.append(
                            f"Provided --cert leaf SHA-256 ({cert_leaf_sha}) does not match "
                            f"--expected-cert-sha256 ({expected_leaf_sha256})."
                        )
                    else:
                        expected_leaf_sha256 = cert_leaf_sha

    if require_trusted_signer and not expected_leaf_sha256:
        errors.append("Trusted release signer identity is required (--cert or --expected-cert-sha256).")
    if tool_errors:
        errors.extend(tool_errors)
        return errors
    assert resolved_java is not None and resolved_sign_tool is not None

    with tempfile.TemporaryDirectory(prefix="cohavora_app_verify_") as tmp:
        tmp_dir = Path(tmp)
        verified_chain = tmp_dir / "verified-chain.cer"
        verified_profile = tmp_dir / "verified-profile.p7b"
        verified_profile_json = tmp_dir / "verified-profile.json"
        proc = subprocess.run(
            [
                str(resolved_java), "-jar", str(resolved_sign_tool),
                "verify-app", "-inFile", str(app_path),
                "-outCertChain", str(verified_chain),
                "-outProfile", str(verified_profile),
            ],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        if proc.returncode != 0 or not verified_chain.is_file() or not verified_profile.is_file():
            detail = (proc.stderr or proc.stdout or "").strip().splitlines()
            tail = detail[-1] if detail else f"exit={proc.returncode}"
            errors.append(f"Cryptographic .app signature verification failed (hap-sign-tool verify-app): {tail}")
            return errors

        ok_chain, chain_msg = inspect_cert_file(verified_chain, keytool_path=resolved_keytool)
        if not ok_chain:
            errors.append(f"Embedded .app signing certificate chain rejected: {chain_msg}")
        actual_ders, actual_err = parse_cert_ders(verified_chain)
        if actual_ders is None:
            errors.append(f"Failed to parse verified .app certificate chain: {actual_err}")
            return errors
        actual_leaf, actual_leaf_err = select_leaf_cert_der(actual_ders, ".app embedded certificate chain")
        if actual_leaf is None:
            errors.append(actual_leaf_err)
            return errors
        actual_leaf_sha256 = hashlib.sha256(actual_leaf).hexdigest().lower()
        if expected_leaf_sha256 and actual_leaf_sha256 != expected_leaf_sha256:
            errors.append(
                f".app signer leaf certificate SHA-256 mismatch: "
                f"actual={actual_leaf_sha256}, expected={expected_leaf_sha256}"
            )

        prof_proc = subprocess.run(
            [
                str(resolved_java), "-jar", str(resolved_sign_tool),
                "verify-profile", "-inFile", str(verified_profile),
                "-outFile", str(verified_profile_json),
            ],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        if prof_proc.returncode != 0:
            detail = (prof_proc.stderr or prof_proc.stdout or "").strip().splitlines()
            tail = detail[-1] if detail else f"exit={prof_proc.returncode}"
            errors.append(f"Embedded .app provision profile cryptographic verification failed: {tail}")
            return errors
        prof_payload, prof_err = extract_profile_payload_json(verified_profile_json)
        if prof_payload is None:
            errors.append(prof_err)
        else:
            prof_type = str(prof_payload.get("type", "")).strip().lower()
            if prof_type != "release":
                errors.append(f"Embedded .app provision profile type must be 'release', got {prof_type!r}.")
            bundle_info = prof_payload.get("bundle-info", {})
            if isinstance(bundle_info, dict):
                prof_bundle = str(bundle_info.get("bundle-name", "")).strip()
                if prof_bundle and prof_bundle != RELEASE_BUNDLE_NAME:
                    errors.append(
                        f".app provision profile bundle-name ({prof_bundle!r}) must be '{RELEASE_BUNDLE_NAME}'."
                    )
                dist_cert_pem = str(bundle_info.get("distribution-certificate", "")).strip()
                if not dist_cert_pem:
                    errors.append("Release .app provision profile missing bundle-info.distribution-certificate.")
                else:
                    dist_ders = extract_pem_certs(dist_cert_pem)
                    if not dist_ders or hashlib.sha256(dist_ders[0]).hexdigest().lower() != actual_leaf_sha256:
                        errors.append(
                            ".app provision profile distribution-certificate does not match leaf signing certificate."
                        )
    return errors


def check_cleartext_http_defaults(ohos_root: Path) -> List[str]:
    """Fail-closed check banning default allowHttpCleartext=true or default http:// server endpoints."""
    errors: List[str] = []
    settings_models = ohos_root / "core_model" / "src" / "main" / "ets" / "SettingsModels.ets"
    if not settings_models.is_file():
        errors.append(f"Missing {settings_models}")
    else:
        cleaned = strip_ets_comments_preserving_strings(settings_models.read_text(encoding="utf-8"))
        if not re.search(r"\ballowHttpCleartext\s*:\s*false\b", cleaned):
            errors.append(
                f"{settings_models} must default allowHttpCleartext to false in createDefaultUserSettings()."
            )
        if re.search(r"\ballowHttpCleartext\s*:\s*true\b", cleaned):
            errors.append(f"{settings_models} must not set allowHttpCleartext: true by default.")
        if re.search(r"\bserverUrl\s*:\s*['\"`]http://", cleaned, flags=re.IGNORECASE):
            errors.append(f"{settings_models} must not define an insecure http:// default serverUrl.")

    cred_store = ohos_root / "core_storage" / "src" / "main" / "ets" / "CredentialStore.ets"
    if cred_store.is_file():
        cleaned_cred = strip_ets_comments_preserving_strings(cred_store.read_text(encoding="utf-8"))
        if re.search(r"allowHttpCleartext['\"\]]+\s*\?\?\s*true\b", cleaned_cred):
            errors.append(f"{cred_store} must not default deserialized allowHttpCleartext to true.")

    for child in sorted(ohos_root.iterdir()):
        if not child.is_dir():
            continue
        if child.name != "entry" and not child.name.startswith("core_") and not child.name.startswith("feature_"):
            continue
        ets_root = child / "src" / "main" / "ets"
        if not ets_root.is_dir():
            continue
        for ets_file in sorted(ets_root.rglob("*.ets")):
            cleaned_ets = strip_ets_comments_preserving_strings(ets_file.read_text(encoding="utf-8"))
            rel = ets_file.relative_to(ohos_root).as_posix()
            for line_no, line in enumerate(cleaned_ets.splitlines(), start=1):
                if re.search(r"\ballowHttpCleartext\s*:\s*true\b", line):
                    errors.append(f"{rel}:{line_no}: forbidden literal 'allowHttpCleartext: true'.")
                if re.search(r"\ballowHttpDraft\s*(?::\s*boolean\s*)?=\s*true\b", line):
                    errors.append(f"{rel}:{line_no}: LoginScreen allowHttpDraft must default to false.")
                if re.search(r"['\"`]http://(?!127\.0\.0\.1\b)\d{1,3}(?:\.\d{1,3}){3}\b", line, flags=re.IGNORECASE):
                    errors.append(f"{rel}:{line_no}: forbidden hardcoded cleartext IPv4 server endpoint.")
    return errors


def check_repo_release_hygiene(ohos_root: Path, require_release_bundle: bool = True) -> List[str]:
    errors: List[str] = []
    if require_release_bundle:
        app_json5 = ohos_root / "AppScope" / "app.json5"
        if not app_json5.is_file():
            errors.append(f"Missing {app_json5}")
        else:
            try:
                app_data = json.loads(strip_json5_comments(app_json5.read_text(encoding="utf-8")))
                bundle_name = str(app_data.get("app", {}).get("bundleName", "")).strip()
                if bundle_name != RELEASE_BUNDLE_NAME:
                    errors.append(
                        f"{app_json5} app.bundleName must be '{RELEASE_BUNDLE_NAME}' for release builds, got {bundle_name!r}."
                    )
            except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
                errors.append(f"Failed to parse {app_json5}: {exc}")

    profile_path = ohos_root / "build-profile.json5"
    if not profile_path.is_file():
        errors.append(f"Missing {profile_path}")
    else:
        data = json.loads(strip_json5_comments(profile_path.read_text(encoding="utf-8")))
        app_cfg = data.get("app", {})
        signing_names = {
            str(item.get("name", ""))
            for item in app_cfg.get("signingConfigs", [])
            if isinstance(item, dict)
        }
        for prod in app_cfg.get("products", []):
            if isinstance(prod, dict) and "signingConfig" in prod:
                sc_name = str(prod["signingConfig"])
                if sc_name not in signing_names:
                    errors.append(
                        f"build-profile.json5 product '{prod.get('name', '')}' has dangling signingConfig='{sc_name}'."
                    )

    tracked_mod_json5 = ohos_root / "entry" / "src" / "main" / "module.json5"
    if not tracked_mod_json5.is_file():
        errors.append(f"Missing {tracked_mod_json5}")
    else:
        mod_data = json.loads(strip_json5_comments(tracked_mod_json5.read_text(encoding="utf-8")))
        metadata = mod_data.get("module", {}).get("metadata", [])
        for entry in metadata:
            if isinstance(entry, dict) and entry.get("name") == UPDATE_PUBKEY_METADATA_NAME:
                val = str(entry.get("value", "")).strip()
                if val:
                    errors.append(
                        f"Tracked {tracked_mod_json5} must keep '{UPDATE_PUBKEY_METADATA_NAME}' empty on disk "
                        "(inject via hvigorfile.ts during release build only)."
                    )
    errors.extend(check_cleartext_http_defaults(ohos_root))
    return errors


class VerifyOhosReleaseSelfTest(unittest.TestCase):
    tool_paths: Dict[str, Optional[Path]] = {}

    def _build_unsigned_hap(self, path: Path, module_json: Dict[str, object]) -> None:
        with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
            zf.writestr("module.json", json.dumps(module_json))

    def _run_sign_tool(self, java: Path, sign_tool: Path, args: List[str]) -> None:
        proc = subprocess.run(
            [str(java), "-jar", str(sign_tool)] + args,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if proc.returncode != 0:
            raise AssertionError(
                f"hap-sign-tool {' '.join(args[:2])} failed (rc={proc.returncode}):\n"
                f"stdout={proc.stdout}\nstderr={proc.stderr}"
            )

    def _provision_release_pki_and_sign(
        self,
        work_dir: Path,
        java: Path,
        sign_tool: Path,
        unsigned_hap: Path,
        signed_hap: Path,
        app_subject: str = "C=CN,O=Cohavora,OU=Cohavora Release,CN=Cohavora Release App",
        profile_type: str = "release",
    ) -> Tuple[Path, Path]:
        ks = work_dir / "release_test.p12"
        pw = "ReleaseTest#2026"
        root_subject = "C=CN,O=Cohavora,OU=Cohavora PKI,CN=Cohavora Release Root CA"
        app_ca_subject = "C=CN,O=Cohavora,OU=Cohavora PKI,CN=Cohavora App Signing CA"
        prof_ca_subject = "C=CN,O=Cohavora,OU=Cohavora PKI,CN=Cohavora Profile Signing CA"
        prof_subject = "C=CN,O=Cohavora,OU=Cohavora PKI,CN=Cohavora Provision Profile Signer"
        other_subject = "C=CN,O=Cohavora,OU=Cohavora Release,CN=Cohavora Other Signer"

        root_cer = work_dir / "root_ca.cer"
        app_ca_cer = work_dir / "app_sub_ca.cer"
        prof_ca_cer = work_dir / "prof_sub_ca.cer"
        app_chain_cer = work_dir / "app_release_chain.cer"
        other_chain_cer = work_dir / "other_release_chain.cer"
        prof_chain_cer = work_dir / "prof_release_chain.cer"

        self._run_sign_tool(java, sign_tool, [
            "generate-ca", "-keyAlias", "root-ca", "-keyPwd", pw,
            "-keyAlg", "ECC", "-keySize", "NIST-P-256",
            "-subject", root_subject, "-validity", "365",
            "-signAlg", "SHA384withECDSA",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outFile", str(root_cer),
        ])
        self._run_sign_tool(java, sign_tool, [
            "generate-ca", "-keyAlias", "app-ca", "-keyPwd", pw,
            "-keyAlg", "ECC", "-keySize", "NIST-P-256",
            "-issuer", root_subject, "-issuerKeyAlias", "root-ca", "-issuerKeyPwd", pw,
            "-subject", app_ca_subject, "-validity", "365",
            "-signAlg", "SHA384withECDSA",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outFile", str(app_ca_cer),
        ])
        self._run_sign_tool(java, sign_tool, [
            "generate-ca", "-keyAlias", "prof-ca", "-keyPwd", pw,
            "-keyAlg", "ECC", "-keySize", "NIST-P-256",
            "-issuer", root_subject, "-issuerKeyAlias", "root-ca", "-issuerKeyPwd", pw,
            "-subject", prof_ca_subject, "-validity", "365",
            "-signAlg", "SHA384withECDSA",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outFile", str(prof_ca_cer),
        ])

        for alias, subj, out_cer in (
            ("app-leaf", app_subject, app_chain_cer),
            ("other-leaf", other_subject, other_chain_cer),
        ):
            self._run_sign_tool(java, sign_tool, [
                "generate-keypair", "-keyAlias", alias, "-keyPwd", pw,
                "-keyAlg", "ECC", "-keySize", "NIST-P-256",
                "-keystoreFile", str(ks), "-keystorePwd", pw,
            ])
            self._run_sign_tool(java, sign_tool, [
                "generate-app-cert", "-keyAlias", alias, "-keyPwd", pw,
                "-issuer", app_ca_subject, "-issuerKeyAlias", "app-ca", "-issuerKeyPwd", pw,
                "-subject", subj, "-validity", "365",
                "-signAlg", "SHA256withECDSA",
                "-rootCaCertFile", str(root_cer), "-subCaCertFile", str(app_ca_cer),
                "-keystoreFile", str(ks), "-keystorePwd", pw,
                "-outForm", "certChain", "-outFile", str(out_cer),
            ])

        self._run_sign_tool(java, sign_tool, [
            "generate-keypair", "-keyAlias", "prof-leaf", "-keyPwd", pw,
            "-keyAlg", "ECC", "-keySize", "NIST-P-256",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
        ])
        self._run_sign_tool(java, sign_tool, [
            "generate-profile-cert", "-keyAlias", "prof-leaf", "-keyPwd", pw,
            "-issuer", prof_ca_subject, "-issuerKeyAlias", "prof-ca", "-issuerKeyPwd", pw,
            "-subject", prof_subject, "-validity", "365",
            "-signAlg", "SHA256withECDSA",
            "-rootCaCertFile", str(root_cer), "-subCaCertFile", str(prof_ca_cer),
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outForm", "certChain", "-outFile", str(prof_chain_cer),
        ])

        chain_text = app_chain_cer.read_text(encoding="utf-8")
        pem_blocks = re.findall(
            r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----",
            chain_text,
            flags=re.S,
        )
        self.assertGreaterEqual(len(pem_blocks), 1)
        leaf_pem = ""
        for blk in pem_blocks:
            blk_ders = extract_pem_certs(blk)
            if blk_ders and not is_ca_certificate_der(blk_ders[0]):
                leaf_pem = blk.strip() + "\n"
                break
        self.assertTrue(bool(leaf_pem), "Failed to locate non-CA leaf PEM in generated app cert chain.")

        profile_doc: Dict[str, object] = {
            "version-name": "1.0.0",
            "version-code": 1,
            "uuid": "11111111-2222-3333-4444-555555555555",
            "type": profile_type,
            "app-distribution-type": "enterprise",
            "validity": {"not-before": 1700000000, "not-after": 2000000000},
            "bundle-info": {
                "developer-id": "cohavora",
                "distribution-certificate": leaf_pem,
                "development-certificate": leaf_pem,
                "bundle-name": "com.cohavora.app",
                "apl": "normal",
                "app-feature": "hos_normal_app",
            },
            "acls": {"allowed-acls": []},
            "permissions": {"restricted-permissions": []},
            "issuer": "Cohavora PKI",
        }
        if profile_type == "debug":
            profile_doc["debug-info"] = {"device-id-type": "udid", "device-ids": ["A" * 64]}

        prof_json = work_dir / "profile.json"
        prof_p7b = work_dir / "profile.p7b"
        prof_json.write_text(json.dumps(profile_doc, indent=2), encoding="utf-8")

        self._run_sign_tool(java, sign_tool, [
            "sign-profile", "-mode", "localSign",
            "-keyAlias", "prof-leaf", "-keyPwd", pw,
            "-profileCertFile", str(prof_chain_cer),
            "-inFile", str(prof_json),
            "-signAlg", "SHA256withECDSA",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outFile", str(prof_p7b),
        ])

        self._run_sign_tool(java, sign_tool, [
            "sign-app", "-mode", "localSign",
            "-keyAlias", "app-leaf", "-keyPwd", pw,
            "-appCertFile", str(app_chain_cer),
            "-profileFile", str(prof_p7b),
            "-inFile", str(unsigned_hap),
            "-signAlg", "SHA256withECDSA",
            "-keystoreFile", str(ks), "-keystorePwd", pw,
            "-outFile", str(signed_hap),
            "-compatibleVersion", "20",
            "-signCode", "1",
        ])
        return app_chain_cer, other_chain_cer

    def test_pubkey_hex_validation(self) -> None:
        self.assertFalse(validate_update_pubkey_hex("")[0])
        self.assertFalse(validate_update_pubkey_hex("0" * 64)[0])
        self.assertFalse(validate_update_pubkey_hex("abcd" * 15)[0])
        self.assertFalse(validate_update_pubkey_hex("z" * 64)[0])
        ok, norm = validate_update_pubkey_hex("A1" * 32)
        self.assertTrue(ok)
        self.assertEqual(norm, "a1" * 32)

    def test_missing_or_zero_pubkey_or_debug_app_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            hap_path = tmp_dir / "entry-default-unsigned.hap"
            mod_json = {
                "app": {"bundleName": "com.cohavora.app", "debug": True, "appProvisionType": "debug"},
                "module": {
                    "name": "entry",
                    "metadata": [{"name": UPDATE_PUBKEY_METADATA_NAME, "value": "0" * 64}],
                },
            }
            self._build_unsigned_hap(hap_path, mod_json)
            errs = verify_hap_archive(hap_path, **self.tool_paths)
            self.assertTrue(any("unsigned filename" in e for e in errs))
            self.assertTrue(any("app.debug=true" in e for e in errs))
            self.assertTrue(any("appProvisionType='debug'" in e for e in errs))
            self.assertTrue(any("all zeros" in e for e in errs))
            self.assertTrue(any("trusted signer identity" in e for e in errs))

    def test_cryptographic_signed_release_hap_tamper_and_wrong_signer(self) -> None:
        java, sign_tool, _, tool_errs = resolve_signing_tools(**self.tool_paths)
        self.assertEqual(tool_errs, [], f"Signing tools must be available for cryptographic selftest: {tool_errs}")
        assert java is not None and sign_tool is not None

        valid_hex = "2b" * 32
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            unsigned_hap = tmp_dir / "entry-unsigned.hap"
            signed_hap = tmp_dir / "entry-default-signed.hap"
            mod_json = {
                "app": {"bundleName": "com.cohavora.app", "debug": False, "appProvisionType": "release"},
                "module": {
                    "name": "entry",
                    "metadata": [{"name": UPDATE_PUBKEY_METADATA_NAME, "value": valid_hex}],
                },
            }
            self._build_unsigned_hap(unsigned_hap, mod_json)
            # Mutate a stored payload, leaving module.json readable for the signature check.
            payload = b"cohavora-selftest-payload"
            with zipfile.ZipFile(unsigned_hap, "a") as zf:
                zf.writestr("resources/selftest.bin", payload, compress_type=zipfile.ZIP_STORED)
            signer_cert, wrong_cert = self._provision_release_pki_and_sign(
                tmp_dir, java, sign_tool, unsigned_hap, signed_hap
            )

            # 1. Valid cryptographically signed HAP with matching trusted signer passes.
            errs_ok = verify_hap_archive(
                signed_hap, expected_pubkey_hex=valid_hex, cert_path=signer_cert, **self.tool_paths
            )
            self.assertEqual(errs_ok, [], f"Expected valid signed HAP to pass, got: {errs_ok}")

            # Reuse the verified fixture so a missing tool or bad certificate cannot pass a negative case.
            for forged in (False, True):
                with self.subTest(unsigned=True, forged_comment=forged):
                    candidate = tmp_dir / "candidate-signed.hap"
                    candidate.write_bytes(unsigned_hap.read_bytes())
                    if forged:
                        with zipfile.ZipFile(candidate, "a") as zf:
                            zf.comment = b"CN=Cohavora Release App" + HAP_SIG_BLOCK_MAGIC_V2
                    errors = verify_hap_archive(
                        candidate, expected_pubkey_hex=valid_hex, cert_path=signer_cert, **self.tool_paths
                    )
                    self.assertEqual(len(errors), 1, errors)
                    self.assertTrue(
                        errors[0].startswith("Cryptographic HAP signature verification failed (hap-sign-tool verify-app):"),
                        errors,
                    )

            # 2. Validly signed HAP checked against a DIFFERENT non-debug signer certificate is rejected.
            errs_wrong_signer = verify_hap_archive(
                signed_hap, expected_pubkey_hex=valid_hex, cert_path=wrong_cert, **self.tool_paths
            )
            self.assertTrue(
                any("SHA-256 mismatch" in e for e in errs_wrong_signer),
                f"Expected signer mismatch error, got: {errs_wrong_signer}",
            )

            # 3. Tampering 1 byte of signed payload inside HAP invalidates cryptographic signature.
            tampered_hap = tmp_dir / "entry-tampered-signed.hap"
            raw = bytearray(signed_hap.read_bytes())
            pos = raw.find(payload)
            self.assertGreaterEqual(pos, 0)
            raw[pos] = ord("x")
            tampered_hap.write_bytes(bytes(raw))
            errs_tampered = verify_hap_archive(
                tampered_hap, expected_pubkey_hex=valid_hex, cert_path=signer_cert, **self.tool_paths
            )
            self.assertTrue(
                len(errs_tampered) == 1 and errs_tampered[0].startswith(
                    "Cryptographic HAP signature verification failed (hap-sign-tool verify-app):"
                ),
                f"Expected tampered HAP to fail verification, got: {errs_tampered}",
            )

            # 4. Cryptographically signed HAP using a debug profile/cert is rejected.
            dbg_dir = tmp_dir / "dbg"
            dbg_dir.mkdir()
            dbg_signed = dbg_dir / "entry-debug-signed.hap"
            dbg_cert, _ = self._provision_release_pki_and_sign(
                dbg_dir,
                java,
                sign_tool,
                unsigned_hap,
                dbg_signed,
                app_subject="C=CN,O=Cohavora,OU=Cohavora Dev,CN=Cohavora Debug App",
                profile_type="debug",
            )
            errs_dbg = verify_hap_archive(
                dbg_signed, expected_pubkey_hex=valid_hex, cert_path=dbg_cert, **self.tool_paths
            )
            self.assertTrue(
                any("Debug/local-CA certificate marker" in e for e in errs_dbg)
                and any("profile type must be 'release'" in e for e in errs_dbg),
                f"Expected debug cert & profile rejection, got: {errs_dbg}",
            )

    def test_repo_release_hygiene(self) -> None:
        ohos_root = Path(__file__).resolve().parent.parent
        self.assertEqual(check_repo_release_hygiene(ohos_root, require_release_bundle=False), [])

    def test_repo_release_hygiene_enforces_release_bundle_name(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            fake_root = Path(tmp)
            (fake_root / "AppScope").mkdir(parents=True)
            (fake_root / "entry" / "src" / "main").mkdir(parents=True)
            (fake_root / "core_model" / "src" / "main" / "ets").mkdir(parents=True)
            (fake_root / "core_model" / "src" / "main" / "ets" / "SettingsModels.ets").write_text(
                "export function createDefaultUserSettings() {\n  return { allowHttpCleartext: false };\n}\n",
                encoding="utf-8",
            )
            (fake_root / "build-profile.json5").write_text(
                '{"app":{"signingConfigs":[],"products":[{"name":"default","compatibleSdkVersion":"6.0.0(20)"}]}}',
                encoding="utf-8",
            )
            (fake_root / "entry" / "src" / "main" / "module.json5").write_text(
                '{"module":{"name":"entry","metadata":[{"name":"' + UPDATE_PUBKEY_METADATA_NAME + '","value":""}]}}',
                encoding="utf-8",
            )
            (fake_root / "AppScope" / "app.json5").write_text(
                '{"app":{"bundleName":"com.cohavora.ohos"}}',
                encoding="utf-8",
            )
            errs_bad = check_repo_release_hygiene(fake_root, require_release_bundle=True)
            self.assertTrue(any(RELEASE_BUNDLE_NAME in e for e in errs_bad), errs_bad)

            (fake_root / "AppScope" / "app.json5").write_text(
                '{"app":{"bundleName":"' + RELEASE_BUNDLE_NAME + '"}}',
                encoding="utf-8",
            )
            self.assertEqual(check_repo_release_hygiene(fake_root, require_release_bundle=True), [])

    def test_cleartext_http_defaults_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            fake_root = Path(tmp)
            settings_dir = fake_root / "core_model" / "src" / "main" / "ets"
            settings_dir.mkdir(parents=True)
            (settings_dir / "SettingsModels.ets").write_text(
                "export function createDefaultUserSettings() {\n"
                "  return { serverUrl: 'http://198.51.100.10', allowHttpCleartext: true };\n"
                "}\n",
                encoding="utf-8",
            )
            cred_dir = fake_root / "core_storage" / "src" / "main" / "ets"
            cred_dir.mkdir(parents=True)
            (cred_dir / "CredentialStore.ets").write_text(
                "const x = Boolean(record['allowHttpCleartext'] ?? true);\n",
                encoding="utf-8",
            )
            errs = check_cleartext_http_defaults(fake_root)
            self.assertTrue(any("allowHttpCleartext: true" in e for e in errs), errs)
            self.assertTrue(any("insecure http:// default serverUrl" in e for e in errs), errs)
            self.assertTrue(any("deserialized allowHttpCleartext to true" in e for e in errs), errs)


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify HarmonyOS Release HAP cryptographic signature and hygiene.")
    parser.add_argument("--selftest", action="store_true", help="Run cryptographic self-tests.")
    parser.add_argument(
        "--check-hygiene-only",
        action="store_true",
        help="Run size/ABI/strip/sourceMaps checks on a HAP without requiring a release signature.",
    )
    parser.add_argument("--hap", default=None, help="Path to signed release HAP.")
    parser.add_argument("--app", default=None, help="Optional path to signed release .app archive to verify.")
    parser.add_argument("--cert", default=None, help="Path to trusted release X.509 certificate (.cer/.pem).")
    parser.add_argument(
        "--expected-cert-sha256",
        default=None,
        help="Expected 64-hex SHA-256 fingerprint of the leaf signing certificate DER.",
    )
    parser.add_argument("--pubkey-hex", default=None, help="Expected 64-hex Ed25519 update public key.")
    parser.add_argument("--keytool", default=None, help="Optional path to keytool executable.")
    parser.add_argument("--java", default=None, help="Optional path to java executable.")
    parser.add_argument("--hap-sign-tool", default=None, help="Optional path to OpenHarmony hap-sign-tool.jar.")
    parser.add_argument("--deveco-home", default=None, help="Optional path to DevEco Studio installation root.")
    args = parser.parse_args()
    tool_paths = {
        "keytool_path": Path(args.keytool) if args.keytool else None,
        "java_path": Path(args.java) if args.java else None,
        "hap_sign_tool_path": Path(args.hap_sign_tool) if args.hap_sign_tool else None,
        "deveco_home": Path(args.deveco_home) if args.deveco_home else None,
    }

    if args.selftest:
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(VerifyOhosReleaseSelfTest)
        for case in suite:
            case.tool_paths = tool_paths
        result = unittest.TextTestRunner(verbosity=2).run(suite)
        return 0 if result.wasSuccessful() else 1

    ohos_root = Path(__file__).resolve().parent.parent
    if args.check_hygiene_only:
        hap_path = (
            Path(args.hap)
            if args.hap
            else ohos_root / "entry" / "build" / "default" / "outputs" / "default" / "entry-default-unsigned.hap"
        )
        hygiene_errors = check_hap_size_and_hygiene(hap_path, deveco_home=tool_paths["deveco_home"])
        if hygiene_errors:
            print(f"OHOS HAP HYGIENE CHECK FAILED ({len(hygiene_errors)} issue(s)):", file=sys.stderr)
            for err in hygiene_errors:
                print(f"  - {err}", file=sys.stderr)
            return 1
        print(f"OHOS HAP HYGIENE CHECK PASSED: {hap_path}")
        return 0

    errors = check_repo_release_hygiene(ohos_root)

    pubkey_hex = args.pubkey_hex or os.environ.get("COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX", "")
    ok_key, key_msg = validate_update_pubkey_hex(pubkey_hex)
    if not ok_key:
        errors.append(f"COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX invalid: {key_msg}")

    cert_raw = args.cert or os.environ.get("COHAVORA_OHOS_CERTPATH", "")
    cert_path = Path(cert_raw) if cert_raw.strip() else None
    expected_cert_sha256 = args.expected_cert_sha256 or os.environ.get("COHAVORA_OHOS_EXPECTED_CERT_SHA256", "")

    hap_path = (
        Path(args.hap)
        if args.hap
        else ohos_root / "entry" / "build" / "default" / "outputs" / "default" / "entry-default-signed.hap"
    )
    errors.extend(
        verify_hap_archive(
            hap_path=hap_path,
            expected_pubkey_hex=pubkey_hex if ok_key else None,
            cert_path=cert_path,
            expected_cert_sha256=expected_cert_sha256,
            require_trusted_signer=True,
            **tool_paths,
        )
    )
    if args.app:
        errors.extend(
            verify_app_archive(
                app_path=Path(args.app),
                cert_path=cert_path,
                expected_cert_sha256=expected_cert_sha256,
                require_trusted_signer=True,
                **tool_paths,
            )
        )

    if errors:
        print(f"OHOS RELEASE VERIFICATION FAILED ({len(errors)} issue(s)):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(f"OHOS RELEASE VERIFICATION PASSED: {hap_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
