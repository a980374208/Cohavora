#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Generate debug profile (.p7b), sign Cohavora OHOS HAP, and install via hdc."""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Optional


DEFAULT_DEVECO_ROOT = Path(r"C:\Program Files\Huawei\DevEco Studio")
DEFAULT_KEYSTORE_PASS = "123456"
DEFAULT_KEY_ALIAS_PROFILE = "openharmony application profile debug"
DEFAULT_KEY_ALIAS_APP = "openharmony application release"
DEFAULT_DEBUG_CERT_SUBJECT = "C=CN,O=Cohavora,OU=Cohavora Dev,CN=Cohavora Debug App"


def resolve_tool(explicit: Optional[str], candidates: List[Path], fallback_name: str) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p
        raise FileNotFoundError(f"Tool not found at explicit path: {explicit}")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    found = shutil.which(fallback_name)
    if found:
        return Path(found)
    raise FileNotFoundError(f"Could not locate {fallback_name}. Checked: {candidates}")


def run_checked(cmd: List[str], label: str) -> str:
    print(f"[{label}] {Path(cmd[0]).name}")
    proc = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if proc.stdout.strip():
        print(proc.stdout.strip())
    if proc.returncode != 0:
        if proc.stderr.strip():
            print(proc.stderr.strip(), file=sys.stderr)
        raise RuntimeError(f"{label} failed with exit code {proc.returncode}")
    return proc.stdout


def strip_json5_comments(text: str) -> str:
    text = re.sub(r"//.*", "", text)
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    text = re.sub(r",(\s*[}\]])", r"\1", text)
    return text


def read_bundle_name(ohos_root: Path) -> str:
    app_json5 = ohos_root / "AppScope" / "app.json5"
    data = json.loads(strip_json5_comments(app_json5.read_text(encoding="utf-8")))
    return str(data["app"]["bundleName"])


def read_compatible_api_version(ohos_root: Path) -> int:
    profile_json5 = ohos_root / "build-profile.json5"
    raw = strip_json5_comments(profile_json5.read_text(encoding="utf-8"))
    match = re.search(r'"compatibleSdkVersion"\s*:\s*"[^"]*\((\d+)\)"', raw)
    if match:
        return int(match.group(1))
    return 12


def query_device_udid(hdc: Path, target: Optional[str]) -> str:
    cmd = [str(hdc)]
    if target:
        cmd.extend(["-t", target])
    cmd.extend(["shell", "bm", "get", "-u"])
    out = run_checked(cmd, "hdc-udid")
    for line in out.splitlines():
        token = line.strip()
        if re.fullmatch(r"[0-9A-Fa-f]{64}", token):
            return token.upper()
    raise RuntimeError(f"Failed to parse 64-hex UDID from hdc output:\n{out}")


def read_pem_certificates(pem_text: str) -> List[str]:
    return re.findall(
        r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----",
        pem_text,
        flags=re.DOTALL,
    )


def ensure_ca_signed_debug_cert(
    java: Path,
    keytool: Path,
    hap_sign_tool: Path,
    openharmony_p12: Path,
    build_dir: Path,
) -> tuple[Path, str, Path, str]:
    """Create or reuse a local ECDSA debug app keystore + CA-chained .cer signed by OpenHarmony Application CA."""
    debug_p12 = build_dir / "cohavora_debug_app.p12"
    debug_cer = build_dir / "cohavora_debug_app.cer"
    debug_alias = "cohavora_debug_app"
    debug_pass = DEFAULT_KEYSTORE_PASS

    if debug_p12.is_file() and debug_cer.is_file():
        return debug_p12, debug_alias, debug_cer, debug_pass

    if debug_p12.exists():
        debug_p12.unlink()
    if debug_cer.exists():
        debug_cer.unlink()

    root_ca_cer = build_dir / "openharmony_root_ca.cer"
    sub_ca_cer = build_dir / "openharmony_app_ca.cer"
    run_checked(
        [
            str(keytool),
            "-exportcert",
            "-rfc",
            "-keystore",
            str(openharmony_p12),
            "-storepass",
            DEFAULT_KEYSTORE_PASS,
            "-alias",
            "openharmony application root ca",
            "-file",
            str(root_ca_cer),
        ],
        "export-root-ca",
    )
    run_checked(
        [
            str(keytool),
            "-exportcert",
            "-rfc",
            "-keystore",
            str(openharmony_p12),
            "-storepass",
            DEFAULT_KEYSTORE_PASS,
            "-alias",
            "openharmony application ca",
            "-file",
            str(sub_ca_cer),
        ],
        "export-app-ca",
    )
    run_checked(
        [
            str(java),
            "-jar",
            str(hap_sign_tool),
            "generate-keypair",
            "-keyAlias",
            debug_alias,
            "-keyPwd",
            debug_pass,
            "-keyAlg",
            "ECC",
            "-keySize",
            "NIST-P-256",
            "-keystoreFile",
            str(debug_p12),
            "-keystorePwd",
            debug_pass,
        ],
        "gen-debug-keypair",
    )
    run_checked(
        [
            str(java),
            "-jar",
            str(hap_sign_tool),
            "generate-app-cert",
            "-keyAlias",
            debug_alias,
            "-keyPwd",
            debug_pass,
            "-issuer",
            "C=CN,O=OpenHarmony,OU=OpenHarmony Team,CN=OpenHarmony Application CA",
            "-issuerKeyAlias",
            "openharmony application ca",
            "-issuerKeyPwd",
            DEFAULT_KEYSTORE_PASS,
            "-issuerKeystoreFile",
            str(openharmony_p12),
            "-issuerKeystorePwd",
            DEFAULT_KEYSTORE_PASS,
            "-subject",
            DEFAULT_DEBUG_CERT_SUBJECT,
            "-validity",
            "1095",
            "-signAlg",
            "SHA384withECDSA",
            "-rootCaCertFile",
            str(root_ca_cer),
            "-subCaCertFile",
            str(sub_ca_cer),
            "-keystoreFile",
            str(debug_p12),
            "-keystorePwd",
            debug_pass,
            "-outForm",
            "certChain",
            "-outFile",
            str(debug_cer),
        ],
        "gen-debug-app-cert",
    )
    return debug_p12, debug_alias, debug_cer, debug_pass


def build_signed_profile(
    java: Path,
    hap_sign_tool: Path,
    toolchains_lib: Path,
    build_dir: Path,
    bundle_name: str,
    udid: str,
    dev_cert_pem: str,
) -> Path:
    template_path = toolchains_lib / "UnsgnedDebugProfileTemplate.json"
    template = json.loads(template_path.read_text(encoding="utf-8"))
    template["bundle-info"]["bundle-name"] = bundle_name
    template["bundle-info"]["development-certificate"] = dev_cert_pem.strip() + "\n"
    template["acls"] = {
        "allowed-acls": [
            "ohos.permission.USE_FLOAT_BALL",
            "ohos.permission.FLOAT_VIEW",
        ]
    }
    template["debug-info"]["device-ids"] = [udid]

    profile_json = build_dir / "debug_profile.json"
    signed_p7b = build_dir / "debug_signed.p7b"
    profile_json.write_text(json.dumps(template, indent=4) + "\n", encoding="utf-8")

    # OpenHarmonyProfileDebug.pem stores Root CA -> CA -> Leaf; hap-sign-tool uses leaf -> CA -> Root CA or reads PEM chain.
    profile_pem_src = toolchains_lib / "OpenHarmonyProfileDebug.pem"
    certs = read_pem_certificates(profile_pem_src.read_text(encoding="utf-8"))
    ordered_pem = build_dir / "profile_debug_chain.pem"
    ordered_pem.write_text("\n".join(reversed(certs)) + "\n", encoding="utf-8")

    try:
        run_checked(
            [
                str(java),
                "-jar",
                str(hap_sign_tool),
                "sign-profile",
                "-mode",
                "localSign",
                "-keyAlias",
                DEFAULT_KEY_ALIAS_PROFILE,
                "-keyPwd",
                DEFAULT_KEYSTORE_PASS,
                "-profileCertFile",
                str(ordered_pem),
                "-inFile",
                str(profile_json),
                "-signAlg",
                "SHA256withECDSA",
                "-keystoreFile",
                str(toolchains_lib / "OpenHarmony.p12"),
                "-keystorePwd",
                DEFAULT_KEYSTORE_PASS,
                "-outFile",
                str(signed_p7b),
            ],
            "sign-profile",
        )
    except RuntimeError:
        run_checked(
            [
                str(java),
                "-jar",
                str(hap_sign_tool),
                "sign-profile",
                "-mode",
                "localSign",
                "-keyAlias",
                DEFAULT_KEY_ALIAS_PROFILE,
                "-keyPwd",
                DEFAULT_KEYSTORE_PASS,
                "-profileCertFile",
                str(profile_pem_src),
                "-inFile",
                str(profile_json),
                "-signAlg",
                "SHA256withECDSA",
                "-keystoreFile",
                str(toolchains_lib / "OpenHarmony.p12"),
                "-keystorePwd",
                DEFAULT_KEYSTORE_PASS,
                "-outFile",
                str(signed_p7b),
            ],
            "sign-profile-fallback-order",
        )
    return signed_p7b


def main() -> int:
    parser = argparse.ArgumentParser(description="Sign and install Cohavora HarmonyOS HAP.")
    parser.add_argument("--deveco-home", default=os.environ.get("DEVECO_HOME", str(DEFAULT_DEVECO_ROOT)))
    parser.add_argument("--java", default=None, help="Path to java binary.")
    parser.add_argument("--hdc", default=None, help="Path to hdc binary.")
    parser.add_argument("--target", "-t", default=None, help="hdc target serial/address (optional).")
    parser.add_argument("--udid", default=None, help="Explicit device UDID (skips hdc bm get -u).")
    parser.add_argument("--hap", default=None, help="Path to unsigned HAP.")
    parser.add_argument("--out", default=None, help="Path to signed output HAP.")
    parser.add_argument("--profile-only", action="store_true", help="Only generate and sign debug_signed.p7b.")
    parser.add_argument("--no-install", action="store_true", help="Sign HAP without installing via hdc.")
    parser.add_argument("--launch", action="store_true", help="Launch EntryAbility after install.")
    args = parser.parse_args()

    script_dir = Path(__file__).resolve().parent
    ohos_root = script_dir.parent
    deveco = Path(args.deveco_home)
    toolchains = deveco / "sdk" / "default" / "openharmony" / "toolchains"
    toolchains_lib = toolchains / "lib"

    java = resolve_tool(args.java, [deveco / "jbr" / "bin" / "java.exe", deveco / "jbr" / "bin" / "java"], "java")
    keytool = resolve_tool(None, [java.parent / "keytool.exe", java.parent / "keytool"], "keytool")
    hdc = resolve_tool(args.hdc, [toolchains / "hdc.exe", toolchains / "hdc"], "hdc")
    hap_sign_tool = toolchains_lib / "hap-sign-tool.jar"
    if not hap_sign_tool.is_file():
        raise FileNotFoundError(f"hap-sign-tool.jar not found at {hap_sign_tool}")

    build_dir = ohos_root / "build"
    build_dir.mkdir(parents=True, exist_ok=True)

    bundle_name = read_bundle_name(ohos_root)
    compat_api = read_compatible_api_version(ohos_root)
    udid = args.udid or query_device_udid(hdc, args.target)

    openharmony_p12 = toolchains_lib / "OpenHarmony.p12"
    app_p12, app_alias, app_cer, app_pass = ensure_ca_signed_debug_cert(
        java, keytool, hap_sign_tool, openharmony_p12, build_dir
    )
    leaf_certs = read_pem_certificates(app_cer.read_text(encoding="utf-8"))
    if not leaf_certs:
        raise RuntimeError(f"No PEM certificate found in {app_cer}")

    signed_p7b = build_signed_profile(
        java,
        hap_sign_tool,
        toolchains_lib,
        build_dir,
        bundle_name,
        udid,
        leaf_certs[0],
    )
    print(f"[OK] Signed profile: {signed_p7b}")
    if args.profile_only:
        return 0

    default_unsigned = (
        ohos_root / "entry" / "build" / "default" / "outputs" / "default" / "entry-default-unsigned.hap"
    )
    unsigned_hap = Path(args.hap) if args.hap else default_unsigned
    if not unsigned_hap.is_file():
        raise FileNotFoundError(
            f"Unsigned HAP not found: {unsigned_hap}. Build entry module with hvigorw first."
        )

    signed_hap = (
        Path(args.out)
        if args.out
        else unsigned_hap.with_name(unsigned_hap.name.replace("-unsigned.hap", "-signed.hap"))
    )
    if signed_hap == unsigned_hap:
        signed_hap = build_dir / "entry-default-signed.hap"

    run_checked(
        [
            str(java),
            "-jar",
            str(hap_sign_tool),
            "sign-app",
            "-mode",
            "localSign",
            "-keyAlias",
            app_alias,
            "-keyPwd",
            app_pass,
            "-appCertFile",
            str(app_cer),
            "-profileFile",
            str(signed_p7b),
            "-inFile",
            str(unsigned_hap),
            "-signAlg",
            "SHA256withECDSA",
            "-keystoreFile",
            str(app_p12),
            "-keystorePwd",
            app_pass,
            "-outFile",
            str(signed_hap),
            "-compatibleVersion",
            str(compat_api),
            "-signCode",
            "1",
        ],
        "sign-app",
    )
    print(f"[OK] Signed HAP: {signed_hap}")

    if args.no_install:
        return 0

    install_cmd = [str(hdc)]
    if args.target:
        install_cmd.extend(["-t", args.target])
    install_cmd.extend(["install", "-r", str(signed_hap)])
    install_result = run_checked(install_cmd, "hdc-install")
    # Some hdc versions return zero even when the bundle manager rejects the HAP.
    if not re.search(r"\binstall(?:ation)?\s+(?:bundle\s+)?(?:success(?:ful(?:ly)?)?|succeeded)\b", install_result, re.I) or re.search(
        r"\b(?:error|failed|failure)\b", install_result, re.I
    ):
        raise RuntimeError("hdc did not confirm HAP installation; skipping launch")

    if args.launch:
        launch_cmd = [str(hdc)]
        if args.target:
            launch_cmd.extend(["-t", args.target])
        launch_cmd.extend(["shell", "aa", "start", "-a", "EntryAbility", "-b", bundle_name])
        run_checked(launch_cmd, "hdc-launch")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
