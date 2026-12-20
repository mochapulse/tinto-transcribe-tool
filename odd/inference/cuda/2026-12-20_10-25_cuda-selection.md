# CUDA inference and model selection

## Module architecture

`core/` owns hardware capability detection, model selection, inference and stage recovery; `app/`
exposes the same behavior to the CLI and `serve`. `tools/bench/` measures the product backend and
produces the distributable table. CMake, CI and installers deliver the runtime on Windows and
Linux. The CPU path remains usable on machines without NVIDIA hardware or a compatible driver.

## 2026-12-20_10:25 — CUDA inference and selection

Plan revision: 4  
Implementation authorization: approved for revision 4 (2026-12-20)

### Goal and scope

Measure CUDA on this PC and make CUDA the automatic preferred transcription backend when the
installed product, NVIDIA driver, GPU and available memory can actually support the selected
model. Otherwise use CPU and explain the reason. Preserve quality-first model selection, local
processing, independent stages and existing CLI/app layering. The selected model and the actual
backend used must be observable; a detected GPU is not evidence of GPU inference.

This plan covers whisper.cpp transcription, model selection, packaging and validation on Windows
11, Debian-based Linux and Arch-based Linux including Omarchy. VAD and sherpa-onnx diarization
remain CPU unless a separate decision covers them. No new UI, API service, other GPU backend,
model training, new language runtime, release or deletion of user data is included.

### Current evidence

- The shipped `data/bench-table.json` contains CPU measurements only; B+C quality results have
  the limits in `docs/benchmarks/2026-12-20-staged-jobs-model-benchmark.md`. The B tier has six
  excerpts with one run per model; there is no CUDA measurement.
- The current benchmark records the actual whisper backend, but its GPU build has no automatic CPU
  fallback (`tools/bench/README.md`). Product context creation currently uses whisper.cpp defaults.
- The table parser requires unique candidate IDs (`core/src/bench_table.cpp`); the same model's
  CPU and CUDA measurements therefore cannot currently coexist as two records with the same ID.
- Linux detects `nvidia-smi`, while the Windows hardware profile reports CPU for the current build.
  Detection and actual backend capability must be distinguished on both platforms.
- This WSL machine detects an RTX 3050 Laptop with 4 GiB VRAM. `nvcc` was not found in WSL or
  Windows during planning; a working driver alone does not supply a build toolkit. mTEDx inputs and
  local model weights are present outside the repository. Actual Omarchy hardware and environment
  have not been inspected.

### Proposed decisions for iteration

1. Keep one logical transcription model; represent CPU and CUDA measurements separately under
   that model, without inventing model IDs. Specify and test compatibility with the current table
   and existing profiles before changing the schema. An unavailable or old table must not prevent
   CPU operation.
2. Prefer CUDA for the quality-selected model only after checking that the compiled backend,
   driver, device and memory are usable. If CUDA cannot be initialized or runs out of memory,
   retry on CPU with an explicit diagnostic; preserve stage isolation and checkpoint correctness.
   Do not silently fall back on corrupted input, invalid model files, cancellation or unrelated
   inference errors. Do not claim a GPU run based only on detection or on a mock.
3. Measure quality on CPU and CUDA using the same decoding protocol and public B+C inputs; record
   WER, elapsed inference time, peak RAM and peak VRAM per run, model and engine revision, actual
   device and measurement conditions. Compare quality and report deviations rather than assuming
   identical numerical output. Preserve the existing exclusion rationale; a separate decision is
   needed before readmitting excluded models.
4. Prefer a CPU-safe distribution with optional CUDA runtime/backend, but choose the concrete
   packaging only after checking whisper.cpp support, runtime redistribution licences, driver and
   toolkit compatibility, download size and Linux/Windows dependencies. A clean CPU-only machine
   must start even if no CUDA runtime or driver is installed.
5. Aim to leave 20% of CPU and GPU processing capacity for other work. Limit CPU threads and
   measure GPU utilization under a documented inference workload; exclude GPU model/device
   combinations that continuously saturate the GPU. Utilization depends on hardware, workload and
   sampling. Reject a model/device combination when GPU utilization remains at 98–100% for
   10 consecutive seconds; a sample below 98% resets the timer. Brief peaks do not trigger this
   gate. A measurement cannot guarantee a 20% GPU reserve on every workload. Memory is a
   separate constraint: retain the existing 80% RAM/VRAM fit ceiling and validate available memory.
6. Keep the previous CPU decision table and release assets intact until measured CUDA evidence,
   compatibility and both runtime paths pass. Do not claim universal GPU performance from one
   RTX 3050 or from WSL. An Omarchy machine needs its own acceptance run.

### Architectural impact

- Backend capability, selection and fallback belong in the shared core, not in the CLI; return
  structured requested/actual backend and fallback reason through app result structs, JSON and
  `serve` where relevant. Version any changed stored or public formats deliberately.
- The model remains identified independently of its execution device; calibration must be able
  to probe CPU and GPU separately and compare only compatible measurements. Account for the
  existing missing hosted calibration clip without requiring a network download to fall back.
- Record the actual backend for each immutable transcription run, including retries, while keeping
  job state and checkpoint behavior safe across failure, stop and resume.
- Revise `plans/2026-12-19_staged-jobs-plan-revision.md` and relevant docs when decisions are
  accepted and implementation establishes the resulting behavior.

### Execution

Plan branch: `feat/cuda-selection`, based on `main` at `b184c5468afe2754146de160f6dba7654cc20a37`.
Workstations: `/tmp/drbe-agents/tinto-cuda/`; builds and large caches may use a disk-backed directory.

- Wave 1: T1 (environment investigation), T2 (table representation) and T4a (utilization
  sampling) are independent. T1 touches isolated tooling and hardware only. T2 touches table
  parser/generator, calibration consumers, their headers and tests, and the existing no-engine
  `cli-json` fixture needed for its full-suite verification. T4a is delivered in two
  independently verifiable slices: benchmark utilization sampler and persisted evidence first;
  CPU limits and model-selection enforcement after those interfaces integrate. GPU execution is
  serialized under T1.
- Wave 2: T3 and T5 (backend and safe fallback), after T1; T4 (selection) after T2 and T3.
- Wave 3: T6 and T7 after T2–T5; GPU runs are serialized. T8 and T9 follow implementation and
  measurements; T10 closes documentation and evidence.
- T1/T3/T6/T9 share the actual GPU and must not run concurrently. Table-generated data is owned
  by T7. Each task is reviewed independently before local integration.

### Task checklist

- [ ] T1 — Confirm GPU/toolkit and benchmark prerequisites without changing the system globally;
  inventory WSL, native Windows and Omarchy separately. Identify pinned CUDA/driver versions,
  package and licence constraints, free VRAM, existing public corpus and reproducible inputs.
  Record missing environments and a bounded setup procedure. Verify `nvidia-smi`, compiler and a
  minimal CUDA test in each environment actually used. Do not claim Omarchy or native Windows is
  tested from WSL.
- [x] T2 — (PASS R10; merged locally, 39/39 CPU-only tests; Whisper build pending integration) Design and test a compatible representation of per-model CPU/CUDA measurements and
  actual backend capability. Existing v0.3.0 tables and profiles must still load; invalid,
  duplicate or unsupported device records must be rejected or handled deterministically. Verify
  parser, generator, lookup, serializer and compatibility fixtures.
- [ ] T3 — Build the pinned whisper.cpp engine with CPU and CUDA capability in an isolated build;
  run a real CUDA transcription on the RTX 3050 and prove the inference backend and GPU activity,
  not merely hardware detection. Test a CPU-only build and a GPU-enabled build without a usable
  GPU. Record toolkit, engine and driver versions and exact commands.
- [ ] T4 — Implement quality-first model selection and automatic CUDA preference, with explicit
  actual-capability and memory checks. Verify CPU-only, supported CUDA, unavailable driver, low
  VRAM and missing/old table cases with deterministic tests. Show actual device and fallback
  reason through core/app, CLI and JSON-RPC without breaking existing consumers.
- [x] T4a.1 — (PASS R11; merged locally; real GPU measurement pending) Implement GPU utilization sampling and persist enough timestamped evidence to
  evaluate the saturation rule. Test 98% boundaries, ten-second duration, reset and missing
  samples. Touches: benchmark sampler, its records and focused tests; no table generator.
- [x] T4a.2a — (PASS R14; merged locally) Apply the CPU thread reserve in the default profile; document rounding and test
  one-core and multicore limits without overriding an explicit user setting.
- [x] T4a.2b — (PASS R16; merged locally; real GPU samples pending) Apply the GPU saturation rule to candidate eligibility using recorded samples;
  test saturation, reset, missing data and CPU fallback with reproducible fixtures.
- [ ] T4a.2 — Apply the processing headroom policy independently of the RAM/VRAM fit gate. Specify
  CPU thread rounding and behavior on small CPUs; measure GPU utilization under representative
  sustained inference, recording sampling, workload and duration. Define a reproducible saturation
  threshold: reject the model/device combination after 10 consecutive seconds at 98% or above;
  reset the timer on a sample below 98%. Define and document sampling frequency, missing samples
  and timing precision before measurement; do not exclude on shorter peaks. Report measured
  utilization and its limits, and use CPU when no GPU candidate qualifies. Test the boundary,
  reset, missing samples, selection and reporting with fixtures and verify on actual hardware. Do not represent the 80% memory fit gate as a compute limit.
- [x] T5a — (PASS R13; merged locally) Propagate inference backend errors and fail the stage without writing or checkpointing
  a failed window. Verify a backend failure and resume retries exactly that window.
- [ ] T5 — Implement safe CPU retry for CUDA initialization failure and out-of-memory; classify
  failures so unrelated errors and cancellation are not retried. Verify retries, checkpoint and
  immutable run metadata with injected failures, stop/resume and concurrent stage tests; run a
  real GPU-to-CPU fallback scenario when the environment supports it.
- [ ] T6 — Benchmark all eligible models that fit on CPU and CUDA against the same public tier B+C
  protocol and pinned model hashes. Record per-run actual backend, WER, RTF excluding load,
  load time, peak RAM/VRAM, failures and resource contention. Measure the calibration probe on
  both devices. Report variance and the existing six-excerpt limitation; never relabel a CPU run
  as CUDA. If a model does not fit, record the failure instead of forcing it.
- [ ] T7 — Generate a reproducible CPU+CUDA table and report from immutable records, with the
  existing model-quality selection policy and transparent exclusions. Regenerate twice byte-for-byte;
  validate the table; show the decision and actual device for a CPU-only host, this 4 GiB GPU and
  the Omarchy host when available. Do not extrapolate a 4 GiB result as a measured larger-GPU run.
- [ ] T8 — Integrate the agreed packaging into CMake, CI and installers for Windows and Linux.
  Verify clean installs, updates and uninstalls preserve `~/.tinto`; run a packaged build on a
  machine without CUDA and verify it starts and transcribes on CPU. Check driver/runtime
  dependencies, supported GPU architectures, package size, licences and checksums.
- [ ] T9 — Run tests and staged transcription on native Windows 11, Omarchy and a Debian-based
  Linux environment, including GPU use and CPU fallback where hardware allows. CI must cover
  deterministic failure paths without requiring GPU hardware; document real-device checks and
  any unavailable platform. Verify `health`, `init`, `serve`, CLI JSON, stage resume, CPU-only
  operation and correct actual-device reporting.
- [ ] T10 — Update the design revision, table documentation, installation guide and benchmark
  limitations in English. Review the full diff and test evidence; identify unverified hardware,
  then prepare release work only if separately requested.

### Verification and outstanding questions

Acceptance requires real CUDA inference and measured table evidence on this PC, a working CPU
fallback, reproducible table generation, packaged CPU-only operation and honest platform-specific
results. A mock, `nvidia-smi`, successful CUDA compilation or a green CPU CI job alone does not
prove GPU inference. Native Windows and Omarchy runs depend on access to those environments.

Questions for the maintainer before implementation:

1. Should automatic CUDA be the default on both Windows and Linux, with automatic CPU fallback?
2. Is Omarchy this RTX 3050 machine or another PC? What NVIDIA GPU and driver does it have?
3. For distribution, prefer a single installation with an optional CUDA component, or separate
   CPU and CUDA packages? Final feasibility depends on toolkit and redistribution constraints.
4. Is the six-excerpt mTEDx corpus enough for the first CUDA table, or should the benchmark be
   expanded before deciding model quality?

### Evidence and outstanding work

Execution authorized for revision 4 on 2026-12-20. Prerequisite investigation is in progress; no CUDA
benchmark or release has yet been completed.

#### Review log

| ID | Task | Round | Commit range | Verdict | Severity | Finding | Resolution |
|---|---|---|---|---|---|---|---|
| R1 | T4a.1 | 1 | `6f56b0d..559d7c9` | FAIL | blocker | Persistence of timestamped GPU samples in generated records was not verified by an executed check; reviewer build did not finish. | repeated in round 2; build configuration did not finish |
| R2 | T4a.1 | 2 | `6f56b0d..4992e85` | FAIL | blocker | Persistence test remained unverified because reviewer build configuration did not finish. | open; investigate build prerequisites |
| R3 | T2 | 1 | `6f56b0d..73f581d` | FAIL | blocker | GPU fit trusts detected profile without verified backend capability; `cli-json` fails in no-whisper build; historical profile and v2 serialization not verified. | fixed in `35d2c9d` and `c223f1c`, awaiting round 2 |
| R4 | T5a | 1 | `329f708..4b37346` | FAIL | blocker | Real Whisper error propagation not executed; no-whisper `cli-json` fails. | open; `cli-json` fix in T2 branch |
| R5 | T2 | 2 | `6f56b0d..c223f1c` | FAIL | blocker | Review CMake configuration did not complete; functional criteria unverified. | open; prepare reproducible offline build |
| R6 | T2 | 3 | `6f56b0d..c223f1c` | FAIL | blocker | Generator conflates Metal, Vulkan and ROCm records with CUDA as generic GPU. | fixed in `7ef47c2`, awaiting independent review |
| R7 | T2 | 4 | `6f56b0d..7ef47c2` | FAIL | major | No-engine `cli-json` fixture was outside listed T2 boundary; test configuration did not finish. | boundary clarified; offline build prepared |
| R8 | T4a.1 | 3 | `6f56b0d..4992e85` | FAIL | blocker | Sampling tests passed but pre-existing no-whisper `cli-json` test failed. | pending T2 fix integration |
| R9 | T2 | 5 | `6f56b0d..1baa6bf` | FAIL | blocker | 39/39 tests passed, but changed tests were not checked against base. | open |
| R10 | T2 | 6 | `6f56b0d..1baa6bf` | PASS | - | 39/39 tests passed in no-whisper build; changed test fails to compile against base. | verified; Whisper build pending integration |
| R11 | T4a.1 | 4 | `ee93c6d..81e8fd6` | PASS | - | GPU sampler and persistence verified; 39/39 no-engine tests passed. | verified; real GPU measurement pending |
| R12 | T5a | 2 | `ee93c6d..f832539` | FAIL | blocker | Real Whisper test not run because dependency configuration did not finish; CPU-only suite passed 27/27. | open; configure using local pinned Whisper cache |
| R13 | T5a | 3 | `ee93c6d..f832539` | PASS | - | Real Whisper failure and checkpoint verified; suites 29/29 with Whisper and 27/27 without. | verified |
| R14 | T4a.2a | 1 | `740022f..20c5e1d` | PASS | - | CPU thread reserve, rounding and precedence verified; 27/27 no-whisper tests passed. | verified |
| R15 | T4a.2b | 1 | `9563460..ebf17e4` | FAIL | blocker | CPU fallback fixture generates CPU table but does not execute selection. | fixed in `b16d375`, awaiting round 2 |

### Environment evidence (T1, partial)

- On 2026-12-20 the WSL host exposed an NVIDIA RTX 3050 Laptop GPU with 4096 MiB, driver
  621.47, and a working CUDA driver API. Host Ubuntu 26.04.1 lacks a compatible preinstalled
  toolkit; isolated NVIDIA CUDA 13.1.115 and verified cuBLAS were prepared outside the repository.
- Unmodified CUDA toolkit compiled and ran a CUDA kernel in the `tinto-cuda-build-env` Ubuntu
  24.04 container with GPU access. Pinned whisper.cpp `c1a24047` then transcribed public tier C
  audio (302.1 s) with `ggml-base-q5_1`; its log reported `using CUDA0 backend` and exit status 0.
  This is engine evidence, not a tinto benchmark or release validation.
- Native Windows toolkit/build and the separate Omarchy environment are unverified. No private
  recordings were used for this test.
| R16 | T4a.2b | 2 | `9563460..b16d375` | PASS | - | Saturation gate and CPU selection verified; 39/39 no-whisper tests passed. | verified; real GPU samples pending |
