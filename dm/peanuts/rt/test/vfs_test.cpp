// vfs_test: the host-folder VFS of shim/shim.cpp (OpenHostDirectory / OpenHostFile).
//
// A name given to GetFile / GetSubdirectory is one component of the folder: "..", a separator or a NUL must not leave it (path / "/etc/passwd"
// replaces the path, "../x" climbs out), where ".", an empty name and a backslash stay what they were. HostFile::Read is a pread on a descriptor
// of its own: whole, partial, past the end, at an offset, and from many threads at once. Everything is built in a temp folder; exit 0 = all passed.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "common/common_types.h"
#include "core/file_sys/vfs/vfs.h"

namespace fs = std::filesystem;
using namespace FileSys;

namespace {
int g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "vfs_test: FAIL: %s\n", what);
        ++g_fail;
    }
}
void Write(const fs::path& p, const std::string& body) {
    std::ofstream(p, std::ios::binary) << body;
}
} // namespace

int main() {
    std::error_code ec;
    const fs::path top = fs::temp_directory_path() / ("vfs_test." + std::to_string(::getpid()));
    fs::remove_all(top, ec);
    const fs::path root = top / "root";
    fs::create_directories(root / "sub", ec);
    Write(top / "secret.txt", "outside the root");
    Write(root / "in.txt", "inside");
    Write(root / "sub" / "deep.txt", "deeper");
    std::string big(300000, 0);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>((i * 31 + (i >> 8)) & 0xFF);
    Write(root / "big.bin", big);

    VirtualDir dir = OpenHostDirectory(root);
    Check(dir != nullptr, "the root opens");
    if (dir == nullptr) return 1;

    // names that stay inside work
    Check(dir->GetFile("in.txt") != nullptr, "a plain file");
    Check(dir->GetSubdirectory("sub") != nullptr, "a plain subfolder");
    Check(dir->GetFileRelative("sub/deep.txt") != nullptr, "a relative path through a subfolder");
    Check(dir->GetFile(".") == nullptr, "'.' is the folder, not a file");
    Check(dir->GetSubdirectory(".") != nullptr, "'.' is the folder itself");
    Check(dir->GetFile("") == nullptr, "an empty name is no file");
    Check(dir->GetFile("no\\such") == nullptr, "a backslash is just a name on this host");

    // names that would leave it do not
    Check(dir->GetFile("..") == nullptr && dir->GetSubdirectory("..") == nullptr, "'..' gives nothing");
    Check(dir->GetFile("../secret.txt") == nullptr, "'../secret.txt' as a name gives nothing");
    Check(dir->GetSubdirectory("../root") == nullptr, "'../root' as a name gives nothing");
    Check(dir->GetFile((top / "secret.txt").string()) == nullptr, "an absolute path as a name gives nothing");
    Check(dir->GetSubdirectory(top.string()) == nullptr, "an absolute folder as a name gives nothing");
    Check(dir->GetFile("sub/deep.txt") == nullptr, "a separator inside a name gives nothing (GetFileRelative splits first)");
    Check(dir->GetFile(std::string_view("in.txt\0x", 8)) == nullptr, "a NUL inside a name gives nothing");
    Check(dir->GetFileRelative("../secret.txt") == nullptr, "a relative path that climbs gives nothing");
    Check(dir->GetFileRelative("sub/../../secret.txt") == nullptr, "a relative path that climbs from below gives nothing");
    Check(dir->GetDirectoryRelative("..") == nullptr, "a relative folder that climbs gives nothing");
    {
        VirtualDir sub = dir->GetSubdirectory("sub");
        Check(sub != nullptr && sub->GetFile("../in.txt") == nullptr, "a subfolder cannot climb to its parent");
    }

    // reads
    VirtualFile f = dir->GetFile("big.bin");
    Check(f != nullptr && f->GetSize() == big.size(), "big.bin's size");
    if (f != nullptr) {
        std::vector<u8> out(big.size() + 100, 0xEE);
        Check(f->Read(out.data(), out.size(), 0) == big.size() && std::memcmp(out.data(), big.data(), big.size()) == 0,
              "a read of everything (the length past the end is cut)");
        std::vector<u8> mid(70000);
        Check(f->Read(mid.data(), mid.size(), 123456) == mid.size() && std::memcmp(mid.data(), big.data() + 123456, mid.size()) == 0, "a read at an offset");
        Check(f->Read(mid.data(), mid.size(), big.size() - 10) == 10 && std::memcmp(mid.data(), big.data() + big.size() - 10, 10) == 0,
              "a read across the end gives what is there");
        Check(f->Read(mid.data(), mid.size(), big.size()) == 0 && f->Read(mid.data(), mid.size(), big.size() + 5000) == 0, "a read at and past the end is 0");
        Check(f->Read(mid.data(), 0, 7) == 0, "a read of 0 bytes is 0");
        const auto all = f->ReadAllBytes();
        Check(all.size() == big.size() && std::memcmp(all.data(), big.data(), big.size()) == 0, "ReadAllBytes");

        // many threads reading different spans of one file object at once: each gets its own bytes
        std::atomic<int> bad{0};
        std::vector<std::thread> th;
        for (int t = 0; t < 8; ++t) {
            th.emplace_back([&, t] {
                std::vector<u8> b(4096);
                for (int i = 0; i < 400; ++i) {
                    const size_t off = static_cast<size_t>((t * 7919 + i * 613) % (big.size() - b.size()));
                    if (f->Read(b.data(), b.size(), off) != b.size() || std::memcmp(b.data(), big.data() + off, b.size()) != 0) ++bad;
                }
            });
        }
        for (auto& x : th) x.join();
        Check(bad == 0, "concurrent reads of one file do not mix");

        // the file gone: a read says 0, not a crash
        fs::remove(root / "big.bin", ec);
        Check(f->Read(mid.data(), mid.size(), 0) == 0, "a read of a file that is gone is 0");
    }

    fs::remove_all(top, ec);
    std::printf("vfs_test: %s\n", g_fail ? "FAILED" : "OK");
    return g_fail ? 1 : 0;
}
