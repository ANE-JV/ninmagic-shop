#pragma once

#include <cstdint>
#include <string_view>

namespace sphaira::oot {
// Fixed allowlist for EVT189. Neither paths nor expected hashes come from the server.
inline constexpr std::uint64_t TitleId = 0x01003B3F305EA000ULL;
struct Entry {
    const char* path;
    std::uint64_t bytes;
    std::string_view sha256;
};
inline constexpr Entry Header{"PFS0", 256, "69e8a8ee21ceee4188903965b16e77d0f4921b00463bca13e142731b37a7327c"};
inline constexpr Entry Launcher[] = {
    {"bc0b3094fdceb87a47a02edb37f7df03.nca", 150528ULL, "bc0b3094fdceb87a47a02edb37f7df039cba63c5f383ac5ed577abc13b73accd"},
    {"e1f122c9d27891b28c3e9a415eab12ae.cnmt.nca", 4096ULL, "e1f122c9d27891b28c3e9a415eab12aee4c30015c47b025bd02c0199ee03e9f7"},
    {"955e7e81442df12b16c15a95fba4e8e3.nca", 1614848ULL, "955e7e81442df12b16c15a95fba4e8e3dbf91945c3abfc5f54c464ab7fb41ddf"},
};
inline constexpr Entry Data[] = {
    {"custom_shaders/0e0e0e0e0e0e0001.glsl", 1052ULL, "39884b57a3a2260d7e5adaa8200d3a9d1d3654add5a3840a7136a008c83bcf91"},
    {"custom_shaders/0e0e0e0e0e0e0002.glsl", 1222ULL, "e6b48a92ced7b749295584bd616071fd0f26ff29cb4c3d3f032a5fe169dfb143"},
    {"game.ini", 7097ULL, "c4e5f24dfee064a9863c2617f0f80234962d8b7462f0c5d9546c46d7c983195e"},
    {"hidden-mesh.txt", 441ULL, "a1cfc7d45e6e4bc9b83153b2a9184b48299fb465fbac2e29ed96869c5e11af8b"},
    {"maxregs.txt", 4558ULL, "bd5ff3c7abbed2000b82dd2daa1c7f8715e4c9adea82cf1c50deb43c108bfd1b"},
    {"movies.pack", 386987680ULL, "c87c2a70fc59149662a5399445bd0379454ed1177eabb2114392b4aa7344e4bd"},
    {"one-probe.txt", 707ULL, "7dccbdd2a5977f24275b07f12ada310e8a90a29afadb3dac6e22658255e8d3f9"},
    {"patches/10-nvn-bootstrap.ini", 611ULL, "6141068ffa364b2d2daf6997689d3d71b3fc04f7b06b183303ca2c80b639a5ae"},
    {"patches/20-no-virtual-mic.ini", 488ULL, "902fd69246e63fbd2d80a71ac7168e05587ade1c459f8ee853d536f02cddaaf7"},
    {"patches/30-thread-pools.ini", 1081ULL, "e47fae5b36c02f2a6838c15e27b5ab4ee25e8f4553f6d17253016b2ebed69d94"},
    {"patches/40-shadow-atlas.ini", 687ULL, "8f936729b2802b2326ebcb998ed52627ae8cd5843a9ec8b9e89583fc00f591fe"},
    {"patches/50-output-720p.ini", 1528ULL, "d0b94e2bba123d5cbbddb5b530d28ce6858ac6e560a49bf5189f7d749f65acc7"},
    {"patches/60-engine-buffers.ini", 862ULL, "a7c728943a4dfbdc1af479a3ee9cb2c1db6357c1e5d5189c0e451acb64948a86"},
    {"patches/70-environment-map.ini", 761ULL, "3a7f1449ed9c97e1c9bb2e5299d5447b7612d91e37256395d2ca10e1810b4cf0"},
    {"profile.ini", 18891ULL, "b57a297b504fa56a175e17cb6f94ed0af811e2f762f4259d49571f673dbe8ec8"},
    {"romfs.ini", 676ULL, "2ed204ba2fbf554ce3551f2e63faf375964586d902e1f0a2170f8cefbfa26793"},
    {"settings.ini", 385ULL, "71f9b13ed43e6c4ded68ebb01134e923215789cbe82e1ed975969a5c2ab75762"},
    {"shaders-warm.txt", 25653ULL, "50f44602bd1500269a3f5db870a602df115e90ec300355519e252a513b2f1f71"},
    {"shaders.fix.pack", 3052608ULL, "573629f332bcc98d5a757b0f3d9805092538f4493f6d8a9bd65406f8bec6ca4d"},
    {"shaders.pack", 1568276768ULL, "9d07cab109f7d77104bb4518b681b1e2ebdeca047a0a8bb436d7c6cf509709fe"},
    {"shaders.prekey", 843288ULL, "12d0c1aa6be375c469300c44b86515a1246640728d2f4dce8275f02671731b52"},
    {"shaders.uam.json", 58ULL, "326beecfefb6d3d8b5233b351a9f4aeefad439e4b4e513b2e90b903d6fef1442"},
    {"updates/131072/exefs/main", 81022676ULL, "cb94fceeb19df107352db99b4dce7d40ce9bd65704102e37d9d3322fd303c5af"},
    {"updates/131072/exefs/main.npdm", 1828ULL, "94c154d83cbaca00d092958cc2b3a0494d7308fe49de8cb33ece7e9e67303ea7"},
    {"updates/131072/exefs/rtld", 10524ULL, "219f25ef4a64a704e86dacfeb25d9e8977045f2145e629268b94baf34d5e0bbe"},
    {"updates/131072/exefs/sdk", 7833714ULL, "3ae3cd4cf340d72bdaba9e6f66016a74c1eae13737a5f7299375ed6654b9b1c5"},
    {"updates/131072/exefs/subsdk0", 533396ULL, "0d32c4bdbcfcfa1c4110c37eff18eaf70061a55090b7fedc741a2e37224065ba"},
    {"updates/131072/romfs.o2n-image/0", 4294901760ULL, "1265730b0829fecabef3ba6e479566809e19d6670d96be56b12d48cb0552edc6"},
    {"updates/131072/romfs.o2n-image/1", 4294901760ULL, "06dc2da070ebad9d295a7d059bd57298fd64ecee23d8519ed9dcd7e26af7af8d"},
    {"updates/131072/romfs.o2n-image/2", 4294901760ULL, "94396013c59f4cfddfa888551dbdb435ffc606b8248d7fcc83d17df03695d08b"},
    {"updates/131072/romfs.o2n-image/3", 4294901760ULL, "91a9c8e8efa87225d50622d5bb5d1315312d9b23ea174874a3efb94b1fba69b5"},
    {"updates/131072/romfs.o2n-image/4", 1605359796ULL, "b57b8c62fa9d9a7ac0465b04575fbc3e8c83034b60255878512d8d5b878ef64b"},
    {"xlate-host.json", 30ULL, "dc2b3c35d0c356a3645f5c93f5c7dd2edf6c0ced016753546c493ab731427511"},
};

constexpr auto Sum(const auto& entries) {
    std::uint64_t bytes{};
    for (const auto& entry : entries) bytes += entry.bytes;
    return bytes;
}
inline constexpr auto PrefixBytes = Header.bytes + Sum(Launcher);
inline constexpr auto DataBytes = Sum(Data);
inline constexpr auto BundleBytes = PrefixBytes + DataBytes;
static_assert(PrefixBytes == 1769728 && BundleBytes == 20835365834ULL);
} // namespace sphaira::oot
