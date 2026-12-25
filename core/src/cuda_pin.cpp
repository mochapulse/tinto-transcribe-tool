// The pinned CUDA add-on. ggml-cuda is built once from the recorded whisper.cpp commit and CUDA
// version, not for every tinto release; tests/check-cuda-pin.cmake fails when the source moves
// away from them. The NVIDIA libraries come from NVIDIA's redistributable archives.
// Update procedure: docs/cuda-addon.md.
#include "tinto/cuda_install.hpp"

namespace tinto {
namespace {

// What the pinned ggml-cuda was built from. Read by tests/check-cuda-pin.cmake.
[[maybe_unused]] constexpr const char* kWhisperCommit = "c1a24047871444999b79f5e8612828f45881ae12";
[[maybe_unused]] constexpr const char* kCudaVersion = "13.1";
// SHA-256 of cmake/whisper-cancel.patch with LF line endings.
[[maybe_unused]] constexpr const char* kWhisperPatch =
    "70cc9c46abaab95e8f8fb2c1eafeead97bf48bee71d939173d9f2f62d94616b4";

// The add-on directory name, $TINTO_HOME/cuda/<id>. "0.3.3" keeps the add-on installed by tinto
// 0.3.3 in use; change it whenever any file below changes.
constexpr const char* kPinId = "0.3.3";

constexpr const char* kNvidia = "https://developer.download.nvidia.com/compute/cuda/redist/";
constexpr const char* kLicenseSha256 =
    "72c22161fc1ebf242443d45158a7dd382d68597b00eeb7a7f539be5c6114be33";

CudaArchive Archive(const std::string& folder, const std::string& stem,
                    const std::string& extension, std::uint64_t bytes, const char* sha256,
                    const char* notice, std::vector<CudaArchiveMember> members) {
  CudaArchive archive;
  archive.download = {stem + extension, kNvidia + folder + stem + extension, bytes, sha256};
  archive.members = std::move(members);
  for (auto& member : archive.members) member.path = stem + "/" + member.path;
  archive.members.push_back({stem + "/LICENSE", {notice, 67876, kLicenseSha256}});
  return archive;
}

CudaPin Pin() {
  CudaPin pin;
  pin.id = kPinId;
#ifdef _WIN32
  pin.downloads = {
      {"ggml-cuda.dll",
       "https://github.com/mochapulse/tinto-transcribe-tool/releases/download/cuda-v0.3.3/"
       "tinto-cuda-windows-x86_64-ggml-cuda.dll",
       323374592, "24f5b7f214a1a8e81959417b42376c7c05d2ea080882a81aea3801584c0e318a"}};
  pin.archives = {
      Archive("cuda_cudart/windows-x86_64/", "cuda_cudart-windows-x86_64-13.1.80-archive", ".zip",
              3035009, "e6f76dba2be1850a08168e90d868b12368aacb6c7d71871efb019f2d9648e877",
              "NVIDIA-CUDA-RUNTIME-LICENSE.txt",
              {{"bin/x64/cudart64_13.dll",
                {"cudart64_13.dll", 540784,
                 "352ba4ebe61e9a3b171f357a3daf5dd15b6af4a9857673ff893bd6fd2964c075"}}}),
      Archive("libcublas/windows-x86_64/", "libcublas-windows-x86_64-13.2.1.1-archive", ".zip",
              384768814, "b00be5cda504da494a5f6b72a24f53254f97d4d47e8933ecc3993ad58b6b2ad2",
              "NVIDIA-CUBLAS-LICENSE.txt",
              {{"bin/x64/cublas64_13.dll",
                {"cublas64_13.dll", 51572336,
                 "3a9a8abd59316ef56bec6c01422639466a213443144fa25e1a9862c1b40a7584"}},
               {"bin/x64/cublasLt64_13.dll",
                {"cublasLt64_13.dll", 449244272,
                 "181e99b9c839cd665afdcc9181959957d68d559b34b89f05b385a2a613b80337"}}})};
#else
  pin.downloads = {
      {"libggml-cuda.so",
       "https://github.com/mochapulse/tinto-transcribe-tool/releases/download/cuda-v0.3.3/"
       "tinto-cuda-linux-x86_64-libggml-cuda.so",
       340628696, "f90afcb3ba1f3455d768cf06a7305095f051d1ad63b78efc3341f4a6a3c1aab9"}};
  pin.archives = {
      Archive("cuda_cudart/linux-x86_64/", "cuda_cudart-linux-x86_64-13.1.80-archive", ".tar.xz",
              1549648, "b626f4790f46bc9324a1047f2fbcc9a42bc4a722b053056e61cc00da54ad6f32",
              "NVIDIA-CUDA-RUNTIME-LICENSE.txt",
              {{"lib/libcudart.so.13.1.80",
                {"libcudart.so.13", 757536,
                 "9955aa41ec390676be408b6c615f3d94f067f64cb756ef3cdf2b656ac2a81900"}}}),
      Archive("libcublas/linux-x86_64/", "libcublas-linux-x86_64-13.2.1.1-archive", ".tar.xz",
              798288312, "b1cde2e14d1547f575f61f9b90dc91e9b80991d114971d50d535dd8bd72b5466",
              "NVIDIA-CUBLAS-LICENSE.txt",
              {{"lib/libcublas.so.13.2.1.1",
                {"libcublas.so.13", 54190264,
                 "f88d93a46abe3f03805c310b4d820d17398a90067080dd54acfd3a21d1415799"}},
               {"lib/libcublasLt.so.13.2.1.1",
                {"libcublasLt.so.13", 502605048,
                 "a171fffeac32be8ff86b2492ba89e0fb666ecb1b3f656596fcc969b8886274be"}}})};
#endif
  return pin;
}

}  // namespace

const CudaPin& PinnedCuda() {
  static const CudaPin pin = Pin();
  return pin;
}

}  // namespace tinto
