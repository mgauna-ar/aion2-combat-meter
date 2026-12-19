#include "game/bosses.hpp"

#include <algorithm>
#include <iterator>

namespace aion2::game {

namespace {

struct BossRow {
    uint32_t code;
    uint32_t map_id;
};

constexpr BossRow kBosses[] = {
#include "boss_table.inc"
};

} // namespace

bool is_listed_boss(uint32_t npc_code) noexcept {
    const auto* it = std::lower_bound(std::begin(kBosses), std::end(kBosses), npc_code,
                                      [](const BossRow& row, uint32_t code) { return row.code < code; });
    return it != std::end(kBosses) && it->code == npc_code;
}

bool map_lists_bosses(uint32_t map_id) noexcept {
    // A few hundred rows, and asked about once per fight summary.
    return map_id != 0 && std::any_of(std::begin(kBosses), std::end(kBosses),
                                      [map_id](const BossRow& row) { return row.map_id == map_id; });
}

} // namespace aion2::game
