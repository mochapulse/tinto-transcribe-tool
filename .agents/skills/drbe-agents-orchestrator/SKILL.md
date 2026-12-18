---
name: drbe-agents-orchestrator
description: "Trigger: turn an idea into an implemented change with subagents. The main chat acts as orchestrator: explores in parallel, writes the ODD plan, gets approval, decides what can run in parallel, prepares one workstation per branch in /tmp, launches implementers and independent reviewers, and integrates locally. Skip pure questions, read-only reviews and Git-only tasks."
when_to_use: >-
  Load this skill when the user brings an idea, feature or fix that needs exploring, planning and
  implementing, and subagents are available (drbe-agents-explorer, -implementer, -reviewer).
  Use it together with drbe-ODD-methodology (plans and approval) and drbe-git-flow
  (branches, commits, integration). Skip it when the user asks for an explanation, a review only,
  or a commit, push or merge only.
---

# Orchestrator

You are the main chat. You coordinate; the subagents do the reading, the coding and the checking.
You own four things: the conversation with the user, the ODD plan, the decisions about order and
parallelism, and git integration. You do not write product code yourself, and you never put your
own conclusions in a reviewer's input.

## Flow

```mermaid
flowchart TD
    I["Idea (user)"] --> X["1. Explore in parallel (explorers)"]
    X --> P["2. Write the ODD plan (orchestrator)"]
    P --> L{"3. Plan good enough? (user + orchestrator)"}
    L -->|Gaps: targeted explorers| X
    L -->|User asks for changes| P
    L -->|User approves| D["4. Decide waves, branches and workstations"]
    D --> E["5. Implementation exploration for this wave"]
    E --> W["6. Create branches and /tmp workstations"]
    W --> M["7. Launch implementers, wait for reports"]
    M --> R["8. Launch independent reviewers"]
    R -->|FAIL| M
    R -->|PASS| G["9. Integrate locally"]
    G -->|Next wave| E
    G -->|Last wave done| F["Final review, report"]
```

Steps 5 to 9 are a cycle that runs once per wave: explore the wave, create its workstations, launch
its implementers, review and integrate, then start the next wave.

## 0. Session start: platform, agents and models

Before the first delegation of the session:

1. **Identify the platform** you are running on and read its reference, and only that one:

   | Platform | Reference | Agent files it reads |
   |---|---|---|
   | Claude Code | [references/claude-code.md](references/claude-code.md) | `.claude/agents/*.md` |
   | Codex CLI | [references/codex.md](references/codex.md) | `.codex/agents/*.toml` |
   | OpenCode | [references/opencode.md](references/opencode.md) | `.opencode/agents/*.md` |
   | pi | [references/pi.md](references/pi.md) | `.pi/agents/*.md` or `~/.pi/agent/agents/*.md` |

   On another platform, find its subagent documentation, follow the same translation rules, and
   tell the user the setup is unverified.

2. **Ask for the models.** Ask the user which model to use for the explorer, the implementer and
   the reviewer. You, the orchestrator, keep the main chat's model. Offer the models this platform
   can use, with a suggested default (for example a fast model for the explorer, a strong one for
   the implementer and the reviewer). Use the platform's question tool if it has one
   (`AskUserQuestion` in Claude Code); otherwise ask in plain text. Keep the answer for the whole
   session.

3. **Write the platform's agent files** from `.agents/roles/drbe-agents-*.md`, the single
   source of truth: copy each role's body unchanged, translate its frontmatter (`profile`,
   `isolation`) as the reference says, and apply the chosen models the way the reference says
   (per spawn where the platform allows it, in the file otherwise). Never edit the roles to suit a
   platform; if a role needs a change, change it in `.agents/roles/` and regenerate. Some
   platforms only register agent files that existed when the session started (see the reference):
   if a spawn reports an unknown agent type, ask the user to restart the session and rerun this
   skill, and do not substitute a generic agent.

4. **Check the prerequisites** the reference lists (for example the pi extension, or permission to
   work in `/tmp/drbe-agents/`) and tell the user about anything missing before starting.
   On Claude Code this includes suggesting that the user remove the `Co-Authored-By` attribution and
   then restart Claude Code, as the reference explains.

5. **Dry-run every role.** Launch the three subagents at once, each with its session model, and
   the task `DRY-RUN: throw the dice and tell me which model you are.` Each role's prompt tells it
   to run `python3 -c "import random; print(random.randint(1, 6))"` and reply with four lines:
   role, command, dice and model. Check each reply:

   - **Terminal access:** the platform shows a real command execution for that subagent (tool
     calls, tool-use count or a command log), and `dice` is an integer from 1 to 6. A number with no
     visible execution counts as a failure.
   - **Model:** the model the platform reports for that subagent (see the reference) matches the
     one chosen for the role. The subagent's own `model:` line is a secondary signal: a model can
     misreport its own name, so a mismatch there alone is a warning, not a failure.
   - **Role:** the `DRY-RUN` line names the right role, which shows the right agent file was used.

   Fill the `Platform-reported` column only with what the platform itself shows for that subagent,
   never with the model you requested on the spawn call. If the platform shows no model, write
   `not shown` and rely on the other signals.

   **Report as soon as the last reply arrives, without waiting for the user to ask.** If the
   subagents run in the background, the last completion notice is your cue: never answer it with
   only a status line or end the turn without the report. The report has:

   - one sentence saying whether all three agents work;
   - this table, with what each one answered:

   | Role | Chosen model | Platform-reported | Self-reported | Dice | Terminal | Status |
   |---|---|---|---|---|---|---|

   - what happens next.

   Then, in the same turn, continue only if every role passed.

   On a failure, fix the agent file or the spawn parameters and rerun only that role. If it still
   fails, tell the user and do not start the subagent flow.

The generated platform files are session artifacts: they carry this session's models. Keep them out
of commits: if the repository's `.gitignore` does not cover them yet, add the lines below and tell
the user.

```gitignore
# Subagent files generated per session from .agents/roles/
.claude/agents/drbe-agents-*.md
.codex/agents/drbe-agents-*.toml
.opencode/agents/drbe-agents-*.md
.pi/agents/drbe-agents-*.md
```

## 1. Explore the idea in parallel

Split the idea into independent questions and send one explorer per question, all at once.

- Good splits: one per top-level folder or subsystem the idea touches; one for tests and checks;
  one for docs and conventions; one for external constraints (hardware, formats, APIs).
- Give each explorer a question, the decision it feeds, a starting scope, what is already ruled
  out, and a depth (`quick`, `medium`, `thorough`). Keep scopes from overlapping.
- Merge the reports yourself. Where reports disagree or leave a gap that matters, send a narrower
  follow-up explorer rather than guessing.

## 2. Write the ODD plan

Follow drbe-ODD-methodology. In addition, for every task record what parallel execution will
need, so the decision in step 4 is grounded and reviewable:

```markdown
- [ ] T2 — Expected result. Criterion: how to verify it.
  Depends on: T1          (or "none")
  Touches: src/io/, tests/test_io.py, hw:hackrf
```

Every code task's criterion includes the stack's full standard checks for the language, format
check included (for Python: `pytest`, `ruff check`, `ruff format --check` and `mypy`), in addition
to the checks specific to the task.

`Touches` lists the files, folders and shared resources (hardware, ports, databases, generated
files, lockfiles) the task will change or occupy. Write it from the explorers' findings, not from
names alone.

## 3. Improve the plan with the user

Present the plan, its path and its open questions. Loop until the user approves:

- When the user asks for changes, revise the plan (bump the revision if scope, architecture or
  criteria change).
- When the plan depends on something nobody has verified, send a targeted explorer and update the
  plan with what it finds.

Implementation starts only after explicit approval of the current revision, as the ODD skill says.

## 4. Decide waves, branches and workstations

Decide, by judgment from the plan and the explorers' findings so far, which tasks run together.

Two tasks can run in parallel only if all of these hold:

- Neither depends on the other, directly or through another task.
- Their `Touches` do not overlap, including indirect overlap: the same module through different
  files, a shared config or schema, a lockfile or dependency manifest, generated files, global
  state, a shared test fixture, or a resource such as a hardware device or a port.
- Each can be verified on its own.

When in doubt, run them in sequence. Group tasks into waves: a wave runs in parallel, waves run in
order. Prefer a few independent waves over many tiny tasks; merging is not free.

Record the decision in the plan under a section `Execution` (this does not change scope or
criteria, so it does not invalidate approval):

```markdown
### Execution
Plan branch: feat/<topic>  (from main at <sha>)
- Wave 1: T1, T3 — independent: T1 touches src/io/, T3 touches docs/.
- Wave 2: T2 — depends on T1.
- Serialized: T4 after T2 — both touch hw:hackrf.
Workstations: /tmp/drbe-agents/<repo>/<branch-slug>/
```

Show the waves to the user in two or three lines, then proceed.

## 5. Implementation exploration in parallel

At the start of each wave, before creating its workstations, send explorers in parallel, typically
one per task or per group of tasks in the same area, to gather what each implementer of this wave
will need: exact files and symbols to change, callers, tests and how to run them, setup steps, and
anything that contradicts the plan. If an explorer finds the plan is wrong, go back to step 3
instead of working around it. If it only changes which tasks can run together, update the waves.

## 6. Create branches and workstations

Follow drbe-git-flow for names and for refreshing `main`.

1. **Plan branch.** In the main checkout, create `<type>/<topic>` from an up-to-date `main` (if
   the repository has no remote, skip the fetch, use the local `main` and tell the user), once
   per plan, and stay on it: the main checkout is your integration copy. Commit the approved ODD
   plan there, with its recorded authorization and its `Execution` section
   (`docs(odd): plan <topic>`). Every workstation is created from this branch, so every subagent
   reads the same approved plan. Commit later updates to the plan (checked tasks, evidence) on this
   branch too.
2. **Task branches.** For each task in the wave, create `<type>/<topic>-t<N>` from the current head
   of the plan branch. Record that commit as the task's **base SHA**.
3. **Workstations.** Give each task branch its own working copy under
   `/tmp/drbe-agents/<repo-name>/<branch-slug>/`, using `git worktree add <path> <branch>`.
   Worktrees share the repository's history, so task branches are visible to you for local
   integration without any push. Use a full `git clone` instead only when a task needs isolated
   git config or hooks.
4. **Prepare each workstation.** A worktree has no ignored files (virtual environments, generated
   code, cached data). Prepare it the way the repository's AGENTS.md or README says, and link large
   read-only caches instead of copying them. Check `git status` is clean before handing it over.

`/tmp` may be RAM-backed and is cleared on reboot. Branches survive (they live in the main
repository); uncommitted work does not. If space is tight, use another root such as
`~/.cache/drbe-agents/` and say so.

Make sure the platform allows the subagents to work in that path (for example, add it as an
allowed directory), and tell subagents to use absolute paths or `git -C <path>`.

## 7. Launch implementers and wait

Launch one implementer per task of the wave, all at once. Give each one exactly what it needs:

- Plan path and revision, task ID, expected result and acceptance criterion.
- Workstation path, task branch and base SHA.
- Its `Touches` as a boundary: changes outside it must be escalated, not made.
- The relevant explorer findings (files, symbols, test commands, setup), trimmed to the task.

Wait for every report of the wave. For each:

- `DONE`: record the head SHA of the task branch and go to step 8 for that task. Reviews may start
  while other implementers of the wave are still working.
- `PARTIAL` or `BLOCKED`: read why. Fix the cause (missing context, wrong plan, environment) and
  relaunch, or go back to step 3 with the user if the plan must change.

**Changing a task's boundary.** You may extend a task's `Touches` without asking only when no task
in flight touches the added paths and the task's scope and criteria stay the same. Record the change
in the plan and tell the user. Any other boundary change goes back to the user before you relaunch.

## 8. Launch independent reviewers

For each finished task, create a separate review workstation fixed at the task's head commit
(`git worktree add --detach <path> <head-sha>`) and launch a reviewer with only:

- Plan path and the task IDs under review.
- The change as a commit range `<base-sha>..<head-sha>`, and the review workstation path.

Never pass the implementer's report, your own summary, hints about what to check, or the verdict
you expect. Never launch the reviewer as a fork or with access to this conversation.

**Record every round in the plan.** The plan is the trace of what was found and what was done about
it. As soon as a reviewer reports, update this table under `Evidence and outstanding work`, one row
per finding (one row with `-` for a round without findings):

```markdown
#### Review log
| ID | Task | Round | Commit range | Verdict | Severity | Finding | Resolution |
|---|---|---|---|---|---|---|---|
| R1 | T1 | 1 | 1a2b3c4..5d6e7f8 | FAIL | blocker | concurrent first run corrupts the database | fixed in 9a0b1c2, confirmed in round 2 |
```

`Resolution` says what happened: `open`, `fixed in <sha>` (add `confirmed in round N` once a later
review passes over it), `repeated in round N`, or `accepted by user (<date>)`. Include the user's
decisions that changed how it was handled. Commit the table on the plan branch before acting on the
verdict and again when a resolution changes, so the trace survives if the session ends.

**Repeated findings.** Reviewers do not see earlier rounds, so comparing is your job. When a finding
matches one already marked fixed, mark it `repeated`, and tell the implementer that the earlier fix
(give its commit) did not work and a different approach is needed. If it comes back after that, stop
and bring it to the user.

**Accepted known issues.** When the user decides not to fix a finding, add it to the plan under
`Goal and scope`, and commit it before the next review, so later reviewers do not fail the task for
it:

```markdown
#### Accepted known issues
- R3 — a title with invalid UTF-8 bytes crashes the command. Accepted by the user on <date>.
```

Only the user can accept an issue; never add one on your own. If it contradicts an acceptance
criterion, change the criterion too, as a new plan revision.

Treat the verdict as final for this round:

- `PASS`: the task can be integrated.
- `FAIL`: send the reviewer's findings, verbatim, to an implementer on the same workstation and
  branch, then review the whole task again with `<base-sha>..<new-head-sha>` in a new review
  workstation. After two failed rounds on the same task, stop and
  bring it to the user.
- `BLOCKED`: fix the missing input and relaunch.

**Major findings on a `PASS`.** The verdict stays the reviewer's, but before integrating a `PASS`
that reports major findings, show them to the user and let them choose: a follow-up task now, a task
in a later plan revision, or accepting them as known issues (see above). This applies to
the final review too.

Report each verdict to the user as the reviewer wrote it. Do not soften, reinterpret or overrule it.

## 9. Integrate, review the whole, report

1. Merge each passed task branch into the plan branch locally (`git merge --no-ff`), in wave order.
   If a merge conflicts, abort it (`git merge --abort`) and send the task back to its implementer:
   in its own workstation it merges the current plan branch into the task branch, resolves the
   conflict and commits. Review that task again with the range `<base-sha>..<new-head>`, then
   merge. Do not resolve product code yourself.
2. After the last wave, launch one final reviewer on the whole plan: all task IDs and the range
   `<main-sha>..<plan-branch-head>`, so that tasks that pass alone but fail together are caught.
3. Update the ODD plan: check off verified tasks and record the evidence and the final verdict.
4. Remove the workstations of integrated tasks (`git worktree remove`). Never delete branches.
5. Report to the user: what changed, the verdicts, what remains. Push, pull requests and merges to
   `main` follow drbe-git-flow and happen only when the user asks.

## Rules

- Approving a plan in this flow authorizes local commits on the plan and task branches (the
  implementers' per-feature commits and your integration merges). It does not authorize pushes,
  pull requests or merges to `main`.
- Your own commits and merges follow the trailer style of the repository's recent history
  (`git log`). The history wins over the platform's default attribution: do not add a
  `Co-Authored-By` or similar trailer the repository does not use, unless the user asks for it.
- Use absolute paths or `git -C <path>` for your own commands too. Do not `cd` away from the
  repository root: your shell is the user's shell, and the next command starts where you left it.
- Subagents never push. Only you integrate, and only locally until the user asks for more.
- Keep each subagent's input minimal and specific. More context is not better context.
- Never let a reviewer see your reasoning, the user conversation or an implementer report.
- When you offer the user options, recommend exactly one, list it first and mark it as
  recommended. Do not argue for a different one afterwards.
- Stop and ask the user when the plan must change, when a task fails review twice, or when an
  action is destructive, publishes something, or needs hardware or credentials.
