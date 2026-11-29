// SPDX-License-Identifier: GPL-3.0-or-later
#include "utils/ownfoil_browse.hpp"
#include "utils/ownfoil_catalog.hpp"
#include "utils/ownfoil_profile.hpp"
#include "utils/ownfoil_query.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_map>

namespace sphaira::utils {

bool fail_worker_start{};

class Async {
public:
    explicit Async(std::function<void()>&& callback) {
        if (!fail_worker_start) m_worker = std::thread(std::move(callback));
    }
    ~Async() { WaitForExit(); }
    bool IsRunning() const { return m_worker.joinable(); }
    void WaitForExit() { if (m_worker.joinable()) m_worker.join(); }

private:
    std::thread m_worker;
};

} // namespace sphaira::utils

namespace sphaira::ownfoil::api {
using s64 = std::int64_t;
using sphaira::ownfoil::Backend;
using sphaira::ownfoil::Config;

struct ShopImage {
    std::string url{};
    bool local{};
};

struct ShopApp {
    std::string app_id, platform, name;
    bool platform_learned{};
    std::string title_id{}, artwork_id{}, publisher{};
    ShopImage icon{}, banner{};
};

std::vector<ShopApp> catalog;
std::vector<Category> requests;
std::vector<index::File> directory_metadata;
std::vector<index::Artwork> public_catalog;
std::vector<std::pair<s64, size_t>> indexed_pages;
std::atomic_size_t directory_requests{};
std::atomic_bool directory_interrupted{};
std::mutex directory_mutex;
std::condition_variable_any directory_gate;
std::function<bool()> second_identity_page;
bool hold_directory{}, directory_entered{}, release_directory{};
bool incomplete_response{};
bool stale_card_platform{};
bool fail_next_favorites{};

void log_write(const char* format, long long page, size_t count) {
    assert(std::string_view(format) == "[OWNFOIL] showing indexed page %lld (%zu games)\n");
    indexed_pages.emplace_back(page, count);
}

void log_write(const char* format) {
    assert(std::string_view(format) == "[OWNFOIL] reading directory names alongside catalog pages\n"
        || std::string_view(format) == "[OWNFOIL] directory names worker finished\n");
}

// The transport helper is outside this host fixture. This mock distinguishes
// the exact allowed origin from the other endpoints passed by the caller.
bool IsSameOrigin(const std::string& base, const std::string& target) {
    return base == target;
}

bool IsSafeAddress(const std::string& url) {
    return url.starts_with("http://") || url.starts_with("https://");
}

bool FetchNativePage(const std::string& server, const Config&, std::stop_token, const CatalogQuery& query,
    std::vector<ShopApp>& rows, s64& total, std::string&, bool identities_only = false) {
    requests.push_back(query.category);
    if (query.category == Category::Favorites) {
        if (fail_next_favorites) {
            fail_next_favorites = false;
            return false;
        }
        // A server is free to reorder an IN query. The client must restore the display order.
        for (auto id = query.app_ids.rbegin(); id != query.app_ids.rend(); ++id) {
            for (const auto& game : catalog) {
                if (game.app_id != *id) continue;
                auto row = game;
                if (stale_card_platform) row.platform = "Nintendo Switch";
                rows.push_back(std::move(row));
            }
        }
        total = static_cast<s64>(rows.size());
        return true;
    }
    // Ownfoil's server-side search uses SQLite LIKE, which does not fold accents.
    // The Switch should request the complete identity list without a search term.
    assert(query.category == Category::All && query.search.empty());
    assert(identities_only);
    if (query.page == 2 && second_identity_page && !second_identity_page()) return false;
    total = static_cast<s64>(catalog.size());
    if (incomplete_response) return true;
    const auto first = (query.page - 1) * query.page_size;
    for (auto i = first; i < std::min(first + query.page_size, total); ++i) {
        auto row = catalog[i];
        if (const auto platform = sphaira::ownfoil::index::NeroMagicPlatform(server, row.app_id, row.name); !platform.empty()) {
            row.platform = platform;
        }
        rows.push_back(std::move(row));
    }
    return true;
}

auto FetchNativeDirectoryMetadata(const std::string&, const Config&, std::stop_token token) -> std::vector<index::File> {
    ++directory_requests;
    if (hold_directory) {
        std::unique_lock lock(directory_mutex);
        directory_entered = true;
        directory_gate.notify_all();
        if (!directory_gate.wait(lock, token, [] { return release_directory; })) {
            directory_interrupted = true;
            return {};
        }
    }
    return directory_metadata;
}

auto FetchPublicCatalogRecords(const std::string&, const std::string&, std::stop_token,
    std::vector<index::Artwork>& out) -> bool {
    // A search page may contain similar games or records from other shops.
    out = public_catalog;
    return true;
}

#include "production_native_groups.inc"

} // namespace sphaira::ownfoil::api

int main() {
    using namespace sphaira::ownfoil::api;
    for (int i = 0; i < 450; ++i)
        catalog.push_back({std::to_string(i), i % 17 == 0 ? "NES" : "Nintendo Switch", "Mario"});
    catalog.push_back({"0557200006110000", "", "Mario"});
    // The anchors do not match the search. They occur only in the full library.
    catalog.push_back({"0557200000010000", "", "1942"});
    catalog.push_back({"0557200003870000", "", "Linus Spacehead's Cosmic Crusade"});

    CatalogQuery query;
    query.category = Category::All;
    query.platform = "NES";
    query.page_size = 10;
    Config config;
    config.user = "user";
    std::vector<ShopApp> rows;
    std::string error;
    s64 total{};
    const auto fetch = [&] {
        rows.clear();
        requests.clear();
        return FetchScopedNativePage("mock://test-shop/", config, {}, query, rows, total, error);
    };
    assert(fetch() && total == 30 && rows.size() == 10 && requests.size() == 2);
    query.category = Category::Search;
    query.search = "mario";
    assert(fetch() && total == 28 && rows.front().app_id == "0" && requests.size() == 1);
    query.page = 2;
    assert(fetch() && rows.size() == 10 && rows.front().app_id == "170" && requests.size() == 1);
    query.page = 3;
    assert(fetch() && rows.size() == 8 && rows.back().app_id == "0557200006110000" && rows.back().platform == "NES");
    query.page = 4;
    assert(fetch() && rows.empty() && requests.empty());
    query.page = 1;
    query.platform = "Nintendo Switch";
    assert(fetch() && total == 423 && rows.front().app_id == "1" && requests.size() == 1);
    query.platform = "__unknown__";
    assert(fetch() && total == 0 && rows.empty());

    // A different profile must never receive a cached list from the first account.
    config.user = "another";
    incomplete_response = true;
    assert(!fetch() && !error.empty());
    std::stop_source stopped;
    stopped.request_stop();
    requests.clear();
    assert(!FetchScopedNativePage("mock://test-shop/", config, stopped.get_token(), query, rows, total, error));
    assert(requests.empty());

    namespace index = sphaira::ownfoil::index;
    constexpr auto nero = "https://neromagic.switchip.es/";
    for (const auto& [id, platform] : {
        std::pair{"0510300000010000", "PSP"}, {"0510000000050000", "PSP"}, {"0510700000010000", "PlayStation"},
        {"0510700002D20739", "PlayStation"},
        {"0510800006870000", "Nintendo 3DS / 2DS"}, {"0527500000010000", "Nintendo DS"},
        {"0557200000010000", "NES"}, {"0585200002740000", "Super Nintendo"}, {"0512200000010000", "Nintendo 64"},
        {"0515800000010000", "Game Boy Advance"}, {"0557400000010000", "Game Boy"}, {"0526900000010000", "Game Boy Color"},
        {"0562500000010000", "Mega Drive"}, {"0559800000010000", "Neo Geo"}, {"0574800000030000", "Sega 32X"},
        {"0591900000030000", "Atari 7800"}, {"0592000000050000", "PC Engine"}, {"0592100000300000", "Atari Jaguar"}}) {
        assert(index::NeroMagicPlatform(nero, id, "Title") == platform);
        assert(index::NeroMagicPlatform("https://another-shop.example/", id, "Title").empty());
    }
    assert(index::NeroMagicPlatform(nero, "0100393010E58000", "ACA NEOGEO METAL SLUG") == "Neo Geo");
    assert(index::NeroMagicPlatform(nero, "0100C34019218000", "Arcade Archives BARADUKE") == "Arcade");
    assert(index::NeroMagicPlatform(nero, "0100C34019218000", "Johnny Turbo’s Arcade: Caveman Ninja") == "Arcade");
    assert(index::NeroMagicPlatform(nero, "0100C34019218000", "Arcade Paradise").empty());
    assert(index::NeroMagicPlatform(nero, "05598000ZZZZ0000", "Unknown").empty());
    assert(index::Platform("N2DS") == "Nintendo 3DS / 2DS");

    // Keep the full shelf across identity pages and maintain its classification
    // when a detailed card returns a conflicting name or platform.
    catalog.clear();
    incomplete_response = false;
    stale_card_platform = true;
    for (int i = 1; i <= 1003; ++i) {
        char id[17]{};
        std::snprintf(id, sizeof(id), "05158000%04X0000", static_cast<unsigned>(i));
        catalog.push_back({id, "Nintendo Switch", "Sample"});
    }
    catalog.push_back({"0559800000010000", "", "A Neo Geo title"});
    catalog.push_back({"0100000000001000", "Nintendo Switch", "Pok\u00e9mon Norte"});
    catalog.push_back({"0100000000002000", "Nintendo Switch", "Pokemon Sur"});
    catalog.push_back({"0100000000003000", "Nintendo Switch", "Pok\u00e9mon Este"});
    catalog.push_back({"0527500000010000", "", "Pok\u00e9mon Retro"});
    config.user = "nero";
    const auto fetch_nero = [&] {
        rows.clear();
        requests.clear();
        return FetchScopedNativePage(nero, config, {}, query, rows, total, error);
    };
    // Open search with a cold cache. All matches lie beyond the first identity page.
    query.category = Category::Search;
    query.search = "pokemon";
    query.page = 1;
    query.page_size = 2;
    query.platform = "Nintendo Switch";
    assert((fetch_nero() && requests == std::vector{Category::All, Category::All, Category::Favorites}));
    assert(total == 3 && rows.size() == 2 && rows.front().app_id == "0100000000001000");
    assert(rows.back().app_id == "0100000000002000" && rows.back().platform == "Nintendo Switch");

    query.search = "POK\u00c9MON";
    assert(fetch_nero() && total == 3 && rows.size() == 2 && rows.back().app_id == "0100000000002000");
    assert(requests == std::vector{Category::Favorites});
    query.page = 2;
    assert(fetch_nero() && total == 3 && rows.size() == 1 && rows.front().app_id == "0100000000003000");
    assert(requests == std::vector{Category::Favorites});
    query.platform.clear();
    assert(fetch_nero() && total == 4 && rows.size() == 2 && rows.back().platform == "Nintendo DS");

    query.page = 1;
    query.platform = "Nintendo DS";
    assert(fetch_nero() && total == 1 && rows.size() == 1 && rows.front().app_id == "0527500000010000");
    assert(rows.front().platform == "Nintendo DS" && requests == std::vector{Category::Favorites});
    query.search = "0100000000002000";
    query.platform.clear();
    assert(fetch_nero() && total == 1 && rows.size() == 1 && rows.front().app_id == "0100000000002000");

    query.category = Category::All;
    query.search.clear();
    query.page_size = 10;
    query.page = 101;
    query.platform = "Game Boy Advance";
    assert(fetch_nero() && total == 1003 && rows.size() == 3 && requests.empty());
    assert(rows.front().app_id == "0515800003E90000" && rows.front().platform == "Game Boy Advance");
    assert(indexed_pages.back().first == 101 && indexed_pages.back().second == 3);
    query.page = 1;
    query.platform = "Neo Geo";
    assert(fetch_nero() && total == 1 && rows.size() == 1 && rows.front().platform == "Neo Geo" && requests.empty());
    query.category = Category::Search;
    query.search = "Sample";
    query.platform = "Game Boy Advance";
    assert(fetch_nero() && total == 1003 && rows.size() == 10 && rows.front().platform == "Game Boy Advance");

    catalog = {{"0100C34019218000", "Nintendo Switch", "Arcade Archives BARADUKE", true},
        {"0585200000010000", "", "3x3 Eyes - Juuma Houkan"},
        {"0585200000030000", "", "7th Saga Redux, The"},
        {"0585200000050000", "", "A game in the same Super Nintendo collection"},
        {"0559800000010000", "", "2020 Super Baseball"},
        {"0559800000030000", "", "3 Count Bout"},
        {"0515800000010000", "", "007 - Everything or Nothing"},
        {"0515800000030000", "", "Unrelated game with a reused forwarder ID"}};
    config.user = "mirror";
    query.category = Category::All;
    query.search.clear();
    query.platform = "Nintendo Switch";
    assert(fetch() && rows.empty() && requests.size() == 1);
    query.platform = "Neo Geo";
    assert(fetch() && total == 2 && rows.size() == 2 && requests.size() == 1);
    query.platform = "Game Boy Advance";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());
    query.platform = "__unknown__";
    assert(fetch() && total == 2 && rows.size() == 2 && requests.size() == 1);
    query.category = Category::Search;
    query.search = "game in the same";
    query.platform = "Super Nintendo";
    assert(fetch() && total == 1 && rows.size() == 1 && rows.front().app_id == catalog[3].app_id);
    assert(requests == std::vector{Category::Favorites});
    query.category = Category::All;
    query.search.clear();
    assert(fetch() && total == 3 && rows.size() == 3 && requests.size() == 1);
    query.platform = "Arcade";
    assert(fetch() && total == 1 && rows.size() == 1 && rows.front().platform == "Arcade");

    // A mirror may expose a title's real name in the client listing while
    // GraphQL returns a placeholder. Match the same owned game by exact ID.
    catalog = {{"0585200000010000", "", "Unrecognized"},
        {"0585200000030000", "", "Unrecognized"},
        {"0585200000050000", "", "Unrecognized"},
        {"0100000000001000", "Nintendo Switch", "A named Switch game"}};
    const auto metadata_file = [](std::string id, std::string name) {
        index::File file;
        file.id = std::move(id);
        file.name = std::move(name);
        file.kind = index::Kind::Base;
        return file;
    };
    directory_metadata = {metadata_file(catalog[0].app_id, "3x3 Eyes - Juuma Houkan"),
        metadata_file(catalog[1].app_id, "7th Saga Redux, The"),
        metadata_file(catalog[2].app_id, "Pok\u00e9mon Retro"),
        metadata_file(catalog[3].app_id, "Different name for the Switch game"),
        metadata_file("0585200000070000", "Pok\u00e9mon outside the authorized list")};
    config.user = "mirror-with-placeholder-names";
    directory_requests = 0;
    query.category = Category::Search;
    query.platform = "Super Nintendo";
    query.search = "pokemon";
    assert(fetch() && total == 1 && rows.size() == 1 && rows.front().app_id == catalog[2].app_id);
    assert(rows.front().platform == "Super Nintendo" && rows.front().name == "Pok\u00e9mon Retro" && directory_requests == 1);
    query.platform.clear();
    assert(fetch() && total == 1 && rows.size() == 1 && directory_requests == 1);
    query.search = "Unrecognized";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());
    query.search = "different name";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());

    // A public name can find a localized game which the authenticated shop
    // lists under a different language. The exact native app remains the card.
    constexpr auto japanese_title = "\u546a\u8853\u5efb\u6226 \u6226\u83ef\u53cc\u4e71";
    constexpr auto english_title = "Jujutsu Kaisen Cursed Clash";
    constexpr auto artbook = "Jujutsu Kaisen Cursed Clash - Digital Artbook & Soundtrack";
    catalog = {{"0100D8301C23A000", "Nintendo Switch", artbook},
        {"01002FC012548000", "Nintendo Switch", japanese_title},
        {"0510800000010000", "Nintendo 3DS / 2DS", "Another title"}};
    const auto public_title = [](std::string id, std::string name, index::Kind kind = index::Kind::Base,
        std::string parent = {}) {
        index::Artwork record;
        record.id = std::move(id);
        record.name = std::move(name);
        record.kind = kind;
        record.title_id = parent.empty() ? record.id : std::move(parent);
        return record;
    };
    public_catalog = {public_title("01002FC012548000", english_title),
        public_title("01002FC012548000", english_title),
        public_title("010085401A454000", english_title),
        public_title("0100D8301C23A000", artbook),
        public_title("01002FC012549001", "Alternate DLC only", index::Kind::Dlc, "01002FC012548000"),
        public_title("01002FC012548000", "Mislabelled DLC decoy", index::Kind::Dlc),
        public_title("0510800000010000", "Alternate handheld title")};
    config.user = "localized-titles";
    directory_metadata.clear();
    stale_card_platform = false;
    query.platform = "Nintendo Switch";
    query.page = 1;
    query.page_size = 1;
    query.search = "jUjUtSu kAiSeN CuRsEd ClAsH";
    assert(fetch() && total == 2 && rows.size() == 1 && rows.front().app_id == catalog[0].app_id);
    assert(rows.front().name == artbook);
    query.page = 2;
    assert(fetch() && total == 2 && rows.size() == 1 && rows.front().app_id == catalog[1].app_id);
    assert(rows.front().name == english_title && rows.front().platform == "Nintendo Switch");
    query.page = 1;
    query.search = japanese_title;
    assert(fetch() && total == 1 && rows.size() == 1 && rows.front().app_id == catalog[1].app_id);
    assert(rows.front().name == japanese_title);

    query.search = "alternate dlc only";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());
    query.search = "mislabelled dlc";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());
    query.search = "alternate handheld";
    assert(fetch() && total == 0 && rows.empty() && requests.empty());
    query.platform = "Nintendo 3DS / 2DS";
    assert(fetch() && total == 1 && rows.size() == 1 && rows.front().app_id == catalog[2].app_id);
    assert(rows.front().name == "Alternate handheld title");

    constexpr auto foil = "https://foil.magica.synology.me/";
    constexpr auto tienda = "https://tienda.magica.synology.me/";
    CatalogQuery first_page;
    first_page.platform = "Nintendo Switch";
    first_page.page_size = 1;
    Config foil_config;
    foil_config.user = "foil-account";
    g_native_library = {};
    g_foil_native_library = {};
    assert(UsesNativeFoilCatalog(foil, foil_config));
    assert(!UsesNativeFoilCatalog(tienda, foil_config));
    assert(!UsesNativeFoilCatalog("http://foil.magica.synology.me/", foil_config));
    assert(!UsesNativeFoilCatalog("https://foil.magica.synology.me.other.invalid/", foil_config));
    foil_config.backend = Backend::LegacyHtml;
    assert(!UsesNativeCatalogCards(foil, foil_config));
    foil_config.backend = Backend::Native;
    assert(UsesNativeCatalogCards("http://192.168.1.9:8465/", foil_config));
    assert(!UsesNativeCatalogCards("file:///catalog", foil_config));
    foil_config.json_index = true;
    assert(!UsesNativeFoilCatalog(foil, foil_config));
    foil_config.json_index = false;
    foil_config.direct_catalog = "catalog.json";
    assert(!UsesNativeFoilCatalog(foil, foil_config));
    foil_config.direct_catalog.clear();

    catalog = {{"0100000000001000", "Nintendo Switch", "First Switch game"},
        {"0100000000002000", "Nintendo Switch", "Second Switch game"},
        {"0585200000050000", "", "Unrecognized"},
        {"0585200000010000", "", "Unrecognized"},
        {"0585200000030000", "", "Unrecognized"},
        {"unknown ID", "Nintendo Switch", "Invalid ID"}};
    catalog[0].publisher = "Known publisher";
    catalog[0].icon = {"https://foil.magica.synology.me/icons/first", true};
    catalog[0].banner = {"https://images.example.invalid/first", false};
    for (int i = 1; i <= 997; ++i) {
        char id[17]{};
        std::snprintf(id, sizeof(id), "01001234%04X0000", static_cast<unsigned>(i));
        catalog.push_back({id, "Nintendo Switch", "Switch game"});
    }
    catalog.push_back({"0527500000010000", "Nintendo DS", "DS game from the last batch"});
    directory_metadata = {metadata_file(catalog[2].app_id, "Pok\u00e9mon Retro"),
        metadata_file(catalog[3].app_id, "3x3 Eyes - Juuma Houkan"),
        metadata_file(catalog[4].app_id, "7th Saga Redux, The"),
        metadata_file("0585200000070000", "Pok\u00e9mon outside the authorized list")};

    const auto wait_for_directory = [] {
        std::unique_lock lock(directory_mutex);
        assert(directory_gate.wait_for(lock, std::chrono::seconds(3), [] { return directory_entered; }));
    };
    const auto allow_directory = [] {
        std::scoped_lock lock(directory_mutex);
        release_directory = true;
        directory_gate.notify_all();
    };

    // The directory lookup arrives while identity page two is still pending.
    // Neither the first page nor the platform map is published until both finish.
    directory_requests = 0;
    hold_directory = true;
    second_identity_page = [&] {
        wait_for_directory();
        assert(!g_foil_native_library.groups);
        allow_directory();
        return true;
    };
    rows.clear();
    requests.clear();
    assert(FetchScopedNativePage(foil, foil_config, {}, first_page, rows, total, error));
    assert(directory_requests == 1 && total == 999 && rows.size() == 1);
    assert((requests == std::vector{Category::All, Category::All}));
    assert(rows.front().title_id == catalog[0].app_id && rows.front().artwork_id == catalog[0].app_id);
    assert(rows.front().publisher == catalog[0].publisher);
    assert(rows.front().icon.url == catalog[0].icon.url && rows.front().icon.local);
    assert(rows.front().banner.url == catalog[0].banner.url && !rows.front().banner.local);
    const auto parked_foil = g_foil_native_library.groups;
    assert(parked_foil->platforms.contains("Super Nintendo"));
    assert(parked_foil->platforms.contains("Nintendo DS"));

    hold_directory = false;
    second_identity_page = {};
    auto second_page = first_page;
    second_page.page = 2;
    rows.clear();
    assert(FetchScopedNativePage(foil, foil_config, {}, second_page, rows, total, error));
    assert(requests.size() == 2 && total == 999 && rows.size() == 1 && rows.front().app_id == catalog[1].app_id);
    auto retro_page = first_page;
    retro_page.platform = "Super Nintendo";
    rows.clear();
    assert(FetchScopedNativePage(foil, foil_config, {}, retro_page, rows, total, error));
    assert(requests.size() == 2 && total == 3 && rows.size() == 1 && rows.front().name == "Pok\u00e9mon Retro");

    auto retro_search = retro_page;
    retro_search.category = Category::Search;
    retro_search.search = "pokemon";
    rows.clear();
    assert(FetchScopedNativePage(foil, foil_config, {}, retro_search, rows, total, error));
    assert(requests.size() == 3 && requests.back() == Category::Favorites && directory_requests == 1);
    assert(total == 1 && rows.size() == 1 && rows.front().app_id == catalog[2].app_id);
    fail_next_favorites = true;
    rows.clear();
    assert(!FetchScopedNativePage(foil, foil_config, {}, retro_search, rows, total, error));
    assert(!fail_next_favorites);

    // Tienda still performs names discovery sequentially and still pages locally.
    directory_requests = 0;
    second_identity_page = [] {
        assert(directory_requests == 0);
        return true;
    };
    requests.clear();
    rows.clear();
    assert(FetchScopedNativePage(tienda, config, {}, first_page, rows, total, error));
    rows.clear();
    assert(FetchScopedNativePage(tienda, config, {}, second_page, rows, total, error));
    assert(directory_requests == 1 && (requests == std::vector{Category::All, Category::All}));
    assert(total == 999 && rows.size() == 1 && rows.front().app_id == catalog[1].app_id);
    assert(g_foil_native_library.groups == parked_foil);

    directory_requests = 0;
    requests.clear();
    auto legacy_config = config;
    legacy_config.legacy_html = true;
    rows.clear();
    assert(FetchScopedNativePage(tienda, legacy_config, {}, first_page, rows, total, error));
    assert(directory_requests == 1 && (requests == std::vector{Category::All, Category::All, Category::Favorites}));

    // Failure to launch the worker still runs the normal authenticated lookup.
    const auto foil_account = foil_config;
    foil_config.user = "foil-fallback";
    directory_requests = 0;
    sphaira::utils::fail_worker_start = true;
    rows.clear();
    assert(FetchScopedNativePage(foil, foil_config, {}, retro_page, rows, total, error));
    assert(directory_requests == 1 && total == 3 && rows.size() == 1);
    sphaira::utils::fail_worker_start = false;
    const auto completed_foil = g_foil_native_library.groups;

    // An aborted or failed second page cancels the child and leaves the
    // previously completed snapshot intact.
    hold_directory = true;
    for (const bool cancel_parent : {false, true}) {
        release_directory = false;
        directory_entered = false;
        directory_interrupted = false;
        directory_requests = 0;
        std::stop_source cancel;
        second_identity_page = [&] {
            wait_for_directory();
            if (cancel_parent) cancel.request_stop();
            return false;
        };
        rows.clear();
        assert(!FetchScopedNativePage(foil, foil_account, cancel.get_token(), first_page, rows, total, error));
        assert(directory_requests == 1 && directory_interrupted && rows.empty());
        assert(g_foil_native_library.groups == completed_foil);
    }

    // Parent cancellation must also interrupt a child already waiting at the end.
    release_directory = false;
    directory_entered = false;
    directory_interrupted = false;
    directory_requests = 0;
    std::stop_source cancel_collect;
    second_identity_page = [&] {
        wait_for_directory();
        cancel_collect.request_stop();
        return true;
    };
    rows.clear();
    assert(!FetchScopedNativePage(foil, foil_account, cancel_collect.get_token(), first_page, rows, total, error));
    assert(directory_requests == 1 && directory_interrupted && rows.empty());

    // A refresh can invalidate the build even before its account has a cache.
    release_directory = false;
    directory_entered = false;
    directory_requests = 0;
    second_identity_page = [&] {
        wait_for_directory();
        {
            std::scoped_lock lock(g_native_library_mutex);
            ++g_foil_native_generation;
        }
        allow_directory();
        return true;
    };
    error.clear();
    rows.clear();
    assert(!FetchScopedNativePage(foil, foil_account, {}, first_page, rows, total, error));
    assert(directory_requests == 1 && rows.empty() && !error.empty());
    assert(g_foil_native_library.Account(foil, foil_config));
}
