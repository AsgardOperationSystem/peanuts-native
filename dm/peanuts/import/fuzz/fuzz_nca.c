// libFuzzer: the container readers (NSP / XCI / bare NCA), the NCA header and its sections, the CNMT titles, and the NCZ tables with their zstd frames.
// The first input byte picks the mode: 0 the rest as a dump file; 1 the rest as an NCA inside a one-entry NSP, its first 0xC00 bytes encrypted here with the
// made-up header key (so the fuzzer mutates the header, not noise); 2 the rest as an NCZ inside a one-entry NSP. Made-up keys: nothing past the key area
// decrypts to anything real, so the section bodies are noise unless the input makes them otherwise.
#include "fuzz_common.h"

static void xts_encrypt(const uint8_t key[32], uint8_t *p, size_t n) {   // 0x200-byte sectors from 0, the sector number big-endian as the tweak
    NxAes a1, a2; nx_aes_init(&a1, key); nx_aes_init(&a2, key + 16);
    for (size_t off = 0, sector = 0; off + 0x200 <= n; off += 0x200, sector++) {
        uint8_t t[16], tw[16] = {0}; uint64_t s = sector;
        for (int i = 15; i >= 8; i--) { tw[i] = (uint8_t)s; s >>= 8; }
        nx_aes_encrypt_block(&a2, tw, t);
        for (size_t b = 0; b < 0x200; b += 16) {
            uint8_t x[16]; for (int i = 0; i < 16; i++) x[i] = (uint8_t)(p[off + b + i] ^ t[i]);
            nx_aes_encrypt_block(&a1, x, x);
            for (int i = 0; i < 16; i++) p[off + b + i] = (uint8_t)(x[i] ^ t[i]);
            uint8_t carry = (uint8_t)(t[15] >> 7);
            for (int i = 15; i > 0; i--) t[i] = (uint8_t)((t[i] << 1) | (t[i - 1] >> 7));
            t[0] = (uint8_t)((t[0] << 1) ^ (carry ? 0x87 : 0));
        }
    }
}

static void poke_nca(NxContainer *c, const NxEntry *e) {
    NxNca n; memset(&n, 0, sizeof n);
    if (nx_nca_open(&n, c, e)) return;
    for (int s = 0; s < 4; s++) {
        if (!n.sec[s].present || nx_sec_prepare(&n, s)) continue;
        uint8_t buf[512];
        nx_sec_read(&n, s, 0, buf, sizeof buf);
        nx_sec_read(&n, s, n.sec[s].size > 64 ? n.sec[s].size - 64 : 0, buf, 64);
        nx_sec_verify(&n, s, "fuzz");
    }
    nx_nca_close(&n);
}
static void poke_ncz(NxContainer *c, const NxEntry *e) {
    NxNcz *z = NULL;
    if (nx_ncz_open(&z, c, e)) return;
    uint8_t sha[32]; nx_ncz_prepare(z, NULL, sha, NULL, NULL);   // NULL tmp_dir: a solid body is only hashed
    nx_ncz_close(z);
    nx_ncz_thread_done();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static int init; if (!init) { fz_keys(); init = 1; }
    if (!size) return 0;
    int mode = data[0] % 3; data++; size--;
    uint8_t *buf; size_t len;
    if (mode == 0) { len = size; buf = malloc(len ? len : 1); if (!buf) abort(); memcpy(buf, data, size); }
    else {   // PFS0: header 0x10, one entry 0x18, a 0x30-byte string table, then the file
        const size_t hdr = 0x10 + 0x18 + 0x30; len = hdr + size; buf = calloc(len, 1); if (!buf) abort();
        uint32_t one = 1, strs = 0x30; uint64_t fsz = size;
        memcpy(buf, "PFS0", 4); memcpy(buf + 4, &one, 4); memcpy(buf + 8, &strs, 4); memcpy(buf + 0x18, &fsz, 8);
        const char *name = mode == 1 ? "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.nca" : "x.ncz"; memcpy(buf + 0x28, name, strlen(name));
        memcpy(buf + hdr, data, size);
        if (mode == 1) xts_encrypt(nx_keys.header_key, buf + hdr, size < 0xC00 ? size & ~(size_t)0x1FF : 0xC00);
    }
    char path[64]; int fd = fz_memfd(buf, len, path); free(buf);
    NxContainer c; memset(&c, 0, sizeof c);
    if (!nx_container_open(&c, path)) {
        for (int i = 0; i < c.n && i < 16; i++) {
            size_t l = strlen(c.e[i].name);
            if (l > 4 && !strcmp(c.e[i].name + l - 4, ".ncz")) poke_ncz(&c, &c.e[i]);
            else if ((l > 4 && !strcmp(c.e[i].name + l - 4, ".nca")) || c.kind == 2) poke_nca(&c, &c.e[i]);
        }
        NxTitle *t = NULL; int nt = 0;
        if (!nx_container_titles(&c, &t, &nt)) free(t);
        nx_container_close(&c);
    }
    close(fd);
    return 0;
}
