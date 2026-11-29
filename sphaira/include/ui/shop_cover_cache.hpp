// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <string_view>

namespace sphaira::ui::menu::ownfoil {

struct ShopCardTexture;

class RecentShopCovers {
public:
    static constexpr std::size_t Capacity = 48;
    using Texture = std::shared_ptr<ShopCardTexture>;

    auto Find(std::string_view id, std::string_view url, bool local) -> Texture {
        const auto hit = FindEntry(id, url, local);
        if (hit == m_entries.end()) return {};
        m_entries.splice(m_entries.begin(), m_entries, hit);
        return hit->texture;
    }

    void Remember(std::uint64_t generation, std::string_view id, std::string_view url, bool local, const Texture& texture) {
        if (generation != m_generation || !texture) return;
        const auto hit = FindEntry(id, url, local);
        if (hit != m_entries.end()) {
            hit->texture = texture;
            m_entries.splice(m_entries.begin(), m_entries, hit);
            return;
        }
        m_entries.push_front({std::string{id}, std::string{url}, local, texture});
        if (m_entries.size() > Capacity) m_entries.pop_back();
    }

    void Clear() {
        ++m_generation;
        m_entries.clear();
    }

    auto Generation() const -> std::uint64_t { return m_generation; }

private:
    struct Entry {
        std::string id, url;
        bool local{};
        Texture texture;
    };

    auto FindEntry(std::string_view id, std::string_view url, bool local) -> std::list<Entry>::iterator {
        return std::find_if(m_entries.begin(), m_entries.end(), [&](const Entry& entry) {
            return entry.id == id && entry.url == url && entry.local == local;
        });
    }

    std::list<Entry> m_entries;
    std::uint64_t m_generation{};
};

} // namespace sphaira::ui::menu::ownfoil
