#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
stage="$tmp/stage with spaces"
cuda="$tmp/cuda with spaces"
mkdir -p "$stage/lib" "$cuda/lib" "$cuda/licenses"
printf 'backend' > "$stage/lib/libggml-cuda.so"
printf 'probe' > "$stage/tinto-cuda-probe"
for notice in NVIDIA-CUDA-RUNTIME-LICENSE.txt NVIDIA-CUBLAS-LICENSE.txt; do
  printf '%s' "$notice" > "$cuda/licenses/$notice"
done
for name in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  printf '%s' "$name" > "$cuda/lib/$name"
done
"$root/install/package-cuda.sh" "$stage" "$cuda"
for name in libcudart.so.13 libcublas.so.13 libcublasLt.so.13; do
  cmp "$stage/lib/$name" "$cuda/lib/$name"
done
for notice in NVIDIA-CUDA-RUNTIME-LICENSE.txt NVIDIA-CUBLAS-LICENSE.txt; do
  cmp "$stage/licenses/$notice" "$cuda/licenses/$notice"
done

windows="$tmp/windows stage"
mkdir -p "$windows/licenses"
for name in tinto-cuda-probe.exe ggml-cuda.dll cudart64_13.dll cublas64_13.dll cublasLt64_13.dll; do
  printf '%s' "$name" > "$windows/$name"
done
cp "$stage"/licenses/*.txt "$windows/licenses/"
linux_package="$tmp/linux.tar.gz"
windows_package="$tmp/windows.zip"
tar -czf "$linux_package" -C "$stage" .
(cd "$windows" && zip -qr "$windows_package" .)
bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$windows_package"

# Native Compress-Archive can use backslash separators for nested ZIP members.
cp "$windows_package" "$tmp/backslash.zip"
zipnote "$tmp/backslash.zip" |
  awk '/^@ licenses\// && $0 !~ /\/$/ {
    print
    sub(/^@ licenses\//, "@=licenses\\")
    print
    next
  }
  { print }' | zipnote -w "$tmp/backslash.zip"
bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$tmp/backslash.zip"

# A word at the end of another filename must not match the required basename.
mv "$windows/ggml-cuda.dll" "$windows/wrong ggml-cuda.dll"
(cd "$windows" && zip -qr "$tmp/suffixed.zip" .)
if bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$tmp/suffixed.zip" 2>/dev/null; then
  echo 'A Windows filename ending in the required name was accepted' >&2
  exit 1
fi
mv "$windows/wrong ggml-cuda.dll" "$windows/ggml-cuda.dll"

mv "$windows/ggml-cuda.dll" "$windows/licenses/ggml-cuda.dll"
(cd "$windows" && zip -qr "$tmp/misplaced.zip" .)
if bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$tmp/misplaced.zip" 2>/dev/null; then
  echo 'A misplaced Windows CUDA library was accepted' >&2
  exit 1
fi
mv "$stage/lib/libggml-cuda.so" "$stage/lib/libggml-cuda.so.bak"
ln -s libggml-cuda.so.bak "$stage/lib/libggml-cuda.so"
tar -czf "$tmp/renamed.tar.gz" -C "$stage" .
if bash "$root/install/verify-cuda-packages.sh" "$tmp/renamed.tar.gz" "$windows_package" 2>/dev/null; then
  echo 'A Linux archive without the CUDA module was accepted' >&2
  exit 1
fi
mv "$stage/lib/libggml-cuda.so.bak" "$stage/lib/libggml-cuda.so"
rm "$cuda/lib/libcublas.so.13"
if "$root/install/package-cuda.sh" "$stage" "$cuda" 2>/dev/null; then
  echo 'Missing CUDA library was accepted' >&2
  exit 1
fi
