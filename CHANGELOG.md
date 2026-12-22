# Changelog

## Unreleased

CrossPoint firmware 2.1.0 (final). Paperwhite 4: a start-up or exit that
hangs now gives the screen back and leaves a record of where it stopped.
Less CPU on the Wi-Fi pages.

- Firmware: CrossPoint Reader release 2.1.0 (was 2.1.0rc): 70 upstream
  commits, mostly fixes (EPUB caching, KOReader progress, dictionary
  lookups, glyph anti-aliasing, punctuation wrapping, up to four queued page
  turns, a Go to % keypad, OPDS download names). Port changes for its new
  HAL calls: `displayWindow` takes the 2.1.0 arguments (still a fast
  refresh), `imageGrayLevels` reports the grays this port draws (0, 96, 200,
  255) so images are dithered to them, `HalClock::utcNow` reads the system
  clock, and no-key stubs (`hasHorizontalKeys`, `consumeTouchEdge`, the
  back/power pins, the wake-hold argument).

- Paperwhite 4 (5.18.1, stock UI, issue #10): v0.3.2 got past input setup
  but still stopped in the start-up settings step, on or right after a
  write to `/mnt/us`, and the v0.3.2 watchdog did not act: it read and wrote
  the log on `/mnt/us` too. Now CrossPoint logs to `/tmp` (RAM) until its
  first frame and then moves those lines to `crosspoint.log`; the watchdog
  touches only `/tmp` and `/proc` until the Kindle UI is back, records each
  CrossPoint thread's state and kernel stack (open files as folder names
  only) in `/tmp/crosspoint-watchdog.txt`, the kernel log (`dmesg`) and then
  `crosspoint.log`; and the cleanup gives the UI back before it writes any
  log line. The watchdog keeps watching until that move is done (the move
  writes to `/mnt/us` too), and the touchscreen and pen are held only after
  it, so a CrossPoint stuck before then cannot keep touch from the restored
  Kindle UI. When CrossPoint exits before its first frame, its start-up
  lines now come before the launcher's exit message in the log.
- Paperwhite 4: with these changes it starts from the stock UI (reporter's
  test of the PR build). One of two exits then stopped between "exit
  requested" and "bye", where CrossPoint releases the touchscreen (a grab
  release was also where v0.3.1 stopped on that Kindle), so the launcher
  never ran its cleanup. Exit watchdog: on Exit, CrossPoint writes to a FIFO
  the launcher reads (no wake-ups while reading); if CrossPoint is still
  running 15 s later (`CPK_EXIT_TIMEOUT`), the launcher records its threads
  in `/tmp/crosspoint-exit-watchdog.txt` and the kernel log, stops it and
  gives the Kindle UI back. Log lines before each grab release.
- Paperwhite 4, second exit report: CrossPoint got stuck while releasing
  the touchscreen, looping inside the kernel and surviving SIGKILL; the exit
  watchdog gave the UI back, but the Kindle stayed slow until a reboot.
  KOReader holds and releases the touchscreen the same way but shares the
  Kindle differently, so CrossPoint now does it KOReader's way (below); not
  yet tested on the Paperwhite 4. A shared-touchscreen workaround tried in between (pausing Xorg) is gone: the paused
  Xorg replayed every CrossPoint tap into the Kindle UI after Exit.
- CrossPoint now shares the Kindle the way KOReader does, on every model:
  only the window manager is paused, the framework (cvm) keeps running, and
  powerd owns the power button, the cover and sleep. CrossPoint shows its
  own sleep screen on powerd's screensaver event, never opens the power-key
  devices and no longer blocks powerd's screensaver. Until now only the
  Kindle 8th gen ran like this. Tested on the Paperwhite 3 and the Scribe.
  `CPK_KINDLE_MODE=classic` in `crosspoint.conf` brings the old behaviour
  back. It should also fix the Paperwhite 4's power button, which powerd
  ignored while CrossPoint blocked its screensaver.
- Power key, classic mode: every device that reports it is read (some
  Kindles have two; the PW4's button arrives on its second), and a press
  seen on several devices counts once.
- Home: the left 10% of the screen is no longer Back there. Home's rows
  start in that strip, so a tap on Library near its icon was read as Back,
  which on Home opens the current book.
- Tests: `tests/launcher_test.sh` runs the launcher with stand-in apps
  (normal run, early exit, hangs before and after the first frame, freezer
  group) under `sh` and BusyBox `ash`, in CI too.
- Paperwhite 4, possible cause: the stops came at different points in
  different versions, about 0.3 s after start, and the watchdog never acted,
  which fits the Kindle freezing the whole process group KUAL runs in (the
  cgroup freezer). The launcher now logs its process groups and, if it is in
  a freezer group, moves itself to the top-level one before starting
  CrossPoint (`CPK_KEEP_CGROUP=1` skips the move). The probe records the
  groups and freezer states too.
- Much less CPU (and battery) with the Wi-Fi transfer or Calibre page open:
  50-65% of the CPU on the Kindle 7th gen, about 3% under test now. The
  firmware asks its main loop never to pause there, and each pass checks the
  web server hundreds of times; on the Kindle the server already reads the
  network on its own threads. The main loop now sleeps until those threads
  queue a request or WebSocket message, a touch arrives, or 50 ms pass
  (`CPK_SERVER_WAIT_MS`, `0` = the old behaviour). Page loads, uploads and
  Calibre discovery are as fast as before.

## v0.3.2 (2026-12-16)

Kindle (8th gen): the power button now works, with CrossPoint's own sleep
screen. Also: a start-up watchdog and a Paperwhite 4 start-up fix, the Wi-Fi
page's rename, new folder and move, and no light controls on Kindles
without a light.

- On a Kindle whose power button is not an input device (8th gen), the
  button reaches powerd only through the Kindle framework (cvm), which the
  launcher paused, so presses did nothing (seen on the device: powerd stayed
  Active and sent no events). The launcher now detects this (no input device
  reports KEY_POWER in `/proc/bus/input/devices`) and pauses only the window
  manager, leaving cvm running. `CPK_PAUSE_KINDLE_UI` in `crosspoint.conf`
  overrides the choice: `wm` (window manager only), `0` (nothing), unset
  (automatic). The PW3, PW2 with a power key and Scribe keep the full pause.
- Pressing the button (or closing the cover) shows CrossPoint's own sleep
  screen, following its sleep-screen setting (book cover, default, custom),
  instead of the Kindle's lock screen: powerd's goingToScreenSaver is turned
  into a power press, and CrossPoint then sleeps through powerd. If the
  Kindle wakes before the sleep screen is drawn, CrossPoint does not put it
  back to sleep.
- The launcher's powerd watcher never reported an event: piped, a long-
  running `lipc-wait-event -m` kept its output in a stdio buffer. It now
  runs one `lipc-wait-event` per event.
- Fewer flashes around sleep and wake: CrossPoint repaints its last frame
  only when another program drew on the framebuffer (it compares the two).
- Builds on macOS: the repository root is no longer on the include path,
  where the case-insensitive filesystem found `VERSION` for `<version>`.
- Safety net for a missed wake event: the watcher's one-event-at-a-time
  listener can miss an event that arrives between two listens. If CrossPoint
  still thinks the Kindle's screensaver is up after 3 s, it asks powerd
  every second, and when powerd is active again it takes the screensaver as
  gone, so touches are no longer dropped and the page is repainted.
- Paperwhite 4 (5.18.1, started from the stock UI) froze during start-up,
  right after the power key was found. The power key is no longer grabbed
  for a moment to test it: that test only wrote a log line, and powerd reads
  that device. The log now names each input device before it is opened, so
  a device whose driver blocks shows up.
- Start-up watchdog in the launcher: if CrossPoint shows no first frame
  within 45 s (`CPK_START_TIMEOUT` in `crosspoint.conf`, `0` = off), the
  launcher stops it and gives the Kindle UI back, so a hung start never
  leaves a frozen screen that only a 40 s power-button reset clears.
- Wi-Fi page: rename, new folder and move failed with "Missing path or new
  name" (Kindle 7th gen report, issue #9; every model was affected). The
  page sends them as multipart form data, and this port's web server read
  multipart text fields only on the upload route. It now reads them on every
  route, as the ESP32 web server does.
- Kindles without a front light (Kindle 7th gen, issue #9) no longer show
  light controls when the Kindle still has a `/sys/class/backlight` entry:
  the launcher asks powerd, and no positive `flMaxIntensity` means no light.

## v0.3.1 (2026-12-11)

Privacy, and fixes from the Kindle 8th gen and Paperwhite 2 reports.

- Privacy: `crosspoint.log` and the probe's `probe.txt`, which people
  attach to public bug reports, no longer record personal data. The
  firmware's own log lines named Wi-Fi networks, the IP address, the
  router's BSSID, the mDNS host name, the sync user name, and URLs with
  logins or tokens; CrossPoint now leaves those values out before writing a
  line (`src/KindlePrivacy.cpp`, unit-tested). Includes the sync user name
  and the names users give their OPDS catalogs; checked end to end with a
  test sync account. The probe no longer collects
  the host name or program command lines. The device report form says so.
- Kindle (8th gen) report: its power button is not an input device (only
  powerd sees it), so it did nothing. On such models the Kindle's powerd
  now owns sleep: the power button and the cover show the Kindle's
  screensaver and sleep, and CrossPoint redraws on wake; CrossPoint's own
  auto-sleep asks powerd to sleep; CrossPoint resets powerd's idle timer
  while it is used, so the screensaver does not appear mid-read; and taps
  on the screensaver are ignored. The launcher logs every powerd event.
  The PW3 and Scribe keep CrossPoint's own sleep.
- Light controls are hidden on Kindles without a front light.
- `http://crosspoint.local/` reaches the Wi-Fi file transfer page (Kindle
  8th gen report): a small mDNS responder (`src/KindleMdns.cpp`) replaces
  the simulator's no-op and answers for the name while the transfer page
  is open; the launcher opens UDP 5353 in the firewall. Tested with unicast
  and multicast queries, native and as the ARM build under qemu.
- One front light, shared with the Kindle (Paperwhite 2 report: the light
  went off while CrossPoint ran). Every launch now starts with the Kindle's
  own light, on or off, at the same brightness (scaled by powerd's
  flMaxIntensity), and the Kindle keeps CrossPoint's light at exit, so
  changes made in CrossPoint carry over. Replaces the one-time copy from
  v0.2.1.

## v0.3.0 (2026-12-02)

CrossPoint 2.1 (release candidate) underneath, and a tidier Library.

- CrossPoint firmware updated to release **2.1.0rc** (was development
  commit `6e7caa2`, between 2.0.0 and 2.1.0rc). New from upstream: books'
  embedded fonts, a custom UI font setting, wrapped Library titles, Indic
  scripts, reading sync and bookmark sync, and many fixes.
- Port changes for it: the Home-gesture patch follows an upstream change;
  stubs for new HAL calls (`readBatteryPercentage`, the OnePage board);
  `FetchOrigin.h` from the SDK; SHA-256 is now real (OpenSSL) instead of the
  simulator's placeholder, since bookmark ids are derived from it.
- Library icons are book-shaped covers (2:3) with a larger logo and the
  name, so they sit well among book covers.
- The probe scriptlet moved from the zip's `documents/` to `extras/`: it is
  a diagnostic for device reports, not needed to read. KUAL keeps "Probe
  this Kindle". In the Library it is now "Device Probe", with a white-on-black
  magnifying-glass cover, so it is not mistaken for the reader.

## v0.2.1 (2026-11-30)

Fixes from the first Paperwhite 2 report and Scribe testing.

- Library scriptlet launch runs in the foreground, as KOReader does: the
  scriptlet runner stays the active Kindle app until CrossPoint exits. Fixes
  "Application Error" after exiting on the Paperwhite 2, where the runner's
  switch back to the Library overlapped the framework pause. KUAL is
  unchanged.
- First run after this update: CrossPoint's front light starts from the
  Kindle's own level instead of off. CrossPoint keeps its own light setting
  after that (tap the top centre to toggle).
- Scribe started while upside down: taps landed in the opposite spot. The
  display turns what CrossPoint draws by 180 degrees, the touch panel does
  not; touch is now flipped to match (MediaTek Kindles, native rotation 1).

## v0.2.0 (2026-11-23)

More Kindles, more fonts, and no KUAL needed on newer firmware. Tested on a
Paperwhite 3 and a Kindle Scribe (1st gen, firmware 5.19.4). The Paperwhite
2 is expected to work but is untested: reports welcome (see the README).

### Kindle models
- The screen size is read from the framebuffer at startup instead of being
  fixed to the PW3's, so one zip serves every model. The release zip is now
  `crosspoint-kindle-v<version>.zip`.
- **Kindle Scribe (1st gen):** works: reading, touch, light, sleep and wake
  (power button and cover), Wi-Fi file transfer, battery. The touchscreen is chosen over the
  Scribe's accelerometer and pen devices; the pen is held while CrossPoint
  runs so the Kindle's ink handler cannot draw over it; Scribe battery and
  cover paths. Details in `docs/models.md`.
- **Paperwhite 2:** its 758x1024 panel no longer stops the app; battery read
  from `max77696-battery`. Not yet tested on a PW2.
- The default zoom grows with the screen: 125% on the PW3, 100% on the PW2
  (212 ppi), 200% on the Scribe. `CPK_ZOOM` still overrides it.
- The About screen and the log name the detected model (e.g. "Kindle
  Scribe").
- Settings → Reader → Screen Margin goes up to 250 (was 40), for shorter
  lines on large screens.

### Install and launch
- Scriptlets for modern jailbreaks without KUAL (firmware 5.16.3+): the
  zip's `documents/` folder has "CrossPoint Reader" and "CrossPoint Probe",
  which appear in the Library, with icons.
- "Probe this Kindle" (KUAL) / "CrossPoint Probe" (Library): a read-only
  device report in `crosspoint/probe.txt`, for adding new models.

### Fonts
- Six reading fonts in the zip's `fonts/` folder: Literata, Merriweather,
  EB Garamond, Lora, Noto Serif, Atkinson Hyperlegible (SIL OFL, from
  google/fonts). Loaded as TTF from the drive, with real bold and italic.
  Any `.ttf`/`.otf` you add to `fonts/` works too.

### Development
- GitHub Actions builds and tests every push (unit test, start-up runs under
  qemu at PW3, PW2 and Scribe sizes) and publishes a release for a `v*` tag.
- `CPK_FAKE_PANEL=WxH` for off-device runs; `CPK_DEBUG_TOUCH=1` also logs
  raw touch contacts.
- Issue form for device reports.

## v0.1.0 (2026-11-19)

First public release. CrossPoint Reader (firmware `6e7caa2`) as a KUAL app on
the jailbroken Kindle Paperwhite 3 (7th gen). Tested on one PW3.

### Platform
- Port of the CrossPoint desktop simulator (`84c3421`) to the Kindle: SDL
  replaced by the e-ink framebuffer (FBInk), the touchscreen, power button
  and cover sensor. One static ARM binary (Zig clang, musl, Cortex-A9).
- Build without PlatformIO (`tools/build.py`); every firmware edit is listed
  in `SOURCE_PATCHES` with its reason. One-shot setup with every dependency
  pinned (`tools/setup.sh`).
- KUAL launcher that pauses and fully restores the Kindle UI (status bar and
  clock, screensaver, pillow, firewall, Wi-Fi).
- Exit from Home → "Exit CrossPoint…" (with confirmation).

### Screen
- Changed-rectangle refreshes through FBInk; each page is one 16-gray refresh.
- Zoom (`CPK_ZOOM`, default 125%) so the UI is a sensible size at 300 ppi.
- Fixed 16-bit buffer offsets that garbled the logo and book images on the
  larger panel.

### Touch
- Direct evdev touch input, grabbed from the paused Kindle UI.
- Taps and swipes both work, as on stock touch CrossPoint. Page taps always
  work, whatever the page-turn gesture setting says (its firmware default is
  "swipe only").
- Zones: light (top centre), reader menu (bottom centre, or swipe up from the
  bottom edge), Back (left edge in menus), previous/next page (left third /
  rest). Two-finger tap = Home.

### Power
- Sleep with the power button or the cover; wake the same way. Kernel suspend
  done directly (powerd stays Active while the Kindle UI is paused), with a
  soft-sleep fallback.
- Quick power-button taps (press and release in one input poll) now count.
- Power presses ignored for 3 s after waking.
- Wi-Fi off while CrossPoint runs; on only for File Transfer.
- Idle main loop blocks on input instead of polling: about 2 wake-ups a second
  instead of about 100 when idle.
- Once-a-minute power log, and a matching stock-reader log from KUAL.
- Logging of every power-button event and of what woke the Kindle.

### Books and transfer
- Battery level from the Kindle's gas gauge; front light via powerd.
- Wi-Fi file transfer over the Kindle's own connection (ports 80/81).
- Library and Browse Files skip the Kindle system folders and the
  jailbreak/KOReader folders.

### Removed during development
- The two-finger 3 s hold to exit: it gave no feedback and was easy to
  trigger by accident. Home → "Exit CrossPoint…" is the way out.
- Touch calibration (the PW3 touchscreen already reports panel coordinates;
  `CPK_TOUCH_SWAP_XY`/`MIRROR_*` remain for odd panels).
