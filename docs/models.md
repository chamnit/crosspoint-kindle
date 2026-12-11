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
