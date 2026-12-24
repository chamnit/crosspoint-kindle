# Kindle models

Facts per model for the port, from `crosspoint --probe` / `bin/probe.sh`
(KUAL "Probe this Kindle", scriptlet "CrossPoint Probe").

| | Paperwhite 3 (7th gen) | Scribe (1st gen) |
| --- | --- | --- |
| Status | Supported, tested | Supported, tested: reading, touch, light, sleep and wake (button and cover), Wi-Fi, battery |
| Firmware tested | 5.x, KUAL jailbreak | 5.19.4, hdnext jailbreak (KPM, scriptlets, no KUAL) |
| SoC / userland | i.MX6SL, Cortex-A9 / armel | MediaTek, Cortex-A53 (`0xd03`) in 32-bit / armhf |
| RAM | 512 MB | 1 GB (about 550 MB available with the UI running) |
| FBInk name | PW3 | Scribe, codename Barolo, platform Bellatrix3, id `0x874` |
| Panel (portrait) | 1072 x 1448, 300 ppi | 1860 x 2480, 300 ppi |
| Framebuffer | 8 bpp | `hwtcon_v2`, 8 bpp, stride 1872 (rows padded), rota 3, virtual 1872 x 4960 |
| Touch | multitouch | `pt_mt`, 2 slots, x 0..1859, y 0..2479 (panel pixels, no swap or mirror), `ABS_MT_TOOL_TYPE`, no `BTN_TOUCH` |
| Pen | none | `WacomDigitizer` (raw, x 0..15624, y 0..20832) and `stylus-custom` (panel pixels); pressure 0..4095, tilt, keys 320 321 330 331 332 |
| Other ABS devices | none | `kx132-accel` (ABS_X/ABS_Y): must not be taken for touch |
| Power key | KEY_POWER | `bd71828-pwrkey`, KEY_POWER (116) |
| Battery | `wario_battery0/battery_capacity` | `/sys/class/power_supply/bd71827_bat/capacity` |
| Front light | powerd `flIntensity` 0..24 | powerd `flIntensity` 0..24 (sysfs `fp9966-bl0`, `fp9966-bl1`, 0..2047) |
| Cover | `wario_hall0/hall_detect` | `/sys/devices/platform/eink_hall/hall_detect` (1 = closed) |
| Sleep | `/sys/power/state` mem | `/sys/power/state`: `freeze mem` |
| Kindle UI | `cvm` (paused by the launcher) | no `cvm`: `KPPMainApp` draws through `Xorg`; `awesome` (window manager, paused like KOReader does on 5.19.4), `pillowd`, `JunoStatusBarDriver` (statusbar job, stopped). `Xorg` reads touch, pen and accelerometer; `WetInkHandler` reads the raw pen and draws ink into fb0 |
| Waveforms | GL16, GC16 | MTK; FBInk reports eclipse (night) waveforms, `can_wait_for_submission` |

## Paperwhite 2 (6th gen, Pinot): first report

From a user's issue with v0.1.0 (stock firmware, kernel 3.0.35-lab126,
KUAL): the launcher, FBInk detection and cleanup all work; v0.1.0 then
stopped because the panel (758 x 1024, 212 ppi) was not the PW3's fixed
size. The run-time panel size made for the Scribe removes that check. Same
SoC, kernel and PMIC (MAX77696) as the PW3; the reporter gives
`/sys/class/backlight/max77696-bl/` and
`/sys/class/power_supply/max77696-battery/` (now in the battery search).
Default zoom works out to 100% (212 ppi is close to CrossPoint's design).
Not yet known: touch device, cover sensor, memory headroom (256 MB RAM).

v0.2.0 on the PW2 (second report): the app works. Launched from a Library
scriptlet, exiting showed "Application Error" (not from KUAL): the scriptlet
runner closed at once because the launcher detached, so the Kindle's switch
back to the Library overlapped the cvm pause. Fixed by running scriptlet
launches in the foreground. The light was off while CrossPoint ran: its own
light setting starts off; now the first run starts from the Kindle's level.

## Paperwhite 2: second report (v0.2.1/v0.3.0)

Starts and exits cleanly (the scriptlet "Application Error" is gone), but
the front light went off while CrossPoint ran and came back at exit:
CrossPoint applied its own saved light setting (off), and v0.2.1 copied the
Kindle's level only on the first run after updating. Since then the light
is shared on every launch (KindleSettings.cpp, CPK_KINDLE_LIGHT /
CPK_KINDLE_LIGHT_MAX) and the launcher no longer restores the old level.

## Kindle (8th gen, 2016, "Basic 2", Eanab/Heisenberg): first report

From issue #5 (firmware 5.16.2.1.1, KUAL, v0.3.0): starts, touch, Back,
reading, images and Wi-Fi transfer by IP work. FBInk: "Basic 2", 600 x 800,
167 ppi, i.MX6 SoloLite, `mxc_epdc_fb`, stride 608, rota 3; default zoom 100%.

- Only one input device: `zforce2` multitouch (x 0..599, y 0..799). **No
  power button device**: powerd reads the button from the PMIC (bd7181x), so
  "Sleep button doesn't do anything" (log: `no power key device found`; the
  launcher's preventScreenSaver had turned powerd's handling off). Since
  then: with no power key device, CrossPoint sets preventScreenSaver 0 so
  powerd's own screensaver and sleep run; the launcher's outOfScreenSaver
  watcher makes CrossPoint redraw on wake, and it now logs every powerd
  event (`[powerd] ...`) to confirm this on the device. powerd then owns
  all sleep on this model: the cover too (CrossPoint stops polling the hall
  sensor, which powerd also watches), CrossPoint's auto-sleep presses
  powerd's virtual button (`powerButton`), CrossPoint resets powerd's idle
  timer (`touchScreenSaverTimeout`) while touched, since it grabs the
  touchscreen, and ignores touches between goingToScreenSaver (SIGUSR2) and
  outOfScreenSaver (SIGUSR1).
- Second test (firmware 5.16.2.1.1, WinterBreak, Library scriptlet, v0.3.1):
  the button still did nothing and auto-sleep failed
  (`lipc-set-prop -i com.lab126.powerd powerButton 1` exit 15). Found on the
  device, in order: the powerd watcher logged nothing (a piped
  `lipc-wait-event -m` buffers its output; now one call per event);
  preventScreenSaver did go to 0; with cvm paused, presses changed nothing
  (powerd stayed `active`, no events), so the button reaches powerd only
  through the framework; with nothing paused the button worked but the
  Kindle UI repainted over part of the page on wake; with only `awesome`
  paused the button worked and no Kindle lock screen appeared. The launcher
  now chooses that (`wm`) when no input device has KEY_POWER, and
  CrossPoint turns goingToScreenSaver into a power press, so its own sleep
  screen shows (tested: book cover and default), then wakes on the next
  press with one refresh. Auto-sleep and the cover not yet tested here.
- No front light (no `/sys/class/backlight`, powerd has no flIntensity):
  the light controls are now hidden.
- Battery `bd7181x_bat`; cover `/sys/devices/platform/heisenberg_hall.0/hall_detect` (no cover to test).
- `crosspoint.local` did not resolve: the port's mDNS (`src/ESPmDNS.h`) was
  the simulator's no-op, on every Kindle. Now a small responder
  (`src/KindleMdns.cpp`, v0.3.1).

## Scribe: changes made for it

- Panel size from FBInk at startup (`KindleScreen` `panelSize`); the
  compile-time maximums (`EInkDisplay::DISPLAY_*`) are now the Scribe's
  2480 x 1860. The default zoom scales with the panel width: 200% (the cap)
  on the Scribe, so the firmware draws 1240 x 930, close to the PW3's
  1152 x 853 layout. (At 125% it drew 1984 x 1488: text and tap targets too
  small on the first device test.)
- Touch device choice prefers multitouch, and skips the accelerometer and pen
  digitizers (`classifyDevice`, unit-tested with the Scribe's devices).
- Pen devices are grabbed while CrossPoint runs, so `WetInkHandler` cannot draw
  ink over it. The pen is not an input yet.
- Battery `bd71827_bat`, cover `/sys/devices/platform/*hall*/hall_detect`.
- Launcher: no `cvm` is normal on this firmware; `awesome`, pillow and the
  statusbar job are handled as on the PW3.

Image sizes follow the firmware's rules (natural pixel size unless the book's
CSS says otherwise), so on the larger page low-resolution images a book
stretches to full width look large and others look small; this is expected.

Rotation: native fb rotation 3 when upright, 1 when upside down. Started
upside down, the display turns CrossPoint's image but the touch panel does
not, so `touchQuirks` flips both touch axes at rota 1 on MediaTek (v0.2.1).

Confirmed on the device since: light, sleep and wake (power button and
cover; 1 = closed, as on the PW3), Wi-Fi, battery level. Not done: the pen
as input, palm rejection (`ABS_MT_TOOL_TYPE` is not read).
- Shared-touchscreen test (Xorg paused, touchscreen not held, pens held;
  build `2f8d82c`, firmware 5.19 kernel 4.9.77): two launches with reading,
  file browser, light panel, sleep and wake by power button and by cover,
  and two exits; no hang. (The mode was later removed: on the PW4 the
  resumed Xorg replayed every tap.)

## Paperwhite 4 (10th gen, 2018, Moonshine): first report (issue #10)

- Firmware 5.18.1, KUAL, i.MX6SLL, kernel 4.1.15-lab126. FBInk: 1072x1448,
  stride 1088, 8 bpp, rota 3.
- Power key: `/dev/input/event0` (`20cc000.snvs:snvs-powerkey`). Touch:
  `/dev/input/event2` (`goodix-ts`), multitouch, x 0..1072, y 0..1448 (seen
  under Inkwell, an Alpine Linux on the same Kindle).
- v0.3.1 started from the stock UI froze after logging the power key, before
  the next line (the power key grab test, then the touch device). Under
  Inkwell the same binary ran normally. Recovery took a 20-40 s power-button
  hold.
- Changes: no grab test on the power key; each input device is logged before
  it is opened; the launcher's start-up watchdog restores the Kindle UI if no
  first frame shows within 45 s. Not yet retested on the device.

### Second report (v0.3.2)

- Input setup now completes (power key `event0`, touch `event2` goodix-ts);
  the grab-test removal fixed that step.
- It then stopped in `kindleApplySettingsDefaultsOnce()`: `.kindle-library-3`
  and `/mnt/us/.crosspoint/library.dirty` were written (same minute), but the
  next log line never reached `crosspoint.log` and `.kindle-defaults-1` was
  never written. The reporter's reading: a write to `/mnt/us` hangs. Their
  `/mnt/us` is a loop-mounted vfat (`/dev/loop0` on `/dev/mmcblk1p10`,
  offset 8192). Under Inkwell (no Amazon stack) and with `CPK_FAKE_FB` the
  same binary goes past this point.
- The v0.3.2 watchdog did not act (no line, frozen screen): it grepped and
  wrote the log on `/mnt/us`, and its message came before the kill.
- Changes after v0.3.2: start-up log in `/tmp` until the first frame
  (`KindleStartLog.cpp`), watchdog on `/tmp` and `/proc` only with a thread
  and kernel-stack report (`/tmp/crosspoint-watchdog.txt`, `dmesg`), cleanup
  restores the UI before logging, trace lines before the settings writes.
  The watchdog watches until the start-up log has moved, and the touchscreen
  and pen are grabbed only after that.
  Root cause still open; the next log should show the stuck call.
- Second theory: the stops came about 0.3 s after start in two unrelated
  kernel calls (evdev grab in v0.3.1, a vfat write in v0.3.2), and the
  watchdog never even timed out; all of that fits the Kindle freezing the
  process group the launcher inherits from KUAL (cgroup freezer) better than
  a stuck driver. The launcher now logs `/proc/self/cgroup` and moves itself
  to the top-level freezer group; the probe lists groups and freezer
  states. A check while frozen: `grep State /proc/$(pidof crosspoint)/status`
  and `cat /proc/$(pidof crosspoint)/cgroup`.

### Third report (PR build `1df1b8d`, after v0.3.2)

- Starts from KUAL under the stock UI: no freeze, log complete. Which change
  did it (freezer-group move, /tmp start-up log, later touch grab) is not
  known yet; the top of `crosspoint.log` ("process groups", "freezer")
  would tell.
- First session (settings screens only, about 3 min): Exit froze. The log
  ended after `[kindle] exit requested from the menu` and one frame; no
  `[kindle] bye`, no launcher cleanup, Kindle UI paused until a power-button
  reset. Between those two lines CrossPoint only ends its loop and runs
  `kindle_input::end()`, which releases the pen and touchscreen grabs. The
  v0.3.1 stop on this Kindle was also right after a grab release (the old
  power-key test). Suspect: an Amazon input handler such as `perfmgr`
  (listed on every input device of the Scribe), which the kernel restarts
  when a grab is released and which is active only under the stock UI.
- Second session (book, page turns, settings, probe): Exit worked; the
  reporter's own cleanup trace took 2 s.
- Changes: launcher exit watchdog (FIFO, 15 s, thread report, UI back) and
  log lines before each grab release, so the next stall names its step.
- Probe facts: PaperWhite 4 (10th gen), Moonshine, platform Rex, FBInk
  device_id 870 (0x366); firmware 5.18.1 (441761 025), kernel 4.1.15-lab126;
  1072x1448, 300 dpi, stride 1088, 8 bpp, rota 3, can_rotate=0,
  inverted=0; mxc_epdc_fb, can_wait_for_submission=1, can_wake_epdc=0,
  hw_invert=1; touch goodix-ts on event2, 16 slots, 0..1072 x 0..1448, no
  swap or mirror; power key `20cc000.snvs:snvs-powerkey` on event0 (also
  `bd71827-power` on event1), KEY 116; `/sys/power/state` freeze standby
  mem; i.MX6 SoloLite, 502 MB RAM.

### Fourth report (PR build `ea8b0f5`): exit stuck in the kernel

- Exit stopped at `[kindle] releasing the touchscreen`. The exit watchdog
  (kernel log copy) found the main thread in state R, wchan 0; the
  framework's freeze detector then saw it at 47-88 % CPU for 3 minutes, so
  SIGKILL did not end it: a loop in the kernel during the release. The
  watchdog gave the UI back in 18 s, but the Kindle stayed slow (later KUAL
  launches did nothing, log writes to `/mnt/us` stalled) until a reboot.
- Probe (12-18): no freezer cgroup (only `memory`), so the freezer theory
  does not apply; `goodix-ts` has only the evdev handler (`Handlers=event2`),
  so no Amazon handler is restarted on release. `/mnt/us` is `fuse.fsp`
  (Amazon's fsp daemon) over `/mnt/base-us`, a loop-mounted vfat. No
  `/proc/<pid>/stack` on this kernel. `KPPMainApp` (the home UI) runs and is
  not paused by the launcher; Xorg holds the touchscreen open.
- Change: `CPK_TOUCH_GRAB=0` on this model (automatic, by the `goodix-ts`
  name): the touchscreen is never held, so never released; Xorg is paused
  instead so the Kindle UI sees no touches. Tested first on the Scribe.

### Fifth report (PR build `acaa2a7`): shared touchscreen

- Start, reading (three books) and exit worked; the Kindle UI was back about
  7 s after Exit; no watchdog.
- Touch replay: CrossPoint logged 51 touches; the paused Xorg logged none,
  then 51 `Sending button 1 down` right after it was resumed, so every tap
  went into the Kindle UI at its CrossPoint position. Three
  `LipcException: propertyValue cannot be null` from `KppLibraryActionHelper`
  in the same second (cause unknown). Fix: flush Xorg's evdev queue at exit
  by overflowing it with injected events.
- Power button: powerd logged both presses ("Prevent screen saver set.
  Ignoring power button"); crosspoint.log had none. CrossPoint read only
  `event0` (`snvs-powerkey`); the button must come through `event1`
  (`bd71827-power`). Fix: read every KEY_POWER device.
- "Press Library, but it goes to the first book": Home taps at x 0.075 and
  0.088 were read as Back (left strip), and Back on Home opens the current
  book. Fix: no left-strip Back on Home.

### After the fifth report: KOReader's way

- KOReader (`platform/kindle/koreader.sh`, `frontend/device/kindle/`,
  `koreader-base/input/input.c`) on 5.x (upstart) Kindles: stops pillow and
  SIGSTOPs only awesome; cvm keeps running (it is stopped only on legacy
  SysV Kindles); never sets preventScreenSaver; never opens the power-key
  devices; holds the touchscreen with EVIOCGRAB and releases it at exit as
  we do; follows powerd's goingToScreenSaver / outOfScreenSaver /
  readyToSuspend / wakeupFromSuspend events (lipc-wait-event) and asks for
  sleep with powerd's `powerButton` property.
- `CPK_KINDLE_MODE=koreader` does the same; it removes our remaining
  differences from KOReader (cvm paused, power key read, screensaver
  blocked). This is from reading KOReader's code. Nobody here has seen
  KOReader run on a PW4 with 5.18.1, and the mode is not yet tested there.
- Owner's test on the Paperwhite 3 and the Scribe (build `73e2a09`, mode set
  in `crosspoint.conf`): both work fine. It is now the default on every
  model; `classic` stays as a setting.

### Sixth report (build `e048c6b`, KOReader-style mode): cause found

- Start, reading and sleep by power button worked. After the wake the screen
  stayed as it was. The log ends at `[powerd] ... goingToScreenSaver 2`;
  52 s later `crosspoint` was in state R at 52.9 % CPU and a launcher shell
  in state D.
- Cause: CVE-2015-8785. `fuse_fill_write_pages()` in 4.1.15 (checked in the
  source; also in 3.0.35; fixed order in 4.9.77) never moves past an empty
  first `writev()` segment if copying the second one faults. musl passes an
  empty first segment for every unbuffered write, and does not touch a
  constant message before writing it. The shell in state D was waiting for
  the lock of `crosspoint.log` that the looping write held.
- Every stop fits: the next line was always a constant message printed for
  the first time (`power key is free`, `library index marked for rebuild`,
  `bye` twice, `Kindle screensaver: showing ...`). The touchscreen release,
  the freezer and the paused cvm, suspected above, were not the cause.
- Fix: `src/KindleStdioWrite.c`. Not confirmed on a PW4: the reporter has
  stopped testing the stock UI.

## Kindle (10th gen, 2019, "Basic 3", Jaeger): first report (issues #14, #16)

- Firmware 5.18.1, Library scriptlet (no KUAL), i.MX6 SoloLite, platform
  Rex, kernel 4.1.15-lab126 (the PW4's), FBInk device_id 939 (0x3AB).
- v0.3.3: start, reading (tap and swipe), light, sleep and wake with the
  power button work. Left unticked in the report without a reason: taps
  landing in menus, Back, images, Wi-Fi transfer, exit, cover. The reporter
  was stuck in a book. The log (one koreader-mode run, 10:37:59, just over
  2 minutes) shows no failure: Wi-Fi transfer and exit were never opened,
  and the only image was a 30x1 line, which decoded (its "Cache band too
  small" errors only mean it is not cached). Two sleep/wake cycles of about
  2 s each worked. Under qemu at 600x800, images, Wi-Fi transfer (page, 3 MB
  upload, rename) and the reader menu's Go Home (second page of "...") work.
- Touch: `cyttsp5_mt` on event2, multitouch without slots (type A): every
  frame lists all contacts, each ended by `SYN_MT_REPORT`; no `ABS_MT_SLOT`;
  the last lift only through `BTN_TOUCH` 0. Two-finger tap never fired, as
  both fingers overwrote slot 0. Fixed in v0.3.4 (PR #15 by the reporter;
  4 of 4 two-finger taps worked on the device, in classic mode).
- Probe: panel 600x800, 167 dpi, stride 608, 8 bpp, rota 3; two power-key
  devices like the PW4 (`snvs-powerkey`, `bd71827-power`); light
  `backlight/bl` 0..2399, flMaxIntensity 24; no hall sensor listed; no
  freezer cgroup. No slot or tracking-id axis is listed for the touchscreen,
  though it sends tracking ids (raw capture in #16).
- v0.3.4: asked to try a book with pictures, Wi-Fi transfer and exit, the
  reporter ran "a quick check" and "everything else seems to work fine"
  (#14, 2026-12-24; no new log). The cover was not mentioned.

## Kindle (7th gen, 2014, "Basic", KT2): first report (issue #9)

- Firmware 5.12.2.2, Library scriptlet. No front light, no cover sensor.
- Works: start, taps, Back, reading (tap and swipe), images, power button
  sleep and wake, Wi-Fi transfer, exit.
- Light controls showed although there is no light: the presence check only
  looked for `/sys/class/backlight`. Now the launcher also asks powerd
  (`flMaxIntensity`); no positive number means no light.
- Renaming a file in the Wi-Fi page failed. Reproduced under qemu: the page
  sends rename, new folder and move as multipart form data, and the port's
  web server read multipart text fields only on the upload route (400
  "Missing path or new name"). Fixed for all models.
- Probe and logs (uploaded later) confirm both causes:
  - `/sys/class/backlight/max77696-bl` exists (max_brightness 4095), while
    powerd answers `lipcErrNoSuchProperty` for flIntensity and
    flMaxIntensity. The launcher's new check sets `CPK_KINDLE_NO_LIGHT=1`.
  - The "crash" was the failed rename: `POST /rename` logged no result
    (the missing-argument 400 is not logged), and CrossPoint kept running;
    the user left the transfer page 16 s later.
- Device: Freescale i.MX6SoloLite (Wario board, Bourbon), firmware 5.12.2.2,
  kernel 3.0.35, 600x800 at 167 dpi, 8 bpp, rota 3; 254 MB RAM. Power key
  `event0` (`max77696-onkey`), touch `event1` (`zforce2`, multitouch
  0..599 x 0..799). Battery `max77696-battery`. A `wario_hall0/hall_detect`
  file exists (reads 0) though the reporter says there is no cover sensor.
  cvm and awesome both run; the launcher pauses both (power key found).
- Also seen: a 3300x2550 PNG did not open (firmware limit of 8 megapixels per
  image, the same on the ESP32); the CPU ran at 50-65% while the Wi-Fi page
  was open (2% when idle): the main loop spun through handleClient(). Fixed
  after v0.3.2 (`kindleServerWait`); under qemu 54% -> 3%.
- v0.3.2 confirmed by the reporter: "everything looks good" (light controls
  gone, rename works). Issue closed.

## Regression check on the PW3 and Scribe (build 097536b)

After the 8th gen sleep work (PR #8) and the #9/#10 fixes, both owned
devices were checked with the CI build of `097536b`: start (KUAL on the
PW3, Library scriptlet on the Scribe), the "first frame shown" log line, the
light slider, sleep and wake with the power button and the cover, Wi-Fi
transfer (upload, rename, new folder) and exit back to the Kindle UI. All
worked as before; on the PW3 the launcher still pauses cvm (power key
found).
