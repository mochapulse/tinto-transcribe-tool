#include "tinto/models.hpp"

#include <filesystem>
#include <string>
#include <vector>

#include "tinto/paths.hpp"

namespace tinto {
namespace {

namespace fs = std::filesystem;

std::string FindModel(const fs::path& dir,
                      const std::vector<std::string>& patterns) {
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) return {};

  for (const auto& pattern : patterns) {
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code entry_ec;
      if (!it->is_regular_file(entry_ec) && !it->is_symlink(entry_ec)) continue;
      const std::string name = it->path().filename().string();
      if (name.find(pattern) != std::string::npos &&
          name.find(".bin") != std::string::npos) {
        return it->path().string();
      }
    }
  }
  return {};
}

}  // namespace

std::string FindAsrModel(Quality quality) {
  const fs::path dir = paths::models_dir();

  switch (quality) {
    case Quality::kTurbo:
      return FindModel(dir, {"large-v3-turbo", "turbo"});
    case Quality::kMedium:
      return FindModel(dir, {"medium"});
    case Quality::kSmall:
      return FindModel(dir, {"small"});
    case Quality::kBase:
      return FindModel(dir, {"base"});
  }
  return {};
}

std::string FindAsrModelById(const std::string& id, bool& known) {
  known = true;
  const fs::path dir = paths::models_dir();
  std::error_code ec;
  if (!id.empty() && id.find_first_of("/\\") == std::string::npos) {
    for (const std::string& stem : std::vector<std::string>{"ggml-" + id, id}) {
      const fs::path file = dir / (stem + ".bin");
      if (fs::is_regular_file(file, ec)) return file.string();
    }
  }
  if (id.find("-q") != std::string::npos) {
    // A pinned quantization that is not on disk is "missing", not "another model".
    known = id.rfind("base", 0) == 0 || id.rfind("small", 0) == 0 ||
            id.rfind("medium", 0) == 0 || id.rfind("large-v3", 0) == 0;
    return {};
  }
  if (id.find("turbo") != std::string::npos) return FindAsrModel(Quality::kTurbo);
  if (id == "base") return FindAsrModel(Quality::kBase);
  if (id == "small") return FindAsrModel(Quality::kSmall);
  if (id == "medium") return FindAsrModel(Quality::kMedium);
  known = false;
  return {};
}

std::string FindVadModel() {
  return FindModel(paths::models_dir(), {"silero"});
}

}  // namespace tinto
