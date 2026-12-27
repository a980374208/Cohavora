# Cohavora Perf Score Dashboard

Standalone, zero-dependency Python loopback web dashboard and PassMark dual-anchor scoring engine for Cohavora desktop clients.

## Directory Layout

- `perf_score_dashboard.py` — Pure-stdlib `127.0.0.1` HTTP server and session controller managing on-demand `AutomationWS` attachment, live 1 Hz polling, idle v2 hardware calibration, JSON export, offline replay, and A/B comparison.
- `perf_score_engine.py` — Single source of truth for the normalized scoring formula (PassMark `CPU Mark MC/SC` + `G3D Mark`, 2A reference-machine normalization, L1-resident `Int/SHA-256 + FP32` catalog throttle calibration, weakest-link cap, anti-cheat gates, and dual-threshold hardware tier inversion).
- `ws_client.py` — Minimal loopback-only RFC 6455 obs-websocket v5 client (zero external dependencies).
- `index.html` & `i18n.js` — Zero-CDN Dark/Light Web UI with 17-language support (`auto` + 17 native endonyms persisted in `localStorage`, Arabic rendered in LTR chrome with BiDi text), live PassMark cards, manual override, 5-dimension table, 8-role CPU attribution, SVG trend chart, offline replay & A/B diff.
- `data/perf_score_anchors.template.json` — Reference machine (`i5-12400 + GTX 1650`) PassMark and v2 micro-benchmark anchors per scenario profile.
- `data/hardware_tier_mapping.json` — PassMark tier thresholds and representative CPU/GPU catalog (supporting PCI `vendor_id:device_id` and normalized model matching).

## Quick Start (Standalone)

```powershell
python -B web/perf_score_dashboard/perf_score_dashboard.py --port 8765 --open
```

Options: `--host 127.0.0.1` (strictly loopback), `--port`, `--anchors`, `--tier-map`, `--interval`, `--ready-file`, `--secret-env`, `--open`.

## Probe Lifecycle & Zero Overhead

- Product whitebox probes (DX11/OpenGL async GPU timestamps, codec duration histograms, thread-role CPU sampling, DXGI local VRAM, and CPU frequency snapshots) are **OFF by default** inside `Cohavora`.
- Connecting from the dashboard sends `telemetry.set_perf_probe_enabled({enabled: true})`; disconnecting or stopping the dashboard sends `{enabled: false}` and clears cached payloads and DXGI handles cleanly.
- Calibration (`telemetry.run_perf_calibration`) runs the v2 composite micro-benchmark (`libyuv` + `Int/SHA-256` + `FP32` + DX11 precompiled ALU/texture shader) only on explicit idle trigger.

## Private Test Repo Integration

`Cohavora-test` keeps thin forwarding shims at `tests/runtime/tools/meeting/perf_score_dashboard.py` and `perf_score_engine.py` that resolve this directory dynamically via `integration/source_paths.py`, so existing test commands, `objective_perf.py --score-anchors`, and unit tests continue to work without duplicating files.
