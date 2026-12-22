// Kindle: replaces musl's __stdio_write(), the one function every stdio and
// iostream write in this program ends in (the linker takes this definition
// before libc.a's).
//
// /mnt/us on Kindles is a FUSE mount (Amazon's fsp). Before Linux 4.4 the
// kernel's fuse_fill_write_pages() loops forever, in the kernel, where not
// even SIGKILL ends it (CVE-2015-8785), when
//   1. a writev() starts with an empty segment, and
//   2. the memory of the next segment is not mapped in yet.
// musl always writes {buffered bytes, new bytes} with writev(), so on an
// unbuffered stream such as stderr the first segment is empty every time. A
// constant message that is printed for the first time can be in a page of
// the program nobody has touched yet. Both together hung the Paperwhite 4
// (kernel 4.1.15) at start, at exit and after sleep: always at a constant
// log line printed for the first time, holding the lock of crosspoint.log so
// that the launcher's writes waited behind it (issue #10). The Paperwhite
// 3's 3.0.35 has the same code; the Scribe's 4.9 has the fix.
//
// So: never pass an empty segment, and use plain write() for a single one.
#include <errno.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

// The start of musl's struct _IO_FILE (src/internal/stdio_impl.h), as in the
// Zig release pinned by tools/setup.sh. CI checks the result under qemu.
struct musl_file {
  unsigned flags;
  unsigned char *rpos, *rend;
  int (*close)(FILE *);
  unsigned char *wend, *wpos;
  unsigned char *mustbezero_1;
  unsigned char *wbase;
  size_t (*read)(FILE *, unsigned char *, size_t);
  size_t (*write)(FILE *, const unsigned char *, size_t);
  off_t (*seek)(FILE *, off_t, int);
  unsigned char *buf;
  size_t buf_size;
  FILE *prev, *next;
  int fd;
};
#define MUSL_F_ERR 32

__attribute__((visibility("hidden"))) size_t __stdio_write(FILE *file, const unsigned char *buf,
                                                           size_t len) {
  struct musl_file *f = (struct musl_file *)file;
  struct iovec iov[2] = {
      {.iov_base = f->wbase, .iov_len = (size_t)(f->wpos - f->wbase)},
      {.iov_base = (void *)buf, .iov_len = len},
  };
  int at = 0;
  for (;;) {
    while (at < 2 && iov[at].iov_len == 0) ++at;
    if (at == 2) {
      f->wend = f->buf + f->buf_size;
      f->wpos = f->wbase = f->buf;
      return len;
    }
    const int left = (at == 0 && iov[1].iov_len) ? 2 : 1;
    ssize_t n = left == 2 ? writev(f->fd, iov, 2) : write(f->fd, iov[at].iov_base, iov[at].iov_len);
    if (n < 0) {
      f->wpos = f->wbase = f->wend = 0;
      f->flags |= MUSL_F_ERR;
      return at == 0 ? 0 : len - iov[1].iov_len;
    }
    for (int i = at; i < 2 && n > 0; ++i) {
      const size_t take = (size_t)n < iov[i].iov_len ? (size_t)n : iov[i].iov_len;
      iov[i].iov_base = (char *)iov[i].iov_base + take;
      iov[i].iov_len -= take;
      n -= (ssize_t)take;
    }
  }
}
