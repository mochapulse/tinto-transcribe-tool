#include "bench/table.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <sstream>

#include "bench/sha256.hpp"
#include "bench/sampler.hpp"
#include "json.hpp"
#include "tinto/bench_table.hpp"

namespace tinto::bench {
namespace {

using ordered = nlohmann::ordered_json;

double Round(double v, double scale) { return std::round(v * scale) / scale; }

std::string BaseName(const std::string& id) {
  const auto slash = id.find_last_of('/');
  return slash == std::string::npos ? id : id.substr(slash + 1);
}

bool IsQuantSuffix(const std::string& s) {
  // "q5_0", "q8_0", "q5_1"
  return s.size() == 4 && s[0] == 'q' && std::isdigit(static_cast<unsigned char>(s[1])) && s[2] == '_' &&
         std::isdigit(static_cast<unsigned char>(s[3]));
}

// "ggml-large-v3-turbo-q5_0" -> version "large-v3-turbo", quantization "q5_0"; no suffix means the
// unquantized whisper.cpp release, which ships as 16-bit floats.
void SplitModelName(const std::string& table_id, std::string* version, std::string* quantization) {
  std::string name = table_id;
  if (name.rfind("ggml-", 0) == 0) name = name.substr(5);
  const auto dash = name.find_last_of('-');
  if (dash != std::string::npos && IsQuantSuffix(name.substr(dash + 1))) {
    *quantization = name.substr(dash + 1);
    *version = name.substr(0, dash);
  } else {
    *quantization = "f16";
    *version = name;
  }
}

struct ManifestFile {
  std::int64_t size = 0;
  std::string sha256;
  std::string license;
};

bool LookupManifest(const nlohmann::json& manifest, const std::string& weights, ManifestFile* out, std::string* error) {
  const auto slash = weights.find('/');
  if (slash == std::string::npos) {
    *error = "weights path '" + weights + "' has no repository folder";
    return false;
  }
  const std::string dir = weights.substr(0, slash), file = weights.substr(slash + 1);
  for (const auto& [repo, entry] : manifest.items()) {
    if (repo != dir && (repo.size() <= dir.size() || repo.compare(repo.size() - dir.size() - 1, std::string::npos, "/" + dir) != 0)) continue;
    if (!entry.contains("files") || !entry["files"].contains(file)) continue;
    const auto& f = entry["files"][file];
    if (!f.contains("sha256") || !f["sha256"].is_string() || !f.contains("size") || !f["size"].is_number_integer()) {
      *error = "manifest entry for " + weights + " has no sha256 or size";
      return false;
    }
    out->sha256 = f["sha256"].get<std::string>();
    out->size = f["size"].get<std::int64_t>();
    out->license = entry.contains("license") && entry["license"].is_string() ? entry["license"].get<std::string>() : "";
    return true;
  }
  *error = "weights manifest does not list " + weights;
  return false;
}

std::string DeviceOf(const std::string& accel) {
  if (accel == "cpu") return "cpu";
  if (accel == "gpu" || accel == "cuda" || accel == "rocm" || accel == "vulkan" || accel == "metal") return "gpu";
  return "";
}

// Records of one machine reduced to transcription runs on the requested device.
std::vector<RunRecord> TranscribeRecords(const MachineData& machine, const std::string& device) {
  std::vector<RunRecord> out;
  for (const auto& r : machine.records) {
    if (r.task != "transcribe") continue;
    if (!device.empty() && DeviceOf(r.accel) != device) continue;
    out.push_back(r);
  }
  return out;
}

struct MachineView {
  std::vector<Row> rows;
  Deciding deciding;
  std::vector<PooledModel> pooled;
};

bool BuildView(const MachineData& machine, const std::string& device, const std::vector<Exclusion>& exclusions,
               MachineView* view, std::string* error) {
  const auto records = TranscribeRecords(machine, device);
  if (!AggregateRows(records, &view->rows, error)) return false;
  std::set<std::string> tiers;
  const std::vector<Row> pick_rows = WithoutExcluded(view->rows, exclusions);
  for (const auto& row : pick_rows) tiers.insert(row.tier);
  view->deciding = DecidingTiers(tiers);
  if (view->deciding.tiers.empty()) {
    *error = "machine " + machine.key + " has no deciding tier (B, C or D) for transcription";
    return false;
  }
  return PoolForSelection(pick_rows, "transcribe", view->deciding.tiers, &view->pooled, error);
}

// The single device all ok rows of `model` used; empty with `error` when mixed or unknown.
bool DeviceOfModel(const std::vector<Row>& rows, const std::string& model, std::string* device, std::string* error) {
  std::set<std::string> devices;
  for (const auto& row : rows) {
    if (row.task != "transcribe" || row.model_id != model || row.status != "ok") continue;
    if (row.accel == "mixed" || row.accel.find('+') != std::string::npos) {  // repeats ran on different devices
      devices.insert("cpu");
      devices.insert("gpu");
      continue;
    }
    const std::string d = DeviceOf(row.accel);
    if (d.empty()) {
      *error = model + ": unknown accelerator '" + row.accel + "' in its runs";
      return false;
    }
    devices.insert(d);
  }
  if (devices.size() != 1) {
    *error = model + ": measured on " + (devices.empty() ? "no device" : "both cpu and gpu") +
             "; pass --device cpu or --device gpu to choose one";
    return false;
  }
  *device = *devices.begin();
  return true;
}

}  // namespace

bool LicenceFromTsv(const std::string& tsv, const std::string& corpus, std::string* licence, std::string* error) {
  std::istringstream lines(tsv);
  std::string line;
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();  // CRLF files (Windows checkouts)
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> f;
    std::istringstream fields(line);
    std::string field;
    while (std::getline(fields, field, '\t')) f.push_back(field);
    if (f.size() < 4 || f[0] != corpus) continue;
    if (f[3] != "verified") {
      *error = "licence of " + corpus + " has status '" + f[3] + "', not verified";
      return false;
    }
    *licence = f[2];
    return true;
  }
  *error = "corpus '" + corpus + "' is not listed in the licence table";
  return false;
}

bool BuildBenchTableJson(const TableConfig& config, std::string* json_text, std::vector<std::string>* warnings,
                         std::string* error) {
  auto fail = [&](const std::string& message) {
    *error = message;
    return false;
  };
  if (config.engine_version.empty()) return fail("engine version is required");
  if (config.clip.id.empty() || config.clip.sha256.empty() || config.clip.license.empty()) {
    return fail("the calibration clip needs an id, a sha256 and a licence");
  }
  const nlohmann::json manifest = nlohmann::json::parse(config.weights_manifest_json, nullptr, false);
  if (manifest.is_discarded() || !manifest.is_object()) return fail("weights manifest is not valid JSON");
  if (!config.device.empty() && config.device != "cpu" && config.device != "gpu") return fail("device must be cpu or gpu");

  const MachineData* reference = nullptr;
  for (const auto& m : config.machines) if (m.key == config.reference_machine) reference = &m;
  if (!reference) return fail("reference machine '" + config.reference_machine + "' has no records");

  // Keep each device's runs separate through aggregation. Mixed inputs yield schema v2;
  // an explicitly requested device and historical single-device inputs still yield v1.
  std::set<std::string> reference_devices;
  for (const auto& r : reference->records) {
    if (r.task != "transcribe") continue;
    const auto device = DeviceOf(r.accel);
    if (device.empty()) return fail("unknown accelerator '" + r.accel + "' in run " + r.run_id);
    reference_devices.insert(device);
  }
  if (config.device == "gpu" || (config.device.empty() && reference_devices == std::set<std::string>{"gpu"})) {
    for (const auto& run : reference->records)
      if (run.task == "transcribe" && DeviceOf(run.accel) == "gpu" && run.accel != "cuda")
        return fail("GPU table requires explicit CUDA evidence for run " + run.run_id);
  }
  std::vector<Exclusion> gpu_exclusions = config.exclusions;
  std::map<std::string, std::string> disqualified;
  for (const auto& run : SelectVariant(ApplyRerunPrecedence(reference->records, nullptr), config.variant)) {
      if (run.task != "transcribe" || run.accel != "cuda" || run.status != "ok" ||
          run.model_id == config.probe_model || (run.tier != "B" && run.tier != "C" && run.tier != "D")) continue;
      std::vector<GpuSample> samples;
      bool valid = !run.gpu_utilization.empty() && run.rtf > 0 && run.audio_sec > 0 && run.load_sec >= 0;
      std::int64_t previous = -1;
      for (const auto& sample : run.gpu_utilization) {
        if (sample.first < 0 || sample.second < 0 || sample.second > 100 ||
            (previous < 0 ? sample.first > 1500 : sample.first <= previous || sample.first - previous > 1500)) valid = false;
        samples.push_back({sample.first, sample.second});
        previous = sample.first;
      }
      const double duration_ms = (run.load_sec + run.rtf * run.audio_sec) * 1000;
      if (previous < 0 || previous + 1500 < duration_ms) valid = false;
      if (GpuSaturated(samples)) disqualified[run.model_id] = "sustained GPU saturation";
      else if (!valid && disqualified[run.model_id].empty()) disqualified[run.model_id] = "GPU utilization evidence incomplete";
    }
    for (const auto& [id, reason] : disqualified) {
      if (reason.empty()) continue;
      gpu_exclusions.push_back({id, reason});
      if (warnings) warnings->push_back(id + ": GPU candidate excluded: " + reason);
    }
  if (config.device.empty() && reference_devices.size() > 1) {
    for (const auto& machine : config.machines) {
      for (const auto& run : machine.records) {
        if (run.task == "transcribe" && DeviceOf(run.accel) == "gpu" && run.accel != "cuda")
          return fail("mixed-device schema requires explicit CUDA evidence for run " + run.run_id);
      }
    }
    TableConfig cpu_config = config, gpu_config = config;
    cpu_config.device = "cpu";
    gpu_config.device = "gpu";
    gpu_config.exclusions = gpu_exclusions;
    std::string cpu_text, gpu_text;
    if (!BuildBenchTableJson(cpu_config, &cpu_text, warnings, error)) return false;
    std::string gpu_error;
    if (!BuildBenchTableJson(gpu_config, &gpu_text, warnings, &gpu_error)) {
      if (gpu_error != "no machine has probe runs; the table needs at least one probe RTF" &&
          gpu_error.find("has no deciding tier (B, C or D) for transcription") == std::string::npos)
        return fail(gpu_error);
      if (warnings) warnings->push_back("GPU table unavailable: " + gpu_error);
      *json_text = cpu_text;
      return true;
    }
    ordered cpu = ordered::parse(cpu_text), gpu = ordered::parse(gpu_text);
    if (cpu["deciding_tiers"] != gpu["deciding_tiers"] ||
        cpu["selection_variant"] != gpu["selection_variant"]) {
      return fail("cpu and gpu runs have incompatible deciding tiers or variants");
    }
    for (const auto& candidate : gpu["candidates"]) {
      if (candidate.at("eligible").get<bool>() && candidate.at("id").get<std::string>() != BaseName(config.probe_model)) cpu["candidates"].push_back(candidate);
    }
    for (const auto& probe : gpu["probe"]["rtf"]) cpu["probe"]["rtf"].push_back(probe);
    auto& candidates = cpu["candidates"];
    std::sort(candidates.begin(), candidates.end(), [](const ordered& a, const ordered& b) {
      const auto aid = a.at("id").get<std::string>(), bid = b.at("id").get<std::string>();
      if (aid != bid) return aid < bid;
      return a.value("device", std::string()) < b.value("device", std::string());
    });
    cpu["schema_version"] = 2;
    const std::string combined = cpu.dump(2) + "\n";
    tinto::BenchTable validated;
    std::string validation_error;
    if (!tinto::ParseBenchTable(combined, validated, validation_error)) return fail(validation_error);
    *json_text = combined;
    return true;
  }

  MachineView ref;
  const bool gpu_only = config.device == "gpu" || (config.device.empty() && reference_devices == std::set<std::string>{"gpu"});
  const auto& effective_exclusions = gpu_only ? gpu_exclusions : config.exclusions;
  if (!BuildView(*reference, config.device, effective_exclusions, &ref, error)) return false;

  std::map<std::string, const PooledModel*> pooled_by_model;
  for (const auto& p : ref.pooled) pooled_by_model[p.model_id] = &p;

  std::vector<ordered> eligible_entries, ineligible_entries;
  std::set<std::string> table_ids, catalog_ids;
  std::string probe_entry_sha;
  std::int64_t probe_size = 0;
  std::string probe_id;
  std::string probe_weights;
  for (const auto& entry : config.catalog) {
    catalog_ids.insert(entry.id);
    if (entry.id == config.probe_model) probe_weights = entry.weights;
  }
  if (probe_weights.empty()) return fail("probe model " + config.probe_model + " is not in the catalog");

  for (const auto& entry : config.catalog) {
    // An eligible id is the model file stem the product downloads; a listed-only id keeps its
    // runtime prefix so generic names ("cohere/transcribe") stay recognisable.
    std::string table_id = entry.eligible ? BaseName(entry.id) : entry.id;
    if (!entry.eligible) std::replace(table_id.begin(), table_id.end(), '/', '-');
    if (!table_ids.insert(table_id).second) return fail("two catalog entries map to the id '" + table_id + "'");
    const bool transcription = entry.task == "transcribe";
    if (!entry.eligible) {
      ineligible_entries.push_back({{"id", table_id}, {"kind", transcription ? "transcription" : "diarization"},
                                    {"eligible", false}, {"not_eligible_reason", entry.reason}});
      continue;
    }
    if (!transcription) {
      if (warnings) warnings->push_back(entry.id + ": eligible diarization candidate omitted; the deciding tiers hold no DER "
                                                   "reference, so the built-in diarization default applies");
      continue;
    }
    if (std::any_of(config.exclusions.begin(), config.exclusions.end(), [&](const Exclusion& e) { return e.model_id == entry.id; })) {
      continue;  // listed in "excluded_models" with its reason, tiers and pooled WER
    }
    const auto found = pooled_by_model.find(entry.id);
    if (found == pooled_by_model.end()) {
      if (warnings) warnings->push_back(entry.id + ": no runs on the reference machine; candidate omitted");
      continue;
    }
    if (gpu_only && entry.id == config.probe_model) continue;
    const PooledModel& pooled = *found->second;
    if (pooled.status != "ok") {
      if (warnings) warnings->push_back(entry.id + ": status '" + pooled.status + "' on the deciding tiers; candidate omitted");
      continue;
    }
    ManifestFile file;
    std::string manifest_error;
    if (!LookupManifest(manifest, entry.weights, &file, &manifest_error)) return fail(entry.id + ": " + manifest_error);
    if (file.license.empty()) return fail(entry.id + ": the weights manifest records no licence");
    std::string device;
    if (!DeviceOfModel(ref.rows, entry.id, &device, error)) return false;
    double peak_ram = 0, peak_vram = 0;
    for (const auto& row : ref.rows) {
      if (row.task != "transcribe" || row.model_id != entry.id || row.status != "ok") continue;
      peak_ram = std::max(peak_ram, row.peak_ram_mb);
      if (row.peak_vram_mb) peak_vram = std::max(peak_vram, *row.peak_vram_mb);
    }
    for (const auto& r : reference->records) {
      if (r.task != "transcribe" || r.model_id != entry.id) continue;
      if (r.model_sha256 != file.sha256 || r.size_bytes != file.size) {
        return fail(entry.id + ": run " + r.run_id + " recorded a different model file than the weights manifest");
      }
    }
    std::string version, quantization;
    SplitModelName(table_id, &version, &quantization);
    ordered c = {{"id", table_id}, {"kind", "transcription"}, {"eligible", true}, {"variant", quantization},
                 {"model_version", version}, {"quantization", quantization}, {"engine", entry.runtime},
                 {"engine_version", config.engine_version}, {"license", file.license}, {"device", device},
                 {"file_size_bytes", file.size}, {"sha256", file.sha256}, {"wer", Round(pooled.quality, 1e6)},
                 {"peak_ram_mb", std::ceil(peak_ram)}, {"peak_vram_mb", std::ceil(peak_vram)},
                 {"reference_rtf", Round(pooled.rtf, 1e6)}};
    eligible_entries.push_back(std::move(c));
    if (entry.id == config.probe_model) {
      probe_id = table_id;
      probe_entry_sha = file.sha256;
      probe_size = file.size;
    }
  }
  for (const auto& m : config.machines) {
    for (const auto& r : m.records) {
      if (r.task == "transcribe" && !catalog_ids.count(r.model_id) && warnings) {
        warnings->push_back(r.model_id + ": runs on machine " + m.key + " but not in the catalog; ignored");
        break;
      }
    }
  }
  if (probe_id.empty()) {
    ManifestFile file;
    std::string manifest_error;
    if (!LookupManifest(manifest, probe_weights, &file, &manifest_error)) return fail(manifest_error);
    probe_id = BaseName(config.probe_model);
    probe_entry_sha = file.sha256;
    probe_size = file.size;
  }

  // Probe RTF on every machine that ran the probe model.
  std::vector<ordered> probe_rtf;
  std::vector<const MachineData*> ordered_machines;
  for (const auto& m : config.machines) ordered_machines.push_back(&m);
  std::sort(ordered_machines.begin(), ordered_machines.end(),
            [](const MachineData* a, const MachineData* b) { return a->key < b->key; });
  for (const MachineData* m : ordered_machines) {
    MachineView view;
    std::string view_error;
    if (!BuildView(*m, config.device, effective_exclusions, &view, &view_error)) {
      if (warnings) warnings->push_back("machine " + m->key + ": no probe RTF (" + view_error + ")");
      continue;
    }
    const PooledModel* probe = nullptr;
    for (const auto& p : view.pooled) if (p.model_id == config.probe_model && p.status == "ok") probe = &p;
    std::string device, device_error;
    if (!probe || !DeviceOfModel(view.rows, config.probe_model, &device, &device_error)) {
      if (warnings) warnings->push_back("machine " + m->key + ": no probe RTF (" +
                                        (probe ? device_error : "probe model has no complete runs") + ")");
      continue;
    }
    probe_rtf.push_back({{"machine_key", m->key}, {"device", device}, {"rtf", Round(probe->rtf, 1e6)}});
  }
  if (probe_rtf.empty()) return fail("no machine has probe runs; the table needs at least one probe RTF");

  std::string newest_started, newest_run, tinto_version;
  std::vector<std::string> run_ids;
  for (const auto& m : config.machines) {
    for (const auto& r : m.records) {
      run_ids.push_back(r.run_id);
      if (r.started_utc.empty()) continue;
      if (std::make_pair(r.started_utc, r.run_id) > std::make_pair(newest_started, newest_run)) {
        newest_started = r.started_utc;
        newest_run = r.run_id;
        if (!r.tinto_version.empty()) tinto_version = r.tinto_version;
      }
    }
  }
  if (newest_started.empty()) return fail("records carry no start time; cannot date the table");
  if (tinto_version.empty()) return fail("the newest record carries no tinto version");
  std::sort(run_ids.begin(), run_ids.end());
  std::string joined;
  for (const auto& id : run_ids) joined += id + "\n";

  const auto by_id = [](const ordered& a, const ordered& b) { return a["id"].get<std::string>() < b["id"].get<std::string>(); };
  std::sort(eligible_entries.begin(), eligible_entries.end(), by_id);
  std::sort(ineligible_entries.begin(), ineligible_entries.end(), by_id);

  ordered probe = {{"id", probe_id}, {"sha256", probe_entry_sha}, {"file_size_bytes", probe_size},
                   {"clip_id", config.clip.id}, {"clip_license", config.clip.license},
                   {"clip_sha256", config.clip.sha256}, {"clip_size_bytes", config.clip.size_bytes}};
  if (!config.clip.url.empty()) probe["clip_url"] = config.clip.url;
  probe["rtf"] = probe_rtf;

  ordered machines = ordered::array();
  for (const MachineData* m : ordered_machines) {
    machines.push_back({{"machine_key", m->key}, {"cpu", m->hardware.cpu}, {"threads", m->hardware.threads},
                        {"ram_gb", m->hardware.ram_gb}, {"vram_mb", m->hardware.vram_mb}, {"accel", m->hardware.accel}});
  }
  ordered candidates = ordered::array();
  for (auto& c : eligible_entries) candidates.push_back(std::move(c));
  for (auto& c : ineligible_entries) candidates.push_back(std::move(c));

  ordered excluded = ordered::array();
  for (const ExclusionInfo& info : DescribeExclusions(ref.rows, config.exclusions)) {
    if (info.runs == 0 && warnings) warnings->push_back(info.model_id + ": excluded but has no runs on the reference machine");
    ordered item = {{"id", info.model_id}, {"reason", info.reason}, {"tiers", info.tiers},
                    {"pooled_wer", info.pooled_wer ? ordered(Round(*info.pooled_wer, 1e6)) : ordered(nullptr)}};
    excluded.push_back(item);
  }
  ordered doc = {{"schema_version", kBenchTableSchemaVersion}, {"generated", newest_started},
                 {"tinto_version", tinto_version}, {"provisional", ref.deciding.provisional},
                 {"deciding_tiers", ref.deciding.tiers}, {"deciding_label", ref.deciding.label},
                 {"selection_variant", config.variant},
                 {"excluded_models", excluded},
                 {"reference_machine", config.reference_machine}, {"machines", machines},
                 {"records", {{"count", run_ids.size()}, {"sha256", Sha256Hex(joined)}}},
                 {"probe", probe}, {"candidates", candidates}};
  *json_text = doc.dump(2) + "\n";
  return true;
}

Validation ValidateBenchTable(const std::string& text) {
  Validation v;
  BenchTable table;
  std::string error;
  if (!ParseBenchTable(text, table, error)) {
    v.errors.push_back(error);
    return v;
  }
  const nlohmann::json doc = nlohmann::json::parse(text);
  if (table.probe.clip_url.empty()) {
    v.warnings.push_back("probe.clip_url is absent: calibration cannot download the clip and needs --clip "
                         "(TODO: host the calibration clip and record its URL)");
  }
  if (doc.value("provisional", false)) {
    v.warnings.push_back("table is provisional (" + doc.value("deciding_label", std::string("deciding tiers incomplete")) + ")");
  } else if (!doc.contains("provisional")) {
    v.warnings.push_back("table does not say whether it is provisional");
  }
  if (table.probe.rtf.empty()) v.warnings.push_back("probe.rtf is empty: calibration cannot predict speeds");
  std::set<std::string> probe_devices;
  for (const auto& r : table.probe.rtf) {
    probe_devices.insert(r.device);
    if (r.rtf <= 0) v.errors.push_back("probe.rtf entry for " + r.machine_key + " is not positive");
  }
  int transcription = 0, diarization = 0;
  std::set<std::string> devices;
  for (const auto& c : table.candidates) {
    if (!c.eligible) continue;
    (c.kind == CandidateKind::kTranscription ? transcription : diarization)++;
    devices.insert(c.device);
    if (c.reference_rtf <= 0) v.errors.push_back(c.id + ": reference_rtf is not positive");
    if (c.kind == CandidateKind::kTranscription && (c.error_rate <= 0 || c.error_rate > 2)) {
      v.errors.push_back(c.id + ": wer " + std::to_string(c.error_rate) + " is outside (0, 2]");
    }
  }
  for (const auto& d : devices) {
    if (!probe_devices.count(d)) v.warnings.push_back("candidates run on " + d + " but probe.rtf has no " + d + " entry");
  }
  if (transcription == 0) v.warnings.push_back("no eligible transcription candidate: the built-in default decides");
  if (diarization == 0) v.warnings.push_back("no eligible diarization candidate: the built-in default decides");
  bool probe_listed = false;
  for (const auto& c : table.candidates) if (c.eligible && c.id == table.probe.id) probe_listed = true;
  if (!probe_listed) v.warnings.push_back("probe model '" + table.probe.id + "' is not an eligible candidate");
  return v;
}

}  // namespace tinto::bench
