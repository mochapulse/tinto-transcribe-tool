//! Filesystem paths. Everything the program writes lives under `~/.<package>`.
//!
//! Resolve every path here and nowhere else. Nothing is created until [`ensure_dirs`] is called
//! once at startup. Set `<PACKAGE>_HOME` (upper case) to use another directory, as tests and
//! development runs must do until the program is production-ready.

use std::{
    env,
    ffi::OsString,
    fs, io,
    path::{Path, PathBuf},
};

/// Program name; also the suffix of the home directory.
pub const PROGRAM: &str = "<package>";
// Use format!(".{PROGRAM}-config") when the program also keeps a project-local ".<package>/" folder.

/// Name of the environment variable that overrides the program home.
#[must_use]
pub fn home_env() -> String {
    format!("{}_HOME", PROGRAM.to_uppercase())
}

fn resolve_home(override_dir: Option<OsString>, user_home: Option<PathBuf>) -> PathBuf {
    if let Some(dir) = override_dir.filter(|d| !d.is_empty()) {
        let dir = PathBuf::from(dir);
        return match (dir.strip_prefix("~"), &user_home) {
            (Ok(rest), Some(user)) => user.join(rest),
            _ => dir,
        };
    }
    user_home
        .unwrap_or_else(|| PathBuf::from("."))
        .join(format!(".{PROGRAM}"))
}

/// Program home: `$<PACKAGE>_HOME` when set, otherwise `~/.<package>`.
#[must_use]
pub fn home() -> PathBuf {
    resolve_home(env::var_os(home_env()), env::home_dir())
}

/// Directory for databases.
#[must_use]
#[allow(dead_code, reason = "template helper for later layers")]
pub fn db_dir() -> PathBuf {
    home().join("db")
}

/// Directory for caches.
#[must_use]
#[allow(dead_code, reason = "template helper for later layers")]
pub fn cache_dir() -> PathBuf {
    home().join("cache")
}

/// Directory for log files.
#[must_use]
#[allow(dead_code, reason = "template helper for later layers")]
pub fn log_dir() -> PathBuf {
    home().join("logs")
}

fn create_under(home: &Path) -> io::Result<()> {
    for sub in ["db", "cache", "logs"] {
        fs::create_dir_all(home.join(sub))?;
    }
    Ok(())
}

/// Create the program home and its subdirectories without touching existing content.
///
/// # Errors
///
/// Returns the I/O error of the first directory that cannot be created.
pub fn ensure_dirs() -> io::Result<PathBuf> {
    let home = home();
    create_under(&home)?;
    Ok(home)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_home_is_dot_program_under_user_home() {
        let got = resolve_home(None, Some(PathBuf::from("/u")));
        assert_eq!(got, PathBuf::from("/u").join(format!(".{PROGRAM}")));
    }

    #[test]
    fn override_wins_and_expands_tilde() {
        assert_eq!(
            resolve_home(Some("/x".into()), Some("/u".into())),
            PathBuf::from("/x")
        );
        assert_eq!(
            resolve_home(Some("~/d".into()), Some("/u".into())),
            PathBuf::from("/u/d")
        );
        assert_eq!(
            resolve_home(Some(OsString::new()), Some("/u".into())),
            PathBuf::from("/u").join(format!(".{PROGRAM}"))
        );
    }

    #[test]
    fn home_env_is_upper_case_program_home() {
        assert_eq!(home_env(), format!("{}_HOME", PROGRAM.to_uppercase()));
    }

    #[test]
    fn create_under_makes_subdirs_and_is_idempotent() {
        let tmp = tempfile::tempdir().unwrap();
        let home = tmp.path().join("h");
        assert!(!home.exists(), "nothing exists before create_under");
        create_under(&home).unwrap();
        fs::write(home.join("db").join("keep"), b"x").unwrap();
        create_under(&home).unwrap();
        for sub in ["db", "cache", "logs"] {
            assert!(home.join(sub).is_dir());
        }
        assert!(home.join("db").join("keep").exists());
    }
}
