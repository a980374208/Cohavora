#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Fetch and build a minimal LGPLv2.1 FFmpeg 7.1.x HEVC software decode runtime (Windows x64 / Linux x86_64).

By default this prints the build plan without downloading or compiling anything.
Pass --execute to build into a new output directory. Only libavcodec/avcodec-61 and
libavutil/avutil-59 are produced (with full x86 NASM/AVX2 assembly enabled and zero GPL
dependencies such as x264 or swresample).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import urllib.request

DEFAULT_FFMPEG_VERSION = "7.1.1"
DEFAULT_FFMPEG_URL = f"https://ffmpeg.org/releases/ffmpeg-{DEFAULT_FFMPEG_VERSION}.tar.xz"
DEFAULT_MSYS2_BASH = Path(r"C:\msys64\usr\bin\bash.exe")
HEADER_ROOTS = ("libavcodec", "libavutil")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def find_vcvars64() -> Path:
    vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
    if vswhere.is_file():
        out = subprocess.check_output(
            [str(vswhere), "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
            text=True,
        ).strip()
        if out:
            cand = Path(out) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
            if cand.is_file():
                return cand
    for base in (
        Path(r"C:\Program Files\Microsoft Visual Studio\18\Professional"),
        Path(r"C:\Program Files\Microsoft Visual Studio\2022\Professional"),
        Path(r"C:\Program Files\Microsoft Visual Studio\2022\Enterprise"),
        Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community"),
    ):
        cand = base / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
        if cand.is_file():
            return cand
    raise FileNotFoundError("Unable to locate Visual Studio vcvars64.bat")


def to_msys_path(path: Path) -> str:
    p = path.resolve().as_posix()
    if len(p) >= 2 and p[1] == ":":
        return f"/{p[0].lower()}{p[2:]}"
    return p


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("win64", "linux-x64"), default=("win64" if os.name == "nt" else "linux-x64"))
    parser.add_argument("--workspace", type=Path, required=True, help="Working directory for download and build.")
    parser.add_argument("--output-dir", type=Path, required=True, help="New output directory for assembled runtime.")
    parser.add_argument("--profile-output", type=Path, default=None, help="Optional path to write runtime profile JSON.")
    parser.add_argument("--ffmpeg-tarball", type=Path, default=None, help="Optional local ffmpeg-7.1.x.tar.xz path.")
    parser.add_argument("--ffmpeg-url", default=DEFAULT_FFMPEG_URL)
    parser.add_argument("--msys2-bash", type=Path, default=DEFAULT_MSYS2_BASH)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 8)
    parser.add_argument("--execute", action="store_true")
    args = parser.parse_args()

    if args.jobs < 1:
        parser.error("--jobs must be positive")
    common_flags = [
        "--enable-shared",
        "--disable-static",
        "--disable-everything",
        "--disable-programs",
        "--disable-doc",
        "--disable-network",
        "--disable-autodetect",
        "--disable-avdevice",
        "--disable-avformat",
        "--disable-swscale",
        "--disable-swresample",
        "--disable-postproc",
        "--disable-avfilter",
        "--disable-zlib",
        "--disable-bzlib",
        "--disable-lzma",
        "--disable-iconv",
        "--disable-debug",
        "--enable-decoder=hevc",
        "--enable-parser=hevc",
        "--enable-asm",
        "--enable-x86asm",
    ]
    if args.platform == "win64":
        configure_flags = ["--toolchain=msvc", "--arch=x86_64", "--target-os=win64", *common_flags]
    else:
        configure_flags = ["--arch=x86_64", "--target-os=linux", *common_flags, "--enable-pic"]
    plan = {
        "execute": args.execute,
        "platform": args.platform,
        "ffmpeg_url": args.ffmpeg_url,
        "ffmpeg_tarball": str(args.ffmpeg_tarball) if args.ffmpeg_tarball else None,
        "workspace": str(args.workspace),
        "output_dir": str(args.output_dir),
        "jobs": args.jobs,
        "configure_flags": configure_flags,
        "license": "LGPLv2.1+",
    }
    print(json.dumps(plan, indent=2), flush=True)
    if not args.execute:
        return 0
    if args.platform == "win64" and os.name != "nt":
        raise RuntimeError("win64 builds must run on Windows.")
    if args.platform == "linux-x64" and not sys.platform.startswith("linux"):
        raise RuntimeError("linux-x64 builds must run on Linux.")
    if args.output_dir.exists():
        raise FileExistsError(f"Use a new --output-dir: {args.output_dir}")
    if args.platform == "win64" and not args.msys2_bash.is_file():
        raise FileNotFoundError(f"MSYS2 bash not found: {args.msys2_bash}")

    ws = args.workspace.resolve()
    ws.mkdir(parents=True, exist_ok=True)

    tarball = args.ffmpeg_tarball.resolve() if args.ffmpeg_tarball else (ws / Path(args.ffmpeg_url).name)
    if not tarball.is_file():
        print(f"[FETCH] Downloading {args.ffmpeg_url} -> {tarball}", flush=True)
        urllib.request.urlretrieve(args.ffmpeg_url, tarball)

    src_root = ws / "ffmpeg-src"
    if not src_root.is_dir():
        print(f"[EXTRACT] {tarball} -> {ws}", flush=True)
        with tarfile.open(tarball, "r:*") as tf:
            members = tf.getmembers()
            top = members[0].name.split("/", 1)[0]
            tf.extractall(ws)
        extracted = ws / top
        if extracted != src_root:
            extracted.rename(src_root)

    prefix = ws / "install"
    build_dir = ws / "build"
    if build_dir.exists():
        shutil.rmtree(build_dir)
    if prefix.exists():
        shutil.rmtree(prefix)
    build_dir.mkdir(parents=True)
    prefix.mkdir(parents=True)

    out_dir = args.output_dir.resolve()
    (out_dir / "include").mkdir(parents=True)
    (out_dir / "licenses" / "ffmpeg").mkdir(parents=True)
    (out_dir / "metadata").mkdir(parents=True)

    if args.platform == "win64":
        vcvars = find_vcvars64()
        msys_src = to_msys_path(src_root)
        msys_build = to_msys_path(build_dir)
        msys_prefix = to_msys_path(prefix)
        flags_str = " ".join(configure_flags)
        sh_script = (
            f"set -euo pipefail\n"
            f"cd '{msys_build}'\n"
            f"export PATH=\"/usr/bin:$PATH\"\n"
            f"mkdir -p '{msys_build}/bin-wrap'\n"
            f"if [ -n \"${{VCToolsInstallDir:-}}\" ]; then\n"
            f"  msvc_link=\"$(cygpath -u \"$VCToolsInstallDir\")bin/Hostx64/x64/link.exe\"\n"
            f"  if [ -f \"$msvc_link\" ]; then\n"
            f"    ln -sf \"$msvc_link\" '{msys_build}/bin-wrap/link.exe'\n"
            f"    export PATH='{msys_build}/bin-wrap':\"$PATH\"\n"
            f"  fi\n"
            f"fi\n"
            f"echo \"Using link.exe: $(which link.exe)\"\n"
            f"echo \"Using cl.exe: $(which cl.exe)\"\n"
            f"'{msys_src}/configure' --prefix='{msys_prefix}' {flags_str} --extra-cflags='-MD -O2' --extra-ldflags='/OPT:REF /OPT:ICF'\n"
            f"make -j{args.jobs}\n"
            f"make install\n"
        )
        sh_path = ws / "build_ffmpeg.sh"
        sh_path.write_text(sh_script, encoding="utf-8", newline="\n")

        cmd_script = (
            f"@echo off\r\n"
            f"call \"{vcvars}\"\r\n"
            f"if errorlevel 1 exit /b %errorlevel%\r\n"
            f"set \"MSYS2_PATH_TYPE=inherit\"\r\n"
            f"set \"CHERE_INVOKING=1\"\r\n"
            f"\"{args.msys2_bash}\" '{to_msys_path(sh_path)}'\r\n"
        )
        bat_path = ws / "run_ffmpeg_build.bat"
        bat_path.write_text(cmd_script, encoding="utf-8")
        subprocess.run(["cmd.exe", "/c", str(bat_path)], check=True)

        (out_dir / "bin").mkdir(parents=True)
        for dll_name in ("avcodec-61.dll", "avutil-59.dll"):
            src_dll = prefix / "bin" / dll_name
            if not src_dll.is_file():
                matches = sorted((prefix / "bin").glob(f"{dll_name.split('.')[0]}*.dll"))
                if not matches:
                    raise FileNotFoundError(f"Expected {dll_name} in {prefix / 'bin'}")
                src_dll = matches[0]
            shutil.copy2(src_dll, out_dir / "bin" / dll_name)
        package_id = f"ffmpeg-{DEFAULT_FFMPEG_VERSION}-hevc-lgpl-win64"
    else:
        cmd = [
            str(src_root / "configure"),
            f"--prefix={prefix}",
            *configure_flags,
            "--extra-cflags=-O2",
            "--extra-ldflags=-Wl,-rpath,__COHAVORA_ORIGIN__ -Wl,--gc-sections",
        ]
        subprocess.run(cmd, cwd=build_dir, check=True)
        config_mak = build_dir / "ffbuild" / "config.mak"
        mak_text = config_mak.read_text(encoding="utf-8")
        if "__COHAVORA_ORIGIN__" not in mak_text:
            raise RuntimeError("Expected __COHAVORA_ORIGIN__ placeholder in ffbuild/config.mak")
        # FFmpeg library.mak passes LDFLAGS through $(eval ...) before recipe execution:
        # '$$$$ORIGIN' -> eval: '$$ORIGIN' -> make: '$ORIGIN' -> sh: literal $ORIGIN.
        config_mak.write_text(mak_text.replace("__COHAVORA_ORIGIN__", "'$$$$ORIGIN'"), encoding="utf-8")
        subprocess.run(["make", f"-j{args.jobs}"], cwd=build_dir, check=True)
        subprocess.run(["make", "install"], cwd=build_dir, check=True)

        (out_dir / "lib").mkdir(parents=True)
        for so_name in ("libavcodec.so.61", "libavutil.so.59"):
            src_so = prefix / "lib" / so_name
            if not src_so.exists():
                raise FileNotFoundError(f"Expected {so_name} in {prefix / 'lib'}")
            real_so = src_so.resolve(strict=True)
            dst_so = out_dir / "lib" / so_name
            # Dereference symlink so the runtime tree contains only regular ELF files.
            shutil.copyfile(real_so, dst_so)
            subprocess.run(["strip", "--strip-unneeded", str(dst_so)], check=True)
            dst_so.chmod(0o755)
            dyn = subprocess.check_output(["readelf", "-d", str(dst_so)], text=True)
            if "[$ORIGIN]" not in dyn:
                raise RuntimeError(f"Expected RUNPATH [$ORIGIN] in {so_name}:\n{dyn}")
        package_id = f"ffmpeg-{DEFAULT_FFMPEG_VERSION}-hevc-lgpl-linux-x64"

    for hdr_root in HEADER_ROOTS:
        shutil.copytree(prefix / "include" / hdr_root, out_dir / "include" / hdr_root)

    lgpl = src_root / "COPYING.LGPLv2.1"
    if not lgpl.is_file():
        raise FileNotFoundError(f"Missing {lgpl}")
    shutil.copy2(lgpl, out_dir / "licenses" / "ffmpeg" / "COPYING.LGPLv2.1")

    files_map: dict[str, str] = {}
    for p in sorted(out_dir.rglob("*")):
        if not p.is_file() or p.parent.name == "metadata":
            continue
        rel = p.relative_to(out_dir).as_posix()
        files_map[rel] = sha256_file(p)

    profile = {
        "schema_version": 1,
        "package_id": package_id,
        "avcodec_major": 61,
        "avutil_major": 59,
        "license": "LGPL-2.1-or-later",
        "files": files_map,
    }
    (out_dir / "metadata" / "package.json").write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
    if args.profile_output is not None:
        args.profile_output.write_text(json.dumps(profile, indent=2) + "\n", encoding="utf-8")
    print(f"[DONE] Assembled minimal LGPL HEVC runtime at {out_dir}", flush=True)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        raise SystemExit(1)
