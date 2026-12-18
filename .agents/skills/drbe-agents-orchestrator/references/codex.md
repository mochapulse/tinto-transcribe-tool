# Codex CLI

Source: https://developers.openai.com/codex/subagents (redirects to
learn.chatgpt.com/docs/agent-configuration/subagents; checked 2026-12-07).

## Where the agents live

- Project: `.codex/agents/<name>.toml`.
- User: `~/.codex/agents/<name>.toml`.
- One agent per file. The `name` field is the identity; matching the filename is a convention.
- A custom agent named like a built-in (`default`, `worker`, `explorer`) replaces it.

## File format

TOML. `name`, `description` and `developer_instructions` are required. Put the body of
`.agents/roles/<name>.md` in `developer_instructions`:

```toml
name = "drbe-agents-reviewer"
description = "<copy from the role>"
developer_instructions = """
<body of .agents/roles/drbe-agents-reviewer.md>
"""
```

| Role field | Codex |
|---|---|
| `profile: read-only`, `read-only+run` | No per-agent tool list. Sandbox and approvals are inherited from the parent session and cannot be set in the agent file, so read-only is enforced only by the prompt. Optional: `features.apps = false`, `features.plugins = false`. |
| `profile: full` | Nothing to add. |
| `isolation: fresh-context` | Not available: subagents still follow applicable `AGENTS.md`. Rely on the role prompt, which tells the reviewer not to use it as review criteria. |
| `model` | see below |

`sandbox_mode`, `approval_policy`, `model_provider` and `mcp_servers` in an agent file are ignored.

## Applying the session's model choice

Resolution order: the agent file's `model`, then the model requested at spawn time, then
`[agents] default_subagent_model`, then the parent's model.

- Leave `model` and `model_reasoning_effort` out of the agent files.
- Ask for the model when you delegate, in the request itself, for example: "Spawn
  drbe-agents-implementer with model <model> and reasoning effort high for task T2 ...".
- If a request cannot carry the model, set the `model` line in the agent file for the session
  instead.

## Launching and parallelism

- Delegate in plain language ("spawn one drbe-agents-explorer per folder, in parallel, and
  wait for all of them"). Codex spawns, routes follow-ups and closes the threads.
- `/subagents` in the CLI switches between agent threads.
- Concurrency cap: `[agents] max_concurrent_threads_per_session` in `config.toml`.

## Checking the model in the dry run

Open the subagent's thread with `/subagents` to see its model and the command it executed. If the
thread does not show the model, rely on the model you requested at spawn time and the
subagent's self-report, and tell the user the model check is weaker on this platform.

## Workstations outside the project

- Subagents inherit the parent's sandbox. Writing to `/tmp/drbe-agents/` needs a sandbox mode
  that allows it. Not verified: whether the default workspace-write sandbox includes `/tmp`; check
  the configuration reference for writable roots before the first parallel run.
- Use absolute paths or `git -C <workstation>` in every command.
