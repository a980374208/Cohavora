# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Normalized client performance scoring engine (scheme 3 + PassMark dual-anchor 2A).

Pure stdlib, read-only, zero machine-specific paths. Provides:
  1. Single-source PassMark baseline resolution (manual override -> PCI/model catalog
     with damped throttle calibration -> composite v2 micro-benchmark regression)
  2. Cross-version homologous efficiency indices (e_cpu_per_mpixel, e_gpu_per_mpixel)
  3. 5-dimension 0..100 score normalized to PassMark reference-machine compute cost
     (with RAW_UNCALIBRATED fallback), scenario weights, weakest-link cap, and hard gates
  4. Top-3 module attribution from thread roles / render / codec durations
  5. Hardware tier recommendation using PassMark CPU MC + SC dual-threshold intersection
     and G3D Mark threshold
"""
from __future__ import annotations

import json
import math
from pathlib import Path
import re
from typing import Any

WEIGHT_PROFILES: dict[str, dict[str, float]] = {
    "rtc_meeting": {
        "cpu_mc": 0.25,
        "cpu_sc": 0.20,
        "gpu_3d": 0.20,
        "media": 0.15,
        "memory": 0.20,
        "ram_subweight": 0.60,
        "vram_subweight": 0.40,
    },
    "desktop_ui": {
        "cpu_mc": 0.25,
        "cpu_sc": 0.30,
        "gpu_3d": 0.20,
        "media": 0.00,
        "memory": 0.25,
        "ram_subweight": 0.72,
        "vram_subweight": 0.28,
    },
    "render_3d": {
        "cpu_mc": 0.20,
        "cpu_sc": 0.25,
        "gpu_3d": 0.35,
        "media": 0.05,
        "memory": 0.15,
        "ram_subweight": 0.47,
        "vram_subweight": 0.53,
    },
}

DEFAULT_DATA_DIR = Path(__file__).resolve().parent / "data"
DEFAULT_ANCHORS_PATH = DEFAULT_DATA_DIR / "perf_score_anchors.template.json"
DEFAULT_TIER_MAP_PATH = DEFAULT_DATA_DIR / "hardware_tier_mapping.json"

DEFAULT_DELIVERY_FLOOR = 0.90
DEFAULT_SW_FALLBACK_CAP = 40.0
DEFAULT_WEAKEST_LINK_SLACK = 20.0
DEFAULT_VARIANCE_MARGIN = 1.15
FRAME_BUDGET_MS = 33.3333

DEFAULT_REF_PASSMARK_CPU_MC = 19500.0
DEFAULT_REF_PASSMARK_CPU_SC = 3550.0
DEFAULT_REF_PASSMARK_G3D = 7850.0


def _is_finite_number(value: Any) -> bool:
    return type(value) in (int, float) and math.isfinite(value)


def _clamp(value: float, low: float, high: float) -> float:
    return max(low, min(high, value))


def _normalize_model_text(text: str) -> str:
    cleaned = text.lower()
    cleaned = re.sub(r"\((?:r|tm)\)", " ", cleaned)
    cleaned = re.sub(r"@\s*[\d.]+\s*ghz", " ", cleaned)
    cleaned = re.sub(r"\bwith\b.*$", " ", cleaned)
    cleaned = re.sub(r"\b(?:cpu|processor|graphics|series)\b", " ", cleaned)
    cleaned = re.sub(r"[^a-z0-9+]+", " ", cleaned)
    return " ".join(cleaned.split())


def _weighted_geo_ratio(pairs: list[tuple[Any, Any, float]]) -> tuple[float | None, bool]:
    """Return weighted geometric mean of (measured / reference) across valid positive pairs."""
    log_sum = 0.0
    w_sum = 0.0
    used_v2_extra = 0
    for idx, (measured, ref, weight) in enumerate(pairs):
        if _is_finite_number(measured) and _is_finite_number(ref) and measured > 0.0 and ref > 0.0 and weight > 0.0:
            log_sum += weight * math.log(float(measured) / float(ref))
            w_sum += weight
            if idx > 0:
                used_v2_extra += 1
    if w_sum <= 1e-9:
        return None, False
    return math.exp(log_sum / w_sum), used_v2_extra > 0


def _damped_throttle_factor(raw_ratio: float, *, is_battery: bool, is_v2: bool) -> float:
    if not _is_finite_number(raw_ratio) or raw_ratio <= 0.0:
        return 1.0
    if not is_v2:
        return _clamp(raw_ratio, 0.75, 1.15)
    if is_battery or raw_ratio < 0.88 or raw_ratio > 1.12:
        return _clamp(raw_ratio, 0.35, 1.25)
    return _clamp(math.sqrt(raw_ratio), 0.88, 1.12)


def _match_catalog_cpu(cpu_model: str, tier_map: dict[str, Any] | None) -> dict[str, Any] | None:
    if not tier_map or not cpu_model:
        return None
    catalog = ((tier_map.get("passmark_catalog") or {}).get("cpus")) or []
    norm = _normalize_model_text(cpu_model)
    if not norm:
        return None
    best: dict[str, Any] | None = None
    best_score = -1
    for entry in catalog:
        tokens = entry.get("match_tokens") or []
        if tokens:
            norm_tokens = [_normalize_model_text(str(t)) for t in tokens if str(t).strip()]
            if norm_tokens and all(t in norm for t in norm_tokens):
                score = sum(len(t) for t in norm_tokens)
                if score > best_score:
                    best = entry
                    best_score = score
                continue
        model = _normalize_model_text(str(entry.get("model") or ""))
        if model and model in norm and len(model) > best_score:
            best = entry
            best_score = len(model)
    return best


def _match_catalog_gpu(
    gpu_model: str,
    vendor_id: int,
    device_id: int,
    tier_map: dict[str, Any] | None,
) -> dict[str, Any] | None:
    if not tier_map:
        return None
    catalog = ((tier_map.get("passmark_catalog") or {}).get("gpus")) or []
    pci_key = f"{int(vendor_id):04x}:{int(device_id):04x}" if vendor_id > 0 and device_id > 0 else ""
    if pci_key:
        for entry in catalog:
            pci_ids = [str(x).lower() for x in (entry.get("pci_ids") or [])]
            if pci_key in pci_ids:
                return entry
    norm = _normalize_model_text(gpu_model) if gpu_model else ""
    if not norm:
        return None
    best: dict[str, Any] | None = None
    best_score = -1
    for entry in catalog:
        tokens = entry.get("match_tokens") or []
        if tokens:
            norm_tokens = [_normalize_model_text(str(t)) for t in tokens if str(t).strip()]
            if norm_tokens and all(t in norm for t in norm_tokens):
                # Prefer entries matching longest token set (e.g. "4060 laptop" over "4060").
                score = sum(len(t) for t in norm_tokens)
                if score > best_score:
                    best = entry
                    best_score = score
                continue
        model = _normalize_model_text(str(entry.get("model") or ""))
        if model and model in norm and len(model) > best_score:
            best = entry
            best_score = len(model)
    return best


def resolve_passmark_baseline(
    calibration: dict[str, Any] | None,
    anchors_config: dict[str, Any],
    tier_map: dict[str, Any] | None = None,
    override: dict[str, Any] | None = None,
) -> dict[str, Any] | None:
    """Resolve device PassMark CPU Mark (MC/SC) and G3D Mark baseline.

    Priority:
      1. Manual override (per dimension when positive finite value is given)
      2. PassMark catalog match (PCI ID -> model tokens) * damped throttle calibration
      3. Composite v2 micro-benchmark geometric fit (or v1 homologous fallback)
    """
    ref = anchors_config.get("reference_machine") or {}
    ref_mc = float(ref.get("passmark_cpu_mc") or DEFAULT_REF_PASSMARK_CPU_MC)
    ref_sc = float(ref.get("passmark_cpu_sc") or DEFAULT_REF_PASSMARK_CPU_SC)
    ref_g3d = float(ref.get("passmark_g3d") or DEFAULT_REF_PASSMARK_G3D)

    cal = calibration if isinstance(calibration, dict) else {}
    cal_ok = cal.get("status") in ("OK", "PARTIAL")

    effective_override: dict[str, Any] = {}
    if isinstance(cal.get("passmark_override"), dict):
        effective_override.update(cal["passmark_override"])
    if isinstance(override, dict):
        effective_override.update(override)

    ov_mc = effective_override.get("passmark_cpu_mc")
    ov_sc = effective_override.get("passmark_cpu_sc")
    ov_g3d = effective_override.get("passmark_g3d")
    has_ov = any(_is_finite_number(v) and v > 0 for v in (ov_mc, ov_sc, ov_g3d))

    if not cal_ok and not has_ov:
        return None

    is_battery = str(cal.get("ac_power_status") or "").upper() == "BATTERY"
    cpu_model = str(cal.get("cpu_model") or "")
    gpu_model = str(cal.get("gpu_model") or "")
    vendor_id = int(cal.get("gpu_vendor_id") or 0) if _is_finite_number(cal.get("gpu_vendor_id")) else 0
    device_id = int(cal.get("gpu_device_id") or 0) if _is_finite_number(cal.get("gpu_device_id")) else 0

    cpu_mc_ratio, cpu_mc_v2 = _weighted_geo_ratio([
        (cal.get("cpu_mc_ops_per_sec"), ref.get("cpu_mc_ops_per_sec"), 0.25),
        (cal.get("cpu_int_mc_ops_per_sec"), ref.get("cpu_int_mc_ops_per_sec"), 0.40),
        (cal.get("cpu_fp_mc_gflops"), ref.get("cpu_fp_mc_gflops"), 0.35),
    ])
    cpu_sc_ratio, cpu_sc_v2 = _weighted_geo_ratio([
        (cal.get("cpu_sc_ops_per_sec"), ref.get("cpu_sc_ops_per_sec"), 0.25),
        (cal.get("cpu_int_sc_ops_per_sec"), ref.get("cpu_int_sc_ops_per_sec"), 0.40),
        (cal.get("cpu_fp_sc_gflops"), ref.get("cpu_fp_sc_gflops"), 0.35),
    ])
    # L1-resident Int/SHA-256 + FP32 ratio for catalog throttle calibration (excludes DDR-bound libyuv).
    cpu_mc_l1_ratio, _ = _weighted_geo_ratio([
        (cal.get("cpu_int_mc_ops_per_sec"), ref.get("cpu_int_mc_ops_per_sec"), 0.40),
        (cal.get("cpu_fp_mc_gflops"), ref.get("cpu_fp_mc_gflops"), 0.35),
    ])
    cpu_sc_l1_ratio, _ = _weighted_geo_ratio([
        (cal.get("cpu_int_sc_ops_per_sec"), ref.get("cpu_int_sc_ops_per_sec"), 0.40),
        (cal.get("cpu_fp_sc_gflops"), ref.get("cpu_fp_sc_gflops"), 0.35),
    ])
    gpu_ratio, gpu_v2 = _weighted_geo_ratio([
        (cal.get("gpu_render_mpix_per_sec"), ref.get("gpu_render_mpix_per_sec"), 0.20),
        (cal.get("gpu_shader_gflops"), ref.get("gpu_shader_gflops"), 0.50),
        (cal.get("gpu_tex_gpix_per_sec"), ref.get("gpu_tex_gpix_per_sec"), 0.30),
    ])

    cpu_match = _match_catalog_cpu(cpu_model, tier_map)
    gpu_match = _match_catalog_gpu(gpu_model, vendor_id, device_id, tier_map)

    # Resolve CPU MC / SC.
    cpu_anchor_mode = "UNAVAILABLE"
    cpu_mc_catalog: float | None = None
    cpu_sc_catalog: float | None = None
    cpu_mc_eff: float | None = None
    cpu_sc_eff: float | None = None
    cpu_throttle = 1.0
    matched_cpu: str | None = cpu_match.get("model") if cpu_match else None

    if _is_finite_number(ov_mc) and ov_mc > 0:
        cpu_mc_catalog = float(ov_mc)
        cpu_mc_eff = float(ov_mc)
        cpu_anchor_mode = "MANUAL_PASSMARK_OVERRIDE"
    if _is_finite_number(ov_sc) and ov_sc > 0:
        cpu_sc_catalog = float(ov_sc)
        cpu_sc_eff = float(ov_sc)
        cpu_anchor_mode = "MANUAL_PASSMARK_OVERRIDE"

    if cpu_mc_eff is None and cpu_match and _is_finite_number(cpu_match.get("passmark_mc")):
        cpu_mc_catalog = float(cpu_match["passmark_mc"])
        cal_mc_ratio = cpu_mc_l1_ratio if cpu_mc_l1_ratio is not None else cpu_mc_ratio
        cal_mc_is_v2 = cpu_mc_l1_ratio is not None
        if cal_mc_ratio is not None and ref_mc > 0:
            expected_ratio = cpu_mc_catalog / ref_mc
            raw_throttle = cal_mc_ratio / expected_ratio if expected_ratio > 1e-6 else 1.0
            cpu_throttle = _damped_throttle_factor(raw_throttle, is_battery=is_battery, is_v2=cal_mc_is_v2)
        cpu_mc_eff = cpu_mc_catalog * cpu_throttle
        cpu_anchor_mode = "CATALOG_PLUS_THROTTLE_CAL"
    elif cpu_mc_eff is None and cal_ok and cpu_mc_ratio is not None:
        cpu_mc_eff = ref_mc * cpu_mc_ratio
        cpu_anchor_mode = "COMPOSITE_V2_FIT" if cpu_mc_v2 else "V1_HOMOLOGOUS_FIT"

    if cpu_sc_eff is None and cpu_match and _is_finite_number(cpu_match.get("passmark_sc")):
        cpu_sc_catalog = float(cpu_match["passmark_sc"])
        sc_throttle = 1.0
        cal_sc_ratio = cpu_sc_l1_ratio if cpu_sc_l1_ratio is not None else cpu_sc_ratio
        cal_sc_is_v2 = cpu_sc_l1_ratio is not None
        if cal_sc_ratio is not None and ref_sc > 0:
            expected_sc = cpu_sc_catalog / ref_sc
            raw_sc_throttle = cal_sc_ratio / expected_sc if expected_sc > 1e-6 else 1.0
            sc_throttle = _damped_throttle_factor(raw_sc_throttle, is_battery=is_battery, is_v2=cal_sc_is_v2)
        cpu_sc_eff = cpu_sc_catalog * sc_throttle
        if cpu_anchor_mode == "UNAVAILABLE":
            cpu_anchor_mode = "CATALOG_PLUS_THROTTLE_CAL"
        if cpu_mc_catalog is None:
            cpu_throttle = sc_throttle
    elif cpu_sc_eff is None and cal_ok and cpu_sc_ratio is not None:
        cpu_sc_eff = ref_sc * cpu_sc_ratio
        if cpu_anchor_mode == "UNAVAILABLE":
            cpu_anchor_mode = "COMPOSITE_V2_FIT" if cpu_sc_v2 else "V1_HOMOLOGOUS_FIT"

    # Resolve GPU G3D Mark.
    gpu_anchor_mode = "UNAVAILABLE"
    g3d_catalog: float | None = None
    g3d_eff: float | None = None
    gpu_throttle = 1.0
    matched_gpu: str | None = gpu_match.get("model") if gpu_match else None

    if _is_finite_number(ov_g3d) and ov_g3d > 0:
        g3d_catalog = float(ov_g3d)
        g3d_eff = float(ov_g3d)
        gpu_anchor_mode = "MANUAL_PASSMARK_OVERRIDE"
    elif gpu_match and _is_finite_number(gpu_match.get("passmark_g3d")):
        g3d_catalog = float(gpu_match["passmark_g3d"])
        if gpu_ratio is not None and ref_g3d > 0:
            expected_gpu = g3d_catalog / ref_g3d
            raw_gpu_throttle = gpu_ratio / expected_gpu if expected_gpu > 1e-6 else 1.0
            gpu_throttle = _damped_throttle_factor(raw_gpu_throttle, is_battery=is_battery, is_v2=gpu_v2)
        g3d_eff = g3d_catalog * gpu_throttle
        gpu_anchor_mode = "CATALOG_PLUS_THROTTLE_CAL"
    elif cal_ok and gpu_ratio is not None:
        g3d_eff = ref_g3d * gpu_ratio
        gpu_anchor_mode = "COMPOSITE_V2_FIT" if gpu_v2 else "V1_COPY_BANDWIDTH_FIT"

    if cpu_mc_eff is None and cpu_sc_eff is None and g3d_eff is None:
        return None

    return {
        "benchmark_source": "PassMark",
        "reference_passmark": {
            "cpu_mc": ref_mc,
            "cpu_sc": ref_sc,
            "g3d": ref_g3d,
        },
        "cpu_mc": round(cpu_mc_eff, 1) if cpu_mc_eff is not None else None,
        "cpu_sc": round(cpu_sc_eff, 1) if cpu_sc_eff is not None else None,
        "g3d": round(g3d_eff, 1) if g3d_eff is not None else None,
        "cpu_mc_catalog": round(cpu_mc_catalog, 1) if cpu_mc_catalog is not None else None,
        "cpu_sc_catalog": round(cpu_sc_catalog, 1) if cpu_sc_catalog is not None else None,
        "g3d_catalog": round(g3d_catalog, 1) if g3d_catalog is not None else None,
        "cpu_anchor_mode": cpu_anchor_mode,
        "gpu_anchor_mode": gpu_anchor_mode,
        "cpu_throttle_factor": round(cpu_throttle, 3),
        "gpu_throttle_factor": round(gpu_throttle, 3),
        "matched_cpu": matched_cpu,
        "matched_gpu": matched_gpu,
        "cpu_v2_composite": cpu_mc_v2 or cpu_sc_v2,
        "gpu_v2_composite": gpu_v2,
    }


def score_piecewise_lower_better(value: float, ideal: float, target: float, fail: float) -> float:
    """Three-anchor piecewise linear mapping where lower value yields a higher score."""
    if not _is_finite_number(value):
        return -1.0
    if value <= ideal:
        return 100.0
    if value >= fail:
        return 0.0
    if value <= target:
        span = target - ideal
        if span <= 1e-9:
            return 70.0
        return 100.0 - 30.0 * ((value - ideal) / span)
    span = fail - target
    if span <= 1e-9:
        return 0.0
    return 70.0 * ((fail - value) / span)


def grade_for_score(score: float | None, invalid_degraded: bool = False) -> str:
    if invalid_degraded:
        return "INVALID"
    if score is None or not _is_finite_number(score) or score < 0.0:
        return "N/A"
    if score >= 85.0:
        return "S"
    if score >= 70.0:
        return "A"
    if score >= 55.0:
        return "B"
    if score >= 40.0:
        return "C"
    return "D"


def _compute_leak_penalty(metrics: dict[str, Any], anchors: dict[str, Any]) -> tuple[float, list[str]]:
    flags: list[str] = []
    penalty = 0.0
    ram_budget = float(anchors.get("ram_leak_budget_mib_per_hour", 15.0))
    vram_budget = float(anchors.get("vram_leak_budget_mib_per_hour", 10.0))

    ram_trend = metrics.get("ram_trend") or {}
    ram_ci = ram_trend.get("slope_late_ci95")
    if isinstance(ram_ci, list) and len(ram_ci) == 2 and _is_finite_number(ram_ci[0]):
        slope_val = float(ram_trend.get("slope_late", ram_ci[0]))
        if ram_ci[0] > 0.0 and slope_val > ram_budget:
            penalty += 15.0
            flags.append("RAM_LEAK_DETECTED")

    vram_trend = metrics.get("vram_trend") or {}
    vram_ci = vram_trend.get("slope_late_ci95")
    if isinstance(vram_ci, list) and len(vram_ci) == 2 and _is_finite_number(vram_ci[0]):
        slope_val = float(vram_trend.get("slope_late", vram_ci[0]))
        if vram_ci[0] > 0.0 and slope_val > vram_budget:
            penalty += 15.0
            flags.append("VRAM_LEAK_DETECTED")

    explicit = metrics.get("explicit_leak_penalty")
    if _is_finite_number(explicit) and explicit > 0:
        penalty = max(penalty, min(30.0, float(explicit)))
        if "LEAK_DETECTED" not in flags:
            flags.append("LEAK_DETECTED")

    return min(30.0, penalty), flags


def _compute_attributions(metrics: dict[str, Any]) -> list[dict[str, Any]]:
    items: list[dict[str, Any]] = []
    roles = metrics.get("cpu_roles_ms_per_s") or {}
    if isinstance(roles, dict):
        for name, value in roles.items():
            if _is_finite_number(value) and value > 0:
                items.append({
                    "source": f"cpu.role.{name}",
                    "metric": "ms_per_s",
                    "value": round(float(value), 2),
                })
    gpu_ms = metrics.get("gpu_exec_eff_ms")
    if _is_finite_number(gpu_ms) and gpu_ms > 0:
        items.append({"source": "gpu.render_exec", "metric": "ms", "value": round(float(gpu_ms), 2)})
    enc_ms = metrics.get("encode_frame_ms")
    if _is_finite_number(enc_ms) and enc_ms > 0:
        items.append({"source": "media.encode", "metric": "ms/frame", "value": round(float(enc_ms), 2)})
    dec_ms = metrics.get("decode_frame_ms")
    if _is_finite_number(dec_ms) and dec_ms > 0:
        items.append({"source": "media.decode", "metric": "ms/frame", "value": round(float(dec_ms), 2)})
    items.sort(key=lambda item: item["value"], reverse=True)
    return items[:3]


def _resolve_live_freq_scale(metrics: dict[str, Any], calibration: dict[str, Any] | None) -> float:
    if not calibration:
        return 1.0
    live_ratio = metrics.get("cpu_freq_ratio")
    cal_ratio = calibration.get("cpu_freq_ratio_at_cal")
    if (
        _is_finite_number(live_ratio)
        and _is_finite_number(cal_ratio)
        and live_ratio > 0.0
        and cal_ratio > 0.0
    ):
        return _clamp(float(live_ratio) / float(cal_ratio), 0.30, 1.50)
    return 1.0


def recommend_hardware_tier(
    metrics: dict[str, Any],
    calibration: dict[str, Any] | None,
    tier_map: dict[str, Any] | None,
    margin: float = DEFAULT_VARIANCE_MARGIN,
    passmark_base: dict[str, Any] | None = None,
) -> dict[str, Any] | None:
    if not tier_map or (not calibration and not passmark_base):
        return None
    cal = calibration or {}
    cpu_mc_ops = float(cal.get("cpu_mc_ops_per_sec") or 0.0)
    cpu_sc_ops = float(cal.get("cpu_sc_ops_per_sec") or 0.0)
    gpu_mpix = float(cal.get("gpu_render_mpix_per_sec") or 0.0)

    has_pm = bool(
        passmark_base
        and _is_finite_number(passmark_base.get("cpu_mc"))
        and _is_finite_number(passmark_base.get("cpu_sc"))
    )
    if not has_pm and (cpu_mc_ops <= 0.0 or cpu_sc_ops <= 0.0):
        return None

    cpu_util = float(metrics.get("cpu_total_util", 0.0))
    cpu_sc_util = float(metrics.get("cpu_hot_thread_util", 0.0))
    gpu_util = float(metrics.get("gpu_3d_util", 0.0))
    ram_mib = float(metrics.get("ram_mib", 512.0))
    live_freq_scale = _resolve_live_freq_scale(metrics, calibration)

    # Required homologous ops throughput (retained for backward compatibility).
    req_mc_min = (margin / 0.55) * (cpu_util * cpu_mc_ops) if cpu_mc_ops > 0 else 0.0
    req_sc_min = (margin / 0.70) * (cpu_sc_util * cpu_sc_ops) if cpu_sc_ops > 0 else 0.0
    req_gpu_min = (margin / 0.60) * (gpu_util * gpu_mpix) if gpu_mpix > 0 else 0.0

    req_mc_rec = (margin / 0.30) * (cpu_util * cpu_mc_ops) if cpu_mc_ops > 0 else 0.0
    req_sc_rec = (margin / 0.45) * (cpu_sc_util * cpu_sc_ops) if cpu_sc_ops > 0 else 0.0
    req_gpu_rec = (margin / 0.35) * (gpu_util * gpu_mpix) if gpu_mpix > 0 else 0.0

    # Required PassMark CPU Mark (MC/SC) and G3D Mark.
    req_pm_mc_min: float | None = None
    req_pm_sc_min: float | None = None
    req_pm_g3d_min: float | None = None
    req_pm_mc_rec: float | None = None
    req_pm_sc_rec: float | None = None
    req_pm_g3d_rec: float | None = None

    if has_pm and passmark_base is not None:
        dev_mc = float(passmark_base["cpu_mc"])
        dev_sc = float(passmark_base["cpu_sc"])
        req_pm_mc_min = (margin / 0.55) * (cpu_util * dev_mc * live_freq_scale)
        req_pm_sc_min = (margin / 0.70) * (cpu_sc_util * dev_sc * live_freq_scale)
        req_pm_mc_rec = (margin / 0.30) * (cpu_util * dev_mc * live_freq_scale)
        req_pm_sc_rec = (margin / 0.45) * (cpu_sc_util * dev_sc * live_freq_scale)
        if _is_finite_number(passmark_base.get("g3d")) and passmark_base["g3d"] > 0 and gpu_util > 0:
            dev_g3d = float(passmark_base["g3d"])
            req_pm_g3d_min = (margin / 0.60) * (gpu_util * dev_g3d)
            req_pm_g3d_rec = (margin / 0.35) * (gpu_util * dev_g3d)

    cpu_tiers = sorted(
        tier_map.get("cpus", []),
        key=lambda c: (c.get("passmark_mc", 0), c.get("passmark_sc", 0))
        if has_pm
        else (c.get("homologous_mc_ops", 0), c.get("homologous_sc_ops", 0)),
    )
    gpu_tiers = sorted(
        tier_map.get("gpus", []),
        key=lambda g: g.get("passmark_g3d", 0) if req_pm_g3d_min is not None else g.get("homologous_mpix_per_sec", 0),
    )

    def _pick_cpu_pm(mc_need: float, sc_need: float) -> dict[str, Any] | None:
        for entry in cpu_tiers:
            if float(entry.get("passmark_mc") or 0) >= mc_need and float(entry.get("passmark_sc") or 0) >= sc_need:
                return entry
        return cpu_tiers[-1] if cpu_tiers else None

    def _pick_cpu_ops(mc_need: float, sc_need: float) -> dict[str, Any] | None:
        for entry in cpu_tiers:
            if entry["homologous_mc_ops"] >= mc_need and entry["homologous_sc_ops"] >= sc_need:
                return entry
        return cpu_tiers[-1] if cpu_tiers else None

    def _pick_gpu_pm(g3d_need: float | None) -> dict[str, Any] | None:
        if g3d_need is None or g3d_need <= 0 or not gpu_tiers:
            return None
        for entry in gpu_tiers:
            if float(entry.get("passmark_g3d") or 0) >= g3d_need:
                return entry
        return gpu_tiers[-1]

    def _pick_gpu_ops(mpix_need: float) -> dict[str, Any] | None:
        if mpix_need <= 0 or not gpu_tiers:
            return None
        for entry in gpu_tiers:
            if entry["homologous_mpix_per_sec"] >= mpix_need:
                return entry
        return gpu_tiers[-1]

    if has_pm and req_pm_mc_min is not None and req_pm_sc_min is not None and req_pm_mc_rec is not None and req_pm_sc_rec is not None:
        min_cpu = _pick_cpu_pm(req_pm_mc_min, req_pm_sc_min)
        rec_cpu = _pick_cpu_pm(req_pm_mc_rec, req_pm_sc_rec)
    else:
        min_cpu = _pick_cpu_ops(req_mc_min, req_sc_min)
        rec_cpu = _pick_cpu_ops(req_mc_rec, req_sc_rec)

    if req_pm_g3d_min is not None:
        min_gpu = _pick_gpu_pm(req_pm_g3d_min)
        rec_gpu = _pick_gpu_pm(req_pm_g3d_rec)
    else:
        min_gpu = _pick_gpu_ops(req_gpu_min)
        rec_gpu = _pick_gpu_ops(req_gpu_rec)

    min_ram_gb = max(8, int(math.ceil((ram_mib * 4.0) / 1024.0)))

    return {
        "benchmark_source": "PassMark" if has_pm else "homologous_ops",
        "variance_margin": margin,
        "minimum": {
            "required_cpu_mc_ops": round(req_mc_min, 1),
            "required_cpu_sc_ops": round(req_sc_min, 1),
            "required_gpu_mpix": round(req_gpu_min, 1),
            "required_passmark_mc": round(req_pm_mc_min, 0) if req_pm_mc_min is not None else None,
            "required_passmark_sc": round(req_pm_sc_min, 0) if req_pm_sc_min is not None else None,
            "required_passmark_g3d": round(req_pm_g3d_min, 0) if req_pm_g3d_min is not None else None,
            "cpu_tier": min_cpu,
            "gpu_tier": min_gpu,
            "min_system_ram_gb": min_ram_gb,
        },
        "recommended": {
            "required_cpu_mc_ops": round(req_mc_rec, 1),
            "required_cpu_sc_ops": round(req_sc_rec, 1),
            "required_gpu_mpix": round(req_gpu_rec, 1),
            "required_passmark_mc": round(req_pm_mc_rec, 0) if req_pm_mc_rec is not None else None,
            "required_passmark_sc": round(req_pm_sc_rec, 0) if req_pm_sc_rec is not None else None,
            "required_passmark_g3d": round(req_pm_g3d_rec, 0) if req_pm_g3d_rec is not None else None,
            "cpu_tier": rec_cpu,
            "gpu_tier": rec_gpu,
            "min_system_ram_gb": max(min_ram_gb, 16 if ram_mib > 1200 else 8),
        },
    }


def evaluate_performance_score(
    metrics: dict[str, Any],
    anchors_config: dict[str, Any],
    profile_name: str = "rtc_meeting_1080p30_10stream",
    calibration: dict[str, Any] | None = None,
    tier_map: dict[str, Any] | None = None,
    passmark_override: dict[str, Any] | None = None,
) -> dict[str, Any]:
    profiles = anchors_config.get("profiles") or {}
    if profile_name in profiles:
        profile = profiles[profile_name]
    else:
        raise KeyError(f"Unknown anchor profile: {profile_name}")

    weight_key = profile.get("weight_profile", "rtc_meeting")
    weights = WEIGHT_PROFILES.get(weight_key, WEIGHT_PROFILES["rtc_meeting"])
    anchors = profile.get("anchors") or {}
    anchor_ref = anchors_config.get("reference_machine") or {}

    delivery_ratio = float(metrics.get("delivery_ratio", 1.0))
    delivery_floor = float(profile.get("delivery_floor", DEFAULT_DELIVERY_FLOOR))
    invalid_degraded = not _is_finite_number(delivery_ratio) or delivery_ratio < delivery_floor
    flags: list[str] = []
    if invalid_degraded:
        flags.append("INVALID_DEGRADED")

    safe_delivery = max(0.1, min(1.0, delivery_ratio)) if _is_finite_number(delivery_ratio) else 1.0

    # Cross-version homologous efficiency indices.
    version_efficiency: dict[str, Any] = {
        "calibrated": bool(calibration and calibration.get("status") in ("OK", "PARTIAL")),
        "confidence": (calibration or {}).get("confidence", "UNCALIBRATED"),
        "e_cpu_per_mpixel": None,
        "e_gpu_per_mpixel": None,
    }
    if version_efficiency["calibrated"]:
        ref_mc = float(anchor_ref.get("cpu_mc_ops_per_sec") or 0.0)
        ref_gpu = float(anchor_ref.get("gpu_render_mpix_per_sec") or 0.0)
        cal_mc = float(calibration.get("cpu_mc_ops_per_sec") or 0.0)
        cal_gpu = float(calibration.get("gpu_render_mpix_per_sec") or 0.0)
        cpu_ms_mpix = metrics.get("cpu_ms_per_delivered_mpixel")
        gpu_ms_mpix = metrics.get("gpu_ms_per_delivered_mpixel")
        if ref_mc > 0 and cal_mc > 0 and _is_finite_number(cpu_ms_mpix):
            version_efficiency["e_cpu_per_mpixel"] = round(float(cpu_ms_mpix) * (cal_mc / ref_mc), 4)
        if ref_gpu > 0 and cal_gpu > 0 and _is_finite_number(gpu_ms_mpix):
            version_efficiency["e_gpu_per_mpixel"] = round(float(gpu_ms_mpix) * (cal_gpu / ref_gpu), 4)

    passmark_base = resolve_passmark_baseline(calibration, anchors_config, tier_map, override=passmark_override)
    live_freq_scale = _resolve_live_freq_scale(metrics, calibration)
    ref_pm_mc = float(anchor_ref.get("passmark_cpu_mc") or DEFAULT_REF_PASSMARK_CPU_MC)
    ref_pm_sc = float(anchor_ref.get("passmark_cpu_sc") or DEFAULT_REF_PASSMARK_CPU_SC)
    ref_pm_g3d = float(anchor_ref.get("passmark_g3d") or DEFAULT_REF_PASSMARK_G3D)

    cpu_mc_pm_cost: float | None = None
    cpu_sc_pm_cost: float | None = None
    gpu_g3d_pm_cost: float | None = None

    dim_results: dict[str, dict[str, Any]] = {}

    def _eval_dim(
        key: str,
        raw_val: Any,
        unit: str,
        triple: list[float],
        *,
        scale_delivery: bool = False,
        pm_cost: float | None = None,
        eval_val: float | None = None,
        norm_mode: str = "RAW_UNCALIBRATED",
    ) -> None:
        if not _is_finite_number(raw_val):
            return
        raw_scaled = float(raw_val) / safe_delivery if scale_delivery else float(raw_val)
        obs = (float(eval_val) / safe_delivery if scale_delivery else float(eval_val)) if eval_val is not None else raw_scaled
        sc = score_piecewise_lower_better(obs, float(triple[0]), float(triple[1]), float(triple[2]))
        dim_results[key] = {
            "observed": round(obs, 3),
            "raw_observed": round(raw_scaled, 3),
            "unit": unit,
            "score": round(sc, 2),
            "weight": float(weights.get(key, 0.0)),
            "flags": [],
            "passmark_cost": round(float(pm_cost) / safe_delivery if (pm_cost is not None and scale_delivery) else float(pm_cost), 1)
            if pm_cost is not None
            else None,
            "normalization_mode": norm_mode,
        }

    # CPU MC: 2A PassMark normalization when baseline is available.
    raw_cpu_mc = metrics.get("cpu_mc_cost")
    cpu_mc_eval: float | None = None
    cpu_mc_norm = "RAW_UNCALIBRATED"
    if _is_finite_number(raw_cpu_mc) and passmark_base and _is_finite_number(passmark_base.get("cpu_mc")) and ref_pm_mc > 0:
        cpu_mc_util = float(raw_cpu_mc) / 100.0
        cpu_mc_pm_cost = float(passmark_base["cpu_mc"]) * cpu_mc_util * live_freq_scale
        cpu_mc_eval = (cpu_mc_pm_cost / ref_pm_mc) * 100.0
        cpu_mc_norm = "PASSMARK_NORMALIZED"
    _eval_dim(
        "cpu_mc", raw_cpu_mc, "score_unit",
        anchors.get("cpu_mc", [10.0, 30.0, 70.0]),
        scale_delivery=True,
        pm_cost=cpu_mc_pm_cost,
        eval_val=cpu_mc_eval,
        norm_mode=cpu_mc_norm,
    )

    # CPU SC: 2A PassMark normalization when baseline is available.
    raw_cpu_sc = metrics.get("cpu_sc_cost")
    cpu_sc_eval: float | None = None
    cpu_sc_norm = "RAW_UNCALIBRATED"
    if _is_finite_number(raw_cpu_sc) and passmark_base and _is_finite_number(passmark_base.get("cpu_sc")) and ref_pm_sc > 0:
        cpu_sc_util = min(1.0, float(raw_cpu_sc) / 1000.0)
        cpu_sc_pm_cost = float(passmark_base["cpu_sc"]) * cpu_sc_util * live_freq_scale
        cpu_sc_eval = (cpu_sc_pm_cost / ref_pm_sc) * 1000.0
        cpu_sc_norm = "PASSMARK_NORMALIZED"
    _eval_dim(
        "cpu_sc", raw_cpu_sc, "score_unit",
        anchors.get("cpu_sc", [200.0, 400.0, 800.0]),
        scale_delivery=True,
        pm_cost=cpu_sc_pm_cost,
        eval_val=cpu_sc_eval,
        norm_mode=cpu_sc_norm,
    )

    # GPU 3D: strictly separated from video encode/decode; normalized via PassMark G3D Mark.
    raw_gpu_3d = metrics.get("gpu_3d_cost")
    gpu_3d_eval: float | None = None
    gpu_3d_norm = "RAW_UNCALIBRATED"
    if raw_gpu_3d is not None:
        if _is_finite_number(raw_gpu_3d) and passmark_base and _is_finite_number(passmark_base.get("g3d")) and ref_pm_g3d > 0:
            gpu_util = min(1.0, float(raw_gpu_3d) / FRAME_BUDGET_MS)
            gpu_g3d_pm_cost = float(passmark_base["g3d"]) * gpu_util
            gpu_3d_eval = (gpu_g3d_pm_cost / ref_pm_g3d) * FRAME_BUDGET_MS
            gpu_3d_norm = "PASSMARK_NORMALIZED"
        _eval_dim(
            "gpu_3d", raw_gpu_3d, "score_unit",
            anchors.get("gpu_3d", [3.3, 10.0, 25.0]),
            scale_delivery=True,
            pm_cost=gpu_g3d_pm_cost,
            eval_val=gpu_3d_eval,
            norm_mode=gpu_3d_norm,
        )

    # Media codec dimension with anti-cheat SW fallback cap.
    media_pct = metrics.get("media_engine_util_pct")
    expected_hw = bool(metrics.get("expected_hw_codec", False))
    hw_active = bool(metrics.get("hw_codec_active", True))
    if weights.get("media", 0.0) > 0 and _is_finite_number(media_pct):
        triple = anchors.get("media", [20.0, 50.0, 85.0])
        media_score = score_piecewise_lower_better(float(media_pct), float(triple[0]), float(triple[1]), float(triple[2]))
        media_flags: list[str] = []
        if expected_hw and not hw_active:
            media_score = min(media_score, DEFAULT_SW_FALLBACK_CAP)
            media_flags.append("UNEXPECTED_SW_FALLBACK")
            flags.append("UNEXPECTED_SW_FALLBACK")
        dim_results["media"] = {
            "observed": round(float(media_pct), 2),
            "raw_observed": round(float(media_pct), 2),
            "unit": "%",
            "score": round(media_score, 2),
            "weight": float(weights["media"]),
            "flags": media_flags,
            "passmark_cost": None,
            "normalization_mode": "SEPARATE_MEDIA_ENGINE",
        }

    # Memory dimension combining RAM + optional VRAM subweights.
    ram_mib = metrics.get("ram_mib")
    vram_mib = metrics.get("vram_mib")
    ram_triple = anchors.get("ram_mib", [350.0, 800.0, 2000.0])
    vram_triple = anchors.get("vram_mib", [200.0, 600.0, 1500.0])
    mem_parts: list[tuple[float, float]] = []
    if _is_finite_number(ram_mib):
        mem_parts.append((
            score_piecewise_lower_better(float(ram_mib), float(ram_triple[0]), float(ram_triple[1]), float(ram_triple[2])),
            float(weights.get("ram_subweight", 0.6)),
        ))
    if _is_finite_number(vram_mib):
        mem_parts.append((
            score_piecewise_lower_better(float(vram_mib), float(vram_triple[0]), float(vram_triple[1]), float(vram_triple[2])),
            float(weights.get("vram_subweight", 0.4)),
        ))
    if mem_parts:
        sub_w = sum(w for _, w in mem_parts)
        mem_score = sum(sc * w for sc, w in mem_parts) / sub_w
        dim_results["memory"] = {
            "observed": {"ram_mib": ram_mib, "vram_mib": vram_mib},
            "raw_observed": {"ram_mib": ram_mib, "vram_mib": vram_mib},
            "unit": "MiB",
            "score": round(mem_score, 2),
            "weight": float(weights["memory"]),
            "flags": [],
            "passmark_cost": None,
            "normalization_mode": "ABSOLUTE_MIB",
        }

    leak_penalty, leak_flags = _compute_leak_penalty(metrics, anchors)
    flags.extend(leak_flags)

    weighted_total = sum(d["score"] * d["weight"] for d in dim_results.values() if d["weight"] > 0)
    weight_sum = sum(d["weight"] for d in dim_results.values() if d["weight"] > 0)
    if weight_sum > 1e-9:
        base_score = weighted_total / weight_sum
        weakest_key, weakest_dim = min(
            ((k, d) for k, d in dim_results.items() if d["weight"] > 0),
            key=lambda kv: kv[1]["score"],
        )
        weakest_score = weakest_dim["score"]
        capped_score = min(base_score, weakest_score + DEFAULT_WEAKEST_LINK_SLACK)
        if capped_score + 1e-6 < base_score:
            flags.append("WEAKEST_LINK_CAPPED")
        final_score = max(0.0, capped_score - leak_penalty)
    else:
        base_score = None
        weakest_key = None
        weakest_score = None
        final_score = None

    passmark_benchmark: dict[str, Any] | None = None
    if passmark_base:
        passmark_benchmark = {
            "benchmark_source": "PassMark",
            "device": {
                "cpu_mc": passmark_base["cpu_mc"],
                "cpu_sc": passmark_base["cpu_sc"],
                "g3d": passmark_base["g3d"],
                "cpu_mc_catalog": passmark_base["cpu_mc_catalog"],
                "cpu_sc_catalog": passmark_base["cpu_sc_catalog"],
                "g3d_catalog": passmark_base["g3d_catalog"],
                "cpu_anchor_mode": passmark_base["cpu_anchor_mode"],
                "gpu_anchor_mode": passmark_base["gpu_anchor_mode"],
                "cpu_throttle_factor": passmark_base["cpu_throttle_factor"],
                "gpu_throttle_factor": passmark_base["gpu_throttle_factor"],
                "live_freq_scale": round(live_freq_scale, 3),
                "matched_cpu": passmark_base["matched_cpu"],
                "matched_gpu": passmark_base["matched_gpu"],
            },
            "client_cost": {
                "cpu_mc": round(cpu_mc_pm_cost / safe_delivery, 1) if cpu_mc_pm_cost is not None else None,
                "cpu_sc": round(cpu_sc_pm_cost / safe_delivery, 1) if cpu_sc_pm_cost is not None else None,
                "gpu_g3d": round(gpu_g3d_pm_cost / safe_delivery, 1) if gpu_g3d_pm_cost is not None else None,
                "media_engine_util_pct": round(float(media_pct), 2) if _is_finite_number(media_pct) else None,
                "hw_codec_active": hw_active if _is_finite_number(media_pct) else None,
                "ram_mib": ram_mib,
                "vram_mib": vram_mib,
            },
        }

    return {
        "schema": "cohavora_perf_score_v1",
        "profile": profile_name,
        "weight_profile": weight_key,
        "delivery_ratio": round(delivery_ratio, 4),
        "version_efficiency": version_efficiency,
        "passmark_benchmark": passmark_benchmark,
        "experience_score": {
            "base_score": round(base_score, 2) if base_score is not None else None,
            "weakest_dimension": weakest_key,
            "weakest_score": round(weakest_score, 2) if weakest_score is not None else None,
            "leak_penalty": round(leak_penalty, 2),
            "final_score": round(final_score, 2) if final_score is not None else None,
            "grade": grade_for_score(final_score, invalid_degraded),
            "flags": flags,
            "dimensions": dim_results,
        },
        "top_attributions": _compute_attributions(metrics),
        "hardware_tier_recommendation": recommend_hardware_tier(
            metrics, calibration, tier_map, passmark_base=passmark_base
        ),
    }


def extract_metrics_from_observation(observation: dict[str, Any]) -> dict[str, Any]:
    """Best-effort adapter converting objective_perf observation cards into scorer inputs."""
    metrics: dict[str, Any] = {}
    if isinstance(observation.get("metrics"), dict):
        metrics.update(observation["metrics"])
    windows = observation.get("windows") or {}
    preferred = windows.get("mixed") or (next(iter(windows.values())) if windows else None)
    if isinstance(preferred, dict):
        pb = (preferred.get("private_bytes") or {}).get("median")
        if _is_finite_number(pb):
            metrics.setdefault("ram_mib", float(pb) / (1024.0 * 1024.0))
        cpu_mpix = preferred.get("cpu_ms_per_delivered_mpixel")
        if _is_finite_number(cpu_mpix):
            metrics.setdefault("cpu_ms_per_delivered_mpixel", float(cpu_mpix))
        cpu_ms_s = (preferred.get("cpu_ms_per_s") or {}).get("median")
        if _is_finite_number(cpu_ms_s):
            logical = float(metrics.get("logical_processors") or 8.0)
            metrics.setdefault("cpu_mc_cost", float(cpu_ms_s) / (10.0 * logical))
        trend = preferred.get("private_bytes_per_hour") or {}
        if isinstance(trend.get("slope_late_ci95"), list):
            ci = trend["slope_late_ci95"]
            slope = trend.get("slope_late", ci[0])
            metrics.setdefault("ram_trend", {
                "slope_late": float(slope) / (1024.0 * 1024.0) if _is_finite_number(slope) else 0.0,
                "slope_late_ci95": [float(x) / (1024.0 * 1024.0) for x in ci],
            })
    return metrics


def extract_metrics_from_live_snapshot(payload: dict[str, Any]) -> dict[str, Any]:
    """Convert telemetry.get_perf_snapshot payload into evaluate_performance_score metrics."""
    snap = payload.get("snapshot") if isinstance(payload.get("snapshot"), dict) else payload
    if not isinstance(snap, dict):
        return {}
    metrics: dict[str, Any] = {}
    topo = payload.get("topology") if isinstance(payload.get("topology"), dict) else {}
    logical = snap.get("logical_processors") or topo.get("logical_cores") or 0
    if _is_finite_number(logical) and logical > 0:
        metrics["logical_processors"] = int(logical)

    # Delivery ratio from render stall ratio when valid.
    stall_avail = str(snap.get("render_stall_availability") or "").lower()
    stall_ratio = snap.get("render_stall_ratio")
    if stall_avail == "valid" and _is_finite_number(stall_ratio) and stall_ratio >= 0.0:
        metrics["delivery_ratio"] = max(0.0, min(1.0, 1.0 - float(stall_ratio)))

    # CPU multi-core (% of system logical capacity).
    cpu_avail = str(snap.get("cpu_availability") or "").lower()
    cpu_pct = snap.get("process_cpu_percent")
    if cpu_avail == "valid" and _is_finite_number(cpu_pct) and cpu_pct >= 0.0:
        metrics["cpu_mc_cost"] = float(cpu_pct)
        metrics["cpu_total_util"] = float(cpu_pct) / 100.0

    # Live CPU frequency correction fields (default-off).
    freq_avail = str(snap.get("cpu_freq_availability") or "").lower()
    freq_ratio = snap.get("cpu_freq_ratio")
    if freq_avail == "valid" and _is_finite_number(freq_ratio) and freq_ratio > 0.0:
        metrics["cpu_freq_ratio"] = float(freq_ratio)
        if _is_finite_number(snap.get("cpu_current_mhz")) and snap["cpu_current_mhz"] > 0.0:
            metrics["cpu_current_mhz"] = float(snap["cpu_current_mhz"])
        if _is_finite_number(snap.get("cpu_max_mhz")) and snap["cpu_max_mhz"] > 0.0:
            metrics["cpu_max_mhz"] = float(snap["cpu_max_mhz"])
    cycles_ghz = snap.get("cpu_thread_cycles_ghz")
    if _is_finite_number(cycles_ghz) and cycles_ghz > 0.0:
        metrics["cpu_thread_cycles_ghz"] = round(float(cycles_ghz), 3)

    # CPU single-core / UI hotspot (ms/s; fallback to UI lag proxy when role probe is disabled).
    role_avail = str(snap.get("cpu_role_availability") or "").lower()
    hot_ms = snap.get("cpu_hot_thread_ms_per_s")
    if role_avail == "valid" and _is_finite_number(hot_ms) and hot_ms >= 0.0:
        metrics["cpu_sc_cost"] = float(hot_ms)
        metrics["cpu_hot_thread_util"] = min(1.0, float(hot_ms) / 1000.0)
    else:
        ui_avail = str(snap.get("ui_lag_availability") or "").lower()
        ui_lag = snap.get("ui_lag_ms")
        if ui_avail == "valid" and _is_finite_number(ui_lag) and ui_lag >= 0.0:
            metrics["cpu_sc_cost"] = float(ui_lag) * 8.0
            metrics["cpu_hot_thread_util"] = min(1.0, float(ui_lag) / 100.0)

    roles = snap.get("cpu_roles_ms_per_s")
    if role_avail == "valid" and isinstance(roles, dict):
        metrics["cpu_roles_ms_per_s"] = {
            str(k): float(v) for k, v in roles.items() if _is_finite_number(v) and v >= 0.0
        }

    # GPU render 3D (true async GPU timestamp ms, else PresentBlock fallback).
    gpu_avail = str(snap.get("render_gpu_execution_availability") or "").lower()
    gpu_samples = snap.get("render_gpu_exec_samples") or 0
    gpu_p50 = snap.get("render_gpu_exec_p50_us")
    gpu_p95 = snap.get("render_gpu_exec_p95_us")
    if (gpu_avail == "valid" and _is_finite_number(gpu_samples) and gpu_samples > 0
            and _is_finite_number(gpu_p95) and gpu_p95 >= 0.0):
        p50 = max(0.0, float(gpu_p50)) if _is_finite_number(gpu_p50) else float(gpu_p95)
        gpu_ms = (0.7 * p50 + 0.3 * float(gpu_p95)) / 1000.0
        metrics["gpu_3d_cost"] = gpu_ms
        metrics["gpu_exec_eff_ms"] = gpu_ms
        metrics["gpu_3d_util"] = min(1.0, gpu_ms / FRAME_BUDGET_MS)
        metrics["gpu_source"] = "GPU_TS"
    else:
        stage_avail = str(snap.get("render_stage_availability") or "").lower()
        pb_samples = snap.get("render_present_block_samples") or 0
        pb_total = snap.get("render_present_block_total_us")
        if (stage_avail == "valid" and _is_finite_number(pb_samples) and pb_samples > 0
                and _is_finite_number(pb_total) and pb_total >= 0.0):
            avg_ms = (float(pb_total) / float(pb_samples)) / 1000.0
            metrics["gpu_3d_cost"] = avg_ms
            metrics["gpu_exec_eff_ms"] = avg_ms
            metrics["gpu_3d_util"] = min(1.0, avg_ms / FRAME_BUDGET_MS)
            metrics["gpu_source"] = "PRESENT_FALLBACK"

    # Media codec (% of 33.33 ms frame budget + hardware fallback gate).
    enc = snap.get("codec_encode") if isinstance(snap.get("codec_encode"), dict) else {}
    dec = snap.get("codec_decode") if isinstance(snap.get("codec_decode"), dict) else {}
    enc_valid = (
        _is_finite_number(enc.get("samples")) and enc["samples"] > 0
        and _is_finite_number(enc.get("frame_p95_us")) and enc["frame_p95_us"] >= 0.0
    )
    dec_valid = (
        _is_finite_number(dec.get("samples")) and dec["samples"] > 0
        and _is_finite_number(dec.get("frame_p95_us")) and dec["frame_p95_us"] >= 0.0
    )
    if enc_valid or dec_valid:
        enc_ms = (float(enc["frame_p95_us"]) / 1000.0) if enc_valid else 0.0
        dec_ms = (float(dec["frame_p95_us"]) / 1000.0) if dec_valid else 0.0
        if enc_valid:
            metrics["encode_frame_ms"] = enc_ms
        if dec_valid:
            metrics["decode_frame_ms"] = dec_ms
        metrics["media_engine_util_pct"] = (max(enc_ms, dec_ms) / FRAME_BUDGET_MS) * 100.0
        expected_hw = bool(enc.get("expected_hw")) or bool(dec.get("expected_hw"))
        sw_fallback = (
            (bool(enc.get("expected_hw")) and not bool(enc.get("hw_active")))
            or (bool(dec.get("expected_hw")) and not bool(dec.get("hw_active")))
            or bool(enc.get("hw_fallback"))
            or bool(dec.get("hw_fallback"))
        )
        metrics["expected_hw_codec"] = expected_hw
        metrics["hw_codec_active"] = not sw_fallback

    # Memory (RAM MiB + DXGI local VRAM MiB when enabled).
    mem_avail = str(snap.get("memory_availability") or "").lower()
    pb = snap.get("private_bytes")
    if mem_avail == "valid" and _is_finite_number(pb) and pb > 0:
        metrics["ram_mib"] = round(float(pb) / (1024.0 * 1024.0), 2)

    vram_avail = str(snap.get("gpu_vram_availability") or "").lower()
    vram_bytes = snap.get("gpu_vram_bytes")
    if vram_avail == "valid" and _is_finite_number(vram_bytes) and vram_bytes > 0:
        metrics["vram_mib"] = round(float(vram_bytes) / (1024.0 * 1024.0), 2)
        vram_budget = snap.get("gpu_vram_budget_bytes")
        if _is_finite_number(vram_budget) and vram_budget > 0:
            metrics["vram_budget_mib"] = round(float(vram_budget) / (1024.0 * 1024.0), 2)

    return metrics


def extract_metrics_auto(doc: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any] | None]:
    """Auto-detect live snapshot, exported dashboard JSON, or objective_perf report."""
    if not isinstance(doc, dict):
        return {}, None
    cal: dict[str, Any] | None = None
    if isinstance(doc.get("calibration"), dict):
        cal = doc["calibration"]
    elif isinstance(doc.get("live_snapshot"), dict) and isinstance(doc["live_snapshot"].get("calibration"), dict):
        cal = doc["live_snapshot"]["calibration"]

    if isinstance(doc.get("live_snapshot"), dict):
        return extract_metrics_from_live_snapshot(doc["live_snapshot"]), cal
    if isinstance(doc.get("snapshot"), dict):
        return extract_metrics_from_live_snapshot(doc), cal
    if "process_cpu_percent" in doc or "cpu_roles_ms_per_s" in doc or "private_bytes" in doc:
        return extract_metrics_from_live_snapshot(doc), cal
    return extract_metrics_from_observation(doc), cal


def compare_score_reports(current: dict[str, Any], baseline: dict[str, Any]) -> dict[str, Any]:
    """Compute A/B score and PassMark cost deltas between two evaluate_performance_score outputs."""
    cur_exp = current.get("experience_score") or {}
    base_exp = baseline.get("experience_score") or {}

    def _delta(a: Any, b: Any) -> float | None:
        if _is_finite_number(a) and _is_finite_number(b):
            return round(float(a) - float(b), 3)
        return None

    dims: dict[str, dict[str, Any]] = {}
    cur_dims = cur_exp.get("dimensions") or {}
    base_dims = base_exp.get("dimensions") or {}
    for key in sorted(set(cur_dims) | set(base_dims)):
        cs = (cur_dims.get(key) or {}).get("score")
        bs = (base_dims.get(key) or {}).get("score")
        dims[key] = {
            "current": cs,
            "baseline": bs,
            "delta": _delta(cs, bs),
        }

    cur_eff = current.get("version_efficiency") or {}
    base_eff = baseline.get("version_efficiency") or {}
    cur_pm_cost = ((current.get("passmark_benchmark") or {}).get("client_cost")) or {}
    base_pm_cost = ((baseline.get("passmark_benchmark") or {}).get("client_cost")) or {}
    return {
        "final_score": {
            "current": cur_exp.get("final_score"),
            "baseline": base_exp.get("final_score"),
            "delta": _delta(cur_exp.get("final_score"), base_exp.get("final_score")),
        },
        "base_score": {
            "current": cur_exp.get("base_score"),
            "baseline": base_exp.get("base_score"),
            "delta": _delta(cur_exp.get("base_score"), base_exp.get("base_score")),
        },
        "grade_current": cur_exp.get("grade"),
        "grade_baseline": base_exp.get("grade"),
        "e_cpu_per_mpixel_delta": _delta(cur_eff.get("e_cpu_per_mpixel"), base_eff.get("e_cpu_per_mpixel")),
        "e_gpu_per_mpixel_delta": _delta(cur_eff.get("e_gpu_per_mpixel"), base_eff.get("e_gpu_per_mpixel")),
        "passmark_cost_delta": {
            "cpu_mc": _delta(cur_pm_cost.get("cpu_mc"), base_pm_cost.get("cpu_mc")),
            "cpu_sc": _delta(cur_pm_cost.get("cpu_sc"), base_pm_cost.get("cpu_sc")),
            "gpu_g3d": _delta(cur_pm_cost.get("gpu_g3d"), base_pm_cost.get("gpu_g3d")),
        },
        "dimensions": dims,
    }


def load_json(path: Path) -> dict[str, Any]:
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))
