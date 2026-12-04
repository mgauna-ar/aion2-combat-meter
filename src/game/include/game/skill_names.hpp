#pragma once

#include "game/classes.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace aion2::game {

/// The skill a code is a variant of: a class skill's code less its low four digits
/// (12240347 → 12240000), or less its low two in the class's common block, where
/// the weapon and Dodge are a hundred apart (12000101 → 12000100, Dodge). Other
/// codes are their own skill.
[[nodiscard]] uint32_t skill_base(uint32_t code) noexcept;

/// The code a breakdown files a hit under: the code itself when the table names it,
/// else its base skill. Variants of one skill share a row; one with its own name
/// (Dismiss: Earth Spirit) keeps it.
[[nodiscard]] uint32_t skill_key(uint32_t code) noexcept;

/// The skill's English name, from src/game/data/skills.tsv: the code's own row,
/// else its base skill's. Empty when neither is listed, such as a spirit's attacks.
[[nodiscard]] std::string_view skill_name(uint32_t code) noexcept;

/// The class a skill code belongs to: its first two digits, 11 Gladiator to 19
/// Brawler, for 8-digit codes. Unknown for every other code (items, system skills).
[[nodiscard]] AionClass class_of_skill(uint32_t code) noexcept;

/// The name, or "Skill <code>" for a code not in the table.
[[nodiscard]] std::string skill_label(uint32_t code);

/// The skill that names an effect (proto::BuffApplied): the skill that applied it,
/// when the record names one the table lists, else the skill its id points to (the
/// id over ten). 0 for neither: monster, item and system effects.
[[nodiscard]] uint32_t effect_skill(uint32_t buff_id, uint32_t source_skill = 0) noexcept;

/// What puts an effect on, as src/game/data/effects.tsv says; for an effect it does
/// not list, Skill when a skill names it (effect_skill), else Unknown.
enum class EffectKind : uint8_t {
    Unknown,
    /// A class skill's.
    Skill,
    /// An item's: a scroll, food, a potion.
    Item,
};

[[nodiscard]] EffectKind effect_kind(uint32_t buff_id, uint32_t source_skill = 0) noexcept;

/// What sort of consumable an item's effect comes from, as the Combat Meter's
/// Consumables view sorts them.
enum class ItemEffect : uint8_t {
    /// Not an item's, or an item the view leaves out (talismans, candy, seeds, and
    /// Theostones, which are gear: 30).
    None,
    Potion,
    /// Food and drinks.
    Food,
    Scroll,
};

/// By the id's first two digits, for an effect src/game/data/effects.tsv lists as an
/// item's: 20 potions, 21, 27 and 28 food and drinks, 22 scrolls.
[[nodiscard]] ItemEffect item_effect(uint32_t buff_id) noexcept;

/// An effect's name (proto::BuffApplied): its own, from src/game/data/effects.tsv
/// (Punishment's 120900001 is Executor); else the skill that applied it, when the
/// record names one the skill table lists; else the skill its id points to (the id
/// over ten: Undefeated Mantra's 181900411 is 18190041). Empty for none of them. In
/// the second capture 78% of effects got a name from the skills alone.
[[nodiscard]] std::string_view effect_name(uint32_t buff_id, uint32_t source_skill = 0) noexcept;

/// effect_name, or "Effect <id>".
[[nodiscard]] std::string effect_label(uint32_t buff_id, uint32_t source_skill = 0);

/// Whether an effect is a transformation: its own name in src/game/data/effects.tsv
/// starts "Transform: " ("Transform: Guardian Lord II", which high Abyss ranks put
/// on themselves: the Nov 13 Abyss capture's General and Marshal). By name, so an
/// import that adds an id or a tier needs no code.
[[nodiscard]] bool is_transformation(uint32_t buff_id) noexcept;

/// A transformation's tier: the roman numeral its name ends with (I to V, 1 to 5).
/// 0 for an effect that is no transformation, or one whose name gives no numeral.
[[nodiscard]] uint8_t transform_tier(uint32_t buff_id) noexcept;

/// Whether an effect says its player is in War Mode: its own name in
/// src/game/data/effects.tsv starts "Spacetime Guardian " or "Spacetime Disruptor "
/// (10014 to 10017, Level 1 and 2). Permanent, and in the open world only: a
/// player's record lists it there exactly when its War Mode bit is set
/// (proto::Identity::war_mode), and the local player got Guardian Level 1 0.9 s after
/// switching War Mode on. Not in the Abyss or an instance, the bit set or not. The
/// Disruptor has not been seen: the invader's half, by its name. By name, as
/// is_transformation, so an import that adds a level needs no code.
[[nodiscard]] bool is_war_mode_effect(uint32_t buff_id) noexcept;

/// A tier as its names write it, "I" to "V"; empty for 0 or past V.
[[nodiscard]] std::string_view tier_numeral(uint8_t tier) noexcept;

/// What makes two effects the same one to a player: the skill_key of the skill that
/// names it (so Undefeated Mantra from any Chanter, at any level, is one), else the
/// effect id. A watch list holds these.
[[nodiscard]] uint32_t effect_key(uint32_t buff_id, uint32_t source_skill = 0) noexcept;

/// The key is a skill's, not an effect id: the skill table lists that very code, as
/// every skill effect_key gives does. An effect id read as a skill by its ten
/// thousands names the wrong one: the monsters' Burn, 12000121, is no Dodge.
[[nodiscard]] bool is_skill_key(uint32_t key) noexcept;

/// What an effect_key is called with no effect of it at hand (a watch list's, before
/// the plugin has seen it): its skill's name, or the effect's own as effect_label
/// reads its id (an item's or a monster's: Speed Scroll, Burn).
[[nodiscard]] std::string effect_key_label(uint32_t key);

} // namespace aion2::game
