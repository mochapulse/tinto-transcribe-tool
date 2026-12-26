# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# `--json` test (T28): the CLI prints the app result struct as JSON, the same document
# `tinto serve` returns for the same call, and the exit code does not change. Uses `tinto-fake`
# (the CLI wired to fake models and microphone). Inputs: TINTO_FAKE_EXE JOB_FIXTURE TEST_HOME.
file(REMOVE_RECURSE "${TEST_HOME}")
file(MAKE_DIRECTORY "${TEST_HOME}")
set(ENV{TINTO_HOME} "${TEST_HOME}")
set(TINTO_EXE "${TINTO_FAKE_EXE}")
include("${CMAKE_CURRENT_LIST_DIR}/cli-helpers.cmake")

# The result of one serve call, as the response's `result` member.
function(serve_result var method params)
  file(WRITE "${TEST_HOME}/request.txt"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"${method}\",\"params\":${params}}\n")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E cat "${TEST_HOME}/request.txt"
    COMMAND "${TINTO_FAKE_EXE}" serve
    OUTPUT_VARIABLE response RESULT_VARIABLE results ENCODING UTF-8 TIMEOUT 60)
  string(JSON result GET "${response}" result)
  set(${var} "${result}" PARENT_SCOPE)
endfunction()

# expect_same(<exit code> <serve method> <serve params> <cli args>...)
function(expect_same exit_code method params)
  execute_process(COMMAND "${TINTO_FAKE_EXE}" ${ARGN} --json
    RESULT_VARIABLE rc OUTPUT_VARIABLE cli_out ERROR_VARIABLE cli_err ENCODING UTF-8 TIMEOUT 60)
  if(NOT rc EQUAL ${exit_code})
    message(FATAL_ERROR "tinto ${ARGN} --json returned ${rc} (expected ${exit_code}): ${cli_out}${cli_err}")
  endif()
  string(STRIP "${cli_out}" cli_out)
  # One line of JSON on stdout, nothing else.
  if(cli_out MATCHES "\n")
    message(FATAL_ERROR "tinto ${ARGN} --json printed more than one line: ${cli_out}")
  endif()
  serve_result(served ${method} "${params}")
  string(JSON same EQUAL "${cli_out}" "${served}")
  if(NOT same)
    message(FATAL_ERROR "tinto ${ARGN} --json differs from serve ${method}:\ncli:   ${cli_out}\nserve: ${served}")
  endif()
endfunction()

make_job(a 20)
expect_same(0 jobs "{}" jobs)
expect_same(0 status "{\"job_id\":\"${a}\"}" status ${a})
expect_same(1 status "{\"job_id\":\"20000101T000000Z-000000\"}" status 20000101T000000Z-000000)
expect_same(1 stop "{\"job_id\":\"20000101T000000Z-000000\",\"stage\":\"transcribe\"}"
  stop 20000101T000000Z-000000 --stage transcribe)
expect_same(1 start "{\"job_id\":\"20000101T000000Z-000000\",\"stage\":\"diarize\"}"
  start 20000101T000000Z-000000 --stage diarize)
expect_same(1 resume "{\"job_id\":\"${a}\",\"stage\":\"transcribe\"}" resume ${a} --stage transcribe)
expect_same(1 align "{\"job_id\":\"${a}\"}" align ${a})
expect_same(0 rename "{\"job_id\":\"${a}\",\"name\":\"Café\"}" rename ${a} --name "Café")
expect_same(0 status "{\"job_id\":\"${a}\"}" status ${a})
expect_same(2 rename "{\"job_id\":\"${a}\",\"name\":\" \"}" rename ${a} --name " ")
expect_same(1 rename "{\"job_id\":\"nope\",\"name\":\"x\"}" rename nope --name x)
expect_same(0 calibrate "{\"lazy\":true}" calibrate --lazy)
expect_same(0 init "{\"skip_models\":true}" init --skip-models)
expect_same(1 delete "{\"job_id\":\"nope\"}" delete nope)
expect_same(1 delete "{\"job_id\":\"${a}\",\"target\":\"transcript\"}" delete ${a} transcript)
expect_same(1 restore "{\"job_id\":\"${a}\"}" restore ${a})
expect_same(1 restore "{\"job_id\":\"${a}\",\"target\":\"audio\"}" restore ${a} audio)
# With no compiled model engines, no assets are required and health is ready.
# Otherwise the required models are missing from this isolated home.
serve_result(health_result health "{}")
string(JSON models_total GET "${health_result}" models_total)
if(models_total EQUAL 0)
  set(health_exit 0)
else()
  set(health_exit 1)
endif()
expect_same(${health_exit} health "{}" health)
expect_same(${health_exit} health "{\"detailed\":true}" doctor)

# A successful start prints its result as JSON, not the text line; the worker is separate.
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 0)
execute_process(COMMAND "${TINTO_FAKE_EXE}" start ${a} --stage transcribe --json
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ENCODING UTF-8 TIMEOUT 60)
string(JSON launch GET "${out}" launch)
if(NOT rc EQUAL 0 OR NOT launch STREQUAL "started")
  message(FATAL_ERROR "start --json: rc ${rc}, ${out}")
endif()
if(out MATCHES "worker started")
  message(FATAL_ERROR "start --json printed the text line: ${out}")
endif()
wait_for_stage(${a} transcribe complete)

# Without --json the text is unchanged: still the human line, no JSON.
expect_command(0 "^jobs:|^ID +CREATED" jobs)
tinto_run(rc text status ${a})
if(text MATCHES "schema_version" OR NOT text MATCHES "^job ${a}")
  message(FATAL_ERROR "text status changed: ${text}")
endif()

# serve takes no arguments and is documented in the help.
expect_command(2 "serve: unexpected argument" serve extra)
expect_command(0 "JSON-RPC 2.0" help serve)
expect_command(0 "--json prints the result" help jobs)

message(STATUS "cli-json: ok")
