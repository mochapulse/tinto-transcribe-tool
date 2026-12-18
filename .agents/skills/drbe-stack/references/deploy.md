# Deployment

```
Does the project depend on USB, drivers, or peripherals?
├── yes → no Docker. Run daemons under systemd.
└── no  → is it a web stack?
          ├── yes → recommend Docker with Compose.
          └── no  → plain install script or systemd; Docker only if the user asks.
```

A mixed project (web plus hardware) counts as hardware: nothing runs in Docker. This is a
recommendation; if the user chooses otherwise, follow them.

## Docker and Compose (web stack)

- Start from `assets/deploy/compose.yaml` at the repository root; Dockerfiles go in `container/`.
- Services: `db` (TimescaleDB, only when there is time-series data), `backend`, `frontend`.
- The version tag comes from `VERSION`: `VERSION=$(cat VERSION) docker compose up --build`. Never write
  a version in a deploy file.
- Secrets live in `.env` (git-ignored). Pin exact image tags for anything that ships.

## systemd (hardware)

- Start from `assets/deploy/app.service`, saved as `daemon/<package>.service`.
- Install with `sudo cp daemon/<package>.service /etc/systemd/system/` and
  `sudo systemctl enable --now <package>`; read logs with `journalctl -u <package>`.
- Run as a dedicated user, add it to the groups that own the devices (`dialout`, `plugdev`, ...), and
  prefer udev rules over running as root.
- Packaging sources go in `packaging/` (what CI turns into release artifacts) and the scripts users
  run from GitHub with `curl | bash` or `irm | iex` in `install/`. A database, when needed, is the
  system's PostgreSQL package, not a container.
