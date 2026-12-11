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
exec >"$LOG" 2>&1
echo "== CrossPoint for Kindle, $(date)"
cat /proc/version 2>/dev/null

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

cleanup() {
    trap - EXIT INT TERM HUP
    echo "== cleanup"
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
        echo "Wi-Fi radio restored ($OLD_WIFI)"
    fi
    # The light is shared: the Kindle keeps the level CrossPoint left.
    [ -n "$STATUSBAR_STOPPED" ] && start statusbar >/dev/null 2>&1
    [ -n "$AWESOME_PID" ] && kill -CONT "$AWESOME_PID" 2>/dev/null
    lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null
    [ -n "$CVM_PID" ] && kill -CONT "$CVM_PID" 2>/dev/null
    # Make the Kindle UI repaint the whole screen over our last frame.
    sleep 1
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home 2>/dev/null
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
"$BIN" &
APP_PID=$!
echo "started CrossPoint ($APP_PID)"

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
case "$STATUS" in
    0) echo "CrossPoint exited normally" ;;
    3) echo "CrossPoint could not open the screen (start it from the Kindle home screen in portrait)" ;;
    4) echo "CrossPoint found no touchscreen (set CPK_TOUCH_DEVICE in crosspoint.conf)" ;;
    *) echo "CrossPoint exited with status $STATUS" ;;
esac
exit 0
