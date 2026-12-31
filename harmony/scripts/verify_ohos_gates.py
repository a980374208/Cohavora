#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Fail-closed static gates for HarmonyOS ArkTS architecture, MVD, strict typing, and i18n."""

from __future__ import annotations

import argparse
import json
import re
import sys
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from ohos_json5 import strip_comments_preserving_strings

OHOS_PLACEHOLDER_RE = re.compile(r"%(?:(\d+)\$)?[-#+ 0,(]*(?:\d+)?(?:\.\d+)?[a-zA-Z]")
JS_SQ_RE = r"'(?:\\.|[^'\\])*'"


def unescape_js_sq(s: str) -> str:
    out: List[str] = []
    i = 0
    n = len(s)
    while i < n:
        ch = s[i]
        if ch == "\\" and i + 1 < n:
            nxt = s[i + 1]
            if nxt == "n":
                out.append("\n")
            elif nxt == "r":
                out.append("\r")
            elif nxt == "t":
                out.append("\t")
            elif nxt in ("'", '"', "\\"):
                out.append(nxt)
            elif nxt == "u" and i + 5 < n:
                try:
                    out.append(chr(int(s[i + 2 : i + 6], 16)))
                    i += 6
                    continue
                except ValueError:
                    out.append(nxt)
            else:
                out.append(nxt)
            i += 2
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def collect_expected_ohos_rawfile_keys(ohos_root: Path, modules: List[Path]) -> Dict[str, Tuple[str, str]]:
    """Extract HarmonyOS rawfile/i18n keys using the exact rules of build/i18n/sync_translations.py."""
    expected: Dict[str, Tuple[str, str]] = {}
    map_sources: List[Tuple[str, str, Path]] = [
        ("", "reg", ohos_root / "core_model" / "src" / "main" / "ets" / "AppStrings.ets"),
        ("home.", "addHomeStr", ohos_root / "feature_home" / "src" / "main" / "ets" / "HomeStrings.ets"),
        ("contacts.", "addContactsStr", ohos_root / "feature_contacts" / "src" / "main" / "ets" / "ContactsStrings.ets"),
        ("auth.", "addAuthStr", ohos_root / "feature_auth" / "src" / "main" / "ets" / "AuthStrings.ets"),
        ("settings.", "addSetStr", ohos_root / "feature_settings" / "src" / "main" / "ets" / "SettingsStrings.ets"),
    ]
    for prefix, fn_name, src_path in map_sources:
        if not src_path.is_file():
            continue
        txt = src_path.read_text(encoding="utf-8")
        pattern = re.compile(rf"\b{fn_name}\(\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})\s*\)")
        for m in pattern.finditer(txt):
            k = prefix + unescape_js_sq(m.group(1)[1:-1])
            zh = unescape_js_sq(m.group(2)[1:-1])
            en = unescape_js_sq(m.group(3)[1:-1])
            if k not in expected:
                expected[k] = (zh, en)

    getor_files: List[Path] = [
        ohos_root / "feature_meeting" / "src" / "main" / "ets" / "MeetingStrings.ets",
        ohos_root / "core_media" / "src" / "main" / "ets" / "CoreMediaStrings.ets",
        ohos_root / "entry" / "src" / "main" / "ets" / "EntryStrings.ets",
        ohos_root / "feature_share" / "src" / "main" / "ets" / "ShareStrings.ets",
        ohos_root / "feature_whiteboard" / "src" / "main" / "ets" / "WhiteboardStrings.ets",
        ohos_root / "feature_annotation" / "src" / "main" / "ets" / "AnnotationStrings.ets",
    ]
    seen_paths: Set[Path] = {p.resolve() for p in getor_files if p.is_file()}
    for mod in modules:
        for ets_file in collect_ets_files(mod):
            if ets_file.name.endswith("Strings.ets") and ets_file.resolve() not in seen_paths:
                getor_files.append(ets_file)
                seen_paths.add(ets_file.resolve())

    getor_re = re.compile(rf"AppStrings\.(?:getOr|formatOr)\(\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})")
    for src_path in getor_files:
        if not src_path.is_file():
            continue
        txt = src_path.read_text(encoding="utf-8")
        for m in getor_re.finditer(txt):
            k = unescape_js_sq(m.group(1)[1:-1])
            zh = unescape_js_sq(m.group(2)[1:-1])
            en = unescape_js_sq(m.group(3)[1:-1])
            if k not in expected:
                expected[k] = (zh, en)
    return expected


def extract_ohos_placeholders(text: str) -> List[str]:
    clean = text.replace("%%", "")
    specs: List[str] = []
    pos_idx = 0
    for match in OHOS_PLACEHOLDER_RE.finditer(clean):
        pos_idx += 1
        arg_num = match.group(1) or str(pos_idx)
        conv = match.group(0)[-1]
        specs.append(f"{arg_num}:{conv}")
    return specs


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
    "feature_channel/src/main/ets/ChannelRootScreen.ets",
    "feature_channel/src/main/ets/views/VoiceConsolePod.ets",
    "feature_channel/src/main/ets/views/FriendsDmPane.ets",
    "feature_channel/src/main/ets/views/TextChannelStageView.ets",
    "feature_channel/src/main/ets/views/VoiceChannelStageView.ets",
    "feature_channel/src/main/ets/views/ChannelModals.ets",
    "feature_channel/src/main/ets/delegates/GuildRailItemDelegate.ets",
    "feature_channel/src/main/ets/delegates/ChannelTreeRowDelegate.ets",
    "feature_channel/src/main/ets/delegates/DmAndFriendsDelegates.ets",
    "feature_channel/src/main/ets/delegates/ChannelMessageRowDelegate.ets",
    "feature_channel/src/main/ets/delegates/GuildMemberRowDelegate.ets",
    "feature_channel/src/main/ets/delegates/ChannelModalDelegates.ets",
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
    locales_cfg = ohos_root.parent / "build" / "i18n" / "locales.json"
    if not locales_cfg.is_file():
        errors.append(f"[i18n-parity] missing required locale manifest: {locales_cfg}")
        return
    try:
        data_cfg = json.loads(locales_cfg.read_text(encoding="utf-8"))
        locales = data_cfg["locales"] if isinstance(data_cfg, dict) else None
        if not isinstance(locales, list) or not locales:
            raise ValueError("'locales' must be a non-empty list")
        ohos_res_locales = [str(loc["ohos_res"]) for loc in locales if isinstance(loc, dict) and loc.get("ohos_res")]
        ohos_dyn_ids = [
            str(loc["id"])
            for loc in locales
            if isinstance(loc, dict) and loc.get("id") and loc.get("id") not in ("en_US", "zh_CN")
        ]
    except (OSError, json.JSONDecodeError, KeyError, TypeError, ValueError) as exc:
        errors.append(f"[i18n-parity] invalid required locale manifest {locales_cfg}: {exc}")
        return
    if not ohos_res_locales or not ohos_dyn_ids:
        errors.append(
            f"[i18n-parity] invalid required locale manifest {locales_cfg}: must define non-empty ohos_res and dynamic locale ids"
        )
        return
    targets = [ohos_root / "AppScope"] + modules
    for mod in targets:
        res_base = mod / "resources" if mod.name == "AppScope" else mod / "src" / "main" / "resources"
        present: Dict[str, Path] = {}
        for label in ["base"] + ohos_res_locales:
            path = res_base / label / "element" / "string.json"
            if path.is_file():
                present[label] = path

        if len(present) >= 2:
            for expected in ohos_res_locales:
                if expected not in present:
                    errors.append(f"[i18n-parity] harmony/{mod.name} missing {expected}/element/string.json")
            entries_by_locale: Dict[str, Dict[str, str]] = {}
            for label, path in present.items():
                data = json.loads(path.read_text(encoding="utf-8"))
                entries_by_locale[label] = {
                    str(entry["name"]): str(entry.get("value", ""))
                    for entry in data.get("string", [])
                    if "name" in entry
                }
            all_keys = set().union(*(d.keys() for d in entries_by_locale.values()))
            for label, mapping in entries_by_locale.items():
                missing = sorted(all_keys - set(mapping))
                if missing:
                    errors.append(
                        f"[i18n-parity] {present[label]} is missing keys present in peer locales: {', '.join(missing)}"
                    )
            base_locale = "en_US" if "en_US" in entries_by_locale else "base"
            base_map = entries_by_locale[base_locale]
            for key, base_val in base_map.items():
                base_ph = sorted(extract_ohos_placeholders(base_val))
                for label, mapping in entries_by_locale.items():
                    if label == base_locale or key not in mapping:
                        continue
                    other_ph = sorted(extract_ohos_placeholders(mapping[key]))
                    if base_ph != other_ph:
                        errors.append(
                            f"[i18n-parity] {mod.name} key '{key}' placeholder mismatch "
                            f"({base_locale}={base_ph} vs {label}={other_ph})"
                        )

    expected_raw_keys = collect_expected_ohos_rawfile_keys(ohos_root, modules)
    raw_dir = ohos_root / "entry" / "src" / "main" / "resources" / "rawfile" / "i18n"
    if raw_dir.is_dir():
        for legacy_raw_file in sorted(raw_dir.glob("*.json")):
            errors.append(
                f"[i18n-parity] harmony stale uncompressed rawfile bundle must be removed: {legacy_raw_file}"
            )
    for loc_id in ohos_dyn_ids:
        raw_z_file = raw_dir / f"{loc_id}.json.z"
        if not raw_z_file.is_file():
            errors.append(f"[i18n-parity] harmony missing compressed rawfile bundle: {raw_z_file}")
            continue
        try:
            decoded = zlib.decompress(raw_z_file.read_bytes()).decode("utf-8")
            parsed = json.loads(decoded)
        except (zlib.error, UnicodeDecodeError, json.JSONDecodeError) as exc:
            errors.append(f"[i18n-parity] {raw_z_file} failed zlib/JSON decode: {exc}")
            continue
        if (
            not isinstance(parsed, list)
            or not parsed
            or not all(
                isinstance(item, list) and len(item) == 2 and isinstance(item[0], str) and isinstance(item[1], str)
                for item in parsed
            )
        ):
            errors.append(f"[i18n-parity] {raw_z_file} must decompress to a non-empty JSON array of [str, str] pairs.")
            continue
        bundle_map: Dict[str, str] = {item[0]: item[1] for item in parsed}
        missing_raw_keys = sorted(set(expected_raw_keys.keys()) - set(bundle_map.keys()))
        if missing_raw_keys:
            preview = ", ".join(missing_raw_keys[:12])
            suffix = f" (+{len(missing_raw_keys) - 12} more)" if len(missing_raw_keys) > 12 else ""
            errors.append(
                f"[i18n-parity] {raw_z_file} missing {len(missing_raw_keys)} registered rawfile key(s): "
                f"{preview}{suffix}"
            )
        empty_raw_keys = sorted(
            k for k, (_zh, en) in expected_raw_keys.items()
            if k in bundle_map and en.strip() and not bundle_map[k].strip()
        )
        if empty_raw_keys:
            preview = ", ".join(empty_raw_keys[:12])
            suffix = f" (+{len(empty_raw_keys) - 12} more)" if len(empty_raw_keys) > 12 else ""
            errors.append(
                f"[i18n-parity] {raw_z_file} has {len(empty_raw_keys)} empty translation value(s): "
                f"{preview}{suffix}"
            )

    app_strings = ohos_root / "core_model" / "src" / "main" / "ets" / "AppStrings.ets"
    if app_strings.is_file():
        text = app_strings.read_text(encoding="utf-8")
        reg_re = re.compile(rf"\breg\(\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})\s*,\s*({JS_SQ_RE})\s*\)")
        zh_keys = set(re.findall(r"ZH_STRINGS\.set\(\s*'([^']+)'", text))
        en_keys = set(re.findall(r"EN_STRINGS\.set\(\s*'([^']+)'", text))
        for m in reg_re.finditer(text):
            k = unescape_js_sq(m.group(1)[1:-1])
            zh_val = unescape_js_sq(m.group(2)[1:-1])
            en_val = unescape_js_sq(m.group(3)[1:-1])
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


def strip_cpp_comments(raw_text: str) -> str:
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", raw_text, flags=re.S))


def filter_cpp_by_automation_ws_macro(no_comments: str, automation_ws_enabled: bool) -> str:
    """Evaluate #if/#ifdef/#ifndef/#elif/#else/#endif blocks referencing COHAVORA_ENABLE_AUTOMATION_WS."""
    out_lines: List[str] = []
    # Stack entries: (controlled_by_automation_ws, parent_active, branch_taken, current_active)
    stack: List[Tuple[bool, bool, bool, bool]] = []

    def eval_automation_cond(expr: str) -> Optional[bool]:
        if "COHAVORA_ENABLE_AUTOMATION_WS" not in expr:
            return None
        negated = bool(
            re.search(r"!\s*defined\s*\(\s*COHAVORA_ENABLE_AUTOMATION_WS\s*\)", expr)
            or re.search(r"!\s*COHAVORA_ENABLE_AUTOMATION_WS\b", expr)
            or re.search(r"COHAVORA_ENABLE_AUTOMATION_WS\s*==\s*0\b", expr)
        )
        return (not automation_ws_enabled) if negated else automation_ws_enabled

    for line in no_comments.splitlines():
        stripped = line.strip()
        parent_active = stack[-1][3] if stack else True
        if stripped.startswith("#ifdef "):
            sym = stripped[len("#ifdef "):].strip()
            if sym == "COHAVORA_ENABLE_AUTOMATION_WS":
                cond = automation_ws_enabled
                cur = parent_active and cond
                stack.append((True, parent_active, cond, cur))
            else:
                stack.append((False, parent_active, True, parent_active))
            out_lines.append("")
        elif stripped.startswith("#ifndef "):
            sym = stripped[len("#ifndef "):].strip()
            if sym == "COHAVORA_ENABLE_AUTOMATION_WS":
                cond = not automation_ws_enabled
                cur = parent_active and cond
                stack.append((True, parent_active, cond, cur))
            else:
                stack.append((False, parent_active, True, parent_active))
            out_lines.append("")
        elif stripped.startswith("#if "):
            cond_opt = eval_automation_cond(stripped[len("#if "):])
            if cond_opt is not None:
                cur = parent_active and cond_opt
                stack.append((True, parent_active, cond_opt, cur))
            else:
                stack.append((False, parent_active, True, parent_active))
            out_lines.append("")
        elif stripped.startswith("#elif ") and stack:
            controlled, p_act, taken, _ = stack.pop()
            if controlled:
                cond_opt = eval_automation_cond(stripped[len("#elif "):])
                cond = bool(cond_opt) if cond_opt is not None else True
                cur = p_act and (not taken) and cond
                stack.append((True, p_act, taken or cond, cur))
            else:
                stack.append((False, p_act, True, p_act))
            out_lines.append("")
        elif stripped.startswith("#else") and stack:
            controlled, p_act, taken, _ = stack.pop()
            if controlled:
                cur = p_act and (not taken)
                stack.append((True, p_act, True, cur))
            else:
                stack.append((False, p_act, True, p_act))
            out_lines.append("")
        elif stripped.startswith("#endif") and stack:
            stack.pop()
            out_lines.append("")
        else:
            active = stack[-1][3] if stack else True
            out_lines.append(line if active else "")
    return "\n".join(out_lines)


def extract_cpp_function_bodies(filtered_cpp: str) -> Dict[str, str]:
    """Index top-level/namespace function bodies by C++ identifier name."""
    bodies: Dict[str, str] = {}
    fn_re = re.compile(
        r"(?m)^[ \t]*(?:(?:static|inline|virtual|consteval|constexpr)[ \t]+)*"
        r"(?:[A-Za-z_][A-Za-z0-9_:<>]*[*& \t]+)+"
        r"([A-Za-z_][A-Za-z0-9_]*)\s*\([^;{}]*?\)\s*(?:noexcept\s*)?\{",
        re.S,
    )
    n = len(filtered_cpp)
    for m in fn_re.finditer(filtered_cpp):
        name = m.group(1)
        if name in {"if", "for", "while", "switch", "catch"}:
            continue
        brace_start = m.end() - 1
        depth = 1
        pos = brace_start + 1
        while pos < n and depth > 0:
            ch = filtered_cpp[pos]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            pos += 1
        if depth == 0:
            bodies[name] = filtered_cpp[brace_start:pos]
    return bodies


def collect_cpp_napi_registrations(
    repo_root: Path,
    automation_ws_enabled: bool,
    errors: List[str],
) -> Tuple[Dict[str, Tuple[str, str, Dict[str, str]]], Set[str]]:
    """Return ({js_method: (cpp_file_name, cpp_handler, file_fn_bodies)}, called_register_hooks)."""
    napi_dir = repo_root / "src" / "kernel_ohos_napi"
    registrations: Dict[str, Tuple[str, str, Dict[str, str]]] = {}
    called_hooks: Set[str] = set()
    if not napi_dir.is_dir():
        return registrations, called_hooks

    entry_cpp = napi_dir / "cohavora_ohos_napi_entry.cpp"
    if entry_cpp.is_file():
        filtered_entry = filter_cpp_by_automation_ws_macro(
            strip_cpp_comments(entry_cpp.read_text(encoding="utf-8")),
            automation_ws_enabled,
        )
        for hm in re.finditer(r"\b(Register[A-Za-z0-9_]+)\s*\(\s*props\s*\)", filtered_entry):
            called_hooks.add(hm.group(1))

    method_re = re.compile(
        r'\bMakeMethod\s*\(\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,\s*&?\s*([A-Za-z_][A-Za-z0-9_:<>, ]*?)\s*\)'
    )
    reg_def_re = re.compile(r"\bvoid\s+(Register[A-Za-z0-9_]+)\s*\(\s*std::vector<napi_property_descriptor>")
    mode_tag = "AUTOMATION_WS=ON" if automation_ws_enabled else "AUTOMATION_WS=OFF"

    for cpp_file in sorted(napi_dir.glob("*.cpp")):
        if cpp_file.name == "cohavora_ohos_napi_entry.cpp":
            continue
        filtered = filter_cpp_by_automation_ws_macro(
            strip_cpp_comments(cpp_file.read_text(encoding="utf-8")),
            automation_ws_enabled,
        )
        defined_hooks = [m.group(1) for m in reg_def_re.finditer(filtered)]
        if called_hooks and defined_hooks and not any(h in called_hooks for h in defined_hooks):
            continue
        fn_bodies = extract_cpp_function_bodies(filtered)
        for m in method_re.finditer(filtered):
            js_name = m.group(1)
            raw_handler = m.group(2).strip()
            base_handler = raw_handler.split("<", 1)[0].split("::")[-1].strip()
            if js_name in registrations:
                errors.append(
                    f"[napi-dts-parity] Duplicate C++ MakeMethod('{js_name}') under {mode_tag} in {cpp_file.name}"
                )
            registrations[js_name] = (cpp_file.name, base_handler, fn_bodies)
    return registrations, called_hooks


def extract_dts_napi_signatures(
    dts_path: Path,
    errors: List[str],
) -> Dict[str, Tuple[int, int, str]]:
    """Parse CohavoraOhosNapiModule methods into {name: (min_arity, max_arity, return_type)}."""
    text = strip_cpp_comments(dts_path.read_text(encoding="utf-8"))
    anchor = re.search(r"export\s+interface\s+CohavoraOhosNapiModule\s*\{", text)
    if not anchor:
        errors.append(f"[napi-dts-parity] Missing CohavoraOhosNapiModule interface in {dts_path}")
        return {}

    brace_depth = 1
    pos = anchor.end()
    n = len(text)
    while pos < n and brace_depth > 0:
        if text[pos] == "{":
            brace_depth += 1
        elif text[pos] == "}":
            brace_depth -= 1
            if brace_depth == 0:
                break
        pos += 1
    interface_body = text[anchor.end():pos]

    statements: List[str] = []
    cur: List[str] = []
    p_depth = 0
    b_depth = 0
    a_depth = 0
    k_depth = 0
    i = 0
    m = len(interface_body)
    while i < m:
        ch = interface_body[i]
        nxt = interface_body[i + 1] if i + 1 < m else ""
        if ch == "=" and nxt == ">":
            cur.append("=>")
            i += 2
            continue
        if ch == "(":
            p_depth += 1
        elif ch == ")":
            p_depth = max(0, p_depth - 1)
        elif ch == "{":
            b_depth += 1
        elif ch == "}":
            b_depth = max(0, b_depth - 1)
        elif ch == "<":
            a_depth += 1
        elif ch == ">":
            a_depth = max(0, a_depth - 1)
        elif ch == "[":
            k_depth += 1
        elif ch == "]":
            k_depth = max(0, k_depth - 1)
        elif ch == ";" and p_depth == 0 and b_depth == 0 and a_depth == 0 and k_depth == 0:
            stmt = "".join(cur).strip()
            if stmt:
                statements.append(stmt)
            cur = []
            i += 1
            continue
        cur.append(ch)
        i += 1
    tail = "".join(cur).strip()
    if tail:
        statements.append(tail)

    signatures: Dict[str, Tuple[int, int, str]] = {}
    for stmt in statements:
        open_idx = stmt.find("(")
        if open_idx <= 0:
            errors.append(f"[napi-dts-parity] Malformed method declaration in index.d.ts: {stmt[:80]!r}")
            continue
        method_name = stmt[:open_idx].strip()
        p_depth = 1
        idx = open_idx + 1
        while idx < len(stmt) and p_depth > 0:
            if stmt[idx] == "=" and idx + 1 < len(stmt) and stmt[idx + 1] == ">":
                idx += 2
                continue
            if stmt[idx] == "(":
                p_depth += 1
            elif stmt[idx] == ")":
                p_depth -= 1
                if p_depth == 0:
                    break
            idx += 1
        if p_depth != 0:
            errors.append(f"[napi-dts-parity] Unbalanced parentheses for '{method_name}' in index.d.ts")
            continue
        params_src = stmt[open_idx + 1:idx].strip()
        rest = stmt[idx + 1:].strip()
        if not rest.startswith(":"):
            errors.append(f"[napi-dts-parity] Missing return type annotation for '{method_name}' in index.d.ts")
            continue
        ret_type = " ".join(rest[1:].strip().split())

        min_arity = 0
        max_arity = 0
        if params_src:
            params: List[str] = []
            buf: List[str] = []
            pd = bd = ad = kd = 0
            j = 0
            while j < len(params_src):
                c = params_src[j]
                nx = params_src[j + 1] if j + 1 < len(params_src) else ""
                if c == "=" and nx == ">":
                    buf.append("=>")
                    j += 2
                    continue
                if c == "(":
                    pd += 1
                elif c == ")":
                    pd = max(0, pd - 1)
                elif c == "{":
                    bd += 1
                elif c == "}":
                    bd = max(0, bd - 1)
                elif c == "<":
                    ad += 1
                elif c == ">":
                    ad = max(0, ad - 1)
                elif c == "[":
                    kd += 1
                elif c == "]":
                    kd = max(0, kd - 1)
                elif c == "," and pd == 0 and bd == 0 and ad == 0 and kd == 0:
                    p_tok = "".join(buf).strip()
                    if p_tok:
                        params.append(p_tok)
                    buf = []
                    j += 1
                    continue
                buf.append(c)
                j += 1
            last_tok = "".join(buf).strip()
            if last_tok:
                params.append(last_tok)

            for param in params:
                colon_idx = param.find(":")
                head = (param[:colon_idx] if colon_idx >= 0 else param).strip()
                max_arity += 1
                if not head.endswith("?"):
                    min_arity += 1

        sig_tuple = (min_arity, max_arity, ret_type)
        if method_name in signatures and signatures[method_name] != sig_tuple:
            errors.append(
                f"[napi-dts-parity] Conflicting duplicate index.d.ts declarations for '{method_name}': "
                f"{signatures[method_name]} vs {sig_tuple}"
            )
        signatures[method_name] = sig_tuple
    return signatures


def expand_cpp_body_with_helpers(body: str, fn_bodies: Dict[str, str]) -> str:
    expanded = [body]
    for m in re.finditer(r"\b([A-Za-z_][A-Za-z0-9_]*)\s*\(", body):
        callee = m.group(1)
        if callee in fn_bodies and fn_bodies[callee] is not body:
            expanded.append(fn_bodies[callee])
    return "\n".join(expanded)


def verify_cpp_handler_signature(
    js_name: str,
    cpp_file: str,
    handler_name: str,
    fn_bodies: Dict[str, str],
    dts_sig: Tuple[int, int, str],
    is_stub_mode: bool,
    errors: List[str],
) -> None:
    # Only automation_ws_napi.cpp handlers become safe stubs when COHAVORA_ENABLE_AUTOMATION_WS=OFF.
    handler_is_stub = is_stub_mode and cpp_file == "automation_ws_napi.cpp"
    mode_label = "AUTOMATION_WS=OFF(stub)" if handler_is_stub else ("AUTOMATION_WS=OFF" if is_stub_mode else "AUTOMATION_WS=ON")
    body = fn_bodies.get(handler_name)
    if body is None:
        errors.append(
            f"[napi-dts-parity] {cpp_file} ({mode_label}): handler '{handler_name}' for '{js_name}' not found"
        )
        return

    min_arity, max_arity, ret_type = dts_sig
    combined = expand_cpp_body_with_helpers(body, fn_bodies)
    calls_cb_info = "napi_get_cb_info" in combined
    if not handler_is_stub and min_arity > 0 and not calls_cb_info:
        errors.append(
            f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}'): index.d.ts requires >={min_arity} arg(s), "
            "but C++ handler does not read napi_get_cb_info"
        )

    if calls_cb_info:
        for gm in re.finditer(r"\b(?:argc|count)\s*(?:<|!=)\s*(\d+)", combined):
            req_count = int(gm.group(1))
            if req_count > max_arity:
                errors.append(
                    f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}'): C++ requires {req_count} arg(s), "
                    f"exceeding index.d.ts max_arity={max_arity}"
                )
        if max_arity == 0 and re.search(r"!\s*(?:argc|count)\b", combined):
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}'): C++ requires >=1 arg, "
                "but index.d.ts declares 0 args"
            )
    if ret_type == "void":
        if "MakeUndefined(" not in combined and "napi_get_undefined(" not in combined:
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                "index.d.ts return type is 'void' but C++ does not return MakeUndefined"
            )
    elif ret_type == "boolean":
        if "MakeBool(" not in combined and "napi_get_boolean(" not in combined:
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                "index.d.ts return type is 'boolean' but C++ does not return MakeBool"
            )
    elif ret_type == "number":
        num_markers = (
            "MakeInt32(",
            "MakeUint32(",
            "MakeInt64Number(",
            "MakeUint64Number(",
            "MakeDouble(",
            "napi_create_int32(",
            "napi_create_uint32(",
            "napi_create_int64(",
            "napi_create_double(",
        )
        if not any(tok in combined for tok in num_markers):
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                "index.d.ts return type is 'number' but C++ does not construct a numeric napi_value"
            )
    elif ret_type == "string":
        if (
            "MakeString(" not in combined
            and "MakeStringView(" not in combined
            and "napi_create_string_" not in combined
        ):
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                "index.d.ts return type is 'string' but C++ does not construct a string napi_value"
            )
    elif ret_type.startswith("Promise<"):
        if "napi_create_promise(" not in combined:
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                f"index.d.ts return type is '{ret_type}' but C++ does not call napi_create_promise"
            )
    elif handler_is_stub and not calls_cb_info and "null" in ret_type:
        if "MakeNull(" not in combined and "napi_get_null(" not in combined:
            errors.append(
                f"[napi-dts-parity] {cpp_file}:{handler_name} ('{js_name}', {mode_label}): "
                f"nullable stub for '{ret_type}' must return MakeNull"
            )


def check_napi_dts_parity(ohos_root: Path, errors: List[str]) -> None:
    repo_root = ohos_root.parent
    dts_path = ohos_root / "core_kernel" / "src" / "main" / "cpp" / "types" / "libcohavora_ohos_napi" / "index.d.ts"
    if not dts_path.is_file():
        errors.append(f"[napi-dts-parity] Missing NAPI declaration file: {dts_path}")
        return

    cmake_path = repo_root / "cmake" / "CohavoraOhosNapi.cmake"
    if cmake_path.is_file():
        cmake_no_comments = re.sub(r"#[^\n]*", "", cmake_path.read_text(encoding="utf-8"))
        if re.search(
            r"if\s*\(\s*COHAVORA_ENABLE_AUTOMATION_WS\s*\)\s*target_sources\s*\(\s*cohavora_ohos_napi\b",
            cmake_no_comments,
            flags=re.S,
        ):
            errors.append(
                "[napi-dts-parity] cmake/CohavoraOhosNapi.cmake must compile automation_ws_napi.cpp unconditionally "
                "so COHAVORA_ENABLE_AUTOMATION_WS=OFF still exports safe stubs matching index.d.ts"
            )

    dts_sigs = extract_dts_napi_signatures(dts_path, errors)
    dts_methods = set(dts_sigs.keys())

    regs_on, hooks_on = collect_cpp_napi_registrations(repo_root, True, errors)
    regs_off, hooks_off = collect_cpp_napi_registrations(repo_root, False, errors)

    if hooks_on != hooks_off:
        dropped_hooks = sorted(hooks_on - hooks_off)
        errors.append(
            "[napi-dts-parity] cohavora_ohos_napi_entry.cpp drops registration hook(s) when "
            f"COHAVORA_ENABLE_AUTOMATION_WS=OFF: {', '.join(dropped_hooks)}"
        )

    for label, regs, is_stub in (
        ("COHAVORA_ENABLE_AUTOMATION_WS=ON", regs_on, False),
        ("COHAVORA_ENABLE_AUTOMATION_WS=OFF", regs_off, True),
    ):
        cpp_exports = set(regs.keys())
        missing_in_dts = sorted(cpp_exports - dts_methods)
        extra_in_dts = sorted(dts_methods - cpp_exports)
        if missing_in_dts:
            errors.append(
                f"[napi-dts-parity] ({label}) C++ NAPI exports missing from index.d.ts: {', '.join(missing_in_dts)}"
            )
        if extra_in_dts:
            errors.append(
                f"[napi-dts-parity] ({label}) index.d.ts declares symbols not exported by C++ NAPI: "
                f"{', '.join(extra_in_dts)}"
            )
        for js_name in sorted(cpp_exports & dts_methods):
            cpp_file, handler_name, fn_bodies = regs[js_name]
            verify_cpp_handler_signature(
                js_name,
                cpp_file,
                handler_name,
                fn_bodies,
                dts_sigs[js_name],
                is_stub,
                errors,
            )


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


def check_obfuscation_rules_parity(ohos_root: Path, modules: List[Path], errors: List[str]) -> None:
    """Forbid bare -enable-property-obfuscation which corrupts @Reusable aboutToReuse params and NAPI JSON bridge keys."""
    for mod in modules:
        for rule_name in ("obfuscation-rules.txt", "consumer-rules.txt"):
            rule_file = mod / rule_name
            if not rule_file.is_file():
                continue
            lines = [
                ln.strip()
                for ln in rule_file.read_text(encoding="utf-8").splitlines()
                if ln.strip() and not ln.strip().startswith("#")
            ]
            if "-enable-property-obfuscation" in lines:
                rel = str(rule_file.relative_to(ohos_root)).replace("\\", "/")
                errors.append(
                    f"[arkguard-obfuscation-gate] {rel}: '-enable-property-obfuscation' is forbidden because it mangles "
                    "@Reusable aboutToReuse(params) keys and C++ NAPI JSON bridge properties in release builds"
                )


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
    """Enforce Android-aligned EffectScene.FULL_WINDOW root mounting on all 5 main pages."""
    required_full_window_screens = [
        ("feature_auth/src/main/ets/LoginScreen.ets", ("EffectScene.LOGIN",)),
        ("feature_home/src/main/ets/HomeScreen.ets", ("EffectScene.HOME",)),
        ("feature_contacts/src/main/ets/ContactsScreen.ets", ("EffectScene.PANEL",)),
        ("feature_settings/src/main/ets/SettingsScreen.ets", ("EffectScene.PANEL",)),
        ("feature_channel/src/main/ets/ChannelRootScreen.ets", ("EffectScene.PANEL", "EffectScene.HOME")),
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
    check_obfuscation_rules_parity(ohos_root, modules, errors)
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
