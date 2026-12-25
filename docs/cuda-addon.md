# Optional CUDA for Whisper

The stable tinto package runs on CPU. In a terminal, run `tinto init` to see whether an NVIDIA
driver and GPU are compatible with the CUDA 13.1 add-on. If a matching download is available,
the menu shows its download size and offers to install it. Use `tinto init --cuda` to install only the add-on
without opening a menu or changing your profile, jobs, or models. Interrupted transfers can be
retried with the same command. `tinto init -n` keeps its existing installer behavior.

The add-on is available for supported 64-bit Linux and Windows builds. It requires a driver
compatible with CUDA 13 and a GPU compatible with a native target in the add-on
(`sm_75`, `sm_80`, `sm_86`, `sm_89`, `sm_90`, `sm_100`, or `sm_120`). tinto checks that the
driver recognizes the default NVIDIA device before offering the download. The CUDA backend
must also initialize for activation. If the backend cannot initialize later, Whisper uses CPU.
Diarization runs on CPU.

The add-on goes in `$TINTO_HOME/cuda/<id>/<platform>/active`. The default data directory
is `~/.tinto`, and `<id>` identifies the pinned files, not the tinto version: it is `0.3.3` while
tinto uses the files published for that version, so an add-on installed by tinto 0.3.3 keeps
working without another download. To remove the add-on, close tinto and its workers, then delete
the corresponding `active` directory.

## Where the files come from

`core/src/cuda_pin.cpp` pins every file by URL, size and SHA-256:

- The `ggml-cuda` module, built by the tinto project, from a tinto GitHub release.
- `cudart`, `cublas`, `cublasLt` and their license notices, from NVIDIA's redistributable
  archives at `developer.download.nvidia.com/compute/cuda/redist`. tinto downloads each archive
  whole (the cuBLAS one is several hundred MiB) and extracts the pinned files with the system
  `tar`: `tar.exe` on Windows, GNU `tar` with `xz` on Linux.

Downloads are verified before extraction and the extracted files again before activation. A
failed or corrupt download activates nothing; partial and verified downloads stay in
`<platform>/download` for the next attempt and are removed after a successful installation.

## Update the pinned add-on

A new tinto version needs no CUDA build or release. CI does not build CUDA. The `cuda-pin` test
fails when the whisper.cpp commit, `cmake/whisper-cancel.patch` or the CUDA version in the source
differs from what the pinned `ggml-cuda` was built from. Only then, do this once on a local machine:

1. Fetch the pinned CUDA toolkit with `TINTO_CUDA_BUILD_TOOLKIT=1` and the platform's
   `install/fetch-cuda-runtime` script. Configure a Release build with `BUILD_SHARED_LIBS=ON`,
   `GGML_NATIVE=OFF`, `GGML_BACKEND_DL=ON`, `GGML_CUDA=ON`, `CUDAToolkit_ROOT` and
   `CMAKE_CUDA_COMPILER` pointing to that toolkit, and `CMAKE_CUDA_ARCHITECTURES` set to
   `75;80;86;89;90;100;120`. On Windows, use the supported VS 2022 build tools.
2. Install the `TintoRuntime` component into a staging directory and name the asset:

   ```sh
   cmake -DSTAGE=stage -DOUTPUT=addon -DPLATFORM=linux-x86_64 -P install/prepare-cuda-addon.cmake
   ```

   Repeat with `windows-x86_64` for the Windows stage. The script prints the size and SHA-256.
3. Verify both modules with the pinned NVIDIA libraries against the CPU packages, using a
   supported GPU and a real transcription. `install/package-cuda.sh` and `package-cuda.ps1` add
   the libraries to a local stage. Verify CPU operation with the add-on disabled.
4. Upload the two `ggml-cuda` assets to the normal `v<version>` release
   (`gh release upload v<version> addon/*`).
5. In `core/src/cuda_pin.cpp`, update the URLs, sizes, hashes, `kWhisperCommit`, `kWhisperPatch`
   (`sha256sum cmake/whisper-cancel.patch`), `kCudaVersion`,
   any NVIDIA archive that changed, and set `kPinId` to `<version>`. Never replace an uploaded
   asset: released versions pin its hash. The release that carries the assets must stay published.

The files uploaded for 0.3.3 are in the `cuda-v0.3.3` prerelease. Keep it published.
