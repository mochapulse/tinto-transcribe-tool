#!/usr/bin/env bash
# Build the prototype from WSL with the MSVC Build Tools installed on Windows.
# Sources are copied to a Windows folder because MSVC builds poorly over \\wsl$ paths.
set -eu
repo=$(cd "$(dirname "$0")/../.." && pwd)
windows_env() { (cd /mnt/c && cmd.exe /c "echo %$1%") | tr -d '\r'; }
work_win="$(windows_env TEMP)\\tinto-ui-spike"
out_win="$(windows_env USERPROFILE)\\Downloads\\tinto-ui-spike"
work=$(wslpath "$work_win")
out=$(wslpath "$out_win")
vswhere="/mnt/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
vs=$("$vswhere" -products '*' -latest -property installationPath | tr -d '\r')
cmake="$(wslpath "$vs")/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"

mkdir -p "$work/tools/ui-spike" "$work/src/branding/windows" "$out"
cp "$repo"/tools/ui-spike/{CMakeLists.txt,main.cpp} "$work/tools/ui-spike/"
cp "$repo"/src/branding/windows/* "$work/src/branding/windows/"
"$cmake" -S "$work_win\\tools\\ui-spike" -B "$work_win\\build"
"$cmake" --build "$work_win\\build" --config Release
cp "$work/build/Release/tinto-ui-spike.exe" "$out/tinto-ui-drafts.exe"
echo "Built: $out_win\\tinto-ui-drafts.exe"
