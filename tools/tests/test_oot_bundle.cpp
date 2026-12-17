// Host-only smoke tests for the SD transaction. No title files or networking.
// Compile with -std=c++20 -I sphaira/include. Run in an empty scratch folder.
#include "utils/oot_bundle.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
namespace fs = std::filesystem;
using namespace sphaira::oot;

// Exercise the real offsets and streaming control flow without a game dump.
// Full integration checks must also validate SHA-256 with the real input.
struct CountingDigest {
    std::uint64_t size{};
    void add(const unsigned char*, std::size_t n) { size += n; }
    bool matches(std::string_view hash) {
        if (hash == Header.sha256) return size == Header.bytes;
        for (const auto& entry : Launcher) if (hash == entry.sha256) return size == entry.bytes;
        for (const auto& entry : Data) if (hash == entry.sha256) return size == entry.bytes;
        return false;
    }
};
struct Reject final : CountingDigest {
    bool matches(std::string_view) { return false; }
};

template<class Digest = CountingDigest>
Status Run(const std::string& path, std::uint64_t limit, bool offline = false, std::uint64_t free = 32ULL << 30) {
    std::uint64_t reported = 0;
    return Prepare<Digest>(path, free,
        [&](auto offset, auto*, auto n) {
            assert(offset == PrefixBytes + reported && n <= 1024 * 1024);
            return !offline;
        },
        [&](auto n, auto total) {
            assert(n >= reported && n <= total && total == DataBytes);
            reported = n;
        },
        [&] { return reported >= limit; });
}
} // namespace

int main() {
    const std::string base = "oot-test-temporary";
    if (!fs::create_directory(base)) return 1;
    const auto stage = base + "/.ninmagic-oot-v1/";
    const auto live = base + "/games/oot-test/";
    static_assert((DataBytes + 1048575) / 1048576 == 19869);
    for (const auto& entry : Data) {
        const auto name = std::string_view{entry.path};
        assert(entry.bytes > 0 && entry.bytes < (1ULL << 32));
        assert(!name.empty() && name.front() != '/' && name.find("..") == name.npos);
        assert(name.find_first_of("\\:") == name.npos && entry.sha256.size() == 64);
    }
    const std::vector<unsigned char> prefix(PrefixBytes);
    assert(VerifyPrefix<CountingDigest>(prefix));
    assert(!VerifyPrefix<Reject>(prefix) && !VerifyPrefix<CountingDigest>({}));
    assert(Run(base, 1, false, 1) == Status::Space);
    assert(Run<Reject>(base, 1ULL << 24) == Status::Integrity);
    assert(Run(base, 1, true) == Status::Read);
    assert(Run(base, 200000) == Status::Cancelled);
    assert(!fs::exists(live) && !fs::exists(stage + "movies.pack.part"));
    assert(fs::file_size(stage + Data[0].path) == Data[0].bytes);
    std::ofstream(stage + "movies.pack.part") << "interrupted";
    assert(Run(base, 200000) == Status::Cancelled);
    assert(!fs::exists(stage + "movies.pack.part"));
    std::ofstream(stage + "foreign.part") << "keep";
    assert(Run(base, 1) == Status::Conflict);
    assert(fs::file_size(stage + "foreign.part") == 4);
    fs::create_directories(live);
    std::ofstream(live + "settings.ini") << "player";
    assert(Run(base, 1) == Status::Conflict);
    assert(fs::file_size(live + "settings.ini") == 6);
    fs::remove_all(base);
    std::cout << "Zelda SD staging and recovery checks passed\n";
}
