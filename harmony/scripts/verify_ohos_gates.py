#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Fail-closed static gates for HarmonyOS ArkTS architecture, MVD, strict typing, and i18n."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Dict, List, Set, Tuple


MODULE_PREFIXES = ("entry", "core_", "feature_")

FORBIDDEN_FALLBACK_PATTERNS = [
    re.compile(r"\barkts[-_ ]fallback\b", re.IGNORECASE),
    re.compile(r"\bFallbackSessionLifecycle\b"),
    re.compile(r"\bFallbackMediaIntent\b"),
    re.compile(r"\bArkTsSessionLifecycle\b"),
    re.compile(r"\bArkTsMediaIntent\b"),
    re.compile(r"\bcreateNoopKernel\b"),
    re.compile(r"\bMockMeetingRoomEngine\b"),
    re.compile(r"\bSessionLifecycleStub\b"),
    re.compile(r"\bMediaIntentStub\b"),
]

FORBIDDEN_FOREACH_PATTERN = re.compile(r"(?<![A-Za-z0-9_.])ForEach\s*\(")

DEPRECATED_OHOS_API_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    ("AudioRoutingManager.setCommunicationDevice", re.compile(r"\bsetCommunicationDevice\b")),
    ("CommunicationDeviceType", re.compile(r"\bCommunicationDeviceType\b")),
    ("standalone deprecated getContext()", re.compile(r"(?<![A-Za-z0-9_.])getContext\s*\(")),
    ("deprecated componentSnapshot.get()", re.compile(r"\bcomponentSnapshot\.get\s*\(")),
    ("deprecated VoIPExtensionAbility", re.compile(r"\bVoIPExtensionAbility\b")),
    ("deprecated sync asset API", re.compile(r"\basset\.(?:addSync|querySync|removeSync|updateSync)\s*\(")),
]

FORBIDDEN_AUTH_POLICY_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    ("hardcoded business/HTTP status code", re.compile(r"\b(?:150[1-7]|100004|100010|401)\b")),
    ("hardcoded idempotent route path", re.compile(r"['\"]/(?:meeting|user|directory|contact|call)/[a-z_]+['\"]")),
]

STRICT_ARKTS_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    ("any type annotation", re.compile(r":\s*any\b")),
    ("'as any' cast", re.compile(r"\bas\s+any\b")),
    ("unknown type annotation", re.compile(r":\s*unknown\b")),
    ("'as unknown' cast", re.compile(r"\bas\s+unknown\b")),
    ("index signature", re.compile(r"\[\s*[A-Za-z_][A-Za-z0-9_]*\s*:\s*string\s*\]\s*:")),
    ("object spread", re.compile(r"\{\s*\.\.\.")),
]

CJK_HAN_PATTERN = re.compile(r"[\u4e00-\u9fff]")
LANG_BRANCH_COND_PATTERN = re.compile(
    r"(?:AppStrings\.currentLanguageCode\s*\(\s*\)|appLangCode\s*===|\bisZh\b|\bisEn\b)"
)
LANG_PICKER_EXEMPT_PATTERN = re.compile(
    r"(?:code\s*:\s*['\"]zh['\"]|['\"]中文['\"]\s*[,;}]|['\"]简体中文['\"])"
)

INLINE_ZH_EXEMPT_FILES: Set[str] = {
    "AppStrings.ets",
    "SettingsSearchIndex.ets",
    "AiProviderPresets.ets",
}

WAVE3B_DEFAULT_STRING_BLOCKS: Dict[str, Tuple[str, ...]] = {
    "VideoEffectsSheet.ets": ("defaultVideoEffectsSheetStrings",),
    "MediaEffectsSettingsSection.ets": ("defaultMediaEffectsSettingsStrings",),
    "PollOptionRowDelegate.ets": ("DEFAULT_POLL_UI_STRINGS",),
    "DanmakuStageOverlay.ets": ("DEFAULT_DANMAKU_STRINGS",),
}

# All legacy inline-Chinese language branches have been migrated to AppStrings / *Strings.ets.
PENDING_INLINE_ZH_CEILINGS: Dict[str, int] = {}

A11Y_GOVERNED_FILES: Tuple[str, ...] = (
    "entry/src/main/ets/pages/Index.ets",
    "feature_home/src/main/ets/HomeScreen.ets",
    "feature_meeting/src/main/ets/MeetingScreen.ets",
    "feature_contacts/src/main/ets/ContactsScreen.ets",
    "feature_settings/src/main/ets/SettingsScreen.ets",
    "feature_auth/src/main/ets/LoginScreen.ets",
    "feature_share/src/main/ets/ShareScreen.ets",
    "core_designsystem/src/main/ets/CopilotChatPanel.ets",
    "feature_whiteboard/src/main/ets/WhiteboardScreen.ets",
    "core_designsystem/src/main/ets/CohavoraComponents.ets",
    "core_designsystem/src/main/ets/CohavoraNavigationRail.ets",
)

# All governed interactive/symbol icons satisfy accessibility labeling requirements.
PENDING_A11Y_CEILINGS: Dict[str, int] = {}


def strip_comments_and_strings_for_code_scan(source: str) -> str:
    """Remove // and /* */ comments while preserving line numbers."""
    out: List[str] = []
    i = 0
    n = len(source)
    in_single = False
    in_double = False
    in_backtick = False
    while i < n:
        ch = source[i]
        nxt = source[i + 1] if i + 1 < n else ""
        if in_single:
            out.append("\n" if ch == "\n" else " ")
            if ch == "\\" and i + 1 < n:
                out.append(" ")
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
        elif in_double:
            out.append("\n" if ch == "\n" else " ")
            if ch == "\\" and i + 1 < n:
                out.append(" ")
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
        elif in_backtick:
            out.append("\n" if ch == "\n" else " ")
            if ch == "\\" and i + 1 < n:
                out.append(" ")
                i += 2
                continue
            if ch == "`":
                in_backtick = False
            i += 1
        elif ch == "/" and nxt == "/":
            while i < n and source[i] != "\n":
                out.append(" ")
                i += 1
        elif ch == "/" and nxt == "*":
            out.append("  ")
            i += 2
            while i < n and not (source[i] == "*" and i + 1 < n and source[i + 1] == "/"):
                out.append("\n" if source[i] == "\n" else " ")
                i += 1
            if i < n:
                out.append("  ")
                i += 2
        elif ch == "'":
            in_single = True
            out.append("'")
            i += 1
        elif ch == '"':
            in_double = True
            out.append('"')
            i += 1
        elif ch == "`":
            in_backtick = True
            out.append("`")
            i += 1
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def find_module_dirs(ohos_root: Path) -> List[Path]:
    modules: List[Path] = []
    for child in sorted(ohos_root.iterdir()):
        if child.is_dir() and (child.name == "entry" or child.name.startswith("core_") or child.name.startswith("feature_")):
            modules.append(child)
    return modules


def collect_ets_files(module_dir: Path) -> List[Path]:
    src_root = module_dir / "src" / "main" / "ets"
    if not src_root.is_dir():
        return []
    return sorted(src_root.rglob("*.ets"))


def check_i18n_resources(ohos_root: Path, modules: List[Path], errors: List[str]) -> None:
    targets = [ohos_root / "AppScope"] + modules
    for mod in targets:
        base_file = mod / "src" / "main" / "resources" / "base" / "element" / "string.json"
        if mod.name == "AppScope":
            base_file = mod / "resources" / "base" / "element" / "string.json"
        zh_file = (mod / "resources" if mod.name == "AppScope" else mod / "src" / "main" / "resources") / "zh_CN" / "element" / "string.json"
        en_file = (mod / "resources" if mod.name == "AppScope" else mod / "src" / "main" / "resources") / "en_US" / "element" / "string.json"

        present: Dict[str, Path] = {}
        for label, path in [("base", base_file), ("zh_CN", zh_file), ("en_US", en_file)]:
            if path.is_file():
                present[label] = path

        if len(present) >= 2:
            keys_by_locale: Dict[str, Set[str]] = {}
            for label, path in present.items():
                data = json.loads(path.read_text(encoding="utf-8"))
                keys_by_locale[label] = {str(entry["name"]) for entry in data.get("string", [])}
            all_keys = set().union(*keys_by_locale.values())
            for label, keys in keys_by_locale.items():
                missing = sorted(all_keys - keys)
                if missing:
                    errors.append(
                        f"[i18n-parity] {present[label]} is missing keys present in peer locales: {', '.join(missing)}"
                    )

    app_strings = ohos_root / "core_model" / "src" / "main" / "ets" / "AppStrings.ets"
    if app_strings.is_file():
        text = app_strings.read_text(encoding="utf-8")
        reg_entries = re.findall(r"reg\(\s*'([^']+)'\s*,\s*'([^']*)'\s*,\s*'([^']*)'\s*\)", text)
        zh_keys = set(re.findall(r"ZH_STRINGS\.set\(\s*'([^']+)'", text))
        en_keys = set(re.findall(r"EN_STRINGS\.set\(\s*'([^']+)'", text))
        for k, zh_val, en_val in reg_entries:
            if zh_val.strip():
                zh_keys.add(k)
            if en_val.strip():
                en_keys.add(k)
        if not zh_keys or not en_keys:
            errors.append(f"[i18n-parity] {app_strings} must populate both ZH_STRINGS and EN_STRINGS.")
        else:
            missing_en = sorted(zh_keys - en_keys)
            missing_zh = sorted(en_keys - zh_keys)
            if missing_en:
                errors.append(f"[i18n-parity] AppStrings.ets missing EN keys: {', '.join(missing_en)}")
            if missing_zh:
                errors.append(f"[i18n-parity] AppStrings.ets missing ZH keys: {', '.join(missing_zh)}")


def extract_cpp_napi_exports(repo_root: Path) -> Set[str]:
    napi_dir = repo_root / "src" / "kernel_ohos_napi"
    exports: Set[str] = set()
    if not napi_dir.is_dir():
        return exports
    method_re = re.compile(r'\bMakeMethod\s*\(\s*"([A-Za-z_][A-Za-z0-9_]*)"')
    for cpp_file in sorted(napi_dir.glob("*.cpp")):
        raw_text = cpp_file.read_text(encoding="utf-8")
        no_comments = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", raw_text, flags=re.S))
        for m in method_re.finditer(no_comments):
            exports.add(m.group(1))
    return exports


def extract_dts_napi_methods(dts_path: Path) -> Set[str]:
    text = dts_path.read_text(encoding="utf-8")
    no_comments = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", text, flags=re.S))
    anchor = re.search(r"export\s+interface\s+CohavoraOhosNapiModule\s*\{", no_comments)
    if not anchor:
        return set()
    methods: Set[str] = set()
    brace_depth = 1
    paren_depth = 0
    pos = anchor.end()
    line_start = pos
    line_brace = brace_depth
    line_paren = paren_depth
    n = len(no_comments)
    while pos < n and brace_depth > 0:
        ch = no_comments[pos]
        if ch == "\n":
            line = no_comments[line_start:pos]
            if line_brace == 1 and line_paren == 0:
                m = re.match(r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:\(|:)", line)
                if m:
                    methods.add(m.group(1))
            line_start = pos + 1
            line_brace = brace_depth
            line_paren = paren_depth
        elif ch == "{":
            brace_depth += 1
        elif ch == "}":
            brace_depth -= 1
            if brace_depth == 0:
                break
        elif ch == "(":
            paren_depth += 1
        elif ch == ")":
            paren_depth = max(0, paren_depth - 1)
        pos += 1
    return methods


def check_napi_dts_parity(ohos_root: Path, errors: List[str]) -> None:
    repo_root = ohos_root.parent
    dts_path = ohos_root / "core_kernel" / "src" / "main" / "cpp" / "types" / "libcohavora_ohos_napi" / "index.d.ts"
    if not dts_path.is_file():
        errors.append(f"[napi-dts-parity] Missing NAPI declaration file: {dts_path}")
        return
    cpp_exports = extract_cpp_napi_exports(repo_root)
    dts_methods = extract_dts_napi_methods(dts_path)
    missing_in_dts = sorted(cpp_exports - dts_methods)
    extra_in_dts = sorted(dts_methods - cpp_exports)
    if missing_in_dts:
        errors.append(f"[napi-dts-parity] C++ NAPI exports missing from index.d.ts: {', '.join(missing_in_dts)}")
    if extra_in_dts:
        errors.append(f"[napi-dts-parity] index.d.ts declares symbols not exported by C++ NAPI: {', '.join(extra_in_dts)}")


def check_auth_request_policy(ohos_root: Path, errors: List[str]) -> None:
    policy_path = ohos_root / "core_network" / "src" / "main" / "ets" / "AuthRequestPolicy.ets"
    if not policy_path.is_file():
        errors.append(f"[auth-policy-single-source] Missing {policy_path}")
        return
    raw = policy_path.read_text(encoding="utf-8")
    no_comments = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", raw, flags=re.S))
    for label, pattern in FORBIDDEN_AUTH_POLICY_PATTERNS:
        for line_no, line in enumerate(no_comments.splitlines(), start=1):
            if pattern.search(line):
                errors.append(f"[auth-policy-single-source] AuthRequestPolicy.ets:{line_no}: {label}")


def check_sdk_version_parity(ohos_root: Path, errors: List[str]) -> None:
    profile_path = ohos_root / "build-profile.json5"
    if not profile_path.is_file():
        errors.append(f"[sdk-version-parity] Missing {profile_path}")
        return
    raw_profile = profile_path.read_text(encoding="utf-8")
    cleaned_profile = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", raw_profile, flags=re.S))
    cleaned_profile = re.sub(r",\s*([}\]])", r"\1", cleaned_profile)
    try:
        profile_data = json.loads(cleaned_profile)
    except json.JSONDecodeError as exc:
        errors.append(f"[sdk-version-parity] Failed to parse {profile_path}: {exc}")
        return

    products = profile_data.get("app", {}).get("products", [])
    if not products:
        errors.append("[sdk-version-parity] harmony/build-profile.json5 app.products is empty")
        return

    agents_md = ohos_root.parent / "AGENTS.md"
    documented_sdk = ""
    if agents_md.is_file():
        agents_text = agents_md.read_text(encoding="utf-8")
        m = re.search(
            r"harmony/build-profile\.json5[^\n]*?compatibleSdkVersion[^\n]*?targetSdkVersion[^\n]*?当前均为\s*`([^`]+)`",
            agents_text,
        )
        if m:
            documented_sdk = m.group(1).strip()
        elif not re.search(
            r"harmony/build-profile\.json5[^\n]*?compatibleSdkVersion[^\n]*?targetSdkVersion[^\n]*?为准",
            agents_text,
        ):
            errors.append(
                "[sdk-version-parity] AGENTS.md missing explicit compatibleSdkVersion/targetSdkVersion baseline declaration"
            )

    for idx, prod in enumerate(products):
        prod_name = str(prod.get("name", f"product[{idx}]"))
        compat_ver = str(prod.get("compatibleSdkVersion", "")).strip()
        target_ver = str(prod.get("targetSdkVersion", "")).strip()
        if not compat_ver or not target_ver:
            errors.append(
                f"[sdk-version-parity] harmony/build-profile.json5 product '{prod_name}' must define both compatibleSdkVersion and targetSdkVersion"
            )
            continue
        if compat_ver != target_ver:
            errors.append(
                f"[sdk-version-parity] harmony/build-profile.json5 product '{prod_name}' mismatch: compatibleSdkVersion='{compat_ver}' vs targetSdkVersion='{target_ver}'"
            )
        if documented_sdk and compat_ver != documented_sdk:
            errors.append(
                f"[sdk-version-parity] AGENTS.md baseline '{documented_sdk}' != harmony/build-profile.json5 product '{prod_name}' ('{compat_ver}')"
            )


def strip_comments_preserving_strings(source: str) -> str:
    """Remove // and /* */ comments while preserving string literals and line numbers."""
    out: List[str] = []
    i = 0
    n = len(source)
    in_single = False
    in_double = False
    in_backtick = False
    while i < n:
        ch = source[i]
        nxt = source[i + 1] if i + 1 < n else ""
        if in_single:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(nxt)
                i += 2
                continue
            if ch == "'":
                in_single = False
            i += 1
        elif in_double:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(nxt)
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
        elif in_backtick:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(nxt)
                i += 2
                continue
            if ch == "`":
                in_backtick = False
            i += 1
        elif ch == "/" and nxt == "/":
            while i < n and source[i] != "\n":
                out.append(" ")
                i += 1
        elif ch == "/" and nxt == "*":
            out.append("  ")
            i += 2
            while i < n and not (source[i] == "*" and i + 1 < n and source[i + 1] == "/"):
                out.append("\n" if source[i] == "\n" else " ")
                i += 1
            if i < n:
                out.append("  ")
                i += 2
        elif ch == "'":
            in_single = True
            out.append(ch)
            i += 1
        elif ch == '"':
            in_double = True
            out.append(ch)
            i += 1
        elif ch == "`":
            in_backtick = True
            out.append(ch)
            i += 1
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def find_matching_brace_line(lines: List[str], start_idx: int, start_col: int = 0) -> int:
    depth = 0
    started = False
    for idx in range(start_idx, len(lines)):
        segment = lines[idx][start_col:] if idx == start_idx else lines[idx]
        for ch in segment:
            if ch == "{":
                depth += 1
                started = True
            elif ch == "}":
                depth -= 1
                if started and depth <= 0:
                    return idx
    return min(len(lines) - 1, start_idx + 20)


def collect_wave3b_exempt_lines(file_name: str, lines: List[str]) -> Set[int]:
    symbols = WAVE3B_DEFAULT_STRING_BLOCKS.get(file_name)
    if not symbols:
        return set()
    exempt: Set[int] = set()
    for idx, line in enumerate(lines):
        if any(sym in line for sym in symbols) and "{" in line:
            end_idx = find_matching_brace_line(lines, idx)
            for k in range(idx, end_idx + 1):
                exempt.add(k)
    return exempt


def check_inline_zh_branches(
    ohos_root: Path,
    modules: List[Path],
    strict: bool,
    errors: List[str],
    warnings: List[str],
) -> None:
    for mod in modules:
        for ets_file in collect_ets_files(mod):
            file_name = ets_file.name
            if file_name.endswith("Strings.ets") or file_name in INLINE_ZH_EXEMPT_FILES:
                continue
            rel = ets_file.relative_to(ohos_root).as_posix()
            raw = ets_file.read_text(encoding="utf-8")
            no_comments = strip_comments_preserving_strings(raw)
            lines = no_comments.splitlines()
            exempt_lines = collect_wave3b_exempt_lines(file_name, lines)
            hit_lines: List[int] = []
            for idx, line in enumerate(lines):
                if idx in exempt_lines:
                    continue
                if LANG_BRANCH_COND_PATTERN.search(line):
                    window = "\n".join(lines[idx : min(len(lines), idx + 3)])
                    if CJK_HAN_PATTERN.search(window) and not LANG_PICKER_EXEMPT_PATTERN.search(window):
                        hit_lines.append(idx + 1)
            if not hit_lines:
                continue
            ceiling = PENDING_INLINE_ZH_CEILINGS.get(rel)
            if not strict and ceiling is not None and len(hit_lines) <= ceiling:
                warnings.append(
                    f"[no-inline-zh-branch][pending-cleanup] {rel}: {len(hit_lines)}/{ceiling} line(s) "
                    f"(first: {hit_lines[:5]})"
                )
            else:
                errors.append(
                    f"[no-inline-zh-branch] {rel}: {len(hit_lines)} inline-Chinese language branch(es) "
                    f"at lines {hit_lines[:10]}; move literals to AppStrings or *Strings.ets"
                )


def check_interactive_icon_a11y(
    ohos_root: Path,
    strict: bool,
    errors: List[str],
    warnings: List[str],
) -> None:
    for rel in A11Y_GOVERNED_FILES:
        ets_file = ohos_root / rel
        if not ets_file.is_file():
            continue
        raw = ets_file.read_text(encoding="utf-8")
        no_comments = strip_comments_preserving_strings(raw)
        lines = no_comments.splitlines()
        hits: List[Tuple[int, str]] = []
        for idx, line in enumerate(lines):
            # 1. Empty Button() without a Text() child
            btn_match = re.search(r"(?<![A-Za-z0-9_.])Button\s*\(\s*(?:\{[^}]*\})?\s*\)\s*\{", line)
            if btn_match:
                end_idx = find_matching_brace_line(lines, idx, start_col=btn_match.end() - 1)
                body = "\n".join(lines[idx : end_idx + 1])
                mods = "\n".join(lines[end_idx : min(len(lines), end_idx + 20)])
                if (
                    not re.search(r"\bText\s*\(", body)
                    and ".accessibilityText(" not in mods
                    and ".accessibilityLevel('no')" not in mods
                    and '.accessibilityLevel("no")' not in mods
                ):
                    hits.append((idx + 1, "empty Button()"))
            # 2. SymbolGlyph without accessibilityText or decorative accessibilityLevel('no')
            if re.search(r"(?<![A-Za-z0-9_.])SymbolGlyph\s*\(", line):
                mods = "\n".join(lines[idx : min(len(lines), idx + 20)])
                if (
                    ".accessibilityText(" not in mods
                    and ".accessibilityLevel('no')" not in mods
                    and '.accessibilityLevel("no")' not in mods
                ):
                    hits.append((idx + 1, "SymbolGlyph"))
            # 3. Clickable Image with .onClick() missing accessibilityText
            if re.search(r"(?<![A-Za-z0-9_.])Image\s*\(", line):
                mods = "\n".join(lines[idx : min(len(lines), idx + 20)])
                if (
                    ".onClick(" in mods
                    and ".accessibilityText(" not in mods
                    and ".accessibilityLevel('no')" not in mods
                    and '.accessibilityLevel("no")' not in mods
                ):
                    hits.append((idx + 1, "clickable Image"))
        if not hits:
            continue
        ceiling = PENDING_A11Y_CEILINGS.get(rel)
        if not strict and ceiling is not None and len(hits) <= ceiling:
            warnings.append(
                f"[a11y-interactive-icon][pending-cleanup] {rel}: {len(hits)}/{ceiling} item(s) ({hits})"
            )
        else:
            formatted = ", ".join(f"L{ln}:{kind}" for ln, kind in hits[:10])
            errors.append(
                f"[a11y-interactive-icon] {rel}: missing .accessibilityText(...) / .accessibilityLevel('no') at {formatted}"
            )


def check_strings_bilingual_integrity(ohos_root: Path, modules: List[Path], errors: List[str]) -> None:
    """Scan *Strings.ets files to block Chinese-only hardcoded returns and empty bilingual table entries."""
    lang_guard_re = re.compile(
        r"\b(?:isEn|isZh|currentLanguageCode|langCode|AppStrings|tr|fmt|ZH|EN)\b|_ZH\b|_EN\b"
    )
    table_call_re = re.compile(
        r"\b(?:reg|add[A-Za-z0-9_]*Str)\s*\(\s*['\"]([^'\"]+)['\"]\s*,\s*(['\"`])(.*?)\2\s*,\s*(['\"`])(.*?)\4\s*\)",
        re.DOTALL,
    )
    method_header_re = re.compile(
        r"\bpublic\s+static\s+([A-Za-z_][A-Za-z0-9_]*)\s*\([^)]*\)\s*:\s*string\s*\{"
    )
    for mod in modules:
        for ets_file in collect_ets_files(mod):
            if not ets_file.name.endswith("Strings.ets") or ets_file.name == "AppStrings.ets":
                continue
            rel = str(ets_file.relative_to(ohos_root)).replace("\\", "/")
            raw = ets_file.read_text(encoding="utf-8")
            no_comments = strip_comments_preserving_strings(raw)

            for m in table_call_re.finditer(no_comments):
                key, zh_val, en_val = m.group(1), m.group(3).strip(), m.group(5).strip()
                if not zh_val or not en_val:
                    line_no = no_comments.count("\n", 0, m.start()) + 1
                    errors.append(
                        f"[strings-bilingual-gate] {rel}:{line_no}: empty ZH or EN literal for key '{key}'"
                    )

            lines = no_comments.splitlines()
            for idx, line in enumerate(lines):
                mh = method_header_re.search(line)
                if not mh:
                    continue
                method_name = mh.group(1)
                end_idx = find_matching_brace_line(lines, idx, start_col=mh.end() - 1)
                body = "\n".join(lines[idx : end_idx + 1])
                if re.search(r"\breturn\s+(?:''|\"\")\s*;", body):
                    if "if" not in body and "?" not in body:
                        errors.append(
                            f"[strings-bilingual-gate] {rel}:{idx + 1}: {method_name}() unconditionally returns empty string"
                        )
                if CJK_HAN_PATTERN.search(body) and not lang_guard_re.search(body):
                    errors.append(
                        f"[strings-bilingual-gate] {rel}:{idx + 1}: {method_name}() returns hardcoded Chinese without English branch"
                    )


def check_full_window_theme_parity(ohos_root: Path, errors: List[str]) -> None:
    """Enforce Android-aligned EffectScene.FULL_WINDOW root mounting on all 4 main pages."""
    required_full_window_screens = [
        ("feature_auth/src/main/ets/LoginScreen.ets", ("EffectScene.LOGIN",)),
        ("feature_home/src/main/ets/HomeScreen.ets", ("EffectScene.HOME",)),
        ("feature_contacts/src/main/ets/ContactsScreen.ets", ("EffectScene.PANEL",)),
        ("feature_settings/src/main/ets/SettingsScreen.ets", ("EffectScene.PANEL",)),
    ]
    for rel, forbidden_scenes in required_full_window_screens:
        target = ohos_root / rel
        if not target.is_file():
            continue
        cleaned = strip_comments_preserving_strings(target.read_text(encoding="utf-8"))
        if "EffectScene.FULL_WINDOW" not in cleaned:
            errors.append(
                f"[full-window-theme-gate] {rel}: must mount EffectBackground with EffectScene.FULL_WINDOW"
            )
        for bad in forbidden_scenes:
            if bad in cleaned:
                errors.append(
                    f"[full-window-theme-gate] {rel}: forbidden legacy local scene {bad} (use root EffectScene.FULL_WINDOW)"
                )


def main() -> int:
    parser = argparse.ArgumentParser(description="Run HarmonyOS static architecture, MVD, strict-ArkTS, and i18n gates.")
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Fail on pending Wave 1/2 inline-Chinese and icon accessibility cleanup items too.",
    )
    args = parser.parse_args()

    ohos_root = Path(__file__).resolve().parent.parent
    modules = find_module_dirs(ohos_root)
    if not modules:
        print("ERROR: No OHOS modules found under harmony/.", file=sys.stderr)
        return 2

    errors: List[str] = []
    scanned_ets = 0

    for mod in modules:
        for ets_file in collect_ets_files(mod):
            scanned_ets += 1
            raw = ets_file.read_text(encoding="utf-8")
            stripped = strip_comments_and_strings_for_code_scan(raw)

            for pattern in FORBIDDEN_FALLBACK_PATTERNS:
                for line_no, line in enumerate(raw.splitlines(), start=1):
                    if pattern.search(line):
                        errors.append(
                            f"[no-arkts-kernel-fallback] {ets_file.relative_to(ohos_root)}:{line_no}: matched forbidden pattern {pattern.pattern!r}"
                        )

            for line_no, line in enumerate(stripped.splitlines(), start=1):
                if FORBIDDEN_FOREACH_PATTERN.search(line):
                    errors.append(
                        f"[mvd-lazy-list-tree-gate] {ets_file.relative_to(ohos_root)}:{line_no}: dynamic ForEach() forbidden; use LazyForEach / Repeat.virtualScroll + MVD model"
                    )
                for label, pattern in STRICT_ARKTS_PATTERNS:
                    if pattern.search(line):
                        errors.append(
                            f"[strict-arkts-hygiene] {ets_file.relative_to(ohos_root)}:{line_no}: {label}"
                        )
                for label, pattern in DEPRECATED_OHOS_API_PATTERNS:
                    if pattern.search(line):
                        errors.append(
                            f"[no-deprecated-ohos-api] {ets_file.relative_to(ohos_root)}:{line_no}: {label}"
                        )

    core_kernel_bridge = ohos_root / "core_kernel" / "src" / "main" / "ets" / "KernelNativeBridge.ets"
    if core_kernel_bridge.is_file():
        kb_text = core_kernel_bridge.read_text(encoding="utf-8")
        if "libcohavora_ohos_napi.so" not in kb_text and "cohavora_ohos_napi" not in kb_text:
            errors.append("[no-arkts-kernel-fallback] KernelNativeBridge.ets must import libcohavora_ohos_napi.so directly.")

    check_i18n_resources(ohos_root, modules, errors)
    check_strings_bilingual_integrity(ohos_root, modules, errors)
    check_full_window_theme_parity(ohos_root, errors)
    check_napi_dts_parity(ohos_root, errors)
    check_auth_request_policy(ohos_root, errors)
    check_sdk_version_parity(ohos_root, errors)
    warnings: List[str] = []
    check_inline_zh_branches(ohos_root, modules, args.strict, errors, warnings)
    check_interactive_icon_a11y(ohos_root, args.strict, errors, warnings)

    for warn in warnings:
        print(f"WARN: {warn}", file=sys.stderr)

    if errors:
        print(f"OHOS GATE CHECK FAILED ({len(errors)} issue(s) across {scanned_ets} .ets files):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(
        f"OHOS GATE CHECK PASSED: {len(modules)} module(s), {scanned_ets} .ets file(s), "
        "0 fallback violations, 0 dynamic ForEach() (LazyForEach/Repeat OK), 0 deprecated OHOS APIs, "
        "0 strict-ArkTS issues, NAPI<->d.ts 1:1 parity OK, AuthRequestPolicy OK, i18n parity OK, "
        f"inline-zh & a11y gates OK ({len(warnings)} pending Wave 1/2 note(s))."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
