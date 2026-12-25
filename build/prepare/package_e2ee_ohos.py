# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Package dual-arch (ohos-x86_64 and ohos-arm64) native E2EE overlays and reviewed profiles."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import zipfile

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUTPUT_BASE = REPO_ROOT / "out" / "ohos-e2ee"

ARCH_CONFIGS = {
    "x86_64": {
        "platform": "ohos-x86_64",
        "package_id": "cohavora-e2ee-backend-7f7e8b6-ohos-x86_64-v1",
        "webrtc_profile": "webrtc-ohos-x86_64-profile.json",
        "e2ee_profile": "e2ee-backend-ohos-x86_64-profile.json",
    },
    "arm64": {
        "platform": "ohos-arm64",
        "package_id": "cohavora-e2ee-backend-7f7e8b6-ohos-arm64-v1",
        "webrtc_profile": "webrtc-ohos-arm64-profile.json",
        "e2ee_profile": "e2ee-backend-ohos-arm64-profile.json",
    },
}

EXPECTED_FILES = {
    "patched/frame_crypto_transformer.cc": "f319eab4a3b1e3f129677b0e28c780b2bc000e738589944e21338c116a9227b2",
    "patched/include/api/crypto/frame_crypto_transformer.h": "db59f8699330474d0bdf5cffe9cdb084f31841d374c94a23100bcdddb285aea6",
    "patched/include/api/crypto/cohavora_iv_sequence.h": "99a597fefbce8fbc24bb9a6bebe5237ab8c307aedc0d9ba5e746dd352acf40c7",
    "patched/manifest.json": "5f73e52494127795df7e11f9670c4305763c548af52394bd4058934730667f91",
    "media-guard/media-guard-manifest.json": "1db1e02bcea9572d4848012e1f0bdd098047b5143c5fab5464d64d7c59a3514a",
    "media-guard/channel_receive.cc": "01cd62b7c0fa360490e030d62d9119fb56c56f6c499da83ab8567df31d9c6958",
    "media-guard/channel_send.cc": "6148b1c57c6688df7e3d216323eb8458b2a7f6aac5dc01c00e4d829074d12b6e",
    "media-guard/rtp_video_stream_receiver2.cc": "8276bf7e14941584202fcde2e5e6543586510e5c88cd1058aedc14a7da4b846c",
    "media-guard/rtp_sender_video.cc": "f09281e22ad4a759b1a88af20ca67822555d7d7274b8cdd03adc2a266c1a7f8b",
    "licenses/WebRTC-BSD.txt": "5d57f76601b87e2069605ccef52e5caaa5eeb7a2f76e34aa65a0102637d28376",
    "licenses/Apache-2.0.txt": "88046bf22d5b4f4b8cc85079ae6aae5424a3a1999db952ed152828ff325b2c6d",
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def load_payload(patched: Path, guard: Path, bsd_license: Path, apache_license: Path) -> dict:
    payload = {}
    for name, expected in EXPECTED_FILES.items():
        if name.startswith("patched/"):
            source = patched / name[len("patched/"):]
        elif name.startswith("media-guard/"):
            source = guard / name[len("media-guard/"):]
        elif name == "licenses/WebRTC-BSD.txt":
            source = bsd_license
        elif name == "licenses/Apache-2.0.txt":
            source = apache_license
        else:
            raise ValueError("Unsupported E2EE overlay file: " + name)
        data = source.read_bytes()
        actual = sha256_bytes(data)
        if actual != expected:
            raise ValueError(f"Checksum mismatch for {name}: expected {expected}, got {actual}")
        payload[name] = data
    return payload


def build_notice(profile: dict) -> bytes:
    return (
        f"Cohavora E2EE native overlay. Derived from WebRTC {profile['upstream_commit']}.\n"
        "Crypto transformer: Copyright 2022 LiveKit, Apache-2.0. Channel sources: WebRTC BSD.\n"
        "Modified: conditional ratchet commits, bounded receive work, required media guards, "
        "bounded process IV allocation.\n"
        f"Use only with {profile['sdk_package_id']} ({profile['platform']}); this is not a standalone SDK.\n"
        "Original source notices are retained. Base SDK licenses remain separately applicable.\n"
    ).encode("utf-8")


def package_arch(prepare_dir: Path, arch: str, base_payload: dict, output_base: Path) -> dict:
    cfg = ARCH_CONFIGS[arch]
    webrtc_profile_path = prepare_dir / cfg["webrtc_profile"]
    webrtc_profile = json.loads(webrtc_profile_path.read_text(encoding="utf-8"))
    if webrtc_profile.get("platform") != cfg["platform"]:
        raise ValueError(f"WebRTC profile platform mismatch in {webrtc_profile_path}")

    profile = {
        "schema": 1,
        "package_id": cfg["package_id"],
        "sdk_package_id": webrtc_profile["package_id"],
        "platform": cfg["platform"],
        "admission_status": "unverified",
        "upstream_commit": webrtc_profile["source"]["webrtc"],
        "files": dict(EXPECTED_FILES),
    }

    e2ee_profile_path = prepare_dir / cfg["e2ee_profile"]
    e2ee_profile_path.write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")

    payload = dict(base_payload)
    payload["package.json"] = (json.dumps(profile, sort_keys=True, indent=2) + "\n").encode("utf-8")
    payload["NOTICE.txt"] = build_notice(profile)

    output_dir = (output_base / cfg["platform"]).resolve()
    if output_dir.exists():
        shutil.rmtree(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    package_root = output_dir / profile["package_id"]
    for name, data in payload.items():
        target = package_root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)

    archive = output_dir / f"{profile['package_id']}.zip"
    with zipfile.ZipFile(archive, "x", compression=zipfile.ZIP_DEFLATED) as stream:
        for name in sorted(payload):
            entry = zipfile.ZipInfo(f"{profile['package_id']}/{name}", (2026, 10, 1, 0, 0, 0))
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            stream.writestr(entry, payload[name])

    result = {
        "package_id": profile["package_id"],
        "sdk_package_id": profile["sdk_package_id"],
        "platform": profile["platform"],
        "admission_status": profile["admission_status"],
        "directory": str(package_root),
        "archive": str(archive),
        "sha256": sha256_bytes(archive.read_bytes()),
        "profile": str(e2ee_profile_path),
        "scope": "local reproducible source overlay; admission_status=unverified until device validation",
    }
    (output_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def parse_args():
    env_overlay = os.environ.get("COHAVORA_E2EE_SOURCE_OVERLAY", "").strip()
    default_overlay = Path(env_overlay) if env_overlay else None
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source-overlay",
        type=Path,
        default=default_overlay,
        help="Root directory of the verified E2EE source overlay (or set COHAVORA_E2EE_SOURCE_OVERLAY).",
    )
    parser.add_argument("--patched", type=Path)
    parser.add_argument("--guard", type=Path)
    parser.add_argument("--bsd-license", type=Path)
    parser.add_argument("--apache-license", type=Path)
    parser.add_argument("--output-base", type=Path, default=DEFAULT_OUTPUT_BASE)
    parser.add_argument("--arch", choices=("x86_64", "arm64", "all"), default="all")
    args = parser.parse_args()
    if args.source_overlay is None and not all(
        (args.patched, args.guard, args.bsd_license, args.apache_license)
    ):
        parser.error(
            "Specify --source-overlay (or COHAVORA_E2EE_SOURCE_OVERLAY), "
            "or pass all of --patched, --guard, --bsd-license, and --apache-license."
        )
    return args


def main():
    args = parse_args()
    patched = args.patched or (args.source_overlay / "patched")
    guard = args.guard or (args.source_overlay / "media-guard")
    bsd_license = args.bsd_license or (args.source_overlay / "licenses/WebRTC-BSD.txt")
    apache_license = args.apache_license or (args.source_overlay / "licenses/Apache-2.0.txt")
    base_payload = load_payload(patched, guard, bsd_license, apache_license)

    prepare_dir = Path(__file__).resolve().parent
    arches = ["x86_64", "arm64"] if args.arch == "all" else [args.arch]
    results = [package_arch(prepare_dir, arch, base_payload, args.output_base) for arch in arches]
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
