# CLAUDE.md

Guidance for AI coding agents (Claude Code and others; `AGENTS.md` links
here) working in this repository. Read `README.md` first: it covers usage,
the touch layout, settings and the build.

## What this repo is

A port of CrossPoint Reader (ESP32 e-reader firmware) to jailbroken Kindles:
first the Paperwhite 3 (7th gen, i.MX6SL, 1072x1448 portrait, 300 ppi, touch
only), now also the Scribe (1st gen) and, untested, the Paperwhite 2; one
binary for all (README "Supported models", `docs/models.md`). It is a fork of `crosspoint-simulator` at `84c3421` (the first
commit): the simulator's host HAL compiles the firmware as a Linux program;
this fork replaces SDL with the Kindle framebuffer (FBInk), evdev input and
sysfs, and cross-compiles one static ARM binary. Changes in the simulator's
own files are marked `Kindle:`; new files are `src/Kindle*`, `kual/`,
`scriptlets/`, `tools/`. Firmware: release `2.1.0` (`67cd59b`; `2.1.0rc` `d227038` up to
v0.3.2, `6e7caa2` up to v0.2.1). Track upstream *releases* only, not development code.

## Build and test

```sh
tools/setup.sh   # once; pins every dependency
tools/build.py --firmware ../crosspoint-reader --deps ../deps \
               --sysroot ../kindle-sysroot --tc ../kindle-tc/kindle- -j8
tools/package.sh # build/crosspoint-kindle-v<VERSION>.zip (+ fonts/ from ../fonts-src)
g++ -std=c++17 -Isrc tests/kindle_input_test.cpp -o /tmp/kit && /tmp/kit
g++ -std=c++17 -Isrc tests/kindle_privacy_test.cpp src/KindlePrivacy.cpp -o /tmp/kpt && /tmp/kpt
g++ -std=c++17 -pthread -Isrc tests/kindle_mdns_test.cpp src/KindleMdns.cpp -o /tmp/kmt && /tmp/kmt
../kindle-tc/kindle-cc -O2 -static -Dwritev=checked_writev tests/kindle_stdio_test.c \
  src/KindleStdioWrite.c -o /tmp/kst && qemu-arm /tmp/kst /tmp/kst.txt
tests/launcher_test.sh   # launcher: watchdog, start-up log, freezer group (sh + busybox ash)
```

No PlatformIO: `tools/build.py` reproduces the simulator's source set and
flags. It compiles from `build/fw`, a hard-link mirror of the firmware in
which only `SOURCE_PATCHES` files are edited copies (headers included); the
firmware checkout is never modified. Each patch carries its reason. They
cover: board tag; Home menu "Exit CrossPoint..." (with confirmation); one-time
Kindle steps after settings load, the idle wait and the server wait (`main.cpp`); reader touch
zones and always-on page taps (`ReaderUtils.h`); light tap and screen tracking
(`ActivityManager.cpp`); hidden Kindle/jailbreak folders (`LibraryBuilder.cpp`,
`FileBrowserActivity.cpp`, kept in step, plus the `.kindle-library-N` marker in
`KindleSettings.cpp`); a 32-bit framebuffer index (`DirectPixelWriter.h`); Screen Margin up to 250
(`CrossPointSettings.h`, for the Scribe's long lines). An
`old` string that no longer matches stops the build.

Off-device runs: `qemu-arm build/crosspoint` with `CPK_FAKE_FB=<dir>` (frames
as PGM; `CPK_FAKE_PANEL=1860x2480` for a Scribe-sized panel, default PW3), `CROSSPOINT_SIM_SD=<dir>` (storage root) and
`CROSSPOINT_SIM_INPUT_SCRIPT` (scripted taps/swipes in *logical* pixels,
853x1152 portrait on the PW3 at 125%, 930x1240 on the Scribe at its default 200%; times are absolute within a segment, each `WAIT`
starts a segment and matches a log-line regex). Scripted input bypasses
`KindleInput` (the unit test covers that) and keeps the stock idle timing
unless `CPK_TEST_IDLE_WAIT=1`. Other test hooks: `CPK_TEST_SLEEP=1` with
`CPK_POWER_STATE_PATH`/`CPK_HALL_PATH`, `CPK_TEST_POWER_TAP_MS`,
`CPK_TEST_IP_DELAY_MS`, `CPK_POWER_LOG_SEC`.

CI: `.github/workflows/build.yml` runs the steps above on every push (setup,
build, unit tests, launcher tests, 20 s qemu start-up runs at PW3, PW2 and Scribe sizes, package); a `v*` tag matching
`VERSION` publishes the release with its CHANGELOG section.

## On-device testing

- Deploy: copy `build/pkg/extensions/crosspoint` to `/mnt/us/extensions/`
  (USB drive `extensions/`). Modern jailbreaks (hdnext, 5.16.3+) have no KUAL:
  also copy `build/pkg/documents/*.sh` to `/mnt/us/documents/` (the probe
  scriptlet is in `build/pkg/extras/`, copied there only for a device
  report); these scriptlets (`scriptlets/`) find the app in `extensions/crosspoint` or a
  future KPM install (`/mnt/us/kmc/kpm/packages/crosspoint`). Their
  `# Icon: icons/x.png` line is replaced by the PNG as a data: URI when
  packaging (`scriptlets/icons/`, drawn by `tools/make_icons.js`).
- Log: `/mnt/us/crosspoint/crosspoint.log` (previous run: `.old`).
- With a shell (USBNetwork or Wi-Fi SSH): `sh
  /mnt/us/extensions/crosspoint/bin/crosspoint.sh`. The launcher pauses `cvm`
  with SIGSTOP and its EXIT trap must always resume it. If a run hangs:
  `killall crosspoint; kill -CONT $(pidof Xorg) $(pidof awesome) $(pidof cvm)`.

## Invariants

- No personal data in what users share: every firmware log line passes
  through `HWCDC::write` (`src/HardwareSerial.h`), which drops Wi-Fi names,
  addresses, host names, user names and URL logins/tokens
  (`KindlePrivacy.cpp`; add a rule and a test line when the firmware logs a
  new one). The probe collects no host name or command lines. This port's
  own `[kindle]` messages must not print such values either.
- Logical sizes come from `kindle_geometry::get()` (panel from FBInk, zoom),
  never from `EInkDisplay::DISPLAY_*`, which are the largest supported panel
  (Scribe), used only for storage.
- No 16-bit framebuffer offsets: they fit the 800x480 Xteink (48 KB) but wrap
  on this panel. Two were found (`HalDisplay::drawImage`, `DirectPixelWriter`).
- The buffer-to-panel mapping is fixed (`HalDisplay.cpp panelMapping`, always
  RotateCW); the firmware rotates content itself. `HalGPIO.cpp
  panelToLogical()` must stay its exact inverse for each orientation.
- Pages are presented once: the B/W base only records the requested refresh
  mode and the gray pass presents base plus grays together.
  `cleanupGrayscaleBuffers()` must still present a pending base if the gray
  pass never happens. `KindleScreen` refreshes only the changed rectangle;
  FULL_REFRESH sends the whole panel with a flash.
- Startup failures exit (3 = no display, 4 = no touch) so the launcher
  restores the Kindle UI. Never leave the user on a frozen screen: the
  launcher's start-up watchdog (`CPK_START_TIMEOUT`, 45 s) waits for the
  `[kindle] first frame shown` line and otherwise records thread states and
  kernel stacks, kills CrossPoint and signals itself, so the cleanup runs
  even if CrossPoint is stuck in the kernel. Until the first frame nothing
  on that path may touch /mnt/us (a stuck write there blocks every other writer of the log):
  CrossPoint logs to `/tmp/crosspoint-start.log` (CPK_START_LOG) and moves
  it to the log (CPK_LOG_FILE, `KindleStartLog.cpp`) after the first frame
  (or renames it `.kept` if the log cannot be opened); the launcher opens the
  log in append mode for that; the watchdog reads only /tmp and /proc and
  watches until the /tmp file is gone; the touchscreen and pens are grabbed
  only after the move (`kindle_input::takeExclusive`, from `present()`), so
  a CrossPoint stuck before then holds no input device; the cleanup restores the UI before any log line and
  ignores INT/TERM/HUP (not default). Keep that line's text in step with
  `KindleScreen.cpp present()` (CI checks it).
- Never `writev()` with an empty first segment to `/mnt/us`: it is FUSE
  (`fuse.fsp`), and before Linux 4.4 `fuse_fill_write_pages()` then loops in
  the kernel if the next segment's page is not mapped (CVE-2015-8785:
  state R, survives SIGKILL, holds the file's lock). musl's stdio did that
  for every unbuffered write. `src/KindleStdioWrite.c` replaces musl's
  `__stdio_write()`; it copies the start of musl's `struct _IO_FILE`, so
  recheck it when the Zig version in `tools/setup.sh` changes. This was the
  cause of every PW4 hang (4.1.15); the PW3's 3.0.35 has the bug too, the
  Scribe's 4.9 does not.
- Exit watchdog: `kindleRequestExit()` writes to the launcher's FIFO
  (CPK_EXIT_FIFO, non-blocking); a reader blocked on it (no idle wake-ups)
  gives CrossPoint CPK_EXIT_TIMEOUT (15 s) to end, then reports, kills and
  signals the launcher like the start-up watchdog.
- Power key: every device reporting KEY_POWER is read (`keyFds`; the PW4
  has `snvs-powerkey` and `bd71827-power`, and its button arrives on the
  second); a press seen on several devices is passed on once (`powerDown`).
- Kindle mode (`CPK_KINDLE_MODE`, launcher): `koreader` (default on every
  model; tested on the PW3 and Scribe) = as KOReader on 5.x: pause only
  awesome (`CPK_PAUSE_KINDLE_UI=wm`), cvm keeps running, no
  preventScreenSaver, `CPK_POWERD_SLEEP=1` so `kindle_input::begin()` opens
  no power-key device and `powerdOwnsSleep()` is true (goingToScreenSaver ->
  own sleep screen -> powerd suspends). `classic` (default up to v0.3.2, and
  without `lipc-wait-event`) = pause awesome and cvm, block powerd's
  screensaver, read power key and cover, suspend via /sys/power/state.
  A shared-touchscreen mode that paused Xorg was removed: Xorg replayed all
  queued taps when resumed.
- The launcher leaves a cgroup freezer group for the top-level one before
  it starts anything (`leave_freezer_group`, `CPK_KEEP_CGROUP=1` = stay):
  a precaution from an early PW4 theory (the PW4 has no freezer group).
- Do not grab the power-key device: powerd reads it.
- HAL stub rule (from the simulator): when newer firmware calls a new HAL
  method, add a matching no-op in `src/Hal*.h`, mirroring its signature.
- `simulator_main.cpp` ends with `_exit()`: the render task never returns, so
  global destructors must not run.

## Input

- Touch layout is in the README table. `HalGPIO::wasSwipe` passes swipes in
  every direction. Menus' left 10% = Back, except on Home, whose rows start
  in the strip (synthesized in `kindleTouchUp`,
  not in the reader or keyboards). Two-finger tap = Home (`KindleInput.cpp`);
  longer two-finger holds do nothing. The only exit is Home > "Exit
  CrossPoint..." (patched `HomeActivity.cpp`, with confirmation).
- `KindleInput.cpp` reads both multitouch protocols: slots (`ABS_MT_SLOT`),
  and type A without slots (Kindle 10th gen), recognized by the first
  `SYN_MT_REPORT` and copied into the slots at `SYN_REPORT`.
- Page taps always work (`gestureAllowsTap` patched): the firmware default
  for both page-turn gestures is SWIPE_ONLY, and a reset settings file once
  left tap page turns off. Swipes follow the setting.
- A press and release read in the same poll (power key, cover) are split
  across two frames (`powerReleasePending`, `coverPressPending`), otherwise
  the firmware sees a 0 ms hold and ignores it.
- Idle: the patched main loop calls `kindleIdleWait()`, which blocks in
  `poll()` on the touch and power-key fds (500 ms cap) unless input is in
  flight.

## Sleep, power, Wi-Fi

- `CPK_KINDLE_MODE=koreader` (the default), or no power button device
  (Kindle 8th gen): powerd owns all sleep
  (`powerdOwnsSleep()` in HalGPIO.cpp). CrossPoint sets preventScreenSaver
  back to 0, leaves the cover to powerd (no hall polling), sends its own
  sleep requests to powerd (`powerButton 1`, then waits for the screensaver
  to come and go), resets powerd's idle timer (`touchScreenSaverTimeout`,
  once a minute while touched; it grabs the touchscreen) and drops touches
  while the screensaver shows. The launcher's powerd watcher (explicit event
  list, never '*': the Kindle may run its own '*' watcher, and cleanup pkills
  ours by command line) logs `[powerd]` events and sends SIGUSR2 on
  goingToScreenSaver and SIGUSR1 (screensaver gone, redraw) on
  outOfScreenSaver (one `lipc-wait-event` per event: piped, `-m` buffered
  its output). On the 8th gen the button reaches powerd only through cvm,
  one more reason to pause only awesome (`CPK_PAUSE_KINDLE_UI=wm`; `0` =
  pause nothing). goingToScreenSaver is
  turned into a power press (`pollKindleScreensaver`), so CrossPoint's own
  sleep screen shows; `powerdSleepUntilWake` then does not press powerd's
  button again. `redrawLast()` repaints only if the framebuffer no longer
  holds CrossPoint's last frame (each repaint is a full flash). Elsewhere
  CrossPoint sleeps the Kindle itself. A missed outOfScreenSaver (the
  watcher's per-event listener has gaps) is caught by
  `screensaverFlagStale()`: after 3 s with the flag up it asks powerd's
  `state` every second and clears the flag when powerd is active.
- Classic mode sleep/wake (`kindleSleepUntilWake` in HalGPIO.cpp): powerd stays Active
  while cvm is paused, so CrossPoint writes "mem" to /sys/power/state itself;
  soft sleep if refused. Queued power events are dropped before sleeping;
  power presses are ignored for 3 s after the wake restart (CPK_JUST_WOKE).
  The cover is the hall sensor sysfs file (`wario_hall0/hall_detect` on PW3,
  1 = closed), polled 2x/s. The log records every power-key event and the
  interrupts that changed across each suspend.
- Wi-Fi radio (`KindleNet.h setRadio`) is managed only when the launcher
  exports `CPK_WIFI_WAS_TURNED_OFF=1`. `WiFi.mode()` and `ESP.restart()` (a
  no-op restart on this port) drive it; `disconnect(wifioff)` does not (the
  firmware uses it to cancel joins).
- Front light: one light shared with the Kindle. The launcher passes
  powerd's flIntensity/flMaxIntensity (CPK_KINDLE_LIGHT, _MAX; numbers only);
  `KindleSettings.cpp` makes them CrossPoint's light at every launch and
  unsets CPK_KINDLE_LIGHT so the wake restart keeps in-app changes; the
  launcher does not restore the old level at exit. No light: when lipc
  exists and flMaxIntensity is not a positive number, the launcher exports
  CPK_KINDLE_NO_LIGHT=1 and `HalFrontlight::present()` is false (the 7th gen
  Basic has a backlight sysfs entry but no light).
- Web server (`src/WebServer.cpp`, from the simulator): multipart text
  fields are arguments on every route; the web page sends rename, mkdir and
  move as FormData. Its worker and the WebSocket threads call
  `kindle_wake::notify()` after queueing work (`KindleWake.h`); the patched
  main loop's skipLoopDelay branch calls `kindleServerWait()`, which sleeps
  on that eventfd and the input fds (50 ms cap, `CPK_SERVER_WAIT_MS`) only
  while a web server runs. Other skipLoopDelay activities keep yield().
- mDNS: `KindleMdns.cpp` (behind `src/ESPmDNS.h`) answers A queries for
  `crosspoint.local` on UDP 5353 while the firmware has MDNS begun (file
  transfer, Calibre); the launcher opens 5353 in the firewall. It logs the
  name only, never the address.
- Power log: `KindlePowerLog.cpp`; stock-reader baseline:
  `kual/crosspoint/bin/powerlog.sh`.

## Releases and licensing

- Fonts: one built in (Noto Sans). The zip's `fonts/` carries six OFL TTF
  families from google/fonts (pinned in `tools/setup.sh`, listed in
  `tools/package.sh`, each with its `OFL.txt`); the firmware loads TTF/OTF
  from `/mnt/us/fonts` because `BOARD_HAS_PSRAM` enables vector fonts.

- Source is MIT. The binary links FBInk (GPL-3.0-or-later), so it is GPLv3 as
  a whole. Its source offer is this repo at the tag plus the pinned upstream
  revisions in `THIRD_PARTY_NOTICES.md`; keep that table in step with
  `tools/setup.sh`. `tools/package.sh` puts all license texts in the zip.
- Release steps are in the README ("Making a release"); version in `VERSION`,
  history in `CHANGELOG.md`. Device reports come through
  `.github/ISSUE_TEMPLATE/device-report.yml` (probe.txt + crosspoint.log).
  After each report or on-device test, update the README "Test status" table
  (one row per model) and `docs/models.md`.

## Other Kindles (Scribe)

`docs/models.md` has the facts per model and what changed for the Scribe
(1st gen, 1860x2480, MediaTek, firmware 5.19.4: tested, works; pen not used). The panel size comes from FBInk at startup
(`kindle_screen::panelSize`); `EInkDisplay::DISPLAY_*` are the largest
supported panel (Scribe), for storage only. The default zoom scales with
the panel width (125% on the PW3, 200% cap on the Scribe). Off-device: `CPK_FAKE_PANEL=WxH`
(portrait) with `CPK_FAKE_FB`. Input devices are chosen by capability
(`classifyDevice`); pen digitizers are grabbed so the Kindle's ink handler
cannot draw over CrossPoint. New models: run the probe (`crosspoint --probe`,
KUAL "Probe this Kindle", scriptlet "CrossPoint Probe" -> `probe.txt`) and add
paths to the search lists rather than per-model code where possible. FBInk
handles the MediaTek display controller, which is why it stays.
