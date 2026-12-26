# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Pure-stdlib loopback RFC 6455 obs-websocket v5 client for Perf Score Dashboard."""
from __future__ import annotations

import base64
import hashlib
import json
import os
from pathlib import Path
import secrets
import socket
import struct
import threading
import time
from typing import Any
import uuid

OP_HELLO = 0
OP_IDENTIFY = 1
OP_IDENTIFIED = 2
OP_EVENT = 5
OP_REQUEST = 6
OP_REQUEST_RESPONSE = 7

_WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
_LOOPBACK_HOSTS = frozenset({"127.0.0.1", "localhost", "::1"})
_MAX_INBOUND_BYTES = 2 * 1024 * 1024


class AutomationWsError(RuntimeError):
    def __init__(self, message: str, *, code: int | None = None, close_code: int | None = None) -> None:
        super().__init__(message)
        self.code = code
        self.close_code = close_code


def compute_obs_auth_response(secret: str, salt: str, challenge: str) -> str:
    secret_hash = hashlib.sha256((secret + salt).encode("utf-8")).digest()
    secret_b64 = base64.b64encode(secret_hash).decode("ascii")
    challenge_hash = hashlib.sha256((secret_b64 + challenge).encode("utf-8")).digest()
    return base64.b64encode(challenge_hash).decode("ascii")


def wait_for_ready_file(
    ready_file: Path,
    *,
    expected_pid: int | None = None,
    timeout: float = 30.0,
    poll_interval: float = 0.05,
) -> dict[str, Any]:
    target = Path(ready_file)
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if target.is_file():
            try:
                payload = json.loads(target.read_text(encoding="utf-8-sig"))
                port = int(payload.get("port", 0))
                pid = int(payload.get("pid", 0))
                if port > 0 and (expected_pid is None or pid == expected_pid):
                    return payload
            except (OSError, ValueError, TypeError, json.JSONDecodeError):
                pass
        time.sleep(poll_interval)
    raise AutomationWsError(f"Timed out waiting for automation WS ready file: {target}")


class AutomationWsClient:
    """Minimal thread-safe loopback obs-websocket v5 client."""

    def __init__(
        self,
        *,
        host: str = "127.0.0.1",
        port: int,
        secret: str = "",
        connect_timeout: float = 10.0,
    ) -> None:
        if host.lower() not in _LOOPBACK_HOSTS:
            raise AutomationWsError(f"Refusing non-loopback AutomationWS host: {host}")
        self.host = host
        self.port = int(port)
        self.secret = secret
        self.connect_timeout = float(connect_timeout)
        self.rpc_version: int | None = None
        self._sock: socket.socket | None = None
        self._rx_buf = bytearray()
        self._io_lock = threading.Lock()
        self._closed = False

    def connect(self) -> dict[str, Any]:
        sock = socket.create_connection((self.host, self.port), timeout=self.connect_timeout)
        sock.settimeout(self.connect_timeout)
        self._sock = sock
        self._rx_buf.clear()
        self._closed = False
        try:
            key = base64.b64encode(secrets.token_bytes(16)).decode("ascii")
            expected_accept = base64.b64encode(
                hashlib.sha1((key + _WS_GUID).encode("ascii")).digest()
            ).decode("ascii")
            host_hdr = f"[{self.host}]:{self.port}" if ":" in self.host else f"{self.host}:{self.port}"
            req = (
                f"GET / HTTP/1.1\r\n"
                f"Host: {host_hdr}\r\n"
                f"Upgrade: websocket\r\n"
                f"Connection: Upgrade\r\n"
                f"Sec-WebSocket-Key: {key}\r\n"
                f"Sec-WebSocket-Version: 13\r\n\r\n"
            ).encode("ascii")
            sock.sendall(req)

            while b"\r\n\r\n" not in self._rx_buf:
                chunk = sock.recv(4096)
                if not chunk:
                    raise AutomationWsError("Socket closed during WebSocket HTTP upgrade")
                self._rx_buf.extend(chunk)
                if len(self._rx_buf) > 65536:
                    raise AutomationWsError("HTTP upgrade headers exceeded limit")

            hdr_end = self._rx_buf.index(b"\r\n\r\n")
            raw_hdr = bytes(self._rx_buf[:hdr_end]).decode("latin1")
            del self._rx_buf[: hdr_end + 4]
            lines = raw_hdr.split("\r\n")
            if not lines or " 101 " not in f"{lines[0]} ":
                raise AutomationWsError(f"WebSocket upgrade rejected: {lines[0] if lines else 'empty'}")
            headers: dict[str, str] = {}
            for line in lines[1:]:
                if ":" in line:
                    k, v = line.split(":", 1)
                    headers[k.strip().lower()] = v.strip()
            if headers.get("sec-websocket-accept") != expected_accept:
                raise AutomationWsError("Invalid Sec-WebSocket-Accept header")

            hello = self._recv_json_locked(deadline=time.monotonic() + self.connect_timeout)
            if not isinstance(hello, dict) or hello.get("op") != OP_HELLO:
                raise AutomationWsError(f"Expected Hello (op=0), got: {hello}")
            d = hello.get("d") or {}
            advertised = d.get("supportedRpcVersions") or [d.get("rpcVersion", 1)]
            if 1 not in advertised:
                raise AutomationWsError(f"Unsupported RPC versions: {advertised}")

            identify_d: dict[str, Any] = {"rpcVersion": 1, "eventSubscriptions": 0}
            auth = d.get("authentication")
            if isinstance(auth, dict) and auth.get("salt") and auth.get("challenge"):
                if not self.secret:
                    raise AutomationWsError("AutomationWS authentication required but secret is empty")
                identify_d["authentication"] = compute_obs_auth_response(
                    self.secret, str(auth["salt"]), str(auth["challenge"])
                )
            self._send_json_locked({"op": OP_IDENTIFY, "d": identify_d})
            identified = self._recv_json_locked(deadline=time.monotonic() + self.connect_timeout)
            if not isinstance(identified, dict) or identified.get("op") != OP_IDENTIFIED:
                raise AutomationWsError(f"Expected Identified (op=2), got: {identified}")
            self.rpc_version = int((identified.get("d") or {}).get("negotiatedRpcVersion", 1))
            return identified
        except BaseException:
            self.close()
            raise

    def request(
        self,
        request_type: str,
        request_data: dict[str, Any] | None = None,
        *,
        timeout: float = 10.0,
        raise_on_error: bool = True,
    ) -> dict[str, Any]:
        req_id = uuid.uuid4().hex
        msg = {
            "op": OP_REQUEST,
            "d": {
                "requestType": request_type,
                "requestId": req_id,
                "requestData": request_data if isinstance(request_data, dict) else {},
            },
        }
        deadline = time.monotonic() + max(0.2, float(timeout))
        with self._io_lock:
            if self._sock is None or self._closed:
                raise AutomationWsError("AutomationWS client is not connected")
            self._send_json_locked(msg)
            while True:
                incoming = self._recv_json_locked(deadline=deadline)
                if incoming.get("op") == OP_EVENT:
                    continue
                if incoming.get("op") != OP_REQUEST_RESPONSE:
                    continue
                d = incoming.get("d") or {}
                if d.get("requestId") != req_id:
                    continue
                status = d.get("requestStatus") or {}
                if raise_on_error and not bool(status.get("result", False)):
                    raise AutomationWsError(
                        str(status.get("comment") or f"RPC {request_type} failed"),
                        code=int(status["code"]) if isinstance(status.get("code"), int) else None,
                    )
                return d

    def close(self) -> None:
        with self._io_lock:
            self._closed = True
            sock, self._sock = self._sock, None
            self._rx_buf.clear()
        if sock is not None:
            try:
                # Best-effort close frame (RFC 6455 masked).
                sock.settimeout(0.2)
                self._send_frame_raw(sock, 0x8, b"")
            except OSError:
                pass
            try:
                sock.close()
            except OSError:
                pass

    def _send_frame_raw(self, sock: socket.socket, opcode: int, payload: bytes) -> None:
        header = bytearray([0x80 | (opcode & 0x0F)])
        length = len(payload)
        mask = os.urandom(4)
        if length <= 125:
            header.append(0x80 | length)
        elif length <= 65535:
            header.append(0x80 | 126)
            header.extend(struct.pack("!H", length))
        else:
            header.append(0x80 | 127)
            header.extend(struct.pack("!Q", length))
        header.extend(mask)
        masked = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
        sock.sendall(bytes(header) + masked)

    def _send_json_locked(self, obj: dict[str, Any]) -> None:
        if self._sock is None:
            raise AutomationWsError("AutomationWS client is closed")
        raw = json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        self._send_frame_raw(self._sock, 0x1, raw)

    def _read_exact_locked(self, n: int, deadline: float) -> bytes:
        assert self._sock is not None
        while len(self._rx_buf) < n:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise AutomationWsError("Timed out waiting for AutomationWS frame")
            self._sock.settimeout(min(remaining, 1.0))
            try:
                chunk = self._sock.recv(max(4096, n - len(self._rx_buf)))
            except socket.timeout:
                continue
            except OSError as exc:
                raise AutomationWsError(f"AutomationWS socket error: {exc}") from exc
            if not chunk:
                raise AutomationWsError("AutomationWS connection closed by peer")
            self._rx_buf.extend(chunk)
        out = bytes(self._rx_buf[:n])
        del self._rx_buf[:n]
        return out

    def _recv_json_locked(self, *, deadline: float) -> dict[str, Any]:
        assert self._sock is not None
        fragments = bytearray()
        in_fragment = False
        while True:
            hdr = self._read_exact_locked(2, deadline)
            fin = bool(hdr[0] & 0x80)
            opcode = hdr[0] & 0x0F
            masked = bool(hdr[1] & 0x80)
            length = hdr[1] & 0x7F
            if length == 126:
                length = struct.unpack("!H", self._read_exact_locked(2, deadline))[0]
            elif length == 127:
                length = struct.unpack("!Q", self._read_exact_locked(8, deadline))[0]
            if length > _MAX_INBOUND_BYTES:
                raise AutomationWsError(f"AutomationWS frame too large: {length}")
            mask = self._read_exact_locked(4, deadline) if masked else b""
            payload = self._read_exact_locked(length, deadline) if length else b""
            if masked:
                payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))

            if opcode == 0x8:
                close_code = struct.unpack("!H", payload[:2])[0] if len(payload) >= 2 else None
                raise AutomationWsError("AutomationWS closed by server", close_code=close_code)
            if opcode == 0x9:
                # Ping -> Pong
                self._send_frame_raw(self._sock, 0xA, payload)
                continue
            if opcode == 0xA:
                continue
            if opcode == 0x1:
                if fin:
                    return json.loads(payload.decode("utf-8"))
                fragments = bytearray(payload)
                in_fragment = True
                continue
            if opcode == 0x0 and in_fragment:
                fragments.extend(payload)
                if len(fragments) > _MAX_INBOUND_BYTES:
                    raise AutomationWsError("Fragmented AutomationWS message too large")
                if fin:
                    in_fragment = False
                    return json.loads(fragments.decode("utf-8"))
