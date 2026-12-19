#!/usr/bin/env python3
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Synchronize GLSL ES2 shaders & C++ constants from src/visual_effects/ to web/theme_designer/src/generated_shaders.js.

Single source of truth:
  - src/visual_effects/shaders.h
  - src/visual_effects/effect.h
  - src/visual_effects/effect.cpp
  - src/visual_effects/theme_package.h
  - src/visual_effects/theme_package.cpp
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys


REQUIRED_UNIFORMS = (
    "base",
    "accent",
    "lightColor",
    "pointer",
    "sizeInfo",
    "action",
    "uOrigin",
    "uStyle",
    "uCustomBg",
    "uCustomGradA",
    "uCustomGradB",
    "uCustomFx",
    "uCustomFxColor",
    "uBgTex",
    "uCornerClip",
    "uViewport",
    "uTrail[24]",
)


def resolve_repo_root(explicit: str | None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    # web/theme_designer/scripts/sync_shaders.py -> parents[3] is Cohavora repo root
    return Path(__file__).resolve().parents[3]


def extract_raw_glsl(text: str, symbol: str) -> str:
    decl = re.compile(
        rf"inline\s+constexpr\s+char\s+{re.escape(symbol)}\s*\[\s*\]\s*=\s*((?:R\"glsl\(.*?\)glsl\"\s*)+);",
        re.DOTALL,
    )
    m = decl.search(text)
    if not m:
        raise ValueError(f"Could not extract GLSL declaration '{symbol}' from shaders.h")
    chunks = re.findall(r'R"glsl\((.*?)\)glsl"', m.group(1), re.DOTALL)
    if not chunks:
        raise ValueError(f"Could not extract GLSL raw literal chunks for '{symbol}' from shaders.h")
    joined = "".join(chunks)
    if ')glsl"' in joined or 'R"glsl(' in joined:
        raise ValueError(f"Unmerged raw string delimiter found in '{symbol}'")
    return joined


def extract_enum_members(text: str, enum_name: str) -> dict[str, int]:
    pattern = re.compile(
        rf"enum\s+class\s+{re.escape(enum_name)}(?:\s*:\s*[A-Za-z0-9_]+)?\s*\{{(.*?)\}}\s*;",
        re.DOTALL,
    )
    m = pattern.search(text)
    if not m:
        raise ValueError(f"Could not extract enum '{enum_name}'")
    body = re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.DOTALL)
    body = re.sub(r"//.*", "", body)
    result: dict[str, int] = {}
    next_val = 0
    for raw_item in body.split(","):
        item = raw_item.strip()
        if not item:
            continue
        if "=" in item:
            k, v = item.split("=", 1)
            key = k.strip()
            val = int(v.strip(), 0)
        else:
            key = item
            val = next_val
        result[key] = val
        next_val = val + 1
    return result


def extract_constexpr_int(text: str, name: str) -> int:
    pattern = re.compile(
        rf"constexpr\s+(?:size_t|int)\s+{re.escape(name)}\s*=\s*([^;]+);"
    )
    m = pattern.search(text)
    if not m:
        raise ValueError(f"Could not extract constexpr '{name}'")
    expr = m.group(1).strip()
    # Clean C++ integer suffixes like 20u, 1024u
    expr_clean = re.sub(r"(\d+)[uUlL]+\b", r"\1", expr)
    return int(eval(expr_clean, {"__builtins__": {}}, {}))


def extract_optional_constexpr_int(text: str, names: tuple[str, ...], default: int) -> int:
    for name in names:
        try:
            return extract_constexpr_int(text, name)
        except ValueError:
            continue
    return default


def extract_scene_profiles(effect_cpp: str, scenes: dict[str, int]) -> dict[str, dict[str, dict[str, float | int]]]:
    pattern = re.compile(
        r"Profile\s+profile\s*\(\s*Scene\s+scene\s*,\s*bool\s+mobile\s*\)\s*\{(.*?)\n\}",
        re.DOTALL,
    )
    m = pattern.search(effect_cpp)
    if not m:
        raise ValueError("Could not locate profile(Scene, bool) in effect.cpp")
    body = m.group(1)

    case_re = re.compile(
        r"((?:\s*case\s+Scene::\w+\s*:\s*)+)(?://[^\n]*\n\s*)*return\s+mobile\s*\?\s*Profile\s*\{([^}]+)\}\s*:\s*Profile\s*\{([^}]+)\}\s*;",
        re.DOTALL,
    )

    def parse_nums(raw: str) -> dict[str, float | int]:
        parts = [p.strip() for p in raw.split(",")]
        if len(parts) != 6:
            raise ValueError(f"Unexpected Profile initializer: {raw}")

        def num_val(s: str) -> float | int:
            s = s.rstrip("fF")
            if "." in s:
                return float(s)
            return int(s)

        return {
            "particles": int(num_val(parts[0])),
            "curves": int(num_val(parts[1])),
            "stars": int(num_val(parts[2])),
            "idleFps": int(num_val(parts[3])),
            "activeFps": int(num_val(parts[4])),
            "strength": float(num_val(parts[5])),
        }

    profiles: dict[str, dict[str, dict[str, float | int]]] = {}
    for cm in case_re.finditer(body):
        labels = re.findall(r"case\s+Scene::(\w+)\s*:", cm.group(1))
        mob = parse_nums(cm.group(2))
        desk = parse_nums(cm.group(3))
        for label in labels:
            profiles[label] = {"mobile": mob, "desktop": desk}

    missing = [name for name in scenes if name not in profiles]
    if missing:
        raise ValueError(f"Missing scene profiles in effect.cpp: {missing}")
    return profiles


def extract_mesh_constants(effect_cpp: str) -> dict[str, float | int]:
    a1 = re.search(r"kAlpha1\s*=\s*([0-9.]+)\s*;", effect_cpp)
    a2 = re.search(r"kAlpha2\s*=\s*([0-9.]+)\s*;", effect_cpp)
    if not a1 or not a2:
        raise ValueError("Could not extract R2 kAlpha1/kAlpha2 from effect.cpp")
    return {
        "kAlpha1": float(a1.group(1)),
        "kAlpha2": float(a2.group(1)),
    }


def verify_required_uniforms(vertex_src: str, fragment_src: str) -> None:
    combined = vertex_src + "\n" + fragment_src
    missing = [u for u in REQUIRED_UNIFORMS if u not in combined]
    if missing:
        raise ValueError(f"Shaders missing required uniforms: {missing}")


def extract_canonical_string_names(theme_cpp: str, fn_name: str, enum_name: str, enum_members: dict[str, int]) -> dict[str, str]:
    pattern = re.compile(
        rf"const\s+char\s*\*\s*{re.escape(fn_name)}\s*\([^)]*\)\s*\{{(.*?)\n\}}",
        re.DOTALL,
    )
    m = pattern.search(theme_cpp)
    if not m:
        raise ValueError(f"Could not extract '{fn_name}' from theme_package.cpp")
    body = m.group(1)

    # Parse `case Enum::Member: ... return "str";`
    case_block_re = re.compile(
        rf"((?:\s*(?:case\s+{re.escape(enum_name)}::\w+|default)\s*:\s*)+)return\s+\"([^\"]+)\"\s*;",
        re.DOTALL,
    )
    mapping: dict[str, str] = {}
    for cm in case_block_re.finditer(body):
        labels = re.findall(rf"{re.escape(enum_name)}::(\w+)", cm.group(1))
        val = cm.group(2)
        for lbl in labels:
            mapping[lbl] = val
    for member in enum_members:
        if member not in mapping:
            raise ValueError(f"{fn_name} missing canonical name for {enum_name}::{member}")
    return mapping


def build_payload(repo_root: Path) -> str:
    fx_dir = repo_root / "src" / "visual_effects"
    shaders_h = (fx_dir / "shaders.h").read_text(encoding="utf-8")
    effect_h = (fx_dir / "effect.h").read_text(encoding="utf-8")
    effect_cpp = (fx_dir / "effect.cpp").read_text(encoding="utf-8")
    pkg_h = (fx_dir / "theme_package.h").read_text(encoding="utf-8")
    pkg_cpp = (fx_dir / "theme_package.cpp").read_text(encoding="utf-8")

    vertex_src = extract_raw_glsl(shaders_h, "vertexShader")
    fragment_src = extract_raw_glsl(shaders_h, "fragmentShader")
    verify_required_uniforms(vertex_src, fragment_src)

    modes = extract_enum_members(effect_h, "Mode")
    # Mode::Moonlight (2) is retired/reserved; keep Simple=0, Nebula=1, Tide=3, Aurora=4, Orbit=5, Bokeh=6, Contours=7, Custom=8.
    modes.pop("Moonlight", None)
    scenes = extract_enum_members(effect_h, "Scene")
    states = extract_enum_members(effect_h, "State")
    qualities = extract_enum_members(effect_h, "Quality")
    blend_modes = extract_enum_members(effect_h, "BlendMode")

    layer_types = extract_enum_members(pkg_h, "LayerType")
    particle_motions = extract_enum_members(pkg_h, "ParticleMotion")
    particle_shapes = extract_enum_members(pkg_h, "ParticleShape")
    pointer_reactions = extract_enum_members(pkg_h, "PointerReaction")
    tone_policies = extract_enum_members(pkg_h, "TonePolicy")

    blend_names = extract_canonical_string_names(pkg_cpp, "blendModeName", "BlendMode", blend_modes)
    layer_names = extract_canonical_string_names(pkg_cpp, "layerTypeName", "LayerType", layer_types)
    motion_names = extract_canonical_string_names(pkg_cpp, "particleMotionName", "ParticleMotion", particle_motions)
    shape_names = extract_canonical_string_names(pkg_cpp, "particleShapeName", "ParticleShape", particle_shapes)
    reaction_names = extract_canonical_string_names(pkg_cpp, "pointerReactionName", "PointerReaction", pointer_reactions)
    tone_names = extract_canonical_string_names(pkg_cpp, "tonePolicyName", "TonePolicy", tone_policies)

    layer_types.pop("Moonlight", None)
    layer_names.pop("Moonlight", None)

    limits = {
        "maxArchiveBytes": extract_constexpr_int(pkg_h, "kMaxArchiveBytes"),
        "maxUnpackedBytes": extract_constexpr_int(pkg_h, "kMaxUnpackedBytes"),
        "maxLayers": extract_constexpr_int(pkg_h, "kMaxLayers"),
        "maxParticlesDesktop": extract_constexpr_int(pkg_h, "kMaxParticlesDesktop"),
        "maxParticlesMobile": extract_constexpr_int(pkg_h, "kMaxParticlesMobile"),
        "maxImagePixels": extract_constexpr_int(pkg_h, "kMaxImagePixels"),
        "maxShareCodeChars": extract_constexpr_int(pkg_h, "kMaxShareCodeChars"),
        "maxTrailPoints": extract_constexpr_int(effect_h, "kMaxTrailPoints"),
        "meshSegments": extract_constexpr_int(effect_h, "segments"),
        "meshMaxCurves": extract_optional_constexpr_int(effect_h, ("maxCurves", "kMaxCurves"), 96),
        "meshMaxParticles": extract_optional_constexpr_int(effect_h, ("maxParticles", "kMaxParticles"), 6000),
        "maxThemeJsonBytes": extract_constexpr_int(pkg_cpp, "kMaxThemeJsonBytes"),
        "maxShareJsonBytes": extract_constexpr_int(pkg_cpp, "kMaxShareJsonBytes"),
        "maxZipEntries": extract_constexpr_int(pkg_cpp, "kMaxZipEntries"),
    }

    profiles = extract_scene_profiles(effect_cpp, scenes)
    mesh_consts = extract_mesh_constants(effect_cpp)

    layer_defaults = {
        "type": "gradient",
        "visible": True,
        "locked": False,
        "opacity": 1.0,
        "blend": "normal",
        "speed": 1.0,
        "colorStart": "#08172E",
        "colorEnd": "#283363",
        "angle": 130.0,
        "scale": 1.0,
        "offsetX": 0.5,
        "offsetY": 0.5,
        "blurAmount": 0.0,
        "count": 550,
        "size": 3.0,
        "glow": 0.65,
        "spread": 0.25,
        "density": 1.0,
        "motion": "float",
        "shape": "dot",
        "reaction": "repel",
        "radius": 156.0,
        "strength": 0.8,
        "reboundMs": 750,
        "bezierPoints": [5.0, 78.0, 28.0, 6.0, 68.0, 94.0, 95.0, 19.0],
        "title": "",
        "assetPath": "",
    }

    schema = {
        "sharePrefix": "cohatheme1:",
        "limits": limits,
        "mesh": mesh_consts,
        "enums": {
            "Mode": modes,
            "Scene": scenes,
            "State": states,
            "Quality": qualities,
            "BlendMode": blend_modes,
            "LayerType": layer_types,
            "ParticleMotion": particle_motions,
            "ParticleShape": particle_shapes,
            "PointerReaction": pointer_reactions,
            "TonePolicy": tone_policies,
        },
        "canonicalNames": {
            "blend": blend_names,
            "layerType": layer_names,
            "motion": motion_names,
            "shape": shape_names,
            "reaction": reaction_names,
            "tonePolicy": tone_names,
        },
        "sceneProfiles": profiles,
        "layerDefaults": layer_defaults,
    }

    shaders_obj = {
        "vertex": vertex_src,
        "fragment": fragment_src,
    }

    lines = [
        "// AUTO-GENERATED FILE — DO NOT EDIT MANUALLY.",
        "// Generated by web/theme_designer/scripts/sync_shaders.py from:",
        "//   src/visual_effects/shaders.h",
        "//   src/visual_effects/effect.h",
        "//   src/visual_effects/effect.cpp",
        "//   src/visual_effects/theme_package.h",
        "//   src/visual_effects/theme_package.cpp",
        "(function (root, factory) {",
        "  if (typeof module === 'object' && module.exports) {",
        "    module.exports = factory();",
        "  } else {",
        "    root.CohavoraShaders = factory();",
        "  }",
        "})(typeof globalThis !== 'undefined' ? globalThis : this, function () {",
        "  'use strict';",
        f"  const SHADERS = Object.freeze({json.dumps(shaders_obj, indent=2, ensure_ascii=False)});",
        f"  const SCHEMA = Object.freeze({json.dumps(schema, indent=2, ensure_ascii=False)});",
        "  return Object.freeze({ SHADERS, SCHEMA });",
        "});",
        "",
    ]
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Sync Cohavora GLSL shaders & schema to Web Theme Designer.")
    parser.add_argument("--repo", default=None, help="Path to Cohavora repository root.")
    parser.add_argument("--check", action="store_true", help="Verify generated_shaders.js is up to date without writing.")
    parser.add_argument("--quiet", action="store_true", help="Suppress informational output.")
    args = parser.parse_args(argv)

    repo_root = resolve_repo_root(args.repo)
    target = repo_root / "web" / "theme_designer" / "src" / "generated_shaders.js"
    generated = build_payload(repo_root)

    if args.check:
        if not target.is_file():
            print(f"MISSING: {target}", file=sys.stderr)
            return 1
        current = target.read_text(encoding="utf-8")
        if current != generated:
            print(f"OUT_OF_SYNC: {target} differs from src/visual_effects/*", file=sys.stderr)
            return 1
        if not args.quiet:
            print(f"OK: {target} is in sync with src/visual_effects/")
        return 0

    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(generated, encoding="utf-8", newline="\n")
    if not args.quiet:
        print(f"WROTE: {target} ({len(generated)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
