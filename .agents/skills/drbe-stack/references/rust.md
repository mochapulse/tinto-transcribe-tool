# Rust

cargo for builds and locks, rustfmt, clippy, `cargo test`. Rust 1.87 or newer (edition 2024; the
`env::home_dir` that `paths.rs` uses is deprecated before 1.87).
It mirrors [python.md](python.md) one to one: where Python has uv, ruff and mypy, Rust has cargo,
rustfmt and clippy.

```
Cargo.toml   Cargo.lock   build.rs   rustfmt.toml   VERSION   .env.example
src/
├── main.rs            # orchestration and routing; `mod config; mod shared;`
├── config/
│   ├── mod.rs
│   ├── logger.rs      # copied from assets/rust/config/logger.rs
│   ├── paths.rs       # from assets/rust/config/paths.rs: ~/.<package> and every path
│   └── runtime.rs     # TIMEZONE and other runtime constants
├── hal/               # only with hardware: a port trait plus the real implementation
├── <layer>/           # one module (folder with mod.rs) per functional layer
└── shared/            # shared helpers of this subsystem (the stack's `lib/`)
tests/                 # integration tests that go through the binary or the public interface
packaging/             # release packaging sources CI builds from: linux/install.sh, windows/<package>.wxs
install/               # install.sh and install.ps1, run from GitHub with curl | bash or irm | iex
```

- `shared/` replaces `lib/` because `lib` clashes with Rust's `lib.rs` convention.
- Start from `assets/rust/Cargo.toml`: one `[[bin]]` per subsystem. Dev tools live in
  `[dev-dependencies]`, never in `[dependencies]`. Commit `Cargo.lock` (it is a binary).
- **The version.** `Cargo.toml` has no `version`: cargo then uses `0.0.0` and `publish = false`
  blocks publishing to crates.io. `build.rs` reads `VERSION` and exports `PROGRAM_VERSION`; the code
  uses `env!("PROGRAM_VERSION")` (see `main.rs`). Tools that read the manifest version take it from
  `VERSION` explicitly: `cargo deb --deb-version "$(cat VERSION)"`,
  `cargo wix --install-version "$(cat VERSION)"`. Never write a literal version in `Cargo.toml`,
  `.wxs` or CI.
- Commands: `cargo build`, `cargo run`, `cargo test`, `cargo fmt --check`,
  `cargo clippy --all-targets -- -D warnings`. Deploy a release with `cargo build --release --locked`.
- Quality bar: `unsafe_code = "forbid"`, clippy `all` and `pedantic` as warnings in
  `[lints]` (CI turns warnings into errors with `-D warnings`). Allow a lint only with a comment
  that says why.
- Program data lives in `~/.<package>`; call `paths::ensure_dirs()` once at startup, never in
  `static` initializers. Until the program is production-ready, tests and manual runs use
  `<PACKAGE>_HOME` (upper case) pointing at a temporary directory. In tests, do not mutate the
  process environment (`set_var` is `unsafe` in edition 2024 and tests run in parallel): test the
  pure function (`resolve_home`) and use `tempfile::tempdir()`.
- Logging goes through `tracing` macros only, never `println!`/`eprintln!` for diagnostics. User
  output (`--version`, results) may use `println!`. Rust has no function name at log time, so the
  target (module path) replaces `name.func`.
- Errors: functions that can fail return `Result`; libraries use a typed error (`thiserror`),
  `main` may use `anyhow`/`ExitCode`. No `unwrap`/`expect` outside tests and `build.rs`.
- Type everything explicitly at public boundaries; document every public item with `///`
  (`# Errors` for fallible functions), the Rust counterpart of Google-style docstrings.
- Secrets come from `.env` (git-ignored; `.env.example` committed), read once in `config/`.
- Imports use the crate path (`crate::config::paths`), never `#[path]` tricks.
- A cargo workspace only when two subsystems have conflicting dependencies or need separate
  release artifacts, and as a recorded decision.

## Releases and installers

The release workflow runs on a `v<VERSION>` tag (see [drbe-git-flow](../../drbe-git-flow/SKILL.md)).

- Checks first: the tag equals `v$(cat VERSION)`, and the tagged commit is on `main`.
- Targets: `x86_64-unknown-linux-gnu` and `x86_64-pc-windows-msvc`; add others only when asked.
- Linux: a `.deb` with [cargo-deb](https://github.com/kornelski/cargo-deb)
  (`cargo deb --deb-version "$(cat VERSION)"`, output `target/debian/`; metadata in
  `[package.metadata.deb]`), plus a `.tar.gz` with the binary and `packaging/linux/install.sh`.
- Windows: an `.msi` with [cargo-wix](https://github.com/volks73/cargo-wix)
  (`cargo wix init` writes the `.wxs` once; build with `--install-version "$(cat VERSION)"`,
  output `target\wix\`), plus a `.zip` with the binary. cargo-wix needs the WiX Toolset; the
  `windows-latest` runner image only carries v3.14.1, so install the one the project targets in
  a workflow step.
- Publish `SHA256SUMS` and create the GitHub Release from the tag with generated notes.
- `install/install.sh` and `install/install.ps1` need no clone: they install the latest release by
  default, `--release <tag>` a given one, and `--main` or `--<branch>` build that branch's last
  commit, so installers can be tested without a release. `packaging/` is never run from GitHub.
- A daemon on Linux follows [deploy](deploy.md): systemd unit in `daemon/`, never Docker when
  hardware is involved.

## Sources

- The Cargo Book, manifest: `version` defaults to `0.0.0`, `publish`, `[lints]` tables.
  https://doc.rust-lang.org/cargo/reference/manifest.html
- cargo-deb README (`--deb-version`, `[package.metadata.deb]`).
  https://github.com/kornelski/cargo-deb
- cargo-wix README and docs (`--install-version`, WiX requirements).
  https://github.com/volks73/cargo-wix
- Rust 1.87 release notes: `env::home_dir` is undeprecated (the MSRV floor).
  https://doc.rust-lang.org/stable/releases.html#version-1870-2025-05-15
- Cargo Book, workspaces (when a workspace is justified).
  https://doc.rust-lang.org/cargo/reference/workspaces.html
- Rust API Guidelines: C-FAILURE (`# Errors` doc sections) and C-GOOD-ERR (typed errors).
  https://rust-lang.github.io/api-guidelines/
- Clippy lint groups (`all`, `pedantic`).
  https://doc.rust-lang.org/clippy/lints.html
- thiserror and anyhow READMEs (typed errors in libraries, `anyhow` in `main`).
  https://github.com/dtolnay/thiserror and https://github.com/dtolnay/anyhow
