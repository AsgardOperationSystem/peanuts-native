// nup_test (R6): the host's .nup RomFS provider (dm/peanuts/peanuts_nup.c over dm/host/nup_image.h) on a Linux PC, without the
// Android host.
//
//   nup_test <file>.nup[:<selector>[/romfs]] [path inside the RomFS]
//       opens a container spec, lists the RomFS root through the PnRtRomfs callbacks and reads one file (the one named, else the first
//       file of the root), printing its size and first bytes. Exit 0 when the file opened and read whole.
//   nup_test
//       no argument: the self-test (what ctest runs). It builds a small container in a temp folder, reads it back (raw and zstd files,
//       no decompressed file left held by an open or a read), then breaks the table one field at a time: every such container must be refused.
//
// nup_image.h checks the TOC's SHA-256 through the host's plat_sha256 (plat_android.c on the phone): here it is the runtime shim's SHA256().
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "peanuts_nup.h"

extern "C" unsigned char* SHA256(const unsigned char* data, size_t len, unsigned char* out); // shim_r5.cpp
extern "C" void plat_sha256(const void* p, size_t n, uint8_t out[32]) {
    SHA256(static_cast<const unsigned char*>(p), n, out);
}
extern "C" uint64_t pn_nup_test_z_refs(const pn_nup* n); // peanuts_nup.c under PN_NUP_HOST_TEST: decompressed-file references the layers hold

namespace {
struct Entry {
    std::string name;
    bool is_dir;
};
void Collect(void* user, const char* name, int is_dir) {
    static_cast<std::vector<Entry>*>(user)->push_back({name, is_dir != 0});
}

// ---- the self-test ----
using Bytes = std::vector<uint8_t>;
void Put(Bytes& b, size_t at, uint64_t v, int n) {
    for (int i = 0; i < n; ++i) b[at + static_cast<size_t>(i)] = static_cast<uint8_t>(v >> (8 * i));
}

// TOC layout of the container below (nup_image.h): header 0x30, one package 0x40, one directory 0x18, two files 0x50, two child ids, the name pool
constexpr size_t kPk = 0x30, kDir = kPk + 0x40, kFile = kDir + 0x18, kKids = kFile + 2 * 0x50, kPool = kKids + 8, kToc = kPool + 10;
constexpr size_t kT = 0x80;          // the TOC's place in the file
constexpr size_t kBlob = 0x200;      // the files' bytes start here (16-aligned, past the TOC)
constexpr size_t kAOff = kBlob, kZOff = kBlob + 0x30;
constexpr size_t kASize = 40, kZSize = 100;
static_assert(kT + kToc <= kBlob, "the TOC must end before the blob");

Bytes APayload() {
    Bytes a(kASize);
    for (size_t i = 0; i < a.size(); ++i) a[i] = static_cast<uint8_t>(0xA0 + i);
    return a;
}
Bytes ZPayload() {
    Bytes z(kZSize);
    for (size_t i = 0; i < z.size(); ++i) z[i] = static_cast<uint8_t>(i * 7 + 3);
    return z;
}
// A zstd frame of one raw block: magic, single-segment descriptor with a 1-byte content size, the block header (last, raw, size), the bytes
Bytes ZstdRaw(const Bytes& d) {
    Bytes f = {0x28, 0xB5, 0x2F, 0xFD, 0x20, static_cast<uint8_t>(d.size())};
    const uint32_t bh = static_cast<uint32_t>(d.size() << 3) | 1u;
    f.push_back(static_cast<uint8_t>(bh));
    f.push_back(static_cast<uint8_t>(bh >> 8));
    f.push_back(static_cast<uint8_t>(bh >> 16));
    f.insert(f.end(), d.begin(), d.end());
    return f;
}

// The whole container: "a.bin" (raw, kASize bytes) and "z.bin" (zstd, kZSize bytes) in the root of the base package
Bytes Container() {
    const Bytes z = ZstdRaw(ZPayload());
    Bytes f(kBlob + 0x30 + 0x80, 0);   // a at +0, z at +0x30 (both 16-aligned)
    Bytes toc(kToc, 0);
    std::memcpy(toc.data(), "TOC\x01", 4);
    Put(toc, 4, 1, 4);            // packages
    Put(toc, 8, 1, 8);            // directories
    Put(toc, 0x10, 2, 8);         // files
    Put(toc, 0x18, kPool, 8);     // pool offset, size
    Put(toc, 0x20, 10, 8);
    Put(toc, kPk + 0x10, 0, 4);   // romfs_dir = directory 0 (kind 0 = base)
    Put(toc, kDir + 0x08, 0, 4);  // the root's children: kids[0..2)
    Put(toc, kDir + 0x0C, 2, 4);
    Put(toc, kFile + 0x00, 0, 4); Put(toc, kFile + 0x04, 5, 4); Put(toc, kFile + 0x08, kASize, 8);   // "a.bin"
    Put(toc, kFile + 0x10, kAOff, 8); Put(toc, kFile + 0x18, kASize, 8); toc[kFile + 0x40] = 0;
    Put(toc, kFile + 0x50, 5, 4); Put(toc, kFile + 0x54, 5, 4); Put(toc, kFile + 0x58, kZSize, 8);   // "z.bin"
    Put(toc, kFile + 0x60, kZOff, 8); Put(toc, kFile + 0x68, z.size(), 8); toc[kFile + 0x90] = 1;
    Put(toc, kKids, 1, 4); Put(toc, kKids + 4, 2, 4);   // file ids are nd + index
    std::memcpy(toc.data() + kPool, "a.binz.bin", 10);
    const Bytes a = APayload();
    std::memcpy(f.data() + kAOff, a.data(), a.size());
    std::memcpy(f.data() + kZOff, z.data(), z.size());
    std::memcpy(f.data(), "NUP\x01", 4);
    Put(f, 4, 0x80, 2); Put(f, 8, kT, 8); Put(f, 0x10, kToc, 8);
    Put(f, 0x38, kBlob, 8); Put(f, 0x40, f.size(), 8); Put(f, 0x48, 1, 4);
    std::memcpy(f.data() + kT, toc.data(), toc.size());
    return f;
}
// The TOC's SHA-256 into the superblock, after a change of the table (a case wants the table, not the hash, to be what is wrong)
void Rehash(Bytes& f) {
    unsigned char h[32];
    SHA256(f.data() + kT, kToc, h);
    std::memcpy(f.data() + 0x18, h, 32);
}

struct Case {
    const char* name;
    void (*mutate)(Bytes&);   // on the whole container (the TOC is at kT)
    const char* why;          // a part of the reason it must be refused with
    bool rehash;              // true: the TOC's hash is made right after the change, false: the change comes after it
};
const Case kCases[] = {
    {"name ..", [](Bytes& f) { Put(f, kT + kFile + 4, 2, 4); std::memcpy(f.data() + kT + kPool, "..", 2); }, "plain file name", true},
    {"name with /", [](Bytes& f) { f[kT + kPool + 1] = '/'; }, "plain file name", true},
    {"name .", [](Bytes& f) { Put(f, kT + kFile + 4, 1, 4); f[kT + kPool] = '.'; }, "plain file name", true},
    {"name with NUL", [](Bytes& f) { f[kT + kPool + 2] = 0; }, "plain file name", true},
    {"empty name", [](Bytes& f) { Put(f, kT + kFile + 4, 0, 4); }, "name is out of range", true},
    {"name 0x301 long", [](Bytes& f) { Put(f, kT + kFile + 4, 0x301, 4); }, "name is out of range", true},
    {"name past the pool", [](Bytes& f) { Put(f, kT + kFile, 8, 4); }, "name is out of range", true},
    {"unsorted children", [](Bytes& f) { Put(f, kT + kKids, 2, 4); Put(f, kT + kKids + 4, 1, 4); }, "not sorted", true},
    {"repeated name", [](Bytes& f) { Put(f, kT + kFile + 0x50, 0, 4); }, "not sorted", true},
    {"child id out of range", [](Bytes& f) { Put(f, kT + kKids + 4, 99, 4); }, "child node id", true},
    {"children out of range", [](Bytes& f) { Put(f, kT + kDir + 8, 99, 4); }, "children are out of range", true},
    {"directory reaches itself", [](Bytes& f) { Put(f, kT + kDir + 4, 5, 4); Put(f, kT + kKids, 0, 4); }, "reached twice", true},
    {"too many directories", [](Bytes& f) { Put(f, kT + 8, 1ull << 40, 8); }, "bad TOC counts", true},
    {"too many files", [](Bytes& f) { Put(f, kT + 0x10, 1ull << 40, 8); }, "bad TOC counts", true},
    {"pool past the TOC", [](Bytes& f) { Put(f, kT + 0x18, kToc + 1, 8); }, "out of bounds", true},
    {"pool larger than the TOC", [](Bytes& f) { Put(f, kT + 0x20, 1ull << 40, 8); }, "out of bounds", true},
    {"extent past EOF", [](Bytes& f) { Put(f, kT + kFile + 0x18, f.size(), 8); Put(f, kT + kFile + 8, f.size(), 8); }, "extent is out of bounds", true},
    {"extent offset past EOF", [](Bytes& f) { Put(f, kT + kFile + 0x10, f.size() + 0x1000, 8); }, "extent is out of bounds", true},
    {"extent before the blob", [](Bytes& f) { Put(f, kT + kFile + 0x10, 0x10, 8); }, "extent is out of bounds", true},
    {"unaligned extent", [](Bytes& f) { Put(f, kT + kFile + 0x10, kAOff + 1, 8); }, "extent is out of bounds", true},
    {"raw extent is not the size", [](Bytes& f) { Put(f, kT + kFile + 8, kASize - 1, 8); }, "not its size", true},
    {"unknown codec", [](Bytes& f) { f[kT + kFile + 0x40] = 2; }, "unknown codec", true},
    {"empty zstd extent", [](Bytes& f) { Put(f, kT + kFile + 0x68, 0, 8); }, "empty zstd extent", true},
    {"unknown package kind", [](Bytes& f) { f[kT + kPk + 0x18] = 9; }, "unknown kind", true},
    {"romfs_dir out of range", [](Bytes& f) { Put(f, kT + kPk + 0x10, 5, 4); }, "romfs_dir out of range", true},
    {"TOC magic", [](Bytes& f) { f[kT] = 'X'; }, "bad TOC header", true},
    {"damaged TOC (hash)", [](Bytes& f) { f[kT + kPool] ^= 1; }, "SHA-256", false},
    {"short file", [](Bytes& f) { f.resize(f.size() - 1); }, "superblock sizes", false},
    {"superblock magic", [](Bytes& f) { f[0] = 'X'; }, "magic", false},
    {"superblock flags", [](Bytes& f) { Put(f, 0x4C, 1, 4); }, "flags", false},
    {"no packages", [](Bytes& f) { Put(f, 0x48, 0, 4); }, "no packages", false},
};

bool WriteFile(const std::filesystem::path& p, const Bytes& b) {
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return static_cast<bool>(o);
}

int g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "nup_test: FAIL: %s\n", what);
        ++g_fail;
    }
}

int SelfTest() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path() / ("nup_test." + std::to_string(::getpid()));
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const std::string path = (dir / "t.nup").string();

    // the good container: both files read back whole and in pieces, no decompressed file left held
    Bytes good = Container();
    Rehash(good);
    Check(WriteFile(path, good), "write the container");
    char why[256] = "";
    pn_nup* n = pn_nup_open(path.c_str(), why, sizeof why);
    Check(n != nullptr, "the good container opens");
    if (n != nullptr) {
        PnRtRomfs p{};
        pn_nup_provider(n, &p);
        std::vector<Entry> root;
        Check(p.list(p.user, "", &Collect, &root) && root.size() == 2 && root[0].name == "a.bin" && root[1].name == "z.bin", "the root lists a.bin, z.bin");
        const Bytes want[2] = {APayload(), ZPayload()};
        const char* names[2] = {"a.bin", "z.bin"};
        for (int i = 0; i < 2; ++i) {
            uint64_t size = 0;
            const int h = p.open(p.user, names[i], &size);
            Check(h >= 0 && size == want[i].size(), "open reports the size");
            Check(pn_nup_test_z_refs(n) == 0, "an open decompresses nothing and holds nothing");
            Bytes got(want[i].size() + 8, 0xEE);
            Check(p.read(p.user, h, 0, got.data(), got.size()) == static_cast<int64_t>(want[i].size()) &&
                      std::memcmp(got.data(), want[i].data(), want[i].size()) == 0,
                  "whole read");
            Check(pn_nup_test_z_refs(n) == 0, "no reference held after a read");
            Bytes piece(10, 0);
            Check(p.read(p.user, h, 5, piece.data(), piece.size()) == 10 && std::memcmp(piece.data(), want[i].data() + 5, 10) == 0, "a read in the middle");
            Check(p.read(p.user, h, want[i].size(), piece.data(), piece.size()) == 0, "a read at the end is 0");
            // a handle the caller never closes pins nothing
            const int leaked = p.open(p.user, names[i], &size);
            Check(leaked >= 0 && p.read(p.user, leaked, 0, piece.data(), piece.size()) == 10, "a second handle reads");
            Check(pn_nup_test_z_refs(n) == 0, "no reference held with handles open");
            p.close(p.user, h);
            Check(p.read(p.user, h, 0, piece.data(), piece.size()) == -1, "a closed handle reads -1");
        }
        Check(p.read(p.user, 999, 0, nullptr, 0) == -1, "a wild handle reads -1");
        Check(p.open(p.user, "no/such", nullptr) == -1 && p.open(p.user, "", nullptr) == -1, "a missing path and a directory do not open");
        pn_nup_close(n);   // with handles still open
    }

    // a zstd frame that does not decode: open still reports the size, the read fails (-1) and holds nothing
    {
        Bytes bad = good;
        bad[kZOff + 6] = 0xFF;   // the block header: a block larger than the frame
        Check(WriteFile(path, bad), "write the bad frame");
        pn_nup* b = pn_nup_open(path.c_str(), why, sizeof why);
        Check(b != nullptr, "a container with a bad frame opens (the frame is read when asked)");
        if (b != nullptr) {
            PnRtRomfs p{};
            pn_nup_provider(b, &p);
            uint64_t size = 0;
            const int h = p.open(p.user, "z.bin", &size);
            Check(h >= 0 && size == kZSize, "open of the bad frame reports its size");
            uint8_t one[8];
            Check(p.read(p.user, h, 0, one, sizeof one) == -1, "the bad frame reads -1");
            Check(pn_nup_test_z_refs(b) == 0, "a failed read holds nothing");
            pn_nup_close(b);
        }
    }

    // the TOC rejection table: each case refused, with its reason
    int refused = 0;
    for (const Case& c : kCases) {
        Bytes f = Container();
        if (c.rehash) {
            c.mutate(f);
            Rehash(f);
        } else {
            Rehash(f);
            c.mutate(f);
        }
        WriteFile(path, f);
        char w[256] = "";
        pn_nup* x = pn_nup_open(path.c_str(), w, sizeof w);
        if (x != nullptr) {
            std::fprintf(stderr, "nup_test: FAIL: case \"%s\" was accepted\n", c.name);
            ++g_fail;
            pn_nup_close(x);
        } else if (std::strstr(w, c.why) == nullptr) {
            std::fprintf(stderr, "nup_test: FAIL: case \"%s\" refused for another reason: \"%s\" (wanted \"%s\")\n", c.name, w, c.why);
            ++g_fail;
        } else {
            ++refused;
        }
    }
    std::printf("nup_test: %d of %zu TOC cases refused as expected\n", refused, sizeof kCases / sizeof kCases[0]);
    fs::remove_all(dir, ec);
    std::printf("nup_test: self-test %s\n", g_fail ? "FAILED" : "OK");
    return g_fail ? 1 : 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return SelfTest();
    char why[256] = "";
    pn_nup* n = pn_nup_open(argv[1], why, sizeof why);
    if (n == nullptr) {
        std::fprintf(stderr, "nup_test: cannot open %s: %s\n", argv[1], why);
        return 1;
    }
    std::printf("nup_test: %s\n", pn_nup_describe(n));
    PnRtRomfs p{};
    pn_nup_provider(n, &p);

    std::vector<Entry> root;
    if (!p.list(p.user, "", &Collect, &root)) {
        std::fprintf(stderr, "nup_test: the RomFS root does not list\n");
        pn_nup_close(n);
        return 1;
    }
    std::printf("nup_test: root: %zu entries\n", root.size());
    std::string pick = argc > 2 ? argv[2] : "";
    for (const auto& e : root) {
        std::printf("  %s%s\n", e.name.c_str(), e.is_dir ? "/" : "");
        if (pick.empty() && !e.is_dir) pick = e.name;
    }
    if (pick.empty()) {
        std::fprintf(stderr, "nup_test: no file at the root; name one\n");
        pn_nup_close(n);
        return 1;
    }
    uint64_t size = 0;
    const int h = p.open(p.user, pick.c_str(), &size);
    if (h < 0) {
        std::fprintf(stderr, "nup_test: %s: not in the RomFS\n", pick.c_str());
        pn_nup_close(n);
        return 1;
    }
    std::vector<uint8_t> head(static_cast<size_t>(size < 16 ? size : 16));
    const int64_t got = p.read(p.user, h, 0, head.data(), head.size());
    // The whole file in 1 MiB pieces: every byte must come, the count must match the size.
    std::vector<uint8_t> buf(1u << 20);
    uint64_t total = 0;
    for (uint64_t off = 0; off < size;) {
        const int64_t k = p.read(p.user, h, off, buf.data(), buf.size());
        if (k <= 0) break;
        off += static_cast<uint64_t>(k);
        total = off;
    }
    const int64_t past = p.read(p.user, h, size, buf.data(), buf.size()); // at the end: 0
    p.close(p.user, h);
    std::printf("nup_test: %s: %" PRIu64 " bytes, first %" PRId64 ":", pick.c_str(), size, got);
    for (int64_t i = 0; i < got; ++i) std::printf(" %02x", head[static_cast<size_t>(i)]);
    std::printf("\nnup_test: read whole: %" PRIu64 " of %" PRIu64 " bytes, read at end -> %" PRId64 "\n", total, size, past);
    // A path the container cannot hold must say so cleanly, and a directory must not open as a file.
    uint64_t s2 = 0;
    const int miss = p.open(p.user, "no/such/file.bin", &s2);
    std::printf("nup_test: missing path -> %d, root as a file -> %d\n", miss, p.open(p.user, "", &s2));
    pn_nup_close(n);
    const bool ok = got >= 0 && total == size && past == 0 && miss == -1;
    std::printf("nup_test: %s\n", ok ? "OK" : "FAILED");
    return ok ? 0 : 1;
}
