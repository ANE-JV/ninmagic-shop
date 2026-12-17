#pragma once

#include "app.hpp"
#include "defines.hpp"
#include "log.hpp"
#include "utils/oot_bundle.hpp"
#include "yati/container/nsp.hpp"
#include "yati/yati.hpp"

#include <cstring>

namespace sphaira::oot {

namespace detail {

struct Sha256 {
    Sha256Context context{};
    Sha256() { sha256ContextCreate(&context); }
    void add(const unsigned char* bytes, std::size_t length) {
        sha256ContextUpdate(&context, bytes, length);
    }
    bool matches(std::string_view expected) {
        constexpr char hex[] = "0123456789abcdef";
        std::array<unsigned char, 32> bytes{};
        sha256ContextGetHash(&context, bytes.data());
        if (expected.size() != bytes.size() * 2) return false;
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            if (hex[bytes[i] >> 4] != expected[i * 2] || hex[bytes[i] & 15] != expected[i * 2 + 1])
                return false;
        }
        return true;
    }
};

// YATI reads just the authenticated prefix. Keep those same bytes alive until
// installation ends, even if the shop's file changes mid-download.
struct LauncherSource final : yati::source::Base {
    std::vector<unsigned char> bytes;
    Result Read(void* dst, s64 offset, s64 length, u64* got) override {
        *got = 0;
        R_UNLESS(offset >= 0 && length >= 0 && static_cast<u64>(offset) <= bytes.size()
            && static_cast<u64>(length) <= bytes.size() - offset, Result_NspInvalidHeader);
        if (length) std::memcpy(dst, bytes.data() + offset, length);
        *got = length;
        R_SUCCEED();
    }
};

} // namespace detail

inline Result Install(ui::ProgressBox* pbox, yati::source::Base& http, s64 size,
                      const yati::ConfigOverride& config) {
    R_UNLESS(config.title_ids.size() == 1 && config.title_ids.front() == TitleId, Result_NspInvalidHeader);
    if (size > 0 && static_cast<u64>(size) != BundleBytes) {
        App::Notify("Zelda necesita el paquete completo de Shop de 20,84 GB.");
        R_THROW(Result_NspInvalidHeader);
    }

    detail::LauncherSource prefix;
    prefix.bytes.resize(PrefixBytes);
    u64 got{};
    R_TRY(http.Read(prefix.bytes.data(), 0, prefix.bytes.size(), &got));
    R_UNLESS(got == PrefixBytes && VerifyPrefix<detail::Sha256>(prefix.bytes), Result_NspInvalidHeader);
    yati::container::Nsp container{&prefix};
    yati::container::Collections entries;
    R_TRY(container.GetCollections(entries, 0, BundleBytes));
    R_UNLESS(entries.size() == std::size(Launcher) + 1 && entries.back().name == "ninmagic-oot-v1.bin"
        && entries.back().offset == static_cast<s64>(PrefixBytes)
        && entries.back().size == static_cast<s64>(DataBytes), Result_NspInvalidHeader);
    entries.pop_back();

    fs::FsNativeSd sd;
    R_TRY(sd.GetFsOpenResult());
    s64 free_space{};
    R_TRY(sd.GetFreeSpace("/", &free_space));
    R_UNLESS(free_space >= 0, FsError_UsableSpaceNotEnoughSdCard);
    pbox->NewTransfer("Zelda - microSD", ui::TransferUnit::MiB).UpdateTransfer(0, DataBytes);
    Result network{};
    const auto status = Prepare<detail::Sha256>("sdmc:/switch/ounce2nx", free_space,
        [&](std::uint64_t at, unsigned char* out, std::size_t n) {
            u64 count{};
            network = http.Read(out, at, n, &count);
            return R_SUCCEEDED(network) && count == n;
        },
        [&](std::uint64_t offset, std::uint64_t total) { pbox->UpdateTransfer(offset, total); },
        [&] { return pbox->ShouldExit(); });
    R_TRY(network);
    switch (status) {
        case Status::Cancelled: R_THROW(Result_TransferCancelled);
        case Status::Space: R_THROW(FsError_UsableSpaceNotEnoughSdCard);
        case Status::Conflict:
            App::Notify("Zelda tiene datos distintos o incompletos en la microSD. Se han conservado.");
            R_THROW(Result_FsStdioFailedToRead);
        case Status::Read: R_THROW(Result_YatiHttpReadFailed);
        case Status::Write: R_THROW(Result_FsStdioFailedToWrite);
        case Status::Integrity:
            App::Notify("Falló la verificación de los datos de Zelda. Vuelve a intentarlo.");
            R_THROW(Result_NspInvalidHeader);
        case Status::Ok: break;
    }
    R_TRY(pbox->ShouldExitResult());
    // Every file is flushed before rename. Request a filesystem commit as
    // well on devices that implement it for removable media.
    if (R_FAILED(fsdevCommitDevice("sdmc"))) log_write("[Shop] SD commit unavailable after Zelda install\n");
    pbox->NewTransfer("Zelda - HOME");
    return yati::InstallFromCollections(pbox, &prefix, entries, config);
}

} // namespace sphaira::oot
