---
name: drbe-ODD-methodology
description: "Trigger: implement, fix, or redesign a component, resume a change, or write an ODD plan. Record the architecture, plan, and checklist, then wait for approval before implementing. Skip read-only reviews and Git-only tasks."
when_to_use: >-
  Load this skill before implementing a software or hardware change, even if
  the request never mentions ODD. Examples: “validate the input,” “fix the
  out-of-range result,” “separate this component's responsibilities,” “add
  a check for the boundary case,” and “finish the pending task and verify it.”
  Also use it to create or update an ODD plan or document completed work
  retrospectively. Skip requests that only ask for an explanation, a read-only
  review, a comparison without an ODD plan, or a commit, push, or merge.
  If the request combines implementation and Git operations, also use drbe-git-flow.
---

# ODD by module

Work in short cycles: **Explore → Plan → Implement → Verify**. Use this cycle for changes of any size unless the user asks you not to. If the request is only to analyze or review, do not modify files. If the user only asks for the ODD artifact, write it without implementing the change. For Git branches, commits, and pull requests, follow [drbe-git-flow](../drbe-git-flow/SKILL.md).

```mermaid
flowchart TD
    E["Explore: understand the change"]
    P["Plan: save the ODD plan and checklist"]
    A["Summarize in chat, link to the ODD plan, and wait for authorization"]
    I["Implement: complete the tasks"]
    V{"Verify: does the change meet the criteria?"}
    C["Record the evidence and link to the ODD plan"]

    E --> P
    P --> A
    A -->|Authorization recorded for this revision| I
    I --> V
    I -->|Significant change to the plan| P
    V -->|No, make corrections| I
    V -->|Yes| C
```

## 1. Explore

Review the module, its direct dependencies, and the available checks. Look for an existing ODD plan and define what evidence would show that the change works.

## 2. Plan

- Before implementing, create one plan per change under `odd/<subsystem>/<module>/YYYY-MM-DD_HH-MM_<topic>.md`. Prefix the filename with the local date and time so plans sort chronologically. Use kebab-case for the subsystem, module, and topic. Example: `odd/processing/validation/2026-11-26_20-43_validate-input.md`. Git is not required.
- Inside the plan, use the same local date and time in `YYYY-MM-DD_HH:MM` format, for example `2026-11-26_20:43 — Validate input`. When resuming the same change, update its file without renaming it or changing its original timestamp.
- Write a short plan and a checklist with verifiable acceptance criteria. One task may be enough for a small change. Describe the impact on the architecture and include only relevant decisions or risks. If asked to document completed work, write a retrospective.

### Plan approval

- When the plan is ready, summarize the goal, steps, and verification approach in chat. Include the **absolute path to the ODD artifact**. If the request includes implementation, ask for authorization and end the turn without implementing.
- Start implementation only when the user authorizes execution of that plan in a subsequent message. If the request includes implementation, accept “approved,” “start,” “implement,” “run,” or an equally clear instruction in any language that refers to the plan. The initial request, silence, and questions do not count as authorization.
- If the user asked for **the plan only**, “approved” approves the document, not its execution. Wait for an explicit instruction to start.
- Initialize the ODD artifact with `Plan revision: 1` and `Implementation authorization: pending`. After the user authorizes implementation, record `Implementation authorization: approved for revision N` before starting. When resuming work, use the recorded authorization if it applies to the current revision. If it is missing or refers to another revision, treat authorization as pending.
- If the scope, architecture, or acceptance criteria change significantly, increment the revision, set authorization back to pending, and present the revised plan. Fixing typos, checking off tasks, or adding evidence does not invalidate authorization.

## 3. Implement

Once the current revision is authorized, complete one verifiable task at a time and add or update the relevant checks. If the plan needs a significant change, return to Plan before proceeding. Commit only if the request includes committing.

## 4. Verify

Run the agreed checks. If a check fails, fix the problem and verify again. Check off only what you can demonstrate and record what remains unverified. When reporting the result, link to the ODD plan and summarize the evidence.

## Minimal template

```markdown
# <module>

## Module architecture
Components and responsibilities.

## YYYY-MM-DD_HH:MM — <topic>
Branch: <if applicable>
Plan revision: 1
Implementation authorization: pending

### Goal and scope
What should change and what is out of scope.

### Architectural impact
Which components or interactions change. If there is no architectural change, one line is enough.

### Plan
Order of work.

### Task checklist
- [ ] T1 — Expected result, acceptance criterion, and how to verify it.

### Evidence and outstanding work
Checks performed, results, and the next step if any.
```
