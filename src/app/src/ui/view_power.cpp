// The Combat Power plugin's page: the target and the map's players now, with their
// Abyss rank, gear score and combat power, what its overlay shows, and the overlay
// itself, in ffxiv-hub's order (the plugin's own settings, then its overlay's).

#include "app/ui/views.hpp"

#include "app/display_format.hpp"
#include "app/power_view.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/page.hpp"
#include "app/ui/table.hpp"
#include "app/ui/widgets.hpp"

#ifdef HAVE_IMGUI
#include "game/abyss_ranks.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

/// The target, the strongest player on the map and how many are in view, as the
/// overlay has them.
void figures(const AppFrameInput& in) {
    const combat_power::PowerSnapshot none{};
    const combat_power::PowerSnapshot& p = in.snapshot != nullptr ? in.snapshot->power : none;

    const bool has_target = p.target.id != 0;
    const std::string target_value = has_target ? format_power(p.target.combat_power) : std::string("-");
    const std::string target_note =
        !has_target             ? std::string("Use a skill on a player")
        : p.target.transformed ? p.target.name + "  " + transform_badge(p.target.transform_tier)
                                : p.target.name;
    // The second tile follows the list's order: the strongest, or the nearest.
    const bool listed = !p.players.empty();
    const bool by_distance =
        in.settings->power.sort_by_distance && listed && p.has_local_position && !p.local_position_stale;
    const std::vector<combat_power::PowerRow> leading = p.list(false, combat_power::ListOrder{by_distance, true}, 1);
    const combat_power::PowerRow first = leading.empty() ? combat_power::PowerRow{} : leading.front();
    const std::string top_value =
        by_distance ? format_distance(first.distance_m) : listed ? format_power(first.combat_power) : std::string("-");
    const std::string top_note = listed ? first.name : std::string("No players in view yet");
    const std::string in_view = std::to_string(p.in_view);
    std::string in_view_note =
        p.hostile_in_view == 0 ? std::string("Other players on this map")
                               : std::to_string(p.hostile_in_view) + (p.hostile_in_view == 1 ? " enemy" : " enemies") +
                                     " among them";
    if (p.transformed_threats != 0) in_view_note += ", " + std::to_string(p.transformed_threats) + " transformed";

    const StatTileSpec tiles[] = {
        {"##tile_power_target", ICON_CROSSHAIR, "TARGET", target_value.c_str(),
         has_target ? colors::TextPrimary : colors::TextDim, target_note.c_str(), colors::Danger},
        {"##tile_power_top", ICON_TRENDING, by_distance ? "NEAREST" : "STRONGEST", top_value.c_str(),
         listed ? colors::TextPrimary : colors::TextDim, top_note.c_str(), colors::Warning},
        {"##tile_power_view", ICON_EYE, "IN VIEW", in_view.c_str(), colors::TextPrimary, in_view_note.c_str(),
         p.hostile_in_view == 0 ? colors::Accent : colors::Danger},
    };
    const char* const tooltips[] = {
        "The last player you used a skill on, for half a minute after it.",
        by_distance ? "The player closest to where you last used a skill or entered the map."
                    : "The highest combat power among the players the game has shown you on this map.",
        "Players the game has shown you on this map. The overlay lists the strongest of them.",
    };
    stat_tile_row(tiles, std::size(tiles), tooltips);
    ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
}

/// The players the overlay would list, in its order, as many as a snapshot holds,
/// with what their records said of them: the target first when the list leaves them
/// out, an enemy's name in red, a dead player's dimmed. A table as tall as its rows,
/// or as the page's rest, scrolling then.
void players_tab(const AppFrameInput& in) {
    const combat_power::PowerSnapshot none{};
    const combat_power::PowerSnapshot& p = in.snapshot != nullptr ? in.snapshot->power : none;
    // The overlay's order and filter, with the list on and at its longest: the page
    // has the room, and the snapshot holds no more in any order.
    PowerSettings shown = in.settings->power;
    shown.show_list = true;
    shown.list_max_players = kMaxPowerList;
    const PowerLayout layout = power_layout(p, shown);
    std::vector<combat_power::PowerRow> rows;
    if (layout.target_line.id != 0) rows.push_back(layout.target_line);
    rows.insert(rows.end(), layout.rows.begin(), layout.rows.end());
    const combat_power::EntityId target = layout.target_line.id != 0 ? layout.target_line.id : layout.target;

    const float room = fill_h(0.0f);
    if (rows.empty()) {
        // The empty state, centred in the page's rest.
        begin_card("##power_players", ImVec2(0.0f, room));
    } else {
        CardOptions opts{};
        opts.auto_height = true;
        begin_card("##power_players", ImVec2(0.0f, 0.0f), opts);
    }
    begin_section_header(ICON_EYE, shown.only_enemies ? "ENEMIES IN VIEW" : "IN VIEW", 0.0f, colors::Accent);
    end_section_header();
    if (rows.empty()) {
        if (shown.only_enemies && p.in_view != 0) {
            empty_state(ICON_EYE, "No enemies in view",
                        "Only enemies are listed, as on the overlay. Each shows here as they come into view.");
        } else {
            empty_state(ICON_EYE, "No players in view yet",
                        "Each player the game shows you on this map is listed here, with their Abyss rank, gear "
                        "score and combat power.");
        }
        end_card();
        return;
    }
    // The PvP page's columns, in its order; the distance last, and only where the
    // overlay draws one.
    const Column cols[] = {
        {"Player", 0.0f,
         "Red for an enemy, bold for your target, dimmed once dead. A violet sparkle marks one transformed, with "
         "their transformation's tier.",
         0},
        {"Abyss rank", 150.0f, "Their rank in the Abyss, from the record the game sends of each player.", 2},
        {"GS", 50.0f, "Their gear score: the item level their record carries.", 3},
        {"CP", 70.0f, "Their combat power, as their character page shows it.", 1},
        {"Distance", 70.0f, "How far they are from where you last used a skill or entered the map.", 4},
    };
    const int count = static_cast<int>(std::size(cols)) - (layout.distances ? 0 : 1);
    // What the card has left under what it holds already, less its bottom padding.
    const float left = room - ImGui::GetCursorPosY() - m(metrics::CardPad);
    const float table_h = std::min(fit_table_height(rows.size()), std::max(left, fit_table_height(2)));
    if (begin_table("##PowerPlayers", cols, count, table_h)) {
        for (const combat_power::PowerRow& r : rows) {
            ImGui::TableNextRow();
            const uint32_t name_color = r.dead      ? colors::TextDim
                                        : r.hostile ? colors::DangerLight
                                                    : class_or(r.cls, colors::TextBody);
            player_cell(0, r.name, r.cls, name_color, r.id == target,
                        r.transformed ? transform_badge(r.transform_tier) : std::string());
            const std::string_view rank = game::abyss_rank_name(r.abyss_rank);
            cell(1, rank.empty() || r.dead ? colors::TextDim : colors::Gold,
                 rank.empty() ? std::string("-") : std::string(rank));
            const uint32_t figure = r.dead ? colors::TextDim : colors::TextBody;
            cell(2, r.item_level != 0 ? figure : colors::TextDim, format_power(r.item_level));
            cell(3, r.combat_power != 0 ? figure : colors::TextDim, format_power(r.combat_power));
            if (layout.distances) cell(4, colors::TextDim, layout.stale ? std::string("?") : format_distance(r.distance_m));
        }
        ImGui::EndTable();
    }
    if (layout.more != 0) text_dim("%u more in view.", layout.more);
    end_card();
}

void display_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##power_display", ICON_GAUGE, "WHAT IT SHOWS", colors::Violet);
    PowerSettings& p = in.settings->power;
    const PowerSettings def{};
    setting_switch("List the map's players",
                   "The players on the map with you, strongest first, with your target marked: an arena's opponents, "
                   "a dungeon's party, a town's strongest. Off, only your target shows.",
                   &p.show_list, out, Applies::Overlay);
    setting_slider("List up to", "In a crowd, the strongest this many, and a count of the rest.",
                   &p.list_max_players, kMinPowerList, kMaxPowerList, def.list_max_players, "%d players", out,
                   Applies::Overlay);
    setting_switch("Enemies first",
                   "Enemies lead the list, so one coming into view is not lost among your own: the other faction, "
                   "the other side in the Abyss, and anyone who fights you or your party. Their names are red "
                   "either way.",
                   &p.enemies_first, out, Applies::Overlay);
    setting_switch("Only enemies",
                   "List enemies alone, near or far. Your target still shows, whoever they are.",
                   &p.only_enemies, out, Applies::Overlay);
    setting_switch("Rank and gear score",
                   "Each player's Abyss rank after their name, and their gear score before their combat power, where "
                   "the row has room: the rank first, the gear scores once every rank fits beside them. Widen the "
                   "overlay for both.",
                   &p.show_rank_and_gear_score, out, Applies::Overlay);
    setting_switch("Sort by distance",
                   "The nearest players first, each with how far they are. The game does not send you your own "
                   "steps, so distances are measured from where you last used a skill or entered the map, and show "
                   "as ? once that is a few seconds old, or a second after flying.",
                   &p.sort_by_distance, out, Applies::Overlay);
    end_settings_card();
}

void source_card() {
    begin_settings_card("##power_how", ICON_INFO, "WHERE IT COMES FROM", colors::Accent);
    ImGui::PushTextWrapPos(0.0f);
    text_dim("The game sends each player's combat power as they come into view, the figure their character page "
             "shows. The plugin reads it there: nothing is sent, and nothing is looked up anywhere. A player already "
             "beside you when the meter started shows once the game sends them again, on the next map. Your own "
             "combat power is not sent that way, so it is not shown.");
    ImGui::PopTextWrapPos();
    end_settings_card();
}

void overlay_card(const AppFrameInput& in, AppActions& out) {
    PowerSettings& p = in.settings->power;
    const PowerSettings def{};
    OverlayControls c;
    c.id = "##power_overlay";
    c.locked = &p.locked;
    c.opacity = &p.opacity;
    c.default_opacity = def.opacity;
    c.background_opacity = &p.background_opacity;
    c.default_background_opacity = def.background_opacity;
    c.scale = &p.scale;
    c.hide_when_game_unfocused = &p.hide_when_game_unfocused;
    c.show_in_dungeons_only = &p.show_in_dungeons_only;
    c.reset_position = &out.reset_power_position;
    c.position_help = "Back to its spot beside the ping overlay's.";
    c.conditions = [&] {
        setting_switch("Hide when empty", "Hidden while there is no target and no one to list.", &p.hide_when_empty,
                       out);
    };
    overlay_settings_card(c, out);
}

void settings_tab(const AppFrameInput& in, AppActions& out) {
    const SettingsSection sections[] = {
        {[&] { display_card(in, out); }},
        {[&] { overlay_card(in, out); }},
        {[&] { source_card(); }},
    };
    render_settings_grid(sections, std::size(sections));
}

} // namespace

void render_power_page(const AppFrameInput& in, AppViewState&, AppActions& out) {
    render_plugin_header(in, out, plugins::PluginId::CombatPower, plugin_icon(plugins::PluginId::CombatPower),
                         "The combat power of the player you are fighting, as the game sends it");
    if (in.settings == nullptr || render_plugin_disabled_gate(in, out, plugins::PluginId::CombatPower)) return;
    figures(in);
    // The players first, the settings a tab away, as on the PvP page.
    const PageTab tabs[] = {
        {ICON_EYE, "Players", [&] { players_tab(in); }},
        {ICON_SLIDERS, "Settings", [&] { settings_tab(in, out); }},
    };
    render_tabs("##PowerTabs", tabs, std::size(tabs));
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
