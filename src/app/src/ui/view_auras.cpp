// The Auras plugin's page: the buffs and cooldowns to pick, what its overlay lists by
// itself, the overlay's own settings, and its alerts. What the lists hold is
// aura_list's.

#include "app/ui/views.hpp"

#include "app/aura_list.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/page.hpp"
#include "app/ui/widgets.hpp"

#ifdef HAVE_IMGUI
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

void effects_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##auras_effects", ICON_SPARKLE, "WHAT SHOWS BY ITSELF", colors::Violet);
    AuraSettings& a = in.settings->auras;
    const AuraSettings def{};
    ImGui::PushTextWrapPos(0.0f);
    text_dim("Buffs worth watching, yours and your allies'. Short procs, effects with no name and scrolls with "
             "over a minute left are left out.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
    setting_switch("Debuffs on you", "Enemies' effects on you, in red.", &a.show_debuffs, out);
    setting_switch("Yours on your target", "Your effects on the enemy you fight: the biggest one you hit lately.",
                   &a.show_target, out);
    if (advanced_section("##auras_effects_adv")) {
        if (a.show_all_effects) ImGui::BeginDisabled();
        setting_slider("Shortest buff", "Shorter ones are left out, unless something keeps them up (a mantra).",
                       &a.min_buff_s, 0.0f, 30.0f, def.min_buff_s, "%.1f s", out);
        if (a.show_all_effects) ImGui::EndDisabled();
        setting_slider("Shortest debuff", "Enemies' effects on you, and yours on your target.", &a.min_duration_s, 0.0f,
                       10.0f, def.min_duration_s, "%.1f s", out);
        setting_switch("Permanent effects", "Passive skills' effects, which never end.", &a.show_permanent, out);
        setting_switch("Show every effect", "Procs, scrolls and effects with no name too: a long list.",
                       &a.show_all_effects, out);
    }
    end_settings_card();
}

void alerts_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##auras_alerts", ICON_BELL, "ALERTS", colors::Warning);
    AuraSettings& a = in.settings->auras;
    const AuraSettings def{};
    setting_switch("Chain skills", "Lights up a chain skill while the game offers it: Decisive Strike after Vicious Strike.",
                   &a.show_chains, out);
    setting_switch("Ready cooldowns",
                   "A cooldown coming back shows \"Ready\" for a moment; as icons, ready skills stay lit.",
                   &a.show_ready, out);
    setting_switch("Low HP", "Flags your HP under the threshold below, as a share of your max.", &a.low_hp_alert, out);
    if (!a.low_hp_alert) ImGui::BeginDisabled();
    setting_slider("Low HP under", "Your HP as a share of your max.", &a.low_hp_percent, 5, 90,
                   def.low_hp_percent, "%d%%", out);
    if (!a.low_hp_alert) ImGui::EndDisabled();
    end_settings_card();
}

/// Adds or drops `key` in a list capped at kMaxWatchedEffects. False when full.
bool set_listed(std::vector<uint32_t>& list, uint32_t key, bool on) {
    const auto it = std::find(list.begin(), list.end(), key);
    if (!on) {
        if (it != list.end()) list.erase(it);
        return true;
    }
    if (it != list.end()) return true;
    if (list.size() >= kMaxWatchedEffects) return false;
    list.push_back(key);
    return true;
}

/// Adds or drops `key` in the class's list, and drops the list once it is empty.
/// False when full.
bool set_class_listed(std::map<game::AionClass, std::vector<uint32_t>>& lists, game::AionClass cls, uint32_t key,
                      bool on) {
    const bool done = set_listed(lists[cls], key, on);
    if (lists[cls].empty()) lists.erase(cls);
    return done;
}

/// The class being played, which the plugin knows once its passives or a press have
/// come.
game::AionClass class_played(const AppFrameInput& in) {
    return in.snapshot != nullptr ? in.snapshot->auras.local_class : game::AionClass::Unknown;
}

void save(AppActions& out) {
    out.settings_changed = true;
    out.save_settings = true;
}

/// What a chip does, on hover.
void chip_help(const char* text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(m(300.0f));
    text_colored_u32(colors::TextBody, "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/// One effect: its icon and name, then Pin, Watch and Hide.
void choice_row(const AuraChoice& c, AuraSettings& a, game::AionClass cls, AppActions& out) {
    ImGui::PushID(static_cast<int>(c.key));
    const float gap = m(6.0f);
    const float chips = toggle_chip_width("Pin") + gap + toggle_chip_width("Watch") + gap + toggle_chip_width("Hide");
    const float height = ImGui::GetTextLineHeight() + m(10.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float left = ImGui::GetContentRegionAvail().x - chips - gap;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // The name's side of the row is one item, which says the number on hover.
    ImGui::InvisibleButton("##name", ImVec2(std::max(left, 1.0f), height));
    const bool hovered = ImGui::IsItemHovered();
    const float alpha = c.hidden ? 0.4f : 1.0f;
    const ImVec2 icon_max(p.x + height, p.y + height);
    dl->AddRectFilled(p, icon_max, colors::SurfaceLow, m(4.0f));
    if (c.icon != kNoIcon) {
        draw_icon(dl, c.icon, p.x, p.y, height, alpha, m(4.0f));
    } else {
        const char* glyph = c.item ? ICON_FLASK : (c.hostile ? ICON_SKULL : ICON_SPARKLE);
        const ImVec2 size = ImGui::CalcTextSize(glyph);
        dl->AddText(ImVec2(p.x + (height - size.x) * 0.5f, p.y + (height - size.y) * 0.5f),
                    colors::with_alpha(colors::TextDim, alpha), glyph);
    }
    const uint32_t color = c.hostile ? colors::Danger : (c.named ? colors::TextBody : colors::TextDim);
    const ImVec2 text(icon_max.x + m(8.0f), p.y + m(5.0f));
    dl->PushClipRect(text, ImVec2(p.x + left, p.y + height), true);
    dl->AddText(text, colors::with_alpha(color, alpha), c.label.c_str());
    dl->PopClipRect();
    if (hovered) ImGui::SetTooltip("%s\nnumber %u", c.label.c_str(), c.key);

    ImGui::SameLine(0.0f, gap);
    right_align(chips);
    bool changed = false;
    // An enemy's debuff is nothing to pin, nor to watch for.
    if (c.hostile && !c.pinned) {
        ImGui::Dummy(ImVec2(toggle_chip_width("Pin"), height));
    } else {
        const bool class_known = cls != game::AionClass::Unknown;
        if (!class_known) ImGui::BeginDisabled();
        bool pinned = c.pinned;
        if (toggle_chip("Pin", &pinned) && set_class_listed(a.pinned, cls, c.key, pinned)) {
            // Pinned is shown and hidden is not: one or the other.
            if (pinned) set_listed(a.hidden, c.key, false);
            changed = true;
        }
        if (!class_known) ImGui::EndDisabled();
        chip_help(class_known ? "A place of its own at the top of the overlay: lit while it is on you, else its skill's "
                                "cooldown when it has one."
                              : "Kept per class, which the page learns from your skills once you are in game.");
    }
    ImGui::SameLine(0.0f, gap);
    if (c.hostile && !c.watched) {
        ImGui::Dummy(ImVec2(toggle_chip_width("Watch"), height));
    } else {
        bool watched = c.watched;
        if (toggle_chip("Watch", &watched) && set_listed(a.watch, c.key, watched)) changed = true;
        chip_help("A red alert while it is not on you: a Chanter's mantra, a scroll.");
    }
    ImGui::SameLine(0.0f, gap);
    bool hidden = c.hidden;
    if (toggle_chip("Hide", &hidden) && set_listed(a.hidden, c.key, hidden)) {
        if (hidden && cls != game::AionClass::Unknown) set_class_listed(a.pinned, cls, c.key, false);
        changed = true;
    }
    chip_help("Never on the overlay.");
    if (changed) save(out);
    ImGui::PopID();
}

void effects_seen_card(const AppFrameInput& in, AppViewState& state, AppActions& out) {
    begin_settings_card("##auras_watch", ICON_CHECKLIST, "PICK YOUR BUFFS", colors::Violet);
    AuraSettings& a = in.settings->auras;
    const game::AionClass cls = class_played(in);
    const std::string who = cls != game::AionClass::Unknown ? std::string(game::class_name(cls)) : std::string("class");
    setting_switch("Only my pins",
                   ("Once your " + who + " has a pin, the overlay leaves your other buffs off. Debuffs stay.").c_str(),
                   &a.pins_only, out);

    static const auras::AuraSnapshot kNone;
    const auras::AuraSnapshot& snapshot = in.snapshot != nullptr ? in.snapshot->auras : kNone;
    // The rows are read from the settings a click edits: this frame's stand, the next
    // one's show the change.
    const std::vector<AuraChoice> choices = aura_choices(snapshot, a, state.aura_search);
    if (choices.empty() && state.aura_search.empty()) {
        text_dim("Effects show up here once they have been on you.");
        end_settings_card();
        return;
    }
    char search[64] = {};
    std::snprintf(search, sizeof(search), "%s", state.aura_search.c_str());
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##auras_search", ICON_SEARCH " Search by name or number", search, sizeof(search))) {
        state.aura_search = search;
    }
    if (choices.empty()) text_dim("Nothing seen on you by that name.");

    for (size_t i = 0; i < choices.size();) {
        const AuraGroup group = choices[i].group;
        size_t end = i;
        while (end < choices.size() && choices[end].group == group) ++end;
        ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
        bool open = true;
        if (group == AuraGroup::LeftOut) {
            // Folded, but for a search, which looks here too.
            const std::string label = "Left out (" + std::to_string(end - i) + ")###left_out";
            if (!state.aura_search.empty()) ImGui::SetNextItemOpen(true);
            ImGui::PushStyleColor(ImGuiCol_Text, v4(colors::TextMuted));
            open = ImGui::TreeNodeEx(label.c_str(),
                                     ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen);
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Short procs, passives that are always on, and effects no table names.\n"
                                  "Pin one to have it on the overlay.");
            }
        } else {
            text_muted("%s", aura_group_label(group));
        }
        for (; i < end; ++i) {
            if (open) choice_row(choices[i], a, cls, out);
        }
    }
    end_settings_card();
}

void cooldowns_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##auras_cooldowns", ICON_HOURGLASS, "COOLDOWNS", colors::Warning);
    AuraSettings& a = in.settings->auras;
    const AuraSettings def{};
    setting_switch("Your cooldowns", "Estimates (~): the listed cooldown less your specialties, learned as you play.",
                   &a.show_cooldowns, out);
    if (!a.show_cooldowns) ImGui::BeginDisabled();
    const game::AionClass cls = class_played(in);
    ImGui::PushTextWrapPos(0.0f);
    if (cls == game::AionClass::Unknown) {
        text_dim("Your class's skills show up here to pick from once you are in game.");
    } else if (cooldown_picks_for(a, cls).empty()) {
        text_dim("Every skill you use shows. Pick some, and only those do.");
    } else {
        text_dim("Only the skills you picked show. Unpick them all to see every one you use.");
    }
    ImGui::PopTextWrapPos();
    if (cls != game::AionClass::Unknown) {
        // Rows of chips as close as the chips in one: a whole class's are many.
        const float gap = m(6.0f);
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
        bool first = true;
        for (const CooldownChoice& c : cooldown_choices(in.snapshot->auras, a)) {
            ImGui::PushID(static_cast<int>(c.skill));
            if (!first && ImGui::GetItemRectMax().x + gap + toggle_chip_width(c.label.c_str(), c.icon) <= right) {
                ImGui::SameLine();
            }
            first = false;
            bool picked = c.picked;
            if (toggle_chip(c.label.c_str(), &picked, c.icon) &&
                set_class_listed(a.pinned_cooldowns, cls, c.skill, picked)) {
                save(out);
            }
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
    }
    if (!a.show_cooldowns) ImGui::EndDisabled();
    if (advanced_section("##auras_cooldowns_adv")) {
        setting_slider("Shortest cooldown", "Shorter ones are left out, unless picked: a combo's.", &a.min_cooldown_s,
                       0.0f, 30.0f, def.min_cooldown_s, "%.0f s", out);
    }
    end_settings_card();
}

void overlay_card(const AppFrameInput& in, AppActions& out) {
    AuraSettings& a = in.settings->auras;
    const AuraSettings def{};
    OverlayControls c;
    c.id = "##auras_overlay";
    c.locked = &a.locked;
    c.opacity = &a.opacity;
    c.default_opacity = def.opacity;
    c.background_opacity = &a.background_opacity;
    c.default_background_opacity = def.background_opacity;
    c.scale = &a.scale;
    c.hide_when_game_unfocused = &a.hide_when_game_unfocused;
    c.show_in_dungeons_only = &a.show_in_dungeons_only;
    c.reset_position = &out.reset_aura_position;
    c.position_help = "Back to its spot under the meter overlay's.";
    c.look = [&] {
        setting_switch("Icons", "Icons in a grid, with their time left, instead of bars.", &a.icons, out,
                       Applies::Overlay);
        if (!a.icons) ImGui::BeginDisabled();
        setting_slider("Icon size", "In pixels, before the scale.", &a.icon_size, kMinAuraIcon, kMaxAuraIcon,
                       def.icon_size, "%d px", out, Applies::Overlay);
        if (!a.icons) ImGui::EndDisabled();
    };
    overlay_settings_card(c, out);
}

} // namespace

void render_auras_page(const AppFrameInput& in, AppViewState& state, AppActions& out) {
    render_plugin_header(in, out, plugins::PluginId::Auras, plugin_icon(plugins::PluginId::Auras),
                         "Your buffs, debuffs and cooldowns, in an overlay of their own");
    if (in.settings == nullptr || render_plugin_disabled_gate(in, out, plugins::PluginId::Auras)) return;
    // The two to pick from first, side by side; then what shows unasked, the overlay
    // itself and its alerts.
    const SettingsSection sections[] = {
        {[&] { effects_seen_card(in, state, out); }}, {[&] { cooldowns_card(in, out); }},
        {[&] { effects_card(in, out); }},             {[&] { overlay_card(in, out); }},
        {[&] { alerts_card(in, out); }},
    };
    render_settings_grid(sections, std::size(sections));
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
