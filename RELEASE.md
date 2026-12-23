# Releasing TrenchBroom

This document explains how a release goes from the first release candidate to the final release: how versions, tags and branches are named, what CI does with a tag, and how fixes get into a release once `master` has moved on.

In short: releases are tagged on `master` for as long as everything merged into `master` is meant to be released. Once a PR that should not go into the release is merged, a release branch is needed, which branches off `master` before that PR. From then on, fixes are merged into `master` first and cherry-picked onto the release branch, and the remaining releases are tagged on the release branch.

## 1. Versions and tags

A version is `<year>.<number>`, where the number counts the releases of that year, starting at 1: `2026.1`, `2026.2`, `2026.3`.

| Tag                | Meaning                                | Example       |
|--------------------|----------------------------------------|---------------|
| `v<version>-RC<n>` | Release candidate `n`, counting from 1 | `v2026.3-RC1` |
| `v<version>`       | Final release                          | `v2026.3`     |

The tag is the only place the version is recorded. The build reads it with `git describe --tags` (see `cmake/Utils.cmake`), and the updater parses the tag names of the GitHub releases with the same pattern (see `lib/TbUiLib/src/UpdateVersion.cpp`). A build of a commit after a tag gets a version such as `v2026.3-RC1-38-g88e2656a10`.

Plain tags are enough, annotated tags are not needed:

```bash
git tag v2026.3-RC1 <commit>
git push origin v2026.3-RC1
```

Every tag pushed to GitHub starts a release build and creates a draft release, so push only release tags. Keep backup tags and the like local.

## 2. What CI does with a tag

Pushing a tag runs the CI workflow (`.github/workflows/ci.yml`) for the tagged commit, on whichever branch it is. Tag builds use link time optimization and do not enable the standard library's hardening checks. In addition, CI

- signs and notarizes the macOS builds,
- uploads the packages for Linux, macOS and Windows, each with an `.md5` file, to a draft GitHub release for the tag,
- publishes the manual to the folder named after the tag in the [TrenchBroom/manual](https://github.com/TrenchBroom/manual) repository, for example `v2026.3-RC1`. For a final release, it also points `latest` to that folder, so https://trenchbroom.github.io/manual/latest always shows the manual of the latest release. Release candidates leave `latest` alone.

## 3. Publishing the release

Once all builds have finished, open the draft release on GitHub:

1. Check that all eight files are attached: the four packages and their `.md5` files. Don't rename them. The updater picks the package for its platform by name.
2. Set the title: `TrenchBroom 2026.3 Release Candidate 1` for a release candidate, `TrenchBroom 2026.3` for the final release.
3. Write the release notes, starting from those of the previous release.
4. Mark a release candidate as a pre-release. Mark a final release as the latest release.
5. Publish it.

The updater relies on these flags. It never offers drafts, and it offers pre-releases only to users who have enabled *Include pre-releases* in the preferences.

## 4. Release candidates from master

As long as everything that is merged into `master` should go into the release, tag the release candidates on `master`. Fixes for a release candidate are merged into `master` as usual, and the next release candidate is tagged on `master` again. If nothing gets in the way, the final release is tagged on `master` too.

## 5. Release branches

### When to create one

A release branch is needed once the first PR that should not be in the release is merged into `master`, for example a new feature that is not ready for a release candidate yet. The branch does not have to exist before that PR is merged, but it must branch off `master` before that PR.

### Naming

The release branch is named `releases/<version>`, for example `releases/2026.3`. The prefix keeps the release branches together and apart from the tags, such as `v2026.3`.

### Creating it

Create the branch from the last `master` commit before the first PR that should not be released. If that PR is not merged yet, this is the tip of `master`. Then create the cherry-pick label for the version, see the next section:

```bash
git fetch origin
# Before the PR is merged:
git push origin origin/master:refs/heads/releases/2026.3
# After the PR is merged:
git push origin <merge commit of the PR>^:refs/heads/releases/2026.3

gh label create 2026.3-cherrypick --description "Cherry-pick onto releases/2026.3"
```

If fixes for the release were merged into `master` after that PR but before the branch was created, the branch does not contain them. Add the cherry-pick label to their PRs and start the cherry-pick workflow by hand for each of them, see [Labels added after the merge](#labels-added-after-the-merge).

From now on, tag the release candidates and the final release on the release branch.

CI does not build pushes to a release branch, but it builds PRs against it (start the builds with `@bot runci` as usual) and its tags.

### After the release

Once the final release is published, delete the release branch. The tag keeps its commits.

```bash
git push origin --delete releases/2026.3
```

## 6. Getting fixes onto a release branch

Fixes are not made on the release branch directly. Fix the bug on `master` with a normal PR, then cherry-pick the PR onto the release branch. This way, `master` never misses a fix that was released.

### The cherry-pick label

To request a cherry-pick onto `releases/<version>`, add the label `<version>-cherrypick` to the PR against `master`, for example `2026.3-cherrypick` for `releases/2026.3`. A PR can have several of these labels, one per release branch.

When the PR is merged, the cherry-pick workflow (`.github/workflows/cherry-pick.yml`) does the following for each label:

1. It creates the branch `cherrypick-<PR>-<version>` from the release branch, for example `cherrypick-5655-2026.3`.
2. It cherry-picks the commits of the PR onto it with `git cherry-pick -x`, so each commit records where it came from. A squash-merged PR is cherry-picked as its single commit.
3. It opens a PR against the release branch with the same title as the original PR, so that the generated release notes list the fix under its own title.
4. It comments `@bot runci` on the new PR, which starts the builds.
5. It comments on the original PR with a link to the new one.

Review and merge the cherry-pick PR like any other PR, then tag the next release candidate on the release branch.

The workflow pushes, opens the PR and comments `@bot runci` with the
`AUTOSQUASH_PUSH_TOKEN` secret, because PRs created with the workflow's own token need their builds approved by hand, and its comments don't trigger the bot. The cherry-pick PRs are therefore shown as opened by the owner of that token.

### Labels added after the merge

The workflow runs when the PR is merged. If the label was added later, start the workflow by hand, either under *Actions → Cherry-pick → Run workflow* with the PR number, or with:

```bash
gh workflow run cherry-pick.yml -f pr=5655
```

If the branch `cherrypick-<PR>-<version>` already exists, the workflow leaves it alone.

### When the cherry-pick fails

If the workflow cannot cherry-pick the PR onto a release branch, it comments on the original PR, opens no PR for that branch and the run fails. This happens when

- the cherry-pick conflicts, or the release branch already contains some of the changes,
- the release branch does not exist,
- the push is refused, for example because the PR changes files in `.github/workflows` and the token lacks the `workflow` scope.

Then cherry-pick the PR by hand. For a PR that was merged with a merge commit:

```bash
git fetch origin
git switch -c cherrypick-5655-2026.3 origin/releases/2026.3
git cherry-pick -x <merge commit>^1..<merge commit>^2
# resolve the conflicts, then: git cherry-pick --continue
git push origin cherrypick-5655-2026.3
gh pr create --base releases/2026.3 --title "<title of #5655>" --body "- #5655"
```

Then comment `@bot runci` on the new PR to start the builds.
