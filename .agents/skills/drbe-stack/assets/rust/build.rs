//! Exposes the repository's `VERSION` file to the code as `env!("PROGRAM_VERSION")`.

use std::{env, fs, path::PathBuf};

fn main() {
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR"));
    let version_file = manifest_dir.join("VERSION");
    println!("cargo:rerun-if-changed={}", version_file.display());

    let raw = fs::read_to_string(&version_file)
        .unwrap_or_else(|e| panic!("cannot read {}: {e}", version_file.display()));
    let version = raw.trim();
    assert!(
        !version.is_empty() && !version.starts_with('v') && !version.contains(char::is_whitespace),
        "VERSION must hold one semver number without a `v` prefix, got {version:?}"
    );
    println!("cargo:rustc-env=PROGRAM_VERSION={version}");
}
