// libFuzzer: nx_zip_open (the firmware .zip's central directory) on arbitrary bytes. No keys.
#include "fuzz_common.h"
#include "nx_zip.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    char path[64]; int fd = fz_memfd(data, size, path);
    NxZip z; memset(&z, 0, sizeof z);
    if (!nx_zip_open(&z, path)) nx_zip_close(&z);
    close(fd);
    return 0;
}
