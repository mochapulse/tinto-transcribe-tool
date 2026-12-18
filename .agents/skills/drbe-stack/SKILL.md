---
name: drbe-stack
description: "Trigger: start a project, add a subsystem, scaffold code, choose a tool, database, layout, entry point, logger, or deployment method. Applies the preferred layout, tools, stack, logger, language, and version rules. Skip when an existing repository's own conventions already answer the question."
when_to_use: >-
  Load this skill before creating a new project or subsystem, or when choosing
  tools or infrastructure. Examples: “start a FastAPI service,” “add a React
  dashboard,” “set up the C++ build,” “add the logger,” “how should I deploy
  this?”, “where does the entry point go?” Skip pure reviews, explanations,
  and Git-only tasks. Combine with drbe-ODD-methodology when the work is
  more than a trivial change.
---

# Stack and conventions

How this developer builds software. Apply it to **new** code. In an existing repository its own
conventions win; never migrate layout, tools, or language unless asked.

## Rules

- **Language.** Code and code comments are always English: identifiers, comments, docstrings, log
  and error messages. Documentation (README, docs, ODD plans) is English by default and Spanish
  only when the user says so explicitly. A user interface in Spanish is exempt: its visible text may
  be Spanish, while its code and comments stay English. Do not translate existing code unasked.
- **Version.** The `VERSION` file at the repository root is the only source of the version (see
  [drbe-git-flow](../drbe-git-flow/SKILL.md)). Manifests read it (Rust: `build.rs`); they never hold a literal
  version, and subsystems have no versions of their own. Each reference shows how.
- **Subsystems.** One subsystem is `src/<package>/` for every language (C/C++ may use `src/` with
  the layout in [cpp](references/cpp.md); a Rust crate is `src/` itself, see [rust](references/rust.md)). Typical folders: `config/`, `lib/`, one folder per
  functional layer, and `hal/` only when the subsystem talks to hardware.
- **Entry points.** Python: `__main__.py` calls `main()` from `main.py`. Rust: `src/main.rs`.
  TypeScript: `main.ts`, or `main.tsx` plus `index.html` for a UI. C/C++: `main.cpp` or `main.c`. Every entry point is a real
  runnable program, not a stub that prints instructions.
- **Program home.** Every program keeps all its data (databases, config, caches, logs, state) in
  `~/.<program>`. Resolve it in one module (`config/paths`), create it on first run and never at
  import time, and write nowhere else unless the user chooses a path. If the program also keeps a
  project-local `.<program>/` folder, use `~/.<program>-config` for the global home. It does not
  apply to Docker, where data lives in volumes, or to systemd daemons, whose home is the service
  user's.
- **Real home only when mature.** Tests, checks and manual runs during development never create or
  write the real `~/.<program>`. The `paths` module honors a `<PROGRAM>_HOME` environment variable
  (for example `ITEMS_API_HOME`); tests set it to a temporary directory and manual runs point it at
  a temporary or git-ignored folder. Exercise the real `~/.<program>` only when the program is
  ready, or mature enough, for production, and say so explicitly in the plan or the task. A
  published GitHub release (see [drbe-git-flow](../drbe-git-flow/SKILL.md)) is enough
  to treat the released version as mature; before the first release, assume it is not. Small
  development tasks and their acceptance criteria never need it.
- **Logger.** Use the logger in `assets/` and never `print` or bare `console.log`. Copy it into
  `config/` and use it as `log = get_logger(__name__)`, `getLogger("<package>.<module>")`, or in Rust `config::logger::init()` plus `tracing` macros. Output:
  `[YYYY-MM-DD HH:MM:SS.mmm] LEVEL name.func message` on stderr, colors off with `NO_COLOR`. For
  another language, port the format and behavior; do not invent a new one. If the repository already
  has a logger, ask before replacing it.
- **Tools.** Python with uv, pytest, ruff, and strict mypy. Rust with cargo, rustfmt, and clippy.
  TypeScript with pnpm, vitest, eslint, and
  prettier. C/C++ with CMake, presets, and clangd. No `requirements.txt`, no npm or yarn lockfile.
  Release packaging sources (what CI builds the release artifacts from) go in `packaging/`, the
  self-contained install scripts that users run from GitHub with `curl | bash` or `irm | iex` in
  `install/`, systemd units in `daemon/`, and Dockerfiles in `container/`.
- **Libraries.** When a maintained library is the usual choice for a job, install it with the
  project's package manager (uv, pnpm) instead of writing the code by hand on the standard library.
  Ask when the choice matters.
- **Web stack.** Vite + React frontend, FastAPI backend. See [web](references/web.md).
- **Data.** SQLite for projects with little data, accessed through SQLModel with Alembic migrations.
  PostgreSQL with TimescaleDB for time series.
- **Deployment.** Docker with Compose is recommended only for a web stack. If the project depends on
  USB, drivers, or peripherals, do not use Docker for any part of it: run daemons under systemd. See
  [deploy](references/deploy.md). It is a recommendation; follow the user if they choose otherwise.

## References

Read only the ones for the language or concern at hand.

| File | Read when |
|------|-----------|
| [references/python.md](references/python.md) | Python subsystem, uv, FastAPI entry point |
| [references/rust.md](references/rust.md) | Rust subsystem, cargo, installers |
| [references/typescript.md](references/typescript.md) | TypeScript or Vite + React subsystem |
| [references/cpp.md](references/cpp.md) | C or C++ build, CMake, clangd |
| [references/web.md](references/web.md) | Web stack, database choice |
| [references/deploy.md](references/deploy.md) | Docker or systemd decision |

## Assets

Copy a file and always replace its `<project>`, `<package>`, and `<user>` placeholders, including
the ones in comments and docstrings.

| Asset | Destination |
|-------|-------------|
| `assets/python/logger.py`, `runtime.py`, `paths.py` | `src/<package>/config/` |
| `assets/python/pyproject.toml` | repository root |
| `assets/rust/config/*.rs` (logger, paths, runtime, mod) | `src/config/` |
| `assets/rust/main.rs`, `assets/rust/shared/mod.rs` | `src/` and `src/shared/` |
| `assets/rust/Cargo.toml`, `build.rs`, `rustfmt.toml` | repository root |
| `assets/typescript/logger.ts`, `runtime.ts`, `paths.ts` | `src/<package>/config/` |
| `assets/typescript/tsconfig.json`, `vite.config.ts` | `src/<package>/` |
| `assets/cpp/CMakeLists.txt`, `CMakePresets.json`, `.clangd` | repository root |
| `assets/deploy/compose.yaml` | repository root |
| `assets/deploy/app.service` | `daemon/<package>.service` |

Apart from replacing the placeholders, copy the loggers without edits. A new logger fix goes into
this skill first, then into repositories.
