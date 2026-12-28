#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Package desktop Qt .qm translation catalogs and manifest.json for on-demand hosting."""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys

QM_MAGIC = bytes.fromhex("3cb86418caef9c95cd211cbf60a1bddd")
MAX_QM_BYTES = 4 * 1024 * 1024


def read_project_version(repo_root: Path) -> str:
    cmake_lists = repo_root / "CMakeLists.txt"
    text = cmake_lists.read_text(encoding="utf-8")
    m = re.search(r"project\s*\([^)]*VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)", text, re.S)
    if not m:
        raise ValueError(f"Could not determine project VERSION from {cmake_lists}")
    return m.group(1)


def read_qt_locale_ids(repo_root: Path) -> list[str]:
    cfg = repo_root / "build" / "i18n" / "locales.json"
    if not cfg.is_file():
        raise FileNotFoundError(f"Missing required locale manifest: {cfg}")
    data = json.loads(cfg.read_text(encoding="utf-8"))
    locales = data.get("locales")
    if not isinstance(locales, list) or not locales:
        raise ValueError(f"Invalid locales array in {cfg}")
    result: list[str] = []
    for entry in locales:
        if not isinstance(entry, dict) or not entry.get("qt_ts"):
            continue
        loc_id = str(entry["id"])
        if not re.fullmatch(r"[a-z]{2}_[A-Z]{2}", loc_id):
            raise ValueError(f"Invalid locale id in {cfg}: {loc_id!r}")
        result.append(loc_id)
    if not result:
        raise ValueError(f"No qt_ts locales found in {cfg}")
    return result


def build_bundle(repo_root: Path, qm_dir: Path, output_dir: Path) -> dict:
    version = read_project_version(repo_root)
    locale_ids = read_qt_locale_ids(repo_root)

    staged: list[tuple[str, str, bytes]] = []
    files_meta: dict[str, dict] = {}
    for loc_id in locale_ids:
        filename = f"cohavora_{loc_id}.qm"
        src = qm_dir / filename
        if not src.is_file():
            raise FileNotFoundError(f"Missing compiled catalog: {src}")
        raw = src.read_bytes()
        if len(raw) < len(QM_MAGIC) or not raw.startswith(QM_MAGIC):
            raise ValueError(f"Invalid Qt .qm magic header in {src}")
        if len(raw) > MAX_QM_BYTES:
            raise ValueError(f"Catalog exceeds {MAX_QM_BYTES} bytes limit: {src} ({len(raw)} bytes)")
        staged.append((loc_id, filename, raw))
        files_meta[loc_id] = {
            "filename": filename,
            "size": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
        }

    if output_dir.exists():
        shutil.rmtree(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    for _, filename, raw in staged:
        (output_dir / filename).write_bytes(raw)

    manifest = {
        "schema": 1,
        "app_version": version,
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "files": files_meta,
    }
    (output_dir / "manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--qm-dir",
        type=Path,
        required=True,
        help="Directory containing compiled cohavora_<locale>.qm files.",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        required=True,
        help="Destination directory for copied .qm files and manifest.json.",
    )
    args = parser.parse_args()
    repo_root = Path(__file__).resolve().parents[2]
    manifest = build_bundle(repo_root, args.qm_dir.resolve(), args.output_dir.resolve())
    print(
        f"Packaged {len(manifest['files'])} desktop .qm catalogs "
        f"(version={manifest['app_version']}) -> {args.output_dir}"
    )
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:  # pragma: no cover - CLI error boundary
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
