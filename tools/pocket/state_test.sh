#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# World Rally (Pocket): the save states' proofs, in simulation. From the
# repository root, with the harness built (PIX=jlrh OBJ=build/obj_ss
# sim/wrally/build.sh) and the ROM images in build/pocket:
#
#   tools/pocket/state_test.sh set <set> [first every last [frames]]
#       One run plays the race's inputs and never saves. Another, on the same
#       inputs, saves from frame <first> to <last> at every <every>: its
#       pictures, samples and 68000 accesses must be the first's. Then every
#       file is loaded into a board that has only run its start-up, read back
#       (the same file), let go, and held to the run that never saved for
#       <frames> (300).
#   tools/pocket/state_test.sh refuse <set> <another set>
#       Files of the other set, of this one with another ROM sum, size or
#       version, and of zeros: each refused, the game's pictures, samples and
#       accesses those of a run that was sent nothing.
#   tools/pocket/state_test.sh pocket <set> <frame>
#       A saving run and one loaded from its file, the same to the clock, the
#       sound too. Then through pocket_state.sv with the bridge's clock: the
#       same file as the board's own window gives, a save and a load with the Pocket's menu
#       open, a wake, the bridge at its fastest, and files cut short or never
#       followed by Savestate Load, after which the game starts again.
#   tools/pocket/state_test.sh still <set> [frame ...]
#       The pictures shown while a save is read out at the Pocket's own pace
#       (64 KB at 159 KB/s): one still, for each frame saved at.
#
# INPUTS= the input plan (build/sim/race.txt), OUT= where the runs go
# (build/sim/states), BIN= the harness, JOBS= runs at a time (2).
set -uo pipefail
BIN="${BIN:-build/obj_ss/tb_wrally}"; OUT="${OUT:-build/sim/states}"
INPUTS="${INPUTS:-build/sim/race.txt}"; JOBS="${JOBS:-2}"
SETS=(wrally wrallya wrallyb wrallyc wrallyd wrallye wrallyac wrallyat wrallyata)
CMP="python3 -I tools/pocket/state_compare.py"
fails=0
game() { local i; for i in "${!SETS[@]}"; do [ "${SETS[$i]}" = "$1" ] && echo "$i" && return; done; echo "no set $1" >&2; exit 2; }
run() { # dir set frames [args]: one run, its log in dir/log
    local d=$1 s=$2 n=$3; shift 3; mkdir -p "$d"
    "$BIN" "build/pocket/$s.rom" "$n" "$d" --game "$(game "$s")" --crc --inputs "$INPUTS" "$@" > "$d/log" 2>&1
}
slot() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do sleep 0.5; done; }
ok()  { if [ "$1" = 0 ]; then echo "PASS  $2"; else echo "FAIL  $2"; fails=$((fails + 1)); fi; }
same() { # what, reference, run, [args]
    local w=$1 t rc; shift
    t=$($CMP "$@"); rc=$?; ok $rc "$w: $(echo "$t" | grep -v -E '^(PASS|FAIL)$' | paste -sd';' -)"
}
# the file apart from its count of frames frozen (bytes 28 to 31)
samefile() { cmp -s <(head -c 28 "$1") <(head -c 28 "$2") && cmp -s <(tail -c +33 "$1") <(tail -c +33 "$2"); }

cmd=${1:-}; shift || true
case "$cmd" in
set)
    s=$1; first=${2:-400}; every=${3:-350}; last=${4:-1450}; n=${5:-300}
    d=$OUT/$s; rm -rf "$d"; mkdir -p "$d"
    run "$d/ref" "$s" $((last + n + 20)) & slot
    run "$d/sav" "$s" $((last + 5)) --state-save "$first" "$d/s" --save-every "$every" &
    wait
    same "$s saving against never saving" "$d/ref" "$d/sav" --whole --min $((last - 5))
    files=("$d"/s_*.sta); i=0
    for f in "${files[@]}"; do
        slot; b=$(basename "$f" .sta)
        run "$d/$b" "$s" 100000 --state-load "$f" --load-at 4 --resave "$d/$b.again" --after "$n" &
        i=$((i + 1)); echo "$i of ${#files[@]}"
    done
    wait
    for f in "${files[@]}"; do
        b=$(basename "$f" .sta)
        samefile "$f" "$d/$b.again"; ok $? "$s $b read back"
        same "$s $b loaded against never saving" "$d/ref" "$d/$b" --min $((n - 5))
        grep -h "froze in frame" "$d/sav/log" | grep "/$b.sta" | sed 's/.*froze/      froze/'
    done ;;
refuse)
    s=$1; o=$2; d=$OUT/refuse; rm -rf "$d"; mkdir -p "$d"
    run "$d/ref" "$s" 130 & slot
    run "$d/mine" "$s" 100000 --state-save 60 "$d/mine.sta" --after 2 & slot
    run "$d/other" "$o" 100000 --state-save 60 "$d/other.sta" --after 2 & wait
    python3 -I - "$d" <<'P'
import sys
d = sys.argv[1]; b = bytearray(open(d + "/mine.sta", "rb").read())
def out(n, at, v):
    c = bytearray(b); c[at] ^= v; open(f"{d}/{n}.sta", "wb").write(c)
out("magic", 0, 1); out("version", 5, 1); out("set", 7, 2); out("size", 9, 1); out("words", 15, 1); out("sum", 18, 1)
open(d + "/zeros.sta", "wb").write(bytes(len(b)))
P
    for k in other magic version set size words sum zeros; do
        slot; run "$d/r_$k" "$s" 130 --state-load "$d/$k.sta" --load-at 40 --pocket &
    done; wait
    for k in other magic version set size words sum zeros; do
        grep -q "answered an error (the game goes on)" "$d/r_$k/log"; ok $? "a file of wrong $k: refused"
        same "a file of wrong $k: the game" "$d/ref" "$d/r_$k" --whole --min 100
    done ;;
pocket)
    s=$1; f=$2; n=60; d=$OUT/pocket; rm -rf "$d"; mkdir -p "$d"
    run "$d/ref" "$s" $((f + n + 20)) & slot
    run "$d/win" "$s" 100000 --state-save "$f" "$d/win.sta" --after "$n" --from-letgo & slot
    run "$d/br" "$s" 100000 --state-save "$f" "$d/br.sta" --after "$n" --pocket & slot
    run "$d/menu" "$s" 100000 --state-save "$f" "$d/menu.sta" --after "$n" --pocket --pocket-menu & wait
    samefile "$d/win.sta" "$d/br.sta"; ok $? "the bridge's file is the window's"
    same "saving through the bridge" "$d/ref" "$d/br" --min $((n - 5))
    same "saving with the menu open" "$d/ref" "$d/menu" --min $((n - 5))
    run "$d/lwin" "$s" 100000 --state-load "$d/win.sta" --load-at 4 --after "$n" & slot
    L="--state-load $d/br.sta --load-at 4 --pocket --after $n"
    run "$d/l" "$s" 100000 $L --resave "$d/br.again" & slot
    run "$d/l75" "$s" 100000 $L --pocket-period 75 & slot
    run "$d/wake" "$s" 100000 $L --pocket-reset & slot
    run "$d/lmenu" "$s" 100000 --state-load "$d/menu.sta" --load-at 4 --pocket --after "$n" & slot
    run "$d/cut" "$s" 60 $L --pocket-cut 30000 & slot
    run "$d/noload" "$s" 60 $L --pocket-noload & wait
    same "saved beside loaded" "$d/win" "$d/lwin" --clock --whole --min $((n - 1))
    samefile "$d/br.sta" "$d/br.again"; ok $? "loaded and read back"
    for k in l l75 wake lmenu; do same "loaded ($k)" "$d/ref" "$d/$k" --min $((n - 5)); done
    grep -q "answered an error (the game starts again)" "$d/cut/log"; ok $? "a file cut short: an error, and the game starts again"
    # (not to the access: the OKI's sample counters run on through any reset)
    for k in cut noload; do
        python3 -I - "$d/ref/board.txt" "$d/$k/board.txt" <<'P'
import sys
ref, run = ([int(l.split()[3]) for l in open(f)] for f in sys.argv[1:3])
k = next((k for k in range(1, len(run) - 40) if all(abs(a - b) <= 4 for a, b in zip(run[k:], ref[1:]))), None)
sys.exit(k is None)
P
        ok $? "($k) its 68000's accesses a frame a power-on's from there"
    done ;;
still)
    s=$1; shift; [ $# -gt 0 ] || set -- 264 613 1450
    for f in "$@"; do
        slot; d=$OUT/still/$s-$f; rm -rf "$d"
        run "$d" "$s" 100000 --state-save "$f" "$d.sta" --after 3 --pocket --pocket-period 1870 &
    done; wait
    for f in "$@"; do
        d=$OUT/still/$s-$f; n=$(wc -l < "$d/held.txt" | tr -d ' '); u=$(cut -d' ' -f2 "$d/held.txt" | sort -u | wc -l | tr -d ' ')
        [ "$n" -ge 20 ] && [ "$u" = 1 ]; ok $? "$s at $f: $n pictures shown while the state was read, $u different"
    done ;;
*)  sed -n '4,33p' "$0"; exit 2 ;;
esac
echo; [ $fails = 0 ] && echo "ALL PASS" || { echo "$fails FAILED"; exit 1; }
