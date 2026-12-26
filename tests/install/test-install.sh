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

prefix="$scratch/prefix with spaces"
export TINTO_HOME="$scratch/home"
unset TINTO_PREFIX TINTO_UPDATE TINTO_UNINSTALL TINTO_BRANCH TINTO_RELEASE TINTO_MINIMAL

# The installer adds missing system packages with the package manager, which would use the network and
# change the machine (and can outlast the test timeout). These stubs report every package as present.
stubs="$scratch/stubs"
mkdir -p "$stubs"
printf '#!/bin/sh\nprintf "install ok installed"\n' > "$stubs/dpkg-query"
printf '#!/bin/sh\nexit 0\n' > "$stubs/pacman"
printf '#!/bin/sh\necho "test: the installer asked for sudo: $*" >&2\nexit 1\n' > "$stubs/sudo"
chmod +x "$stubs/dpkg-query" "$stubs/pacman" "$stubs/sudo"
export PATH="$stubs:$PATH"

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

make_package old licenses/OLD-LICENSE lib/libold.so old-only.txt bench-table.json
make_package new licenses/NEW-LICENSE bench-table.json

install_pkg() { bash "$installer" -n --prefix "$prefix" -p "$scratch/$1.tar.gz"; }

# Absence of any UI-less option (the release always ships everything).
if grep -qiE 'no-?ui|ui-?less|headless' "$installer" "$(dirname "$installer")/install.ps1"; then
  fail 'an installer mentions a UI-less install'
fi
if bash "$installer" --no-ui >"$scratch/no-ui.out" 2>&1; then fail '--no-ui was accepted'; fi
grep -q 'unknown option: --no-ui' "$scratch/no-ui.out" || fail '--no-ui is not rejected as unknown'
if bash "$installer" --help | grep -qiE 'no-?ui|ui-?less'; then fail 'help mentions a UI-less install'; fi

# A full install in a terminal keeps automatic init noninteractive. This fixture
# avoids model downloads while checking the stdin delivered by the installer.
if command -v script >/dev/null; then
  fixture="$scratch/terminal-fixture"
  mkdir -p "$fixture"
  cat > "$fixture/tinto" <<'EOF'
#!/usr/bin/env bash
set -eu
case $1 in
  -v) printf '0.0.1\n' ;;
  init)
    [[ ! -t 0 ]]
    mkdir -p "$TINTO_HOME"
    printf '{}\n' > "$TINTO_HOME/profile.json"
    ;;
  health) [[ -f "$TINTO_HOME/profile.json" ]] ;;
  *) exit 1 ;;
esac
EOF
  chmod +x "$fixture/tinto"
  tar -czf "$scratch/terminal.tar.gz" -C "$fixture" .
  (cd "$scratch" && sha256sum terminal.tar.gz > terminal.tar.gz.sha256)
  export TINTO_INSTALL_TEST_SCRIPT="$installer" TINTO_INSTALL_TEST_ROOT="$scratch"
  TINTO_HOME="$scratch/terminal home" script -qec \
    'bash "$TINTO_INSTALL_TEST_SCRIPT" --prefix "$TINTO_INSTALL_TEST_ROOT/terminal prefix" -p "$TINTO_INSTALL_TEST_ROOT/terminal.tar.gz"' \
    /dev/null > "$scratch/terminal.out"
  [[ -f "$scratch/terminal home/profile.json" ]] || fail 'terminal installation did not run automatic init'
fi

# Fresh install of the old version.
install_pkg old >"$scratch/install-old.out"
for f in tinto licenses/OLD-LICENSE lib/libold.so old-only.txt bench-table.json; do
  [[ -e "$prefix/lib/tinto/$f" ]] || fail "old install is missing $f"
done
[[ -L "$prefix/bin/tinto" ]] || fail 'old install has no command link'

# User data under TINTO_HOME (created by init -n) plus files the installer must never delete.
[[ -f "$TINTO_HOME/profile.json" ]] || fail 'init did not write the profile'
mkdir -p "$TINTO_HOME/jobs/job-1"
printf 'audio\n' > "$TINTO_HOME/jobs/job-1/audio.wav"
printf 'text\n' > "$TINTO_HOME/jobs/job-1/transcript.md"
# Downloaded models and the CUDA add-on live with the data, so no update fetches them again.
mkdir -p "$TINTO_HOME/models" "$TINTO_HOME/cuda/pin"
printf 'weights\n' > "$TINTO_HOME/models/model.bin"
printf 'runtime\n' > "$TINTO_HOME/cuda/pin/libggml-cuda.so"
# This stale worker PID belongs to the unrelated installer test process and
# must not block maintenance. A real process of this installation uses another home.
cat > "$TINTO_HOME/jobs/job-1/job.json" <<'EOF'
{"version":1,"tinto_version":"0.3.0","id":"job-1","created":"2026-12-20T00:00:00Z","config":"{}","committed_frames":0,"models":{"transcription":"","diarization":""},"stages":{"record":{"state":"complete","percent":100,"checkpoint":"","error":""},"transcribe":{"state":"running","percent":25,"checkpoint":"","error":""},"diarize":{"state":"pending","percent":0,"checkpoint":"","error":""}}}
EOF
printf '%s\n' "$$" > "$TINTO_HOME/jobs/job-1/transcribe.pid"
nested="$prefix/lib/tinto/nested"
mkdir -p "$scratch/worker-home" "$nested"
ln "$prefix/lib/tinto/tinto" "$nested/tinto"
stop_worker() {
  kill "$worker_pid" 2>/dev/null || true
  wait "$worker_pid" 2>/dev/null || true
}
active_data=$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)
for worker in "$prefix/bin/tinto" "$nested/tinto"; do
  coproc TINTO_WORKER {
    export TINTO_HOME="$scratch/worker-home"
    exec "$worker" serve
  }
  worker_pid=$TINTO_WORKER_PID
  trap stop_worker EXIT
  printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"protocol_version"}' >&"${TINTO_WORKER[1]}"
  IFS= read -r -t 10 response <&"${TINTO_WORKER[0]}" || fail 'the real tinto process did not start'
  [[ "$response" == *'"result"'* ]] || fail 'the real tinto process did not answer'
  if install_pkg new >"$scratch/active-replace.out" 2>&1; then fail "replacement accepted $worker"; fi
  if bash "$installer" --uninstall --prefix "$prefix" >"$scratch/active-uninstall.out" 2>&1; then
    fail "uninstall accepted $worker"
  fi
  for operation in active-replace active-uninstall; do
    grep -q 'active installation' "$scratch/$operation.out" || fail "active guard did not explain $operation"
  done
  [[ -f "$prefix/lib/tinto/old-only.txt" && -L "$prefix/bin/tinto" ]] ||
    fail 'the active guard changed the installation'
  expect "$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)" "$active_data" \
    'the active guard changed the data'
  stop_worker
  trap - EXIT
done
before=$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)

# Update: every file of the old version is gone, the new ones are there, data is untouched.
install_pkg new >"$scratch/install-new.out"
grep -q 'replaced the previous installation' "$scratch/install-new.out" || fail 'update did not report the replacement'
for f in licenses/OLD-LICENSE lib/libold.so old-only.txt lib; do
  [[ ! -e "$prefix/lib/tinto/$f" ]] || fail "update left $f of the old version behind"
done
[[ -e "$prefix/lib/tinto/licenses/NEW-LICENSE" && -x "$prefix/lib/tinto/tinto" ]] || fail 'new files missing'
[[ "$(readlink "$prefix/bin/tinto")" == "$prefix/lib/tinto/tinto" ]] || fail 'command link is wrong'
expect "$(cat "$prefix/lib/tinto/bench-table.json")" new 'the update did not replace the bench table'
expect "$(cd "$prefix/lib/tinto" && find . -type f | sort | tr '\n' ' ')" \
  './bench-table.json ./licenses/NEW-LICENSE ./tinto ' 'the install holds exactly the new package'
after=$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)
expect "$after" "$before" 'the data folder changed during the update'

# `tinto update` hands this installation's prefix to the published installer. A stub curl stands in
# for the download and returns a script that prints what it was given.
curl_stub="$scratch/curl stub"
mkdir -p "$curl_stub"
cat > "$curl_stub/curl" <<'EOF'
#!/bin/sh
echo "echo installer-url=$2"
echo 'printf "installer-arg=%s\n" "$@"'
EOF
chmod +x "$curl_stub/curl"
for command in update upgrade -u; do
  PATH="$curl_stub:$PATH" "$prefix/bin/tinto" "$command" >"$scratch/$command.out"
  expect "$(tr '\n' ' ' < "$scratch/$command.out")" \
    "installer-url=https://raw.githubusercontent.com/mochapulse/tinto-transcribe-tool/main/install/install.sh installer-arg=--update installer-arg=--prefix installer-arg=$(realpath "$prefix") " \
    "tinto $command did not run the installer for this installation"
done

# With nothing newer, `--update` asks which release is the latest and downloads nothing.
cat > "$curl_stub/curl" <<EOF
#!/bin/sh
echo "\$*" >> "$scratch/curl.log"
printf '{"tag_name": "v%s"}' "$("$tinto" -v)"
EOF
again=$(PATH="$curl_stub:$PATH" bash "$installer" --update --prefix "$prefix")
grep -q 'already up to date' <<<"$again" || fail '--update did not report that it is up to date'
expect "$(wc -l < "$scratch/curl.log" | tr -d ' ')" 1 '--update downloaded something although up to date'
grep -q 'releases/latest' "$scratch/curl.log" || fail '--update did not ask for the latest release'
[[ -x "$prefix/lib/tinto/tinto" ]] || fail '--update removed the installation'

# Uninstall removes the installation and keeps the data.
bash "$installer" --uninstall --prefix "$prefix" >"$scratch/uninstall.out"
[[ ! -e "$prefix/lib/tinto" && ! -e "$prefix/bin/tinto" && ! -L "$prefix/bin/tinto" ]] ||
  fail 'uninstall left files behind'
expect "$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)" "$before" \
  'the data folder changed during the uninstall'
# Captured first: `grep -q` leaving early would break the installer's pipe while it still writes.
again=$(bash "$installer" --uninstall --prefix "$prefix")
grep -q 'no tinto installation' <<<"$again" ||
  fail 'a second uninstall is not a clean no-op'

# Uninstall removes the whole folder even when tinto itself is missing, and keeps the data.
mkdir -p "$prefix/lib/tinto/lib"
printf 'x\n' > "$prefix/lib/tinto/lib/leftover.so"
bash "$installer" --uninstall --prefix "$prefix" >"$scratch/uninstall-broken.out"
[[ ! -e "$prefix/lib/tinto" ]] || fail 'uninstall without tinto left the folder behind'
expect "$(cd "$TINTO_HOME" && find . -type f -exec sha256sum {} + | sort)" "$before" \
  'the data folder changed during the uninstall without tinto'

# A version with no jobs command still blocks removal while its binary is running.
mkdir -p "$prefix/lib/tinto"
cp "$(command -v bash)" "$prefix/lib/tinto/tinto"
coproc TINTO_LEGACY {
  exec "$prefix/lib/tinto/tinto" -c 'read -r line'
}
worker_pid=$TINTO_LEGACY_PID
trap stop_worker EXIT
for ((attempt=0; attempt<100; attempt++)); do
  [[ $(readlink "/proc/$worker_pid/exe" 2>/dev/null) == "$prefix/lib/tinto/tinto" ]] && break
  sleep 0.01
done
if bash "$installer" --uninstall --prefix "$prefix" >"$scratch/legacy.out" 2>&1; then
  fail 'uninstall accepted an active legacy process'
fi
grep -q 'active installation' "$scratch/legacy.out" || fail 'legacy guard did not explain the refusal'
stop_worker
trap - EXIT
bash "$installer" --uninstall --prefix "$prefix"
[[ ! -e "$prefix/lib/tinto" ]] || fail 'inactive legacy executable prevented uninstall'

# A TINTO_HOME inside the install folder is refused for install, update and uninstall.
inner="$prefix/lib/tinto/data"
mkdir -p "$inner"
printf 'keep\n' > "$inner/keep.txt"
for args in "-n -p $scratch/new.tar.gz" "--uninstall"; do
  # shellcheck disable=SC2086
  if TINTO_HOME="$inner" bash "$installer" --prefix "$prefix" $args >"$scratch/inside.out" 2>&1; then
    fail "installer accepted a TINTO_HOME inside the install folder ($args)"
  fi
  grep -q 'TINTO_HOME' "$scratch/inside.out" && grep -q "$prefix/lib/tinto" "$scratch/inside.out" ||
    fail "the refusal does not name TINTO_HOME and the install folder ($args)"
  [[ "$(cat "$inner/keep.txt")" == keep ]] || fail "data was removed ($args)"
done
rm -rf "$prefix/lib/tinto"

printf 'install tests: ok\n'
