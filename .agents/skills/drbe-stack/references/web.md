# Web stack

Frontend: Vite + React with TypeScript, see [typescript](typescript.md). Backend: FastAPI, see
[python](python.md).

```
src/
├── <backend>/         # FastAPI subsystem (Python layout)
│   ├── main.py        # app = FastAPI(...) and main() that runs uvicorn
│   ├── api/           # routers
│   ├── db/            # connections and queries
│   └── config/
└── <frontend>/        # Vite + React subsystem (TypeScript layout)
    ├── main.tsx   index.html   vite.config.ts
    └── config/   views/   lib/
```

- Create the app with `FastAPI(version=importlib.metadata.version("<project>"))`.
- Frontend talks to the backend through one typed client in `lib/`; the API base URL comes from
  configuration, never hard-coded.
- Keep CORS closed by default and open only the known frontend origin in development.

## Database

| Data | Use |
|------|-----|
| Little data: projects, settings, metadata | SQLite through SQLModel, one file whose path comes from `config/paths.py` |
| Time series: measurements, events with timestamps | PostgreSQL with TimescaleDB, as hypertables |

A project may use both. Do not store time series in SQLite.

SQLite access goes through SQLModel, and schema changes are Alembic migrations committed to the
repository. Install both with `uv add sqlmodel alembic`. For PostgreSQL no ORM is mandated; ask when
the choice matters. Its schema changes are versioned migrations too.

In general, prefer a maintained library installed with uv over hand-written standard library code
when one is the usual choice, and ask when the choice matters.

Deployment: [deploy](deploy.md).
