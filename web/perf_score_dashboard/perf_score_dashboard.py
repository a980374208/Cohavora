# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Standalone local web dashboard for Cohavora normalized performance scoring.

Connects to a running Cohavora instance over loopback AutomationWS on demand,
enables whitebox performance probes only while attached (and disables them cleanly
on disconnect / exit), and also supports offline JSON evaluation and A/B comparison.

Reuses perf_score_engine.py as the single scoring formula source of truth.
"""
from __future__ import annotations

import argparse
import atexit
from collections import deque
import hmac
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import importlib.util
import json
from pathlib import Path
import re
import secrets
import sys
import threading
import time
from typing import Any
from urllib.parse import parse_qs, urlparse
import webbrowser

_THIS_DIR = Path(__file__).resolve().parent


def _load_sibling(module_name: str, filename: str):
    cached = sys.modules.get(module_name)
    if cached is not None:
        return cached
    target = _THIS_DIR / filename
    spec = importlib.util.spec_from_file_location(module_name, target)
    if spec is None or spec.loader is None:
        raise ImportError(f"Cannot load sibling module {target}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[module_name] = module
    spec.loader.exec_module(module)
    return module


perf_score_engine = _load_sibling("_cohavora_web_perf_score_engine", "perf_score_engine.py")
_ws_client = _load_sibling("_cohavora_web_ws_client", "ws_client.py")
AutomationWsClient = _ws_client.AutomationWsClient
AutomationWsError = _ws_client.AutomationWsError
wait_for_ready_file = _ws_client.wait_for_ready_file

DEFAULT_ANCHORS_PATH = _THIS_DIR / "data" / "perf_score_anchors.template.json"
DEFAULT_TIER_MAP_PATH = _THIS_DIR / "data" / "hardware_tier_mapping.json"
DEFAULT_UI_HTML_PATH = _THIS_DIR / "index.html"
DEFAULT_I18N_JS_PATH = _THIS_DIR / "i18n.js"
DEFAULT_PROFILE = "rtc_meeting_1080p30_10stream"
_MAX_BODY_BYTES = 4 * 1024 * 1024
_CONTROLLED_READY_NAME_RE = re.compile(r"^(?:ready|[a-z0-9][a-z0-9._-]*[._-]ready)\.json$")


def _validate_ready_file_path(ready_file: Any) -> Path:
    if not isinstance(ready_file, str):
        raise ValueError("ready_file must be a string path")
    raw = ready_file.strip()
    if not raw:
        raise ValueError("ready_file must not be empty")
    if "\x00" in raw or any(ord(ch) < 32 for ch in raw):
        raise ValueError("ready_file contains invalid control characters")
    if raw.startswith("\\\\") or raw.startswith("//"):
        raise ValueError("ready_file must not be a UNC or network share path")
    if ".." in re.split(r"[\\/]+", raw):
        raise ValueError("ready_file must not contain '..' path traversal")
    target = Path(raw)
    if ".." in target.parts:
        raise ValueError("ready_file must not contain '..' path traversal")
    if target.suffix.lower() != ".json":
        raise ValueError("ready_file must have a .json suffix")
    if not _CONTROLLED_READY_NAME_RE.match(target.name.lower()):
        raise ValueError("ready_file filename must match a controlled *ready.json name")
    if target.is_symlink():
        raise ValueError("ready_file must not be a symbolic link")
    if target.exists() and not target.is_file():
        raise ValueError("ready_file must point to a regular file")
    return target


class PerfDashboardSession:
    """Thread-safe controller owning one optional loopback AutomationWS session."""

    def __init__(
        self,
        *,
        anchors: dict[str, Any],
        tier_map: dict[str, Any] | None = None,
        sample_interval_s: float = 1.0,
        history_len: int = 300,
    ) -> None:
        self.anchors = anchors
        self.tier_map = tier_map
        self.sample_interval_s = max(0.25, float(sample_interval_s))
        self._lock = threading.Lock()
        self._client: AutomationWsClient | None = None
        self._endpoint_desc = ""
        self._probe_enabled = False
        self._probe_owned = False
        self._latest_payload: dict[str, Any] | None = None
        self._cached_calibration: dict[str, Any] | None = None
        self._passmark_override: dict[str, Any] | None = None
        self._last_error: str = ""
        self._history: deque[dict[str, Any]] = deque(maxlen=max(10, int(history_len)))
        self._stop_event = threading.Event()
        self._poller: threading.Thread | None = None

    def meta(self) -> dict[str, Any]:
        profiles = self.anchors.get("profiles") or {}
        with self._lock:
            connected = self._client is not None
            endpoint = self._endpoint_desc
            probe_enabled = self._probe_enabled
        return {
            "ok": True,
            "connected": connected,
            "endpoint": endpoint,
            "probe_enabled": probe_enabled,
            "default_profile": DEFAULT_PROFILE if DEFAULT_PROFILE in profiles else next(iter(profiles), ""),
            "profiles": list(profiles.keys()),
            "reference_machine": self.anchors.get("reference_machine") or {},
            "has_tier_map": bool(self.tier_map),
        }

    def connect(
        self,
        *,
        port: int | None = None,
        ready_file: str | None = None,
        secret: str,
        enable_probe: bool = True,
        timeout: float = 10.0,
    ) -> dict[str, Any]:
        if not secret:
            raise ValueError("secret is required")
        target_port = int(port) if port else 0
        if ready_file is not None and ready_file != "":
            validated_ready = _validate_ready_file_path(ready_file)
            ready = wait_for_ready_file(validated_ready, timeout=timeout)
            target_port = int(ready.get("port") or 0)
        if target_port <= 0:
            raise ValueError("Provide a valid loopback port or ready_file")

        self.disconnect()

        client = AutomationWsClient(host="127.0.0.1", port=target_port, secret=secret, connect_timeout=timeout)
        client.connect()
        probe_enabled = False
        probe_owned = False
        try:
            if enable_probe:
                resp = client.request(
                    "telemetry.set_perf_probe_enabled",
                    {"enabled": True, "reset": True},
                    timeout=5.0,
                )
                probe_enabled = bool((resp.get("responseData") or {}).get("enabled", True))
                probe_owned = probe_enabled
            snap_resp = client.request("telemetry.get_perf_snapshot", {}, timeout=5.0)
            payload = snap_resp.get("responseData") or {}
        except Exception:
            client.close()
            raise

        with self._lock:
            self._client = client
            self._endpoint_desc = f"127.0.0.1:{target_port}"
            self._probe_enabled = bool(payload.get("perfProbeEnabled", probe_enabled))
            self._probe_owned = probe_owned
            self._latest_payload = payload
            if isinstance(payload.get("calibration"), dict):
                self._cached_calibration = payload["calibration"]
            self._last_error = ""
            self._history.clear()
            self._append_history_locked(payload)
            self._stop_event.clear()
            self._poller = threading.Thread(target=self._poll_loop, name="perf-score-poller", daemon=True)
            self._poller.start()

        return self.state(DEFAULT_PROFILE)

    def disconnect(self) -> dict[str, Any]:
        self._stop_event.set()
        with self._lock:
            poller, self._poller = self._poller, None
            client, self._client = self._client, None
            probe_owned, self._probe_owned = self._probe_owned, False
            self._probe_enabled = False
            self._endpoint_desc = ""
            self._latest_payload = None
            self._cached_calibration = None
            self._passmark_override = None
            self._last_error = ""
            self._history.clear()
        if poller is not None and poller is not threading.current_thread() and poller.is_alive():
            poller.join(timeout=2.0)
        if client is not None:
            if probe_owned:
                try:
                    client.request(
                        "telemetry.set_perf_probe_enabled",
                        {"enabled": False, "reset": False},
                        timeout=2.5,
                        raise_on_error=False,
                    )
                except Exception:
                    pass
            try:
                client.close()
            except Exception:
                pass
        return {"ok": True, "connected": False, "probe_enabled": False}

    def close(self) -> None:
        self.disconnect()

    def set_probe(self, enabled: bool, *, reset: bool = True) -> dict[str, Any]:
        with self._lock:
            client = self._client
        if client is None:
            raise RuntimeError("Not connected to Cohavora AutomationWS")
        resp = client.request(
            "telemetry.set_perf_probe_enabled",
            {"enabled": bool(enabled), "reset": bool(reset)},
            timeout=5.0,
        )
        data = resp.get("responseData") or {}
        actual = bool(data.get("enabled", enabled))
        with self._lock:
            self._probe_enabled = actual
            self._probe_owned = actual
        self.sample_once()
        return {"ok": True, "enabled": actual, "previousEnabled": bool(data.get("previousEnabled", False))}

    def set_passmark_override(self, override: dict[str, Any] | None) -> dict[str, Any]:
        cleaned: dict[str, float] = {}
        if isinstance(override, dict):
            for key in ("passmark_cpu_mc", "passmark_cpu_sc", "passmark_g3d"):
                val = override.get(key)
                if type(val) in (int, float) and val > 0:
                    cleaned[key] = float(val)
        with self._lock:
            self._passmark_override = cleaned if cleaned else None
            current = self._passmark_override
        return {"ok": True, "passmark_override": current}

    def run_calibration(
        self,
        *,
        run_cpu: bool = True,
        run_gpu: bool = True,
        run_media: bool = True,
    ) -> dict[str, Any]:
        with self._lock:
            client = self._client
        if client is None:
            raise RuntimeError("Not connected to Cohavora AutomationWS")
        resp = client.request(
            "telemetry.run_perf_calibration",
            {"runCpu": bool(run_cpu), "runGpu": bool(run_gpu), "runMedia": bool(run_media)},
            timeout=25.0,
        )
        data = resp.get("responseData") or {}
        receipt = data.get("receipt")
        if isinstance(receipt, dict):
            with self._lock:
                self._cached_calibration = receipt
        return data

    def sample_once(self) -> dict[str, Any] | None:
        with self._lock:
            client = self._client
        if client is None:
            return None
        try:
            resp = client.request("telemetry.get_perf_snapshot", {}, timeout=5.0)
            payload = snap = resp.get("responseData") or {}
            with self._lock:
                self._latest_payload = payload
                self._probe_enabled = bool(payload.get("perfProbeEnabled", self._probe_enabled))
                if isinstance(payload.get("calibration"), dict):
                    self._cached_calibration = payload["calibration"]
                self._last_error = ""
                self._append_history_locked(payload)
            return snap
        except Exception as exc:
            with self._lock:
                self._last_error = str(exc)
            return None

    def _poll_loop(self) -> None:
        while not self._stop_event.wait(self.sample_interval_s):
            if self._client is None:
                return
            self.sample_once()

    def _append_history_locked(self, payload: dict[str, Any]) -> None:
        snap = payload.get("snapshot") if isinstance(payload.get("snapshot"), dict) else None
        if not snap:
            return
        ts = time.time()
        metrics = perf_score_engine.extract_metrics_from_live_snapshot(payload)
        cal = payload.get("calibration") if isinstance(payload.get("calibration"), dict) else self._cached_calibration
        profiles = self.anchors.get("profiles") or {}
        prof = DEFAULT_PROFILE if DEFAULT_PROFILE in profiles else next(iter(profiles), "")
        score_val = None
        cpu_mc_pm_cost = None
        if prof:
            try:
                res = perf_score_engine.evaluate_performance_score(
                    metrics,
                    self.anchors,
                    profile_name=prof,
                    calibration=cal,
                    tier_map=self.tier_map,
                    passmark_override=self._passmark_override,
                )
                score_val = (res.get("experience_score") or {}).get("final_score")
                cpu_mc_pm_cost = ((res.get("passmark_benchmark") or {}).get("client_cost") or {}).get("cpu_mc")
            except Exception:
                score_val = None
        self._history.append({
            "ts": round(ts, 2),
            "rev": snap.get("revision"),
            "score": score_val,
            "cpu_pct": metrics.get("cpu_mc_cost"),
            "cpu_mc_passmark_cost": cpu_mc_pm_cost,
            "hot_ms": metrics.get("cpu_sc_cost"),
            "gpu_ms": metrics.get("gpu_exec_eff_ms"),
            "ram_mib": metrics.get("ram_mib"),
            "vram_mib": metrics.get("vram_mib"),
        })

    def state(self, profile_name: str | None = None) -> dict[str, Any]:
        profiles = self.anchors.get("profiles") or {}
        selected = profile_name if profile_name in profiles else (
            DEFAULT_PROFILE if DEFAULT_PROFILE in profiles else next(iter(profiles), "")
        )
        with self._lock:
            connected = self._client is not None
            endpoint = self._endpoint_desc
            probe_enabled = self._probe_enabled
            payload = self._latest_payload
            cal = self._cached_calibration
            pm_override = self._passmark_override
            last_error = self._last_error
            history = list(self._history)[-120:]

        score_doc = None
        metrics: dict[str, Any] = {}
        if payload and payload.get("hasSnapshot") and isinstance(payload.get("snapshot"), dict) and selected:
            metrics = perf_score_engine.extract_metrics_from_live_snapshot(payload)
            score_doc = perf_score_engine.evaluate_performance_score(
                metrics,
                self.anchors,
                profile_name=selected,
                calibration=cal,
                tier_map=self.tier_map,
                passmark_override=pm_override,
            )
        return {
            "ok": True,
            "connected": connected,
            "endpoint": endpoint,
            "probe_enabled": probe_enabled,
            "profile": selected,
            "last_error": last_error,
            "in_meeting": bool((payload or {}).get("inMeeting", False)),
            "meeting_state": (payload or {}).get("meetingState", "Idle"),
            "topology": (payload or {}).get("topology") or {},
            "calibration": cal,
            "passmark_override": pm_override,
            "live_snapshot": payload,
            "metrics": metrics,
            "performance_score": score_doc,
            "history": history,
        }

    def export_report(self, profile_name: str | None = None) -> dict[str, Any]:
        st = self.state(profile_name)
        return {
            "schema": "cohavora_perf_dashboard_export_v1",
            "exported_at_epoch": round(time.time(), 3),
            "profile": st["profile"],
            "calibration": st["calibration"],
            "live_snapshot": st["live_snapshot"],
            "performance_score": st["performance_score"],
            "history": st["history"],
        }

    def evaluate_offline(
        self,
        *,
        report: dict[str, Any],
        profile_name: str | None = None,
        calibration: dict[str, Any] | None = None,
        baseline: dict[str, Any] | None = None,
        passmark_override: dict[str, Any] | None = None,
    ) -> dict[str, Any]:
        profiles = self.anchors.get("profiles") or {}
        selected = profile_name if profile_name in profiles else (
            DEFAULT_PROFILE if DEFAULT_PROFILE in profiles else next(iter(profiles), "")
        )
        metrics, embedded_cal = perf_score_engine.extract_metrics_auto(report)
        cal = calibration if isinstance(calibration, dict) else embedded_cal
        result = perf_score_engine.evaluate_performance_score(
            metrics,
            self.anchors,
            profile_name=selected,
            calibration=cal,
            tier_map=self.tier_map,
            passmark_override=passmark_override,
        )
        diff = None
        if isinstance(baseline, dict):
            base_metrics, base_cal = perf_score_engine.extract_metrics_auto(baseline)
            base_res = perf_score_engine.evaluate_performance_score(
                base_metrics,
                self.anchors,
                profile_name=selected,
                calibration=base_cal or cal,
                tier_map=self.tier_map,
                passmark_override=passmark_override,
            )
            diff = perf_score_engine.compare_score_reports(result, base_res)
        return {
            "ok": True,
            "profile": selected,
            "metrics": metrics,
            "calibration": cal,
            "performance_score": result,
            "comparison": diff,
        }


class PerfDashboardServer(ThreadingHTTPServer):
    allow_reuse_address = True

    def __init__(
        self,
        server_address: tuple[str, int],
        session: PerfDashboardSession,
        ui_html_path: Path = DEFAULT_UI_HTML_PATH,
        i18n_js_path: Path | None = None,
    ) -> None:
        self.session = session
        self.ui_html_path = Path(ui_html_path)
        if i18n_js_path is not None:
            self.i18n_js_path = Path(i18n_js_path)
        else:
            sibling_i18n = self.ui_html_path.with_name("i18n.js")
            self.i18n_js_path = sibling_i18n if sibling_i18n.is_file() else DEFAULT_I18N_JS_PATH
        self.csrf_token = secrets.token_hex(24)
        super().__init__(server_address, _DashboardHandler)

    def allowed_hosts(self) -> frozenset[str]:
        port = int(self.server_address[1])
        return frozenset({
            f"127.0.0.1:{port}",
            f"localhost:{port}",
            f"[::1]:{port}",
            "127.0.0.1",
            "localhost",
            "[::1]",
        })

    def allowed_origins(self) -> frozenset[str]:
        port = int(self.server_address[1])
        origins = {
            f"http://127.0.0.1:{port}",
            f"http://localhost:{port}",
            f"http://[::1]:{port}",
        }
        if port == 80:
            origins.update({"http://127.0.0.1", "http://localhost", "http://[::1]"})
        return frozenset(origins)


class _DashboardHandler(BaseHTTPRequestHandler):
    def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
        return

    def _validate_host(self, server: PerfDashboardServer) -> bool:
        hosts = self.headers.get_all("Host") or []
        if len(hosts) != 1:
            return False
        return hosts[0].strip().lower() in server.allowed_hosts()

    def _validate_origin(self, server: PerfDashboardServer) -> bool:
        origins = self.headers.get_all("Origin") or []
        if not origins:
            return True
        if len(origins) != 1:
            return False
        return origins[0].strip().lower() in server.allowed_origins()

    def _validate_post_security(self, server: PerfDashboardServer) -> str | None:
        if not self._validate_host(server):
            return "Forbidden Host header"
        raw_ct = (self.headers.get("Content-Type") or "").strip()
        media_type = raw_ct.split(";", 1)[0].strip().lower()
        if media_type != "application/json":
            return "Forbidden Content-Type: application/json is required"
        if not self._validate_origin(server):
            return "Forbidden Origin header"
        token = (self.headers.get("X-Cohavora-Token") or "").strip()
        if not token or not hmac.compare_digest(token, server.csrf_token):
            return "Forbidden: missing or invalid X-Cohavora-Token"
        return None

    def _render_ui_html(self, server: PerfDashboardServer) -> bytes:
        raw_html = server.ui_html_path.read_text(encoding="utf-8")
        token_script = (
            f"<script>window.__COHAVORA_DASHBOARD_TOKEN__ = {json.dumps(server.csrf_token)};</script>"
        )
        if "</head>" in raw_html:
            rendered = raw_html.replace("</head>", f"  {token_script}\n</head>", 1)
        else:
            rendered = token_script + raw_html
        return rendered.encode("utf-8")

    def _send_json(self, doc: dict[str, Any], status: HTTPStatus = HTTPStatus.OK) -> None:
        raw = json.dumps(doc, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _read_json_body(self) -> dict[str, Any]:
        length = int(self.headers.get("Content-Length") or "0")
        if length < 0 or length > _MAX_BODY_BYTES:
            raise ValueError("Invalid request body size")
        if length == 0:
            return {}
        raw = self.rfile.read(length)
        data = json.loads(raw.decode("utf-8"))
        if not isinstance(data, dict):
            raise ValueError("JSON body must be an object")
        return data

    def do_GET(self) -> None:  # noqa: N802
        server: PerfDashboardServer = self.server  # type: ignore[assignment]
        if not self._validate_host(server):
            self._send_json({"ok": False, "error": "Forbidden Host header"}, HTTPStatus.FORBIDDEN)
            return
        if not self._validate_origin(server):
            self._send_json({"ok": False, "error": "Forbidden Origin header"}, HTTPStatus.FORBIDDEN)
            return
        parsed = urlparse(self.path)
        path = parsed.path
        qs = parse_qs(parsed.query)
        profile = (qs.get("profile") or [None])[0]
        try:
            if path in ("/", "/index.html"):
                html = self._render_ui_html(server)
                self.send_response(HTTPStatus.OK)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Cache-Control", "no-store")
                self.send_header("X-Content-Type-Options", "nosniff")
                self.send_header("Content-Length", str(len(html)))
                self.end_headers()
                self.wfile.write(html)
                return
            if path == "/i18n.js":
                if not server.i18n_js_path.is_file():
                    self._send_json({"ok": False, "error": "i18n.js not found"}, HTTPStatus.NOT_FOUND)
                    return
                js_bytes = server.i18n_js_path.read_bytes()
                self.send_response(HTTPStatus.OK)
                self.send_header("Content-Type", "application/javascript; charset=utf-8")
                self.send_header("Cache-Control", "no-store")
                self.send_header("X-Content-Type-Options", "nosniff")
                self.send_header("Content-Length", str(len(js_bytes)))
                self.end_headers()
                self.wfile.write(js_bytes)
                return
            if path == "/api/meta":
                self._send_json(server.session.meta())
                return
            if path == "/api/live/state":
                self._send_json(server.session.state(profile))
                return
            if path == "/api/live/export":
                self._send_json(server.session.export_report(profile))
                return
            self._send_json({"ok": False, "error": f"Unknown endpoint: {path}"}, HTTPStatus.NOT_FOUND)
        except Exception as exc:
            self._send_json({"ok": False, "error": str(exc)}, HTTPStatus.BAD_REQUEST)

    def _drain_small_body(self) -> None:
        """Drain small unread POST bodies before replying 403 so Windows Winsock does not RST."""
        try:
            length = int(self.headers.get("Content-Length") or "0")
        except ValueError:
            return
        if 0 < length <= 65536:
            try:
                self.rfile.read(length)
            except OSError:
                pass

    def do_POST(self) -> None:  # noqa: N802
        server: PerfDashboardServer = self.server  # type: ignore[assignment]
        sec_error = self._validate_post_security(server)
        if sec_error is not None:
            self._drain_small_body()
            self._send_json({"ok": False, "error": sec_error}, HTTPStatus.FORBIDDEN)
            return
        path = urlparse(self.path).path
        try:
            body = self._read_json_body()
            if path == "/api/live/connect":
                res = server.session.connect(
                    port=body.get("port"),
                    ready_file=body.get("ready_file"),
                    secret=str(body.get("secret") or ""),
                    enable_probe=bool(body.get("enable_probe", True)),
                )
                self._send_json(res)
                return
            if path == "/api/live/disconnect":
                self._send_json(server.session.disconnect())
                return
            if path == "/api/live/probe":
                self._send_json(
                    server.session.set_probe(
                        bool(body.get("enabled", False)),
                        reset=bool(body.get("reset", True)),
                    )
                )
                return
            if path == "/api/live/calibrate":
                res = server.session.run_calibration(
                    run_cpu=bool(body.get("run_cpu", True)),
                    run_gpu=bool(body.get("run_gpu", True)),
                    run_media=bool(body.get("run_media", True)),
                )
                self._send_json(res)
                return
            if path == "/api/live/passmark-override":
                self._send_json(server.session.set_passmark_override(body.get("passmark_override")))
                return
            if path == "/api/offline/evaluate":
                report = body.get("report")
                if not isinstance(report, dict):
                    raise ValueError("Field 'report' (JSON object) is required")
                self._send_json(
                    server.session.evaluate_offline(
                        report=report,
                        profile_name=body.get("profile"),
                        calibration=body.get("calibration"),
                        baseline=body.get("baseline"),
                        passmark_override=body.get("passmark_override"),
                    )
                )
                return
            self._send_json({"ok": False, "error": f"Unknown endpoint: {path}"}, HTTPStatus.NOT_FOUND)
        except (ValueError, KeyError, RuntimeError, AutomationWsError) as exc:
            self._send_json({"ok": False, "error": str(exc)}, HTTPStatus.BAD_REQUEST)
        except Exception as exc:
            self._send_json({"ok": False, "error": str(exc)}, HTTPStatus.INTERNAL_SERVER_ERROR)


def create_server(
    *,
    host: str = "127.0.0.1",
    port: int = 8765,
    anchors_path: Path = DEFAULT_ANCHORS_PATH,
    tier_map_path: Path = DEFAULT_TIER_MAP_PATH,
    sample_interval_s: float = 1.0,
) -> PerfDashboardServer:
    if host != "127.0.0.1":
        raise ValueError("Dashboard binds strictly to 127.0.0.1")
    anchors = perf_score_engine.load_json(anchors_path)
    tier_map = perf_score_engine.load_json(tier_map_path) if tier_map_path and tier_map_path.is_file() else None
    session = PerfDashboardSession(anchors=anchors, tier_map=tier_map, sample_interval_s=sample_interval_s)
    return PerfDashboardServer((host, int(port)), session)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--anchors", type=Path, default=DEFAULT_ANCHORS_PATH)
    parser.add_argument("--tier-map", type=Path, default=DEFAULT_TIER_MAP_PATH)
    parser.add_argument("--interval", type=float, default=1.0)
    parser.add_argument("--ready-file", type=Path)
    parser.add_argument("--secret-env", default="COHAVORA_AUTOMATION_WS_SECRET")
    parser.add_argument("--open", action="store_true", help="Open browser UI automatically")
    args = parser.parse_args(argv)

    server = create_server(
        host=args.host,
        port=args.port,
        anchors_path=args.anchors,
        tier_map_path=args.tier_map,
        sample_interval_s=args.interval,
    )
    atexit.register(server.session.close)
    actual_port = server.server_address[1]
    url = f"http://{args.host}:{actual_port}/"

    if args.ready_file is not None:
        import os
        secret = os.environ.get(args.secret_env, "")
        if secret:
            server.session.connect(ready_file=str(args.ready_file.resolve()), secret=secret, enable_probe=True)

    print(f"Cohavora Perf Score Dashboard listening on {url}", flush=True)
    if args.open:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.session.close()
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
