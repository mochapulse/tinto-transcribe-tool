#!/usr/bin/env bash
#
# arch-09-profile  —  prototype of the CLI's install-time `init` step.
#
# Explores the machine's hardware, decides sensible default parameters for it,
# and writes a machine profile. The real CLI reads this profile so casual users
# never have to pass flags. Precedence at runtime:
#     CLI flag  >  machine profile (this file)  >  built-in default
#
# Heuristic only; it mirrors the built-in default table of `tinto init`. The real
# CLI prefers the measured pick from bench-table.json (docs/bench-table.md).
#
# Output: JSON at $TINTO_HOME/profile.json (default ~/.tinto/profile.json).
#
set -euo pipefail

TINTO_HOME="${TINTO_HOME:-$HOME/.tinto}"
PROFILE="${TINTO_PROFILE:-$TINTO_HOME/profile.json}"

# ---------- explore hardware ----------
os="$(uname -s)"
distro="$( (. /etc/os-release 2>/dev/null && echo "$ID") || echo unknown)"
cpu="$(lscpu 2>/dev/null | awk -F: '/Model name/{gsub(/^ +/,"",$2);print $2;exit}')"
cores_phys="$(lscpu 2>/dev/null | awk -F: '/^Core\(s\) per socket/{c=$2} /^Socket\(s\)/{s=$2} END{gsub(/ /,"",c);gsub(/ /,"",s); print (c*s>0)?c*s:0}')"
threads_log="$(nproc 2>/dev/null || echo 1)"
[ "${cores_phys:-0}" -gt 0 ] 2>/dev/null || cores_phys="$threads_log"
ram_gb="$(awk '/MemTotal/{printf "%d", $2/1024/1024}' /proc/meminfo 2>/dev/null || echo 0)"
has_avx2="$(grep -qm1 avx2 /proc/cpuinfo 2>/dev/null && echo true || echo false)"
gpu_desc="$(lspci 2>/dev/null | grep -iE 'vga|3d|display' | sed 's/.*: //' | paste -sd'; ' - || echo '')"

accel="cpu"
command -v nvidia-smi >/dev/null 2>&1 && accel="cuda"
command -v rocminfo   >/dev/null 2>&1 && accel="rocm"

# ---------- decide defaults ----------
# Plan D9: one transcription model and one diarization model per machine, no
# live/batch split. This is the built-in default table of `tinto init`; the real
# CLI prefers the measured pick from bench-table.json when one is installed.
threads_batch=$(( cores_phys > 0 ? cores_phys : 1 ))

vram_mb=0
if command -v nvidia-smi >/dev/null 2>&1; then
    vram_mb="$(nvidia-smi --query-gpu=memory.total --format=csv,noheader,nounits 2>/dev/null \
        | sort -n | tail -1 | tr -dc '0-9')"
    vram_mb="${vram_mb:-0}"
fi

if [ "$accel" != "cpu" ] || [ "$cores_phys" -ge 8 ]; then
    transcription_model="large-v3-turbo"
    note="GPU or 8+ CPU cores: turbo."
elif [ "$cores_phys" -ge 4 ]; then
    transcription_model="small"
    note="4-7 CPU cores: small."
else
    transcription_model="base"
    note="Few CPU cores: base only."
fi
diarization_model="sherpa-pyannote-3.0-titanet-small"

# low RAM caps model size
if [ "${ram_gb:-0}" -lt 3 ] 2>/dev/null; then
    transcription_model="base"
    note="$note Low RAM (<3 GB): capped at base."
fi

# ---------- write profile ----------
mkdir -p "$(dirname "$PROFILE")"
cat > "$PROFILE" <<JSON
{
  "schema": 1,
  "generated": "$(date -Iseconds)",
  "hardware": {
    "os": "$os",
    "distro": "$distro",
    "cpu": "$cpu",
    "cores_physical": $cores_phys,
    "threads_logical": $threads_log,
    "ram_gb": $ram_gb,
    "vram_mb": $vram_mb,
    "avx2": $has_avx2,
    "gpu": "$gpu_desc",
    "accel": "$accel"
  },
  "defaults": {
    "transcription_model": "$transcription_model",
    "diarization_model": "$diarization_model",
    "decision_source": "built-in default table",
    "threads_batch": $threads_batch,
    "format": "wav",
    "backend": "local",
    "diarize": false,
    "word_timestamps": false,
    "lang": "es"
  }
}
JSON

echo "=== Hardware profile written to $PROFILE ==="
echo "  CPU         : ${cpu:-unknown} (${cores_phys}c / ${threads_log}t, AVX2=$has_avx2)"
echo "  RAM / VRAM  : ${ram_gb} GB / ${vram_mb} MB"
echo "  GPU / accel : ${gpu_desc:-none} -> $accel"
echo "  OS          : $os / $distro"
echo "--- chosen defaults ---"
echo "  transcription : model=$transcription_model threads=$threads_batch"
echo "  diarization   : model=$diarization_model"
echo "  lang=es  backend=local"
echo "  reason: $note"
echo ""
echo "Users can now run the CLI with no flags; any flag overrides this profile."
