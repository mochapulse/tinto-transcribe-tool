# C and C++

CMake with presets, Ninja, clangd. C++23 and C17 by default; use an older standard only when the
target toolchain requires it, and record why.

```
CMakeLists.txt   CMakePresets.json   .clangd   VERSION
src/
├── main.cpp           # or main.c
├── config/            # logger, constants
└── <layer>/
include/<package>/     # public headers, only for a library
tests/                 # CTest
cmake/                 # modules
build/<preset>/        # generated, git-ignored
```

- Start from `assets/cpp/`. Keep `CMAKE_EXPORT_COMPILE_COMMANDS ON`; `.clangd` points at
  `build/debug`, so configure the `debug` preset before opening the editor.
- Commands: `cmake --preset debug`, `cmake --build --preset debug`, `ctest --preset debug`.
  Ninja must be installed.
- The version comes from `VERSION`: CMake reads it, reconfigures when it changes, and generates
  `version.hpp`. Never write the version in `project()` or in source.
- The program keeps its data in `~/.<program>` (`%USERPROFILE%` on Windows), resolved in one
  `config/` module and created on first run, never in a static initializer.
- Warnings on (`-Wall -Wextra -Wpedantic`). No formatting style is imposed; follow `.clang-format` when
  the repository has one.
- A C or C++ logger is not provided yet. Port the format from `SKILL.md` (see
  `assets/python/logger.py`), and add the port to this skill when it settles.
