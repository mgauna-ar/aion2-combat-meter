#pragma once

#include <cstdint>
#include <string_view>

namespace aion2::game {

/// The name of an Abyss rank (proto::Identity::abyss_rank), from 1, "Supreme
/// Commander", down to 19, "Trainee", as the season's list names them (wikily.gg,
/// Season 1): 1 to 4 the commanders and generals, 5 to 9 the officers (5-Star to
/// 1-Star), 10 to 18 the soldiers (First- to Ninth-Class), 19 the trainees. "" for
/// 0 and any other number.
[[nodiscard]] std::string_view abyss_rank_name(uint8_t rank) noexcept;

} // namespace aion2::game
