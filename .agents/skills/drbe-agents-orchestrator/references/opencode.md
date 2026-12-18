# OpenCode

Source: https://opencode.ai/docs/agents/ (V2 agent format; checked 2026-12-07).

## Where the agents live

- Project: `.opencode/agents/<name>.md` (OpenCode looks for `.opencode/` from the current
  directory upward).
- User: `~/.config/opencode/agents/<name>.md`.
- A nested path becomes part of the ID (`.opencode/agents/team/reviewer.md` → `team/reviewer`), so
  keep the files flat.
- The same agents can be defined under `agents` in `opencode.jsonc`; prefer the Markdown files.

## File format

Markdown with YAML frontmatter; the body is the system prompt. `mode: subagent` is required for
these roles (a new custom agent defaults to `primary`).

```markdown
---
description: <copy from the role>
mode: subagent
permissions:
  - action: edit
    resource: "*"
    effect: deny
---
<body of .agents/roles/drbe-agents-reviewer.md>
```

| Role field | OpenCode |
|---|---|
| `name` | The filename (`drbe-agents-reviewer.md`); `name:` in frontmatter is optional. |
| `profile: read-only` | `permissions`: `edit` deny. Keep `shell` allowed for read-only commands, or set it to `ask`. |
| `profile: read-only+run` | `permissions`: `edit` deny, `shell` allow. |
| `profile: full` | No `permissions` (inherits), or allow `edit` and `shell` explicitly. |
| `isolation: fresh-context` | Not available: project instructions and skills are still added to every agent. Rely on the role prompt. |
| `model` | see below |

Rules in `permissions` are evaluated in order; the last match wins. Do not use the deprecated V1
fields (`tools`, `permission`, `prompt`, `temperature`, `maxSteps`).

## Applying the session's model choice

- There is no per-call model. A subagent uses the `model` in its file, or inherits the parent's.
- At session start, write the chosen model into each file: `model: <provider>/<model>`, optionally
  with a variant, for example `model: anthropic/claude-sonnet-5-5#high`.
- Not verified: whether a running session reloads edited agent files. If it does not, set the
  models before starting OpenCode, or restart it after editing.

## Launching and parallelism

- Subagents run through the `subagent` tool, in fresh child sessions in the background; the parent
  gets a report when each child goes idle. Ask in plain language: "Use drbe-agents-explorer
  to ...".
- To restrict which agents the orchestrator may launch, use a `subagent` permission rule on the
  primary agent.

## Checking the model in the dry run

Open the subagent's child session: it shows the model and the shell call. If the model differs from
the file, the session did not reload the edited agent file; restart OpenCode and rerun.

## Workstations outside the project

- Not verified: how OpenCode V2 permissions treat paths outside the project. Expect a prompt the
  first time a subagent works in `/tmp/drbe-agents/`, and allow it for the session.
- Use absolute paths or `git -C <workstation>` in every command.
