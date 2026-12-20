#!/bin/sh
# Launch CrossPoint Reader on a jailbroken Kindle (started from KUAL).
#
# While CrossPoint runs, the Kindle UI (cvm, the Java framework, on older
# firmware; the window manager on all) is paused
# with SIGSTOP so it does not draw over us or react to touches. Whatever
# happens to CrossPoint - normal exit, crash, kill - the cleanup trap resumes
# the framework and puts the screensaver, light and firewall back.
#
# The launcher also stops the Kindle status bar, keeps the screensaver away,
# turns Wi-Fi off (CrossPoint turns it on for File Transfer) and opens the
# firewall for the file transfer ports.
#
# Leave CrossPoint: Home > "Exit CrossPoint..." (it asks first).
#
# Options: --show-log prints the end of the last log on screen; --verbose
# logs every touch; --foreground (Library scriptlets) runs without detaching.

EXT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
DATA_DIR="${CPK_DATA_DIR:-/mnt/us/crosspoint}"
LOG="$DATA_DIR/crosspoint.log"
BIN="$EXT_DIR/bin/crosspoint"

if [ "$1" = "--show-log" ]; then
    # Print the end of the last log on screen (eips draws text rows).
    eips -c
    if [ -f "$LOG" ]; then
        row=1
        tail -n 38 "$LOG" | cut -c1-60 | while IFS= read -r line; do
            eips 0 "$row" "$line" >/dev/null 2>&1
            row=$((row + 1))
        done
    else
        eips 0 1 "No CrossPoint log yet"
    fi
    exit 0
fi

# KUAL waits for its child; re-run ourselves detached so the menu can close.
# A Library scriptlet passes --foreground instead: its runner (sh_integration)
# is a Kindle app that closes as soon as the script returns, and the Kindle
# then switches back to the Library. Detached, that switch overlapped the
# cvm pause below, and on resume the framework reported "Application Error"
# (Paperwhite 2). In the foreground the runner stays the active app until
# CrossPoint exits, as with KOReader.
if [ "$1" = "--foreground" ]; then
    shift
elif [ "$1" != "--child" ]; then
    mkdir -p "$DATA_DIR"
    nohup "$0" --child "$@" >/dev/null 2>&1 &
    exit 0
else
    shift
fi

mkdir -p "$DATA_DIR"
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.old"
# Append mode: CrossPoint appends to the same file through its own descriptor
# once its start-up log moves here (KindleStartLog.cpp).
exec >>"$LOG" 2>&1
echo "== CrossPoint for Kindle, $(date)"
cat /proc/version 2>/dev/null

# Process groups (issue #10). On the Paperwhite 4 (5.18.1, stock UI) the
# launcher, CrossPoint and the start-up watchdog all stopped at once, at
# different points in different versions, about 0.3 s after start; that
# fits the Kindle freezing the process group KUAL runs in (the cgroup
# freezer) more than a stuck driver. Log the groups, and leave a freezer
# group for the top-level one before starting anything, so the Kindle cannot
# freeze CrossPoint with it. Children inherit the group. CPK_KEEP_CGROUP=1
# skips the move. Paths are overridable for tests.
CG_SELF="${CPK_TEST_CGROUP_SELF:-/proc/self/cgroup}"
CG_MOUNTS="${CPK_TEST_MOUNTS:-/proc/mounts}"
leave_freezer_group() {
    [ -r "$CG_SELF" ] || return 0
    echo "process groups: $(tr '\n' ' ' <"$CG_SELF")"
    mine="$(awk -F: '$2 ~ /(^|,)freezer(,|$)/ {print $3; exit}' "$CG_SELF")"
    { [ -n "$mine" ] && [ "$mine" != "/" ]; } || return 0
    root="$(awk '$3 == "cgroup" && $4 ~ /(^|,)freezer(,|$)/ {print $2; exit}' "$CG_MOUNTS")"
    if [ -z "$root" ]; then
        echo "in freezer group $mine; its mount point was not found"
        return 0
    fi
    echo "in freezer group $mine (state: $(cat "$root$mine/freezer.state" 2>/dev/null))"
    if [ "$CPK_KEEP_CGROUP" = "1" ]; then
        echo "staying there (CPK_KEEP_CGROUP=1)"
    elif echo "$$" >"$root/cgroup.procs" 2>/dev/null || echo "$$" >"$root/tasks" 2>/dev/null; then
        echo "moved to the top-level freezer group"
    else
        echo "could not leave the freezer group"
    fi
}
leave_freezer_group

if [ ! -x "$BIN" ]; then
    chmod +x "$BIN" 2>/dev/null
fi

# Optional settings: plain NAME=value lines only.
if [ -f "$EXT_DIR/crosspoint.conf" ]; then
    while IFS= read -r line; do
        case "$line" in
            ''|'#'*) continue ;;
            [A-Za-z_]*=*) export "$line" ;;
        esac
    done < "$EXT_DIR/crosspoint.conf"
fi
export CROSSPOINT_SIM_SD="${CROSSPOINT_SIM_SD:-/mnt/us}"
HTTP_PORT="${CROSSPOINT_SIM_HTTP_PORT:-80}"
WS_PORT=$((HTTP_PORT + 1))
[ "$1" = "--verbose" ] && export CPK_DEBUG_TOUCH=1

lipc_get() { lipc-get-prop "$1" "$2" 2>/dev/null; }

CVM_PID="$(pidof cvm)"
AWESOME_PID="$(pidof awesome)"
XORG_PID=""
STATUSBAR_STOPPED=""
OLD_LIGHT="$(lipc_get com.lab126.powerd flIntensity)"
LIGHT_MAX="$(lipc_get com.lab126.powerd flMaxIntensity)"
OLD_WIFI="$(lipc_get com.lab126.cmd wirelessEnable)"
APP_PID=""
WATCH_PID=""
# powerd events to watch. An explicit list, not '*': the cleanup stops the
# watcher by this command line, and the Kindle itself may run
# "lipc-wait-event -m com.lab126.powerd *" (seen on the Scribe).
POWERD_EVENTS="goingToScreenSaver,outOfScreenSaver,exitingScreenSaver,readyToSuspend,suspending,resuming,wakeupFromSuspend"

# Start-up lines CrossPoint never moved to $LOG (it exited or hung before
# its first frame, or could not open $LOG). Appended once, then removed.
append_start_log() {
    for f in "$START_LOG" "$START_LOG.kept"; do
        if [ -n "$f" ] && [ -s "$f" ]; then
            echo "-- start-up log (from $f):"
            cat "$f"
        fi
        [ -n "$f" ] && rm -f "$f"
    done
}

cleanup() {
    # Ignore further signals, do not restore their default: the start-up
    # watchdog stops CrossPoint and then signals this script, and that signal
    # can land after the cleanup has started. Dying here would leave the
    # Kindle UI paused.
    trap '' INT TERM HUP
    trap - EXIT
    # Give the Kindle UI back first and write to the log (on /mnt/us) only
    # afterwards: if writes to /mnt/us hang (issue #10, Paperwhite 4), a log
    # line here would keep the Kindle UI paused.
    [ -n "${EXITWD_PID:-}" ] && kill "$EXITWD_PID" 2>/dev/null
    if [ -n "$WATCH_PID" ]; then
        kill "$WATCH_PID" 2>/dev/null
        pkill -f "lipc-wait-event com.lab126.powerd $POWERD_EVENTS" 2>/dev/null
    fi
    [ -n "$APP_PID" ] && kill "$APP_PID" 2>/dev/null
    for p in "$HTTP_PORT" "$WS_PORT"; do
        iptables -D INPUT -p tcp --dport "$p" -j ACCEPT 2>/dev/null
    done
    iptables -D INPUT -p udp --dport 8134 -j ACCEPT 2>/dev/null
    iptables -D INPUT -p udp --dport 5353 -j ACCEPT 2>/dev/null
    lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null
    if [ -n "$CPK_WIFI_WAS_TURNED_OFF" ] && [ -n "$OLD_WIFI" ]; then
        lipc-set-prop com.lab126.cmd wirelessEnable "$OLD_WIFI" 2>/dev/null
    fi
    # The light is shared: the Kindle keeps the level CrossPoint left.
    [ -n "$STATUSBAR_STOPPED" ] && start statusbar >/dev/null 2>&1
    # Xorg first: the window manager and the UI talk to it.
    [ -n "$XORG_PID" ] && kill -CONT $XORG_PID 2>/dev/null
    [ -n "$AWESOME_PID" ] && kill -CONT "$AWESOME_PID" 2>/dev/null
    lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null
    [ -n "$CVM_PID" ] && kill -CONT "$CVM_PID" 2>/dev/null
    # Make the Kindle UI repaint the whole screen over our last frame.
    sleep 1
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home 2>/dev/null
    echo "== cleanup"
    [ -n "$CPK_WIFI_WAS_TURNED_OFF" ] && [ -n "$OLD_WIFI" ] && echo "Wi-Fi radio restored ($OLD_WIFI)"
    # Start-up lines CrossPoint never moved to this log (no first frame).
    append_start_log
    [ -s "$WATCHDOG_REPORT" ] && cat "$WATCHDOG_REPORT"
    [ -n "${EXIT_REPORT:-}" ] && [ -s "$EXIT_REPORT" ] && cat "$EXIT_REPORT"
    [ -n "${EXIT_FIFO:-}" ] && rm -f "$EXIT_FIFO"
    echo "== done"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

# Pause the Kindle UI: hide the status bar (pillow), stop the separate
# status bar job (it keeps drawing the clock over apps even with pillow
# disabled), pause the window manager, then the framework. Same as KOReader.
lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null
if [ -f /etc/upstart/statusbar.conf ] && stop statusbar >/dev/null 2>&1; then
    STATUSBAR_STOPPED=1
    echo "stopped statusbar job"
fi
sleep 1
# Does any input device report KEY_POWER (116)? Read from the "B: KEY="
# bitmaps in /proc/bus/input/devices: hex words, the rightmost holding keys
# 0 and up. Checked as both 32-bit (word 3, bit 20) and 64-bit (word 1,
# bit 52) words, so a misread never takes the pause away from a model with
# a power key (PW3, Scribe).
has_power_key() {
    awk '
        function bit(w, n,   d) {   # bit n of hex word w
            while (length(w) < 16) w = "0" w
            d = index("0123456789abcdef", tolower(substr(w, 16 - int(n / 4), 1))) - 1
            if (d < 0) return 0
            return int(d / (2 ^ (n % 4))) % 2
        }
        /^B: KEY=/ {
            n = split(substr($0, 8), w, " ")
            if (n >= 4 && bit(w[n - 3], 20)) found = 1
            if (n >= 2 && length(w[n - 1]) > 8 && bit(w[n - 1], 52)) found = 1
        }
        END { exit found ? 0 : 1 }
    ' /proc/bus/input/devices 2>/dev/null
}
# Kindle 8th gen: no input device has the power key, and its presses reach
# powerd only through the framework. Leave cvm running there, so the button
# and the cover work (CrossPoint then shows its own sleep screen).
if [ -z "$CPK_PAUSE_KINDLE_UI" ] && [ -n "$CVM_PID" ] && [ -r /proc/bus/input/devices ] &&
   ! has_power_key; then
    CPK_PAUSE_KINDLE_UI=wm
    echo "no power key device: framework left running for powerd"
fi
# CPK_PAUSE_KINDLE_UI=0 (crosspoint.conf) leaves the window manager and the
# framework running. On the Kindle 8th gen the power button reaches powerd
# only through the framework: with cvm paused, presses changed nothing
# (powerd stayed Active, no events). CrossPoint still holds the touchscreen,
# and the status bar and pillow stay off, so the Kindle UI stays hidden.
if [ "$CPK_PAUSE_KINDLE_UI" = "0" ]; then
    echo "Kindle UI left running (CPK_PAUSE_KINDLE_UI=0)"
    AWESOME_PID=""
    CVM_PID=""
elif [ "$CPK_PAUSE_KINDLE_UI" = "wm" ]; then
    # Only the window manager: the framework keeps relaying the power button.
    CVM_PID=""
    if [ -n "$AWESOME_PID" ]; then
        kill -STOP "$AWESOME_PID"
        echo "paused awesome ($AWESOME_PID); framework left running (CPK_PAUSE_KINDLE_UI=wm)"
    fi
else
    if [ -n "$AWESOME_PID" ]; then
        kill -STOP "$AWESOME_PID"
        echo "paused awesome ($AWESOME_PID)"
    fi
    if [ -n "$CVM_PID" ]; then
        kill -STOP "$CVM_PID"
        echo "paused cvm ($CVM_PID)"
    else
        # Firmware 5.16+ (e.g. the Scribe) has no cvm: its UI (KPPMainApp) draws
        # through Xorg and awesome, which is paused above, as KOReader does. The
        # pen's ink handler is kept out by CrossPoint holding the pen devices.
        echo "no cvm (newer firmware); the paused window manager keeps the UI off the screen"
    fi
fi

# Touchscreen hold, chosen automatically unless crosspoint.conf sets
# CPK_TOUCH_GRAB: off (0) on Kindles whose touchscreen is "goodix-ts" (the
# Paperwhite 4), where releasing the hold at exit looped in the kernel
# (issue #10); on (1) elsewhere. The shared mode was tested on the Scribe
# (same Xorg/KPPMainApp stack): reading, menus, sleep and wake by button and
# cover, two exits, all clean.
INPUT_DEVICES="${CPK_TEST_INPUT_DEVICES:-/proc/bus/input/devices}"
if [ -z "${CPK_TOUCH_GRAB:-}" ]; then
    if grep -q '^N: Name="goodix-ts"' "$INPUT_DEVICES" 2>/dev/null; then
        export CPK_TOUCH_GRAB=0
        echo "goodix-ts touchscreen: shared, not held (CPK_TOUCH_GRAB=0, automatic)"
    fi
fi

# CPK_TOUCH_GRAB=0 (issue #10): CrossPoint leaves the touchscreen shared
# instead of holding it (on the Paperwhite 4, releasing the hold at exit
# looped in the kernel). Xorg, which reads the touchscreen for the Kindle UI,
# is paused instead, so the UI neither sees touches nor draws. The cleanup
# resumes it first. Not done with CPK_PAUSE_KINDLE_UI=0.
if [ "${CPK_TOUCH_GRAB:-1}" = "0" ] && [ "$CPK_PAUSE_KINDLE_UI" != "0" ]; then
    XORG_PID="$(pidof Xorg 2>/dev/null)"
    if [ -n "$XORG_PID" ]; then
        kill -STOP $XORG_PID
        echo "paused Xorg ($XORG_PID): touchscreen shared (CPK_TOUCH_GRAB=0)"
    else
        echo "CPK_TOUCH_GRAB=0 but no Xorg running: the Kindle UI may see touches"
    fi
fi
lipc-set-prop com.lab126.powerd preventScreenSaver 1 2>/dev/null

# Wi-Fi draws power even when idle. Turn the radio off while CrossPoint runs;
# CrossPoint turns it on for its network screens (file transfer) and the
# cleanup puts it back as it was. CPK_KEEP_WIFI=1 in crosspoint.conf skips this.
if [ "$CPK_KEEP_WIFI" != "1" ] && [ -n "$OLD_WIFI" ]; then
    lipc-set-prop com.lab126.cmd wirelessEnable 0 2>/dev/null
    export CPK_WIFI_WAS_TURNED_OFF=1
    echo "Wi-Fi radio off (was $OLD_WIFI)"
fi

# Let the Wi-Fi file transfer page and Calibre/discovery through the firewall.
for p in "$HTTP_PORT" "$WS_PORT"; do
    iptables -I INPUT -p tcp --dport "$p" -j ACCEPT 2>/dev/null
done
iptables -I INPUT -p udp --dport 8134 -j ACCEPT 2>/dev/null
# mDNS, so http://crosspoint.local/ finds the transfer page (KindleMdns.cpp).
iptables -I INPUT -p udp --dport 5353 -j ACCEPT 2>/dev/null

cd "$DATA_DIR" || exit 1

# CrossPoint starts with the Kindle's light (KindleSettings.cpp); only
# numbers: models without a front light answer with an error text.
case "$OLD_LIGHT" in ''|*[!0-9]*) ;; *) export CPK_KINDLE_LIGHT="$OLD_LIGHT" ;; esac
case "$LIGHT_MAX" in ''|*[!0-9]*) ;; *) export CPK_KINDLE_LIGHT_MAX="$LIGHT_MAX" ;; esac
# No front light: powerd has no positive flMaxIntensity. Some of these
# Kindles still have a /sys/class/backlight entry (Kindle 7th gen, issue #9),
# so CrossPoint would show light controls that do nothing.
if command -v lipc-get-prop >/dev/null 2>&1; then
    case "$LIGHT_MAX" in
        ''|*[!0-9]*|0) export CPK_KINDLE_NO_LIGHT=1; echo "no front light (powerd has no flMaxIntensity)" ;;
    esac
fi
# Start-up output goes to RAM (/tmp) until the first frame; CrossPoint then
# moves it to $LOG (KindleStartLog.cpp). See issue #10.
START_LOG=/tmp/crosspoint-start.log
WATCHDOG_REPORT=/tmp/crosspoint-watchdog.txt
EXIT_REPORT=/tmp/crosspoint-exit-watchdog.txt
EXIT_FIFO=/tmp/crosspoint-exit.fifo
rm -f "$START_LOG" "$START_LOG.kept" "$WATCHDOG_REPORT" "$EXIT_REPORT" "$EXIT_FIFO"
export CPK_LOG_FILE="$LOG" CPK_START_LOG="$START_LOG"
mkfifo "$EXIT_FIFO" 2>/dev/null && export CPK_EXIT_FIFO="$EXIT_FIFO"
"$BIN" >"$START_LOG" 2>&1 &
APP_PID=$!
echo "started CrossPoint ($APP_PID)"

# Start-up watchdog: if CrossPoint has not shown its first frame within
# CPK_START_TIMEOUT seconds (default 45), give up and give the Kindle UI
# back, so a start-up that hangs never leaves a frozen screen (issue #10:
# Paperwhite 4). It touches only /tmp and /proc until the UI is back: on the
# PW4 writes to /mnt/us seemed to hang, and v0.3.2's watchdog, which read and
# wrote the log there, hung with them. It records where CrossPoint's threads
# wait (kernel stacks; folder names only, no file names) in $WATCHDOG_REPORT
# and the kernel log (dmesg), stops CrossPoint, then signals this script: a
# process stuck in the kernel may not die, and the cleanup must run anyway.
# Start-up is over once CrossPoint has shown its first frame and moved the
# start-up log to $LOG (or renamed it to .kept when $LOG cannot be opened):
# the file is then gone. The line alone is not enough, because the move
# itself writes to /mnt/us and could hang. 0 turns it off.
START_TIMEOUT="${CPK_START_TIMEOUT:-45}"
case "$START_TIMEOUT" in ''|*[!0-9]*) START_TIMEOUT=45 ;; esac
LAUNCHER_PID=$$
watchdog_report() {
    if [ -n "${1:-}" ]; then
        echo "== $1; CrossPoint threads:"
    elif grep -q '^\[kindle\] first frame shown' "$START_LOG" 2>/dev/null; then
        echo "== watchdog: first frame shown, but the log did not move to $LOG within $START_TIMEOUT s; CrossPoint threads:"
    else
        echo "== watchdog: no first frame after $START_TIMEOUT s; CrossPoint threads:"
    fi
    for t in /proc/"$APP_PID"/task/*; do
        [ -d "$t" ] || continue
        echo "-- thread ${t##*/} $(cat "$t/comm" 2>/dev/null): $(grep '^State' "$t/status" 2>/dev/null | tr -s '\t' ' ') wchan=$(cat "$t/wchan" 2>/dev/null)"
        cat "$t/stack" 2>/dev/null
    done
    echo "-- open files (folders only):"
    for f in /proc/"$APP_PID"/fd/*; do
        p="$(readlink "$f" 2>/dev/null)"
        case "$p" in /*/*) echo "  ${f##*/} -> ${p%/*}/" ;; *) echo "  ${f##*/} -> $p" ;; esac
    done
    echo "-- mounts of /mnt/us and /tmp:"
    grep -E ' /mnt/(us|base-us) | /tmp ' /proc/mounts 2>/dev/null
}
if [ "$START_TIMEOUT" -gt 0 ]; then
    (
        n=0
        while [ "$n" -lt "$START_TIMEOUT" ]; do
            sleep 1
            kill -0 "$APP_PID" 2>/dev/null || exit 0
            [ -e "$START_LOG" ] || exit 0
            n=$((n + 1))
        done
        watchdog_report >"$WATCHDOG_REPORT" 2>&1
        if [ -w /dev/kmsg ]; then
            while IFS= read -r line; do
                echo "crosspoint: $line" >/dev/kmsg
            done <"$WATCHDOG_REPORT"
        fi
        kill -KILL "$APP_PID" 2>/dev/null
        kill -TERM "$LAUNCHER_PID" 2>/dev/null
    ) &
fi

# Exit watchdog (issue #10): one PW4 exit stopped between "exit requested"
# and "bye", where CrossPoint releases the touchscreen, so the launcher never
# got to its cleanup and the Kindle UI stayed paused. When the user picks
# Exit, CrossPoint writes to $EXIT_FIFO; this reader blocks on it (no
# wake-ups while reading a book). If CrossPoint is still running
# CPK_EXIT_TIMEOUT seconds (default 15) later, it records the threads like
# the start-up watchdog, stops CrossPoint and signals this script. 0 = off.
EXIT_TIMEOUT="${CPK_EXIT_TIMEOUT:-15}"
case "$EXIT_TIMEOUT" in ''|*[!0-9]*) EXIT_TIMEOUT=15 ;; esac
EXITWD_PID=""
if [ -n "${CPK_EXIT_FIFO:-}" ] && [ "$EXIT_TIMEOUT" -gt 0 ]; then
    (
        read -r _ <"$EXIT_FIFO" || exit 0
        n=0
        while [ "$n" -lt "$EXIT_TIMEOUT" ]; do
            sleep 1
            kill -0 "$APP_PID" 2>/dev/null || exit 0
            n=$((n + 1))
        done
        watchdog_report "exit watchdog: CrossPoint still running $EXIT_TIMEOUT s after Exit" >"$EXIT_REPORT" 2>&1
        if [ -w /dev/kmsg ]; then
            while IFS= read -r line; do
                echo "crosspoint: $line" >/dev/kmsg
            done <"$EXIT_REPORT"
        fi
        kill -KILL "$APP_PID" 2>/dev/null
        kill -TERM "$LAUNCHER_PID" 2>/dev/null
    ) &
    EXITWD_PID=$!
fi

# Log every powerd event (sleep, wake, suspend; to diagnose models whose
# power button only powerd sees), and after the Kindle wakes from its
# screensaver ask CrossPoint to redraw.
# One lipc-wait-event per event, not one long-running "-m" listener: piped,
# its output sits in a stdio buffer, so events never reached this loop
# (Kindle 8th gen: no powerd line in the log across real suspends). A
# process that exits after each event flushes it.

if command -v lipc-wait-event >/dev/null 2>&1; then
    (
        while kill -0 "$APP_PID" 2>/dev/null; do
            line="$(lipc-wait-event com.lab126.powerd "$POWERD_EVENTS" 2>/tmp/crosspoint-lipc-wait.err)"
            rc=$?
            if [ "$rc" -ne 0 ]; then
                fails=$((${fails:-0} + 1))
                [ "$fails" -le 3 ] && echo "[powerd] watcher: lipc-wait-event exit $rc: $(head -c 200 /tmp/crosspoint-lipc-wait.err)"
                sleep 1
                continue
            fi
            set -- $line
            event="$1"
            [ -n "$event" ] || continue
            shift
            echo "[powerd] $(date +%H:%M:%S) $event $*"
            case "$event" in
                goingToScreenSaver)
                    # CrossPoint shows its own sleep screen (HalGPIO.cpp)
                    kill -USR2 "$APP_PID" 2>/dev/null
                    ;;
                outOfScreenSaver)
                    kill -USR1 "$APP_PID" 2>/dev/null   # redraw
                    # The running Kindle UI repaints itself after waking and
                    # can land over part of the page: redraw again after it.
                    if [ -z "$CVM_PID" ]; then
                        ( sleep 1; kill -USR1 "$APP_PID" 2>/dev/null
                          sleep 2; kill -USR1 "$APP_PID" 2>/dev/null ) &
                    fi
                    ;;
            esac
        done
    ) &
    WATCH_PID=$!
    echo "powerd watcher started"
else
    echo "lipc-wait-event not found: no powerd watcher"
fi

wait "$APP_PID"
STATUS=$?
APP_PID=""
append_start_log  # before the exit message, so the log reads in order
case "$STATUS" in
    0) echo "CrossPoint exited normally" ;;
    3) echo "CrossPoint could not open the screen (start it from the Kindle home screen in portrait)" ;;
    4) echo "CrossPoint found no touchscreen (set CPK_TOUCH_DEVICE in crosspoint.conf)" ;;
    *) echo "CrossPoint exited with status $STATUS" ;;
esac
exit 0
