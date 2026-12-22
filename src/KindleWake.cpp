#include "KindleWake.h"

#include <sys/eventfd.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>

namespace kindle_wake {
namespace {
std::atomic<int> running{0};

int makeFd() { return eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); }
}  // namespace

int fd() {
  static const int f = makeFd();
  return f;
}

void notify() {
  const int f = fd();
  if (f < 0) return;
  const uint64_t one = 1;
  ssize_t ignored = write(f, &one, sizeof(one));
  (void)ignored;
}

void drain() {
  const int f = fd();
  if (f < 0) return;
  uint64_t count = 0;
  ssize_t ignored = read(f, &count, sizeof(count));
  (void)ignored;
}

void serverStarted() { running.fetch_add(1); }
void serverStopped() {
  if (running.fetch_sub(1) <= 0) running.store(0);
}
bool serverRunning() { return running.load() > 0; }

}  // namespace kindle_wake
