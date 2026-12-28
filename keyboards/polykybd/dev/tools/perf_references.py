#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Find the two perf reports a perf run is compared with (qmk-test.yml, perf-references).

- **release**: the `perf_split72_v<version>.json` asset of the newest release that has one.
- **before**: the newest perf run on the PolyKybd branch or a release tag whose commit is
  in the history of the measured commit. A run on a release tag gets none: a release is
  compared with the release before it.

Writes `release.json` and `before.json` to `--out`, and `release_name` and `before_name`
to `$GITHUB_OUTPUT`. A reference that does not exist is left out and is not an error:
the perf run then uses the release report in polykybd-ctnd, or shows no "before" column.

Needs `gh` with a token that can read actions and contents.
"""
import argparse
import io
import json
import os
import re
import subprocess
import zipfile

ASSET = re.compile(r"^perf_split72_v([0-9][0-9A-Za-z.]*)\.json$")
TAG = re.compile(r"^PolyKybd-fw-v[0-9][0-9A-Za-z.]*$")
BRANCH = "PolyKybd"
REPORT = "perf-report.json"


def gh(path, accept=None):
    """The raw bytes of a GitHub API GET."""
    cmd = ["gh", "api", path] + (["-H", f"Accept: {accept}"] if accept else [])
    return subprocess.run(cmd, check=True, capture_output=True).stdout


def pick_release(releases, current_tag):
    """(version, asset id) of the newest published release with a perf report."""
    for rel in releases:
        if rel.get("draft") or rel.get("prerelease") or rel.get("tag_name") == current_tag:
            continue
        for asset in rel.get("assets", []):
            match = ASSET.match(asset["name"])
            if match:
                return match.group(1), asset["id"]
    return None


def reference_runs(artifacts, sha):
    """The usable perf reports of the default branch and of release tags, newest first."""
    out = []
    for art in artifacts:
        run = art.get("workflow_run") or {}
        branch = run.get("head_branch") or ""
        if art.get("expired") or run.get("head_sha") == sha:
            continue
        # A fork can name its branch PolyKybd too.
        if run.get("head_repository_id") != run.get("repository_id"):
            continue
        if branch == BRANCH or TAG.match(branch):
            out.append(art)
    return sorted(out, key=lambda a: a["created_at"], reverse=True)


def before_name(sha, behind):
    if not behind:
        return sha[:10]
    return f"{sha[:10]}, {behind} commit{'s' if behind != 1 else ''} before the base"


def report_in(archive):
    """The report in an artifact zip, or None: a failed run uploads only its log."""
    with zipfile.ZipFile(io.BytesIO(archive)) as z:
        for name in z.namelist():
            if os.path.basename(name) == REPORT:
                return json.loads(z.read(name))
    return None


def find_before(repo, sha, base, api=gh):
    listing = json.loads(api(f"repos/{repo}/actions/artifacts?name=perf-report&per_page=100"))
    for art in reference_runs(listing["artifacts"], sha):
        ref = art["workflow_run"]["head_sha"]
        if json.loads(api(f"repos/{repo}/compare/{ref}...{sha}?per_page=1"))["status"] != "ahead":
            continue
        report = report_in(api(f"repos/{repo}/actions/artifacts/{art['id']}/zip"))
        if report is None:
            continue
        behind = 0
        if base and base != ref:
            behind = json.loads(api(f"repos/{repo}/compare/{ref}...{base}?per_page=1"))["ahead_by"]
        return before_name(ref, behind), report
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--repo", required=True)
    parser.add_argument("--sha", required=True, help="the measured commit")
    parser.add_argument("--base", default="", help="the base commit of a pull request")
    parser.add_argument("--tag", default="", help="the release tag, on a release run")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    names = {"release_name": "", "before_name": ""}

    def save(kind, name, report):
        with open(os.path.join(args.out, f"{kind}.json"), "w", encoding="utf-8") as f:
            json.dump(report, f)
        names[f"{kind}_name"] = name
        print(f"{kind}: {name}")

    found = pick_release(json.loads(gh(f"repos/{args.repo}/releases?per_page=30")), args.tag)
    if found:
        version, asset = found
        save("release", version, json.loads(
            gh(f"repos/{args.repo}/releases/assets/{asset}", "application/octet-stream")))
    else:
        print("release: no release has a perf report yet, the one in polykybd-ctnd is used")
    if not args.tag:
        found = find_before(args.repo, args.sha, args.base)
        if found:
            save("before", *found)
        else:
            print(f"before: no perf run on {BRANCH} yet. Start qmk-test.yml there with tier perf.")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.writelines(f"{k}={v}\n" for k, v in names.items())


if __name__ == "__main__":
    main()
