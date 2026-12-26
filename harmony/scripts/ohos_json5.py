# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

"""Shared JSON5 and ArkTS/ETS comment-stripping helpers for HarmonyOS scripts."""

from __future__ import annotations

import re
from typing import List


def strip_json5_comments(text: str) -> str:
    """Strip //, /* */, and trailing commas from JSON5 while preserving string literals."""
    no_comments = strip_comments_preserving_strings(text)
    return re.sub(r",(\s*[}\]])", r"\1", no_comments)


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
