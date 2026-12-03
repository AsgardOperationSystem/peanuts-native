// libFuzzer helpers: the input goes into a memfd and the parsers are given /proc/self/fd/<n> (they open paths); no game data, no real keys.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include "nx_internal.h"

static int fz_memfd(const uint8_t *d, size_t n, char path[64]) {
    int fd = memfd_create("fz", MFD_CLOEXEC);
    if (fd < 0) abort();
    for (size_t o = 0; o < n;) { ssize_t w = write(fd, d + o, n - o); if (w <= 0) abort(); o += (size_t)w; }
    snprintf(path, 64, "/proc/self/fd/%d", fd);
    return fd;
}
// made-up keys: the header key and one key area key, so a bare NCA's header decrypts (to noise, unless the harness encrypts a header for the fuzzer)
static void fz_keys(void) {
    nx_keys.loaded = 1; nx_keys.has_header_key = 1; nx_keys.has_kaek[0][0] = 1; nx_keys.has_titlekek[0] = 1;
    for (int i = 0; i < 32; i++) nx_keys.header_key[i] = (uint8_t)(i * 7 + 1);
    for (int i = 0; i < 16; i++) { nx_keys.kaek[0][0][i] = (uint8_t)(i * 5 + 3); nx_keys.titlekek[0][i] = (uint8_t)(i * 3 + 9); }
}
