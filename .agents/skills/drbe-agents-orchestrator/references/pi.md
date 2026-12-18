# pi

Sources: https://github.com/badlogic/pi-mono (coding-agent README, docs/skills.md and
examples/extensions/subagent; checked 2026-12-07).

## Prerequisite: the subagent extension

pi has no built-in subagents. Install the official example extension once per machine, from a
checkout of pi-mono:

```bash
mkdir -p ~/.pi/agent/extensions/subagent
ln -sf "$(pwd)/packages/coding-agent/examples/extensions/subagent/index.ts" ~/.pi/agent/extensions/subagent/index.ts
ln -sf "$(pwd)/packages/coding-agent/examples/extensions/subagent/agents.ts" ~/.pi/agent/extensions/subagent/agents.ts
```

If the `subagent` tool is not available in the session, tell the user and stop the subagent flow.

## Where the agents live

- User: `~/.pi/agent/agents/<name>.md`, the extension's default scope.
- Project: `.pi/agents/<name>.md`, used only when the tool is called with `agentScope: "project"`
  or `"both"`. With `"both"`, a project agent overrides a user agent of the same name. In
  interactive mode the extension asks before running project agents.
- Prefer project files plus `agentScope: "both"`, so the roles travel with the repository.

## File format

Markdown with YAML frontmatter; the body is appended to the child's system prompt.

```markdown
---
name: drbe-agents-reviewer
description: <copy from the role>
tools: read, grep, find, ls, bash
---
<body of .agents/roles/drbe-agents-reviewer.md>
```

| Role field | pi |
|---|---|
| `profile: read-only`, `read-only+run` | `tools: read, grep, find, ls, bash` |
| `profile: full` | omit `tools` (all tools) |
| `isolation: fresh-context` | Partial: each child is a new `pi` process with `--no-session`, so it never sees the parent conversation. Not verified whether it loads `AGENTS.md`; rely on the role prompt. |
| `model` | see below |

## Applying the session's model choice

- The tool call has no model parameter. A child uses the file's `model`, or inherits the parent's
  provider, model and thinking level when the field is omitted.
- At session start, write the chosen model into each file. The extension's own examples use a bare
  ID (`model: claude-haiku-4-5`); the inherited default is `<provider>/<id>`. Use the form that
  `pi --model` accepts on this machine.
- The extension reads the agent files when the tool runs, so edits apply to the next spawn.

## Launching and parallelism

The tool is `subagent`, with exactly one mode per call:

- Single: `{ agent, task, cwd? }`.
- Parallel: `{ tasks: [{ agent, task, cwd? }, ...] }`, at most 8 tasks, 4 running at once. Use it for
  a wave of explorers or implementers.
- Chain: `{ chain: [...] }`, sequential, with `{previous}` replaced by the prior output. Do not
  chain an implementer into a reviewer: the reviewer must not receive the implementer's output.

Set `cwd` to the task's workstation so the child runs inside it. Each child's output is capped at
50 KB and its usage is not added to the parent's totals.

## Checking the model in the dry run

The `subagent` tool's details show each child's usage and model, and the child's JSON events
include the `bash` call. Run the three roles with one parallel call:
`{ tasks: [{ agent: "drbe-agents-explorer", task: "DRY-RUN: ..." }, ...], agentScope: "both" }`.

## Skills

pi reads skills from `~/.agents/skills/` and from `.agents/skills/` in the project and its
ancestors up to the repository root. `/skill:<name>` forces one to load.
