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

# A later empty entry must not be able to replace a verified regular file.
mkdir -p "$tmp/empty-stage/lib"
: > "$tmp/empty-stage/lib/libggml-cuda.so"
tar -cf "$tmp/duplicate.tar" -C "$stage" .
tar -rf "$tmp/duplicate.tar" -C "$tmp/empty-stage" ./lib/libggml-cuda.so
gzip "$tmp/duplicate.tar"
if bash "$root/install/verify-cuda-packages.sh" "$tmp/duplicate.tar.gz" "$windows_package" 2>/dev/null; then
  echo 'A later empty tar member with the required name was accepted' >&2
  exit 1
fi

# Tar also extracts both spellings to the same path.
tar -cf "$tmp/alias.tar" -C "$stage" .
tar -rf "$tmp/alias.tar" -C "$tmp/empty-stage" lib/libggml-cuda.so
gzip "$tmp/alias.tar"
if bash "$root/install/verify-cuda-packages.sh" "$tmp/alias.tar.gz" "$windows_package" 2>/dev/null; then
  echo 'A tar member aliasing the required extraction path was accepted' >&2
  exit 1
fi

: > "$windows/empty.dll"
(cd "$windows" && zip -qr "$tmp/duplicate.zip" .)
zipnote "$tmp/duplicate.zip" |
  awk '/^@ empty[.]dll$/ { print; print "@=ggml-cuda.dll"; next } { print }' |
  zipnote -w "$tmp/duplicate.zip"
if bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$tmp/duplicate.zip" 2>/dev/null; then
  echo 'An empty ZIP member with the same required name was accepted' >&2
  exit 1
fi
cp "$windows_package" "$tmp/case-alias.zip"
(cd "$windows" && zip -q "$tmp/case-alias.zip" empty.dll)
zipnote "$tmp/case-alias.zip" |
  awk '/^@ empty[.]dll$/ { print; print "@=GGML-CUDA.DLL"; next } { print }' |
  zipnote -w "$tmp/case-alias.zip"
if bash "$root/install/verify-cuda-packages.sh" "$linux_package" "$tmp/case-alias.zip" 2>/dev/null; then
  echo 'A ZIP member with case aliasing the required extraction path was accepted' >&2
  exit 1
fi
rm "$windows/empty.dll"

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
