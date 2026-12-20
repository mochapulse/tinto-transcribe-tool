// bench-table generate|validate (plan T20): turns the immutable run records into bench-table.json
// and checks a table against the schema the product reads. Numbers, ids and hashes only.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <map>

#include "bench/catalog.hpp"
#include "bench/metrics.hpp"
#include "bench/sha256.hpp"
#include "bench/table.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using namespace tinto::bench;

#ifndef TINTO_BENCH_WHISPER_PIN
#define TINTO_BENCH_WHISPER_PIN ""
#endif

namespace {

void Usage() {
  std::cerr <<
      "usage: bench-table generate --results-dir DIR --reference-machine KEY --catalog candidates.tsv\n"
      "                            [--diarize-catalog candidates/diarization.tsv] --weights-manifest MANIFEST.json\n"
      "                            --clip-file WAV [--clip-id ID] (--clip-corpus NAME --licences-tsv FILE | --clip-license ID)\n"
      "                            [--clip-url https://...] [--engine-version REV] [--device cpu|gpu] [--variant whole|split] [--exclude-model ID=reason]... [--machine KEY]...\n"
      "                            --out bench-table.json\n"
      "       bench-table validate FILE [--werror]\n";
}

// Diarization candidates: id<TAB>eligibility<TAB>format<TAB>license<TAB>reason.
std::vector<CatalogEntry> ParseDiarizeCatalog(const std::string& text) {
  std::vector<CatalogEntry> out;
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();  // CRLF files (Windows checkouts)
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> f;
    std::istringstream fields(line);
    std::string field;
    while (std::getline(fields, field, '\t')) f.push_back(field);
    if (f.size() < 5) continue;
    CatalogEntry e;
    e.id = f[0];
    e.task = "diarize";
    e.runtime = "sherpa-onnx";
    e.eligible = f[1] == "eligible";
    e.reason = f[4];
    out.push_back(e);
  }
  return out;
}

int Validate(const std::string& path, bool werror) {
  std::string text;
  if (!ReadFile(path, &text)) {
    std::cerr << "cannot read " << path << "\n";
    return 1;
  }
  const Validation v = ValidateBenchTable(text);
  for (const auto& e : v.errors) std::cout << "error: " << e << "\n";
  for (const auto& w : v.warnings) std::cout << "warning: " << w << "\n";
  const bool bad = !v.ok() || (werror && !v.warnings.empty());
  std::cout << (bad ? "INVALID" : "VALID") << ": " << path << " (" << v.errors.size() << " errors, "
            << v.warnings.size() << " warnings)\n";
  return bad ? 1 : 0;
}

int Generate(int argc, char** argv) {
  std::map<std::string, std::string> opt;
  std::vector<std::string> machines;
  std::vector<Exclusion> exclusions;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg.rfind("--", 0) != 0 || i + 1 >= argc) { Usage(); return 1; }
    const std::string value = argv[++i];
    if (arg == "--machine") machines.push_back(value);
    else if (arg == "--exclude-model") {
      Exclusion e;
      if (!ParseExclusion(value, &e)) { std::cerr << "--exclude-model needs ID=reason\n"; return 1; }
      exclusions.push_back(e);
    }
    else opt[arg] = value;
  }
  for (const char* required : {"--results-dir", "--reference-machine", "--catalog", "--weights-manifest", "--clip-file", "--out"}) {
    if (!opt.count(required)) { std::cerr << "missing " << required << "\n"; Usage(); return 1; }
  }
  TableConfig config;
  config.reference_machine = opt["--reference-machine"];
  config.engine_version = opt.count("--engine-version") ? opt["--engine-version"] : TINTO_BENCH_WHISPER_PIN;
  config.device = opt.count("--device") ? opt["--device"] : "";
  config.variant = opt.count("--variant") ? opt["--variant"] : "whole";
  config.exclusions = exclusions;
  auto read = [&](const std::string& path, std::string* text) {
    if (ReadFile(path, text)) return true;
    std::cerr << "cannot read " << path << "\n";
    return false;
  };
  std::string text;
  if (!read(opt["--catalog"], &text)) return 1;
  std::string error;
  if (!ParseCatalog(text, &config.catalog, &error)) { std::cerr << "catalog: " << error << "\n"; return 1; }
  if (opt.count("--diarize-catalog")) {
    if (!read(opt["--diarize-catalog"], &text)) return 1;
    for (auto& e : ParseDiarizeCatalog(text)) config.catalog.push_back(std::move(e));
  }
  if (!read(opt["--weights-manifest"], &config.weights_manifest_json)) return 1;

  const std::string clip_path = opt["--clip-file"];
  config.clip.sha256 = Sha256FileHex(clip_path);
  if (config.clip.sha256.empty()) { std::cerr << "cannot read " << clip_path << "\n"; return 1; }
  config.clip.size_bytes = static_cast<std::int64_t>(fs::file_size(clip_path));
  config.clip.id = opt.count("--clip-id") ? opt["--clip-id"] : fs::path(clip_path).stem().string();
  config.clip.url = opt.count("--clip-url") ? opt["--clip-url"] : "";
  if (opt.count("--clip-corpus")) {
    if (!opt.count("--licences-tsv") || !read(opt["--licences-tsv"], &text)) { std::cerr << "--clip-corpus needs --licences-tsv\n"; return 1; }
    if (!LicenceFromTsv(text, opt["--clip-corpus"], &config.clip.license, &error)) { std::cerr << error << "\n"; return 1; }
  } else if (opt.count("--clip-license")) {
    config.clip.license = opt["--clip-license"];
  } else {
    std::cerr << "the clip licence is required (--clip-corpus with --licences-tsv, or --clip-license)\n";
    return 1;
  }

  const fs::path root = opt["--results-dir"];
  if (machines.empty() && fs::is_directory(root)) {
    for (const auto& e : fs::directory_iterator(root)) {
      if (e.is_directory() && fs::exists(e.path() / "machine.json")) machines.push_back(e.path().filename().string());
    }
  }
  for (const std::string& key : machines) {
    MachineData m;
    m.key = key;
    std::string machine_text;
    const nlohmann::json machine_json = ReadFile((root / key / "machine.json").string(), &machine_text)
                                            ? nlohmann::json::parse(machine_text, nullptr, false) : nlohmann::json();
    if (machine_json.is_discarded() || !machine_json.contains("hardware")) { std::cerr << "cannot read machine.json for " << key << "\n"; return 1; }
    const auto& h = machine_json["hardware"];
    m.hardware.cpu = h.value("cpu", "");
    m.hardware.threads = h.value("threads", 0);
    m.hardware.ram_gb = h.value("ram_gb", 0);
    m.hardware.gpu = h.value("gpu", "");
    m.hardware.accel = h.value("accel", "");
    m.hardware.vram_mb = h.value("vram_mb", 0);
    // Reruns replace the older runs of their cell; the table is built from one variant (default: whole recording).
    m.records = SelectVariant(ApplyRerunPrecedence(LoadRunRecords(root.string(), key), nullptr),
                              opt.count("--variant") ? opt["--variant"] : "whole");
    config.machines.push_back(std::move(m));
  }
  std::string json_text;
  std::vector<std::string> warnings;
  if (!BuildBenchTableJson(config, &json_text, &warnings, &error)) { std::cerr << "error: " << error << "\n"; return 1; }
  for (const auto& w : warnings) std::cerr << "warning: " << w << "\n";
  const Validation v = ValidateBenchTable(json_text);
  if (!v.ok()) { for (const auto& e : v.errors) std::cerr << "error: generated table is invalid: " << e << "\n"; return 1; }
  std::ofstream(opt["--out"], std::ios::binary) << json_text;
  for (const auto& w : v.warnings) std::cerr << "validation warning: " << w << "\n";
  std::cerr << "wrote " << opt["--out"] << "\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 3 && std::string(argv[1]) == "validate") {
    bool werror = false;
    for (int i = 3; i < argc; ++i) {
      if (std::string(argv[i]) == "--werror") werror = true;
      else { Usage(); return 1; }
    }
    return Validate(argv[2], werror);
  }
  if (argc >= 2 && std::string(argv[1]) == "generate") return Generate(argc, argv);
  Usage();
  return 1;
}
