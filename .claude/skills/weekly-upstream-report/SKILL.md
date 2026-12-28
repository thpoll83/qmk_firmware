---
name: weekly-upstream-report
description: Read-only report on what upstream QMK changed since PolyKybd last merged it, whether it breaks PolyKybd, and whether to integrate now. Use for the weekly routine or when asked "what's new upstream", "should we update QMK".
---

# Weekly upstream report

Read-only: no push, branch, PR or label. Trial merges and builds only in a scratch copy.

## 0. Prepare

1. Work in `/home/user/qmk_firmware`. Check that `origin` is `thpoll83/qmk_firmware`.
2. If `../polykybd-claude` is missing, say so in the report and continue.
3. Unshallow if `git rev-parse --is-shallow-repository` says `true`. Add the `upstream`
   remote (`https://github.com/qmk/qmk_firmware`) if it is missing. Fetch `upstream
   master --tags`, and `origin master PolyKybd`, all with `--no-recurse-submodules`.
4. If the upstream fetch fails, say so at the top, fall back to `origin/master` and call
   it possibly stale. Do not read qmk/qmk_firmware through GitHub tools.
5. Analyse `origin/PolyKybd`, not the checked-out branch, which can be older.

## 1. Find the base

`BASE` = the newest upstream release tag whose content is in PolyKybd.

```bash
git describe --tags --abbrev=0 --match '[0-9]*' $(git merge-base origin/PolyKybd upstream/master)
git log origin/PolyKybd --format='%h %cs %s' --grep='Merge upstream QMK' -5
```

If the log names a newer tag than the first command, that merge was squashed: use that
tag as `BASE` and report the squash (#449 did this with 0.34.8).

`TARGET` = the newest stable upstream tag. List the commits after it separately. If
`BASE` is `TARGET`, say so, report only the commits after it, and stop.

## 2. Summarise BASE..TARGET

- Developer: core/API, drivers, platforms (ChibiOS, pico-sdk, RP2040), build, CLI.
- User: new keyboards and features, behaviour changes, fixes.
- Include new `docs/ChangeLog` and `docs/breaking_changes_history.md` entries.

## 3. Compare with PolyKybd

1. Grep `keyboards/polykybd` and `modules/polykybd` for every removed or renamed symbol.
2. Read the patched files from `keyboards/polykybd/docs/build/upstream-patches.md`. Never
   hardcode the list. Report which ones upstream touched.
3. Report files we patch that the tracker does not list:
   `git diff --stat BASE..origin/PolyKybd -- tmk_core quantum platforms builddefs drivers`
4. Compare the submodule pins. If `lib/chibios-contrib` moved, the vendored USB driver
   copy needs the check in `upstream-patches.md`.
5. Report changes to `quantum/keycodes.h` (the host keeps a copy).
6. Trial merge without a branch: `git merge-tree --write-tree origin/PolyKybd TARGET`.
   Report conflicts, and check every tracker marker in the resulting tree.
7. If it merges cleanly, build split72, split42 and the DOOM monolith
   (`-e POLYKYBD_DOOM=yes`) from that tree in a scratch copy, one after another. Report
   errors and the size change.

## 4. Report, in this order

1. Staleness: date of the latest commit on `upstream/master`, `origin/master`, PolyKybd
2. Developer summary
3. User summary
4. Breaking changes, patched files, submodules, trial merge and builds
5. Recommendation: now or wait, for and against
6. Plan 1: the `mirror-master-with-upstream` skill, plus anything unusual this week
7. Plan 2: the `merge-upstream-into-branch` skill, plus anything unusual this week.
   Always: merge commit, never squash; labels one call at a time; HIL `SKIP` lines;
   hardware flash before merge.

State what was not checked. Keep both summaries short.
