#!/bin/sh
# Build an engine .so from an adapter source with the OHOS clang toolchain.
# Usage: ./build_engine.sh <source.c> [output.so]
set -e
SRC="$1"
OUT="${2:-libS2AEngine.so}"
SDK="${OHOS_SDK:-$HOME/ohos-sdk/command-line-tools/sdk}"
CLANG="$SDK/default/openharmony/native/llvm/bin/clang"
if [ ! -x "$CLANG" ]; then
  echo "clang not found at $CLANG (set OHOS_SDK)" >&2
  exit 1
fi
exec "$CLANG" --target=aarch64-linux-ohos \
  --sysroot="$SDK/default/openharmony/native/sysroot" \
  -shared -fPIC -O2 -o "$OUT" "$SRC" \
  -lvulkan -lnative_window -lhilog_ndk.z
