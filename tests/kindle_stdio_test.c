// Checks src/KindleStdioWrite.c with the Kindle toolchain (musl), under
// qemu-arm: no writev() with an empty segment (it can hang Kindles with a
// kernel before 4.4), files come out byte for byte, errors are reported.
//   kindle-cc -O2 -static -Dwritev=checked_writev tests/kindle_stdio_test.c \
//     src/KindleStdioWrite.c -o t && qemu-arm t /tmp/t.txt
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include <unistd.h>

static int calls, empty;
ssize_t checked_writev(int fd, const struct iovec *iov, int n) {
  ++calls;
  for (int i = 0; i < n; ++i) empty += iov[i].iov_len == 0;
  return syscall(SYS_writev, fd, iov, n);
}
int main(int argc, char **argv) {
  fprintf(stderr, "constant line\n");
  fprintf(stderr, "number %d and %s\n", 42, "text");
  if (argc < 2) return 2;
  static char big[5000], back[70000], want[70000];
  memset(big, 'x', sizeof(big));
  FILE *f = fopen(argv[1], "w");
  size_t n = 0;
  for (int i = 0; i < 10; ++i) {
    n += (size_t)sprintf(want + n, "line %d\n", i);
    fprintf(f, "line %d\n", i);
    memcpy(want + n, big, sizeof(big));
    n += sizeof(big);
    if (fwrite(big, 1, sizeof(big), f) != sizeof(big)) return 3;
    fflush(f);
  }
  if (ferror(f) || fclose(f)) return 4;
  f = fopen(argv[1], "r");
  if (fread(back, 1, sizeof(back), f) != n || memcmp(back, want, n)) return 5;
  fclose(f);
  f = fopen("/dev/full", "w");  // errors still reported
  if (!f) return 6;
  fputs("x", f);
  if (fflush(f) == 0 || !ferror(f)) return 7;
  fclose(f);
  if (calls == 0) return 8;  // libc.a's own version was linked instead
  if (empty) return 9;
  puts("ALL PASS");
  return 0;
}
