# `tinto serve` protocol

`tinto serve` is the transport between `tinto` and a user interface. The UI starts it as a child
process and talks to it over the child's stdin and stdout. There is no network port and no
resident daemon.

- **Framing.** Line-delimited JSON-RPC 2.0: one request per line on stdin, one response per line
  on stdout (preceded by [progress notifications](#long-calls-and-progress) only when asked
  for), both UTF-8, lines end in `\n` (a trailing `\r` is ignored). Empty lines are ignored.
  stdout carries protocol lines only; stderr is free text for humans.
- **Lifetime.** The server answers requests one at a time, in order, and exits with code 0 when
  stdin reaches end of file. Closing stdin never stops, signals or changes a running stage worker:
  workers are separate `tinto` processes (record, transcribe, diarize) that keep running. Progress
  is read from the job store with `status` and `jobs`.
- **Results are the `--json` documents.** The `result` of a method is exactly the JSON that the
  matching command prints with `--json` (`tinto status <id> --json`, ...). Every result carries
  `schema_version`. A use case that fails is still a `result`: check `outcome.ok`, `outcome.error_kind`
  (`none`, `usage`, `failed`) and `outcome.message`. The JSON-RPC `error` member is for protocol
  problems only.
- **Requests.** `params` is an object whose fields are those of the request structs below. Unknown
  or mistyped fields are an `invalid_params` error. Notifications (no `id`) are executed and get no
  response. Batches (arrays) are not supported.

## Versions

There is no compatibility layer. A client built for another `tinto` version must stop.
Call `protocol_version` first:

```json
{"jsonrpc":"2.0","id":1,"method":"protocol_version","params":{"version":"0.3.1","schema_version":1}}
{"jsonrpc":"2.0","id":1,"result":{"schema_version":1,"version":"0.3.1"}}
```

`version` is the content of the `VERSION` file the server was built from and `schema_version` is
the version of the JSON schema (bumped when a field changes meaning). Both params are optional; when
given and different from the server's, the response is the `version_mismatch` error (code -32010)
with the server's `version` and `schema_version` in `error.data`:

```json
{"jsonrpc":"2.0","id":1,"error":{"code":-32010,"message":"this client was built for another tinto version (server: tinto 0.3.1, schema 1); there is no compatibility layer, install the matching version","data":{"name":"version_mismatch","version":"0.3.1","schema_version":1}}}
```

## Methods

| Method | Params | Result (same as) |
| --- | --- | --- |
| `protocol_version` | `version`, `schema_version` (optional) | `{version, schema_version}` |
| `jobs` | none | `tinto jobs --json` |
| `status` | `job_id` | `tinto status <id> --json` |
| `rename` | `job_id`, `name` | `tinto rename <id> --name N --json` |
| `delete` | `job_id`; optional `target` (`transcript`, `audio`; default the whole job) | `tinto delete <id> [transcript\|audio] --json` |
| `restore` | `job_id`; optional `target` (`job`, `transcript`, `audio`; default the newest deletion), `trash_id` (that entry only) | `tinto restore <id> [transcript\|audio] --json` |
| `start`, `resume` | `job_id`, `stage` (`record`, `transcribe`, `diarize`); optional `model`, `lang`, `threads`, `speakers`, `source`, `device` | `tinto start\|resume <id> --stage S --json` |
| `stop` | `job_id`, `stage` | `tinto stop <id> --stage S --json` |
| `align` | `job_id`; optional `transcribe_run`, `diarize_run` | `tinto align <id> --json` |
| `record` | optional `source` (`input`, `system`, `both`), `device`, `job_id`, `process`, `name` | `tinto record --json` |
| `calibrate` | optional `lazy`, `verify`, `clip` | `tinto calibrate --json` (see the note below) |
| `init` | optional `skip_models`, `lazy`, `verify`, `clip` | `tinto init --json` (see [Long calls and progress](#long-calls-and-progress)) |
| `subscribe_progress` | `enabled` (boolean) | `{enabled}` |
| `health` | optional `detailed` (verify checksums, like `doctor`) | `tinto health --json` |
| `cuda_setup` | optional `install`, `expected_bytes` | `tinto init --cuda --json`; see [CUDA setup](#cuda-setup) |
| `trash` | none | no command; see [Delete and restore](#delete-and-restore) |
| `devices` | none | no command; see [Input devices](#input-devices) |
| `runs` | `job_id` | no command; see [Runs of a job](#runs-of-a-job) |

Job and run IDs are opaque strings. New directories use the machine's local date and time with
millisecond precision, for example `2026-12-21_08-19-34.123`. Existing UTC IDs with a random suffix
remain valid. The `jobs` result is ordered by the stored creation instant, oldest first. Its `created`
field and the corresponding `status` field retain UTC ISO 8601 timestamps, with milliseconds for new
jobs. The human-readable CLI displays the local creation time with an explicit offset.

`start`, `resume` and `record` always launch a detached worker and return at once with `launch`
(`started` or `starting`), `worker_pid` and `log_path`; `foreground: true` is rejected with
`invalid_params`. Poll `status` for the stage `state`, `percent` and `pid`. `stop` waits for the
worker to stop and returns the stage state. `calibrate`, `init` and `cuda_setup` run to completion
before they answer: see [Long calls and progress](#long-calls-and-progress).

`calibrate` always runs the calibration only: the server silently overrides `calibrate_only` (set
to true) and `skip_models` (set to false), whatever the params say. Without `lazy` it also downloads
the large model before it measures; pass `lazy: true` to skip that download.

`init` is the full setup: it detects the machine, calibrates, writes the profile and fetches the
support models. `skip_models: true` (like `--skip-models`) only detects and writes the profile,
without downloading. `calibrate_only` is silently set to false.

`ok` does not mean that nothing went wrong: when the built-in model is picked instead of a measured
one, its download fails or a `verify` measurement fails, `warnings` says so. The same array appears
in `calibrate --json` and `init --json`.

## Long calls and progress

`calibrate`, `init` and `cuda_setup` can download and measure for minutes. The server handles one
request at a time, so it answers nothing else until they end. To keep the other calls usable, a
client runs them on a `tinto serve` child of their own; several servers can run side by side.
Ending that child abandons the call; an interrupted CUDA download resumes on the next attempt.

`subscribe_progress` with `{"enabled":true}` turns progress on for the connection. Until the
response of a later request, the server then writes one notification per progress line of that
request:

```json
{"jsonrpc":"2.0","method":"progress","params":{"id":5,"line":"calibrate: picked small (decision source: bench table)"}}
```

`id` is the id of the request in progress and `line` is free text for humans (warnings included);
do not parse it. There is no percentage. Without the subscription the server writes responses
only. Requests without an `id` report no progress.

The request fields are listed in `app/include/tinto/app/types.hpp` and the result fields in
`app/src/serialization.cpp`; both are the single definition shared with the CLI.

The optional boolean `process` on `record` enables `tinto record --process`. The
recording and transcription workers run independently. Diarization is started
only after both stages are complete at 100%. A manually resumed transcription
can still trigger diarization.

## Job names

A job has a display name, set by the optional `name` param of `record` or by `rename`
(`{outcome, job_id, name}`; `job_id` and `name` are empty when it fails). A `record` without `name`
names the new job `Untitled_<n>`, with a number never used before. Every job in the `jobs`
result and `job` in the `status` result carry `name`, an empty string for an unnamed job: one
stored before default names, or created when no number could be reserved. A name
is not an identifier: methods take the job ID. It is at most 120 Unicode code points, not blank
and free of control characters (including the line and paragraph separators). A name that breaks
these rules is a `usage` outcome, and `record` then creates no job. A `rename` without `name` is
`invalid_params`; a request line that is not valid UTF-8 is a `parse_error`.

## Delete and restore

`delete` and `restore` answer `{outcome, job_id, target, trash_id}`. `target` is `job`,
`transcript` or `audio`: what was moved. `trash_id` names the entry under `trash/`; it is empty
when a transcript deletion had no files and only reset the stage. `job_id` and `trash_id` are
empty when the operation fails. A running worker of the job, a restore that would overwrite data,
a missing job and filesystem errors are `failed` outcomes. An unknown `target` is
`invalid_params`.

Every job in the `jobs` result and `job` in the `status` result carry `auto_process`: `true` when
transcription and diarization follow the recording on their own (`record` with `process`).

The same objects carry `audio_deleted`. When it
is `true` the recording is not playable and `start` or `resume` fail.

Deleted data is kept 15 days. Every request, like every command, then removes older entries.

`trash` lists what can still be restored, newest first:
`{outcome, entries: [{trash_id, job_id, target, name, deleted_at, days_left}]}`. `target` is
`job`, `transcript` or `audio`, `name` is the job's display name (empty when unnamed),
`deleted_at` is UTC ISO 8601 and `days_left` counts the days before the purge, rounded up.
`restore` takes the `job_id` and, for a partial deletion, the `target`: it brings back the newest
matching entry. With `trash_id` (from `trash`) it brings back that entry, also an older one for the
same job and target; the entry must belong to `job_id` and match `target` when given, else the
outcome is `failed` and nothing changes.

## Runs of a job

`runs` answers `{outcome, job_id, transcribe: [run], diarize: [run]}`, oldest run first. A run is
`{run_id, model, state, started, finished, latest, speakers, path}`. `latest` marks the run that
`align` uses when no run ID is given. `state` is the state recorded by a transcription run; a
diarization run is `complete` once published, else `incomplete`. `speakers` is set for
diarization. `path` is `transcript.md` for transcription and, for diarization, `aligned.md` once
the run was aligned; it is empty when the file does not exist. `started` and `finished` are UTC
and empty when not recorded.

## Input devices

`devices` answers `{outcome, inputs: [name]}`: the input devices that `record` accepts as
`device` (a case-insensitive part of the name is enough). It enumerates without opening any
device. On PulseAudio and PipeWire, sink monitors are left out: they are the `system` source. The
list is empty when there is no device or the audio system cannot be reached.

## CUDA status

- `health` and `calibrate` expose `cuda.available` (boolean) and `cuda.reason` (diagnostic string).
  The same object appears in CLI `health --json`, `calibrate --json` and `init --json`. It reports
  whether the packaged probe could initialize the default CUDA device.
- In `status`, `job.stages.transcribe.backend` is the primary backend from the last committed
  transcription window, such as `"CPU"` or `"CUDA0"`. In `jobs`, the same field is present on each
  job under `jobs[].stages.transcribe.backend`. An empty string means no backend has been recorded,
  for example before the first window or for a run created by an earlier version. A resumed run
  can update the value when its first new window is committed.
- The CLI's foreground `start` or `resume` result also carries `backend`. A detached launch
  returns an empty `backend` because the worker has not reported a result. Poll `status` for the
  worker's progress and persisted backend.
- If inference fails, the worker sets `job.stages.transcribe.state` to `"failed"` and records
  the message in `job.stages.transcribe.error`. The checkpoint stays at the last committed
  window, and `resume` retries the uncommitted window. A successful `status` call can report
  a failed stage, so inspect the stage state as well as `outcome.ok`.

These are additive fields in schema 1. The `profile.backend` field still names the configured
engine and `profile.accel` remains a hardware hint.

## Errors

| Code | `error.data.name` | When |
| --- | --- | --- |
| -32700 | `parse_error` | the line is not valid JSON (`id` is `null`) |
| -32600 | `invalid_request` | not an object, `jsonrpc` is not `"2.0"`, `method` missing, bad `id`, a batch, a line over the length limit or nesting over the depth limit (`id` is `null` for the last two) |
| -32601 | `method_not_found` | unknown method |
| -32602 | `invalid_params` | a required param is missing, a param is unknown or has the wrong type, or `foreground` was set |
| -32010 | `version_mismatch` | `protocol_version` params differ from the server's versions |
| -32000 | `internal_error` | an unexpected exception inside a use case |

The codes and names are stable. After any error the server keeps reading the next line.

## Limits

- **Line length:** a request line may be at most 16 MiB (16777216 bytes, excluding the newline). A
  longer line is discarded without being buffered and answered with `invalid_request` and a `null`
  `id`; the next line is served normally.
- **Nesting depth:** arrays and objects may nest at most 256 levels (brackets inside strings do not
  count). A deeper line is answered with `invalid_request` (not `parse_error`: the line may be valid
  JSON) and a `null` `id` before it is parsed, so it cannot crash the server.

## Example session

```text
> {"jsonrpc":"2.0","id":1,"method":"jobs"}
< {"id":1,"jsonrpc":"2.0","result":{"jobs":[],"outcome":{"error_kind":"none","message":"","ok":true},"schema_version":1}}
> {"jsonrpc":"2.0","id":2,"method":"start","params":{"job_id":"2026-12-21_08-19-34.123","stage":"transcribe"}}
< {"id":2,"jsonrpc":"2.0","result":{"backend":"","job_id":"2026-12-21_08-19-34.123","launch":"started","log_path":"...","outcome":{"error_kind":"none","message":"","ok":true},"percent":0.0,"ran":false,"recorded":false,"run_id":"","state":"","worker_pid":4242,"schema_version":1}}
> {"jsonrpc":"2.0","id":3,"method":"status","params":{"job_id":"2026-12-21_08-19-34.123"}}
> {"jsonrpc":"2.0","id":4,"method":"stop","params":{"job_id":"2026-12-21_08-19-34.123","stage":"transcribe"}}
```

Object keys are sorted alphabetically; do not rely on key order.

## Tests

`tests/serve-protocol.cmake` drives `tinto serve` through pipes with the fake models of
`tests/support` (list, start, poll, stop, resume, diarize, align, record, malformed input, unknown
method, version mismatch, the line and depth limits, stdin closing with a running worker) and `tests/cli-json.cmake` checks
that `--json` equals the serve result for the same call.

### CUDA setup

`cuda_setup` reports NVIDIA driver and GPU compatibility and the optional download size.
Pass `{"install":true}` to perform the same standalone opt-in as
`tinto init --cuda --json`. Installation preserves the profile, jobs, and models. The result
contains `outcome`, `installed`, `compatible`, `compatibility`, `download_bytes`, and `backend`
with its `available` flag and `reason`.

`download_bytes` is what an installation would download. Pass it back as `expected_bytes` with
`install` once the user confirms: if the size is then different, nothing is installed and the
outcome is `failed`. 0 or absent skips the check.
