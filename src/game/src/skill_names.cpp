#include "game/skill_names.hpp"

#include <algorithm>
#include <iterator>

namespace aion2::game {

namespace {

struct SkillRow {
    uint32_t code;
    const char* name;
};

constexpr SkillRow kSkills[] = {
#include "skill_table.inc"
};

struct EffectRow {
    uint32_t id;
    const char* name;
    EffectKind kind;
};

constexpr EffectRow kEffects[] = {
#include "effect_table.inc"
};

const EffectRow* find_effect(uint32_t id) noexcept {
    const auto* it = std::lower_bound(std::begin(kEffects), std::end(kEffects), id,
                                      [](const EffectRow& row, uint32_t i) { return row.id < i; });
    return it != std::end(kEffects) && it->id == id ? it : nullptr;
}

constexpr uint32_t kClassCodeMin = 10'000'000;
constexpr uint32_t kClassCodeMax = 19'999'999;

const char* find(uint32_t code) noexcept {
    const auto* it = std::lower_bound(std::begin(kSkills), std::end(kSkills), code,
                                      [](const SkillRow& row, uint32_t c) { return row.code < c; });
    return it != std::end(kSkills) && it->code == code ? it->name : nullptr;
}

} // namespace

uint32_t skill_base(uint32_t code) noexcept {
    if (code < kClassCodeMin || code > kClassCodeMax) return code;
    // A class's common block holds skills a hundred apart: its weapon (XX0000xx) and
    // Dodge (XX0001xx). By the ten thousands, a Dodge variant read as the weapon.
    if (code / 10'000 % 100 == 0) return code - code % 100;
    return code - code % 10'000;
}

uint32_t skill_key(uint32_t code) noexcept { return find(code) != nullptr ? code : skill_base(code); }

std::string_view skill_name(uint32_t code) noexcept {
    if (const char* name = find(code)) return name;
    if (const char* name = find(skill_base(code))) return name;
    return {};
}

AionClass class_of_skill(uint32_t code) noexcept {
    if (code < kClassCodeMin || code > kClassCodeMax) return AionClass::Unknown;
    switch (code / 1'000'000) {
        case 11: return AionClass::Gladiator;
        case 12: return AionClass::Templar;
        case 13: return AionClass::Assassin;
        case 14: return AionClass::Ranger;
        case 15: return AionClass::Sorcerer;
        case 16: return AionClass::Spiritmaster;
        case 17: return AionClass::Cleric;
        case 18: return AionClass::Chanter;
        case 19: return AionClass::Brawler;
        default: return AionClass::Unknown;
    }
}

std::string skill_label(uint32_t code) {
    const std::string_view name = skill_name(code);
    if (!name.empty()) return std::string(name);
    return "Skill " + std::to_string(code);
}

uint32_t effect_skill(uint32_t buff_id, uint32_t source_skill) noexcept {
    if (source_skill != 0 && !skill_name(source_skill).empty()) return source_skill;
    const uint32_t skill = buff_id / 10;
    if (skill < kClassCodeMin || skill > kClassCodeMax || skill_name(skill).empty()) return 0;
    return skill;
}

EffectKind effect_kind(uint32_t buff_id, uint32_t source_skill) noexcept {
    if (const EffectRow* row = find_effect(buff_id)) return row->kind;
    return effect_skill(buff_id, source_skill) != 0 ? EffectKind::Skill : EffectKind::Unknown;
}

ItemEffect item_effect(uint32_t buff_id) noexcept {
    const EffectRow* row = find_effect(buff_id);
    if (row == nullptr || row->kind != EffectKind::Item) return ItemEffect::None;
    if (buff_id < 10'000'000 || buff_id > 99'999'999) return ItemEffect::None;
    switch (buff_id / 1'000'000) {
        case 20: return ItemEffect::Potion;
        case 21:
        case 27:
        case 28: return ItemEffect::Food;
        case 22: return ItemEffect::Scroll;
        default: return ItemEffect::None;
    }
}

std::string_view effect_name(uint32_t buff_id, uint32_t source_skill) noexcept {
    if (const EffectRow* row = find_effect(buff_id)) return row->name;
    const uint32_t skill = effect_skill(buff_id, source_skill);
    return skill != 0 ? skill_name(skill) : std::string_view{};
}

namespace {

constexpr std::string_view kTransformPrefix = "Transform: ";
constexpr std::string_view kNumerals[] = {"I", "II", "III", "IV", "V"};
constexpr std::string_view kWarModePrefixes[] = {"Spacetime Guardian ", "Spacetime Disruptor "};

} // namespace

bool is_war_mode_effect(uint32_t buff_id) noexcept {
    const EffectRow* row = find_effect(buff_id);
    if (row == nullptr) return false;
    const std::string_view name = row->name;
    return std::ranges::any_of(kWarModePrefixes, [&](std::string_view prefix) { return name.starts_with(prefix); });
}

bool is_transformation(uint32_t buff_id) noexcept {
    const EffectRow* row = find_effect(buff_id);
    return row != nullptr && std::string_view(row->name).starts_with(kTransformPrefix);
}

uint8_t transform_tier(uint32_t buff_id) noexcept {
    if (!is_transformation(buff_id)) return 0;
    const std::string_view name = find_effect(buff_id)->name;
    const std::string_view last = name.substr(name.rfind(' ') + 1);
    for (size_t i = 0; i < std::size(kNumerals); ++i) {
        if (last == kNumerals[i]) return static_cast<uint8_t>(i + 1);
    }
    return 0;
}

std::string_view tier_numeral(uint8_t tier) noexcept {
    return tier >= 1 && tier <= std::size(kNumerals) ? kNumerals[tier - 1] : std::string_view{};
}

uint32_t effect_key(uint32_t buff_id, uint32_t source_skill) noexcept {
    const uint32_t skill = effect_skill(buff_id, source_skill);
    return skill != 0 ? skill_key(skill) : buff_id;
}

std::string effect_label(uint32_t buff_id, uint32_t source_skill) {
    const std::string_view name = effect_name(buff_id, source_skill);
    if (!name.empty()) return std::string(name);
    return "Effect " + std::to_string(buff_id);
}

bool is_skill_key(uint32_t key) noexcept { return find(key) != nullptr; }

std::string effect_key_label(uint32_t key) {
    if (is_skill_key(key)) return std::string(skill_name(key));
    return effect_label(key);
}

} // namespace aion2::game
