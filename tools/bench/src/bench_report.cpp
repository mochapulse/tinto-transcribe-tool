// bench-report --results-dir DIR [--machine KEY] [--catalog candidates.tsv] [--diarize-catalog FILE]
//              [--silver-reference FILE] [--run-log FILE] [--out report.md]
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
               "                    [--diarize-catalog candidates/diarization.tsv] [--silver-reference FILE]\n"
               "                    [--run-log FILE] [--variant whole|split] [--exclude-model ID=reason]... [--out FILE]\n";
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
  std::string results_dir, machine, catalog, diarize_catalog, out_path, silver_path, run_log_path, variant = "whole";
  std::vector<Exclusion> exclusions;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (i + 1 >= argc) { Usage(); return 1; }
    const std::string value = argv[++i];
    if (arg == "--results-dir") results_dir = value;
    else if (arg == "--machine") machine = value;
    else if (arg == "--catalog") catalog = value;
    else if (arg == "--diarize-catalog") diarize_catalog = value;
    else if (arg == "--silver-reference") silver_path = value;
    else if (arg == "--run-log") run_log_path = value;
    else if (arg == "--variant") variant = value;
    else if (arg == "--exclude-model") {
      Exclusion e;
      if (!ParseExclusion(value, &e)) { std::cerr << "--exclude-model needs ID=reason\n"; return 1; }
      exclusions.push_back(e);
    }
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
  // Tables, picks and agreement use one variant, and a rerun replaces the older runs of its cell (the old records
  // stay on disk and in the run log and index).
  std::vector<std::string> superseded;
  const std::vector<RunRecord> view = SelectVariant(ApplyRerunPrecedence(records, &superseded), variant);
  std::vector<Row> rows;
  std::string error;
  if (!AggregateRows(view, &rows, &error)) {
    std::cerr << "error: " << error << "\n";
    return 1;
  }
  std::string markdown = RenderMarkdown(rows, hardware, NotEligible(catalog, diarize_catalog), exclusions);
  markdown += "## Variant and reruns\n\nThe tables and picks above use the **" + variant + "** variant (" +
              (variant == "split" ? "pause-aligned chunks decoded one by one" : "the whole recording decoded in one pass") +
              ").\n\n";
  if (superseded.empty()) {
    markdown += "No run was superseded by a rerun.\n\n";
  } else {
    markdown += "Runs superseded by a later run tagged `rerun` (kept on disk, excluded from the tables and picks): ";
    for (std::size_t i = 0; i < superseded.size(); ++i) markdown += (i ? ", " : "") + superseded[i];
    markdown += ".\n\n";
  }
  {
    std::string silver;
    if (!silver_path.empty() && !ReadFile(silver_path, &silver)) {
      std::cerr << "cannot read silver reference: " << silver_path << "\n";
      return 1;
    }
    Agreement agreement;
    std::string agreement_error;
    if (ComputeAgreement(view, "A", silver, &agreement, &agreement_error)) {
      markdown += RenderAgreement(agreement, "A");
      if (!agreement_error.empty()) markdown += "Note: " + agreement_error + ".\n\n";
    }
    std::vector<std::string> unrecorded;
    std::string log_text;
    if (!run_log_path.empty() && ReadFile(run_log_path, &log_text)) {
      std::istringstream lines(log_text);
      std::string line;
      while (std::getline(lines, line)) {
        if (line.find("FAILED") != std::string::npos) unrecorded.push_back(line);
      }
    }
    markdown += RenderRunLog(records, unrecorded);
    markdown += RenderRunIndex(records);
  }
  if (out_path.empty()) {
    std::cout << markdown;
  } else {
    std::ofstream(out_path, std::ios::binary) << markdown;
  }
  return 0;
}
