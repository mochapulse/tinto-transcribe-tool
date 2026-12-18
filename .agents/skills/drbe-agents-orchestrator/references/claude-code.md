# Claude Code

Source: https://code.claude.com/docs/en/sub-agents (checked 2026-12-07).

## Prerequisites

- **Launch from the target repository.** Start Claude Code in the repository the flow will work on,
  never from another project. Subagents get every `CLAUDE.md`/`AGENTS.md` the main conversation
  loads (unless they set `omitClaudeMd`), so a session opened elsewhere passes that project's rules
  to them. Source: https://code.claude.com/docs/en/sub-agents (checked 2026-12-10).
- **Commit attribution: suggest removing it.** By default Claude Code adds a `Co-Authored-By`
  trailer to commits and a "Generated with Claude Code" line to pull requests, subagents' commits
  included. Unless `attribution` is already set in `.claude/settings.json`,
  `.claude/settings.local.json` or `~/.claude/settings.json`, suggest to the user to remove it, before
  the dry run. If they agree, merge this into the repository's `.claude/settings.json`, keeping its
  other keys:

  ```json
  { "attribution": { "commit": "", "pr": "" } }
  ```

  This is a project setting that belongs in the repository: commit it by itself on the plan branch
  (`chore(claude): disable commit attribution`) when you create that branch in step 6, so it does not
  stay untracked. Tell the user.

  Then ask the user to restart Claude Code in the repository and run the skill again, and stop there
  until they do. If they decline, continue and do not ask again in this session. Never change the
  setting without their agreement. An empty string removes that line; the older
  `includeCoAuthoredBy` key is deprecated. Source:
  https://code.claude.com/docs/en/settings-reference (checked 2026-12-10).

## Where the agents live

- Project: `.claude/agents/<name>.md` (scanned recursively; identity comes from `name`).
- User: `~/.claude/agents/<name>.md`. Project wins over user on a name clash.
- Edits to existing agent files are picked up within seconds, without a restart.
- **Registration needs a restart in one case.** Observed on v2.1.332: when `.claude/agents/` did not
  exist when the session started, agent files written during the session are not registered, and
  the Agent tool answers `Agent type '<name>' not found`. The installer creates the directory (with
  a `.gitkeep`) so this should not happen in installed repositories. If it still happens, ask the
  user to restart Claude Code in the repository (the files persist) and rerun the skill; never
  replace a missing role with a generic agent.
- Models are passed per spawn, so the files carry `model: inherit` and do not change between
  sessions. Regenerate them only when `.agents/roles/` changed.

## File format

Markdown with YAML frontmatter; the body is the system prompt. Copy the body of
`.agents/roles/<name>.md` unchanged and translate the frontmatter:

```markdown
---
name: drbe-agents-reviewer
description: <copy from the role>
tools: Read, Grep, Glob, Bash
omitClaudeMd: true
---
<body of .agents/roles/drbe-agents-reviewer.md>
```

| Role field | Claude Code |
|---|---|
| `profile: read-only` | `tools: Read, Grep, Glob, Bash` (the prompt forbids writing commands) |
| `profile: read-only+run` | `tools: Read, Grep, Glob, Bash` |
| `profile: full` | omit `tools` (inherits all), or list `Read, Grep, Glob, Bash, Edit, Write` |
| `isolation: fresh-context` | `omitClaudeMd: true` (needs v2.1.271+). Never launch it as a fork. |
| `model` | see below |

Unknown fields are ignored, so `profile` and `isolation` must be translated, not copied.

## Applying the session's model choice

- Leave `model` out of the file, or set `model: inherit`.
- Pass the model on each spawn: the Agent tool's `model` parameter takes a family alias only
  (`haiku`, `sonnet`, `opus`, `fable`) and wins over the file.
- To pin a full model ID instead, write it in the file (`model: claude-sonnet-5-5`) and do not pass
  `model` on the call.
- `CLAUDE_CODE_SUBAGENT_MODEL` is only a fallback; avoid it here.

## Launching and parallelism

- Launch with the Agent tool and `subagent_type: <name>`. Several calls in one message run at once;
  spawned subagents run in the background and notify on completion.
- Follow-ups to a finished subagent keep its context (SendMessage to its ID). Use this to send a
  FAIL back to the same implementer.
- Subagents cannot use `AskUserQuestion`; only the orchestrator asks the user.

## Checking the model in the dry run

Launch the three dry runs in one message, in the foreground (`run_in_background: false`) if the
Agent tool offers that parameter, so all the replies come back in the same turn. If they run in the
background, each reply and completion notice arrives separately: after the third one, write the
report right away.

The Agent tool's result reports the subagent's tool-use count; a dry run with zero tool uses did
not run the command. The model is shown in `/tasks`, on the subagent's row, while it is running
(v2.1.242+); the tool result does not show it. You cannot open `/tasks` yourself: ask the user to
check it, or write `not shown` in the `Platform-reported` column. A report that starts with a
warning that the agent switched models names the model it fell back to.

## Workstations outside the project

- `/tmp/drbe-agents/` is outside the working directory: add it with `--add-dir` at launch or
  under `permissions.additionalDirectories` in `.claude/settings.local.json`, or expect permission
  prompts.
- The Bash tool resets the working directory outside the project after each command, so every
  command must use absolute paths or `git -C <workstation>`.
- Claude Code also offers `isolation: worktree` on a subagent. Do not use it here: the
  orchestrator creates the worktrees itself so that branch names and paths stay under its control.
