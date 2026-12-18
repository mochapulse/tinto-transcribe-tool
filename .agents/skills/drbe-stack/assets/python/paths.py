"""Filesystem paths. Everything the program writes lives under ``~/.<package>``.

Resolve every path here and nowhere else. Nothing is created at import time: call
``ensure_dirs()`` once at startup. Set ``<PACKAGE>_HOME`` (upper case) to use another directory,
as tests and development runs must do until the program is production-ready.
"""

import os
from pathlib import Path

PROGRAM = "<package>"
# Use f".{PROGRAM}-config" when the program also keeps a project-local ".<package>/" folder.
_HOME_NAME = f".{PROGRAM}"
HOME_ENV = f"{PROGRAM.upper()}_HOME"


def home() -> Path:
    """Return the program home: ``$<PACKAGE>_HOME`` when set, otherwise ``~/.<package>``."""
    override = os.environ.get(HOME_ENV)
    if override:
        return Path(override).expanduser()
    return Path.home() / _HOME_NAME


def db_dir() -> Path:
    """Return the directory for databases."""
    return home() / "db"


def cache_dir() -> Path:
    """Return the directory for caches."""
    return home() / "cache"


def log_dir() -> Path:
    """Return the directory for log files."""
    return home() / "logs"


def ensure_dirs() -> Path:
    """Create the program home and its subdirectories without touching existing content.

    Returns:
        The program home directory.
    """
    for directory in (home(), db_dir(), cache_dir(), log_dir()):
        directory.mkdir(parents=True, exist_ok=True)
    return home()
