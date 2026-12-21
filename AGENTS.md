# AGENTS.md

Conventions for AI coding agents (and humans) working in this repository.

## Rule 1 — Language: write in English, talk in Spanish

This is the top rule, and it is not optional.

- **All artifacts are in English.** Code, identifiers, comments, docstrings,
  commit messages, PR descriptions, documentation, UI copy, logs, and tests are
  written in English, using neutral/professional wording.
- **Conversation happens in Spanish.** Chat, explanations, questions, and
  discussion with the maintainer are in Spanish (neutral, professional — no
  regional slang).

In short: **everything we build is English; the way we talk about it is
Spanish.**

## What tinto is

`tinto` is a passive, local meeting recorder & transcriber. Quality comes before
speed: nothing is transcribed or labelled in real time. Every recording is a
**job** (`~/.tinto/jobs/<id>/`) with three independent stages:

1. **record** — capture → VAD gate → speech-only `audio.wav` plus a time map.
2. **transcribe** — a model reads `audio.wav` at its own pace, even while
   recording continues, and writes Markdown.
3. **diarize** — speaker labels from `audio.wav` alone; `tinto align` merges
   them into the transcript.

Each stage is its own process with its own state, percent and checkpoint, and
can be stopped and resumed on its own. Each machine gets one transcription pick
and one diarization pick, chosen by measured benchmark results and calibrated
on the PC. CLI first; UI later.

**The full design and all decisions live in [`plans/`](plans/)** — read the
latest implementation plan and its revisions there before changing architecture,
and update them when a decision changes. The staged-jobs redesign is recorded in
[`plans/2026-12-19_staged-jobs-plan-revision.md`](plans/2026-12-19_staged-jobs-plan-revision.md).

## Resume 0.3.1 publication

Checkpoint on 2026-12-21. The maintainer paused after local verification and before publication.
The [release PR](https://github.com/mochapulse/tinto-transcribe-tool/pull/4) targets `main` from
`feat/cuda-autodetect-v031` at `145a86cf644650dbaf77a1a1e63310a414ea9351`. The candidate's
`VERSION` is `0.3.1`. At the checkpoint `main` and the latest stable release were still `0.3.0`.
Keep the candidate ref available until the current workflow runs finish.

- **Backups.** Check out `origin/docs/v031-resume-2026-12-21` for this handoff and the local
  verification notes. The Git bundle and selected CTest logs are in `~/tinto-v031-backup-2026-12-21/`.
  The live validation workspace is `~/.cache/drbe-agents/tinto-v031-validation/`. Native Windows
  scratch artifacts are in `%TEMP%\tinto-v031-native-prep`. The side-by-side Visual Studio 2022
  Build Tools for CUDA 13.1 are at `C:\tinto-vs22`.
- **Verified.** The [timestamp plan](plans/2026-12-21_031_human-timestamps-plan.md) and the
  [CUDA plan](odd/inference/cuda/2026-12-20_11-28_cuda-autodetect-v031.md) carry the task evidence.
  CTest passed 49/49 on Linux, 35/35 in the clean Ubuntu CUDA build, 45/45 on native Windows CPU,
  and 34/34 on native Windows CUDA. The RTX 3050 and CPU fallback transcribed public audio on
  both systems. Installer checks covered active workers, junctions, paths with spaces, and
  data preservation. The Arch Linux check used a container. An Omarchy host was unavailable.
- **Pending.** Check the [branch CI run](https://github.com/mochapulse/tinto-transcribe-tool/actions/runs/50884600661)
  and the [PR CI run](https://github.com/mochapulse/tinto-transcribe-tool/actions/runs/50884615191).
  The full Linux suite passed in both. Both CUDA package builds were still running. Verify that
  `branch-feat-cuda-autodetect-v031` contains the current 0.3.1 assets for the exact candidate.
  Check their SHA-256 values and CUDA archive contents. Verify the CI-built Windows package with
  Defender enabled before merging or tagging. Defender quarantined the executable from the
  official 0.3.0 Windows ZIP as `Trojan:Win32/Bearfoos.A!ml`. The 0.3.0 ZIP matched its published
  checksum and the detection classification is unconfirmed. The local 0.3.1 Windows package
  completed a custom scan with Defender active and no detection recorded.
- **Finish T4.** After the candidate gates pass, merge PR #4 into `main`, tag the merged commit
  `v0.3.1`, and wait for the release CI. Verify the published packages, the Linux upgrade from
  the official 0.3.0 package, and the native Windows installation or recovery while preserving
  jobs. Record the release and evidence in the CUDA checklist and stop before UI work.

For the recorded Windows state, CPU-only Arch setup, and experiment results,
start with the [platform handoff](docs/platform-handoff.md) (a historic v0.1.x and v0.2.0 page; its
live-transcription commands no longer exist). Model selection data and tooling:
[`docs/bench-table.md`](docs/bench-table.md) (shipped quality table and
calibration), [`tools/bench/README.md`](tools/bench/README.md) (benchmark
harness) and [`tools/data/README.md`](tools/data/README.md) (benchmark corpora).

## Key invariants (do not break; see the plan for rationale)

- **Capture is a passive sniffer, never an owner.** Shared-mode inputs (never
  WASAPI exclusive); outputs as a read-only copy (WASAPI loopback / sink
  monitor). No virtual cables, re-routing, or new default sinks.
- **One shared core.** CLI and the future UI reuse the same core; the CLI is the
  full feature set, not a subset. No per-interface forks.
- **Platform-agnostic.** Targets Windows 11, Debian-based, Arch-based Linux.
  OS-specific audio behind a clear boundary.
- **All runtime data under `~/.tinto/`** (override `$TINTO_HOME`). No audio in a
  database; audio is files.
- **Config precedence: CLI flag > machine profile (`~/.tinto/profile.json`) >
  built-in default.**
- **Stages are isolated.** Each stage runs in its own process; a crash or stop in
  one never touches another. Model stages depend only on `audio.wav`; runs of
  transcribe and diarize are versioned and immutable.
- **No Python, no performance modes.** Models run through whisper.cpp (ggml) or
  sherpa-onnx / ONNX Runtime only. There are no live/batch modes and no legacy
  live CLI.
- **Local by default.** The Groq API backend sends audio off-machine — opt-in
  only, with a warning, never default.

## Architecture: dependency rule

`core <- app <- cli, ui, sandbox`. `core/` holds the domain logic; `app/` (`tinto_app`) is the
single API over it, with one use case per command, typed request/result structs and their JSON
form. The entrypoints (`cli/`, the future `ui/` and `tools/sandbox/`) include `tinto/app/`
headers only, never a `core/` header, and only `cli/` formats text. Models and the audio source
are injected through `app/` services; the fake backends live in `tests/support` and are never
linked into the product `tinto`. `tests/check-layering.cmake` and `tests/check-no-fakes.cmake`
enforce both rules in ctest. The sandbox (`tools/sandbox/`, `-DTINTO_BUILD_SANDBOX=ON`, never
installed or shipped) runs the same use cases on audio files with no device; see
[`tools/sandbox/README.md`](tools/sandbox/README.md). The UI reaches the logic only through
`tinto serve` (JSON-RPC 2.0 over stdin/stdout, no network port, no daemon;
[`docs/serve-protocol.md`](docs/serve-protocol.md)), implemented in `app/` (`serve.cpp`) over the
same use cases; every command's `--json` prints the same result struct that serve returns.

## Working conventions

- **Language/runtime:** C/C++ core (no Python in the product or the benchmark),
  built with CMake. Match the file's existing style.
- **Scope discipline:** make the change asked for. No speculative features,
  dependencies, or abstractions "for later."
- **Dependencies:** add one only when it earns its place; call it out, and mind
  that it must build on all three target platforms.
- **Tests before shortcuts:** favor correctness and maintainability over speed;
  add/update tests for behavior you change.
- **Secrets & data:** never commit audio, transcripts, API keys, or any captured
  content. Treat all captured audio as private.
- **Commits:** small, focused, imperative mood, English (e.g. `Add loopback
  capture for Windows 11`). Follow the repo's trailer convention (no AI
  attribution lines).
- **Versioning:** the repo-root `VERSION` file is the single source of truth.
  CMake reads it and generates `tinto/version.hpp` (do not edit a committed
  version header — there isn't one). Bump `VERSION` only, then tag the release
  to match (`vX.Y.Z`).

## Model weights (local, not in the repo)

Candidate model weights for the model benchmark live **outside the repository**, in
`~/tinto-weights/` (28 GB). Never commit them. `~/tinto-weights/MANIFEST.json` records each
repository, its pinned revision, its license, and the sha256 verification of every file.

- `whisper.cpp/` — GGML Whisper (large-v3, large-v3-turbo in several quantizations, medium, small, base) and the Silero VAD.
- `parakeet-tdt-0.6b-v3/`, `canary-1b-v2/` — NVIDIA `.nemo` checkpoints.
- `Qwen3-ASR-1.7B/`, `Qwen3-ASR-0.6B/`, `granite-speech-4.1-2b/` — Hugging Face checkpoints.
- Diarization: `speaker-diarization-community-1/` (pyannote), `diarizen-wavlm-large-s80-md*/`,
  `diar_streaming_sortformer_4spk-v2.1/`, `diar_sortformer_4spk-v1/`, and the current sherpa-onnx
  baseline in `sherpa-onnx-pyannote-segmentation-3-0/` and `sherpa-onnx-baseline/`.
- Not downloaded: Cohere Transcribe (gated; needs a Hugging Face login and accepted terms).
- License caution: DiariZen and Sortformer v1 are non-commercial (CC-BY-NC-4.0); Sortformer v2.1 is
  `other`. Check before relying on them.

Local test audio goes in `real-audio-test_eraseaftertests/` (git-ignored, private; delete after use).
The plan for the benchmark is in `odd/pipeline/staged-jobs/`.

## Before you finish

- Re-read Rule 1 and confirm every file you wrote is in English.
- Verify the change runs / tests pass where applicable, and report honestly if
  something is skipped or failing.
- If a decision changed, update the plan in `plans/`.

<!-- BEGIN drbe-template -->
## Optional skills

You may use these skills when relevant. Existing repository instructions still apply.

- **[drbe-ODD-methodology](.agents/skills/drbe-ODD-methodology/SKILL.md)** — plan,
  implement, and verify a change, or resume an existing ODD plan.
- **[drbe-git-flow](.agents/skills/drbe-git-flow/SKILL.md)** — prepare branches,
  commits, pushes, and pull requests against `main`, and manage `VERSION`, tags, and releases.
- **[drbe-stack](.agents/skills/drbe-stack/SKILL.md)** — preferred layout, entry points,
  tools, stack, logger, and deployment for new projects.
- **[drbe-agents-orchestrator](.agents/skills/drbe-agents-orchestrator/SKILL.md)** — turn
  an idea into an implemented change with subagents: parallel exploration, ODD plan, one
  workstation per branch in `/tmp`, implementers and independent reviewers. The subagent roles are
  defined once in `.agents/roles/drbe-agents-*.md`.

## Language

Code and code comments are always English. Documentation is English unless the user explicitly asks
for Spanish. A user interface in Spanish is exempt; its code and comments stay English.
<!-- END drbe-template -->
