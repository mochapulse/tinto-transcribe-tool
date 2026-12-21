# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# Stage isolation (T7, plan D13) and versioned runs (T9, plan D12) through the
# CLI. Workers are real background processes of the tinto binary; the models and
# the microphone are replaced by the test-support services of `tinto-fake`.
file(REMOVE_RECURSE "${TEST_HOME}")
file(MAKE_DIRECTORY "${TEST_HOME}")
set(ENV{TINTO_HOME} "${TEST_HOME}")
set(TINTO_EXE "${TINTO_FAKE_EXE}")  # the CLI wired to the fake models and microphone
include("${CMAKE_CURRENT_LIST_DIR}/cli-helpers.cmake")

# The fields a stage owns in job.json, as one comparable string.
function(stage_fields var id stage)
  job_field(state ${id} stages ${stage} state)
  job_field(error ${id} stages ${stage} error)
  set(${var} "${state}|${error}|pid=" PARENT_SCOPE)
  worker_pid(pid ${id} ${stage})
  set(${var} "${state}|${error}|pid=${pid}" PARENT_SCOPE)
endfunction()

function(expect_running id stage pid_before)
  stage_fields(now ${id} ${stage})
  if(NOT now STREQUAL "${pid_before}")
    message(FATAL_ERROR "${stage} of ${id} changed: '${pid_before}' -> '${now}'")
  endif()
  # The PID file names a live worker: status reports it running, not interrupted.
  tinto_run(result output status ${id})
  if(NOT output MATCHES "${stage} *: running[^\n]*\\(PID [0-9]+\\)")
    message(FATAL_ERROR "${stage} of ${id} is not a live worker:\n${output}")
  endif()
endfunction()

# ---- T7a: transcribe and diarize run side by side on a finished recording ------
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 300)
make_legacy_job(a 40)
expect_command(0 "worker started" start ${a} --stage transcribe)
expect_command(0 "worker started" start ${a} --stage diarize)
wait_for_stage(${a} transcribe running)
wait_for_stage(${a} diarize running)
stage_fields(record_before ${a} record)
stage_fields(diarize_before ${a} diarize)

# Stop transcribe: it pauses with a checkpoint; diarize and record are untouched.
expect_command(0 "stopped \\(state: paused\\)" stop ${a} --stage transcribe)
wait_for_stage(${a} transcribe paused)
expect_running(${a} diarize "${diarize_before}")
stage_fields(record_after ${a} record)
if(NOT record_after STREQUAL "${record_before}")
  message(FATAL_ERROR "record changed by stopping transcribe: ${record_before} -> ${record_after}")
endif()
job_field(checkpoint ${a} stages transcribe checkpoint)
if(checkpoint STREQUAL "")
  message(FATAL_ERROR "paused transcribe kept no checkpoint")
endif()

# Resume transcribe, then stop diarize: transcribe keeps its worker.
expect_command(0 "worker started" resume ${a} --stage transcribe)
wait_for_stage(${a} transcribe running)
stage_fields(transcribe_before ${a} transcribe)
expect_command(0 "stopped \\(state: paused\\)" stop ${a} --stage diarize)
expect_running(${a} transcribe "${transcribe_before}")
job_field(diarize_state ${a} stages diarize state)
if(NOT diarize_state STREQUAL "paused")
  message(FATAL_ERROR "diarize after stop: ${diarize_state}")
endif()

# A crashed worker (SIGKILL, or taskkill /F on Windows) interrupts only its own stage.
if(UNIX OR WIN32)
  worker_pid(victim ${a} transcribe)
  stage_fields(diarize_paused ${a} diarize)
  if(WIN32)
    execute_process(COMMAND taskkill /F /PID ${victim} OUTPUT_QUIET RESULT_VARIABLE killed)
  else()
    execute_process(COMMAND kill -9 ${victim} RESULT_VARIABLE killed)
  endif()
  if(NOT killed EQUAL 0)
    message(FATAL_ERROR "cannot kill worker ${victim}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.3)
  expect_command(0 "transcribe: failed [0-9.]+%.* - interrupted" status ${a})
  expect_command(0 "failed \\(interrupted\\)" jobs)
  stage_fields(diarize_after_kill ${a} diarize)
  if(NOT diarize_after_kill STREQUAL "${diarize_paused}")
    message(FATAL_ERROR "diarize changed by a transcribe crash")
  endif()
  expect_command(0 "worker started" resume ${a} --stage transcribe)
  wait_for_stage(${a} transcribe running)
  expect_command(0 "stopped" stop ${a} --stage transcribe)
endif()

# ---- T7b: record, transcribe and diarize on a recording that grows --------------
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 0)
expect_command(0 "record: job" record)
tinto_run(result listing jobs)
string(REGEX MATCHALL "[0-9]+-[0-9]+-[0-9]+_[0-9]+-[0-9]+-[0-9]+[.][0-9]+" ids "${listing}")
list(GET ids -1 b)
wait_for_stage(${b} record running)
expect_command(0 "worker started" start ${b} --stage transcribe)
wait_for_stage(${b} transcribe running)
stage_fields(record_before ${b} record)
stage_fields(transcribe_before ${b} transcribe)

# Stop transcribe while recording continues; then stop record while a resumed
# transcribe keeps running.
expect_command(0 "stopped \\(state: paused\\)" stop ${b} --stage transcribe)
expect_running(${b} record "${record_before}")
expect_command(0 "worker started" resume ${b} --stage transcribe)
wait_for_stage(${b} transcribe running)
stage_fields(transcribe_running ${b} transcribe)
expect_command(0 "record of job ${b} stopped \\(state: complete\\)" stop ${b} --stage record)
job_field(transcribe_state ${b} stages transcribe state)
if(transcribe_state STREQUAL "failed")
  job_field(why ${b} stages transcribe error)
  message(FATAL_ERROR "stopping record disturbed transcribe: ${why}")
endif()
# The transcribe worker finishes by itself once the recording is complete.
wait_for_stage(${b} transcribe complete)
job_field(frames ${b} committed_frames)
if(frames EQUAL 0)
  message(FATAL_ERROR "recorder committed no audio")
endif()

# ---- T9: re-running with another model creates a new run -----------------------
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 0)
make_job(c 5)
expect_command(0 "complete" start ${c} --stage transcribe -f --model fake-one)
count_runs(runs ${c} transcribe)
file(READ "${TEST_HOME}/jobs/${c}/transcribe/latest" first_run)
string(STRIP "${first_run}" first_run)
tree_hash(first_hash "${TEST_HOME}/jobs/${c}/transcribe/${first_run}")
if(NOT runs EQUAL 1 OR first_hash STREQUAL "")
  message(FATAL_ERROR "first run missing (${runs} runs)")
endif()

expect_command(0 "complete" start ${c} --stage transcribe -f --model fake-two)
count_runs(runs ${c} transcribe)
file(READ "${TEST_HOME}/jobs/${c}/transcribe/latest" second_run)
string(STRIP "${second_run}" second_run)
if(NOT runs EQUAL 2 OR second_run STREQUAL first_run)
  message(FATAL_ERROR "second model did not create a new run (${runs} runs, latest ${second_run})")
endif()
tree_hash(first_hash_after "${TEST_HOME}/jobs/${c}/transcribe/${first_run}")
if(NOT first_hash_after STREQUAL "${first_hash}")
  message(FATAL_ERROR "the previous run changed:\n${first_hash}\n${first_hash_after}")
endif()
file(READ "${TEST_HOME}/jobs/${c}/transcribe/${first_run}/run.json" meta1)
file(READ "${TEST_HOME}/jobs/${c}/transcribe/${second_run}/run.json" meta2)
string(JSON model1 GET "${meta1}" model)
string(JSON model2 GET "${meta2}" model)
if(NOT model1 STREQUAL "fake-one" OR NOT model2 STREQUAL "fake-two")
  message(FATAL_ERROR "runs do not record their model: ${model1} ${model2}")
endif()
job_field(current_model ${c} models transcription)
if(NOT current_model STREQUAL "fake-two")
  message(FATAL_ERROR "job.json model: ${current_model}")
endif()

# The same applies to diarize runs.
expect_command(0 "complete" start ${c} --stage diarize -f)
count_runs(druns ${c} diarize)
file(READ "${TEST_HOME}/jobs/${c}/diarize/latest" first_dr)
string(STRIP "${first_dr}" first_dr)
tree_hash(dfirst "${TEST_HOME}/jobs/${c}/diarize/${first_dr}")
expect_command(0 "complete" start ${c} --stage diarize -f)
count_runs(druns ${c} diarize)
tree_hash(dfirst_after "${TEST_HOME}/jobs/${c}/diarize/${first_dr}")
if(NOT druns EQUAL 2 OR NOT dfirst STREQUAL dfirst_after)
  message(FATAL_ERROR "diarize re-run: ${druns} runs, previous changed or missing")
endif()

# ---- T17: the model comes from the profile unless --model overrides it ---------
# Precedence is flag > profile > default, and the job's config snapshot records
# the models each stage used.
file(WRITE "${TEST_HOME}/profile.json" [[{
  "schema": 1,
  "hardware": {"os": "Linux", "distro": "test", "cpu": "x", "cores_physical": 4,
               "threads_logical": 8, "ram_gb": 16, "vram_mb": 0, "avx2": true,
               "gpu": "", "accel": "cpu"},
  "defaults": {"transcription_model": "profile-model", "diarization_model": "profile-diar",
               "decision_source": "bench-table", "threads_batch": 4, "backend": "local",
               "lang": "es"}
}]])
function(snapshot_model var id key)
  job_field(config ${id} config)
  string(JSON value GET "${config}" models ${key})
  set(${var} "${value}" PARENT_SCOPE)
endfunction()

make_job(d 10)
expect_command(0 "complete" start ${d} --stage transcribe -f)
job_field(profile_model ${d} models transcription)
snapshot_model(snap_profile ${d} transcription)
if(NOT profile_model STREQUAL "profile-model" OR NOT snap_profile STREQUAL "profile-model")
  message(FATAL_ERROR "profile model not used: models='${profile_model}' snapshot='${snap_profile}'")
endif()
expect_command(0 "complete" start ${d} --stage transcribe -f --model flag-model)
job_field(flag_model ${d} models transcription)
snapshot_model(snap_flag ${d} transcription)
if(NOT flag_model STREQUAL "flag-model" OR NOT snap_flag STREQUAL "flag-model")
  message(FATAL_ERROR "--model did not override the profile: models='${flag_model}' snapshot='${snap_flag}'")
endif()
# No --model and no profile at all: the built-in default is used.
file(REMOVE "${TEST_HOME}/profile.json")
expect_command(0 "complete" start ${d} --stage transcribe -f)
job_field(default_model ${d} models transcription)
if(NOT default_model STREQUAL "fake-model")
  message(FATAL_ERROR "default model: '${default_model}'")
endif()
# The diarize stage records its model in the snapshot too, next to the transcription one.
expect_command(0 "complete" start ${d} --stage diarize -f)
snapshot_model(snap_diar ${d} diarization)
snapshot_model(snap_keep ${d} transcription)
if(NOT snap_diar STREQUAL "fake-diarizer" OR NOT snap_keep STREQUAL "fake-model")
  message(FATAL_ERROR "snapshot models: diarization='${snap_diar}' transcription='${snap_keep}'")
endif()

# A job is valid by its job.json FORMAT version, never by the tinto version that created it.
make_job(job5 2)
file(READ "${TEST_HOME}/jobs/${job5}/job.json" text)
foreach(creator "0.0.1" "")
  string(JSON text SET "${text}" tinto_version "\"${creator}\"")
  file(WRITE "${TEST_HOME}/jobs/${job5}/job.json" "${text}")
  expect_command(0 "transcribe: pending" status ${job5})
  expect_command(0 "transcribe: job ${job5} complete" start ${job5} --stage transcribe -f)
  expect_command(0 "diarize: job ${job5} complete" start ${job5} --stage diarize -f)
  expect_command(0 "align: job ${job5}" align ${job5})
endforeach()
string(JSON text SET "${text}" version 99)
file(WRITE "${TEST_HOME}/jobs/${job5}/job.json" "${text}")
foreach(args "start;${job5};--stage;transcribe" "resume;${job5};--stage;transcribe"
             "stop;${job5};--stage;transcribe" "align;${job5}" "status;${job5}")
  expect_command(1 "ERROR: job ${job5} has an unsupported job store format.*Remove it with: " ${args})
endforeach()
