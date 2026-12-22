# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Verify and archive the binaries and symbols from a Cohavora product build."""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile, BadZipFile


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def llvm(args, name, *parameters):
    executable = name + (".exe" if os.name == "nt" else "")
    if args.llvm_bin is not None:
        executable = args.llvm_bin / executable
    return subprocess.check_output([executable, *parameters], text=True, encoding="utf-8")


def elf_build_id(args, path, require_dwarf=False):
    report = llvm(args, "llvm-readelf", "--file-header", "--notes", "--sections", "--wide", path)
    ids = re.findall(r"Build ID:\s*([0-9a-f]+)\b", report)
    if len(ids) != 1 or not re.search(r"Machine:\s+AArch64\b", report):
        raise ValueError(f"{path.name}: expected an ARM64 ELF with one GNU Build ID")
    if require_dwarf and not all(re.search(rf"\s\.{section}\s", report) for section in ("debug_info", "debug_line")):
        raise ValueError(f"{path.name}: DWARF info and line tables are required")
    return ids[0]


def verify_mapping(apk, mapping):
    content = mapping.read_bytes()
    # R8 hashes the bytes following the pg_map_hash header, excluding the header itself.
    marker = re.search(rb"^# pg_map_hash: SHA-256 ([0-9a-f]{64})\r?\n", content, re.M)
    if marker is None or hashlib.sha256(content[marker.end():]).hexdigest() != marker[1].decode():
        raise ValueError("R8 mapping content hash does not match its header")
    map_id = re.search(rb"^# pg_map_id: (\S+)", content[:marker.start()], re.M)
    dex_ids = {
        json.loads(entry)["pg-map-id"]
        for name in apk.namelist() if re.fullmatch(r"classes(?:\d+)?\.dex", name)
        for entry in re.findall(rb"~~R8(\{[^{}\x00]+\})", apk.read(name))
        if b'"pg-map-id"' in entry
    }
    if map_id is None or dex_ids != {map_id[1].decode()}:
        raise ValueError("R8 mapping ID does not match the APK DEX marker")
    return {"id": map_id[1].decode(), "body_sha256": marker[1].decode()}


def staged(path, directory, name):
    if directory is None:
        return path
    target = directory / name
    with path.open("rb") as source, target.open("xb") as output:
        shutil.copyfileobj(source, output)
    return target


def android_manifest(args, work, directory):
    apk = staged(args.apk, directory, "app.apk")
    mapping = staged(args.mapping, directory, "mapping.txt")
    libraries = []
    with ZipFile(apk) as package:
        map_details = verify_mapping(package, mapping)
        entries = [("libcohavora_kernel_jni.so", args.kernel)]
        if args.renderer is not None:
            entries.append(("libcohavora_surface_renderer.so", args.renderer))
        for name, source in entries:
            entry = f"lib/arm64-v8a/{name}"
            if package.namelist().count(entry) != 1:
                raise ValueError(f"Expected one APK entry for {entry}")
            packaged = work / name
            with package.open(entry) as data, packaged.open("xb") as extracted:
                shutil.copyfileobj(data, extracted)
            symbols = staged(source, directory, name)
            build_id = elf_build_id(args, packaged)
            if elf_build_id(args, symbols, require_dwarf=True) != build_id:
                raise ValueError(f"{name}: APK and symbol Build IDs differ")
            libraries.append({
                "apk_entry": entry, "symbols": name, "build_id": build_id,
                "binary_sha256": sha256(packaged), "symbols_sha256": sha256(symbols),
            })
    return {
        "platform": "android-arm64", "apk": "app.apk", "apk_sha256": sha256(apk),
        "r8_mapping": {"file": "mapping.txt", "sha256": sha256(mapping), **map_details},
        "libraries": libraries,
    }


def windows_manifest(args, directory):
    modules = []
    seen = set()
    for executable_source, pdb_source in args.module:
        name = executable_source.name
        pdb_name = executable_source.with_suffix(".pdb").name
        if name.lower() in seen or pdb_name.lower() in seen:
            raise ValueError(f"Duplicate archive module or PDB name: {name}")
        seen.update((name.lower(), pdb_name.lower()))
        executable = staged(executable_source, directory, name)
        pdb = staged(pdb_source, directory, pdb_name)
        pe_details = llvm(args, "llvm-readobj", "--coff-debug-directory", executable)
        pdb_details = llvm(args, "llvm-pdbutil", "dump", "-summary", pdb)
        pe_guid = re.findall(r"PDBGUID:\s*(\{[0-9a-fA-F-]+\})", pe_details)
        pe_age = re.findall(r"PDBAge:\s*(\d+)", pe_details)
        pdb_guid = re.findall(r"\bGUID:\s*(\{[0-9a-fA-F-]+\})", pdb_details)
        pdb_age = re.findall(r"\bAge:\s*(\d+)", pdb_details)
        if len(pe_guid) != 1 or len(pe_age) != 1 or pe_guid != pdb_guid or pe_age != pdb_age:
            raise ValueError(f"{name}: PE and PDB GUID/age differ or are missing")
        modules.append({
            "binary": name, "pdb": pdb_name, "guid": pe_guid[0], "age": int(pe_age[0]),
            "binary_sha256": sha256(executable), "pdb_sha256": sha256(pdb),
        })
    return {"platform": "windows", "modules": modules}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="platform", required=True)
    android = subparsers.add_parser("android")
    for name in ("apk", "mapping", "kernel"):
        android.add_argument(f"--{name}", type=Path, required=True)
    android.add_argument("--renderer", type=Path)
    windows = subparsers.add_parser("windows")
    windows.add_argument("--module", metavar=("PE", "PDB"), type=Path, nargs=2, action="append", required=True)
    for platform in (android, windows):
        platform.add_argument("--llvm-bin", type=Path)
        platform.add_argument("--output-dir", type=Path, help="Archive root. Omit to verify without saving.")
    args = parser.parse_args()

    if args.output_dir is not None:
        args.output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".symbols-", dir=args.output_dir) as path:
        work = Path(path)
        directory = None if args.output_dir is None else work / "archive"
        if directory is not None:
            directory.mkdir()
        contents = (android_manifest(args, work, directory) if args.platform == "android"
                    else windows_manifest(args, directory))
        contents["schema_version"] = 1
        fingerprint = hashlib.sha256(json.dumps(contents, sort_keys=True).encode("utf-8")).hexdigest()
        contents["archive_id"] = f"{contents['platform']}-{fingerprint}"
        manifest = json.dumps(contents, indent=2) + "\n"
        if directory is None:
            print(manifest, end="")
        else:
            (directory / "manifest.json").write_text(manifest, encoding="utf-8")
            destination = args.output_dir / contents["archive_id"]
            if destination.exists():
                raise ValueError(f"Archive already exists: {destination}")
            directory.rename(destination)
            print(destination)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, BadZipFile, subprocess.CalledProcessError) as error:
        sys.exit(f"Symbol verification failed: {error}")
