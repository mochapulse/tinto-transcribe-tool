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

- [x] T1 — S1 to S6, on Linux and Windows.

## Log

- L1: "Preparalo así y sube otra versión a VERSION. Cuando todo esté listo probamos en el windows una
  transcripción CUDA". Earlier: "La idea es no publicar el complemento cuda, que el usuario tenga la
  opción al ejecutar tinto init"; "que no quiero un CI que se demore 40 minutos".

## Review log

| Round | Range | Verdict | Finding | Resolution |
|---|---|---|---|---|
| 1 | 51a41ee..3883592 | PASS | minor: a missing `xz` was reported as missing `tar`; README still said CI builds CUDA | fixed in the follow-up commit |

Not verified: a full real add-on install on either platform, and a CUDA transcription on Windows.
(The Windows transcription was verified later, see below.)

## Where we stopped — 2026-12-24 (read this first)

v0.3.5 is published. Before tagging, the user installed the `main` package on Windows 11 and
transcribed job 2026-12-24_19-34-02.435 on the RTX 3050: CUDA backend loaded from
`cuda/0.3.3`, `backend=CUDA0`.

Follow-ups: the pin test does not watch `cmake/whisper-cancel.patch`; the `alerts` test has a race
(recording stopped before audio is captured) that can fail CI; the sherpa header download in
`cmake/SherpaOnnx.cmake` has no retry; `cuda-v0.3.3` must stay published.
