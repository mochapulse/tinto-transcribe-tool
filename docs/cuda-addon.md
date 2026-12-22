# Optional CUDA for Whisper

The stable tinto package runs on CPU. In a terminal, run `tinto init` to see whether an NVIDIA
driver and GPU are compatible with the CUDA 13.1 add-on. If a matching download is available,
the menu shows its size and offers to install it. Use `tinto init --cuda` to install only the add-on
without opening a menu or changing your profile, jobs, or models. Interrupted transfers can be
retried with the same command. `tinto init -n` keeps its existing installer behavior.

The add-on is available for supported 64-bit Linux and Windows builds. It requires a driver
compatible with CUDA 13 and a GPU compatible with a native target in the add-on
(`sm_75`, `sm_80`, `sm_86`, `sm_89`, `sm_90`, `sm_100`, or `sm_120`). tinto checks that the
driver recognizes the default NVIDIA device before offering the download. The CUDA backend
must also initialize for activation. If the backend cannot initialize later, Whisper uses CPU.
Diarization runs on CPU.

The add-on goes in `$TINTO_HOME/cuda/<version>/<platform>/active`. The default data directory
is `~/.tinto`. To remove the add-on, close tinto and its workers, then delete the corresponding
`active` directory. A new tinto version uses its own add-on directory.

## Prepare the separate add-on release

Use the exact source revision of the CPU release and build outside regular CI. Fetch the pinned
CUDA 13.1 toolkit with `TINTO_CUDA_BUILD_TOOLKIT=1` and the platform's existing
`install/fetch-cuda-runtime` script. Configure a Release build with `BUILD_SHARED_LIBS=ON`,
`GGML_NATIVE=OFF`, `GGML_BACKEND_DL=ON`, `GGML_CUDA=ON`, `CUDAToolkit_ROOT` and
`CMAKE_CUDA_COMPILER` pointing to that toolkit, and set `CMAKE_CUDA_ARCHITECTURES` to
`75;80;86;89;90;100;120`. On Windows, use the supported VS 2022 build tools.

Install the `TintoRuntime` component into a staging directory. Run
`install/package-cuda.sh <stage> <toolkit>` or `install/package-cuda.ps1 -Stage <stage> -Cuda <toolkit>`
to include the redistributable libraries and notices. Prepare the download assets from that
directory using the matching platform name for each build.

```sh
cmake -DSTAGE=stage -DOUTPUT=addon -DPLATFORM=linux-x86_64 -P install/prepare-cuda-addon.cmake
```

Repeat with `windows-x86_64` for the Windows stage. The generated manifests bind the payload to
the release version, CUDA toolkit and platform, and record the size and SHA-256 of every file.
Verify both add-ons against the CPU packages using a supported GPU and a real transcription.
Verify CPU operation with the add-on disabled. Publish the generated manifests and their files
in a separate prerelease named `cuda-v<version>` on the same commit as the stable CPU tag.
