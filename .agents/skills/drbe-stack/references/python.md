# Python

uv for environments and locks, hatchling to build, pytest, ruff, strict mypy. Python 3.12 or newer.

```
pyproject.toml   uv.lock   VERSION   .env.example
src/<package>/
├── __init__.py
├── __main__.py        # from <package>.main import main; main()
├── main.py            # orchestration and routing, def main() -> None
├── config/
│   ├── __init__.py
│   ├── logger.py      # copied from assets/python/logger.py
│   ├── paths.py       # from assets/python/paths.py: ~/.<package> and every path
│   └── runtime.py     # TIMEZONE and other runtime constants
├── hal/               # only with hardware: port.py plus the real implementation
├── <layer>/           # one subpackage per functional layer
└── lib/               # shared helpers of this subsystem
tests/
```

- Start from `assets/python/pyproject.toml`: one `[project.scripts]` entry and one wheel package per
  subsystem. Dev tools live in the `dev` dependency group, never in `dependencies`.
- The version is `dynamic`, read from `VERSION` by hatchling. Read it at runtime with
  `importlib.metadata.version("<project>")`.
- Commands: `uv sync`, `uv run <package>`, `uv run pytest`, `uv run ruff check`, `uv run mypy`.
  Deploy with `uv sync --frozen --no-dev`.
- Program data lives in `~/.<package>`; call `paths.ensure_dirs()` once at startup. Never create
  directories at import time. Until the program is production-ready, tests and manual runs set
  `<PACKAGE>_HOME` to a temporary directory (in pytest: `monkeypatch.setenv` with `tmp_path` in a
  `conftest.py` fixture), so they never touch the real home.
- Type hints everywhere and Google-style docstrings. Paths and settings from `config/`, secrets from
  `.env` (git-ignored; `.env.example` committed).
- No `sys.path` edits. Import with the package name, for example `from <package>.hal.port import Port`.
- A uv workspace only when two subsystems have conflicting dependencies, and as a recorded decision.
