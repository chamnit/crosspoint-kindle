#!/bin/sh
# Launcher tests (kual/crosspoint/bin/crosspoint.sh) with stand-in apps and
# stubbed Kindle commands. Runs the launcher with each shell given (default:
# sh, plus busybox ash when installed; the Kindle uses busybox ash).
#
#   tests/launcher_test.sh            # all shells found
#   tests/launcher_test.sh "busybox ash"
#
# Cases: a normal run (first frame, log moved, cleanup), an early exit
# (start-up lines land before the exit message), a hang before the first
# frame (watchdog report, CrossPoint stopped, cleanup finished), a hang after
# the first frame but before the log moved, Exit with and without a hang
# afterwards (exit watchdog), and leaving a cgroup freezer group. The fixed /tmp paths mean cases run one at a time.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'pkill -f "crosspoint-test-hang" 2>/dev/null; rm -rf "$WORK"' EXIT
FAILS=0

mkdir -p "$WORK/stub" "$WORK/ext/bin" "$WORK/cg/freezer/kual"
for c in lipc-get-prop lipc-set-prop iptables start stop; do
    printf '#!/bin/sh\nexit 1\n' >"$WORK/stub/$c"
done
# No Kindle UI processes, so nothing is paused; "Xorg" is a stand-in process
# when FAKE_XORG_PID is set.
printf '#!/bin/sh\n[ "$1" = Xorg ] && [ -n "${FAKE_XORG_PID:-}" ] && { echo "$FAKE_XORG_PID"; exit 0; }\nexit 1\n' >"$WORK/stub/pidof"
chmod +x "$WORK/stub/"*
cp "$ROOT/kual/crosspoint/bin/crosspoint.sh" "$WORK/ext/bin/"
echo THAWED >"$WORK/cg/freezer/kual/freezer.state"
echo "cgroup $WORK/cg/freezer cgroup rw,relatime,freezer 0 0" >"$WORK/cg/mounts"
printf '3:freezer:/\n' >"$WORK/cg/at-root"
printf '3:freezer:/kual\n' >"$WORK/cg/in-kual"
# Input device lists: the PW4's touchscreen and another one.
printf 'I: Bus=0018\nN: Name="goodix-ts"\nH: Handlers=event2\n\n' >"$WORK/goodix"
printf 'I: Bus=0000\nN: Name="pt_mt"\nH: Handlers=event3\n\n' >"$WORK/other-touch"

# Stand-in apps. "Moving the log" mimics KindleStartLog.cpp.
app() { printf '#!/bin/sh\n%s\n' "$1" >"$WORK/ext/bin/crosspoint"; chmod +x "$WORK/ext/bin/crosspoint"; }
MOVE='cat "$CPK_START_LOG" >>"$CPK_LOG_FILE"; rm -f "$CPK_START_LOG"; exec >>"$CPK_LOG_FILE" 2>&1'
HANG='exec sh -c "sleep 1000; : crosspoint-test-hang"'
EXIT='echo "[kindle] exit requested from the menu" >&2; [ -n "${CPK_EXIT_FIFO:-}" ] && echo exit >"$CPK_EXIT_FIFO"'

run() {  # run <shell> <cgroup file> [env...]
    sh_cmd="$1"; cg="$2"; shift 2
    rm -rf "$WORK/data"; mkdir -p "$WORK/data"
    : >"$WORK/cg/freezer/cgroup.procs"
    (cd "$WORK" && env PATH="$WORK/stub:$PATH" CPK_DATA_DIR="$WORK/data" \
        CPK_TEST_CGROUP_SELF="$WORK/cg/$cg" CPK_TEST_MOUNTS="$WORK/cg/mounts" \
        CPK_TEST_INPUT_DEVICES="$WORK/other-touch" \
        CPK_START_TIMEOUT=3 CPK_EXIT_TIMEOUT=3 "$@" $sh_cmd ext/bin/crosspoint.sh --foreground >/dev/null 2>&1)
    LOGF="$WORK/data/crosspoint.log"
}
has() { grep -q -- "$1" "$LOGF"; }
check() {  # check <name> <condition...>
    name="$1"; shift
    if "$@"; then echo "  ok   $name"; else echo "  FAIL $name"; FAILS=$((FAILS + 1)); fi
}
line_of() { grep -n -- "$1" "$LOGF" | head -n 1 | cut -d: -f1; }
before() { a="$(line_of "$1")"; b="$(line_of "$2")"; [ -n "$a" ] && [ -n "$b" ] && [ "$a" -lt "$b" ]; }
no_tmp_left() { [ ! -e /tmp/crosspoint-start.log ] && [ ! -e /tmp/crosspoint-start.log.kept ]; }
stopped() { ! pgrep -f crosspoint-test-hang >/dev/null; }

SHELLS="$*"
if [ -z "$SHELLS" ]; then
    SHELLS="sh"
    command -v busybox >/dev/null 2>&1 && SHELLS="sh|busybox ash"
fi
IFS='|'
for shell in $SHELLS; do
    unset IFS
    echo "== $shell"

    app "echo '[kindle] first frame shown' >&2; $MOVE; echo '[kindle] bye' >&2"
    run "$shell" at-root
    check "normal: first frame line in the log" has "first frame shown"
    check "normal: app lines before the exit message" before "kindle\] bye" "exited normally"
    check "normal: cleanup finished" has "== done"
    check "normal: no watchdog" eval '! has "== watchdog"'
    check "normal: /tmp start-up log gone" no_tmp_left

    app "echo '[kindle] no touchscreen found' >&2; exit 4"
    run "$shell" at-root
    check "early exit: start-up lines before the exit message" before "no touchscreen found" "found no touchscreen"
    check "early exit: cleanup finished" has "== done"
    check "early exit: /tmp start-up log gone" no_tmp_left

    app "echo '[kindle] touch: test' >&2; $HANG"
    run "$shell" at-root
    check "hang: watchdog report" has "watchdog: no first frame"
    check "hang: thread list in the report" has "^-- thread"
    check "hang: start-up lines in the log" has "touch: test"
    check "hang: CrossPoint stopped" stopped
    check "hang: cleanup finished" has "== done"

    app "echo '[kindle] first frame shown' >&2; $HANG"
    run "$shell" at-root
    check "hang before the log moved: watchdog says the frame was shown" has "first frame shown, but the log did not move"
    check "hang before the log moved: CrossPoint stopped" stopped
    check "hang before the log moved: cleanup finished" has "== done"

    app "echo '[kindle] first frame shown' >&2; $MOVE; sleep 1; $EXIT; echo '[kindle] bye' >&2"
    run "$shell" at-root
    check "exit: normal quit, no exit watchdog" eval '! has "exit watchdog"'
    check "exit: cleanup finished" has "== done"
    check "exit: FIFO removed" test ! -e /tmp/crosspoint-exit.fifo

    app "echo '[kindle] first frame shown' >&2; $MOVE; sleep 1; $EXIT; $HANG"
    run "$shell" at-root
    check "exit hang: exit watchdog report" has "exit watchdog: CrossPoint still running"
    check "exit hang: thread list in the report" has "^-- thread"
    check "exit hang: CrossPoint stopped" stopped
    check "exit hang: cleanup finished" has "== done"

    # CPK_TOUCH_GRAB=0: Xorg paused while CrossPoint runs, resumed after.
    # Named "Xorg" so busybox ash's built-in pidof (it skips the stub) finds it.
    cp "$(command -v sleep)" "$WORK/Xorg"
    "$WORK/Xorg" 300 & XPID=$!
    app "echo '[kindle] first frame shown' >&2; $MOVE; echo \"xorg state: \$(awk '/^State/ {print \$2}' /proc/$XPID/status)\" >&2"
    run "$shell" at-root FAKE_XORG_PID="$XPID" CPK_TOUCH_GRAB=0
    check "no grab: Xorg paused" has "paused Xorg ($XPID)"
    check "no grab: Xorg stopped while CrossPoint ran" has "xorg state: T"
    check "no grab: Xorg resumed after" eval '[ "$(awk "/^State/ {print \$2}" /proc/$XPID/status)" != T ]'
    run "$shell" at-root FAKE_XORG_PID="$XPID"
    check "default: Xorg left running" eval '! has "paused Xorg"'
    run "$shell" at-root FAKE_XORG_PID="$XPID" CPK_TEST_INPUT_DEVICES="$WORK/goodix"
    check "goodix-ts: shared mode chosen automatically" has "goodix-ts touchscreen: shared"
    check "goodix-ts: Xorg paused" has "paused Xorg ($XPID)"
    check "goodix-ts: Xorg resumed after" eval '[ "$(awk "/^State/ {print \$2}" /proc/$XPID/status)" != T ]'
    run "$shell" at-root FAKE_XORG_PID="$XPID" CPK_TEST_INPUT_DEVICES="$WORK/goodix" CPK_TOUCH_GRAB=1
    check "goodix-ts with CPK_TOUCH_GRAB=1: held as before" eval '! has "paused Xorg"'
    kill "$XPID" 2>/dev/null

    app "echo '[kindle] first frame shown' >&2; $MOVE"
    run "$shell" in-kual
    check "freezer group: left for the top level" has "moved to the top-level freezer group"
    check "freezer group: pid written" test -s "$WORK/cg/freezer/cgroup.procs"
    run "$shell" in-kual CPK_KEEP_CGROUP=1
    check "freezer group: CPK_KEEP_CGROUP=1 stays" has "staying there"
    run "$shell" at-root
    check "freezer group: nothing to do at the top level" eval '! has "freezer group /"'
    IFS='|'
done
unset IFS

if [ "$FAILS" -eq 0 ]; then echo "ALL PASS"; else echo "$FAILS FAILED"; exit 1; fi
