#!/usr/bin/env python3
"""Check lang/layout_log.yaml: every change of a reference layout has a dated reason.

    python3 lang/scripts/check_layout_log.py [--base <git ref>]

The keycaps follow the layouts of os_layouts.yaml (check_legends_os.py), so a legend can only
change when the layout changes, or when a newer version of the system types something else.
Both are written in layout_log.yaml, and this check fails when

  - the last entry of a language does not name the layout of os_layouts.yaml;
  - an entry has no date, no reason, or no tested version of the system (a name in `versions`);
  - an entry goes back to an earlier layout without `back`: a newer version of the system, or
    the date the maintainer decided it;
  - with --base: a layout differs from the one in that commit without a new entry, a layout
    types other characters (os_typed.yaml) without a new entry under `versions`, or an entry of
    that commit is gone or names another layout, version or date. Its words may change.
"""
import argparse
import os
import re
import subprocess
import sys

import yaml

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYSTEMS = ("windows", "linux", "macos")
Loader = getattr(yaml, "CSafeLoader", yaml.SafeLoader)
DATE = r"\d{4}-\d\d-\d\d"
BACK = re.compile(rf"(newer version|maintainer {DATE}): \S.+", re.S)


def load(name, base=None):
    if base is None:
        with open(os.path.join(LANG, name), encoding="utf-8") as f:
            return yaml.load(f, Loader)
    done = subprocess.run(["git", "show", f"{base}:./{name}"], cwd=LANG, capture_output=True)
    return yaml.load(done.stdout.decode("utf-8"), Loader) if done.returncode == 0 else None


def layout(entry):
    """The name of the reference layout in one entry of os_layouts.yaml, or none."""
    entry = entry or {}
    return entry.get("klid") or entry.get("xkb") or entry.get("source") or "none"


def layouts(contract):
    return {(tag, system): layout(entry.get(system))
            for tag, entry in contract["languages"].items() for system in SYSTEMS}


def problems(log, contract):
    """The mistakes in the log itself, and where it does not fit the contract."""
    out, now = [], layouts(contract)
    for system, entries in log["versions"].items():
        dates = [str(e.get("date")) for e in entries]
        if dates != sorted(dates) or not all(re.fullmatch(DATE, d) for d in dates):
            out.append(f"versions, {system}: a date is missing or out of order")
        out += [f"versions, {system} {e.get('version')}: no `{part}`"
                for e in entries for part in ("version", "how", "changed") if not e.get(part)]
    versions = {system: {e.get("version") for e in entries} for system, entries in log["versions"].items()}
    for tag, per_system in log["layouts"].items():
        for system, entries in per_system.items():
            where, seen = f"{tag} {system}", [entries[0]["from"]]
            for e in entries:
                if not re.fullmatch(DATE, str(e.get("date"))) or not str(e.get("why") or "").strip():
                    out.append(f"{where}: an entry without a date or a reason")
                if e.get("tested") not in versions[system]:
                    out.append(f"{where}: `tested` is {e.get('tested')}, which is not in `versions`")
                if e["from"] != seen[-1]:
                    out.append(f"{where}: {e['date']} starts from {e['from']}, the entry before ends with {seen[-1]}")
                if e["to"] in seen and not BACK.fullmatch(str(e.get("back") or "")):
                    out.append(f"{where}: goes back to {e['to']} without `back: \"newer version: ...\"` "
                               "or `back: \"maintainer <date>: ...\"`")
                seen.append(e["to"])
            if now.get((tag, system)) != seen[-1]:
                out.append(f"{where}: os_layouts.yaml says {now.get((tag, system))}, the last entry {seen[-1]}")
    return out


def facts(node, where=()):
    """{place in the log: what each entry states}, without its words."""
    if isinstance(node, list):
        return {where: [tuple(str(e.get(k)) for k in ("date", "version", "tested", "from", "to")) for e in node]}
    return {k: v for name, sub in node.items() for k, v in facts(sub, where + (name,)).items()}


def unlogged(log, contract, typed, old_log, old_contract, old_typed):
    """What changed since a commit without a new entry in the log."""
    out, now, before = [], layouts(contract), layouts(old_contract)
    old_log = old_log or {"versions": {}, "layouts": {}}
    for part in ("versions", "layouts"):
        for where, entries in facts(old_log[part]).items():
            if facts(log[part]).get(where, [])[:len(entries)] != entries:
                out.append(f"{part}, {' '.join(where)}: an earlier entry is changed or gone. Add a new one instead")
    for (tag, system), name in now.items():
        was = before.get((tag, system))
        entries = log["layouts"].get(tag, {}).get(system) or []
        if was not in (None, name) and len(entries) == len(old_log["layouts"].get(tag, {}).get(system) or []):
            out.append(f"{tag} {system}: {was} -> {name} has no entry under `layouts`")
    for system in SYSTEMS:
        a, b = old_typed.get(system) or {}, typed.get(system) or {}
        other = sorted(n for n in a.keys() & b.keys()
                       if any((a[n].get(p) or {}) != (b[n].get(p) or {}) for p in ("keys", "caps")))
        if other and len(log["versions"].get(system) or []) == len(old_log["versions"].get(system) or []):
            out.append(f"{system}: {', '.join(other)} type other characters than before, and `versions` has no new entry")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", help="the commit to compare with, for example origin/PolyKybd")
    a = ap.parse_args()
    log, contract = load("layout_log.yaml"), load("os_layouts.yaml")
    found = problems(log, contract)
    if a.base:
        old = [load(n, a.base) for n in ("layout_log.yaml", "os_layouts.yaml", "os_typed.yaml")]
        if old[1] is None or old[2] is None:
            sys.exit(f"cannot read os_layouts.yaml and os_typed.yaml of {a.base}")
        found += unlogged(log, contract, load("os_typed.yaml"), *old)
    print("\n".join(found) or "every change of a reference layout has its reason")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
