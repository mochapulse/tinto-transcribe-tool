#include "help.hpp"

#include <ostream>
#include <string_view>

#include "tinto/app/types.hpp"

namespace {

constexpr const char* kExitCodes =
    "Exit codes: 0 success, 1 the operation failed (unknown job, stage in the wrong\n"
    "state, runtime error), 2 usage error (bad option or missing argument).\n";

constexpr const char* kJsonNote =
    "\n--json prints the result as one line of JSON (the same document 'tinto serve' returns;\n"
    "see docs/serve-protocol.md) instead of text. The exit code does not change.\n";

bool HasJsonOption(std::string_view command) {
  for (const char* name : {"init", "calibrate", "record", "jobs", "status", "start", "resume",
                           "stop", "align", "health", "doctor", "rename", "delete",
                           "restore"}) {
    if (command == name) return true;
  }
  return false;
}

}  // namespace

int PrintHelp(std::ostream& out, std::string_view command) {
  if (command.empty()) {
    out << "tinto " << tinto::app::Version() << " — local meeting recording and transcription\n\n"
        << "Usage: tinto <command> [options]\n\n"
        << "Every recording is a job with three independent stages: record, transcribe and\n"
        << "diarize. Each stage runs as its own background process and can be started,\n"
        << "stopped and resumed on its own. Quality comes first: stages take as long as\n"
        << "they need and run when you decide.\n\n"
        << "Commands:\n"
        << "  init      Profile this machine, pick its models and download them\n"
        << "  calibrate Re-measure this machine's speed and update the model pick\n"
        << "  record    Record speech into a new job and print its ID\n"
        << "  jobs      List all jobs with the state and percent of every stage\n"
        << "  status    Show one job in detail\n"
        << "  rename    Set or change the name of a job\n"
        << "  delete    Move a job, its transcripts or its audio to the trash\n"
        << "  restore   Bring deleted data back from the trash\n"
        << "  start     Start a stage of a job (record, transcribe or diarize)\n"
        << "  stop      Stop one stage of a job; its progress is kept\n"
        << "  resume    Continue a paused, failed or interrupted stage\n"
        << "  align     Merge speaker turns into a job's transcript\n"
        << "  update    Install the latest release of tinto (also: upgrade, -u)\n"
        << "  health    Check the profile, model cache, and audio availability\n"
        << "  doctor    Show diagnostics and verify every model checksum\n"
        << "  serve     Serve the commands as JSON-RPC over stdin/stdout (for the UI)\n"
        << "  help      Show help for a command\n\n"
        << "Commands that produce a result accept --json to print it as JSON.\n\n"
        << "  -h, --help     Show help\n"
        << "  -v, --version  Show version (-V also works)\n\n"
        << "Examples:\n"
        << "  tinto init\n"
        << "  tinto record                                  # prints the job ID\n"
        << "  tinto start <id> --stage transcribe           # may run while still recording\n"
        << "  tinto stop <id> --stage record                # finish the recording\n"
        << "  tinto start <id> --stage diarize\n"
        << "  tinto align <id>\n"
        << "  tinto jobs\n\n"
        << kExitCodes
        << "Deleted data is kept 15 days under trash/; every command purges what is older.\n"
        << "Data lives in ~/.tinto unless TINTO_HOME is set. Run 'tinto help <command>'.\n";
  } else if (command == "init") {
    out << "Usage: tinto init [-n|--skip-models] [--lazy] [--verify] [--clip <wav>]\n       tinto init --cuda\n\n"
        << "Write the machine profile and set up the models. The profile holds one transcription\n"
        << "model and one diarization model for this machine. Init calibrates (see 'tinto help\n"
        << "calibrate'): it downloads only the small probe model, measures this machine's speed\n"
        << "and downloads only the winning model, plus the VAD and diarization models. Without\n"
        << "network, or on any failure, it uses the built-in default pick and says so.\n"
        << "A terminal menu offers the optional CUDA download when compatible.\n"
        << "  --cuda             Install only the CUDA add-on (no profile or model changes)\n"
        << "  -n, --skip-models  Write the profile without calibrating or downloading models\n"
        << "  --lazy             Pick the model but do not download it now\n"
        << "  --verify           Measure the winner's real speed; fall back if far off\n"
        << "  --clip <wav>       Use a local calibration clip (mono 16 kHz WAV)\n"
        << "  -h, --help         Show this help\n\n"
        << "Example: tinto init -n  # prepare directories on an offline machine\n";
  } else if (command == "calibrate") {
    out << "Usage: tinto calibrate [--lazy] [--verify] [--clip <wav>]\n\n"
        << "Re-run the model selection on this machine and update the profile. Quality comes from\n"
        << "bench-table.json; calibration measures speed only: it downloads the probe model and a\n"
        << "short clip, times the probe, predicts each finalist's speed (separately for CPU and\n"
        << "GPU candidates), picks the fastest finalist within 5% of the best word error rate\n"
        << "and downloads only that model (resumable, sha256-checked). The profile records the\n"
        << "decision source: calibration, bench-table (one finalist, no probe needed) or builtin\n"
        << "(no network, no table or a failure: the built-in default pick).\n"
        << "  --lazy             Pick the model but do not download it now\n"
        << "  --verify           Measure the winner's real speed; if it is more than 2x slower\n"
        << "                     than predicted, try the next finalist\n"
        << "  --clip <wav>       Use a local calibration clip (mono 16 kHz WAV)\n"
        << "  -h, --help         Show this help\n";
  } else if (command == "record") {
    out << "Usage: tinto record [options]\n\n"
        << "Create a job, print its ID and record speech into it. Silence is dropped by the\n"
        << "speech gate: audio.wav holds speech only and timemap.json maps every chunk to\n"
        << "its wall-clock time. Stage commands can run independently.\n\n"
        << "  --process            Transcribe during capture and start diarization when both\n"
        << "                       recording and transcription are complete.\n"
        << "  --name NAME          Display name of the job; see 'tinto help rename'.\n"
        << "                       Default: Untitled_<n>, with a number never used before.\n"
        << "  -f, --foreground     Stay in this console. Ctrl+C stops capture and finishes.\n"
        << "  -s, --source SOURCE  input, system, or both. Default: available safe sources.\n"
        << "  -d, --device NAME    Choose a microphone by part of its name.\n"
        << "                       Records only that input unless used with --source both.\n"
        << "  -h, --help           Show this help\n\n"
        << "Without -f, record runs in the background. Finish it with\n"
        << "'tinto stop <id> --stage record'. Only one recording can run at a time.\n"
        << "On Windows, a recording also starts the tinto notification-area icon (tinto-tray)\n"
        << "when it is installed next to tinto and not already running.\n"
        << "Recording needs the VAD model downloaded by 'tinto init'.\n"
        << "The legacy options --mode, --quality, --lang, --threads, --out and --diarize\n"
        << "were removed.\n\n"
        << kExitCodes << "\n"
        << "Examples:\n"
        << "  tinto record -f -d \"Microphone Array\"\n"
        << "  tinto record -s both\n";
  } else if (command == "jobs") {
    out << "Usage: tinto jobs\n\n"
        << "List every job, oldest first, with its creation time and the state of each\n"
        << "stage: pending, running, paused, complete or failed, plus the percent for\n"
        << "transcribe and diarize. A stage that job.json calls running but whose worker\n"
        << "process is gone is shown as 'failed (interrupted)'; resume it with\n"
        << "'tinto resume <id> --stage <stage>'. A NAME column is added when a job has a name.\n\n"
        << kExitCodes;
  } else if (command == "status") {
    out << "Usage: tinto status <id>\n\n"
        << "Show one job: name (when set), creation time, committed speech, and for every\n"
        << "stage its state, percent, worker PID while running, model used and last error.\n"
        << "Interrupted workers are reported as failed, with the command that resumes them.\n\n"
        << kExitCodes;
  } else if (command == "rename") {
    out << "Usage: tinto rename <id> --name NAME\n\n"
        << "Set or change the display name of a job, at any time, also while its stages run.\n"
        << "The name is shown by 'jobs' and 'status'. It never replaces the job ID: the ID,\n"
        << "the directory, the audio, the transcripts and the stage state do not change.\n"
        << "A name is plain UTF-8 text of at most 120 characters (Unicode code points), not\n"
        << "blank and without control characters. 'tinto record --name NAME' names a job\n"
        << "when it is created.\n\n"
        << kExitCodes << "\n"
        << "Example: tinto rename <id> --name \"Project meeting\"\n";
  } else if (command == "delete") {
    out << "Usage: tinto delete <id> [transcript|audio]\n\n"
        << "Move data of a job to the trash (<data directory>/trash/), without asking.\n\n"
        << "  tinto delete <id>             the whole job\n"
        << "  tinto delete <id> transcript  every transcript run and aligned transcript; the\n"
        << "                                audio and the diarization stay, and the transcribe\n"
        << "                                stage is pending again\n"
        << "  tinto delete <id> audio       audio.wav; transcripts and the rest stay. Stages that\n"
        << "                                need the audio then fail until it is restored.\n\n"
        << "It is refused while a worker of the job is running; stop it first. 'tinto restore'\n"
        << "brings the data back for 15 days. After that the next tinto command removes it for\n"
        << "good. Nothing is removed while no command runs.\n\n"
        << kExitCodes;
  } else if (command == "restore") {
    out << "Usage: tinto restore <id> [transcript|audio]\n\n"
        << "Bring back the newest deletion of a job, or its newest deleted transcript or audio.\n"
        << "After deleting the audio and then the job, restore the job first, then the audio.\n"
        << "It is refused, changing nothing, when it would overwrite existing data (for example\n"
        << "a newer transcript) or while a worker of the job is running. See 'tinto help delete'.\n\n"
        << kExitCodes;
  } else if (command == "start" || command == "resume") {
    const bool start = command == "start";
    out << "Usage: tinto " << command << " <id> --stage record|transcribe|diarize [options]\n\n"
        << (start ? "Start a stage of a job in its own background process. A pending stage starts;\n"
                    "a complete transcribe or diarize stage is run again as a new, versioned run\n"
                    "(the previous run is never modified). A paused, failed or interrupted stage\n"
                    "must be resumed instead.\n\n"
                  : "Continue a paused, failed or interrupted stage from its checkpoint, without\n"
                    "redoing finished work. The record stage cannot be resumed.\n\n")
        << "Stages:\n"
        << "  record      Record into a pending job (start only; normally 'tinto record').\n"
        << "  transcribe  Transcribe audio.wav at its own pace, never past the recorded\n"
        << "              audio; may run while the recording continues.\n"
        << "  diarize     Label speakers from audio.wav, without waiting for the transcript.\n"
        << "              Merge the labels into the transcript with 'tinto align'.\n\n"
        << "Options:\n"
        << "  --stage STAGE     Required: record, transcribe or diarize.\n"
        << "  -f, --foreground  Run in this console instead of the background.\n"
        << "  --model MODEL     transcribe: a ggml file or a model name (base, small, medium,\n"
        << "                    turbo). Default: the transcription model in the profile,\n"
        << "                    which 'tinto init' picks for this machine. The model used\n"
        << "                    is recorded in the job.\n"
        << "  --lang CODE       transcribe: language code, e.g. es or en.\n"
        << "  --threads N       transcribe, diarize: CPU threads.\n"
        << "  --speakers N      diarize: known speaker count (default: automatic).\n"
        << "  -s, --source, -d, --device   record only; see 'tinto help record'.\n\n"
        << "Each run records its inputs under <job>/transcribe/<run>/ or <job>/diarize/<run>/.\n"
        << "The worker's log is ~/.tinto/logs/<id>-<stage>.log.\n\n"
        << kExitCodes << "\n"
        << "Example: tinto " << command << " <id> --stage transcribe --model medium\n";
  } else if (command == "stop") {
    out << "Usage: tinto stop <id> --stage record|transcribe|diarize\n\n"
        << "Ask the worker of that stage, and only that worker, to stop, and wait for it.\n"
        << "Transcribe and diarize pause and keep a checkpoint ('tinto resume' continues);\n"
        << "stopping record finishes the recording, which becomes complete. The other\n"
        << "stages of the job and other jobs are not touched.\n\n"
        << kExitCodes;
  } else if (command == "align") {
    out << "Usage: tinto align <id> [--transcribe-run RUN] [--diarize-run RUN]\n\n"
        << "Merge the speaker turns of a diarize run into a transcript run of the job and\n"
        << "write <job>/diarize/<run>/aligned.md. This is a separate, cheap step: it never\n"
        << "runs a model and can be repeated when the transcript changes. By default it\n"
        << "uses the latest transcribe and diarize runs. It does nothing when the result\n"
        << "is already up to date.\n\n"
        << kExitCodes;
  } else if (command == "serve") {
    out << "Usage: tinto serve\n\n"
        << "Run the commands for a UI or another program: line-delimited JSON-RPC 2.0 on\n"
        << "stdin and stdout, one request per line and one response per line. There is no\n"
        << "network port and no resident daemon: the server exits when stdin closes and never\n"
        << "stops running stage workers (they are separate tinto processes). Methods: jobs,\n"
        << "status, rename, delete, restore, start, resume, stop, align, record, calibrate, health,\n"
        << "protocol_version.\n"
        << "Results are the documents the commands print with --json. A client built for\n"
        << "another tinto version gets a version_mismatch error from protocol_version.\n"
        << "Protocol: docs/serve-protocol.md.\n";
  } else if (command == "update" || command == "upgrade" || command == "-u") {
    out << "Usage: tinto " << command << "\n\n"
        << "Run the published installer to replace this installation with the latest release, if it is\n"
        << "newer. Data under ~/.tinto is kept. It needs a network connection, and it is refused while\n"
        << "tinto is recording or working. On Windows quit the tray first; the installer continues\n"
        << "after this command returns, so its result is printed below the prompt.\n";
  } else if (command == "health" || command == "doctor" || command == "help") {
    out << "Usage: tinto " << command << (command == "help" ? " [command]" : " [-h|--help]")
        << "\n\n";
    if (command == "health") out << "Check the profile and model sizes without opening an audio stream.\n"
        << "With a profile, the models checked are the VAD, the diarization models and the profile's\n"
        << "transcription model; a model not downloaded yet ('tinto calibrate --lazy') is reported as\n"
        << "pending, a file with the wrong size or checksum as a failure.\n";
    if (command == "doctor") out << "Show paths, audio endpoints, and SHA-256 verification for every model.\n";
    if (command == "help") out << "Example: tinto help record\n";
  } else {
    out << "tinto: unknown command '" << command << "'\n";
    return 2;
  }
  if (HasJsonOption(command)) out << kJsonNote;
  return 0;
}
