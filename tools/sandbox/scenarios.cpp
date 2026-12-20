#include "scenarios.hpp"

#include <chrono>
#include <ostream>
#include <thread>

#include "tinto/app/audio_import.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/wait.h>

#include <csignal>
#endif

namespace tinto::sandbox {

namespace {

using tinto::app::App;
using tinto::app::ImportRequest;
using tinto::app::StageRequest;
using tinto::app::StageView;
using tinto::app::StopRequest;
using Stage = tinto::app::Stage;

constexpr auto kWait = std::chrono::seconds(30);

bool KillProcess(std::int32_t pid) {
#ifdef _WIN32
  HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
  if (process == nullptr) return false;
  const bool ok = TerminateProcess(process, 1) != 0;
  CloseHandle(process);
  return ok;
#else
  if (kill(static_cast<pid_t>(pid), SIGKILL) != 0) return false;
  // The worker is this process's child: reap it, or it stays a zombie that still looks alive.
  for (int attempt = 0; attempt < 100; ++attempt) {
    if (waitpid(static_cast<pid_t>(pid), nullptr, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return true;
#endif
}

class Scenario {
 public:
  Scenario(App& app, std::ostream& out) : app_(app), out_(out) {}

  // Waits until the transcribe stage satisfies `done`, reporting a timeout as a failure.
  template <typename Done>
  bool WaitFor(const std::string& what, Done done) {
    const auto deadline = std::chrono::steady_clock::now() + kWait;
    while (std::chrono::steady_clock::now() < deadline) {
      const auto status = app_.Status({job_});
      if (status.outcome.ok() && done(status.job.stage(Stage::kTranscribe))) {
        out_ << "ok: " << what << "\n";
        return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    out_ << "FAILED: timed out waiting for " << what << "\n";
    return false;
  }

  bool Check(bool condition, const std::string& what) {
    out_ << (condition ? "ok: " : "FAILED: ") << what << "\n";
    return condition;
  }

  bool Prepare(const std::string& wav) {
    ImportRequest import;
    import.wav = wav;
    const auto made = tinto::app::ImportAudio(import);
    if (!made.outcome.ok()) {
      out_ << "FAILED: " << made.outcome.message << "\n";
      return false;
    }
    job_ = made.job_id;
    out_ << "job " << job_ << " (" << made.seconds << " s)\n";
    return true;
  }

  bool StartTranscribe() {
    StageRequest request;
    request.job_id = job_;
    request.stage = Stage::kTranscribe;
    const auto started = app_.StartStage(request);
    if (!Check(started.outcome.ok(), "transcribe worker launched")) {
      out_ << started.outcome.message << "\n";
      return false;
    }
    return WaitFor("transcribe running", [](const StageView& s) { return s.state == "running" && s.pid > 0 && !s.interrupted; });
  }

  bool ResumeAndFinish() {
    StageRequest request;
    request.job_id = job_;
    request.stage = Stage::kTranscribe;
    const auto resumed = app_.ResumeStage(request);
    if (!Check(resumed.outcome.ok(), "transcribe resumed")) {
      out_ << resumed.outcome.message << "\n";
      return false;
    }
    return WaitFor("transcribe complete", [](const StageView& s) { return s.state == "complete"; });
  }

  bool StopResume() {
    if (!StartTranscribe()) return false;
    StopRequest stop;
    stop.job_id = job_;
    stop.stage = Stage::kTranscribe;
    const auto stopped = app_.StopStage(stop);
    if (!Check(stopped.outcome.ok() && stopped.state == "paused", "transcribe stopped as paused")) {
      return false;
    }
    if (!WaitFor("worker gone", [](const StageView& s) { return s.state == "paused" && s.pid == 0; })) {
      return false;
    }
    return ResumeAndFinish();
  }

  bool Crash() {
    if (!StartTranscribe()) return false;
    const auto before = app_.Status({job_}).job;
    if (!Check(KillProcess(before.stage(Stage::kTranscribe).pid), "worker killed")) return false;
    if (!WaitFor("transcribe reported interrupted",
                 [](const StageView& s) { return s.interrupted && s.state == "failed"; })) {
      return false;
    }
    const auto after = app_.Status({job_}).job;
    if (!Check(after.stage(Stage::kRecord).state == before.stage(Stage::kRecord).state &&
                   after.stage(Stage::kDiarize).state == before.stage(Stage::kDiarize).state,
               "other stages untouched by the crash")) {
      return false;
    }
    return ResumeAndFinish();
  }

 private:
  App& app_;
  std::ostream& out_;
  std::string job_;
};

}  // namespace

int RunScenario(App& app, const std::vector<std::string>& args, std::ostream& out) {
  if (args.size() != 2 || (args[0] != "stop-resume" && args[0] != "crash")) {
    out << "usage: tinto-sandbox scenario stop-resume|crash <wav>\n";
    return 2;
  }
  Scenario scenario(app, out);
  if (!scenario.Prepare(args[1])) return 1;
  const bool ok = args[0] == "crash" ? scenario.Crash() : scenario.StopResume();
  out << (ok ? "scenario " + args[0] + ": passed\n" : "scenario " + args[0] + ": FAILED\n");
  return ok ? 0 : 1;
}

}  // namespace tinto::sandbox
