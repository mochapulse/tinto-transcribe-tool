# 2026-12-24_18:00 — tinto 0.3.5: pinned CUDA add-on

Plan revision: 1
Implementation authorization: approved. The user on 2026-12-24: "Preparalo así y sube otra versión
a VERSION. Cuando todo esté listo probamos en el windows una transcripción CUDA". No tag or release
before that test.

## Specs

- S1. No `cuda-v<tinto version>` release is needed for a new tinto version. The `ggml-cuda` backend
  is pinned in the source (URL, size, SHA-256, and the whisper.cpp commit and CUDA version it was
  built from). Today it points at the already published `cuda-v0.3.3` files; nothing new is
  published.
- S2. The NVIDIA libraries (`cudart`, `cublas`, `cublasLt`) and their license notices are downloaded
  from `developer.download.nvidia.com/compute/cuda/redist`, with pinned hashes.
- S3. `tinto init` and `tinto init --cuda` keep offering the add-on with its real download size. An
  add-on already installed from 0.3.3 is used without downloading again. A failed or corrupt
  download changes nothing.
- S4. CI does not build CUDA and does not get slower. A fast test fails when the pinned whisper.cpp
  commit or CUDA version differs from the one recorded for the pinned `ggml-cuda`.
- S5. Docs describe the new procedure: when whisper.cpp changes, build `ggml-cuda` once on a local
  machine, upload it as an asset of the normal release and update the pin.
- S6. `VERSION` is 0.3.5.

## Tasks

- [ ] T1 — S1 to S6, on Linux and Windows.

## Log

- L1: "Preparalo así y sube otra versión a VERSION. Cuando todo esté listo probamos en el windows una
  transcripción CUDA". Earlier: "La idea es no publicar el complemento cuda, que el usuario tenga la
  opción al ejecutar tinto init"; "que no quiero un CI que se demore 40 minutos".

## Where we stopped — 2026-12-24 (read this first)

Branch `feat/cuda-pinned-addon` (local, not pushed): T1 implemented (3883592) and merged (8175c7a),
`VERSION` 0.3.5. v0.3.4 is the published release.

1. Independent review of `51a41ee..3883592`: stopped by the user (slow connection, large
   downloads), no verdict. Unconfirmed lead: the `alerts` test failed 2/2 at the head and passed 4/4
   at the base on the reviewer's machine; the change does not touch alerts code.
2. If it passes, push the branch; CI publishes the pre-release `branch-feat-cuda-pinned-addon`.
3. Windows test with the user: install that package and run a CUDA transcription. The add-on already
   in `~/.tinto/cuda/0.3.3` should be reused. A fresh add-on install was not tried on Windows.
4. Only after that test: PR into `main`, tag `v0.3.5`.

Follow-ups: the pin test does not watch `cmake/whisper-cancel.patch`; `cuda-v0.3.3` must stay
published; the `tinto-*` folders in the Windows `%TEMP%` were deleted; the user wants to compact the WSL disk (C: nearly full), which ends the session.
