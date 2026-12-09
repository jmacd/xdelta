/* Run the decoder in the fixture directory while a caller holds a writer. */
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <windows.h>

int wmain(int argc, wchar_t **argv) {
  if (argc != 4) {
    fprintf(stderr, "usage: shared_writer FILE DECODER OUTPUT\n");
    return 2;
  }
  HANDLE writer =
      CreateFileW(argv[1], GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (writer == INVALID_HANDLE_VALUE) {
    fprintf(stderr, "opening shared writer: Windows error %lu\n",
            GetLastError());
    return 2;
  }

  intptr_t result = _wspawnl(_P_WAIT, argv[2], L"xdelta3", L"-fd", L"-s",
                             L"source", L"delta", argv[3], (wchar_t *)NULL);
  if (result == -1) {
    perror("starting decoder");
  }
  if (!CloseHandle(writer)) {
    fprintf(stderr, "closing shared writer: Windows error %lu\n",
            GetLastError());
    return 2;
  }
  return result == -1 ? 2 : (int)result;
}
