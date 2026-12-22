#include "app/aura_list.hpp"

#include "app/aura_view.hpp"
#include "auras/cooldowns.hpp"
#include "game/skill_names.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <tuple>
#include <utility>

namespace aion2::app {

namespace {

[[nodiscard]] bool contains(const std::vector<uint32_t>& list, uint32_t key) {
    return std::find(list.begin(), list.end(), key) != list.end();
}

[[nodiscard]] std::string lower(std::string text) {
    for (char& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}

[[nodiscard]] bool is_item_key(uint32_t key) noexcept {
    return !game::is_skill_key(key) && game::effect_kind(key) == game::EffectKind::Item;
}

[[nodiscard]] bool is_named_key(uint32_t key) noexcept {
    return game::is_skill_key(key) || !game::effect_name(key).empty();
}

/// The group an effect is in by what it is, pins and the overlay's list aside.
[[nodiscard]] AuraGroup natural_group(const auras::SeenEffect& e) noexcept {
    if (e.hostile) return AuraGroup::Debuffs;
    if (e.sort == auras::AuraSort::Consumable) return AuraGroup::Consumables;
    return e.mine ? AuraGroup::Yours : AuraGroup::Allies;
}

} // namespace

const char* aura_group_label(AuraGroup group) noexcept {
    switch (group) {
    case AuraGroup::Pinned: return "Pinned";
    case AuraGroup::Yours: return "Yours";
    case AuraGroup::Allies: return "From allies";
    case AuraGroup::Consumables: return "Consumables";
    case AuraGroup::Debuffs: return "Enemies' debuffs";
    case AuraGroup::LeftOut: return "Left out";
    }
    return "";
}

std::vector<AuraChoice> aura_choices(const auras::AuraSnapshot& auras, const AuraSettings& s,
                                     const std::string& search) {
    const std::vector<uint32_t>& pins = pins_for(s, auras.local_class);
    std::vector<AuraChoice> out;
    const auto add = [&](uint32_t key, std::string label, AuraGroup natural, bool hostile, bool by_itself) {
        AuraChoice c;
        c.key = key;
        c.label = std::move(label);
        c.icon = effect_key_icon(key);
        c.hostile = hostile;
        c.named = is_named_key(key);
        c.item = is_item_key(key);
        c.pinned = contains(pins, key);
        c.watched = contains(s.watch, key);
        c.hidden = contains(s.hidden, key);
        c.group = c.pinned ? AuraGroup::Pinned : (by_itself || c.watched ? natural : AuraGroup::LeftOut);
        out.push_back(std::move(c));
    };
    for (const auras::SeenEffect& e : auras.seen) {
        add(e.key, e.label, natural_group(e), e.hostile, listed_by_itself(e.sort, e.duration_ms, e.sustained, s));
    }
    // Asked for before, and not on them yet this session: known by the key alone.
    for (const std::vector<uint32_t>* keys : {&pins, &s.watch, &s.hidden}) {
        for (const uint32_t key : *keys) {
            if (std::any_of(out.begin(), out.end(), [&](const AuraChoice& c) { return c.key == key; })) continue;
            add(key, game::effect_key_label(key), is_item_key(key) ? AuraGroup::Consumables : AuraGroup::Yours, false,
                is_named_key(key));
        }
    }
    if (!search.empty()) {
        const std::string wanted = lower(search);
        std::erase_if(out, [&](const AuraChoice& c) {
            return lower(c.label).find(wanted) == std::string::npos &&
                   std::to_string(c.key).find(search) == std::string::npos;
        });
    }
    // By group; the pins in the order pinned; else those with a name first, by name.
    const auto place = [&](const AuraChoice& c) -> std::ptrdiff_t {
        return c.pinned ? std::find(pins.begin(), pins.end(), c.key) - pins.begin() : 0;
    };
    using Rank = std::tuple<AuraGroup, std::ptrdiff_t, bool, const std::string&, uint32_t>;
    std::sort(out.begin(), out.end(), [&](const AuraChoice& a, const AuraChoice& b) {
        return Rank(a.group, place(a), !a.named, a.label, a.key) < Rank(b.group, place(b), !b.named, b.label, b.key);
    });
    return out;
}

std::vector<CooldownChoice> cooldown_choices(const auras::AuraSnapshot& auras, const AuraSettings& s) {
    const std::vector<uint32_t>& picks = cooldown_picks_for(s, auras.local_class);
    std::vector<CooldownChoice> out;
    for (const uint32_t skill : auras::class_cooldowns(auras.local_class)) {
        CooldownChoice c;
        c.skill = skill;
        c.label = std::string(game::skill_name(skill));
        c.icon = skill_icon(skill);
        c.used = std::any_of(auras.cooldowns.begin(), auras.cooldowns.end(),
                             [&](const auras::CooldownEntry& e) { return e.skill == skill; });
        c.picked = contains(picks, skill);
        out.push_back(std::move(c));
    }
    std::stable_partition(out.begin(), out.end(), [](const CooldownChoice& c) { return c.used; });
    return out;
}

} // namespace aion2::app
