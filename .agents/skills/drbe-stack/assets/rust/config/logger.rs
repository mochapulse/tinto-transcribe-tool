//! Cross-platform colored logger with module context.
//!
//! Output on stderr: `[YYYY-MM-DD HH:MM:SS.mmm] LEVEL target message`. The timestamp timezone is
//! `TIMEZONE` in `config/runtime.rs` (UTC when the zone is unknown). Colors are off when
//! `NO_COLOR` is set, forced on with `FORCE_COLOR`, and otherwise on only for a terminal.
//!
//! ```ignore
//! use tracing::info;
//!
//! config::logger::init();
//! info!("started");
//! ```
//!
//! Never use `println!` or `eprintln!` for diagnostics: log with `tracing` macros. Rust has no
//! function name at log time, so the target (module path) replaces the Python logger's `name.func`.

use std::{
    env,
    ffi::OsString,
    fmt,
    io::{self, IsTerminal},
};

use chrono::{DateTime, Utc};
use chrono_tz::Tz;
use tracing::{Event, Level, Subscriber};
use tracing_subscriber::{
    fmt::{
        FmtContext,
        format::{FormatEvent, FormatFields, Writer},
    },
    registry::LookupSpan,
};

use super::runtime;

const RESET: &str = "\x1b[0m";
const DIM: &str = "\x1b[2m";

fn level_style(level: Level) -> (&'static str, &'static str) {
    match level {
        Level::ERROR => ("ERROR", "\x1b[31m"),
        Level::WARN => ("WARNING", "\x1b[33m"),
        Level::INFO => ("INFO", "\x1b[35m"),
        Level::DEBUG => ("DEBUG", "\x1b[90m"),
        Level::TRACE => ("TRACE", "\x1b[90m"),
    }
}

/// Resolve a timezone name, falling back to UTC when it is unknown.
#[must_use]
pub fn parse_timezone(name: &str) -> Tz {
    name.parse().unwrap_or(Tz::UTC)
}

/// Format an instant as `YYYY-MM-DD HH:MM:SS.mmm` in `tz`.
#[must_use]
pub fn format_timestamp(instant: DateTime<Utc>, tz: Tz) -> String {
    instant
        .with_timezone(&tz)
        .format("%Y-%m-%d %H:%M:%S%.3f")
        .to_string()
}

fn color_enabled(no_color: Option<OsString>, force_color: Option<OsString>, is_tty: bool) -> bool {
    if no_color.is_some_and(|v| !v.is_empty()) {
        return false;
    }
    if force_color.is_some_and(|v| !v.is_empty()) {
        return true;
    }
    #[cfg(windows)]
    {
        let _ = is_tty;
        enable_ansi_support::enable_ansi_support().is_ok()
    }
    #[cfg(not(windows))]
    {
        is_tty
    }
}

fn supports_color() -> bool {
    color_enabled(
        env::var_os("NO_COLOR"),
        env::var_os("FORCE_COLOR"),
        io::stderr().is_terminal(),
    )
}

/// Event formatter producing the project's single log line format.
pub struct Formatter {
    use_color: bool,
    tz: Tz,
}

impl Formatter {
    /// Build a formatter; `use_color` adds ANSI codes to the level and target.
    #[must_use]
    pub fn new(use_color: bool) -> Self {
        Self {
            use_color,
            tz: parse_timezone(runtime::TIMEZONE),
        }
    }
}

impl<S, N> FormatEvent<S, N> for Formatter
where
    S: Subscriber + for<'a> LookupSpan<'a>,
    N: for<'a> FormatFields<'a> + 'static,
{
    fn format_event(
        &self,
        ctx: &FmtContext<'_, S, N>,
        mut writer: Writer<'_>,
        event: &Event<'_>,
    ) -> fmt::Result {
        let meta = event.metadata();
        let (name, color) = level_style(*meta.level());
        let stamp = format_timestamp(Utc::now(), self.tz);
        if self.use_color {
            write!(
                writer,
                "[{stamp}] {color}{name}{RESET} {DIM}{}{RESET} ",
                meta.target()
            )?;
        } else {
            write!(writer, "[{stamp}] {name} {} ", meta.target())?;
        }
        ctx.field_format().format_fields(writer.by_ref(), event)?;
        writeln!(writer)
    }
}

/// Install the global logger on stderr at `DEBUG`. Calling it again is a no-op.
pub fn init() {
    init_with(Level::DEBUG);
}

/// Install the global logger on stderr with a maximum level. Calling it again is a no-op.
pub fn init_with(level: Level) {
    let _ = tracing_subscriber::fmt()
        .event_format(Formatter::new(supports_color()))
        .with_writer(io::stderr)
        .with_max_level(level)
        .try_init();
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, Mutex};

    use chrono::{NaiveDateTime, TimeZone};

    use super::*;

    #[derive(Clone, Default)]
    struct Buf(Arc<Mutex<Vec<u8>>>);

    impl io::Write for Buf {
        fn write(&mut self, data: &[u8]) -> io::Result<usize> {
            self.0.lock().unwrap().extend_from_slice(data);
            Ok(data.len())
        }
        fn flush(&mut self) -> io::Result<()> {
            Ok(())
        }
    }

    fn capture(use_color: bool, message: impl FnOnce()) -> String {
        let buf = Buf::default();
        let writer = buf.clone();
        let subscriber = tracing_subscriber::fmt()
            .event_format(Formatter::new(use_color))
            .with_writer(move || writer.clone())
            .with_max_level(Level::TRACE)
            .finish();
        tracing::subscriber::with_default(subscriber, message);
        let bytes = buf.0.lock().unwrap().clone();
        String::from_utf8(bytes).unwrap()
    }

    #[test]
    fn line_has_timestamp_level_target_and_message() {
        let out = capture(false, || tracing::info!(target: "pkg.mod", "hello"));
        let (stamp, rest) = out.strip_prefix('[').unwrap().split_once("] ").unwrap();
        assert!(
            NaiveDateTime::parse_from_str(stamp, "%Y-%m-%d %H:%M:%S%.3f").is_ok(),
            "{stamp}"
        );
        assert_eq!(rest, "INFO pkg.mod hello\n");
    }

    #[test]
    fn warn_is_printed_as_warning() {
        let out = capture(false, || tracing::warn!(target: "t", "w"));
        assert!(out.contains("] WARNING t w\n"), "{out}");
    }

    #[test]
    fn color_wraps_level_and_target_only_when_enabled() {
        let plain = capture(false, || tracing::info!(target: "t", "m"));
        let colored = capture(true, || tracing::info!(target: "t", "m"));
        assert!(!plain.contains('\x1b'));
        assert!(
            colored.contains("\x1b[35mINFO\x1b[0m \x1b[2mt\x1b[0m m"),
            "{colored}"
        );
    }

    #[test]
    fn no_color_beats_force_color_and_tty() {
        let set = || Some(OsString::from("1"));
        assert!(!color_enabled(set(), set(), true));
        assert!(color_enabled(None, set(), false));
        assert!(!color_enabled(Some(OsString::new()), None, false) || cfg!(windows));
    }

    #[test]
    fn unknown_timezone_falls_back_to_utc_and_known_zone_is_applied() {
        assert_eq!(parse_timezone("Not/AZone"), Tz::UTC);
        let noon_utc = Utc.with_ymd_and_hms(2026, 12, 17, 12, 0, 0).unwrap();
        assert_eq!(
            format_timestamp(noon_utc, parse_timezone("America/Bogota")),
            "2026-12-17 07:00:00.000"
        );
        assert_eq!(
            format_timestamp(noon_utc, Tz::UTC),
            "2026-12-17 12:00:00.000"
        );
    }
}
