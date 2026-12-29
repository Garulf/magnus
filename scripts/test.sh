#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

cmake -S . -B build/tests -G Ninja >/dev/null
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
uv run --no-project --with pytest pytest -q -p no:cacheprovider tests
