#!/usr/bin/env bash
# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "${script_dir}/build/configure.py" "$@"
