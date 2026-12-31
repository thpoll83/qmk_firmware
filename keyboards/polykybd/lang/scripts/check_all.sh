#!/bin/bash
# Every check of the language tables at the same time, about 15 seconds. Run it after
# run_cog.sh and before a commit that changes a language.
#
#   lang/scripts/check_all.sh [PolyKybdHost checkout]     (default: beside this repo)
#
# Needs PyYAML in `python3` (set PYTHON for another one). Prints one line per check, and the
# output of the ones that fail. Exit code 1 when one fails.
PY=${PYTHON:-python3}
KB=$(cd "$(dirname "$0")/../.." && pwd) || exit 2          # keyboards/polykybd
HOST=${1:-${POLYKYBD_HOST_DIR:-$KB/../../../PolyKybdHost}}
[ -d "$HOST/polyhost" ] || { echo "no PolyKybdHost checkout in $HOST"; exit 2; }
HOST=$(cd "$HOST" && pwd)          # a relative path is relative to the caller, so before the cd
cd "$KB" || exit 2
export POLYKYBD_HOST_DIR=$HOST
LOG=$(mktemp -d) || exit 2
trap 'rm -rf "$LOG"' EXIT

# Each check leaves NAME (its output), and NAME.end when it passed. A check without .end failed.
# check NAME COMMAND...: the exit code decides.
check() { local n=$1; shift; "$@" > "$LOG/$n" 2>&1 && echo ok > "$LOG/$n.end"; }
# quiet NAME COMMAND...: the script lists what is wrong, so it must also print nothing.
quiet() { local n=$1; shift; "$@" > "$LOG/$n" 2>&1 && ! [ -s "$LOG/$n" ] && echo ok > "$LOG/$n.end"; }

( check legends     "$PY" lang/scripts/check_legends_os.py
  check layout-log  "$PY" lang/scripts/check_layout_log.py ) &
( quiet altgr-hints "$PY" lang/scripts/gen_altgr_hints.py
  check dead-levels "$PY" lang/scripts/gen_dead_levels.py --host "$HOST" --check ) &
( quiet os-legends  "$PY" lang/scripts/gen_os_legends.py
  check glyphs      "$PY" dev/tools/check_glyph_coverage.py ) &
( check letters     "$PY" lang/scripts/check_layout_letters.py
  check compact     "$PY" lang/scripts/gen_compact_lang.py --check
  check regions     "$PY" lang/scripts/_gen_region_tables.py --check ) &
wait

bad=0
for f in "$LOG"/*; do
    n=${f##*/}
    case $n in *.end) continue;; esac
    if [ -e "$LOG/$n.end" ]; then echo "ok    $n"
    else bad=1; echo "FAIL  $n"; tail -n 20 "$LOG/$n" | sed 's/^/      /'; fi
done
exit $bad
