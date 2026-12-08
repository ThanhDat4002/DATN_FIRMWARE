#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$PROJECT_ROOT"

make -s app
exec "$PROJECT_ROOT/build/datn_app" --mode mock "$@"
