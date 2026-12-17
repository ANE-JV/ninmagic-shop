#pragma once

#include "utils/oot_layout.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace sphaira::oot {

enum class Status { Ok, Cancelled, Read, Write, Conflict, Integrity, Space };

template<class Digest>
bool VerifyPrefix(const std::vector<unsigned char>& prefix) {
    if (prefix.size() != PrefixBytes) return false;
    std::size_t offset{};
    const auto verify = [&](const Entry& entry) {
        Digest hash;
        hash.add(prefix.data() + offset, entry.bytes);
        offset += entry.bytes;
        return hash.matches(entry.sha256);
    };
    if (!verify(Header)) return false;
    for (const auto& entry : Launcher) if (!verify(entry)) return false;
    return offset == PrefixBytes;
}

namespace detail {

inline bool Exists(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 || errno != ENOENT;
}

inline bool Directory(const std::string& path) {
    struct stat st{};
    if (::stat(path.c_str(), &st) == 0) return S_ISDIR(st.st_mode);
    return errno == ENOENT && ::mkdir(path.c_str(), 0777) == 0;
}

// A resumed staging directory may contain only files this installer wrote.
// Never import unrelated files into the runtime profile.
inline bool CleanTree(const std::string& base, std::string& interrupted, const std::string& relative = {}) {
    const auto close = [](DIR* d) { ::closedir(d); };
    std::unique_ptr<DIR, decltype(close)> dir{::opendir((base + relative).c_str()), close};
    if (!dir) return false;
    for (;;) {
        errno = 0;
        const auto item = ::readdir(dir.get());
        if (!item) return errno == 0 || errno == ENOENT; // libnx end of directory
        const std::string name{item->d_name};
        if (name == "." || name == "..") continue;
        const auto child = relative + name;
        struct stat st{};
        if (::stat((base + child).c_str(), &st) != 0) return false;
        if (S_ISDIR(st.st_mode)) {
            const auto path = child + "/";
            if (path != "updates/131072/romfs/" && !std::any_of(std::begin(Data), std::end(Data),
                [&](const auto& entry) { return std::string_view{entry.path}.starts_with(path); })) return false;
            if (!CleanTree(base, interrupted, path)) return false;
        } else {
            if (!S_ISREG(st.st_mode)) return false;
            if (child.ends_with(".part")) {
                // A power loss can leave at most the file being streamed.
                // Recreate only that known partial in our private staging area.
                if (!interrupted.empty()) return false;
                const auto dst = child.substr(0, child.size() - 5);
                if (Exists(base + dst) || !std::any_of(std::begin(Data), std::end(Data),
                    [&](const auto& entry) { return entry.path == dst; })) return false;
                interrupted = base + child;
            } else if (!std::any_of(std::begin(Data), std::end(Data),
                [&](const auto& entry) { return entry.path == child; })) return false;
        }
    }
}

struct File {
    explicit File(int descriptor) : fd{descriptor} {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { if (fd >= 0) ::close(fd); }
    bool finish() {
        if (::fsync(fd) != 0) return false;
        const int rc = ::close(fd);
        fd = -1;
        return rc == 0;
    }
    int fd;
};

struct Partial {
    std::string path;
    bool owned{};
    ~Partial() { if (owned) std::remove(path.c_str()); }
};

} // namespace detail

// read(offset, buffer, length) must fill the exact range or fail. Completed
// staged files are rehashed before reuse. No path in an existing live profile
// is replaced, even if an old build used the same title ID.
template<class Digest, class Read, class Progress, class Stop>
Status Prepare(const std::string& runtime, std::uint64_t available, Read read,
               Progress progress, Stop stop) {
    const auto games = runtime + "/games";
    const auto live = games + "/oot-test";
    const auto stage = runtime + "/.ninmagic-oot-v1";
    const bool active = detail::Exists(live);
    const auto root = (active ? live : stage) + "/";
    if (!active && detail::Exists(stage)) {
        std::string interrupted;
        if (!detail::CleanTree(root, interrupted)) return Status::Conflict;
        if (stop()) return Status::Cancelled;
        if (!interrupted.empty() && std::remove(interrupted.c_str()) != 0) return Status::Write;
    }

    std::uint64_t needed{};
    for (const auto& entry : Data) {
        if (!detail::Exists(root + entry.path)) {
            if (active) return Status::Conflict;
            needed += entry.bytes;
        }
    }
    if (available < needed + (1280ULL << 20)) return Status::Space;
    if (stop()) return Status::Cancelled;
    if (!active && (!detail::Directory(runtime) || !detail::Directory(games)
            || !detail::Directory(stage))) return Status::Write;

    std::vector<unsigned char> buffer(1024 * 1024);
    std::uint64_t done{};
    progress(done, DataBytes);
    for (const auto& entry : Data) {
        if (stop()) return Status::Cancelled;
        const auto path = root + entry.path;
        const bool reuse = detail::Exists(path);
        if (active && !reuse) return Status::Conflict;
        const std::string_view relative{entry.path};
        if (active && (relative == "settings.ini" || relative == "shaders-warm.txt")) {
            // The runtime stores preferences and appends shader warm-up records.
            struct stat st{};
            if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return Status::Conflict;
            done += entry.bytes;
            progress(done, DataBytes);
            continue;
        }
        if (!reuse) {
            for (auto at = path.find('/', root.size()); at != path.npos; at = path.find('/', at + 1)) {
                if (!detail::Directory(path.substr(0, at))) return Status::Write;
            }
        }
        detail::Partial tmp{path + ".part"};
        detail::File file{reuse ? ::open(path.c_str(), O_RDONLY)
            : ::open(tmp.path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0666)};
        if (file.fd < 0) return reuse ? Status::Conflict : Status::Write;
        tmp.owned = !reuse;

        Digest hash;
        for (auto left = entry.bytes; left;) {
            if (stop()) return Status::Cancelled;
            const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(left, buffer.size()));
            if (reuse) {
                if (::read(file.fd, buffer.data(), n) != static_cast<ssize_t>(n)) return Status::Conflict;
            } else {
                if (!read(PrefixBytes + done, buffer.data(), n)) return Status::Read;
                if (::write(file.fd, buffer.data(), n) != static_cast<ssize_t>(n)) return Status::Write;
            }
            hash.add(buffer.data(), n);
            done += n;
            left -= n;
            if (done < DataBytes) progress(done, DataBytes);
        }
        if (reuse && ::read(file.fd, buffer.data(), 1) != 0) return Status::Conflict;
        if (!hash.matches(entry.sha256)) return reuse ? Status::Conflict : Status::Integrity;
        if (!reuse) {
            if (!file.finish() || detail::Exists(path) || std::rename(tmp.path.c_str(), path.c_str()) != 0)
                return Status::Write;
            tmp.owned = false;
        }
    }
    if (stop()) return Status::Cancelled;
    if (done != DataBytes) return Status::Integrity;
    if (!active) {
        if (!detail::Directory(root + "updates/131072/romfs")) return Status::Write;
        if (detail::Exists(live) || std::rename(stage.c_str(), live.c_str()) != 0) return Status::Write;
    }
    progress(done, DataBytes);
    return Status::Ok;
}

} // namespace sphaira::oot
