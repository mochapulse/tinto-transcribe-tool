# Shared helpers for the CLI test scripts (included, not run on its own).
# Expects TINTO_EXE, JOB_FIXTURE and TEST_HOME. A test that needs no microphone and no
# models sets TINTO_EXE to `tinto-fake` (the CLI wired to the test-support services).

function(tinto_run result_var output_var)
  execute_process(COMMAND "${TINTO_EXE}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE
    ENCODING UTF-8  # the executable prints UTF-8 on every platform
    TIMEOUT 60)
  string(CONCAT output "${stdout}" "${stderr}")
  set(${result_var} "${result}" PARENT_SCOPE)
  set(${output_var} "${output}" PARENT_SCOPE)
endfunction()

function(expect_command exit_code expected)
  tinto_run(result output ${ARGN})
  if(NOT "${result}" STREQUAL "${exit_code}" OR NOT output MATCHES "${expected}")
    message(FATAL_ERROR "tinto ${ARGN} returned ${result} (expected ${exit_code} matching '${expected}'): ${output}")
  endif()
endfunction()

# Create a job through the core API: make_job(<var> <seconds> [complete|pending]).
function(make_job var seconds)
  execute_process(COMMAND "${JOB_FIXTURE}" "${TEST_HOME}" ${seconds} ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE id OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT result EQUAL 0 OR id STREQUAL "")
    message(FATAL_ERROR "job-fixture failed (${result})")
  endif()
  set(${var} "${id}" PARENT_SCOPE)
endfunction()

function(job_dir var id)
  set(${var} "${TEST_HOME}/jobs/${id}" PARENT_SCOPE)
endfunction()

# Convert only this finished fixture's directory and metadata to the pre-0.3.1 representation.
function(make_legacy_job var seconds)
  make_job(current ${seconds})
  set(legacy "20201219T120000Z-ab12cd90")
  file(RENAME "${TEST_HOME}/jobs/${current}" "${TEST_HOME}/jobs/${legacy}")
  set(meta "${TEST_HOME}/jobs/${legacy}/job.json")
  file(READ "${meta}" doc)
  string(JSON doc SET "${doc}" id "\"${legacy}\"")
  string(JSON doc SET "${doc}" created "\"2020-12-19T12:00:00Z\"")
  file(WRITE "${meta}" "${doc}")
  set(${var} "${legacy}" PARENT_SCOPE)
endfunction()

# job.json is replaced atomically while workers run. On Windows a plain open can fail for a moment
# during the replace, and file(READ) cannot recover from that, so read through `cmake -E cat` and retry.
function(read_job_json var id)
  foreach(attempt RANGE 100)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${TEST_HOME}/jobs/${id}/job.json"
      RESULT_VARIABLE rc OUTPUT_VARIABLE text ERROR_QUIET)
    if(rc EQUAL 0 AND NOT "${text}" STREQUAL "")  # an empty read is also a miss, never a valid job.json
      break()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.02)
  endforeach()
  set(${var} "${text}" PARENT_SCOPE)
endfunction()

# Read a value from the persisted job.json, e.g. job_field(v ${id} stages record state).
function(job_field var id)
  read_job_json(text ${id})
  string(JSON value GET "${text}" ${ARGN})
  set(${var} "${value}" PARENT_SCOPE)
endfunction()

function(worker_pid var id stage)
  set(file "${TEST_HOME}/jobs/${id}/${stage}.pid")
  if(EXISTS "${file}")
    file(READ "${file}" pid)
    string(STRIP "${pid}" pid)
  else()
    set(pid "")
  endif()
  set(${var} "${pid}" PARENT_SCOPE)
endfunction()

# Wait until job.json holds `state` for the stage and its worker published a PID
# (running) or is gone (anything else).
function(wait_for_stage id stage state)
  foreach(attempt RANGE 300)
    job_field(current ${id} stages ${stage} state)
    worker_pid(pid ${id} ${stage})
    if(current STREQUAL state AND ((state STREQUAL "running" AND NOT pid STREQUAL "") OR
                                   (NOT state STREQUAL "running" AND pid STREQUAL "")))
      return()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
  endforeach()
  message(FATAL_ERROR "${stage} of ${id} never reached '${state}' (now '${current}', pid '${pid}')")
endfunction()

# Number of run directories of a stage (transcribe or diarize).
function(count_runs var id stage)
  file(GLOB entries LIST_DIRECTORIES true "${TEST_HOME}/jobs/${id}/${stage}/*")
  set(count 0)
  foreach(entry ${entries})
    if(IS_DIRECTORY "${entry}")
      math(EXPR count "${count} + 1")
    endif()
  endforeach()
  set(${var} ${count} PARENT_SCOPE)
endfunction()

# Hash of every file below a directory, as one string (changes when any byte,
# name or file count changes).
function(tree_hash var dir)
  file(GLOB_RECURSE files RELATIVE "${dir}" "${dir}/*")
  list(SORT files)
  set(all "")
  foreach(file ${files})
    file(SHA256 "${dir}/${file}" hash)
    string(APPEND all "${file}=${hash};")
  endforeach()
  set(${var} "${all}" PARENT_SCOPE)
endfunction()
