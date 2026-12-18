//! Entry point: orchestration and routing only.

mod config;
mod shared;

use config::{logger, paths};
use tracing::info;

/// Program version, read from the repository's `VERSION` file at build time.
const VERSION: &str = env!("PROGRAM_VERSION");

fn main() -> std::process::ExitCode {
    if std::env::args()
        .nth(1)
        .is_some_and(|arg| arg == "--version" || arg == "-V")
    {
        println!("{} {VERSION}", env!("CARGO_PKG_NAME"));
        return std::process::ExitCode::SUCCESS;
    }

    logger::init();
    match paths::ensure_dirs() {
        Ok(home) => {
            info!(
                "{} {VERSION} started, home {}",
                env!("CARGO_PKG_NAME"),
                home.display()
            );
            std::process::ExitCode::SUCCESS
        }
        Err(err) => {
            tracing::error!("cannot create the program home: {err}");
            std::process::ExitCode::FAILURE
        }
    }
}
