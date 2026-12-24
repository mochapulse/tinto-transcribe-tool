#!/usr/bin/env bash
# Require the CPU inference libraries and reject NVIDIA components in the base archives.
set -euo pipefail
export LC_ALL=C
if [[ $# != 2 ]]; then
  echo 'Usage: verify-base-packages.sh <linux-tar.gz> <windows.zip>' >&2
  exit 2
fi

verify_members() {
  local members=$1 package=$2 entry
  shift 2
  for entry in "$@"; do
    if ! grep -Fx -- "$entry" <<< "$members" >/dev/null; then
      echo "Missing CPU package file in $package: $entry" >&2
      return 1
    fi
  done
  if grep -Ei '(^|/)(lib)?(ggml-cuda|cuda|cudart|cublas|nvrtc|nvjitlink|nvidia)([._0-9-]|lt)' <<< "$members"; then
    echo "Unexpected NVIDIA component in $package" >&2
    return 1
  fi
}

linux_members=$(tar --quoting-style=escape -tzf "$1" | sed 's|^\./||')
windows_members=$(unzip -Z1 "$2" | tr '\\' '/' | sed 's|^\./||' | tr '[:upper:]' '[:lower:]')

verify_members "$linux_members" "$1" \
  tinto tinto-cuda-probe tinto.png bench-table.json \
  lib/libwhisper.so lib/libggml-cpu.so lib/libsherpa-onnx-c-api.so lib/libonnxruntime.so
verify_members "$windows_members" "$2" \
  tinto.exe tinto-tray.exe tinto-cuda-probe.exe bench-table.json whisper.dll ggml-cpu.dll sherpa-onnx-c-api.dll \
  onnxruntime.dll onnxruntime_providers_shared.dll tinto.onnxruntime.manifest
