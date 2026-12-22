#!/usr/bin/env bash
# Install tinto on Debian-based or Arch-based x86_64 Linux.
set -euo pipefail

repo=mochapulse/tinto-transcribe-tool
version=
branch=
package=
prefix=
minimal=false
system=false
update=false
uninstall=false
bin_dir="$HOME/.local/bin"
app_dir="$HOME/.local/lib/tinto"

fail() { printf 'install: %s\n' "$*" >&2; exit 1; }
as_root() {
  if [[ $EUID -eq 0 ]]; then
    "$@"
  elif command -v sudo >/dev/null; then
    sudo "$@"
  else
    fail 'installing system packages requires root or sudo'
  fi
}

usage() {
  cat <<'HELP'
Usage: install.sh [-n|--minimal] [-s|--system | --prefix DIR]
                  [-v|--release TAG | --main | --branch NAME | -p|--package ARCHIVE]
                  [--update] [--uninstall]
  -n, --minimal          Skip the model downloads.
  -s, --system           Install the command under /usr/local/bin.
      --prefix DIR       Install the command under DIR/bin and the files under DIR/lib/tinto.
  -v, --release TAG      Install a specific tag instead of the latest release (--version works too).
      --main             Install the latest CI package of main (no release needed).
      --branch NAME      Install the latest CI package of a branch, e.g. feat/mybranch.
  -p, --package ARCHIVE  Install a local archive with its .sha256 file alongside.
      --update           Install the latest release only when it is newer than the installed one.
      --uninstall        Remove tinto; ~/.tinto (or $TINTO_HOME) is kept.
An install or update first removes every file of the installed version, then installs the new
one; it never changes ~/.tinto and never migrates data.
Environment: TINTO_BRANCH, TINTO_RELEASE, TINTO_PREFIX, TINTO_UPDATE=1, TINTO_UNINSTALL=1,
TINTO_MINIMAL=1, GITHUB_TOKEN (API rate limits).
HELP
}

[[ -z "${TINTO_BRANCH:-}" ]] || branch="$TINTO_BRANCH"
[[ -z "${TINTO_RELEASE:-}" ]] || version="$TINTO_RELEASE"
[[ -z "${TINTO_PREFIX:-}" ]] || prefix="$TINTO_PREFIX"
[[ "${TINTO_UPDATE:-}" != 1 ]] || update=true
[[ "${TINTO_UNINSTALL:-}" != 1 ]] || uninstall=true
[[ "${TINTO_MINIMAL:-}" != 1 ]] || minimal=true

while (($#)); do
  case "$1" in
    -n|--minimal) minimal=true ;;
    -s|--system) system=true ;;
    --prefix) (($# >= 2)) || fail "$1 requires a directory"; prefix="$2"; shift ;;
    -v|--version|--release) (($# >= 2)) || fail "$1 requires a release version"; version="$2"; shift ;;
    --main) [[ -z "$branch" || "$branch" == main ]] || fail '--main and --branch cannot be combined'; branch=main ;;
    --branch) (($# >= 2)) || fail "$1 requires a branch name"
      [[ -z "$branch" || "$branch" == "$2" ]] || fail '--main and --branch cannot be combined'
      branch="$2"; shift ;;
    -p|--package) (($# >= 2)) || fail "$1 requires a local archive"; package="$2"; shift ;;
    --update) update=true ;;
    --uninstall) uninstall=true ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; fail "unknown option: $1" ;;
  esac
  shift
done

selectors=0
[[ -z "$version" ]] || selectors=$((selectors + 1))
[[ -z "$branch" ]] || selectors=$((selectors + 1))
[[ -z "$package" ]] || selectors=$((selectors + 1))
((selectors <= 1)) || fail 'use only one of --release, --main/--branch, and --package'
[[ "$update" == false || ( -z "$branch" && -z "$package" ) ]] || fail '--update works with releases only'
[[ "$uninstall" == false || ( "$selectors" -eq 0 && "$update" == false ) ]] ||
  fail '--uninstall cannot be combined with an install option'
[[ "$system" == false || -z "$prefix" ]] || fail 'use only one of --system and --prefix'
[[ -z "$branch" || "$branch" =~ ^[A-Za-z0-9._/-]+$ ]] || fail 'invalid branch name'

if [[ "$system" == true ]]; then
  bin_dir=/usr/local/bin
  app_dir=/usr/local/lib/tinto
elif [[ -n "$prefix" ]]; then
  prefix=$(realpath -m -- "$prefix")
  bin_dir="$prefix/bin"
  app_dir="$prefix/lib/tinto"
fi

if [[ -n "$version" && "$version" != v* ]]; then version="v$version"; fi

# Removing the install folder must never remove the data folder: refuse when it is inside.
data_dir=$(realpath -m -- "${TINTO_HOME:-$HOME/.tinto}")
app_real=$(realpath -m -- "$app_dir")
if [[ "$data_dir" == "$app_real" || "$data_dir" == "$app_real"/* ]]; then
  fail "ERROR: TINTO_HOME ($data_dir) is inside the install folder ($app_dir); nothing was changed. Choose another TINTO_HOME or --prefix."
fi

# Run a file operation as root only for the system install.
file_op() {
  if [[ "$system" == true ]]; then as_root "$@"; else "$@"; fi
}

# An installation is the folder $app_dir (which only tinto uses: binaries, libraries, licences)
# and the $bin_dir/tinto link to it. There is no manifest: removing the whole folder removes
# every file of the installed version, whatever version it was. The data folder (~/.tinto or
# $TINTO_HOME: jobs, audio, transcripts, profile) is never touched.
remove_installation() {
  local installation active
  installation=$(realpath -m -- "$app_dir")
  # Check executable paths inside this installation across data homes and
  # versions. System prefixes can have workers owned by other users, so their
  # process paths need the same privilege as removal.
  active=$(file_op bash -c '
    expected=$1
    for entry in /proc/[0-9]*/exe; do
      path=$(readlink -- "$entry" 2>/dev/null) || continue
      if [[ "$path" == "$expected/"* ]]; then
        printf "%s" "$path"
        break
      fi
    done
  ' bash "$installation") || fail "could not check for processes using $installation"
  if [[ -n "$active" ]]; then
    fail 'stop running tinto processes before changing an active installation'
  fi
  if [[ -L "$bin_dir/tinto" && "$(readlink "$bin_dir/tinto")" == "$app_dir/tinto" ]]; then
    file_op rm -f "$bin_dir/tinto"
  fi
  if [[ -e "$app_dir" || -L "$app_dir" ]]; then
    file_op rm -rf "$app_dir"
    printf 'install: removed %s\n' "$app_dir"
    return 0
  fi
  return 1
}

if [[ "$uninstall" == true ]]; then
  remove_installation || printf 'install: no tinto installation at %s\n' "$app_dir"
  printf 'install: done; the tinto data folder (~/.tinto or $TINTO_HOME) was kept\n'
  exit 0
fi

[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || fail 'requires x86_64 Linux'
[[ -r /etc/os-release ]] || fail 'cannot detect the Linux distribution'
# shellcheck disable=SC1091
. /etc/os-release

case " ${ID:-} ${ID_LIKE:-} " in
  *' debian '*|*' ubuntu '*)
    family=debian
    dependencies=(ca-certificates curl tar gzip coreutils libpulse0 libgomp1 libstdc++6 util-linux)
    missing=()
    for dep in "${dependencies[@]}"; do
      [[ $(dpkg-query -W -f='${Status}' "$dep" 2>/dev/null || true) == 'install ok installed' ]] ||
        missing+=("$dep")
    done
    if ((${#missing[@]})); then
      as_root apt-get update
      as_root apt-get install -y --no-install-recommends "${missing[@]}"
    fi ;;
  *' arch '*|*' archlinux '*|*' manjaro '*|*' endeavouros '*)
    family=arch
    dependencies=(ca-certificates curl tar gzip coreutils libpulse gcc-libs util-linux)
    missing=()
    for dep in "${dependencies[@]}"; do
      pacman -Q "$dep" >/dev/null 2>&1 || missing+=("$dep")
    done
    if ((${#missing[@]})); then
      as_root pacman -S --needed --noconfirm "${missing[@]}" ||
        fail 'update the Arch system with pacman -Syu and retry'
    fi ;;
  *) fail "unsupported distribution: ${ID:-unknown}; use a Debian-based or Arch-based system" ;;
esac

printf 'install: detected %s (%s)\n' "$family" "${PRETTY_NAME:-Linux}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

curl_auth=()
[[ -z "${GITHUB_TOKEN:-}" ]] || curl_auth=(-H "Authorization: Bearer $GITHUB_TOKEN")
github_api() {
  curl -fsSL --retry 3 -H 'User-Agent: tinto-installer' ${curl_auth[@]+"${curl_auth[@]}"} "$1"
}

# The API may return the JSON on one line, so match the field instead of a whole line.
release_tag() { grep -o '"tag_name": *"[^"]*"' | head -n1 | sed 's/^[^:]*: *"//; s/"$//' || true; }

if [[ "$update" == true ]]; then
  latest=$(github_api "https://api.github.com/repos/$repo/releases/latest" |
    release_tag)
  [[ "$latest" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail 'invalid or unavailable release version'
  if [[ -x "$app_dir/tinto" ]] && current=$("$app_dir/tinto" -v 2>/dev/null) &&
     [[ "$current" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    newest=$(printf '%s\n%s\n' "$current" "${latest#v}" | sort -V | tail -n1)
    if [[ "$newest" == "$current" ]]; then
      printf 'install: already up to date (%s)\n' "$current"
      exit 0
    fi
    printf 'install: updating %s -> %s\n' "$current" "${latest#v}"
  else
    printf 'install: tinto is not installed; installing %s\n' "$latest"
  fi
  version="$latest"
fi

if [[ -z "$package" ]]; then
  if [[ -n "$branch" ]]; then
    # CI publishes every branch build as a rolling pre-release named branch-<sanitized name>.
    tag="branch-$(printf '%s' "$branch" | sed 's/[^A-Za-z0-9._-]/-/g')"
    metadata=$(github_api "https://api.github.com/repos/$repo/releases/tags/$tag") ||
      fail "no CI package for branch '$branch' (release $tag); push the branch and wait for CI to finish"
    # The API may return the JSON on one line, so match the field instead of a whole line.
    url=$(printf '%s\n' "$metadata" |
      grep -o '"browser_download_url": *"[^"]*tinto-v[0-9.]*-linux-x86_64\.tar\.gz"' |
      head -n1 | sed 's/^[^:]*: *"//; s/"$//' || true)
    [[ -n "$url" ]] || fail "release $tag has no Linux package"
    commit=$(printf '%s\n' "$metadata" | grep -o 'Commit [0-9a-f]\{7,40\}' | head -n1 || true)
    [[ -z "$commit" ]] || printf 'install: %s of branch %s\n' "$commit" "$branch"
    package="$tmp/${url##*/}"
    curl -fSL --retry 3 -o "$package" "$url"
    curl -fsSL --retry 3 -o "$package.sha256" "$url.sha256"
  else
    if [[ -z "$version" ]]; then
      version=$(github_api "https://api.github.com/repos/$repo/releases/latest" |
        release_tag)
    fi
    [[ "$version" == v* ]] || version="v$version"
    [[ "$version" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail 'invalid or unavailable release version'
    asset="tinto-$version-linux-x86_64.tar.gz"
    release="https://github.com/$repo/releases/download/$version"
    package="$tmp/$asset"
    curl -fSL --retry 3 -o "$package" "$release/$asset"
    curl -fsSL --retry 3 -o "$package.sha256" "$release/$asset.sha256"
  fi
fi

[[ -r "$package" && -r "$package.sha256" ]] || fail 'cannot read the archive and its .sha256 file'
read -r expected _ < "$package.sha256"
[[ "$expected" =~ ^[[:xdigit:]]{64}$ ]] || fail 'invalid package checksum'
actual=$(sha256sum < "$package")
[[ "${actual%% *}" == "${expected,,}" ]] || fail 'package checksum did not match'

mkdir "$tmp/bundle"
tar -xzf "$package" -C "$tmp/bundle"
exe="$tmp/bundle/tinto"
[[ -x "$exe" ]] || fail 'package does not contain tinto'
installed_version=$("$exe" -v)
if [[ -n "$version" && "v$installed_version" != "$version" ]]; then
  fail 'binary version does not match the requested release'
fi

# An update replaces the installation: the previous version's files are removed first, so
# nothing of it is left behind. Data under ~/.tinto is kept and never migrated.
if remove_installation; then printf 'install: replaced the previous installation\n'; fi

if [[ "$system" == true ]]; then
  as_root mkdir -p "$bin_dir" "$app_dir"
  as_root cp -a "$tmp/bundle/." "$app_dir/"
  as_root ln -sfn "$app_dir/tinto" "$bin_dir/tinto"
else
  mkdir -p "$bin_dir" "$app_dir"
  cp -a "$tmp/bundle/." "$app_dir/"
  ln -sfn "$app_dir/tinto" "$bin_dir/tinto"
fi

# An existing profile belongs to the user (it holds the calibrated picks): an update never
# rewrites it, and an old-format one is reported by health, never converted.
if [[ -f "${TINTO_HOME:-$HOME/.tinto}/profile.json" ]]; then
  printf 'install: kept the existing profile; run tinto init to write a new one\n'
  [[ "$minimal" == true ]] || "$bin_dir/tinto" health ||
    fail "tinto health reported a problem; fix it and run 'tinto init' to finish the model setup"
elif [[ "$minimal" == true ]]; then
  "$bin_dir/tinto" init -n
else
  # Keep automatic setup separate from the terminal menu.
  "$bin_dir/tinto" init </dev/null
  "$bin_dir/tinto" health
fi
printf 'install: tinto %s installed at %s/tinto\n' "$installed_version" "$bin_dir"
case ":$PATH:" in
  *":$bin_dir:"*) ;;
  *) printf 'Add %s to PATH or use %s/tinto directly.\n' "$bin_dir" "$bin_dir" ;;
esac
printf 'Run tinto --help for examples.\n'
