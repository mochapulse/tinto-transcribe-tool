#!/usr/bin/env bash
# Installer tests for install/install.sh (T27). Usage: test-install.sh <install.sh> <tinto> <scratch>
# Everything happens under <scratch> with a temporary prefix and TINTO_HOME; nothing system-wide
# is touched and no network is used (local packages only).
set -euo pipefail

installer=$(realpath "$1")
tinto=$(realpath "$2")
scratch=$3
rm -rf "$scratch"
mkdir -p "$scratch"
scratch=$(realpath "$scratch")

fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
expect() { [[ "$1" == "$2" ]] || fail "$3 (got '$1', expected '$2')"; }

prefix="$scratch/prefix"
export TINTO_HOME="$scratch/home"
unset TINTO_PREFIX TINTO_UPDATE TINTO_UNINSTALL TINTO_BRANCH TINTO_RELEASE TINTO_MINIMAL

# make_package <name> [extra file...]: the archive holds the real tinto plus the extra files.
make_package() {
  local name=$1; shift
  local dir="$scratch/bundle-$name"
  mkdir -p "$dir"
  cp "$tinto" "$dir/tinto"
  local extra
  for extra in "$@"; do
    mkdir -p "$dir/$(dirname "$extra")"
    printf '%s\n' "$name" > "$dir/$extra"
  done
  tar -czf "$scratch/$name.tar.gz" -C "$dir" .
  (cd "$scratch" && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
}

make_package old licenses/OLD-LICENSE lib/libold.so old-only.txt
make_package new licenses/NEW-LICENSE

install_pkg() { bash "$installer" -n --prefix "$prefix" -p "$scratch/$1.tar.gz"; }

# Absence of any UI-less option (the release always ships everything).
if grep -qiE 'no-?ui|ui-?less|headless' "$installer" "$(dirname "$installer")/install.ps1"; then
  fail 'an installer mentions a UI-less install'
fi
if bash "$installer" --no-ui >"$scratch/no-ui.out" 2>&1; then fail '--no-ui was accepted'; fi
grep -q 'unknown option: --no-ui' "$scratch/no-ui.out" || fail '--no-ui is not rejected as unknown'
if bash "$installer" --help | grep -qiE 'no-?ui|ui-?less'; then fail 'help mentions a UI-less install'; fi

# Fresh install of the old version.
install_pkg old >"$scratch/install-old.out"
for f in tinto licenses/OLD-LICENSE lib/libold.so old-only.txt; do
  [[ -e "$prefix/lib/tinto/$f" ]] || fail "old install is missing $f"
done
[[ -L "$prefix/bin/tinto" ]] || fail 'old install has no command link'

# User data under TINTO_HOME (created by init -n) plus files the installer must never delete.
[[ -f "$TINTO_HOME/profile.json" ]] || fail 'init did not write the profile'
mkdir -p "$TINTO_HOME/jobs/job-1"
printf 'audio\n' > "$TINTO_HOME/jobs/job-1/audio.wav"
printf 'text\n' > "$TINTO_HOME/jobs/job-1/transcript.md"
before=$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)

# Update: every file of the old version is gone, the new ones are there, data is untouched.
install_pkg new >"$scratch/install-new.out"
grep -q 'replaced the previous installation' "$scratch/install-new.out" || fail 'update did not report the replacement'
for f in licenses/OLD-LICENSE lib/libold.so old-only.txt lib; do
  [[ ! -e "$prefix/lib/tinto/$f" ]] || fail "update left $f of the old version behind"
done
[[ -e "$prefix/lib/tinto/licenses/NEW-LICENSE" && -x "$prefix/lib/tinto/tinto" ]] || fail 'new files missing'
[[ "$(readlink "$prefix/bin/tinto")" == "$prefix/lib/tinto/tinto" ]] || fail 'command link is wrong'
expect "$(cd "$prefix/lib/tinto" && find . -type f | sort | tr '\n' ' ')" \
  './licenses/NEW-LICENSE ./tinto ' 'the install holds exactly the new package'
after=$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)
expect "$after" "$before" 'the data folder changed during the update'

# Uninstall removes the installation and keeps the data.
bash "$installer" --uninstall --prefix "$prefix" >"$scratch/uninstall.out"
[[ ! -e "$prefix/lib/tinto" && ! -e "$prefix/bin/tinto" && ! -L "$prefix/bin/tinto" ]] ||
  fail 'uninstall left files behind'
expect "$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)" "$before" \
  'the data folder changed during the uninstall'
bash "$installer" --uninstall --prefix "$prefix" | grep -q 'no tinto installation' ||
  fail 'a second uninstall is not a clean no-op'

printf 'install tests: ok\n'
