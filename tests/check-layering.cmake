# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# Layering check (T25): entrypoints reach the core only through app/.
#   core <- app <- cli, ui, sandbox
# Every source under the entrypoint directories may include `tinto/app/...` headers and its
# own, but never a core header (`tinto/<name>.hpp` outside `tinto/app/`) and never core/vendor.
#
# Usage: cmake -DSOURCE_DIR=<repo root> [-DEXTRA_DIRS="<dir>;<dir>"] -P check-layering.cmake
# EXTRA_DIRS adds directories to scan (used by the mutation check).
if(NOT SOURCE_DIR)
  message(FATAL_ERROR "check-layering: SOURCE_DIR is required")
endif()

set(roots "${SOURCE_DIR}/cli" "${SOURCE_DIR}/ui" "${SOURCE_DIR}/tools/sandbox")
if(EXTRA_DIRS)
  list(APPEND roots ${EXTRA_DIRS})
endif()

set(violations "")
set(scanned 0)
foreach(root IN LISTS roots)
  if(NOT IS_DIRECTORY "${root}")
    continue()
  endif()
  file(GLOB_RECURSE files "${root}/*.cpp" "${root}/*.hpp" "${root}/*.h" "${root}/*.cc")
  foreach(file IN LISTS files)
    # Skip a UI web toolchain tree if one ever lives under ui/.
    if(file MATCHES "/node_modules/")
      continue()
    endif()
    math(EXPR scanned "${scanned} + 1")
    file(STRINGS "${file}" lines REGEX "^[ \t]*#[ \t]*include")
    foreach(line IN LISTS lines)
      # tinto/<header> that is not under tinto/app/ is a core header; nlohmann and other
      # vendored headers come from core/vendor and are not an entrypoint concern either.
      if(line MATCHES "[\"<]tinto/[^\">]*[\">]" AND NOT line MATCHES "[\"<]tinto/app/")
        string(APPEND violations "  ${file}: ${line}\n")
      elseif(line MATCHES "[\"<]nlohmann/")
        string(APPEND violations "  ${file}: ${line}\n")
      endif()
    endforeach()
  endforeach()
endforeach()

if(scanned EQUAL 0)
  message(FATAL_ERROR "check-layering: no source files found under ${SOURCE_DIR}; the check is vacuous")
endif()
if(violations)
  message(FATAL_ERROR "check-layering: entrypoints must include app/ headers only, not core/:\n${violations}")
endif()
message(STATUS "check-layering: ${scanned} files scanned, no core includes")
