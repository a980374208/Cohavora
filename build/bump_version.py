#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Atomically bump Cohavora version across all 7 platform manifests."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import io
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

STRICT_SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")

CMAKE_REL = "CMakeLists.txt"
ANDROID_GRADLE_RELS: Tuple[str, ...] = (
    "android/app/build.gradle.kts",
    "android/plugin-ai-litert/build.gradle.kts",
    "android/plugin-ai-qnn/build.gradle.kts",
    "android/plugin-asr/build.gradle.kts",
    "samples/android_kernel_host/build.gradle.kts",
)
OHOS_APP_REL = "harmony/AppScope/app.json5"
EXPECTED_OHOS_BUNDLE_NAME = "com.cohavora.app"

MAX_ANDROID_VERSION_CODE = 2_100_000_000
MAX_OHOS_VERSION_CODE = 2_147_483_647

CMAKE_VERSION_RE = re.compile(r"(project\(\s*Cohavora\s+VERSION\s+)([0-9A-Za-z._-]+)")
GRADLE_VERSION_NAME_RE = re.compile(r'(\bversionName\s*=\s*")([^"]+)(")')
GRADLE_VERSION_CODE_RE = re.compile(r"(\bversionCode\s*=\s*)([0-9]+)\b")
OHOS_VERSION_NAME_RE = re.compile(r'("versionName"\s*:\s*")([^"]+)(")')
OHOS_VERSION_CODE_RE = re.compile(r'("versionCode"\s*:\s*)([0-9]+)\b')
OHOS_BUNDLE_NAME_RE = re.compile(r'"bundleName"\s*:\s*"([^"]+)"')


class BumpVersionError(RuntimeError):
    """Raised when version inspection or bumping fails validation."""


@dataclass(frozen=True)
class ManifestState:
    rel_path: str
    kind: str  # "cmake" | "android" | "ohos"
    version_name: str
    version_code: Optional[int]
    bundle_name: Optional[str] = None


@dataclass(frozen=True)
class PlannedUpdate:
    rel_path: str
    abs_path: Path
    old_version: str
    new_version: str
    old_code: Optional[int]
    new_code: Optional[int]
    updated_bytes: bytes


def parse_semver(raw: str) -> Tuple[int, int, int]:
    cleaned = raw.strip()
    if cleaned.startswith("v"):
        cleaned = cleaned[1:]
    match = STRICT_SEMVER_RE.fullmatch(cleaned)
    if not match:
        raise BumpVersionError(
            f"Invalid strict SemVer version {raw!r}; expected X.Y.Z or vX.Y.Z with no leading zeroes."
        )
    return int(match.group(1)), int(match.group(2)), int(match.group(3))


def format_semver(version: Tuple[int, int, int]) -> str:
    return f"{version[0]}.{version[1]}.{version[2]}"


def compute_target_semver(current: Tuple[int, int, int], target: str) -> Tuple[int, int, int]:
    key = target.strip().lower()
    major, minor, patch = current
    if key == "patch":
        return major, minor, patch + 1
    if key == "minor":
        return major, minor + 1, 0
    if key == "major":
        return major + 1, 0, 0
    return parse_semver(target)


def compute_ohos_version_code(target_version: Tuple[int, int, int], current_code: int) -> int:
    major, minor, patch = target_version
    if minor < 1000 and patch < 1000:
        candidate = major * 1_000_000 + minor * 1_000 + patch
        if candidate > current_code and candidate <= MAX_OHOS_VERSION_CODE:
            return candidate
    return current_code + 1


def _read_utf8_exact(path: Path, rel_path: str) -> str:
    if not path.is_file():
        raise BumpVersionError(f"Missing manifest file: {rel_path}")
    try:
        return path.read_bytes().decode("utf-8")
    except UnicodeDecodeError as exc:
        raise BumpVersionError(f"Manifest is not valid UTF-8: {rel_path}: {exc}") from exc


def _extract_single(pattern: re.Pattern[str], text: str, rel_path: str, field: str) -> re.Match[str]:
    matches = list(pattern.finditer(text))
    if len(matches) != 1:
        raise BumpVersionError(
            f"Expected exactly 1 match for {field} in {rel_path}, found {len(matches)}."
        )
    return matches[0]


def _replace_single(
    pattern: re.Pattern[str],
    repl_fn,
    text: str,
    rel_path: str,
    field: str,
) -> str:
    updated, count = pattern.subn(repl_fn, text)
    if count != 1:
        raise BumpVersionError(
            f"Expected exactly 1 replacement for {field} in {rel_path}, applied {count}."
        )
    return updated


def load_manifests(repo_root: Path) -> Tuple[List[ManifestState], Dict[str, str]]:
    states: List[ManifestState] = []
    texts: Dict[str, str] = {}

    cmake_text = _read_utf8_exact(repo_root / CMAKE_REL, CMAKE_REL)
    cmake_match = _extract_single(CMAKE_VERSION_RE, cmake_text, CMAKE_REL, "project(Cohavora VERSION ...)")
    states.append(
        ManifestState(
            rel_path=CMAKE_REL,
            kind="cmake",
            version_name=cmake_match.group(2).strip(),
            version_code=None,
        )
    )
    texts[CMAKE_REL] = cmake_text

    for rel in ANDROID_GRADLE_RELS:
        text = _read_utf8_exact(repo_root / rel, rel)
        name_match = _extract_single(GRADLE_VERSION_NAME_RE, text, rel, "versionName")
        code_match = _extract_single(GRADLE_VERSION_CODE_RE, text, rel, "versionCode")
        states.append(
            ManifestState(
                rel_path=rel,
                kind="android",
                version_name=name_match.group(2).strip(),
                version_code=int(code_match.group(2)),
            )
        )
        texts[rel] = text

    ohos_text = _read_utf8_exact(repo_root / OHOS_APP_REL, OHOS_APP_REL)
    ohos_name_match = _extract_single(OHOS_VERSION_NAME_RE, ohos_text, OHOS_APP_REL, "versionName")
    ohos_code_match = _extract_single(OHOS_VERSION_CODE_RE, ohos_text, OHOS_APP_REL, "versionCode")
    bundle_match = OHOS_BUNDLE_NAME_RE.search(ohos_text)
    states.append(
        ManifestState(
            rel_path=OHOS_APP_REL,
            kind="ohos",
            version_name=ohos_name_match.group(2).strip(),
            version_code=int(ohos_code_match.group(2)),
            bundle_name=bundle_match.group(1).strip() if bundle_match else None,
        )
    )
    texts[OHOS_APP_REL] = ohos_text

    return states, texts


def format_status_report(states: Sequence[ManifestState]) -> Tuple[str, List[str], bool]:
    lines: List[str] = ["Cohavora version manifests:"]
    warnings: List[str] = []
    versions = {s.version_name for s in states}
    android_codes = {s.version_code for s in states if s.kind == "android"}
    for state in states:
        extras: List[str] = []
        if state.version_code is not None:
            extras.append(f"versionCode={state.version_code}")
        if state.bundle_name is not None:
            extras.append(f"bundleName={state.bundle_name}")
            if state.bundle_name != EXPECTED_OHOS_BUNDLE_NAME:
                warnings.append(
                    f"[WARN] {state.rel_path} bundleName is {state.bundle_name!r} "
                    f"(expected {EXPECTED_OHOS_BUNDLE_NAME!r}); left unchanged."
                )
        extra_str = f" ({', '.join(extras)})" if extras else ""
        lines.append(f"  - {state.rel_path}: {state.version_name}{extra_str}")

    version_synced = len(versions) == 1
    android_code_synced = len(android_codes) == 1
    if version_synced:
        only_ver = next(iter(versions))
        lines.append(f"Version sync: OK ({only_ver}, {len(states)} manifests)")
    else:
        lines.append(f"Version sync: MISMATCH ({', '.join(sorted(versions))})")
    if not android_code_synced:
        warnings.append(
            f"[WARN] Android versionCode values differ across Gradle files: {sorted(c for c in android_codes if c is not None)}"
        )
    return "\n".join(lines), warnings, version_synced


def build_update_plan(
    repo_root: Path,
    target: str,
    *,
    android_version_code: Optional[int] = None,
    ohos_version_code: Optional[int] = None,
    allow_downgrade: bool = False,
    force_sync: bool = False,
) -> Tuple[List[PlannedUpdate], List[str], Tuple[str, str], Tuple[int, int], Tuple[int, int]]:
    states, texts = load_manifests(repo_root)
    warnings: List[str] = []

    versions = {s.version_name for s in states}
    versions_differ = len(versions) > 1
    if versions_differ and not force_sync:
        detail = ", ".join(f"{s.rel_path}={s.version_name}" for s in states)
        raise BumpVersionError(
            f"Manifest versions are currently out of sync ({detail}). Re-run with --force-sync to align them."
        )

    cmake_state = states[0]
    current_tuple = parse_semver(cmake_state.version_name)
    target_tuple = compute_target_semver(current_tuple, target)
    target_str = format_semver(target_tuple)

    if not allow_downgrade:
        if target_tuple < current_tuple:
            raise BumpVersionError(
                f"Target version {target_str} is lower than current {cmake_state.version_name}. "
                "Pass --allow-downgrade to override."
            )
        if target_tuple == current_tuple and not (force_sync and versions_differ):
            raise BumpVersionError(
                f"Target version {target_str} is not newer than current {cmake_state.version_name}. "
                "Pass --allow-downgrade to override."
            )

    android_states = [s for s in states if s.kind == "android"]
    current_android_codes = [s.version_code for s in android_states if s.version_code is not None]
    max_android_code = max(current_android_codes)
    new_android_code = android_version_code if android_version_code is not None else (max_android_code + 1)
    if not (1 <= new_android_code <= MAX_ANDROID_VERSION_CODE):
        raise BumpVersionError(
            f"Android versionCode {new_android_code} out of range [1, {MAX_ANDROID_VERSION_CODE}]."
        )
    if not allow_downgrade and new_android_code <= max_android_code:
        raise BumpVersionError(
            f"Android versionCode {new_android_code} must be > current max {max_android_code}. "
            "Pass --allow-downgrade to override."
        )

    ohos_state = next(s for s in states if s.kind == "ohos")
    assert ohos_state.version_code is not None
    current_ohos_code = ohos_state.version_code
    new_ohos_code = (
        ohos_version_code
        if ohos_version_code is not None
        else compute_ohos_version_code(target_tuple, current_ohos_code)
    )
    if not (1 <= new_ohos_code <= MAX_OHOS_VERSION_CODE):
        raise BumpVersionError(
            f"HarmonyOS versionCode {new_ohos_code} out of range [1, {MAX_OHOS_VERSION_CODE}]."
        )
    if not allow_downgrade and new_ohos_code <= current_ohos_code:
        raise BumpVersionError(
            f"HarmonyOS versionCode {new_ohos_code} must be > current {current_ohos_code}. "
            "Pass --allow-downgrade to override."
        )

    if ohos_state.bundle_name is not None and ohos_state.bundle_name != EXPECTED_OHOS_BUNDLE_NAME:
        warnings.append(
            f"[WARN] {ohos_state.rel_path} bundleName is {ohos_state.bundle_name!r} "
            f"(expected {EXPECTED_OHOS_BUNDLE_NAME!r}); left unchanged."
        )

    plans: List[PlannedUpdate] = []
    for state in states:
        text = texts[state.rel_path]
        if state.kind == "cmake":
            updated = _replace_single(
                CMAKE_VERSION_RE,
                lambda m: f"{m.group(1)}{target_str}",
                text,
                state.rel_path,
                "project(Cohavora VERSION ...)",
            )
            new_code: Optional[int] = None
        elif state.kind == "android":
            updated = _replace_single(
                GRADLE_VERSION_CODE_RE,
                lambda m: f"{m.group(1)}{new_android_code}",
                text,
                state.rel_path,
                "versionCode",
            )
            updated = _replace_single(
                GRADLE_VERSION_NAME_RE,
                lambda m: f"{m.group(1)}{target_str}{m.group(3)}",
                updated,
                state.rel_path,
                "versionName",
            )
            new_code = new_android_code
        else:
            updated = _replace_single(
                OHOS_VERSION_CODE_RE,
                lambda m: f"{m.group(1)}{new_ohos_code}",
                text,
                state.rel_path,
                "versionCode",
            )
            updated = _replace_single(
                OHOS_VERSION_NAME_RE,
                lambda m: f"{m.group(1)}{target_str}{m.group(3)}",
                updated,
                state.rel_path,
                "versionName",
            )
            new_code = new_ohos_code

        plans.append(
            PlannedUpdate(
                rel_path=state.rel_path,
                abs_path=repo_root / state.rel_path,
                old_version=state.version_name,
                new_version=target_str,
                old_code=state.version_code,
                new_code=new_code,
                updated_bytes=updated.encode("utf-8"),
            )
        )

    return (
        plans,
        warnings,
        (cmake_state.version_name, target_str),
        (max_android_code, new_android_code),
        (current_ohos_code, new_ohos_code),
    )


def apply_plan(plans: Sequence[PlannedUpdate]) -> None:
    for plan in plans:
        plan.abs_path.write_bytes(plan.updated_bytes)


def run_version_sync_check(repo_root: Path) -> None:
    checker = repo_root / "build" / "checks" / "verify_client_contracts.py"
    if not checker.is_file():
        raise BumpVersionError(f"Missing contract check script: {checker}")
    result = subprocess.run(
        [sys.executable, "-B", str(checker), "--check", "version-sync"],
        cwd=str(repo_root),
        check=False,
        text=True,
        capture_output=True,
    )
    if result.stdout.strip():
        print(result.stdout.strip())
    if result.returncode != 0:
        if result.stderr.strip():
            print(result.stderr.strip(), file=sys.stderr)
        raise BumpVersionError(f"version-sync verification failed with exit code {result.returncode}.")


class BumpVersionSelfTest(unittest.TestCase):
    def _create_fixture(
        self,
        root: Path,
        *,
        version: str = "1.0.1",
        android_code: int = 2,
        ohos_code: int = 1000001,
        ohos_bundle: str = EXPECTED_OHOS_BUNDLE_NAME,
        override_versions: Optional[Dict[str, str]] = None,
    ) -> None:
        overrides = override_versions or {}

        def write(rel: str, content: str) -> None:
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(content.encode("utf-8"))

        # Mix CRLF and LF to verify original line endings are strictly preserved.
        write(
            CMAKE_REL,
            f"cmake_minimum_required(VERSION 3.28)\r\n"
            f"project(Cohavora VERSION {overrides.get(CMAKE_REL, version)}\r\n"
            f'    DESCRIPTION "Cohavora"\r\n'
            f"    LANGUAGES C CXX)\r\n",
        )
        for idx, rel in enumerate(ANDROID_GRADLE_RELS):
            nl = "\r\n" if idx % 2 == 0 else "\n"
            ver = overrides.get(rel, version)
            write(
                rel,
                f"android {{{nl}"
                f"    defaultConfig {{{nl}"
                f"        versionCode = {android_code}{nl}"
                f'        versionName = "{ver}"{nl}'
                f"    }}{nl}"
                f"}}{nl}",
            )
        write(
            OHOS_APP_REL,
            "{\r\n"
            '  "app": {\r\n'
            f'    "bundleName": "{ohos_bundle}",\r\n'
            '    "vendor": "cohavora",\r\n'
            f'    "versionCode": {ohos_code},\r\n'
            f'    "versionName": "{overrides.get(OHOS_APP_REL, version)}"\r\n'
            "  }\r\n"
            "}\r\n",
        )

    def test_patch_preserves_line_endings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            plans, warnings, ver_chg, and_chg, ohos_chg = build_update_plan(root, "patch")
            self.assertEqual(warnings, [])
            self.assertEqual(ver_chg, ("1.0.1", "1.0.2"))
            self.assertEqual(and_chg, (2, 3))
            self.assertEqual(ohos_chg, (1000001, 1000002))
            apply_plan(plans)

            cmake_raw = (root / CMAKE_REL).read_bytes()
            self.assertIn(b"VERSION 1.0.2\r\n", cmake_raw)
            app_raw = (root / "android/app/build.gradle.kts").read_bytes()
            self.assertIn(b'versionCode = 3\r\n        versionName = "1.0.2"\r\n', app_raw)
            litert_raw = (root / "android/plugin-ai-litert/build.gradle.kts").read_bytes()
            self.assertNotIn(b"\r\n", litert_raw)
            self.assertIn(b'versionCode = 3\n        versionName = "1.0.2"\n', litert_raw)
            ohos_raw = (root / OHOS_APP_REL).read_bytes()
            self.assertIn(b'"versionCode": 1000002,\r\n    "versionName": "1.0.2"\r\n', ohos_raw)

    def test_minor_and_major_ohos_formula(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            plans, _, ver_chg, and_chg, ohos_chg = build_update_plan(root, "minor")
            self.assertEqual(ver_chg, ("1.0.1", "1.1.0"))
            self.assertEqual(and_chg, (2, 3))
            self.assertEqual(ohos_chg, (1000001, 1001000))
            apply_plan(plans)

            plans, _, ver_chg, and_chg, ohos_chg = build_update_plan(root, "major")
            self.assertEqual(ver_chg, ("1.1.0", "2.0.0"))
            self.assertEqual(and_chg, (3, 4))
            self.assertEqual(ohos_chg, (1001000, 2000000))

    def test_explicit_v_prefix_and_code_overrides(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            plans, _, ver_chg, and_chg, ohos_chg = build_update_plan(
                root,
                "v1.2.3",
                android_version_code=10,
                ohos_version_code=1002099,
            )
            self.assertEqual(ver_chg, ("1.0.1", "1.2.3"))
            self.assertEqual(and_chg, (2, 10))
            self.assertEqual(ohos_chg, (1000001, 1002099))
            apply_plan(plans)
            self.assertIn(b"VERSION 1.2.3\r\n", (root / CMAKE_REL).read_bytes())
            self.assertIn(b"versionCode = 10", (root / "android/app/build.gradle.kts").read_bytes())
            self.assertIn(b'"versionCode": 1002099', (root / OHOS_APP_REL).read_bytes())

    def test_invalid_semver_and_downgrade_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            for bad in ("1.0", "01.0.0", "1.0.0-beta", "v1.0.1+build", ""):
                with self.assertRaises(BumpVersionError, msg=bad):
                    build_update_plan(root, bad)
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "1.0.1")
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "1.0.0")
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "1.0.2", android_version_code=2)
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "1.0.2", ohos_version_code=1000001)

            plans, _, ver_chg, and_chg, ohos_chg = build_update_plan(
                root,
                "1.0.0",
                android_version_code=1,
                ohos_version_code=1000000,
                allow_downgrade=True,
            )
            self.assertEqual(ver_chg, ("1.0.1", "1.0.0"))
            self.assertEqual(and_chg, (2, 1))
            self.assertEqual(ohos_chg, (1000001, 1000000))
            apply_plan(plans)

    def test_dry_run_makes_no_writes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            before = {
                rel: (root / rel).read_bytes()
                for rel in (CMAKE_REL, *ANDROID_GRADLE_RELS, OHOS_APP_REL)
            }
            out = io.StringIO()
            old_stdout = sys.stdout
            try:
                sys.stdout = out
                rc = main(["--repo-root", str(root), "patch", "--dry-run"])
            finally:
                sys.stdout = old_stdout
            self.assertEqual(rc, 0)
            self.assertIn("DRY-RUN", out.getvalue())
            for rel, raw in before.items():
                self.assertEqual((root / rel).read_bytes(), raw)

    def test_out_of_sync_requires_force_sync(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root, override_versions={OHOS_APP_REL: "0.9.9"})
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "1.0.2")
            plans, _, ver_chg, _, _ = build_update_plan(root, "1.0.2", force_sync=True)
            self.assertEqual(ver_chg, ("1.0.1", "1.0.2"))
            apply_plan(plans)
            states, _ = load_manifests(root)
            self.assertEqual({s.version_name for s in states}, {"1.0.2"})

    def test_ohos_bundle_name_warn_only(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root, ohos_bundle="com.cohavora.ohos")
            plans, warnings, _, _, _ = build_update_plan(root, "patch")
            self.assertEqual(len(warnings), 1)
            self.assertIn("com.cohavora.ohos", warnings[0])
            apply_plan(plans)
            ohos_text = (root / OHOS_APP_REL).read_text(encoding="utf-8")
            self.assertIn('"bundleName": "com.cohavora.ohos"', ohos_text)
            self.assertIn('"versionName": "1.0.2"', ohos_text)

    def test_missing_or_duplicate_field_writes_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            cmake_before = (root / CMAKE_REL).read_bytes()
            asr_path = root / "android/plugin-asr/build.gradle.kts"
            asr_path.unlink()
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "patch")
            self.assertEqual((root / CMAKE_REL).read_bytes(), cmake_before)

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._create_fixture(root)
            cmake_before = (root / CMAKE_REL).read_bytes()
            app_path = root / "android/app/build.gradle.kts"
            app_path.write_bytes(
                app_path.read_bytes() + b'\n// duplicate\nversionName = "1.0.1"\n'
            )
            with self.assertRaises(BumpVersionError):
                build_update_plan(root, "patch")
            self.assertEqual((root / CMAKE_REL).read_bytes(), cmake_before)


def run_selftest() -> int:
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(BumpVersionSelfTest)
    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)
    return 0 if result.wasSuccessful() else 1


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Atomically bump Cohavora version across CMake, Android (5 Gradle files), and HarmonyOS."
    )
    parser.add_argument(
        "target",
        nargs="?",
        help="Target bump ('patch', 'minor', 'major') or explicit strict SemVer ('X.Y.Z' / 'vX.Y.Z').",
    )
    parser.add_argument("--show", action="store_true", help="Print current versions across all 7 manifests and exit.")
    parser.add_argument("--dry-run", action="store_true", help="Preview changes without modifying files.")
    parser.add_argument(
        "--android-version-code",
        type=int,
        default=None,
        help="Explicit Android versionCode for all 5 Gradle manifests.",
    )
    parser.add_argument(
        "--ohos-version-code",
        type=int,
        default=None,
        help="Explicit HarmonyOS versionCode for harmony/AppScope/app.json5.",
    )
    parser.add_argument(
        "--allow-downgrade",
        action="store_true",
        help="Allow target version or versionCode less than or equal to current values.",
    )
    parser.add_argument(
        "--force-sync",
        action="store_true",
        help="Allow syncing manifests even if their current versionName values differ.",
    )
    parser.add_argument(
        "--skip-verify",
        action="store_true",
        help="Skip running build/checks/verify_client_contracts.py --check version-sync after writing.",
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=None,
        help="Repository root path (defaults to parent of build/).",
    )
    parser.add_argument("--selftest", action="store_true", help="Run built-in offline unit tests.")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    if args.selftest:
        return run_selftest()

    repo_root = (args.repo_root.resolve() if args.repo_root else Path(__file__).resolve().parents[1])

    try:
        if args.show:
            states, _ = load_manifests(repo_root)
            report, warnings, synced = format_status_report(states)
            print(report)
            for warning in warnings:
                print(warning, file=sys.stderr)
            return 0 if synced else 1

        if not args.target:
            raise BumpVersionError("Missing target version ('patch', 'minor', 'major', or 'X.Y.Z'). Use --show or --selftest.")

        plans, warnings, (old_ver, new_ver), (old_and_code, new_and_code), (old_ohos_code, new_ohos_code) = (
            build_update_plan(
                repo_root,
                args.target,
                android_version_code=args.android_version_code,
                ohos_version_code=args.ohos_version_code,
                allow_downgrade=args.allow_downgrade,
                force_sync=args.force_sync,
            )
        )

        mode_label = "DRY-RUN" if args.dry_run else "UPDATED"
        print(f"[{mode_label}] version: {old_ver} -> {new_ver}")
        print(f"[{mode_label}] android versionCode: {old_and_code} -> {new_and_code}")
        print(f"[{mode_label}] harmony versionCode: {old_ohos_code} -> {new_ohos_code}")
        for plan in plans:
            code_note = (
                f", versionCode {plan.old_code} -> {plan.new_code}"
                if plan.old_code is not None and plan.new_code is not None
                else ""
            )
            print(f"  - {plan.rel_path}: {plan.old_version} -> {plan.new_version}{code_note}")
        for warning in warnings:
            print(warning, file=sys.stderr)

        if args.dry_run:
            return 0

        apply_plan(plans)
        if not args.skip_verify:
            run_version_sync_check(repo_root)

        print()
        print("Next steps (not executed automatically):")
        print(f'  git add -- {" ".join(p.rel_path for p in plans)}')
        print(f'  git commit -m "chore(release): bump version to {new_ver} across all 7 platform manifests"')
        print(f"  git branch release/{new_ver} && git push -u origin release/{new_ver}")
        print(f'  git tag -a v{new_ver} release/{new_ver} -m "Cohavora v{new_ver}"')
        return 0
    except BumpVersionError as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
