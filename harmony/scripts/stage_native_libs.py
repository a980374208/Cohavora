#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Stage OHOS native shared libraries and NDK libc++_shared.so into core_kernel/libs."""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Tuple


ARCH_SPECS: Dict[str, Tuple[str, str, str]] = {
    "x86_64": ("kernel-ohos-x86_64", "x86_64", "x86_64-linux-ohos"),
    "arm64-v8a": ("kernel-ohos-arm64", "arm64-v8a", "aarch64-linux-ohos"),
}

DEFAULT_DEVECO_ROOTS = [
    os.environ.get("DEVECO_HOME", ""),
    os.environ.get("DEVECO_SDK_HOME", ""),
    r"C:\Program Files\Huawei\DevEco Studio",
]


def find_ndk_root(explicit_ndk: str | None) -> Path | None:
    candidates: List[Path] = []
    if explicit_ndk:
        candidates.append(Path(explicit_ndk))
    env_ndk = os.environ.get("OHOS_NDK_HOME") or os.environ.get("OHOS_NATIVE_HOME")
    if env_ndk:
        candidates.append(Path(env_ndk))
    for root in DEFAULT_DEVECO_ROOTS:
        if not root:
            continue
        base = Path(root)
        candidates.extend([
            base / "sdk" / "default" / "openharmony" / "native",
            base / "default" / "openharmony" / "native",
            base / "openharmony" / "native",
            base,
        ])
    for candidate in candidates:
        if (candidate / "llvm" / "lib").is_dir():
            return candidate
    return None


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def stage_abi(
    repo_root: Path,
    ohos_root: Path,
    ndk_root: Path | None,
    abi: str,
    dry_run: bool,
) -> List[Tuple[Path, Path]]:
    build_preset, lib_abi, ndk_triple = ARCH_SPECS[abi]
    build_dir = repo_root / "out" / "build" / build_preset
    napi_so = build_dir / "libcohavora_ohos_napi.so"
    if not napi_so.is_file():
        return []

    dest_dir = ohos_root / "core_kernel" / "libs" / lib_abi
    copies: List[Tuple[Path, Path]] = []

    # Include libcohavora_ohos_napi.so and any companion shared libraries emitted in the build dir.
    for so_file in sorted(build_dir.glob("lib*.so")):
        copies.append((so_file, dest_dir / so_file.name))

    if ndk_root is not None:
        libcxx_candidates = [
            ndk_root / "llvm" / "lib" / ndk_triple / "libc++_shared.so",
            ndk_root / "llvm" / "lib" / ndk_triple / "c++" / "libc++_shared.so",
        ]
        libcxx = next((p for p in libcxx_candidates if p.is_file()), None)
        if libcxx is None:
            raise FileNotFoundError(
                f"libc++_shared.so not found for {abi} under {ndk_root / 'llvm' / 'lib' / ndk_triple}"
            )
        copies.append((libcxx, dest_dir / "libc++_shared.so"))

    if not dry_run:
        dest_dir.mkdir(parents=True, exist_ok=True)
        for src, dst in copies:
            shutil.copy2(src, dst)
    return copies


def main() -> int:
    parser = argparse.ArgumentParser(description="Stage OHOS native libraries into core_kernel/libs.")
    parser.add_argument(
        "--arch",
        choices=["auto", "all", "x86_64", "arm64-v8a"],
        default="auto",
        help="Target ABI to stage (default: auto stages any built ABI; 'all' requires both).",
    )
    parser.add_argument("--ndk-root", default=None, help="Override OpenHarmony native NDK path.")
    parser.add_argument(
        "--allow-missing",
        action="store_true",
        help="Exit 0 with warning if no built libcohavora_ohos_napi.so is found.",
    )
    parser.add_argument("--dry-run", action="store_true", help="Print copies without writing files.")
    args = parser.parse_args()

    script_dir = Path(__file__).resolve().parent
    ohos_root = script_dir.parent
    repo_root = ohos_root.parent
    ndk_root = find_ndk_root(args.ndk_root)
    if ndk_root is None:
        print("WARN: OpenHarmony NDK root not found; libc++_shared.so will not be copied.", file=sys.stderr)

    target_abis = list(ARCH_SPECS.keys()) if args.arch in ("auto", "all") else [args.arch]
    staged_total: List[Tuple[str, Path, Path]] = []
    missing_abis: List[str] = []

    for abi in target_abis:
        copied = stage_abi(repo_root, ohos_root, ndk_root, abi, args.dry_run)
        if not copied:
            missing_abis.append(abi)
        else:
            for src, dst in copied:
                staged_total.append((abi, src, dst))

    if args.arch == "all" and missing_abis:
        print(
            f"ERROR: Missing built libcohavora_ohos_napi.so for ABI(s): {', '.join(missing_abis)}",
            file=sys.stderr,
        )
        return 2

    if args.arch in ("x86_64", "arm64-v8a") and missing_abis and not args.allow_missing:
        build_preset = ARCH_SPECS[args.arch][0]
        print(
            f"ERROR: Expected {repo_root / 'out' / 'build' / build_preset / 'libcohavora_ohos_napi.so'} not found.",
            file=sys.stderr,
        )
        return 2

    if not staged_total:
        msg = (
            "No libcohavora_ohos_napi.so found in out/build/kernel-ohos-{x86_64,arm64}. "
            "Build the NAPI target first."
        )
        if args.allow_missing:
            print(f"WARN: {msg}")
            return 0
        print(f"ERROR: {msg}", file=sys.stderr)
        return 2

    action = "DRY-RUN" if args.dry_run else "STAGED"
    for abi, src, dst in staged_total:
        digest = sha256_file(src)
        size = src.stat().st_size
        print(f"[{action}] {abi}: {src} -> {dst} ({size} bytes, sha256={digest[:12]})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
