# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# `tinto serve` protocol test (T28). Drives the server through pipes: the requests are `cmake -E
# cat`'d into `tinto-fake serve`, so stdin is a real pipe that closes when the requests end. The
# fake models and microphone (tests/support) stand in for the real ones; no device, no sound.
# Inputs: TINTO_FAKE_EXE JOB_FIXTURE TEST_HOME TINTO_VERSION.
file(REMOVE_RECURSE "${TEST_HOME}")
file(MAKE_DIRECTORY "${TEST_HOME}")
set(ENV{TINTO_HOME} "${TEST_HOME}")
set(TINTO_EXE "${TINTO_FAKE_EXE}")
include("${CMAKE_CURRENT_LIST_DIR}/cli-helpers.cmake")

# serve_text(<out var> <rc var> <raw text>): one pipe session over the raw bytes of a file.
function(serve_text out_var rc_var text)
  file(WRITE "${TEST_HOME}/requests.txt" "${text}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E cat "${TEST_HOME}/requests.txt"
    COMMAND "${TINTO_FAKE_EXE}" serve
    RESULT_VARIABLE results OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr ENCODING UTF-8
    TIMEOUT 60)
  # Every command of the pipeline must succeed; the last one is the server.
  list(GET results -1 rc)
  set(${out_var} "${stdout}" PARENT_SCOPE)
  set(${rc_var} "${rc}" PARENT_SCOPE)
  set(serve_stderr "${stderr}" PARENT_SCOPE)
endfunction()

# serve(<out var> <rc var> <request line>...): one pipe session. The output is the response lines.
function(serve out_var rc_var)
  set(text "")
  foreach(line IN LISTS ARGN)
    string(APPEND text "${line}\n")
  endforeach()
  serve_text(stdout rc "${text}")
  set(${out_var} "${stdout}" PARENT_SCOPE)
  set(${rc_var} "${rc}" PARENT_SCOPE)
endfunction()

# The index-th (0-based) line of a text.
function(line_of var text index)
  set(rest "${text}")
  while(index GREATER 0)
    string(FIND "${rest}" "\n" at)
    if(at LESS 0)
      message(FATAL_ERROR "the output has no line ${index} more: ${text}")
    endif()
    math(EXPR from "${at} + 1")
    string(SUBSTRING "${rest}" ${from} -1 rest)
    math(EXPR index "${index} - 1")
  endwhile()
  string(FIND "${rest}" "\n" at)
  if(at LESS 0)
    set(line "${rest}")
  else()
    string(SUBSTRING "${rest}" 0 ${at} line)
  endif()
  set(${var} "${line}" PARENT_SCOPE)
endfunction()

function(expect_equal what actual expected)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "${what}: got '${actual}', expected '${expected}'")
  endif()
endfunction()

# Number of response lines.
function(count_lines var text)
  string(REGEX MATCHALL "\n" newlines "${text}")
  list(LENGTH newlines n)
  set(${var} ${n} PARENT_SCOPE)
endfunction()

# One request, one response: call(<var> <method> [<params json>]) returns the response line.
set(next_id 100)
function(call var method)
  math(EXPR id "${next_id} + 1")
  set(next_id ${id} PARENT_SCOPE)
  set(params "")
  if(ARGC GREATER 2)
    set(params ",\"params\":${ARGV2}")
  endif()
  serve(out rc "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"${method}\"${params}}")
  expect_equal("serve exit code for ${method}" "${rc}" "0")
  line_of(response "${out}" 0)
  string(JSON got_id GET "${response}" id)
  expect_equal("response id of ${method}" "${got_id}" "${id}")
  set(${var} "${response}" PARENT_SCOPE)
endfunction()

function(expect_error response code name)
  string(JSON got_code GET "${response}" error code)
  string(JSON got_name GET "${response}" error data name)
  expect_equal("error code" "${got_code}" "${code}")
  expect_equal("error name" "${got_name}" "${name}")
endfunction()

# ---- protocol_version ----------------------------------------------------------------
call(r protocol_version)
string(JSON v GET "${r}" result version)
string(JSON s GET "${r}" result schema_version)
expect_equal("protocol_version version" "${v}" "${TINTO_VERSION}")
expect_equal("protocol_version schema_version" "${s}" "1")
call(r protocol_version "{\"version\":\"${TINTO_VERSION}\",\"schema_version\":1}")
string(JSON v GET "${r}" result version)
expect_equal("matching client" "${v}" "${TINTO_VERSION}")

# A client built for another version gets a clear error with the server's versions.
call(r protocol_version "{\"version\":\"0.0.1\"}")
expect_error("${r}" -32010 version_mismatch)
string(JSON message GET "${r}" error message)
if(NOT message MATCHES "another tinto version")
  message(FATAL_ERROR "version mismatch message is unclear: ${message}")
endif()
string(JSON server_version GET "${r}" error data version)
expect_equal("mismatch data.version" "${server_version}" "${TINTO_VERSION}")
call(r protocol_version "{\"schema_version\":99}")
expect_error("${r}" -32010 version_mismatch)

# ---- malformed input and unknown methods never stop the server -----------------------------
serve(out rc
  "this is not json"
  "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"no_such_method\"}"
  "[1,2]"
  "{\"jsonrpc\":\"1.0\",\"id\":2,\"method\":\"jobs\"}"
  "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"protocol_version\"}")
expect_equal("exit code after errors" "${rc}" "0")
count_lines(n "${out}")
expect_equal("one response per request" "${n}" "5")
line_of(l0 "${out}" 0)
expect_error("${l0}" -32700 parse_error)
string(JSON id0 TYPE "${l0}" id)
expect_equal("parse error id" "${id0}" "NULL")
line_of(l1 "${out}" 1)
expect_error("${l1}" -32601 method_not_found)
string(JSON id1 GET "${l1}" id)
expect_equal("unknown method keeps the request id" "${id1}" "1")
line_of(l2 "${out}" 2)
expect_error("${l2}" -32600 invalid_request)
line_of(l3 "${out}" 3)
expect_error("${l3}" -32600 invalid_request)
line_of(l4 "${out}" 4)
string(JSON v GET "${l4}" result version)
expect_equal("request after the errors is answered" "${v}" "${TINTO_VERSION}")

# A notification (no id) is answered with nothing; the next request still is.
serve(out rc
  "{\"jsonrpc\":\"2.0\",\"method\":\"jobs\"}"
  "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"protocol_version\"}")
count_lines(n "${out}")
expect_equal("notification gets no response" "${n}" "1")

# ---- parameter validation ----------------------------------------------------------------
call(r status "{}")
expect_error("${r}" -32602 invalid_params)
call(r start "{\"job_id\":\"x\"}")
expect_error("${r}" -32602 invalid_params)
call(r start "{\"job_id\":\"x\",\"stage\":\"transcribe\",\"foreground\":true}")
expect_error("${r}" -32602 invalid_params)
call(r record "{\"foreground\":true}")
expect_error("${r}" -32602 invalid_params)
call(r health "{\"bogus\":1}")
expect_error("${r}" -32602 invalid_params)
call(r jobs "{\"detailed\":true}")
expect_error("${r}" -32602 invalid_params)

# A failed use case is a result whose outcome says why, the same document as `--json`.
call(r status "{\"job_id\":\"20000101T000000Z-000000\"}")
string(JSON ok GET "${r}" result outcome ok)
expect_equal("status of an unknown job" "${ok}" "OFF")
string(JSON kind GET "${r}" result outcome error_kind)
expect_equal("status error kind" "${kind}" "failed")

# ---- health and jobs ---------------------------------------------------------------------
call(r health)
string(JSON ver GET "${r}" result version)
expect_equal("health version" "${ver}" "${TINTO_VERSION}")
call(r jobs)
string(JSON njobs LENGTH "${r}" result jobs)
expect_equal("empty job store" "${njobs}" "0")
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 150)
make_legacy_job(a 40)
call(r jobs)
string(JSON njobs LENGTH "${r}" result jobs)
expect_equal("one job" "${njobs}" "1")
string(JSON listed GET "${r}" result jobs 0 id)
expect_equal("listed job" "${listed}" "${a}")
string(JSON record_state GET "${r}" result jobs 0 stages record state)
expect_equal("record stage in the list" "${record_state}" "complete")

# ---- start, poll, stop, resume a fake transcription through the server -------------------------
# Poll `status` through the server until a stage reaches a state (the worker owns the state).
function(poll_state var job stage state)
  foreach(attempt RANGE 300)
    call(polled status "{\"job_id\":\"${job}\"}")
    string(JSON current GET "${polled}" result job stages ${stage} state)
    if(current STREQUAL state)
      set(${var} "${polled}" PARENT_SCOPE)
      return()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
  endforeach()
  message(FATAL_ERROR "${stage} of ${job} never reached '${state}' through serve (now '${current}')")
endfunction()

serve(out rc
  "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"start\",\"params\":{\"job_id\":\"${a}\",\"stage\":\"transcribe\"}}")
expect_equal("exit code" "${rc}" "0")
line_of(l0 "${out}" 0)
string(JSON launch GET "${l0}" result launch)
expect_equal("worker launch" "${launch}" "started")
string(JSON pid GET "${l0}" result worker_pid)
if(pid LESS 1)
  message(FATAL_ERROR "start returned no worker PID: ${l0}")
endif()
poll_state(l1 ${a} transcribe running)
string(JSON polled_pid GET "${l1}" result job stages transcribe pid)
expect_equal("polled worker PID" "${polled_pid}" "${pid}")
# Closing stdin ended that server (rc 0 above) and left the worker running.
wait_for_stage(${a} transcribe running)
worker_pid(still ${a} transcribe)
expect_equal("worker PID after the server exited" "${still}" "${pid}")

call(r stop "{\"job_id\":\"${a}\",\"stage\":\"transcribe\"}")
string(JSON stopped GET "${r}" result state)
expect_equal("stop result" "${stopped}" "paused")
wait_for_stage(${a} transcribe paused)
poll_state(r ${a} transcribe paused)

call(r resume "{\"job_id\":\"${a}\",\"stage\":\"transcribe\"}")
string(JSON launch GET "${r}" result launch)
expect_equal("resume launch" "${launch}" "started")
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 0)
wait_for_stage(${a} transcribe complete)
poll_state(r ${a} transcribe complete)

# ---- diarize and align -------------------------------------------------------------------------
call(r start "{\"job_id\":\"${a}\",\"stage\":\"diarize\"}")
string(JSON launch GET "${r}" result launch)
expect_equal("diarize launch" "${launch}" "started")
wait_for_stage(${a} diarize complete)
call(r align "{\"job_id\":\"${a}\"}")
string(JSON ok GET "${r}" result outcome ok)
expect_equal("align outcome" "${ok}" "ON")
string(JSON changed GET "${r}" result changed)
expect_equal("align changed" "${changed}" "ON")
string(JSON aligned GET "${r}" result aligned_path)
if(NOT EXISTS "${aligned}")
  message(FATAL_ERROR "align reported ${aligned}, which does not exist")
endif()

# ---- limits: nesting depth and line length are refused, and the next line is still served -------
set(next_request "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"protocol_version\"}")
string(REPEAT "[" 100000 deep_open)
string(REPEAT "]" 100000 deep_close)
serve_text(out rc
  "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"jobs\",\"params\":{\"x\":${deep_open}${deep_close}}}\n${next_request}\n")
expect_equal("exit code after a deeply nested line" "${rc}" "0")
count_lines(n "${out}")
expect_equal("responses after a deeply nested line" "${n}" "2")
line_of(l0 "${out}" 0)
expect_error("${l0}" -32600 invalid_request)
string(JSON id0 TYPE "${l0}" id)
expect_equal("deep nesting error id" "${id0}" "NULL")
line_of(l1 "${out}" 1)
string(JSON v GET "${l1}" result version)
expect_equal("request after a deeply nested line is answered" "${v}" "${TINTO_VERSION}")

# Brackets inside strings are not nesting.
string(REPEAT "[" 1000 in_string)
serve(out rc "{\"jsonrpc\":\"2.0\",\"id\":\"${in_string}\",\"method\":\"protocol_version\"}")
line_of(l0 "${out}" 0)
string(JSON v GET "${l0}" result version)
expect_equal("brackets in a string are not nesting" "${v}" "${TINTO_VERSION}")

# A line over 16 MiB (16777216 bytes) is discarded; the next line is answered.
string(REPEAT "a" 1048576 mib)
string(REPEAT "${mib}" 17 huge)
serve_text(out rc "${huge}\n${next_request}\n")
expect_equal("exit code after an oversized line" "${rc}" "0")
count_lines(n "${out}")
expect_equal("responses after an oversized line" "${n}" "2")
line_of(l0 "${out}" 0)
expect_error("${l0}" -32600 invalid_request)
string(JSON id0 TYPE "${l0}" id)
expect_equal("oversized line error id" "${id0}" "NULL")
line_of(l1 "${out}" 1)
string(JSON v GET "${l1}" result version)
expect_equal("request after an oversized line is answered" "${v}" "${TINTO_VERSION}")

# ---- closing stdin never touches a running worker (a stage that is running at EOF) --------------
set(ENV{TINTO_TEST_FAKE_DELAY_MS} 300)
call(r start "{\"job_id\":\"${a}\",\"stage\":\"transcribe\"}")
wait_for_stage(${a} transcribe running)
worker_pid(before ${a} transcribe)
serve(out rc)  # an empty session: stdin closes at once
expect_equal("exit code on immediate EOF" "${rc}" "0")
expect_equal("no output without requests" "${out}" "")
wait_for_stage(${a} transcribe running)
worker_pid(after ${a} transcribe)
expect_equal("worker PID after another server ran and exited" "${after}" "${before}")
expect_command(0 "stopped" stop ${a} --stage transcribe)

# ---- record through the server: a detached worker records into a new job ------------------------
call(r record)
string(JSON rec_job GET "${r}" result job_id)
string(JSON launch GET "${r}" result launch)
expect_equal("record launch" "${launch}" "started")
wait_for_stage(${rec_job} record running)
expect_command(0 "complete" stop ${rec_job} --stage record)

call(r status "{\"job_id\":\"${rec_job}\"}")
string(JSON listed GET "${r}" result job id)
expect_equal("server accepts new timestamp job ID" "${listed}" "${rec_job}")
call(r jobs)
string(JSON first GET "${r}" result jobs 0 id)
string(JSON second GET "${r}" result jobs 1 id)
expect_equal("server lists legacy job first by its UTC instant" "${first}" "${a}")
expect_equal("server lists recent local job second" "${second}" "${rec_job}")

message(STATUS "serve-protocol: ok")
