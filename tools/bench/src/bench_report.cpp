// bench-report --results-dir DIR [--machine KEY] [--catalog candidates.tsv] [--diarize-catalog FILE]
//              [--out report.md]
//
// Reads the immutable run records of one machine (D12), prints per-tier tables and the selection
// (D9, Q6) as Markdown. Never prints transcripts or reference text; records stay out of git.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "bench/catalog.hpp"
#include "bench/metrics.hpp"
#include "bench/report.hpp"
#include "json.hpp"

namespace fs = std::filesystem;
using namespace tinto::bench;

namespace {

void Usage() {
  std::cerr << "usage: bench-report --results-dir DIR [--machine KEY] [--catalog candidates.tsv]\n"
               "                    [--diarize-catalog candidates/diarization.tsv] [--out FILE]\n";
}

std::vector<std::string> NotEligible(const std::string& catalog, const std::string& diarize_catalog) {
  std::vector<std::string> out;
  std::string text;
  if (!catalog.empty() && ReadFile(catalog, &text)) {
    std::vector<CatalogEntry> entries;
    std::string error;
    if (ParseCatalog(text, &entries, &error)) {
      for (const auto& e : entries) if (!e.eligible) out.push_back(e.id + ": " + e.reason);
    }
  }
  if (!diarize_catalog.empty() && ReadFile(diarize_catalog, &text)) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
      if (line.empty() || line[0] == '#') continue;
      std::vector<std::string> f;
      std::istringstream fields(line);
      std::string field;
      while (std::getline(fields, field, '\t')) f.push_back(field);
      if (f.size() >= 5 && f[1] == "not-eligible") out.push_back(f[0] + ": " + f[4]);
    }
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  std::string results_dir, machine, catalog, diarize_catalog, out_path;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (i + 1 >= argc) { Usage(); return 1; }
    const std::string value = argv[++i];
    if (arg == "--results-dir") results_dir = value;
    else if (arg == "--machine") machine = value;
    else if (arg == "--catalog") catalog = value;
    else if (arg == "--diarize-catalog") diarize_catalog = value;
    else if (arg == "--out") out_path = value;
    else { Usage(); return 1; }
  }
  if (results_dir.empty()) { Usage(); return 1; }
  if (machine.empty()) {
    std::vector<std::string> machines;
    if (fs::is_directory(results_dir)) {
      for (const auto& e : fs::directory_iterator(results_dir)) {
        if (e.is_directory() && fs::exists(e.path() / "machine.json")) machines.push_back(e.path().filename().string());
      }
    }
    if (machines.size() != 1) {
      std::cerr << "expected exactly one machine under " << results_dir << ", found " << machines.size()
                << "; pass --machine KEY\n";
      return 1;
    }
    machine = machines[0];
  }
  Hardware hardware;
  {
    std::string text;
    const nlohmann::json machine_json = ReadFile((fs::path(results_dir) / machine / "machine.json").string(), &text)
                                            ? nlohmann::json::parse(text, nullptr, false) : nlohmann::json();
    if (machine_json.is_discarded() || !machine_json.contains("hardware")) {
      std::cerr << "cannot read machine.json for " << machine << "\n";
      return 1;
    }
    const auto& h = machine_json["hardware"];
    hardware.cpu = h.value("cpu", "");
    hardware.threads = h.value("threads", 0);
    hardware.ram_gb = h.value("ram_gb", 0);
    hardware.gpu = h.value("gpu", "");
    hardware.accel = h.value("accel", "");
    hardware.vram_mb = h.value("vram_mb", 0);
  }
  const std::vector<RunRecord> records = LoadRunRecords(results_dir, machine);
  std::vector<Row> rows;
  std::string error;
  if (!AggregateRows(records, &rows, &error)) {
    std::cerr << "error: " << error << "\n";
    return 1;
  }
  const std::string markdown = RenderMarkdown(rows, hardware, NotEligible(catalog, diarize_catalog));
  if (out_path.empty()) {
    std::cout << markdown;
  } else {
    std::ofstream(out_path, std::ios::binary) << markdown;
  }
  return 0;
}
