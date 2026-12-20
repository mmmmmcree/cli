#pragma once

#include <algorithm>
#include <cstddef>
#include <memory_resource>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace lcf::cli::details {

inline std::size_t compute_edit_distance(std::string_view lhs, std::string_view rhs, std::pmr::vector<std::size_t> & row)
{
    if (lhs.size() < rhs.size()) { std::swap(lhs, rhs); }

    row.resize(rhs.size() + 1u);
    std::iota(row.begin(), row.end(), std::size_t {0});

    for (std::size_t i = 0u; i < lhs.size(); ++i) {
        std::size_t prev_diag = row[0];
        row[0] = i + 1u;
        for (std::size_t char_index = 0u; char_index < rhs.size(); ++char_index) {
            const std::size_t saved = row[char_index + 1u];
            std::size_t cost = 0u;
            if (lhs[i] != rhs[char_index]) { cost = 1u; }
            row[char_index + 1u] = std::min({saved + 1u, row[char_index] + 1u, prev_diag + cost});
            prev_diag = saved;
        }
    }
    return row.back();
}

inline std::optional<std::string_view> find_closest_match(
    std::string_view query,
    std::span<const std::string_view> candidates,
    std::pmr::memory_resource & scratch)
{
    if (query.empty() or candidates.empty()) { return std::nullopt; }
    std::size_t max_distance = 1u;
    if (query.size() > 3u) { ++max_distance; }
    if (query.size() > 7u) { ++max_distance; }

    std::pmr::vector<std::size_t> dp_row {&scratch};
    std::optional<std::string_view> best {};
    std::size_t best_distance = max_distance + 1u;

    for (const std::string_view candidate : candidates) {
        const std::size_t distance = compute_edit_distance(query, candidate, dp_row);
        const std::size_t limit = std::min(max_distance, std::max(query.size(), candidate.size()) - 1u);
        if (distance <= limit and distance < best_distance) {
            best_distance = distance;
            best = candidate;
        }
    }
    return best;
}

} // namespace lcf::cli::details
