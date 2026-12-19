#include <string>
#include <vector>

#include "bench/catalog.hpp"
#include "bench/metrics.hpp"
#include "check.hpp"

using namespace tinto::bench;

namespace {

void TestParse() {
  std::vector<CatalogEntry> entries;
  std::string error;
  const std::string text =
      "# comment\n"
      "id\ttask\truntime\tweights\teligibility\treason\n"
      "whisper.cpp/ggml-small-q5_1\ttranscribe\twhisper.cpp\twhisper.cpp/ggml-small-q5_1.bin\teligible\t\n"
      "\n"
      "nemo/parakeet\ttranscribe\tnemo\tparakeet/p.nemo\tnot-eligible\tno ONNX or ggml version\n";
  CHECK(ParseCatalog(text, &entries, &error));
  CHECK_EQ(entries.size(), static_cast<size_t>(2));
  CHECK(entries[0].eligible);
  CHECK_EQ(entries[0].weights, std::string("whisper.cpp/ggml-small-q5_1.bin"));
  CHECK(!entries[1].eligible);
  CHECK_EQ(entries[1].reason, std::string("no ONNX or ggml version"));

  // Malformed lines are rejected with the line number.
  const char* bad[] = {
      "a\ttranscribe\tr\tw\teligible\n",                   // 5 fields
      "a\ttranscribe\tr\tw\tmaybe\t\n",                    // unknown eligibility
      "a\ttranscribe\tr\tw\tnot-eligible\t\n",             // no reason
      "a\tlisten\tr\tw\teligible\t\n",                     // unknown task
      "a\ttranscribe\tr\tw\teligible\t\na\ttranscribe\tr\tw\teligible\t\n",  // duplicate id
  };
  for (const char* b : bad) {
    CHECK(!ParseCatalog(b, &entries, &error));
    CHECK(error.find("catalog line") != std::string::npos);
  }
  CHECK(!ParseCatalog("ok\ttranscribe\tr\tw\teligible\t\nbad\n", &entries, &error));
  CHECK(error.find("line 2") != std::string::npos);
}

void TestShippedCatalog(const std::string& path) {
  std::string text, error;
  CHECK(ReadFile(path, &text));
  std::vector<CatalogEntry> entries;
  CHECK(ParseCatalog(text, &entries, &error));
  bool saw_baseline = false, saw_turbo = false, saw_not_eligible = false;
  for (const auto& e : entries) {
    if (e.id == "whisper.cpp/ggml-small-q5_1") saw_baseline = e.eligible;
    if (e.id == "whisper.cpp/ggml-large-v3-turbo-q5_0") saw_turbo = e.eligible;
    if (!e.eligible) saw_not_eligible = true;
    if (e.runtime == "whisper.cpp") CHECK(e.eligible);
  }
  CHECK(saw_baseline);
  CHECK(saw_turbo);
  CHECK(saw_not_eligible);
}

void TestManifest() {
  const std::string manifest =
      R"({"repo/a":{"files":{"m.bin":{"size":1,"sha256":"aa"}},"status":"ok"},"repo/b":{"files":{}}})";
  std::string expected;
  CHECK(CheckManifestJson(manifest, "m.bin", "aa", &expected) == ManifestStatus::kVerified);
  CHECK_EQ(expected, std::string("aa"));
  CHECK(CheckManifestJson(manifest, "m.bin", "bb", &expected) == ManifestStatus::kMismatch);
  CHECK_EQ(expected, std::string("aa"));
  CHECK(CheckManifestJson(manifest, "other.bin", "aa", &expected) == ManifestStatus::kNotInManifest);
  CHECK(CheckManifestJson("not json", "m.bin", "aa", &expected) == ManifestStatus::kNoManifest);
  CHECK(CheckManifestForFile("/nonexistent-dir/x/y.bin", "aa", &expected) == ManifestStatus::kNoManifest);
}

void TestHelpers() {
  CHECK_EQ(WhisperModelId("/w/whisper.cpp/ggml-base-q5_1.bin"), std::string("whisper.cpp/ggml-base-q5_1"));
  CHECK(!GpuBackendInSystemInfo("WHISPER : COREML = 0 | OPENVINO = 0 | CPU : SSE3 = 1 | AVX = 1 |"));
  CHECK(GpuBackendInSystemInfo("WHISPER : COREML = 0 | CUDA : ARCHS = 860 | CPU : SSE3 = 1 |"));
}

}  // namespace

int main() {
  TestParse();
  TestShippedCatalog(TINTO_BENCH_CATALOG);
  TestManifest();
  TestHelpers();
  TEST_MAIN_END();
}
