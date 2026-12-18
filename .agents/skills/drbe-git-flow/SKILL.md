---
name: drbe-git-flow
description: "Trigger: create a branch, commit, push, open, check, or merge a PR, bump a version, tag, or release. Branch from main, merge back into main, use scoped commit subjects, and track the version in the VERSION file. Apply even when Git Flow is not named. Skip non-Git reviews and Git explanations."
when_to_use: >-
  Load this skill before preparing or checking a Git operation or a release in
  a repository that integrates into main. Examples: “put me on a branch for this
  fix,” “split these changes into commits,” “draft a message for the staged
  changes,” “is this PR targeting the right branch?”, “push the changes and open
  a PR,” “get this ready to merge,” “bump the version,” “tag this,” or “publish a
  release.” Also use it to set up the VERSION file or to audit direct commits to
  main. Skip implementation or reviews that do not involve preparing or verifying
  a branch, commit, push, pull request target, version, tag, or release.
license: Apache-2.0
metadata:
  author: "openai"
  version: "1.0"
---

# Git Flow

## Activation

Use this skill to review or prepare branches, commits, pull requests, versions, tags, and releases, unless the user asks you not to. The repository has a single developer and a single long-lived branch: all work starts from `main` and returns to `main`. For read-only reviews, report what you find without making changes. When asked to act, handle routine adjustments within the requested scope without asking for additional confirmation.

## Rules

- **Main.** Do not commit directly on `main` or push commits directly to it, except for the initial commit of an empty repository and small changes.
- **Small changes.** A change whose diff is under 500 lines in total (added plus deleted, as `git diff --cached --numstat` counts them) may be committed and pushed directly to an up-to-date `main`, with no branch or pull request. Changes to `VERSION`, tags, and releases are never small changes.
- **Branches.** Create each branch from an up-to-date `main`. Use `<type>/<short-description>`, for example `fix/input-validation`.
- **Commits.** Use `<type>(<scope>): <message>`. The scope is required and identifies the affected module, component, or area. Example: `fix(validation): reject out-of-range values`.
- **Types.** Use `feat`, `fix`, `refactor`, `chore`, `docs`, `test`, `style`, `perf`, `build`, `ci`, or `revert`, as appropriate.
- **Integration.** Open pull requests against `main` and merge them only if they target that branch.

## Versioning

- **VERSION file.** Every repository must have a `VERSION` file at its root. It is the single source of truth for the version, tags, and releases. It contains one line with a [Semantic Versioning](https://semver.org) number without a `v` prefix, for example `1.4.2`. If the file is missing, create it as part of the current change: start from the latest `v*` tag, or `0.0.1` if there is none.
- **Bumps.** Change `VERSION` only through a branch and pull request, with a commit such as `chore(release): bump version to 1.5.0`. Increment MAJOR for breaking changes, MINOR for backward-compatible features, and PATCH for backward-compatible fixes. Before `1.0.0`, a breaking change increments MINOR. Other files that declare a version must match `VERSION`.
- **Tags.** After the pull request is merged, create an annotated tag `v<VERSION>` on the resulting `main` commit. Never move, reuse, or delete a published tag; publish a new version instead.
- **Releases.** Create each release from its tag, using the same `v<VERSION>` name. Tag and publish only when the request includes releasing.

## Checks

1. Before branching, run `git fetch` to refresh the remote-tracking ref for `main` and compare it with local `main`. If the local branch is only behind, fast-forward it. Create the new branch only when the refs match. If you cannot align the refs or confirm they match, skip branch creation and continue with the rest of the task where possible.
2. Check the current branch before committing and the destination before pushing. Before committing directly on `main`, refresh it as in check 1 and confirm that the staged diff is under 500 lines; otherwise, move the change to a branch. When drafting a commit subject, apply the required format and infer the scope from the change. When reviewing existing commits, flag format violations without rewriting history on your own.
3. Verify the base branch before merging a pull request. When auditing commits already on `main`, check pull request records for how they landed. Do not treat the shape of the commit history as proof that a commit was pushed directly.
4. Before tagging or releasing, confirm that the target commit is on `main`, that `VERSION` in that commit matches the tag, and that neither the tag nor the release already exists.

## Result

Summarize the outcome. Report rule violations or checks you could not complete when they affect the task. Do not list every check that passed.
