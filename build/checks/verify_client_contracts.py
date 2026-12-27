#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Cross-platform client contract, C11 ABI boundary, and i18n resource gates."""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Dict, List, Set, Tuple

CPP_SUFFIXES = {".h", ".hpp", ".c", ".cpp"}
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.MULTILINE)
FORMAT_SPEC_RE = re.compile(r"%(?:(\d+)\$)?[-#+ 0,(]*(?:\d+)?(?:\.\d+)?[a-zA-Z]")
HAN_RE = re.compile(r"[\u4e00-\u9fff]")
ANDROID_CONTRACT_RULES_PATH = Path(__file__).resolve().with_name("android_contract_rules.json")


def _load_android_contract_rules() -> dict:
    return json.loads(ANDROID_CONTRACT_RULES_PATH.read_text(encoding="utf-8"))


_ANDROID_RULES = _load_android_contract_rules()
ANDROID_NATIVE_LANGUAGE_ENDONYM_TOKENS: Dict[str, List[str]] = {
    str(k): [str(tok) for tok in v]
    for k, v in _ANDROID_RULES["native_language_endonym_tokens"].items()
}
ANDROID_STRING_KEY_RE = re.compile(r"^[a-z][a-z0-9_]*$")
ANDROID_LINKAGE_RE = re.compile(r"\b(LinkageError|UnsatisfiedLinkError)\b")
ANDROID_JAVA_THROW_UNSATISFIED_RE = re.compile(r"\bthrow\s+new\s+UnsatisfiedLinkError\s*\(")
ANDROID_LINKAGE_ALLOWLIST: Dict[str, int] = {
    str(k): int(v) for k, v in _ANDROID_RULES["linkage_allowlist"].items()
}
ANDROID_FORBIDDEN_FALLBACK_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    (str(entry["label"]), re.compile(str(entry["pattern"])))
    for entry in _ANDROID_RULES["forbidden_fallback_patterns"]
]
ANDROID_NATIVE_RUN_CATCHING_RE = re.compile(str(_ANDROID_RULES["native_run_catching_regex"]), re.DOTALL)
ANDROID_ERROR_RETHROW_SUFFIX_RE = re.compile(str(_ANDROID_RULES["error_rethrow_suffix_regex"]))


def _strip_allowed_android_endonyms(key: str, value: str) -> str:
    stripped = value
    for token in ANDROID_NATIVE_LANGUAGE_ENDONYM_TOKENS.get(key, ()):
        stripped = stripped.replace(token, "")
    return stripped


def strip_cpp_comments(source: str) -> str:
    """Strip C/C++ comments while preserving line count and string literals."""
    out: List[str] = []
    i = 0
    n = len(source)
    in_double = False
    in_single = False
    while i < n:
        ch = source[i]
        nxt = source[i + 1] if i + 1 < n else ""
        if in_double:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(source[i + 1])
                i += 2
                continue
            if ch == '"':
                in_double = False
            i += 1
        elif in_single:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(source[i + 1])
                i += 2
                continue
            if ch == "'":
                in_single = False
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
        elif ch == '"':
            in_double = True
            out.append(ch)
            i += 1
        elif ch == "'":
            in_single = True
            out.append(ch)
            i += 1
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def strip_cmake_comments(source: str) -> str:
    lines: List[str] = []
    for line in source.splitlines():
        idx = line.find("#")
        lines.append(line if idx < 0 else line[:idx])
    return "\n".join(lines)


def collect_cpp_files(root: Path) -> List[Path]:
    if not root.is_dir():
        return []
    return sorted(p for p in root.rglob("*") if p.is_file() and p.suffix.lower() in CPP_SUFFIXES)


def check_jni_abi(repo_root: Path, errors: List[str]) -> str:
    jni_dir = repo_root / "src" / "kernel_jni"
    files = collect_cpp_files(jni_dir)
    if not files:
        errors.append(f"[jni-abi] Missing C/C++ files under {jni_dir}")
        return "jni-abi(0 files)"

    forbidden_prefixes = ("src/core/", "core/", "src/update/", "update/", "openssl/")
    for path in files:
        cleaned = strip_cpp_comments(path.read_text(encoding="utf-8"))
        for line_no, line in enumerate(cleaned.splitlines(), start=1):
            m = INCLUDE_RE.match(line)
            if not m:
                continue
            inc = m.group(1).replace("\\", "/")
            if inc.startswith(forbidden_prefixes):
                errors.append(
                    f"[jni-abi] {path.relative_to(repo_root)}:{line_no}: forbidden direct include '{inc}' (must cross cohavora_business_c ABI)"
                )

    cmake_path = repo_root / "cmake" / "CohavoraKernelJni.cmake"
    if not cmake_path.is_file():
        errors.append(f"[jni-abi] Missing {cmake_path}")
    else:
        cmake_body = strip_cmake_comments(cmake_path.read_text(encoding="utf-8"))
        if re.search(r"\bcohavora_business_core\b", cmake_body):
            errors.append("[jni-abi] cmake/CohavoraKernelJni.cmake must not link cohavora_business_core")
        if re.search(r"\bOpenSSL::Crypto\b", cmake_body):
            errors.append("[jni-abi] cmake/CohavoraKernelJni.cmake must not link OpenSSL::Crypto directly")
        if not re.search(r"\bcohavora_business_c\b", cmake_body):
            errors.append("[jni-abi] cmake/CohavoraKernelJni.cmake must link cohavora_business_c")

    return f"jni-abi({len(files)} files)"


def check_napi_abi(repo_root: Path, errors: List[str]) -> str:
    napi_dir = repo_root / "src" / "kernel_ohos_napi"
    files = collect_cpp_files(napi_dir)
    if not files:
        errors.append(f"[napi-abi] Missing C/C++ files under {napi_dir}")
        return "napi-abi(0 files)"

    forbidden_prefixes = ("src/core/", "core/", "src/update/", "update/")
    for path in files:
        cleaned = strip_cpp_comments(path.read_text(encoding="utf-8"))
        for line_no, line in enumerate(cleaned.splitlines(), start=1):
            m = INCLUDE_RE.match(line)
            if not m:
                continue
            inc = m.group(1).replace("\\", "/")
            # Keep NAPI strictly above src/core/ and src/update/ headers.
            if inc.startswith(forbidden_prefixes) and not inc.startswith("core/ohos"):
                errors.append(
                    f"[napi-abi] {path.relative_to(repo_root)}:{line_no}: forbidden internal include '{inc}'"
                )

    return f"napi-abi({len(files)} files)"


def check_ohos_gates(repo_root: Path, errors: List[str]) -> str:
    script = repo_root / "harmony" / "scripts" / "verify_ohos_gates.py"
    if not script.is_file():
        errors.append(f"[ohos-gates] Missing {script}")
        return "ohos-gates(missing)"
    proc = subprocess.run(
        [sys.executable, "-B", str(script)],
        cwd=str(repo_root),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout).strip()
        errors.append(f"[ohos-gates] verify_ohos_gates.py exited with {proc.returncode}:\n{detail}")
        return "ohos-gates(failed)"
    return "ohos-gates(ok)"


def check_android_fallbacks(
    repo_root: Path,
    errors: List[str],
    *,
    android_root: Path | None = None,
) -> str:
    root = android_root if android_root is not None else (repo_root / "android")
    if not root.is_dir():
        return "android-fallbacks(skipped)"

    source_files: List[Path] = []
    for mod_dir in sorted(p for p in root.iterdir() if p.is_dir()):
        src_main = mod_dir / "src" / "main"
        if not src_main.is_dir():
            continue
        for candidate in src_main.rglob("*"):
            if candidate.is_file() and candidate.suffix in (".kt", ".java"):
                source_files.append(candidate)
    source_files.sort(key=lambda p: p.relative_to(root).as_posix())

    for src_file in source_files:
        rel_path = src_file.relative_to(root).as_posix()
        text = src_file.read_text(encoding="utf-8")
        # A Java ABI check that throws immediately is not a fallback.
        if src_file.suffix == ".java":
            linkage_text = ANDROID_JAVA_THROW_UNSATISFIED_RE.sub("", text)
        else:
            linkage_text = text
        linkage_count = len(ANDROID_LINKAGE_RE.findall(linkage_text))
        max_allowed = ANDROID_LINKAGE_ALLOWLIST.get(rel_path, 0)
        if linkage_count > max_allowed:
            errors.append(
                f"[android-fallbacks] {rel_path}: found {linkage_count} "
                f"LinkageError/UnsatisfiedLinkError references (allowed <= {max_allowed})"
            )
        for label, pattern in ANDROID_FORBIDDEN_FALLBACK_PATTERNS:
            if pattern.search(text):
                errors.append(f"[android-fallbacks] {rel_path}: forbidden fallback pattern [{label}]")
        if src_file.suffix == ".kt":
            for match in ANDROID_NATIVE_RUN_CATCHING_RE.finditer(text):
                tail = text[match.end():]
                if not ANDROID_ERROR_RETHROW_SUFFIX_RE.search(tail):
                    line_no = text.count("\n", 0, match.start()) + 1
                    errors.append(
                        f"[android-fallbacks] {rel_path}:{line_no}: bare runCatching wrapping native/JNI call "
                        "without .onFailure { if (it is Error) throw it }"
                    )

    return f"android-fallbacks({len(source_files)} files)"


def extract_printf_specifiers(text: str, formatted: bool = True) -> Tuple[List[str], bool, bool, bool]:
    if not formatted:
        return [], False, False, False
    no_escaped = text.replace("%%", "")
    specs: List[str] = []
    matched_spans: List[Tuple[int, int]] = []
    has_positional = False
    has_non_positional = False
    for m in FORMAT_SPEC_RE.finditer(no_escaped):
        matched_spans.append(m.span())
        pos_group = m.group(1)
        if pos_group is not None:
            has_positional = True
        else:
            has_non_positional = True
        conv = m.group(0)[-1]
        arg_idx = pos_group if pos_group is not None else str(len(specs) + 1)
        specs.append(f"{arg_idx}:{conv}")
    stray_percent = False
    for idx, ch in enumerate(no_escaped):
        if ch == "%" and not any(start <= idx < end for start, end in matched_spans):
            stray_percent = True
            break
    return specs, has_positional, has_non_positional, stray_percent


def extract_ohos_placeholders(text: str) -> List[str]:
    no_escaped = text.replace("%%", "")
    return [m.group(0) for m in re.finditer(r"%(?:\d+\$)?[sdifux]", no_escaped)]


def has_unescaped_android_apostrophe(raw: str) -> bool:
    trimmed = raw.strip()
    is_quoted = len(trimmed) >= 2 and trimmed.startswith('"') and trimmed.endswith('"')
    if is_quoted:
        return False
    idx = 0
    while idx < len(raw):
        ch = raw[idx]
        if ch == "\\":
            idx += 2
            continue
        if ch == "'":
            return True
        idx += 1
    return False


def parse_android_strings(
    xml_path: Path,
    rel_path: Path,
    errors: List[str],
) -> Dict[str, Tuple[str, List[str], bool, bool, bool]]:
    entries: Dict[str, Tuple[str, List[str], bool, bool, bool]] = {}
    root = ET.parse(xml_path).getroot()
    for elem in root.findall("string"):
        key = (elem.attrib.get("name") or "").strip()
        if not key:
            errors.append(f"[i18n] {rel_path.as_posix()}: <string> missing 'name' attribute")
            continue
        if not ANDROID_STRING_KEY_RE.match(key):
            errors.append(
                f"[i18n] {rel_path.as_posix()}: invalid string key '{key}' (must match [a-z][a-z0-9_]*)"
            )
            continue
        if key in entries:
            errors.append(f"[i18n] {rel_path.as_posix()}: duplicate string key '{key}'")
            continue
        value = "".join(elem.itertext())
        if has_unescaped_android_apostrophe(value):
            errors.append(
                f"[i18n] {rel_path.as_posix()}: unescaped apostrophe in '{key}' "
                "(use \\' or wrap in double quotes)"
            )
        formatted = elem.attrib.get("formatted", "true") != "false"
        specs, has_pos, has_non_pos, stray = extract_printf_specifiers(value, formatted=formatted)
        entries[key] = (value, specs, has_pos, has_non_pos, stray)
    return entries


def _configured_android_values_dirs(repo_root: Path) -> List[str]:
    cfg = repo_root / "build" / "i18n" / "locales.json"
    if cfg.is_file():
        data = json.loads(cfg.read_text(encoding="utf-8"))
        dirs = [
            str(loc["android_values_dir"])
            for loc in data.get("locales", [])
            if loc.get("android_values_dir") and loc.get("android_values_dir") != "values"
        ]
        if dirs:
            return dirs
    return ["values-zh"]


def _configured_ohos_locales(repo_root: Path) -> Tuple[List[str], List[str]]:
    cfg = repo_root / "build" / "i18n" / "locales.json"
    if cfg.is_file():
        data = json.loads(cfg.read_text(encoding="utf-8"))
        res_dirs = [str(loc["ohos_res"]) for loc in data.get("locales", []) if loc.get("ohos_res")]
        dyn_ids = [
            str(loc["id"])
            for loc in data.get("locales", [])
            if loc.get("id") not in ("en_US", "zh_CN")
        ]
        if res_dirs:
            return res_dirs, dyn_ids
    return ["zh_CN", "en_US"], []


def check_android_i18n(
    repo_root: Path,
    errors: List[str],
    *,
    android_root: Path | None = None,
) -> int:
    root = android_root if android_root is not None else (repo_root / "android")
    if not root.is_dir():
        return 0
    locale_dirs = _configured_android_values_dirs(repo_root)
    pair_count = 0
    global_keys: Dict[str, str] = {}
    for mod_dir in sorted(p for p in root.iterdir() if p.is_dir()):
        en_file = mod_dir / "src" / "main" / "res" / "values" / "strings.xml"
        zh_file = mod_dir / "src" / "main" / "res" / "values-zh" / "strings.xml"
        if not en_file.exists() and not zh_file.exists():
            continue
        if en_file.exists() != zh_file.exists():
            errors.append(
                f"[i18n] android/{mod_dir.name}: paired values/strings.xml and values-zh/strings.xml required"
            )
            continue
        pair_count += 1
        en_rel = en_file.relative_to(repo_root) if en_file.is_relative_to(repo_root) else en_file.relative_to(root)
        en_entries = parse_android_strings(en_file, en_rel, errors)
        for key, (en_val, en_specs, en_has_pos, en_has_non_pos, en_stray) in en_entries.items():
            prev = global_keys.setdefault(key, mod_dir.name)
            if prev != mod_dir.name:
                errors.append(
                    f"[i18n] Android duplicate key '{key}' across modules '{prev}' and '{mod_dir.name}'"
                )
            if HAN_RE.search(_strip_allowed_android_endonyms(key, en_val)):
                errors.append(
                    f"[i18n] android/{mod_dir.name}/values/strings.xml key '{key}' contains Han characters"
                )
            if en_stray:
                errors.append(
                    f"[i18n] android/{mod_dir.name}/values/strings.xml key '{key}' "
                    "has unescaped '%' (use %% or formatted=\"false\")"
                )
            if len(en_specs) >= 2 and en_has_non_pos:
                errors.append(
                    f"[i18n] android/{mod_dir.name}/values/strings.xml key '{key}' "
                    "has >=2 placeholders without positional indices (use %1$s, %2$d, ...)"
                )
            _ = en_has_pos

        for vdir in locale_dirs:
            loc_file = mod_dir / "src" / "main" / "res" / vdir / "strings.xml"
            if not loc_file.is_file():
                # Only require extra non-zh dirs when running against the real repo tree
                if android_root is None or vdir == "values-zh":
                    errors.append(
                        f"[i18n] android/{mod_dir.name}/{vdir}/strings.xml is missing"
                    )
                continue
            loc_rel = loc_file.relative_to(repo_root) if loc_file.is_relative_to(repo_root) else loc_file.relative_to(root)
            loc_entries = parse_android_strings(loc_file, loc_rel, errors)
            missing_in_loc = sorted(set(en_entries) - set(loc_entries))
            extra_in_loc = sorted(set(loc_entries) - set(en_entries))
            if missing_in_loc:
                errors.append(
                    f"[i18n] android/{mod_dir.name}/{vdir}/strings.xml missing keys: {', '.join(missing_in_loc[:10])}"
                    + (f" (+{len(missing_in_loc) - 10} more)" if len(missing_in_loc) > 10 else "")
                )
            if extra_in_loc:
                errors.append(
                    f"[i18n] android/{mod_dir.name}/{vdir}/strings.xml extra keys: {', '.join(extra_in_loc[:10])}"
                    + (f" (+{len(extra_in_loc) - 10} more)" if len(extra_in_loc) > 10 else "")
                )
            for key, (_, en_specs, _, _, _) in en_entries.items():
                if key not in loc_entries:
                    continue
                _, loc_specs, loc_has_pos, loc_has_non_pos, loc_stray = loc_entries[key]
                if loc_stray:
                    errors.append(
                        f"[i18n] android/{mod_dir.name}/{vdir}/strings.xml key '{key}' "
                        "has unescaped '%' (use %% or formatted=\"false\")"
                    )
                if sorted(en_specs) != sorted(loc_specs):
                    errors.append(
                        f"[i18n] android/{mod_dir.name}/{vdir} key '{key}' format specifier mismatch: "
                        f"en={en_specs} vs {vdir}={loc_specs}"
                    )
                if (len(en_specs) >= 2 or len(loc_specs) >= 2) and loc_has_non_pos:
                    errors.append(
                        f"[i18n] android/{mod_dir.name}/{vdir}/strings.xml key '{key}' "
                        "has >=2 placeholders without positional indices (use %1$s, %2$d, ...)"
                    )
                _ = loc_has_pos
    return pair_count


def check_harmony_i18n(repo_root: Path, errors: List[str]) -> int:
    ohos_root = repo_root / "harmony"
    if not ohos_root.is_dir():
        return 0
    ohos_res_locales, ohos_dyn_ids = _configured_ohos_locales(repo_root)
    targets = [ohos_root / "AppScope"] + sorted(
        p for p in ohos_root.iterdir()
        if p.is_dir() and (p.name == "entry" or p.name.startswith("core_") or p.name.startswith("feature_"))
    )
    checked_modules = 0
    for mod in targets:
        res_base = mod / "resources" if mod.name == "AppScope" else mod / "src" / "main" / "resources"
        locale_files: Dict[str, Path] = {}
        for locale in ["base"] + ohos_res_locales:
            p = res_base / locale / "element" / "string.json"
            if p.is_file():
                locale_files[locale] = p
        if len(locale_files) < 2:
            continue
        checked_modules += 1
        for expected in ohos_res_locales:
            if expected not in locale_files:
                errors.append(
                    f"[i18n] harmony/{mod.name} missing locale resource {expected}/element/string.json"
                )
        entries_by_locale: Dict[str, Dict[str, str]] = {}
        for locale, path in locale_files.items():
            data = json.loads(path.read_text(encoding="utf-8"))
            entries_by_locale[locale] = {
                str(item["name"]): str(item.get("value", ""))
                for item in data.get("string", [])
                if "name" in item
            }
        all_keys: Set[str] = set().union(*(d.keys() for d in entries_by_locale.values()))
        for locale, mapping in entries_by_locale.items():
            missing = sorted(all_keys - set(mapping))
            if missing:
                errors.append(
                    f"[i18n] {locale_files[locale].relative_to(repo_root)} missing keys: {', '.join(missing)}"
                )
        base_locale = "en_US" if "en_US" in entries_by_locale else "base"
        base_map = entries_by_locale[base_locale]
        for key, base_val in base_map.items():
            base_ph = sorted(extract_ohos_placeholders(base_val))
            for locale, mapping in entries_by_locale.items():
                if locale == base_locale or key not in mapping:
                    continue
                other_ph = sorted(extract_ohos_placeholders(mapping[key]))
                if base_ph != other_ph:
                    errors.append(
                        f"[i18n] harmony/{mod.name} key '{key}' placeholder mismatch ({base_locale}={base_ph} vs {locale}={other_ph})"
                    )
    raw_dir = ohos_root / "entry" / "src" / "main" / "resources" / "rawfile" / "i18n"
    for loc_id in ohos_dyn_ids:
        raw_file = raw_dir / f"{loc_id}.json"
        if not raw_file.is_file():
            errors.append(f"[i18n] harmony missing rawfile locale bundle: {raw_file.relative_to(repo_root)}")
            continue
        parsed = json.loads(raw_file.read_text(encoding="utf-8"))
        if not isinstance(parsed, list) or not parsed:
            errors.append(f"[i18n] {raw_file.relative_to(repo_root)} must be a non-empty JSON array of [key, value] pairs")
    return checked_modules


def check_i18n(repo_root: Path, errors: List[str], *, include_harmony: bool = True) -> str:
    android_pairs = check_android_i18n(repo_root, errors)
    if include_harmony:
        ohos_mods = check_harmony_i18n(repo_root, errors)
        return f"i18n(android={android_pairs} modules, harmony={ohos_mods} modules)"
    return f"i18n(android={android_pairs} modules, harmony=covered by ohos-gates)"


def check_acceptance_directory(repo_root: Path, errors: List[str]) -> str:
    acc_root = repo_root / "samples" / "acceptance"
    if not acc_root.is_dir():
        return "acceptance(skipped)"
    val_path = acc_root / "validation.json"
    if not val_path.is_file():
        errors.append("[acceptance] Missing samples/acceptance/validation.json")
        return "acceptance(missing validation.json)"

    try:
        val_data = json.loads(val_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        errors.append(f"[acceptance] Invalid JSON in samples/acceptance/validation.json: {exc}")
        return "acceptance(invalid json)"

    actual_files = sorted(
        p.relative_to(acc_root).as_posix()
        for p in acc_root.rglob("*")
        if p.is_file() and p.name != ".git" and ".git" not in p.parts
    )
    recorded_files = sorted(str(x) for x in val_data.get("files", []))
    missing_from_manifest = sorted(set(actual_files) - set(recorded_files))
    stale_in_manifest = sorted(set(recorded_files) - set(actual_files))
    if missing_from_manifest:
        errors.append(f"[acceptance] validation.json missing files: {', '.join(missing_from_manifest)}")
    if stale_in_manifest:
        errors.append(f"[acceptance] validation.json lists non-existent files: {', '.join(stale_in_manifest)}")

    broken_count = 0
    for html_path in sorted(acc_root.rglob("*.html")):
        raw_html = html_path.read_text(encoding="utf-8")
        no_script = re.sub(r"<script\b[^>]*>.*?</script>", "", raw_html, flags=re.S | re.I)
        for m in re.finditer(r'(?:href|src)="([^"]+)"', no_script):
            target_url = m.group(1).strip()
            if target_url.startswith(("#", "http://", "https://", "mailto:", "data:", "javascript:")):
                continue
            rel_part = target_url.split("#", 1)[0].split("?", 1)[0]
            if not rel_part:
                continue
            resolved = (html_path.parent / rel_part).resolve()
            if not resolved.exists():
                broken_count += 1
                errors.append(
                    f"[acceptance] Broken link in {html_path.relative_to(repo_root).as_posix()}: '{target_url}'"
                )

    for md_path in sorted(acc_root.rglob("*.md")):
        raw_md = md_path.read_text(encoding="utf-8")
        for m in re.finditer(r"\[[^\]]+\]\(([^)]+)\)", raw_md):
            target_url = m.group(1).strip()
            if target_url.startswith(("#", "http://", "https://", "mailto:")):
                continue
            rel_part = target_url.split("#", 1)[0]
            if not rel_part:
                continue
            resolved = (md_path.parent / rel_part).resolve()
            if not resolved.exists():
                broken_count += 1
                errors.append(
                    f"[acceptance] Broken markdown link in {md_path.relative_to(repo_root).as_posix()}: '{target_url}'"
                )

    if val_data.get("broken_links") != broken_count:
        errors.append(
            f"[acceptance] validation.json broken_links={val_data.get('broken_links')} != actual {broken_count}"
        )

    reports_index = acc_root / "reports" / "index.html"
    if reports_index.is_file():
        idx_html = reports_index.read_text(encoding="utf-8")
        for html_path in sorted(acc_root.rglob("*.html")):
            if html_path.name == "index.html":
                continue
            expected_href = Path(
                re.sub(r"^reports/", "", html_path.relative_to(acc_root).as_posix())
                if html_path.is_relative_to(acc_root / "reports")
                else f"../{html_path.relative_to(acc_root).as_posix()}"
            ).as_posix()
            if f'href="{expected_href}"' not in idx_html:
                errors.append(
                    f"[acceptance] reports/index.html missing link to '{expected_href}'"
                )

    return f"acceptance({len(actual_files)} files, {broken_count} broken links)"


STRICT_SEMVER_RE = re.compile(r"^(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)$")


def check_version_sync(repo_root: Path, errors: List[str]) -> str:
    cmake_path = repo_root / "CMakeLists.txt"
    if not cmake_path.is_file():
        errors.append("[version-sync] Missing root CMakeLists.txt")
        return "version-sync(missing CMakeLists.txt)"
    cmake_text = cmake_path.read_text(encoding="utf-8")
    m_cmake = re.search(r"project\(\s*Cohavora\s+VERSION\s+([0-9A-Za-z._-]+)", cmake_text)
    if not m_cmake:
        errors.append("[version-sync] Could not parse project(Cohavora VERSION ...) in CMakeLists.txt")
        return "version-sync(unparsed)"
    canonical_version = m_cmake.group(1).strip()
    if not STRICT_SEMVER_RE.fullmatch(canonical_version):
        errors.append(
            f"[version-sync] CMakeLists.txt PROJECT_VERSION '{canonical_version}' is not strict X.Y.Z SemVer"
        )

    gradle_targets = [
        "android/app/build.gradle.kts",
        "android/plugin-ai-litert/build.gradle.kts",
        "android/plugin-ai-qnn/build.gradle.kts",
        "android/plugin-asr/build.gradle.kts",
        "samples/android_kernel_host/build.gradle.kts",
    ]
    checked = 1
    for rel in gradle_targets:
        p = repo_root / rel
        if not p.is_file():
            errors.append(f"[version-sync] Missing {rel}")
            continue
        m_ver = re.search(r'\bversionName\s*=\s*"([^"]+)"', p.read_text(encoding="utf-8"))
        if not m_ver:
            errors.append(f"[version-sync] Missing versionName in {rel}")
            continue
        checked += 1
        actual = m_ver.group(1).strip()
        if actual != canonical_version:
            errors.append(
                f"[version-sync] {rel} versionName='{actual}' does not match CMakeLists.txt VERSION '{canonical_version}'"
            )

    ohos_app = repo_root / "harmony" / "AppScope" / "app.json5"
    if not ohos_app.is_file():
        errors.append("[version-sync] Missing harmony/AppScope/app.json5")
    else:
        m_ohos = re.search(r'"versionName"\s*:\s*"([^"]+)"', ohos_app.read_text(encoding="utf-8"))
        if not m_ohos:
            errors.append("[version-sync] Missing versionName in harmony/AppScope/app.json5")
        else:
            checked += 1
            actual_ohos = m_ohos.group(1).strip()
            if actual_ohos != canonical_version:
                errors.append(
                    f"[version-sync] harmony/AppScope/app.json5 versionName='{actual_ohos}' "
                    f"does not match CMakeLists.txt VERSION '{canonical_version}'"
                )

    return f"version-sync({canonical_version}, {checked} manifests)"


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Verify client ABI boundaries, OHOS contracts, and i18n parity.")
    parser.add_argument(
        "--check",
        choices=["all", "jni-abi", "napi-abi", "ohos-gates", "android-fallbacks", "i18n", "acceptance", "version-sync"],
        default="all",
        help="Check scope to run (default: all)",
    )
    args = parser.parse_args(argv)

    repo_root = Path(__file__).resolve().parents[2]
    errors: List[str] = []
    summaries: List[str] = []

    if args.check in ("all", "jni-abi"):
        summaries.append(check_jni_abi(repo_root, errors))
    if args.check in ("all", "napi-abi"):
        summaries.append(check_napi_abi(repo_root, errors))
    if args.check in ("all", "ohos-gates"):
        summaries.append(check_ohos_gates(repo_root, errors))
    if args.check in ("all", "android-fallbacks"):
        summaries.append(check_android_fallbacks(repo_root, errors))
    if args.check in ("all", "i18n"):
        summaries.append(check_i18n(repo_root, errors, include_harmony=(args.check == "i18n")))
    if args.check in ("all", "acceptance"):
        summaries.append(check_acceptance_directory(repo_root, errors))
    if args.check in ("all", "version-sync"):
        summaries.append(check_version_sync(repo_root, errors))

    if errors:
        print(f"CLIENT CONTRACT CHECK FAILED ({len(errors)} issue(s)):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(f"CLIENT CONTRACT CHECK PASSED: {', '.join(summaries)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
