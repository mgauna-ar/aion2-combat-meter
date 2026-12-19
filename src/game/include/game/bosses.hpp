#pragma once

#include <cstdint>

namespace aion2::game {

/// Whether a dungeon's record lists `npc_code` among its bosses
/// (src/game/data/bosses.tsv, from questlog.gg's dungeon records). No packet says
/// which monster is a boss; each tier's bosses have codes of their own.
[[nodiscard]] bool is_listed_boss(uint32_t npc_code) noexcept;

/// Whether `map_id`'s bosses are listed: on such a map a monster not on the list is
/// no boss, whatever its HP (Cradle of Nihility's trash reaches 1.71M). Every party
/// dungeon's and raid's tier is; the Awakening, matched, seal and Ascension tiers,
/// the open world, and a dungeon a patch added before the table caught up are not.
[[nodiscard]] bool map_lists_bosses(uint32_t map_id) noexcept;

} // namespace aion2::game
