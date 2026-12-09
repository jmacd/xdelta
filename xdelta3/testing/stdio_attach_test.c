/* Exercise the stdio decoder's named-output path with failing CRT calls. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "../xdelta3.h"

enum { ATTACH_OK, FAIL_STREAM, FAIL_DESCRIPTOR };
static int fail_at;
static int injected;

#ifdef _WIN32
#include <io.h>
static HANDLE output_handle;

static int test_open_osfhandle(intptr_t handle, int flags) {
  output_handle = (HANDLE)handle;
  if (fail_at == FAIL_DESCRIPTOR) {
    injected = 1;
    errno = EMFILE;
    return -1;
  }
  return _open_osfhandle(handle, flags);
}
#define _open_osfhandle test_open_osfhandle
#else
static int output_fd;
#endif

static FILE *test_fdopen(int fd, const char *mode) {
  if (fail_at == FAIL_STREAM) {
#ifndef _WIN32
    output_fd = fd;
#endif
    injected = 1;
    errno = ENOMEM;
    return NULL;
  }
#ifdef _WIN32
  return _fdopen(fd, mode);
#else
  return fdopen(fd, mode);
#endif
}

#ifdef _WIN32
#define _fdopen test_fdopen
#else
#define fdopen test_fdopen
#endif
#include "../xdelta3.c"

#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      fprintf(stderr, "stdio attach test:%d: %s\n", __LINE__, #expr);          \
      return 1;                                                                \
    }                                                                          \
  } while (0)

static int has_contents(const char *path, const char *expected) {
  char buf[64];
  FILE *file = fopen(path, "rb");
  if (file == NULL) {
    perror(path);
    return 0;
  }
  size_t n = fread(buf, 1, sizeof(buf), file);
  int match = feof(file) && !ferror(file) && n == strlen(expected) &&
              memcmp(buf, expected, n) == 0;
  return fclose(file) == 0 && match;
}

int main(int argc, char **argv) {
  static const char original[] = "preserve the entire previous output";
  const int failures[] = {
      FAIL_STREAM,
#ifdef _WIN32
      FAIL_DESCRIPTOR,
#endif
  };
  CHECK(argc == 2);
  const char *path = argv[1];
  FILE *file = fopen(path, "wb");
  CHECK(file != NULL);
  CHECK(fputs(original, file) >= 0);
  CHECK(fclose(file) == 0);

  main_file out;
  main_file_id inputs[2] = {0};
  main_file_init(&out);
  out.filename = path;
  option_force = 1;
  for (size_t i = 0; i < SIZEOF_ARRAY(failures); i++) {
    fail_at = failures[i];
    injected = 0;
    CHECK(main_open_named_output(&out, inputs) != 0);
    CHECK(injected && !main_file_isopen(&out));
#ifdef _WIN32
    DWORD flags;
    CHECK(!GetHandleInformation(output_handle, &flags) &&
          GetLastError() == ERROR_INVALID_HANDLE);
#else
    CHECK(fcntl(output_fd, F_GETFD) == -1 && errno == EBADF);
#endif
    CHECK(has_contents(path, original));
  }

  fail_at = ATTACH_OK;
  CHECK(main_open_named_output(&out, inputs) == 0);
  CHECK(fputs("new", out.file) >= 0);
  CHECK(main_file_close(&out) == 0);
  CHECK(has_contents(path, "new"));
  CHECK(remove(path) == 0);
  return 0;
}
