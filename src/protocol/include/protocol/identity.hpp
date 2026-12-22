#pragma once

#include "protocol/byte_reader.hpp"
#include "protocol/events.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace aion2::proto {

/// Longest character name, in code points.
inline constexpr size_t kMaxNameChars = 16;
/// Shortest name believed when one is found by scanning rather than read where a
/// known layout puts it: one letter is too easily two bytes of something else.
inline constexpr size_t kMinFoundNameChars = 2;

/// Whether `utf8` is a character name: 1 to 16 letters or digits with at least one
/// letter. Any non-ASCII code point counts as a letter (accented Latin, Hangul,
/// Han). A name starting with '$' is a tutorial placeholder, not a player's.
[[nodiscard]] bool is_character_name(std::string_view utf8) noexcept;

/// The code points in `utf8` if it is a character name, else 0.
[[nodiscard]] size_t character_name_chars(std::string_view utf8) noexcept;

/// The identity record at `r`'s position: id varint, mask u32, flags u8 (bit 0:
/// has a name), name length u8, the name, server u16, class u32. With no name only
/// the id, mask and flags are read. The local player's own record (33 36, `own`)
/// has a u16 of unknown meaning between the name and the server: the same 1406 in
/// all three of the second capture's, whose server was 9 where the name turned up
/// elsewhere. The Abyss side (Identity::side) is looked at after the class, and
/// `r` is left there. nullopt when the record does not parse or the name is not
/// one.
[[nodiscard]] std::optional<Identity> read_identity_record(ByteReader& r, bool own = false);

/// The most combat power believed: the highest seen was 210,515.
inline constexpr uint32_t kMaxCombatPower = 10'000'000;
/// The shortest 45 36 body whose end is read: the real ones run 1,162 bytes and up.
inline constexpr size_t kMinCombatPowerBody = 256;

/// The lowest Abyss rank, Trainee: ranks run from 1 (Supreme Commander) down to it,
/// the 19 of the season's list (game::abyss_rank_name).
inline constexpr uint8_t kMaxAbyssRank = 19;

/// What another player's whole record (45 36) ends with.
struct RecordTail {
    /// The figure the game and its character pages show; 0 for none.
    uint32_t combat_power{0};
    /// 1 to kMaxAbyssRank; 0 for none.
    uint8_t abyss_rank{0};
    /// A transformed player's transformation, as the instance number of its effect
    /// (BuffApplied::instance, a "Transform: Guardian Lord" one): the u32 their record
    /// carries between the rank and the figure. 0 for none, and where the end did
    /// not read.
    uint32_t transform_instance{0};
};

/// The end of another player's whole record (45 36): a u32 (the tag), a title and
/// their Abyss rank (u32 each), their combat power (u32), then five 00 bytes, and at
/// times a byte more. A transformed player's has their transformation's effect
/// instance (u32) between the rank and the figure. The opponent's figure in the
/// arena capture read 134,667, the one their character page gave. Found from the tag, and from the end where that is
/// missing (AGENTS.md, Protocol, Identity). The combat power is 0 when the body is
/// too short, holds no such figure, or reads above kMaxCombatPower; the rank is 0
/// where the end carries no title (a new character's, or one read from the end), or
/// reads outside 1 to kMaxAbyssRank.
[[nodiscard]] RecordTail read_record_tail(std::span<const uint8_t> body) noexcept;

/// read_record_tail's combat power alone.
[[nodiscard]] uint32_t read_combat_power(std::span<const uint8_t> body) noexcept;

/// The highest level and item level believed: the captures' were 45 and 3,326.
inline constexpr uint8_t kMaxLevel = 99;
inline constexpr uint32_t kMaxItemLevel = 9'999;

/// A player's level and item level, as their record gives them.
struct Levels {
    /// 1 to kMaxLevel; 0 for none.
    uint8_t level{0};
    /// What their character page calls the item level, and others the gear score:
    /// up to kMaxItemLevel; 0 for none.
    uint32_t item_level{0};
};

/// The level and item level in another player's whole record (45 36), some 400
/// bytes from its end: after a list of stats (a count, then a u16 key and an i32
/// value each), whose last is key 551 (-3000 in every record seen), come the level
/// (u64) and the item level (u32). Found from that key: the one place in the
/// record's last 512 bytes where key 551 is followed by a level and an item level
/// within bounds. Both 0 when there is none, or more than one. The arena opponent's
/// read 2,700, their character page's figure.
[[nodiscard]] Levels read_levels(std::span<const uint8_t> body) noexcept;

/// The most ranking points believed: the captures' highest was 2,562,734.
inline constexpr uint64_t kMaxRankingPoints = 1'000'000'000;

/// The local player's ranking points, in their own record (33 36): the u64 after
/// the one tag (the f4 cb 1f that ends another player's record) in it, 150 to 303
/// bytes from its end in the captures: the player's own map pins follow it, so how
/// far is up to them. It matched the 73 e2 sent before it. 0 when there is no such
/// tag, or more than one, or the figure reads above kMaxRankingPoints.
[[nodiscard]] uint64_t read_ranking_points(std::span<const uint8_t> body) noexcept;

/// The most a legion's name is believed to hold, in code points: the captures'
/// longest held 12.
inline constexpr size_t kMaxLegionChars = 24;

/// Whether `utf8` is a legion's name: 1 to kMaxLegionChars code points of valid
/// UTF-8, none of them a control character. Looser than a character's name: what a
/// legion's may hold beyond letters and digits is not known.
[[nodiscard]] bool is_legion_name(std::string_view utf8) noexcept;

/// The effects running on a player, as their record (33 36, 45 36) lists them, each
/// a BuffApplied on `target` marked `listed`: a count, then per entry the kind (0x10
/// to 0x13), the instance (varint), the effect (u32), its whole duration and its end
/// (u64 each, as in 2a 38), the caster (varint, with kind bit 0), the level (u8), the
/// applying skill (u32, with kind bit 1), and a position, sometimes after one byte
/// more. Searched for from `from`, since what comes before it is not read; empty
/// when none is found.
[[nodiscard]] std::vector<BuffApplied> read_listed_effects(std::span<const uint8_t> body, size_t from,
                                                           EntityId target);

/**
 * @brief Identity records embedded in a packet the parser does not otherwise read.
 *
 * Names arrive mostly on loading screens, inside packets whose layout is not
 * known. Bytes that merely look like a record are common in a large body, so a
 * match must also carry a server id from `known_servers`, the servers already
 * seen in real identity packets, and a name of at least two characters.
 */
[[nodiscard]] std::vector<Identity> scan_identities(std::span<const uint8_t> bytes,
                                                    std::span<const uint16_t> known_servers);

} // namespace aion2::proto
