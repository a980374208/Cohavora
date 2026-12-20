# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Export the desktop client's declarative style and renderer inputs to the offline designer."""
from __future__ import annotations

import json
from pathlib import Path
import re


def require(pattern: str, source: str, label: str) -> re.Match:
    match = re.search(pattern, source, re.S)
    if not match:
        raise ValueError(f"Cannot synchronize {label}: unsupported or missing C++ declaration")
    return match


def body(source, name):
    return require(rf"\b{name}\s*\{{(.*?)\n\}};", source, name)[1]


def without_comments(source):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.S)


def layer_defaults(header, names):
    # Keep source order for stable snapshots. Reject new wire types instead of
    # silently serializing a C++ expression as a JSON string.
    result = {}
    for statement in without_comments(body(header, "LayerSpec")).split(";"):
        statement = statement.strip()
        if not statement or statement.startswith("std::vector<"):
            continue
        if statement.startswith("std::array<"):
            field, values = require(r">\s*(\w+)\s*\{([^}]+)\}", statement, statement).groups()
            result[field] = [float(v.strip().rstrip("f")) for v in values.split(",")]
            continue
        kind, name, value = require(r"^(\w+(?:::\w+)?)\s+(\w+)(?:\s*=\s*(.+))?$",
                                    statement, statement).groups()
        if kind == "std::string" and value is None:
            result[name] = ""
        elif kind == "uint32_t" and value.startswith("0xFF"):
            result[name] = "#" + value[4:].rstrip("u").upper()
        elif kind == "bool" and value in ("true", "false"):
            result[name] = value == "true"
        elif kind in ("float", "int"):
            result[name] = (float if kind == "float" else int)(value.rstrip("f"))
        else:
            result[name] = names[kind][value.split("::")[1]]
    return result


def design_tokens(ui: Path):
    def read(file):
        return without_comments((ui / file).read_text(encoding="utf-8"))

    theme = read("app_theme.cpp")
    roles = [key.strip() for key in body(read("app_theme.h"), "ColorRole").split(",") if key.strip()]
    colors = {}
    for tone in ("light", "dark", "teal"):
        values = re.findall(r'"(#[\da-fA-F]{6})"', require(
            rf"Colors\s+{tone}\s*=\s*\{{(.*?)\}};", theme, tone)[1])
        colors[tone] = dict(zip(roles, values, strict=True))

    header = read("style/design_tokens.h")
    style = read("style/design_tokens.cpp")
    fields = re.findall(r"\bint\s+(\w+)\s*=", body(header, "ControlMetrics"))
    metrics = {}
    for variant in ("Compact", "Normal", "Large"):
        values = require(rf"case SizeVariant::{variant}:\s*(?:default:\s*)?"
                         r"return ControlMetrics\s*\{(.*?)\};", style, variant)[1]
        metrics[variant] = dict(zip(fields, (int(v) for v in values.split(",") if v.strip()), strict=True))
    fonts = {}
    for key, size, weight in re.findall(r"k(\w+)\s*=\s*makePixelFont\((\d+),\s*QFont::(\w+)\)", style):
        fonts[key] = [int(size), {"Normal": 400, "DemiBold": 600, "Bold": 700}[weight]]
    if not {"Caption", "Body", "Subtitle", "Title"} <= fonts.keys():
        raise ValueError("Missing client typography roles")

    glass = {}
    for role in ("header", "sidebar", "card", "toolbar", "banner", "input", "bubble", "popup"):
        key, dark, light = require(
            rf"{role}Base\s*=\s*resolvedBase\(g_customGlassOverrides\.(\w+),\s*"
            r"(?:isDark\s*\?\s*([\d.]+)\s*:\s*)?([\d.]+)\)", style, role).groups()
        scale = 1.
        if role == "popup":
            scale, lo, hi = map(float, require(
                r"popupAlpha\s*=\s*std::clamp\(popupBase\s*\+\s*delta\s*\*\s*([\d.]+),\s*([\d.]+),\s*([\d.]+)", style, role).groups())
        else:
            lo, hi = map(float, require(
                rf"{role}Alpha\s*=\s*adjusted\({role}Base,\s*([\d.]+),\s*([\d.]+)\)", style, role).groups())
        glass[role] = dict(key=key, light=float(light), dark=float(dark or light), min=lo, max=hi, scale=scale)
    settings = read("settings_dialog.cpp")
    panel = {k.lower(): int(require(rf"k{k}PanelOpacityPercent\s*=\s*(\d+)", settings, k)[1])
             for k in ("Base", "Min", "Max")}
    edge = require(r"palette.border\s*=\s*withOpacity\(baseBorder,\s*isDark\s*\?\s*([\d.]+)\s*:\s*([\d.]+)", style, "border")
    return dict(colors=colors, metrics=metrics, fonts=fonts, glass=glass, panel=panel,
                borderAlpha=dict(dark=float(edge[1]), light=float(edge[2])))


def draw_limits(renderer: str):
    # Minima are applied against the actual scene profile at draw time.
    block = require(r"int curveBudget = 0;(.*?)curveBudget = \(std::min\)\(origCurves", without_comments(renderer), "draw budgets")[1]
    branches = re.findall(r"if\s*\(effFrame.mode == Mode::(\w+)\)\s*\{([^{}]+)\}", block)
    limits = {}
    for mode, branch in branches:
        entry = {}
        for key, field in (("particles", "baseParticleBudget"), ("curves", "curveBudget"), ("stars", "starBudget")):
            expr = require(rf"{field}\s*=\s*([^;]+);", branch, mode + "." + field)[1]
            nums = list(map(int, re.findall(r"\d+", expr)))
            if len(nums) == 1:
                entry[key] = dict(desktop=nums[0], mobile=nums[0])
            elif len(nums) == 2 and "effFrame.mobile" in expr:
                entry[key] = dict(desktop=nums[1], mobile=nums[0])
            elif len(nums) == 3 and "Scene::RoomPerimeter" in expr:
                entry[key] = dict(desktop=nums[2], mobile=nums[1], room=nums[0])
            else:
                raise ValueError(f"Unknown draw budget: {expr}")
            entry[key]["bounded"] = "std::min" in expr
        limits[mode] = entry
    if not {"Nebula", "Aurora", "Bokeh", "Tide", "Contours"} <= limits.keys():
        raise ValueError("Missing renderer draw budgets")
    # The renderer's final else covers Orbit and generic shader modes.
    overrides = {}
    for scene, mobile_only, content in re.findall(
            r"if\s*\(effFrame.scene == Scene::(\w+)(\s*&& !effFrame.mobile)?\)\s*\{([^{}]+)\}", block):
        override = {}
        for key in ("Curves", "Particles"):
            mobile, desktop = require(
                rf"orig{key}\s*=\s*(?:effFrame.mobile\s*\?\s*(\d+)\s*:\s*)?(\d+);", content, scene).groups()
            override[key.lower()] = dict(desktop=int(desktop))
            if not mobile_only:
                override[key.lower()]["mobile"] = int(mobile or desktop)
        overrides[scene] = override
    if "FullWindow" not in overrides:
        raise ValueError("Missing FullWindow budgets")
    caps = require(r"curveBudget\s*=\s*\(std::min\)\(origCurves,\s*(\d+)\);\s*"
                   r"baseParticleBudget\s*=\s*\(std::min\)\(origParticles,\s*(\d+)\);\s*"
                   r"starBudget\s*=\s*std::clamp\(p.stars,\s*0,\s*(\d+)\)", renderer, "generic budgets")
    return dict(modes=limits, overrides=overrides,
                caps=dict(zip(("curves", "particles", "stars"), map(int, caps.groups()), strict=True)))


def mesh_and_motion(effect):
    stars = re.findall(r"quad\(3,\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f\);", effect)
    if not stars:
        raise ValueError("Missing Mesh star coordinates")
    motion = {
        "moveThreshold": r"const bool moved = [^;]*>= \(([\d.]+)f",
        "cooldown": r"emitCooldown_ = ([\d.]+)f;",
        "pointerRate": r"const float f = 1.f - std::exp\(-dt \* ([\d.]+)f\)",
        "influenceRate": r"frame.influence \+=.*?std::exp\(-dt \* ([\d.]+)f\)",
        "decay": r"trailDecay = std::exp\(-dt \* ([\d.]+)f\)",
        "cutoff": r"tp.strength < ([\d.]+)f",
    }
    return {
        "stars": [list(map(float, pt)) for pt in stars],
        "motion": {key: float(require(expr, effect, key)[1]) for key, expr in motion.items()},
    }


def client_payload(root: Path, extract_glsl):
    data = design_tokens(root / "src/ui")
    data.update(mesh_and_motion((root / "src/visual_effects/effect.cpp").read_text(encoding="utf-8")))
    shaders = (root / "src/visual_effects/shaders.h").read_text(encoding="utf-8")
    data["shaders"] = {key: extract_glsl(shaders, key+"Shader") for key in (
        "customQuadVertex", "customQuadFragment", "customParticleVertex", "customParticleFragment")}

    package = (root / "src/visual_effects/theme_package.h").read_text(encoding="utf-8")
    policy = (root / "src/visual_effects/theme_package.cpp").read_text(encoding="utf-8")
    data["darkThreshold"] = float(require(r"userPreferred != EffectiveTone::Dark && luma < ([\d.]+)f", policy, "auto tone")[1])
    data["roomTint"] = {}
    for role, source, var in (("notice", "meeting_encryption_panel.h", "tint"),
                              ("header", "room_top_bar_widget.cpp", "veil")):
        text = (root / "src/ui" / source).read_text(encoding="utf-8")
        values = require(rf"{var}\.setAlpha\(isDark \? (\d+) : (\d+)\)", text, role)
        data["roomTint"][role] = dict(dark=int(values[1]), light=int(values[2]))
    data["limits"] = {}
    for key, name in (("maxGradientStops", "MaxGradientStops"), ("maxKeyframesPerLayer", "MaxKeyframesPerLayer"),
                      ("minDurationSec", "MinTimelineDurationSec"), ("maxDurationSec", "MaxTimelineDurationSec")):
        value = require(rf"constexpr (?:float|int) k{name}\s*=\s*([0-9.]+)f?;", package, name)[1]
        data["limits"][key] = float(value) if "." in value else int(value)
    data["draw"] = draw_limits((root / "src/visual_effects/renderer.h").read_text(encoding="utf-8"))
    for uniform, capacity in (("uStops", data["limits"]["maxGradientStops"]),
                              ("uTrail", int(require(r"kMaxTrailPoints\s*=\s*(\d+)", (root / "src/visual_effects/effect.h").read_text(encoding="utf-8"), "trail")[1]))):
        sizes = re.findall(rf"uniform\s+(?:SHARED\s+)?vec4\s+{uniform}\[(\d+)\]", shaders)
        if not sizes or any(int(size) != capacity for size in sizes):
            raise ValueError(f"{uniform} array capacity disagrees with C++")
    return ("// Offline client snapshot. Refresh with scripts/sync_shaders.py.\n"
            "(function (root, data) {\n"
            "  if (typeof module === 'object' && module.exports) module.exports = data;\n"
            "  else root.CohavoraClientTheme = data;\n"
            "})(globalThis, " + json.dumps(data, indent=2, ensure_ascii=False) + ");\n")
