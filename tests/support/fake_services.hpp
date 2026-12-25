#pragma once

#include "tinto/app/services.hpp"

// Test-support services for the application layer: deterministic stand-ins for the models
// and for the microphone, so tests (and later the sandbox) run with no device, no model
// files and no sound. They live in a test-only library; the shipped `tinto` never links
// them. TINTO_TEST_FAKE_DELAY_MS slows each fake transcription window and diarization chunk;
// TINTO_TEST_FAKE_CRASH ends a process abruptly at record-check, record-run, record-open,
// record-audio or // model-load; TINTO_TEST_FAKE_START_DELAY_MS delays the start of the fake recording.
// TINTO_TEST_ALERTS names a file that receives one "title|body" line per desktop alert.
namespace tinto::testsupport {

tinto::app::Services MakeFakeServices();

}  // namespace tinto::testsupport
