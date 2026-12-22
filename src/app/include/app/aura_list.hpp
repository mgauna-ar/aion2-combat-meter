#pragma once

// The Auras page's lists, as data: the effects seen on the local player, sorted into
// groups, and their class's cooldowns to pick from. No ImGui here, so the tests check
// it on the Mac; view_auras.cpp draws it.

#include "app/app_settings.hpp"
#include "app/game_icons.hpp"
#include "auras/aura_tracker.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace aion2::app {

/// Where the page puts an effect, in the page's order.
enum class AuraGroup : uint8_t {
    /// The class's pins, in the order pinned, whatever else they are.
    Pinned,
    Yours,
    Allies,
    Consumables,
    Debuffs,
    /// What the overlay does not list by itself (listed_by_itself): short procs and
    /// marks, passives' always-on halves, effects no table names. Folded away.
    LeftOut,
};

[[nodiscard]] const char* aura_group_label(AuraGroup group) noexcept;

/// One effect on the page.
struct AuraChoice {
    uint32_t key{0};
    std::string label;
    /// effect_key_icon; kNoIcon for none.
    int icon{kNoIcon};
    AuraGroup group{AuraGroup::Yours};
    bool hostile{false};
    /// A table names it. One that none does shows its number, to tell it from another.
    bool named{true};
    /// An item's effect: a flask stands in for an icon it lacks.
    bool item{false};
    bool pinned{false};
    bool watched{false};
    bool hidden{false};
};

/// The effects seen on the local player this session, then the pinned (for the class
/// being played), watched and hidden ones not seen yet, group by group, each group
/// by name (the pins in the order pinned).
/// - `search` keeps those with it in their name, whatever the case, or number.
/// - A watched effect is never in LeftOut: the player asked for it. A hidden one
///   keeps its group, so that hiding it does not move the row from under the mouse.
[[nodiscard]] std::vector<AuraChoice> aura_choices(const auras::AuraSnapshot& auras, const AuraSettings& settings,
                                                   const std::string& search = {});

/// One of the class's skills with a cooldown.
struct CooldownChoice {
    /// skill_base of the code, as CooldownEntry::skill is.
    uint32_t skill{0};
    std::string label;
    int icon{kNoIcon};
    /// Used this session.
    bool used{false};
    bool picked{false};
};

/// The skills of the class being played with a cooldown listed (auras::class_cooldowns):
/// the ones used this session first, then the rest, each by code, so that picking one
/// moves nothing. Empty until the class is known.
[[nodiscard]] std::vector<CooldownChoice> cooldown_choices(const auras::AuraSnapshot& auras,
                                                           const AuraSettings& settings);

} // namespace aion2::app
