#include "KindleInput.h"

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <poll.h>
#include <sys/select.h>
#include <unistd.h>

#include <atomic>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kindle_input {
namespace {

constexpr int kMaxSlots = 10;
constexpr unsigned long kHomeTapMaxMs = 600;
constexpr float kMultiTapSlop = 0.04f;  // fraction of the panel

struct Slot {
  bool active = false;
  int x = 0, y = 0;
  int tool = 0;  // ABS_MT_TOOL_TYPE: 0 finger, 1 pen, 2 palm
  float startU = 0, startV = 0;
};

// CPK_DEBUG_TOUCH=1 (crosspoint.conf, or KUAL "verbose log"): log raw contacts
// too, to diagnose taps that go missing on a new panel.
bool debugTouch() {
  static const bool on = std::getenv("CPK_DEBUG_TOUCH") != nullptr;
  return on;
}

int fd = -1;
// Power button devices (not grabbed: powerd shares them). Kindle: every
// device that reports KEY_POWER. The Paperwhite 4 has two (snvs-powerkey and
// bd71827-power) and its button arrives on the second, so listening to the
// first only missed every press (issue #10).
std::vector<int> keyFds;
std::vector<std::string> keyNames;
bool powerDown = false;  // one press seen on several devices counts once
input_absinfo absX{}, absY{};
std::string touchPath;  // for flushSharedTouchQueue()
bool multiTouch = false;
Orientation orient;

Slot slots[kMaxSlots];
int currentSlot = 0;
bool stPressed = false;  // single-touch BTN_TOUCH state

// Gesture state, evaluated on each SYN_REPORT.
int prevCount = 0;
int primarySlot = -1;
bool multi = false;          // a second finger joined this contact
int multiMaxCount = 0;
bool multiMoved = false;
unsigned long multiStartMs = 0;

unsigned long nowMs() {
  using namespace std::chrono;
  return static_cast<unsigned long>(
      duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool testBit(const unsigned long* bits, int bit) {
  constexpr int kBitsPerLong = sizeof(unsigned long) * 8;
  return (bits[bit / kBitsPerLong] >> (bit % kBitsPerLong)) & 1UL;
}

bool envFlag(const char* name, bool fallback) {
  const char* v = std::getenv(name);
  if (!v || !*v) return fallback;
  return v[0] == '1' || v[0] == 'y' || v[0] == 'Y' || v[0] == 't' || v[0] == 'T';
}

void normalize(int rawX, int rawY, float& u, float& v) {
  auto norm = [](int value, const input_absinfo& a) {
    const int span = std::max(1, a.maximum - a.minimum);
    return std::clamp(static_cast<float>(value - a.minimum) / span, 0.0f, 1.0f);
  };
  float nx = norm(rawX, absX);
  float ny = norm(rawY, absY);
  if (orient.swapAxes) std::swap(nx, ny);
  if (orient.mirrorX) nx = 1.0f - nx;
  if (orient.mirrorY) ny = 1.0f - ny;
  u = nx;
  v = ny;
}

int activeCount() {
  int n = 0;
  for (const Slot& s : slots) n += s.active ? 1 : 0;
  return n;
}

int firstActive() {
  for (int i = 0; i < kMaxSlots; ++i)
    if (slots[i].active) return i;
  return -1;
}

void onFrame(std::vector<Event>& out) {
  const int count = activeCount();

  // Remember where each new finger started (for the multi-finger tap test).
  for (Slot& s : slots) {
    if (s.active && s.startU < 0) normalize(s.x, s.y, s.startU, s.startV);
  }

  if (debugTouch() && count != prevCount) {
    std::fprintf(stderr, "[kindle] contacts %d -> %d:", prevCount, count);
    for (int i = 0; i < kMaxSlots; ++i)
      if (slots[i].active)
        std::fprintf(stderr, " [%d] x=%d y=%d tool=%d", i, slots[i].x, slots[i].y, slots[i].tool);
    std::fprintf(stderr, "\n");
  }
  if (prevCount == 0 && count > 0) {
    primarySlot = firstActive();
    multi = count > 1;
    multiMaxCount = count;
    multiMoved = false;
    multiStartMs = nowMs();
    if (!multi) {
      Event e{Event::Type::Down};
      normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    }
  } else if (count > 0) {
    if (count > 1 && !multi) {
      // A second finger arrived: this is a gesture, not a page tap.
      multi = true;
      multiStartMs = nowMs();
      out.push_back({Event::Type::Cancel});
    }
    multiMaxCount = std::max(multiMaxCount, count);
    if (!multi) {
      if (primarySlot < 0 || !slots[primarySlot].active) primarySlot = firstActive();
      Event e{Event::Type::Move};
      normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    } else {
      for (const Slot& s : slots) {
        if (!s.active) continue;
        float u, v;
        normalize(s.x, s.y, u, v);
        if (std::fabs(u - s.startU) > kMultiTapSlop || std::fabs(v - s.startV) > kMultiTapSlop)
          multiMoved = true;
      }
    }
  } else if (prevCount > 0 && count == 0) {
    if (multi) {
      // A quick two-finger tap; longer holds do nothing.
      if (!multiMoved && multiMaxCount == 2 && nowMs() - multiStartMs <= kHomeTapMaxMs)
        out.push_back({Event::Type::HomeTap});
    } else {
      Event e{Event::Type::Up};
      if (primarySlot >= 0) normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    }
    primarySlot = -1;
  }
  prevCount = count;
}

void handle(const input_event& ev, std::vector<Event>& out) {
  if (ev.type == EV_ABS) {
    switch (ev.code) {
      case ABS_MT_SLOT:
        currentSlot = std::clamp(ev.value, 0, kMaxSlots - 1);
        break;
      case ABS_MT_TRACKING_ID:
        if (ev.value < 0) {
          slots[currentSlot].active = false;
        } else if (!slots[currentSlot].active) {
          slots[currentSlot].active = true;
          slots[currentSlot].startU = -1;  // filled on the next frame
        }
        break;
      case ABS_MT_POSITION_X:
        slots[currentSlot].x = ev.value;
        break;
      case ABS_MT_POSITION_Y:
        slots[currentSlot].y = ev.value;
        break;
      case ABS_MT_TOOL_TYPE:
        slots[currentSlot].tool = ev.value;
        break;
      case ABS_X:
        if (!multiTouch) slots[0].x = ev.value;
        break;
      case ABS_Y:
        if (!multiTouch) slots[0].y = ev.value;
        break;
      default:
        break;
    }
  } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
    stPressed = ev.value != 0;
    if (!multiTouch) {
      slots[0].active = stPressed;
      if (stPressed) slots[0].startU = -1;
    } else if (!stPressed) {
      // Some kernels only report the final lift through BTN_TOUCH.
      for (Slot& s : slots) s.active = false;
    }
  } else if (ev.type == EV_SYN) {
    if (ev.code == SYN_REPORT) {
      onFrame(out);
    } else if (ev.code == SYN_DROPPED) {
      for (Slot& s : slots) s.active = false;
      if (prevCount > 0) out.push_back({Event::Type::Cancel});
      prevCount = 0;
      primarySlot = -1;
    }
  }
}

// Kindle: the touchscreen is the first multitouch device; failing that, the
// first single-touch device with BTN_TOUCH. Other devices with ABS_X/ABS_Y
// are skipped: the Scribe's accelerometer (kx132-accel, no keys) and its pen
// digitizers (BTN_TOOL_PEN) come before the touchscreen. CPK_TOUCH_DEVICE
// forces a path.
enum class DeviceKind { Other, MultiTouch, SingleTouch };

DeviceKind classifyDevice(const unsigned long* absBits, const unsigned long* keyBits) {
  if (testBit(absBits, ABS_MT_POSITION_X) && testBit(absBits, ABS_MT_POSITION_Y))
    return DeviceKind::MultiTouch;
  if (testBit(absBits, ABS_X) && testBit(absBits, ABS_Y) && testBit(keyBits, BTN_TOUCH) &&
      !testBit(keyBits, BTN_TOOL_PEN))
    return DeviceKind::SingleTouch;
  return DeviceKind::Other;
}

int openTouchDevice() {
  const char* forced = std::getenv("CPK_TOUCH_DEVICE");
  const bool isForced = forced && *forced;
  // The wake restart re-runs this; log the devices on the first start only.
  const bool logDevices = !std::getenv("CPK_INPUT_LOGGED");
  setenv("CPK_INPUT_LOGGED", "1", 1);
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < 16; ++i) {
      const std::string path = isForced ? std::string(forced) : "/dev/input/event" + std::to_string(i);
      // Logged before the open: if a driver's open() blocks, the log shows
      // which device (issue #10). First pass only, to keep the log short.
      if (logDevices && pass == 0 && access(path.c_str(), F_OK) == 0)
        std::fprintf(stderr, "[kindle] checking %s\n", path.c_str());
      const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (f < 0) {
        if (isForced) break;
        continue;
      }
      unsigned long absBits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
      unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
      const bool haveAbs = ioctl(f, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits) >= 0;
      ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits);
      const DeviceKind kind = haveAbs ? classifyDevice(absBits, keyBits) : DeviceKind::Other;
      const bool mt = kind == DeviceKind::MultiTouch;
      const bool anyXY = haveAbs && testBit(absBits, ABS_X) && testBit(absBits, ABS_Y);
      if (isForced ? (mt || anyXY)
                   : kind == (pass == 0 ? DeviceKind::MultiTouch : DeviceKind::SingleTouch)) {
        multiTouch = mt;
        touchPath = path;
        ioctl(f, EVIOCGABS(mt ? ABS_MT_POSITION_X : ABS_X), &absX);
        ioctl(f, EVIOCGABS(mt ? ABS_MT_POSITION_Y : ABS_Y), &absY);
        char name[128] = "?";
        ioctl(f, EVIOCGNAME(sizeof(name)), name);
        std::fprintf(stderr, "[kindle] touch: %s (%s) %s x=%d..%d y=%d..%d\n", path.c_str(),
                     name, mt ? "multitouch" : "single-touch", absX.minimum, absX.maximum,
                     absY.minimum, absY.maximum);
        return f;
      }
      close(f);
      if (isForced) break;
    }
    if (isForced) break;
  }
  return -1;
}

// Kindle: pen digitizers (Scribe). The Kindle's ink handler (WetInkHandler)
// reads the pen and draws strokes straight into the framebuffer, over
// CrossPoint. Grabbing the pen devices keeps their events from it (and from
// Xorg) while CrossPoint runs; the pen is not used as input yet.
std::vector<int> penFds;

void grabPens() {
  for (int i = 0; i < 16; ++i) {
    const std::string path = "/dev/input/event" + std::to_string(i);
    const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) continue;
    struct stat a{}, b{};
    if (fd >= 0 && fstat(f, &a) == 0 && fstat(fd, &b) == 0 && a.st_rdev == b.st_rdev) {
      close(f);  // never the touchscreen
      continue;
    }
    unsigned long absBits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
    unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
    ioctl(f, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
    if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0 &&
        testBit(keyBits, BTN_TOOL_PEN) && !testBit(absBits, ABS_MT_POSITION_X)) {
      char name[128] = "?";
      ioctl(f, EVIOCGNAME(sizeof(name)), name);
      if (ioctl(f, EVIOCGRAB, 1) == 0) {
        std::fprintf(stderr, "[kindle] pen: %s (%s) held while CrossPoint runs\n", path.c_str(), name);
        penFds.push_back(f);
        continue;
      }
      std::fprintf(stderr, "[kindle] pen: %s (%s) could not be held: %s\n", path.c_str(), name,
                   std::strerror(errno));
    }
    close(f);
  }
}

void releasePens() {
  if (!penFds.empty()) std::fprintf(stderr, "[kindle] releasing the pen\n");
  for (int f : penFds) {
    ioctl(f, EVIOCGRAB, 0);
    close(f);
  }
  penFds.clear();
}

void openPowerKeyDevices() {
  const char* forced = std::getenv("CPK_POWER_DEVICE");
  for (int i = 0; i < 16; ++i) {
    const std::string path = forced && *forced ? std::string(forced)
                                               : "/dev/input/event" + std::to_string(i);
    const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f >= 0) {
      unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
      if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0 &&
          testBit(keyBits, KEY_POWER)) {
        char name[128] = "?";
        ioctl(f, EVIOCGNAME(sizeof(name)), name);
        std::fprintf(stderr, "[kindle] power key: %s (%s)\n", path.c_str(), name);
        keyFds.push_back(f);
        keyNames.push_back(path.substr(path.rfind('/') + 1));
      } else {
        close(f);
      }
    }
    if (forced && *forced) break;
  }
  if (keyFds.empty()) std::fprintf(stderr, "[kindle] no power key device found\n");
}

void pollPowerKey(std::vector<Event>& out) {
  input_event evs[16];
  for (size_t k = 0; k < keyFds.size(); ++k) {
    for (;;) {
      const ssize_t n = read(keyFds[k], evs, sizeof(evs));
      if (n <= 0) break;
      for (size_t i = 0; i < static_cast<size_t>(n) / sizeof(input_event); ++i) {
        const input_event& e = evs[i];
        if (e.type != EV_KEY || e.code != KEY_POWER) continue;
        // Logged (with the device) so a missed press shows up in crosspoint.log.
        std::fprintf(stderr, "[kindle] power key %s (%s)\n",
                     e.value == 1 ? "down" : e.value == 0 ? "up" : "repeat", keyNames[k].c_str());
        // The same press can arrive on two devices: pass it on once.
        if (e.value == 1 && !powerDown) {
          powerDown = true;
          out.push_back({Event::Type::PowerDown});
        } else if (e.value == 0 && powerDown) {
          powerDown = false;
          out.push_back({Event::Type::PowerUp});
        }
      }
    }
  }
}

}  // namespace

bool hasPowerKey() { return !keyFds.empty(); }

bool waitForPowerPress(int timeoutMs) {
  if (keyFds.empty()) {
    usleep(static_cast<useconds_t>(timeoutMs) * 1000);
    return false;
  }
  std::vector<pollfd> pfds;
  for (int f : keyFds) pfds.push_back({f, POLLIN, 0});
  if (::poll(pfds.data(), pfds.size(), timeoutMs) <= 0) return false;
  std::vector<Event> evs;
  pollPowerKey(evs);
  // Drop touches that arrived while asleep.
  if (fd >= 0) {
    input_event junk[64];
    while (read(fd, junk, sizeof(junk)) > 0) {
    }
  }
  for (const Event& e : evs)
    if (e.type == Event::Type::PowerDown) return true;
  return false;
}

void waitForInput(int timeoutMs) { waitForInputOr(-1, timeoutMs); }

void waitForInputOr(int extraFd, int timeoutMs) {
  pollfd fds[16];
  int n = 0;
  if (fd >= 0) fds[n++] = {fd, POLLIN, 0};
  for (int f : keyFds)
    if (n < 15) fds[n++] = {f, POLLIN, 0};
  if (extraFd >= 0) fds[n++] = {extraFd, POLLIN, 0};
  if (n == 0) {
    usleep(static_cast<useconds_t>(timeoutMs) * 1000);
    return;
  }
  ::poll(fds, n, timeoutMs);
}

bool begin(Orientation defaults) {
  orient.swapAxes = envFlag("CPK_TOUCH_SWAP_XY", defaults.swapAxes);
  orient.mirrorX = envFlag("CPK_TOUCH_MIRROR_X", defaults.mirrorX);
  orient.mirrorY = envFlag("CPK_TOUCH_MIRROR_Y", defaults.mirrorY);
  openPowerKeyDevices();
  // Kindle: no grab test on the power key any more. It only fed a log line,
  // and on the Paperwhite 4 (5.18.1, stock UI) start-up stopped right after
  // the power key was found (issue #10): never touch powerd's device.
  fd = openTouchDevice();
  if (fd < 0) {
    std::fprintf(stderr, "[kindle] no touchscreen found\n");
    return false;
  }
  // Kindle: the touchscreen and pens are held from the first frame on
  // (takeExclusive), not here: if start-up hangs where even SIGKILL cannot
  // end it (issue #10), a grab taken now would outlive the launcher's
  // cleanup and leave the restored Kindle UI without touch.
  std::fprintf(stderr, "[kindle] touch transform: swap=%d mirrorX=%d mirrorY=%d\n",
               orient.swapAxes, orient.mirrorX, orient.mirrorY);
  return true;
}

// True once the touchscreen grab succeeded; end() releases only then.
std::atomic<bool> touchGrabbed{false};

void takeExclusive() {
  static std::atomic<bool> taken{false};
  if (fd < 0 || taken.exchange(true)) return;
  grabPens();
  // Kindle: CPK_TOUCH_GRAB=0 leaves the touchscreen shared. The launcher then
  // pauses Xorg instead, so the Kindle UI reads no touches. Issue #10: on the
  // Paperwhite 4, releasing the grab at exit looped in the kernel.
  if (const char* g = std::getenv("CPK_TOUCH_GRAB"); g && std::strcmp(g, "0") == 0) {
    std::fprintf(stderr, "[kindle] touchscreen not held (CPK_TOUCH_GRAB=0)\n");
    return;
  }
  // Keep touches away from the paused Kindle UI; it would replay them later.
  if (ioctl(fd, EVIOCGRAB, 1) < 0) {
    std::perror("[kindle] EVIOCGRAB");
    return;
  }
  touchGrabbed.store(true);
  std::fprintf(stderr, "[kindle] touchscreen held\n");
}

void poll(std::vector<Event>& out) {
  pollPowerKey(out);
  // Tests: CPK_TEST_POWER_TAP_MS=<ms> delivers one quick power tap (press and
  // release in the same poll) that many ms after start.
  static long tapAt = [] {
    const char* v = std::getenv("CPK_TEST_POWER_TAP_MS");
    return v && *v ? std::atol(v) : -1L;
  }();
  static const long long startMs = nowMs();
  if (tapAt >= 0 && nowMs() - startMs >= tapAt) {
    tapAt = -1;
    std::fprintf(stderr, "[kindle] test: power tap\n");
    out.push_back({Event::Type::PowerDown});
    out.push_back({Event::Type::PowerUp});
  }
  if (fd < 0) return;
  input_event evs[64];
  for (;;) {
    const ssize_t n = read(fd, evs, sizeof(evs));
    if (n <= 0) break;
    const size_t count = static_cast<size_t>(n) / sizeof(input_event);
    for (size_t i = 0; i < count; ++i) handle(evs[i], out);
  }
}

// Kindle, shared touchscreen (CPK_TOUCH_GRAB=0): the paused Xorg still had
// every touch made in CrossPoint queued in its kernel buffer and replayed
// them all into the Kindle UI when it was resumed (PW4 report: 51 taps).
// Writing to the device injects events that every reader gets; enough of
// them overflow Xorg's buffer, and the kernel then drops what was queued.
// They change one value (pressure or contact size) on the last touch slot,
// which holds no contact, so no touch begins. Must run while Xorg is still
// paused, i.e. before the launcher's cleanup.
static void flushSharedTouchQueue() {
  if (touchPath.empty() || !multiTouch) return;
  const int w = open(touchPath.c_str(), O_WRONLY | O_CLOEXEC);
  if (w < 0) {
    std::fprintf(stderr, "[kindle] could not open the touchscreen to flush it: %s\n",
                 std::strerror(errno));
    return;
  }
  unsigned long absBits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
  ioctl(w, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
  int axis = -1;
  for (int a : {ABS_MT_PRESSURE, ABS_MT_TOUCH_MAJOR, ABS_MT_WIDTH_MAJOR}) {
    input_absinfo info{};
    if (testBit(absBits, a) && ioctl(w, EVIOCGABS(a), &info) >= 0 && info.maximum > info.minimum) {
      axis = a;
      break;
    }
  }
  input_absinfo slotInfo{}, axisInfo{};
  if (axis < 0 || !testBit(absBits, ABS_MT_SLOT) || ioctl(w, EVIOCGABS(ABS_MT_SLOT), &slotInfo) < 0 ||
      ioctl(w, EVIOCGABS(axis), &axisInfo) < 0) {
    std::fprintf(stderr, "[kindle] touchscreen flush: no usable axis, skipped\n");
    close(w);
    return;
  }
  // 8192 packets of 3 events: far more than an evdev client buffer holds.
  constexpr int kPackets = 8192;
  input_event batch[3 * 256] = {};
  int sent = 0;
  for (int p = 0; p < kPackets; p += 256) {
    for (int i = 0; i < 256; ++i) {
      input_event* e = &batch[3 * i];
      e[0].type = EV_ABS; e[0].code = ABS_MT_SLOT; e[0].value = slotInfo.maximum;
      e[1].type = EV_ABS; e[1].code = static_cast<uint16_t>(axis);
      e[1].value = ((p + i) & 1) ? axisInfo.maximum : axisInfo.minimum;
      e[2].type = EV_SYN; e[2].code = SYN_REPORT; e[2].value = 0;
    }
    if (write(w, batch, sizeof(batch)) != static_cast<ssize_t>(sizeof(batch))) break;
    sent += 256;
  }
  close(w);
  std::fprintf(stderr, "[kindle] flushed the paused Kindle UI's touch queue (%d packets, slot %d)\n",
               sent, slotInfo.maximum);
}

void end() {
  if (fd >= 0 && !touchGrabbed.load()) {
    const char* g = std::getenv("CPK_TOUCH_GRAB");
    if (g && std::strcmp(g, "0") == 0) flushSharedTouchQueue();
  }
  releasePens();
  for (int f : keyFds) close(f);
  keyFds.clear();
  keyNames.clear();
  if (fd >= 0) {
    // Logged: on the PW4 under the stock UI a release of a grab looked like
    // where two stalls happened (issue #10).
    if (touchGrabbed.exchange(false)) {
      std::fprintf(stderr, "[kindle] releasing the touchscreen\n");
      ioctl(fd, EVIOCGRAB, 0);
    }
    close(fd);
    fd = -1;
  }
}

}  // namespace kindle_input
