// tinto-sandbox: the tinto command line and a few extra commands, wired to stand-ins through
// the app/ layer so everything runs on audio files with no audio device and no sound.
// Never part of a release. See README.md.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "cli.hpp"
#include "fake_models.hpp"
#include "scenarios.hpp"
#include "tinto/app/audio_import.hpp"
#include "tinto/app/file_source.hpp"
#include "tinto/app/real_services.hpp"

namespace {

using tinto::app::App;

// Settings travel to the detached stage workers (re-runs of this executable) in the
// environment, so every process of a run builds the same services.
constexpr const char* kModelsEnv = "TINTO_SANDBOX_MODELS";  // fake (default) or real
constexpr const char* kDelayEnv = "TINTO_SANDBOX_DELAY_MS";
constexpr const char* kSourceEnv = "TINTO_SANDBOX_SOURCE";  // WAV the record stage replays

std::string GetEnv(const char* name) {
  const char* value = std::getenv(name);
  return value ? value : "";
}

void SetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path SelfPath(const char* argv0) {
  std::error_code ec;
#ifdef _WIN32
  std::wstring buffer(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (length > 0 && length < buffer.size()) return std::filesystem::path(buffer.substr(0, length));
#else
  const auto link = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec) return link;
#endif
  return std::filesystem::absolute(argv0, ec);
}

// The sandbox never opens a microphone or a loopback device.
class NoDeviceRecorder : public tinto::app::IRecordBackend {
 public:
  bool Check(std::string& error) override {
    error = "the sandbox has no audio device; use 'tinto-sandbox record-from-file <wav>'";
    return false;
  }
  bool Run(const tinto::app::RecordRun&, std::string& error) override {
    return Check(error) && false;
  }
};

tinto::app::Services MakeServices(const char* argv0) {
  const std::string models_kind = GetEnv(kModelsEnv);
  std::shared_ptr<tinto::app::IModelFactory> models;
  if (models_kind == "real") {
    models = tinto::app::MakeRealServices().models;
  } else {
    const std::string delay = GetEnv(kDelayEnv);
    models = tinto::sandbox::MakeFakeModels(
        std::chrono::milliseconds(delay.empty() ? 0 : std::atoi(delay.c_str())));
  }
  tinto::app::Services services;
  const std::string source = GetEnv(kSourceEnv);
  if (!source.empty()) {
    tinto::app::FileSourceOptions options;
    options.wav = source;
    services = tinto::app::MakeFileSourceServices(models, options);
  } else {
    services.models = models;
    services.recorder = std::make_shared<NoDeviceRecorder>();
  }
  services.worker_executable = SelfPath(argv0);
  return services;
}

int Usage(const std::string& message) {
  std::cerr << message << "\n"
            << "Usage: tinto-sandbox [--models fake|real] [--delay-ms N] <command>\n"
            << "  record-from-file <wav>   record a WAV through the real record stage (VAD gate,\n"
            << "                           time map, audio.wav); prints the job ID\n"
            << "  make-job <wav> [--pending]  build a job from a WAV with no recording\n"
            << "  scenario stop-resume|crash <wav>\n"
            << "  <any tinto command>      status, start, stop, resume, align, jobs, ...\n"
            << "See tools/sandbox/README.md.\n";
  return 2;
}

int RecordFromFile(const char* argv0, const std::vector<std::string>& args) {
  if (args.size() != 1) return Usage("record-from-file: expected one WAV file");
  SetEnv(kSourceEnv, args[0]);
  tinto::app::App app(MakeServices(argv0));
  tinto::app::RecordRequest request;
  request.foreground = true;
  tinto::app::Progress progress;
  progress.job_created = [](const std::string& id) { std::cout << id << std::endl; };
  const auto result = app.Record(request, progress);
  if (!result.outcome.ok()) {
    std::cerr << result.outcome.message << "\n";
    return result.outcome.kind == tinto::app::ErrorKind::kUsage ? 2 : 1;
  }
  return 0;
}

int MakeJob(const std::vector<std::string>& args) {
  tinto::app::ImportRequest request;
  for (const auto& arg : args) {
    if (arg == "--pending") {
      request.complete = false;
    } else if (request.wav.empty()) {
      request.wav = arg;
    } else {
      return Usage("make-job: unexpected argument '" + arg + "'");
    }
  }
  if (request.wav.empty()) return Usage("make-job: expected a WAV file");
  const auto result = tinto::app::ImportAudio(request);
  if (!result.outcome.ok()) {
    std::cerr << result.outcome.message << "\n";
    return 1;
  }
  std::cout << result.job_id << std::endl;
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  std::vector<std::string> args(argv + 1, argv + argc);

  // Sandbox options come first; each travels to the workers through the environment.
  while (!args.empty() && args.front().rfind("--", 0) == 0) {
    const std::string option = args.front();
    const char* env = option == "--models"     ? kModelsEnv
                      : option == "--delay-ms" ? kDelayEnv
                                               : nullptr;
    if (env == nullptr) break;  // a tinto option (for example --help): the CLI reports it
    if (args.size() < 2) return Usage(option + " needs a value");
    if (option == "--models" && args[1] != "fake" && args[1] != "real") {
      return Usage("--models must be fake or real");
    }
    SetEnv(env, args[1]);
    args.erase(args.begin(), args.begin() + 2);
  }
  if (args.empty()) return Usage("tinto-sandbox: missing command");

  const std::string command = args.front();
  const std::vector<std::string> rest(args.begin() + 1, args.end());
  if (command == "record-from-file") return RecordFromFile(argv[0], rest);
  if (command == "make-job") return MakeJob(rest);
  if (command == "scenario") {
    if (GetEnv(kDelayEnv).empty()) SetEnv(kDelayEnv, "300");  // slow enough to stop or kill
    tinto::app::App app(MakeServices(argv[0]));
    return tinto::sandbox::RunScenario(app, rest, std::cout);
  }
  tinto::app::App app(MakeServices(argv[0]));
  return tinto::cli::Run(args, app);
}
