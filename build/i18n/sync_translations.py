#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Unified multi-platform translation extractor, validator, and emitter for Cohavora.

Reads `build/i18n/locales.json` as the single source of truth for the 17 supported
locales. Extracts bilingual (en, zh) source pairs from:
  - Desktop Qt: src/ui/translations/cohavora_zh_CN.ts
  - Android:    android/*/src/main/res/values{,-zh}/strings.xml
  - HarmonyOS:  harmony/**/resources/{en_US,zh_CN}/element/string.json
                harmony/core_model/src/main/ets/AppStrings.ets
                harmony/feature_{home,contacts,auth,settings}/src/main/ets/*Strings.ets
                harmony/{feature_meeting,core_media,entry,feature_share,feature_whiteboard,feature_annotation}/src/main/ets/*Strings.ets

Subcommands:
  extract --tm-dir <dir>
  validate --tm-dir <dir> [--locale <id> | --all]
  emit --tm-dir <dir> [--locale <id> | --all]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import sys
import xml.etree.ElementTree as ET
import zlib
from xml.sax.saxutils import escape as xml_escape

ROOT = pathlib.Path(__file__).resolve().parents[2]
LOCALES_CFG = ROOT / "build" / "i18n" / "locales.json"

QT_PH_RE = re.compile(r"%L?([1-9][0-9]?)")
ANDROID_SPEC_RE = re.compile(r"%(?:(\d+)\$)?[-#+ 0,(]*(?:\d+)?(?:\.\d+)?[a-zA-Z]")
BRACE_PH_RE = re.compile(r"\{([0-9]+)\}")


def load_locales() -> list[dict]:
    return json.loads(LOCALES_CFG.read_text(encoding="utf-8"))["locales"]


def target_locales(all_locs: list[dict], only: str | None) -> list[dict]:
    targets = [l for l in all_locs if l["id"] not in ("en_US", "zh_CN")]
    if only:
        targets = [l for l in targets if l["id"] == only]
        if not targets:
            raise SystemExit(f"Unknown target locale: {only}")
    return targets


def unescape_js_sq(s: str) -> str:
    out = []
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


def unescape_android_xml(raw: str) -> str:
    trimmed = raw.strip()
    if len(trimmed) >= 2 and trimmed.startswith('"') and trimmed.endswith('"'):
        s = trimmed[1:-1]
    else:
        s = raw
    out = []
    i = 0
    n = len(s)
    while i < n:
        c = s[i]
        if c == "\\" and i + 1 < n:
            nxt = s[i + 1]
            if nxt == "n":
                out.append("\n")
            elif nxt == "t":
                out.append("\t")
            elif nxt in ("'", '"', "\\"):
                out.append(nxt)
            else:
                out.append(nxt)
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def escape_android_xml(text: str, formatted: bool = True) -> str:
    # Escape backslashes, quotes, XML chars, newlines, tabs, and bare % when formatted
    s = text.replace("\\", "\\\\")
    s = s.replace("\r\n", "\n").replace("\r", "\n")
    s = s.replace("\n", "\\n").replace("\t", "\\t")
    s = s.replace("'", "\\'").replace('"', '\\"')
    # XML entity escaping
    s = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    # Protect literal leading/trailing spaces with quotes? Avoid unless needed.
    # For formatted strings, ensure bare '%' not part of a valid specifier becomes '%%'
    if formatted:
        # Already valid %% stays %%, valid specifiers stay intact
        out = []
        i = 0
        n = len(s)
        while i < n:
            if s[i] == "%":
                if i + 1 < n and s[i + 1] == "%":
                    out.append("%%")
                    i += 2
                    continue
                m = ANDROID_SPEC_RE.match(s, i)
                if m:
                    out.append(m.group(0))
                    i = m.end()
                    continue
                out.append("%%")
                i += 1
            else:
                out.append(s[i])
                i += 1
        s = "".join(out)
    return s


def extract_ph_sig(text: str, kind: str, formatted: bool = True) -> list[str]:
    if kind == "qt":
        return sorted(set(QT_PH_RE.findall(text)))
    if kind == "android":
        if not formatted:
            return []
        no_esc = text.replace("%%", "")
        specs = []
        for m in ANDROID_SPEC_RE.finditer(no_esc):
            pos = m.group(1) or str(len(specs) + 1)
            conv = m.group(0)[-1]
            specs.append(f"{pos}:{conv}")
        return sorted(specs)
    if kind == "ohos":
        braces = sorted(f"{{{x}}}" for x in BRACE_PH_RE.findall(text))
        percents = sorted(m.group(0) for m in re.finditer(r"%(?:[1-9]\$)?[sd]", text))
        return braces + percents
    return []


def ph_key(en: str, zh: str, kind: str, formatted: bool = True) -> str:
    sig_list = extract_ph_sig(en, kind, formatted)
    sig = "|".join(sig_list)
    # Cross-platform dedup: placeholder-free strings share one translation key
    scope = kind if sig_list else "plain"
    raw = f"{scope}\x00{int(formatted)}\x00{sig}\x00{en}\x00{zh}"
    return hashlib.sha1(raw.encode("utf-8")).hexdigest()[:16]


def parse_all_sources():
    desktop_items = []
    android_items = []
    ohos_res_items = []
    ohos_raw_items = []

    # 1. Desktop Qt TS
    ts_path = ROOT / "src" / "ui" / "translations" / "cohavora_zh_CN.ts"
    ts_tree = ET.parse(ts_path)
    ts_root = ts_tree.getroot()
    for ctx in ts_root.findall("context"):
        ctx_name = ctx.findtext("name") or ""
        for msg in ctx.findall("message"):
            src_el = msg.find("source")
            tr_el = msg.find("translation")
            if src_el is None or tr_el is None:
                continue
            en = src_el.text or ""
            zh = tr_el.text or ""
            numerus = msg.attrib.get("numerus") == "yes"
            if numerus:
                # Preserve numerus forms as individual entries
                continue
            if not en.strip():
                continue
            desktop_items.append({
                "context": ctx_name,
                "en": en,
                "zh": zh,
                "kind": "qt",
                "formatted": True,
                "ph": extract_ph_sig(en, "qt", True),
                "tm_id": ph_key(en, zh, "qt", True),
            })

    # 2. Android XMLs (13 modules)
    android_root = ROOT / "android"
    for mod_dir in sorted(p for p in android_root.iterdir() if p.is_dir()):
        en_file = mod_dir / "src" / "main" / "res" / "values" / "strings.xml"
        zh_file = mod_dir / "src" / "main" / "res" / "values-zh" / "strings.xml"
        if not (en_file.is_file() and zh_file.is_file()):
            continue
        en_root = ET.parse(en_file).getroot()
        zh_root = ET.parse(zh_file).getroot()
        zh_map = {}
        for el in zh_root.findall("string"):
            zh_map[el.attrib["name"]] = unescape_android_xml("".join(el.itertext()))
        for el in en_root.findall("string"):
            name = el.attrib["name"]
            formatted = el.attrib.get("formatted", "true") != "false"
            translatable = el.attrib.get("translatable", "true") != "false"
            raw_en = "".join(el.itertext())
            en = unescape_android_xml(raw_en)
            zh = zh_map.get(name, en)
            android_items.append({
                "module": mod_dir.name,
                "name": name,
                "en": en,
                "zh": zh,
                "raw_en": raw_en,
                "formatted": formatted,
                "translatable": translatable,
                "kind": "android",
                "ph": extract_ph_sig(raw_en, "android", formatted),
                "tm_id": ph_key(en, zh, "android", formatted) if translatable else "",
            })

    # 3. HarmonyOS resources/*/element/string.json
    ohos_root = ROOT / "harmony"
    ohos_mods = [ohos_root / "AppScope"] + sorted(
        p for p in ohos_root.iterdir()
        if p.is_dir() and (p.name == "entry" or p.name.startswith("core_") or p.name.startswith("feature_"))
    )
    for mod in ohos_mods:
        res_base = mod / "resources" if mod.name == "AppScope" else mod / "src" / "main" / "resources"
        en_p = res_base / "en_US" / "element" / "string.json"
        zh_p = res_base / "zh_CN" / "element" / "string.json"
        if not (en_p.is_file() and zh_p.is_file()):
            continue
        en_list = json.loads(en_p.read_text(encoding="utf-8")).get("string", [])
        zh_map = {
            str(item["name"]): str(item.get("value", ""))
            for item in json.loads(zh_p.read_text(encoding="utf-8")).get("string", [])
            if "name" in item
        }
        for item in en_list:
            name = str(item["name"])
            en = str(item.get("value", ""))
            zh = zh_map.get(name, en)
            ohos_res_items.append({
                "module": mod.name,
                "name": name,
                "en": en,
                "zh": zh,
                "kind": "ohos",
                "formatted": True,
                "ph": extract_ph_sig(en, "ohos", True),
                "tm_id": ph_key(en, zh, "ohos", True) if en != "Cohavora" else "",
            })

    # 4. HarmonyOS rawfile/i18n entries (Map-based + refactored getOr/formatOr)
    SQ = r"'(?:\\.|[^'\\])*'"
    map_sources = [
        ("", "reg", ohos_root / "core_model/src/main/ets/AppStrings.ets"),
        ("home.", "addHomeStr", ohos_root / "feature_home/src/main/ets/HomeStrings.ets"),
        ("contacts.", "addContactsStr", ohos_root / "feature_contacts/src/main/ets/ContactsStrings.ets"),
        ("auth.", "addAuthStr", ohos_root / "feature_auth/src/main/ets/AuthStrings.ets"),
        ("settings.", "addSetStr", ohos_root / "feature_settings/src/main/ets/SettingsStrings.ets"),
    ]
    seen_ohos_keys = set()
    for prefix, fn_name, p in map_sources:
        txt = p.read_text(encoding="utf-8")
        for m in re.finditer(rf"\b{fn_name}\(\s*({SQ})\s*,\s*({SQ})\s*,\s*({SQ})\s*\)", txt):
            k = prefix + unescape_js_sq(m.group(1)[1:-1])
            zh = unescape_js_sq(m.group(2)[1:-1])
            en = unescape_js_sq(m.group(3)[1:-1])
            if k in seen_ohos_keys:
                continue
            seen_ohos_keys.add(k)
            ohos_raw_items.append({
                "key": k,
                "en": en,
                "zh": zh,
                "kind": "ohos",
                "formatted": True,
                "ph": extract_ph_sig(en, "ohos", True),
                "tm_id": ph_key(en, zh, "ohos", True) if en != "Cohavora" else "",
            })

    getor_files = [
        ohos_root / "feature_meeting/src/main/ets/MeetingStrings.ets",
        ohos_root / "core_media/src/main/ets/CoreMediaStrings.ets",
        ohos_root / "entry/src/main/ets/EntryStrings.ets",
        ohos_root / "feature_share/src/main/ets/ShareStrings.ets",
        ohos_root / "feature_whiteboard/src/main/ets/WhiteboardStrings.ets",
        ohos_root / "feature_annotation/src/main/ets/AnnotationStrings.ets",
    ]
    for p in getor_files:
        txt = p.read_text(encoding="utf-8")
        for m in re.finditer(rf"AppStrings\.(?:getOr|formatOr)\(\s*({SQ})\s*,\s*({SQ})\s*,\s*({SQ})", txt):
            k = unescape_js_sq(m.group(1)[1:-1])
            zh = unescape_js_sq(m.group(2)[1:-1])
            en = unescape_js_sq(m.group(3)[1:-1])
            if k in seen_ohos_keys:
                continue
            seen_ohos_keys.add(k)
            ohos_raw_items.append({
                "key": k,
                "en": en,
                "zh": zh,
                "kind": "ohos",
                "formatted": True,
                "ph": extract_ph_sig(en, "ohos", True),
                "tm_id": ph_key(en, zh, "ohos", True) if en != "Cohavora" else "",
            })

    return desktop_items, android_items, ohos_res_items, ohos_raw_items


def is_skip_translation(en: str, zh: str) -> bool:
    s = en.strip()
    if not s:
        return True
    # Pure brand/codec/symbol/number/placeholder
    if s in ("Cohavora", "LiveKit", "WebRTC", "H.264", "H.265", "VP8", "VP9", "AV1", "E2EE", "HTTPS", "HTTP", "SSL", "TLS", "OK", "ID", "URL", "JWT", "API", "AI", "ASR", "WAV", "PNG", "JPG", "SVG", "PDF", "JSON", "CSV", "MD", "UI", "FPS", "KB", "MB", "GB", "ms", "Hz", "kHz", "dB", "NVENC", "QSV", "AMF", "VAAPI", "RTMP", "RTSP", "SDP", "ICE", "STUN", "TURN", "CPU", "GPU", "RAM", "RTT", "QoS", "BWE", "PLC", "AEC", "AGC", "NS", "RNNoise", "GTCRN", "ONNX", "Vosk", "HUKS", "AssetStore"):
        return True
    if en == zh and not re.search(r"[A-Za-z]{3,}", en):
        return True
    return False


def cmd_extract(args):
    tm_dir = pathlib.Path(args.tm_dir).resolve()
    tm_dir.mkdir(parents=True, exist_ok=True)
    desktop_items, android_items, ohos_res_items, ohos_raw_items = parse_all_sources()

    unique_map: dict[str, dict] = {}
    for bucket in (desktop_items, android_items, ohos_res_items, ohos_raw_items):
        for item in bucket:
            tid = item.get("tm_id") or ""
            if not tid:
                continue
            if is_skip_translation(item["en"], item["zh"]):
                continue
            if tid not in unique_map:
                unique_map[tid] = {
                    "id": tid,
                    "en": item["en"],
                    "zh": item["zh"],
                    "kind": item["kind"],
                    "formatted": item["formatted"],
                    "ph": item["ph"],
                }

    unique_list = list(unique_map.values())
    catalog = {
        "counts": {
            "desktop": len(desktop_items),
            "android": len(android_items),
            "ohos_res": len(ohos_res_items),
            "ohos_raw": len(ohos_raw_items),
            "total_occurrences": len(desktop_items) + len(android_items) + len(ohos_res_items) + len(ohos_raw_items),
            "unique_translatable": len(unique_list),
        },
        "entries": unique_list,
    }
    out_path = tm_dir / "source_catalog.json"
    out_path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps(catalog["counts"], ensure_ascii=False, indent=2))


def validate_one(entry: dict, translated: str) -> str | None:
    if not isinstance(translated, str) or not translated.strip():
        return "empty"
    kind = entry["kind"]
    expected_ph = sorted(entry["ph"])
    actual_ph = sorted(extract_ph_sig(translated, kind, entry["formatted"]))
    if expected_ph != actual_ph:
        return f"ph_mismatch expected={expected_ph} actual={actual_ph}"
    if kind == "android" and entry["formatted"] and len(expected_ph) >= 2:
        no_esc = translated.replace("%%", "")
        if any(m.group(1) is None for m in ANDROID_SPEC_RE.finditer(no_esc)):
            return "android_non_positional_multi_placeholder"
    return None


def cmd_validate(args):
    tm_dir = pathlib.Path(args.tm_dir).resolve()
    catalog = json.loads((tm_dir / "source_catalog.json").read_text(encoding="utf-8"))
    entries = catalog["entries"]
    locs = target_locales(load_locales(), args.locale)
    ok = True
    for loc in locs:
        p = tm_dir / f"{loc['id']}.json"
        if not p.is_file():
            print(f"[MISSING] {loc['id']}: {p}")
            ok = False
            continue
        data = json.loads(p.read_text(encoding="utf-8"))
        bad = []
        missing = 0
        for e in entries:
            val = data.get(e["id"])
            if val is None:
                missing += 1
                continue
            err = validate_one(e, val)
            if err:
                bad.append((e["id"], err, e["en"][:40]))
        print(f"[{loc['id']}] total={len(entries)} present={len(data)} missing={missing} invalid={len(bad)}")
        if missing or bad:
            ok = False
            for tid, err, sample in bad[:10]:
                print(f"  INVALID {tid} ({sample!r}): {err}")
    if not ok:
        raise SystemExit(1)
    print("ALL_TM_VALID")


def emit_qt_ts(loc: dict, tm: dict[str, str], desktop_items: list[dict]):
    ts_in = ROOT / "src" / "ui" / "translations" / "cohavora_zh_CN.ts"
    ts_out = ROOT / "src" / "ui" / "translations" / loc["qt_ts"]
    tree = ET.parse(ts_in)
    root = tree.getroot()
    root.attrib["language"] = loc["id"]
    for ctx in root.findall("context"):
        for msg in ctx.findall("message"):
            src_el = msg.find("source")
            tr_el = msg.find("translation")
            if src_el is None or tr_el is None:
                continue
            en = src_el.text or ""
            # Look up exact zh from original zh_CN.ts
            zh = tr_el.text or ""
            if not en.strip() or is_skip_translation(en, zh):
                tr_el.text = en
                tr_el.attrib.pop("type", None)
                continue
            tid = ph_key(en, zh, "qt", True)
            tr_text = tm.get(tid, en)
            tr_el.text = tr_text
            tr_el.attrib.pop("type", None)
    # Write formatted TS XML matching Qt Linguist header
    xml_body = ET.tostring(root, encoding="unicode")
    content = '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n' + xml_body + "\n"
    ts_out.write_text(content, encoding="utf-8")


def emit_android_xml(loc: dict, tm: dict[str, str], android_items: list[dict]):
    vdir = loc["android_values_dir"]
    by_mod: dict[str, list[dict]] = {}
    for item in android_items:
        by_mod.setdefault(item["module"], []).append(item)
    for mod, items in sorted(by_mod.items()):
        out_file = ROOT / "android" / mod / "src" / "main" / "res" / vdir / "strings.xml"
        out_file.parent.mkdir(parents=True, exist_ok=True)
        lines = ['<?xml version="1.0" encoding="utf-8"?>', "<resources>"]
        for item in items:
            name = item["name"]
            formatted = item["formatted"]
            attrs = f'name="{name}"'
            if not formatted:
                attrs += ' formatted="false"'
            if not item["translatable"]:
                attrs += ' translatable="false"'
            if not item["translatable"] or is_skip_translation(item["en"], item["zh"]):
                val = item["raw_en"]
            else:
                tr_text = tm.get(item["tm_id"], item["en"])
                val = escape_android_xml(tr_text, formatted=formatted)
            lines.append(f"    <string {attrs}>{val}</string>")
        lines.append("</resources>")
        out_file.write_text("\n".join(lines) + "\n", encoding="utf-8")


def emit_ohos_res(loc: dict, tm: dict[str, str], ohos_res_items: list[dict]):
    ohos_res = loc["ohos_res"]
    by_mod: dict[str, list[dict]] = {}
    for item in ohos_res_items:
        by_mod.setdefault(item["module"], []).append(item)
    for mod, items in sorted(by_mod.items()):
        if mod == "AppScope":
            out_file = ROOT / "harmony" / "AppScope" / "resources" / ohos_res / "element" / "string.json"
        else:
            out_file = ROOT / "harmony" / mod / "src" / "main" / "resources" / ohos_res / "element" / "string.json"
        out_file.parent.mkdir(parents=True, exist_ok=True)
        entries = []
        for item in items:
            if not item["tm_id"] or is_skip_translation(item["en"], item["zh"]):
                val = item["en"]
            else:
                val = tm.get(item["tm_id"], item["en"])
            entries.append({"name": item["name"], "value": val})
        out_file.write_text(
            json.dumps({"string": entries}, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )


def emit_ohos_rawfile(loc: dict, tm: dict[str, str], ohos_raw_items: list[dict]):
    raw_dir = ROOT / "harmony" / "entry" / "src" / "main" / "resources" / "rawfile" / "i18n"
    raw_dir.mkdir(parents=True, exist_ok=True)
    pairs = []
    for item in ohos_raw_items:
        if not item["tm_id"] or is_skip_translation(item["en"], item["zh"]):
            val = item["en"]
        else:
            val = tm.get(item["tm_id"], item["en"])
        pairs.append([item["key"], val])
    payload = json.dumps(pairs, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    out_file = raw_dir / f"{loc['id']}.json.z"
    out_file.write_bytes(zlib.compress(payload, level=9))
    legacy_file = raw_dir / f"{loc['id']}.json"
    if legacy_file.exists():
        legacy_file.unlink()


def cmd_emit(args):
    tm_dir = pathlib.Path(args.tm_dir).resolve()
    desktop_items, android_items, ohos_res_items, ohos_raw_items = parse_all_sources()
    locs = target_locales(load_locales(), args.locale)
    for loc in locs:
        p = tm_dir / f"{loc['id']}.json"
        if not p.is_file():
            raise SystemExit(f"Missing TM file for {loc['id']}: {p}")
        tm = json.loads(p.read_text(encoding="utf-8"))
        emit_qt_ts(loc, tm, desktop_items)
        emit_android_xml(loc, tm, android_items)
        emit_ohos_res(loc, tm, ohos_res_items)
        emit_ohos_rawfile(loc, tm, ohos_raw_items)
        print(f"Emitted all assets for {loc['id']}")


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="cmd", required=True)
    p_ext = sub.add_parser("extract")
    p_ext.add_argument("--tm-dir", required=True)
    p_val = sub.add_parser("validate")
    p_val.add_argument("--tm-dir", required=True)
    p_val.add_argument("--locale")
    p_val.add_argument("--all", action="store_true")
    p_emit = sub.add_parser("emit")
    p_emit.add_argument("--tm-dir", required=True)
    p_emit.add_argument("--locale")
    p_emit.add_argument("--all", action="store_true")
    args = parser.parse_args()
    if args.cmd == "extract":
        cmd_extract(args)
    elif args.cmd == "validate":
        cmd_validate(args)
    elif args.cmd == "emit":
        cmd_emit(args)


if __name__ == "__main__":
    main()
