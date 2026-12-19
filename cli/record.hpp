#pragma once

#include <string>
#include <vector>

#include "tinto/capture.hpp"

// Recording stage commands. Recording captures speech only into a job; it never
// transcribes (transcription and diarization are separate stages).
struct RecordOptions {
  bool foreground = false;
  tinto::CaptureSelection source = tinto::CaptureSelection::kDefault;
  std::string device;
};

// Parse -f/--foreground, -s/--source and -d/--device. Returns false and sets
// `error` on invalid input.
bool ParseRecordOptions(const std::vector<std::string>& args, RecordOptions& options,
                        std::string& error);

// `tinto record`: create a job, print its ID and record into it.
int CmdRecord(const std::vector<std::string>& args);

// `tinto start <id> --stage record`: record into an existing pending job.
int RunRecordStage(const RecordOptions& options, const std::string& job_id);

// True when TINTO_TEST_FAKE_BACKENDS=1: test-only switch that replaces the
// microphone, the Whisper model and the sherpa models with deterministic fakes.
bool FakeBackends();

// Process environment helpers shared by the commands (the Windows worker is a
// fresh process, so state travels in environment variables).
std::string TakeEnv(const char* name);
void SetEnv(const char* name, const std::string& value);
