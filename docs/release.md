---
layout: default
title: Release
description: How DuckDB Finance is tagged and released.
permalink: /release/
nav_order: 13
---

# Release

Releases run entirely in GitHub Actions. Development lands on `main`; a release
bumps the version there, and the
[Release workflow](https://github.com/leonardovida/duckdb-finance/actions/workflows/release.yml)
checks, builds, tests, tags and publishes that commit.

The current release line is `0.3.x`. Patch releases should keep the public SQL
surface backward-compatible unless the release notes explicitly call out a
breaking change.

## Make A Release

Use one of these:

- **From GitHub:** open the Release workflow, choose **Run workflow** on `main`,
  and enter `patch`, `minor`, `major` or an exact `X.Y.Z`. The workflow drafts
  the release notes from the commits since the previous tag, and opens and
  merges the version pull request itself.
- **From a pull request:** use this to write the release notes by hand. Run
  `python3 scripts/prepare_release.py patch`, edit
  `.github/release-notes/vX.Y.Z.md`, and open a pull request. Merging it starts
  the release.
- **From a tag:** push `vX.Y.Z` on a commit whose metadata states that version.

The workflow publishes only after every check passes, so a failed run
creates no tag. Fix the problem on `main` and run the workflow with version `current` to
release the version that `main` already states.

To try a release without publishing anything, run the workflow with **dry_run**.
It works on any branch.

## What The Workflow Does

| Job | Result |
|---|---|
| Prepare version | Bumps the version in every file that states it, runs `make ci-static`, and merges the version commit to `main`. |
| Checks | Runs `make ci-duckdb` on the sanitizer build of that commit. |
| Build | Builds the extension for Linux and macOS (arm64), Windows and WebAssembly with DuckDB extension-ci-tools. |
| Test | Runs `make ci-duckdb` on the built Linux and macOS extensions with the released DuckDB CLI. |
| Publish GitHub release | Creates the tag and the release with the built extensions and the community manifest. |
| Update community catalog | Opens the pull request that updates `finance` in `duckdb/community-extensions`. |

## Repository Settings

Two settings let the workflow do every step. Without them it still publishes a
release that starts from a pull request or a tag.

- **Settings > Actions > General > Allow GitHub Actions to create and approve
  pull requests** lets **Run workflow** merge the version bump.
- The Actions secret `COMMUNITY_EXTENSIONS_TOKEN`, a classic personal access
  token with the `public_repo` scope, opens the community catalog pull request
  from the `community-extensions` fork. Without it, the job summary shows the
  manifest to submit by hand.

## Community Publication

`finance` is available from DuckDB Community Extensions. Users get a new version
after the DuckDB team merges the catalog pull request. The workflow changes only
`version` and `repo.ref` in the catalog entry.

The community install smoke workflow runs weekly and fails if the upstream
catalog entry or install path stops working. It verifies:

```sql
INSTALL finance FROM community;
LOAD finance;
```

and executes `examples/community_install_smoke.sql` against the downloaded DuckDB
CLI. Run it by hand after the catalog update lands.
