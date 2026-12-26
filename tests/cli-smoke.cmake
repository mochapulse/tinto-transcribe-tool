# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
file(REMOVE_RECURSE "${TEST_HOME}")
set(ENV{TINTO_HOME} "${TEST_HOME}")

include("${CMAKE_CURRENT_LIST_DIR}/cli-helpers.cmake")

expect_command(0 "${TINTO_VERSION}" --version)
expect_command(0 "${TINTO_VERSION}" -v)
expect_command(0 "Usage: tinto record" help record)
expect_command(0 "checksum" --help)
expect_command(0 "Hardware profile written" init -n)
set(ENV{TINTO_BENCH_TABLE} "${TEST_HOME}/no-table.json")
expect_command(0 "using the built-in default pick" calibrate --lazy)
expect_command(2 "cannot be combined with --lazy" calibrate --lazy --verify)
expect_command(2 "unexpected argument" calibrate -n)
expect_command(2 "unexpected argument" init --bogus)
expect_command(2 "unknown source" record --source invalid)
expect_command(2 "cannot be used with --source system" record --source system --device mic)
expect_command(2 "unknown option: --bogus" record --bogus)

# D14: the legacy CLI is gone; removed options and commands fail with exit 2.
foreach(removed "--mode;2" "-m;3" "--quality;small" "-q;turbo" "--diarize" "-D" "--lang;es"
                "--threads;2" "--out;x")
  expect_command(2 "was removed" record ${removed})
endforeach()
expect_command(2 "unknown command 'diarize'" diarize)
expect_command(2 "unknown command 'bogus'" bogus)
expect_command(2 "missing job ID" stop)
# The build tree is not an installation, so nothing is downloaded or started here.
foreach(command update upgrade -u)
  expect_command(1 "was not installed by the installer" ${command})
  expect_command(2 "unexpected argument" ${command} --bogus)
  expect_command(0 "Usage: tinto ${command}" help ${command})
  expect_command(0 "Usage: tinto ${command}" ${command} --help)
endforeach()
expect_command(2 "expected one job ID" status)

# Every command has help text.
foreach(command init calibrate record jobs status start stop resume align health doctor help)
  expect_command(0 "Usage: tinto ${command}" help ${command})
  expect_command(0 "Usage: tinto ${command}" ${command} --help)
endforeach()
expect_command(0 "Exit codes" help record)
if(TINTO_WITH_WHISPER OR TINTO_WITH_DIARIZATION)
  expect_command(1 "health: setup incomplete" health)
  expect_command(1 "doctor: setup incomplete" doctor)
else()
  expect_command(0 "health: ready" health)
  expect_command(0 "doctor: ready" doctor)
endif()

foreach(dir models state logs recordings transcripts)
  if(NOT IS_DIRECTORY "${TEST_HOME}/${dir}")
    message(FATAL_ERROR "Missing runtime directory: ${dir}")
  endif()
endforeach()

file(READ "${TEST_HOME}/profile.json" profile)
if(NOT profile MATCHES "\"cores_physical\":[ \t]*[1-9][0-9]*" OR
   NOT profile MATCHES "\"threads_logical\":[ \t]*[1-9][0-9]*" OR
   NOT profile MATCHES "\"backend\":[ \t]*\"local\"")
  message(FATAL_ERROR "Invalid machine profile: ${profile}")
endif()

# health/doctor check the profile's own transcription model: absent is "pending" (calibrate
# --lazy), a file with the wrong size is a failure.
if(TINTO_WITH_WHISPER)
  string(REGEX MATCH "\"transcription_model\":[ \t]*\"([^\"]+)\"" ignored "${profile}")
  set(asr "${CMAKE_MATCH_1}")
  set(asr_file "ggml-${asr}.bin")
  if(asr STREQUAL "base")
    set(asr_file "ggml-base-q5_1.bin")
  elseif(asr STREQUAL "small")
    set(asr_file "ggml-small-q5_1.bin")
  elseif(asr STREQUAL "large-v3-turbo")
    set(asr_file "ggml-large-v3-turbo-q5_0.bin")
  endif()
  expect_command(1 "${asr_file}: model pending \\(run tinto calibrate\\)" doctor)
  expect_command(1 "ggml-silero[^\n]*: missing" health)
  file(WRITE "${TEST_HOME}/models/${asr_file}" "bogus")
  expect_command(1 "${asr_file}: wrong size" health)
  file(REMOVE "${TEST_HOME}/models/${asr_file}")
  # Without a profile every model is required, as before.
  file(RENAME "${TEST_HOME}/profile.json" "${TEST_HOME}/profile.json.bak")
  expect_command(1 "ggml-small-q5_1.bin: missing" health)
  file(RENAME "${TEST_HOME}/profile.json.bak" "${TEST_HOME}/profile.json")
endif()

if(WIN32)
  if(NOT profile MATCHES "\"os\":[ \t]*\"Windows\"" OR
     NOT profile MATCHES "\"ram_gb\":[ \t]*[1-9][0-9]*" OR
     NOT profile MATCHES "\"generated\":[ \t]*\"[0-9T:-]+Z\"")
    message(FATAL_ERROR "Windows hardware data was not detected: ${profile}")
  endif()
  # Without models the worker is never launched: no job and no PID file remain.
  expect_command(1 "no VAD model found" record
    --device "tinto-smoke-test-device-that-does-not-exist")
  if(EXISTS "${TEST_HOME}/state/tinto.pid")
    message(FATAL_ERROR "Failed record startup left a PID file")
  endif()
endif()


# ---- Orchestrator commands over fixture jobs (T8) ----------------------------
set(TINTO_EXE "${TINTO_FAKE_EXE}")  # from here on: the CLI wired to the fake models and microphone
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 0)

expect_command(0 "jobs: no jobs" jobs)
expect_command(1 "job nope not found" status nope)
expect_command(1 "not found" status ../escape)

make_job(job 4)
job_dir(dir ${job})
expect_command(0 "${job}.*complete +pending +pending" jobs)
expect_command(0 "record    : complete 100.0%" status ${job})
expect_command(0 "transcribe: pending 0.0%" status ${job})
expect_command(0 "4.0 s of speech" status ${job})
expect_command(2 "unexpected argument" jobs extra)

# Usage errors.
expect_command(2 "missing --stage" start ${job})
expect_command(2 "unknown stage 'bogus'" start ${job} --stage bogus)
expect_command(2 "missing job ID" start --stage transcribe)
expect_command(2 "--speakers does not apply to the transcribe stage" start ${job}
  --stage transcribe --speakers 2)
expect_command(2 "--model does not apply to the diarize stage" start ${job}
  --stage diarize --model x)
expect_command(2 "--threads must be a positive integer" start ${job} --stage transcribe --threads 0)
expect_command(2 "only a job ID and --stage" stop ${job} --stage transcribe --model x)
expect_command(1 "job nope not found" start nope --stage transcribe)

# Wrong-state errors (exit 1) and persisted state untouched by them.
expect_command(1 "transcribe of job ${job} is not running \\(state: pending\\)" stop ${job}
  --stage transcribe)
expect_command(1 "cannot be resumed" resume ${job} --stage record)
expect_command(1 "cannot start: its state is complete" start ${job} --stage record)
expect_command(1 "is pending and cannot be resumed" resume ${job} --stage transcribe)

# start (foreground) runs the whole stage and persists its state and model.
expect_command(0 "transcribe: job ${job} complete" start ${job} --stage transcribe -f
  --model fake-a)
job_field(state ${job} stages transcribe state)
job_field(percent ${job} stages transcribe percent)
job_field(model ${job} models transcription)
if(NOT state STREQUAL "complete" OR NOT percent EQUAL 100 OR NOT model STREQUAL "fake-a")
  message(FATAL_ERROR "transcribe not persisted: ${state} ${percent} ${model}")
endif()
expect_command(0 "transcribe: complete 100.0% model=fake-a" status ${job})
expect_command(0 "${job}.*complete +complete 100% +pending" jobs)
if(NOT EXISTS "${dir}/transcribe/latest")
  message(FATAL_ERROR "missing transcribe latest pointer")
endif()
expect_command(1 "is complete and cannot be resumed" resume ${job} --stage transcribe)

# diarize (foreground), then align.
expect_command(0 "diarize: job ${job} complete" start ${job} --stage diarize -f)
job_field(state ${job} stages diarize state)
if(NOT state STREQUAL "complete")
  message(FATAL_ERROR "diarize not persisted: ${state}")
endif()
expect_command(0 "align: job ${job}: [0-9]+ speaker" align ${job})
expect_command(0 "already up to date" align ${job})
file(GLOB aligned "${dir}/diarize/*/aligned.md")
if(NOT aligned)
  message(FATAL_ERROR "align wrote no aligned.md")
endif()
expect_command(1 "no such|not found|missing|cannot|error" align nope)

# Background worker: the launcher returns at once, the worker finishes on its own.
make_job(job2 3)
expect_command(0 "start transcribe: worker started \\(PID [0-9]+\\)" start ${job2}
  --stage transcribe --model fake-b)
wait_for_stage(${job2} transcribe complete)
expect_command(0 "transcribe: complete 100.0% model=fake-b" status ${job2})
if(NOT EXISTS "${TEST_HOME}/logs/${job2}-transcribe.log")
  message(FATAL_ERROR "worker log missing")
endif()

# A stage that job.json calls running with no worker is interrupted: shown as
# failed, not startable, resumable.
make_job(job3 3)
file(READ "${TEST_HOME}/jobs/${job3}/job.json" text)
string(JSON text SET "${text}" stages transcribe state "\"running\"")
string(JSON text SET "${text}" stages transcribe percent 40)
file(WRITE "${TEST_HOME}/jobs/${job3}/job.json" "${text}")
expect_command(0 "transcribe: failed 40.0% - interrupted: the worker process is not running" status ${job3})
expect_command(0 "${job3}.*failed \\(interrupted\\) 40%" jobs)
expect_command(1 "use 'tinto resume ${job3} --stage transcribe'" start ${job3} --stage transcribe)
expect_command(1 "is not running \\(state: failed, interrupted\\)" stop ${job3} --stage transcribe)
expect_command(0 "transcribe: job ${job3} complete" resume ${job3} --stage transcribe -f)
expect_command(0 "transcribe: complete 100.0%" status ${job3})

# Record into a pending job through the fake recorder; stop finishes it.
make_job(job4 1 pending)
expect_command(0 "start record: worker started|record: worker started" start ${job4} --stage record)
wait_for_stage(${job4} record running)
expect_command(1 "already running" start ${job4} --stage record)
expect_command(0 "record of job ${job4} stopped \\(state: complete\\)" stop ${job4} --stage record)
job_field(state ${job4} stages record state)
if(NOT state STREQUAL "complete")
  message(FATAL_ERROR "record stage after stop: ${state}")
endif()
if(EXISTS "${TEST_HOME}/jobs/${job4}/record.pid")
  message(FATAL_ERROR "stopped record worker left its PID file")
endif()

# ---- Job names ----------------------------------------------------------------
# Creation with a name (detached worker: the adopted job keeps it).
expect_command(0 "record: job " record --name "Reunión 会議")
tinto_run(rc text jobs)
string(REGEX MATCH "([^\n ]+)[^\n]*Reunión 会議" row "${text}")
set(named "${CMAKE_MATCH_1}")
if(named STREQUAL "" OR NOT text MATCHES "DIARIZE +NAME")
  message(FATAL_ERROR "jobs does not show the name of the new recording: ${text}")
endif()
wait_for_stage(${named} record running)
expect_command(0 "name      : Reunión 会議\n" status ${named})
# Renaming while the record stage is active keeps the new name through later checkpoints.
expect_command(0 "rename: job ${named} is now named \"Weekly sync\"" rename ${named}
  --name "Weekly sync")
expect_command(0 "stopped \\(state: complete\\)" stop ${named} --stage record)
job_field(name ${named} name)
if(NOT name STREQUAL "Weekly sync")
  message(FATAL_ERROR "name after stop: ${name}")
endif()

# Renaming an older, unnamed job changes nothing but job.json's name.
make_legacy_job(old_named 2)
job_dir(old_dir ${old_named})
tree_hash(audio_before "${old_dir}")
read_job_json(meta_before ${old_named})
expect_command(0 "is now named" rename ${old_named} --name "Old one")
read_job_json(meta_after ${old_named})
string(JSON meta_after REMOVE "${meta_after}" name)
string(JSON same EQUAL "${meta_before}" "${meta_after}")
if(NOT same)
  message(FATAL_ERROR "rename changed more than the name: ${meta_before} -> ${meta_after}")
endif()
tree_hash(audio_after "${old_dir}")
foreach(file audio.wav timemap.json)
  string(REGEX MATCH "${file}=[0-9a-f]+" x "${audio_before}")
  string(REGEX MATCH "${file}=[0-9a-f]+" y "${audio_after}")
  if(NOT x STREQUAL y)
    message(FATAL_ERROR "rename changed ${file}")
  endif()
endforeach()
expect_command(0 "name      : Old one" status ${old_named})

# Unnamed jobs keep their presentation.
tinto_run(rc text status ${job})
if(text MATCHES "name ")
  message(FATAL_ERROR "unnamed job shows a name line: ${text}")
endif()

# Validation and usage errors leave everything as it was.
string(REPEAT "é" 121 too_long)
string(REPEAT "é" 120 longest)
expect_command(2 "rename: name must not be empty or blank" rename ${old_named} --name "   ")
expect_command(2 "rename: name must not contain control characters" rename ${old_named}
  --name "a\tb")
expect_command(2 "rename: name is longer than 120 characters" rename ${old_named}
  --name "${too_long}")
expect_command(2 "rename: missing --name" rename ${old_named})
expect_command(2 "rename: missing value for --name" rename ${old_named} --name)
expect_command(2 "rename: missing job ID" rename --name x)
expect_command(2 "rename: unknown option: --bogus" rename ${old_named} --bogus)
expect_command(2 "rename: unexpected argument: extra" rename ${old_named} extra --name x)
expect_command(1 "rename: job nope not found" rename nope --name x)
job_field(name ${old_named} name)
if(NOT name STREQUAL "Old one")
  message(FATAL_ERROR "a refused rename changed the name: ${name}")
endif()
expect_command(0 "is now named" rename ${old_named} --name "${longest}")
file(GLOB jobs_before "${TEST_HOME}/jobs/*")
expect_command(2 "record: name must not be empty or blank" record --name " ")
expect_command(2 "record: name is longer than 120 characters" record --name "${too_long}")
expect_command(2 "record: missing value for --name" record --name)
file(GLOB jobs_after "${TEST_HOME}/jobs/*")
if(NOT jobs_before STREQUAL jobs_after)
  message(FATAL_ERROR "a refused name created a job")
endif()
expect_command(0 "Usage: tinto rename" help rename)
expect_command(0 "Usage: tinto rename" rename --help)
expect_command(0 "--name NAME" help record)
expect_command(0 "rename +Set" help)

# T27: nothing of an older format is read or migrated. A job.json of another format version and
# a profile with removed keys give an ERROR that names the file or key and the fix, exit 1.
make_job(old_job 2)
file(READ "${TEST_HOME}/jobs/${old_job}/job.json" text)
string(JSON text SET "${text}" version 0)
file(WRITE "${TEST_HOME}/jobs/${old_job}/job.json" "${text}")
expect_command(1 "status: ERROR: job ${old_job} has an unsupported job store format \\(0; this tinto reads format 1\\) and tinto never migrates jobs\\. Remove it with: " status ${old_job})
make_job(odd_job 2)
file(READ "${TEST_HOME}/jobs/${odd_job}/job.json" text)
string(JSON text REMOVE "${text}" tinto_version)
file(WRITE "${TEST_HOME}/jobs/${odd_job}/job.json" "${text}")
expect_command(1 "status: ERROR: job ${odd_job} has a job.json that does not match job store format 1 and tinto never migrates jobs" status ${odd_job})
expect_command(1 "start: ERROR: job ${old_job} has an unsupported job store format" start ${old_job} --stage transcribe)

file(RENAME "${TEST_HOME}/profile.json" "${TEST_HOME}/profile.json.bak")
file(WRITE "${TEST_HOME}/profile.json" [[{"hardware": {"os": "Linux", "distro": "arch", "cpu": "x", "cores_physical": 8, "threads_logical": 16, "ram_gb": 15, "avx2": true, "gpu": "g", "accel": "cpu"},
 "defaults": {"quality_live": "small", "quality_batch": "large-v3-turbo", "threads_batch": 8, "backend": "local", "lang": "es"}}]])
set(old_profile_error "ERROR: [^\n]*profile\\.json uses the removed key 'defaults\\.quality_live'[^\n]*never migrates a profile[^\n]*tinto init")
expect_command(1 "health: ${old_profile_error}" health)
expect_command(1 "doctor: ${old_profile_error}" doctor)
expect_command(1 "record: ${old_profile_error}" record)
expect_command(1 "start: ${old_profile_error}" start ${job} --stage transcribe)
expect_command(1 "resume: ${old_profile_error}" resume ${job} --stage transcribe)
expect_command(0 "ID +CREATED" jobs)  # commands that never read the profile are unaffected
file(REMOVE "${TEST_HOME}/profile.json")
file(RENAME "${TEST_HOME}/profile.json.bak" "${TEST_HOME}/profile.json")

# A home whose path holds characters outside the Windows system code page (an account named with
# non-Latin letters) works: the executable reads, prints and writes UTF-8 paths.
set(utf8_home "${TEST_HOME}-日本ñ")
file(REMOVE_RECURSE "${utf8_home}")
set(ENV{TINTO_HOME} "${utf8_home}")
expect_command(0 "Hardware profile written to .*日本ñ" init -n)
if(NOT EXISTS "${utf8_home}/profile.json")
  message(FATAL_ERROR "init wrote no profile under the UTF-8 home")
endif()
file(REMOVE_RECURSE "${utf8_home}")
