#include "game/abyss_ranks.hpp"

#include "protocol/identity.hpp"

#include <array>

namespace aion2::game {

namespace {

/// The season's ranks, highest first, as wikily.gg lists them for Season 1. The
/// captures' records read 1 to 19, the higher ranks with the more combat power.
constexpr std::array<std::string_view, proto::kMaxAbyssRank> kRanks{
    "Supreme Commander",
    "Commander",
    "Marshal",
    "General",
    "5-Star Officer",
    "4-Star Officer",
    "3-Star Officer",
    "2-Star Officer",
    "1-Star Officer",
    "First-Class Soldier",
    "Second-Class Soldier",
    "Third-Class Soldier",
    "Fourth-Class Soldier",
    "Fifth-Class Soldier",
    "Sixth-Class Soldier",
    "Seventh-Class Soldier",
    "Eighth-Class Soldier",
    "Ninth-Class Soldier",
    "Trainee",
};

} // namespace

std::string_view abyss_rank_name(uint8_t rank) noexcept {
    if (rank == 0 || rank > kRanks.size()) return {};
    return kRanks[rank - 1];
}

} // namespace aion2::game
