#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build="$root/build"
dist="$root/dist"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --config Release --parallel
cmake --install "$build" --config Release --prefix "$stage"

mkdir -p "$dist"
tar -czf "$dist/vofa-lite-host-linux.tar.gz" -C "$stage" vofa_lite_host
