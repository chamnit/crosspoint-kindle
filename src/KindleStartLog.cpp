#include "KindleStartLog.h"

#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace kindle_start_log {
namespace {

// Appends what the start-up log holds from offset on; returns the new offset.
off_t copyFrom(int src, int dst, off_t offset) {
  char buf[8192];
  for (;;) {
    const ssize_t n = pread(src, buf, sizeof(buf), offset);
    if (n <= 0) break;
    ssize_t done = 0;
    while (done < n) {
      const ssize_t w = write(dst, buf + done, static_cast<size_t>(n - done));
      if (w <= 0) return offset + done;
      done += w;
    }
    offset += n;
  }
  return offset;
}

}  // namespace

void adoptMainLog() {
  const char* mainPath = std::getenv("CPK_LOG_FILE");
  const char* startPath = std::getenv("CPK_START_LOG");
  if (!mainPath || !*mainPath || !startPath || !*startPath) return;
  // Once per process. No unsetenv(): other threads run by now and may read
  // the environment. After the wake restart (exec) this runs again: the
  // /tmp file is gone by then, so it only reopens the same log.
  static bool done = false;
  if (done) return;
  done = true;
  const std::string start = startPath;

  const int dst = open(mainPath, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
  if (dst < 0) {
    // Keep writing to the /tmp file, under a new name: the launcher's
    // watchdog waits for the start-up log to go away before it stops
    // watching, and the cleanup appends the ".kept" file to the log.
    std::fprintf(stderr, "[kindle] could not open the log on the USB drive; it stays in /tmp\n");
    rename(start.c_str(), (start + ".kept").c_str());
    return;
  }
  const int src = open(start.c_str(), O_RDONLY | O_CLOEXEC);
  off_t offset = src >= 0 ? copyFrom(src, dst, 0) : 0;
  std::fflush(stdout);
  std::fflush(stderr);
  dup2(dst, STDOUT_FILENO);
  dup2(dst, STDERR_FILENO);
  // Lines written between the copy and the switch.
  if (src >= 0) {
    copyFrom(src, dst, offset);
    close(src);
    unlink(start.c_str());  // the launcher appends it to the log only if it is still there
  }
  close(dst);
}

}  // namespace kindle_start_log
