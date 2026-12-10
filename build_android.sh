#!/bin/sh
# uso: ./build_android.sh [gen|build|install] [--abi arm64-v8a]
cd "$(dirname "$0")"
CMD=${1:-build}; [ $# -gt 0 ] && shift
exec python3 -I tools/android.py "$CMD" "$@"
