// End-to-end: runs the real bench-run executable with the fake runner and checks the file.
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "bench/metrics.hpp"
#include "check.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace {
void WriteWav(const std::string& path, int seconds) {
  const std::uint32_t rate = 16000, bytes = rate * 2 * seconds;
  std::ofstream out(path, std::ios::binary);
  auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.put(char((v >> (8 * i)) & 0xFF)); };
  auto u16 = [&](std::uint16_t v) { out.put(char(v & 0xFF)); out.put(char(v >> 8)); };
  out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8);
  u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
  out.write("data", 4); u32(bytes);
  out << std::string(bytes, '\0');
}

std::string Run(const std::string& cmd, const fs::path& out_file, int* code) {
  *code = ShellRun(cmd + " > \"" + out_file.string() + "\"");
  std::string text;
  tinto::bench::ReadFile(out_file.string(), &text);
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
  return text;
}
}  // namespace

int main(int, char** argv) {
  const std::string exe = argv[1];
  const fs::path dir = fs::path(argv[2]);
  fs::remove_all(dir);
  fs::create_directories(dir);
  WriteWav((dir / "a.wav").string(), 3);
  { std::ofstream(dir / "ref.txt") << "hola mundo, usamos el deploy en el cloud\n"; }
  { std::ofstream(dir / "turns.txt") << "0 1.5 A\n1.5 3 B\n"; }
  const std::string results = (dir / "results").string();

  int code = 0;
  std::string path = Run("\"" + exe + "\" fake \"" + (dir / "a.wav").string() + "\" \"" +
                             (dir / "ref.txt").string() + "\" --results-dir \"" + results + "\"",
                         dir / "out1.txt", &code);
  CHECK_EQ(code, 0);
  std::string text;
  CHECK(tinto::bench::ReadFile(path, &text));
  const json r = json::parse(text, nullptr, false);
  CHECK(!r.is_discarded());
  if (!r.is_discarded()) {
    CHECK_EQ(r.at("status").get<std::string>(), std::string("ok"));
    CHECK_EQ(r.at("metrics").at("wer").get<double>(), 0.0);
    CHECK(!r.at("tool").at("tinto_version").get<std::string>().empty());
    CHECK(!r.at("tool").at("git_commit").get<std::string>().empty());
    CHECK(!r.at("hardware").at("cpu").get<std::string>().empty());
    CHECK_EQ(r.at("inputs").at("audio_sha256").get<std::string>().size(), std::size_t(64));
  }
  // A second invocation never overwrites the first run.
  const std::string path2 = Run("\"" + exe + "\" fake \"" + (dir / "a.wav").string() + "\" \"" +
                                    (dir / "ref.txt").string() + "\" --results-dir \"" + results + "\"",
                                dir / "out2.txt", &code);
  CHECK(path2 != path);
  CHECK(fs::exists(path) && fs::exists(path2));

  // Diarization runner.
  const std::string dpath = Run("\"" + exe + "\" fake-diarize \"" + (dir / "a.wav").string() + "\" \"" +
                                    (dir / "turns.txt").string() + "\" --results-dir \"" + results + "\"",
                                dir / "out3.txt", &code);
  CHECK_EQ(code, 0);
  CHECK(tinto::bench::ReadFile(dpath, &text));
  const json d = json::parse(text, nullptr, false);
  CHECK(!d.is_discarded());
  if (!d.is_discarded()) CHECK_EQ(d.at("metrics").at("der").get<double>(), 0.0);

  // --tag KEY=VALUE is recorded as settings "tag.KEY"; a malformed tag is a usage error.
  const std::string tpath = Run("\"" + exe + "\" fake \"" + (dir / "a.wav").string() + "\" \"" +
                                    (dir / "ref.txt").string() + "\" --results-dir \"" + results +
                                    "\" --tag tier=A --tag reference_kind=silver",
                                dir / "out5.txt", &code);
  CHECK_EQ(code, 0);
  CHECK(tinto::bench::ReadFile(tpath, &text));
  const json t = json::parse(text, nullptr, false);
  CHECK(!t.is_discarded());
  if (!t.is_discarded()) {
    CHECK_EQ(t.at("inputs").at("settings").at("tag.tier").get<std::string>(), std::string("A"));
    CHECK_EQ(t.at("inputs").at("settings").at("tag.reference_kind").get<std::string>(), std::string("silver"));
  }
  Run("\"" + exe + "\" fake \"" + (dir / "a.wav").string() + "\" \"" + (dir / "ref.txt").string() +
          "\" --results-dir \"" + results + "\" --tag novalue",
      dir / "out6.txt", &code);
  CHECK(code != 0);

  // --split-sec is for the whisper runner only and must be a sane chunk length; neither case writes a record.
  for (const char* bad : {"fake", "fake-diarize"}) {
    Run("\"" + exe + "\" " + bad + " \"" + (dir / "a.wav").string() + "\" \"" + (dir / "ref.txt").string() +
            "\" --results-dir \"" + results + "\" --split-sec 20",
        dir / "out7.txt", &code);
    CHECK(code != 0);
  }
  Run("\"" + exe + "\" whisper \"" + (dir / "a.wav").string() + "\" \"" + (dir / "ref.txt").string() +
          "\" --results-dir \"" + results + "\" --model-file x --split-sec 99",
      dir / "out8.txt", &code);
  CHECK(code != 0);

  // Usage errors exit 1 and write nothing.
  Run("\"" + exe + "\" nope \"" + (dir / "a.wav").string() + "\" \"" + (dir / "ref.txt").string() + "\"",
      dir / "out4.txt", &code);
  CHECK(code != 0);
  fs::remove_all(dir);
  TEST_MAIN_END();
}
