// jobs, status, rename, start, resume, stop and align: argv in, text out.
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <string>

#include "cli.hpp"
#include "tinto/app/serialization.hpp"

namespace tinto::cli {

namespace {

using tinto::app::Stage;
using tinto::app::StageView;

std::string Percent(double percent, int decimals) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%.*f%%", decimals, percent);
  return buf;
}

std::string Cell(const StageView& v, Stage stage) {
  std::string text = v.state;
  if (v.interrupted) text += " (interrupted)";
  if (stage != Stage::kRecord && v.state != "pending") text += " " + Percent(v.percent, 0);
  return text;
}

// ---- Option parsing for start / resume / stop ----------------------------------

struct StageArgs {
  tinto::app::StageRequest request;
  bool has_stage = false;
  bool any_stage_option = false;  // an option other than --stage and --foreground was used
};

bool PositiveInt(const std::string& text, int& out) {
  const auto* end = text.data() + text.size();
  const auto r = std::from_chars(text.data(), end, out);
  return r.ec == std::errc{} && r.ptr == end && out >= 1;
}

bool ParseStageArgs(const std::vector<std::string>& args, StageArgs& out, std::string& error) {
  auto& req = out.request;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    auto value = [&](std::string& dst) {
      if (i + 1 >= args.size()) {
        error = "missing value for " + a;
        return false;
      }
      dst = args[++i];
      return true;
    };
    std::string text;
    if (a == "--stage") {
      if (!value(text)) return false;
      const auto stage = tinto::app::ParseStage(text);
      if (!stage) {
        error = "unknown stage '" + text + "' (use record, transcribe or diarize)";
        return false;
      }
      req.stage = *stage;
      out.has_stage = true;
    } else if (a == "-f" || a == "--foreground") {
      req.foreground = true;
    } else if (a == "--pending-only") {
      req.pending_only = true;
      out.any_stage_option = true;
    } else if (a == "--model") {
      if (!value(text)) return false;
      req.model = text;
      out.any_stage_option = true;
    } else if (a == "--lang") {
      if (!value(text)) return false;
      req.lang = text;
      out.any_stage_option = true;
    } else if (a == "--threads") {
      if (!value(text)) return false;
      int n = 0;
      if (!PositiveInt(text, n)) {
        error = "--threads must be a positive integer";
        return false;
      }
      req.threads = n;
      out.any_stage_option = true;
    } else if (a == "--speakers") {
      if (!value(text)) return false;
      int n = 0;
      if (!PositiveInt(text, n)) {
        error = "--speakers must be a positive integer";
        return false;
      }
      req.speakers = n;
      out.any_stage_option = true;
    } else if (a == "-s" || a == "--source") {
      if (!value(text)) return false;
      req.source = text;
      out.any_stage_option = true;
    } else if (a == "-d" || a == "--device") {
      if (!value(text)) return false;
      req.device = text;
      out.any_stage_option = true;
    } else if (!a.empty() && a[0] == '-') {
      error = "unknown option: " + a;
      return false;
    } else if (req.job_id.empty()) {
      req.job_id = a;
    } else {
      error = "unexpected argument: " + a;
      return false;
    }
  }
  if (req.job_id.empty()) {
    error = "missing job ID";
    return false;
  }
  if (!out.has_stage) {
    error = "missing --stage (record, transcribe or diarize)";
    return false;
  }
  return true;
}

int StartOrResume(tinto::app::App& app, const std::string& verb,
                  const std::vector<std::string>& raw, bool json) {
  StageArgs args;
  std::string error;
  if (!ParseStageArgs(raw, args, error)) {
    std::cerr << verb << ": " << error << "\n";
    return 2;
  }
  tinto::app::Progress progress;
  if (!json) {
    progress.job_created = [](const std::string& id) {
      std::cout << "record: job " << id << "\n" << std::flush;
    };
  }
  const auto result = verb == "start" ? app.StartStage(args.request, progress)
                                      : app.ResumeStage(args.request, progress);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  const std::string stage_name = tinto::app::ToString(args.request.stage);
  PrintLaunch(args.request.stage == Stage::kRecord ? "record" : verb + " " + stage_name,
              result.launch, result.worker_pid, result.log_path);
  if (result.ran) {
    std::cout << stage_name << ": job " << result.job_id << " " << result.state
              << " run=" << result.run_id;
    if (args.request.stage == Stage::kTranscribe) {
      std::cout << " progress=" << Percent(result.percent, 1);
      if (!result.backend.empty()) std::cout << " backend=" << result.backend;
    }
    std::cout << "\n";
  }
  if (result.recorded) std::cout << "record: shutting down\n";
  return Finish(result.outcome);
}

}  // namespace

int Jobs(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  if (!args.empty()) {
    std::cerr << "jobs: unexpected argument; see 'tinto help jobs'\n";
    return 2;
  }
  const auto result = app.ListJobs();
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return 0;
  }
  if (result.jobs.empty()) {
    std::cout << "jobs: no jobs\n";
    return 0;
  }
  std::vector<std::vector<std::string>> rows = {{"ID", "CREATED", "RECORD", "TRANSCRIBE", "DIARIZE"}};
  // The name column appears only when some job has one. It is last so that no padding
  // depends on the display width of Unicode text.
  const bool named = std::any_of(result.jobs.begin(), result.jobs.end(),
                                 [](const auto& job) { return !job.name.empty(); });
  if (named) rows[0].push_back("NAME");
  for (const auto& job : result.jobs) {
    if (!job.valid) {
      rows.push_back({job.id, "?", "invalid job.json", "", ""});
      continue;
    }
    rows.push_back({job.id, job.created_local.empty() ? job.created : job.created_local,
                    Cell(job.stage(Stage::kRecord), Stage::kRecord) +
                        (job.audio_deleted ? ", audio deleted" : ""),
                    Cell(job.stage(Stage::kTranscribe), Stage::kTranscribe),
                    Cell(job.stage(Stage::kDiarize), Stage::kDiarize)});
    if (!job.name.empty()) rows.back().push_back(job.name);
  }
  std::vector<std::size_t> width(5, 0);
  for (const auto& row : rows) {
    for (std::size_t i = 0; i < 5; ++i) width[i] = std::max(width[i], row[i].size());
  }
  for (const auto& row : rows) {
    std::string line;
    for (std::size_t i = 0; i < row.size(); ++i) {
      line += row[i];
      if (i + 1 < row.size()) line += std::string(width[i] - row[i].size() + 2, ' ');
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    std::cout << line << "\n";
  }
  return 0;
}

int Status(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  if (args.size() != 1 || args[0].rfind("-", 0) == 0) {
    std::cerr << "status: expected one job ID; see 'tinto help status'\n";
    return 2;
  }
  const auto result = app.Status({args[0]});
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  const auto& job = result.job;
  char seconds[32];
  std::snprintf(seconds, sizeof seconds, "%.1f", result.committed_seconds);
  std::cout << "job " << job.id << "\n";
  if (!job.name.empty()) std::cout << "  name      : " << job.name << "\n";
  std::cout << "  created   : " << (job.created_local.empty() ? job.created : job.created_local) << "\n"
            << "  audio     : " << seconds << " s of speech committed"
            << (job.audio_deleted ? " (audio deleted, not playable)" : "") << "\n";
  for (const Stage stage : tinto::app::kAllStages) {
    const auto& v = job.stage(stage);
    std::string name = tinto::app::ToString(stage);
    name.resize(10, ' ');
    std::cout << "  " << name << ": " << v.state;
    if (stage != Stage::kRecord || v.state == "complete") {
      std::cout << " " << Percent(v.percent, 1);
    }
    if (v.pid > 0) std::cout << " (PID " << v.pid << ")";
    if (!v.model.empty()) std::cout << " model=" << v.model;
    if (!v.backend.empty()) std::cout << " backend=" << v.backend;
    if (!v.error.empty()) std::cout << " - " << v.error;
    if ((v.state == "failed" || v.state == "paused") && stage != Stage::kRecord) {
      std::cout << " (resume: tinto resume " << job.id << " --stage "
                << tinto::app::ToString(stage) << ")";
    }
    std::cout << "\n";
  }
  return 0;
}

int Rename(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  tinto::app::RenameRequest request;
  bool has_name = false;
  std::string error;
  for (std::size_t i = 0; i < args.size() && error.empty(); ++i) {
    const std::string& a = args[i];
    if (a == "--name") {
      if (i + 1 >= args.size()) {
        error = "missing value for " + a;
      } else {
        request.name = args[++i];
        has_name = true;
      }
    } else if (!a.empty() && a[0] == '-') {
      error = "unknown option: " + a;
    } else if (request.job_id.empty()) {
      request.job_id = a;
    } else {
      error = "unexpected argument: " + a;
    }
  }
  if (error.empty() && request.job_id.empty()) error = "missing job ID";
  if (error.empty() && !has_name) error = "missing --name";
  if (!error.empty()) {
    std::cerr << "rename: " << error << "\n";
    return 2;
  }
  const auto result = app.Rename(request);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  std::cout << "rename: job " << result.job_id << " is now named \"" << result.name << "\"\n";
  return 0;
}

int Start(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  return StartOrResume(app, "start", args, json);
}

int Resume(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  return StartOrResume(app, "resume", args, json);
}

int Stop(tinto::app::App& app, const std::vector<std::string>& raw, bool json) {
  StageArgs args;
  std::string error;
  if (!ParseStageArgs(raw, args, error)) {
    std::cerr << "stop: " << error << "\n";
    return 2;
  }
  if (args.any_stage_option || args.request.foreground) {
    std::cerr << "stop: only a job ID and --stage are accepted\n";
    return 2;
  }
  const auto result = app.StopStage({args.request.job_id, args.request.stage});
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  std::cout << "stop: " << tinto::app::ToString(args.request.stage) << " of job "
            << args.request.job_id << " stopped (state: " << result.state << ")\n";
  return 0;
}

int Align(tinto::app::App& app, const std::vector<std::string>& args, bool json) {
  tinto::app::AlignRequest request;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "--transcribe-run" || a == "--diarize-run") {
      if (i + 1 >= args.size()) {
        std::cerr << "align: missing value for " << a << "\n";
        return 2;
      }
      (a == "--transcribe-run" ? request.transcribe_run : request.diarize_run) = args[++i];
    } else if (!a.empty() && a[0] == '-') {
      std::cerr << "align: unknown option: " << a << "\n";
      return 2;
    } else if (request.job_id.empty()) {
      request.job_id = a;
    } else {
      std::cerr << "align: unexpected argument: " << a << "\n";
      return 2;
    }
  }
  if (request.job_id.empty()) {
    std::cerr << "align: missing job ID\n";
    return 2;
  }
  const auto result = app.Align(request);
  if (json) {
    std::cout << tinto::app::ToJson(result) << "\n";
    return Finish(result.outcome);
  }
  if (!result.outcome.ok()) return Finish(result.outcome);
  std::cout << "align: job " << result.job_id << ": " << result.speakers << " speaker(s), "
            << result.labeled_segments << " labeled segment(s)"
            << (result.changed ? "" : " (already up to date)") << "\n"
            << "align: " << result.aligned_path << "\n";
  return 0;
}

}  // namespace tinto::cli
