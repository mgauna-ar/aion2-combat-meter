// The PvP plugin's page: the session's tally and the points it earned, each of its
// kills, deaths and assists, what the overlay shows, and the overlay itself, in
// ffxiv-hub's order (the plugin's own settings, then its overlay's).

#include "app/ui/views.hpp"

#include "app/display_format.hpp"
#include "app/power_view.hpp"
#include "app/pvp_view.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/page.hpp"
#include "app/ui/table.hpp"
#include "app/ui/widgets.hpp"

#ifdef HAVE_IMGUI
#include "common/time_format.hpp"
#include "game/abyss_ranks.hpp"
#include "game/map_names.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

uint32_t ranking_color(int64_t points) {
    return points > 0 ? colors::SuccessLight : points < 0 ? colors::DangerLight : colors::TextPrimary;
}

uint32_t kind_color(pvp::PvpKind kind) {
    switch (kind) {
        case pvp::PvpKind::Kill: return colors::SuccessLight;
        case pvp::PvpKind::Death: return colors::DangerLight;
        case pvp::PvpKind::Assist: return colors::AccentHover;
    }
    return colors::TextBody;
}

/// The tally, the ranking and Abyss Points the session earned, and the damage
/// exchanged, as the overlay has them.
void figures(const pvp::PvpSnapshot& p) {
    const std::string tally =
        std::to_string(p.kills) + " / " + std::to_string(p.deaths) + " / " + std::to_string(p.assists);
    const std::string kd = "K/D " + format_kd(p.kills, p.deaths);
    const std::string ranking = format_points(p.ranking_points_gained);
    const std::string ranking_note =
        p.has_ranking_points ? format_grouped(p.ranking_points) + " now" : std::string("The total comes with a new map");
    const std::string abyss = format_points(p.abyss_points_gained);
    std::string abyss_note = "The total comes with a new map";
    if (p.has_abyss_points) {
        abyss_note = format_grouped(p.abyss_points);
        if (p.abyss_points_cap != 0) abyss_note += " of " + format_grouped(p.abyss_points_cap);
    }
    const std::string dealt = format_amount(p.damage_dealt);
    const std::string taken = format_amount(p.damage_taken) + " taken";

    const StatTileSpec tiles[] = {
        {"##tile_pvp_tally", ICON_SWORDS, "KILLS / DEATHS / ASSISTS", tally.c_str(), colors::TextPrimary, kd.c_str(),
         colors::Success},
        {"##tile_pvp_ranking", ICON_TRENDING, "RANKING POINTS", ranking.c_str(), ranking_color(p.ranking_points_gained),
         ranking_note.c_str(), colors::Gold},
        {"##tile_pvp_abyss", ICON_SPARKLE, "ABYSS POINTS", abyss.c_str(),
         p.abyss_points_gained > 0 ? colors::AccentHover : colors::TextPrimary, abyss_note.c_str(), colors::Violet},
        {"##tile_pvp_damage", ICON_BOLT, "DAMAGE DEALT", dealt.c_str(), colors::TextPrimary, taken.c_str(),
         colors::Danger},
    };
    const char* const tooltips[] = {
        "Kills, deaths and assists against other players since the meter started, or since Start over. K/D is "
        "kills over deaths.",
        "What this session's kills, deaths and assists earned and cost, as the game counted them, and your total.",
        "What this session's kills and assists earned, and your total against the season's cap. Points spent "
        "or earned off other players move the total alone.",
        "Damage you and your summons dealt to other players you fought, and took from them, this session.",
    };
    stat_tile_row(tiles, std::size(tiles), tooltips);
    ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
}

/// "Start over" asks first: the session's records go, and nothing keeps them.
void reset_dialog(AppActions& out) {
    if (!ImGui::BeginPopupModal("##ConfirmPvpReset", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        return;
    }
    icon_chip(ICON_RESET, colors::Warning, metrics::ChipSizeLg);
    ImGui::SameLine(0.0f, m(10.0f));
    ImGui::BeginGroup();
    ImGui::PushFont(bold_font());
    text_colored_u32(colors::TextPrimary, "Start the session over?");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + m(340.0f));
    text_dim("The kills, deaths and assists so far, their points and the damage go back to nothing. "
             "They are not saved anywhere.");
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0.0f, m(8.0f)));
    bool confirm = button(ICON_RESET "  Start over", ButtonKind::Danger, ButtonSize::Medium);
    ImGui::SameLine(0.0f, m(8.0f));
    bool cancel = button("Cancel", ButtonKind::Secondary, ButtonSize::Small);
    confirm = confirm || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    cancel = cancel || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (confirm) out.reset_pvp = true;
    if (confirm || cancel) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/// Every record of the session, newest first, in a card as tall as they are, or as
/// the page's rest, the table scrolling then.
void session_tab(const pvp::PvpSnapshot& p, AppActions& out) {
    const float room = fill_h(0.0f);
    if (p.feed.empty()) {
        // The empty state, centred in the page's rest.
        begin_card("##pvp_feed", ImVec2(0.0f, room));
    } else {
        CardOptions opts{};
        opts.auto_height = true;
        begin_card("##pvp_feed", ImVec2(0.0f, 0.0f), opts);
    }
    const char* reset_label = ICON_RESET "  Start over";
    begin_section_header(ICON_HISTORY, "THIS SESSION", button_width(reset_label, ButtonSize::Fit), colors::Danger);
    if (button(reset_label, ButtonKind::Secondary, ButtonSize::Fit)) ImGui::OpenPopup("##ConfirmPvpReset");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zero the tally and empty the list, here and on the overlay.");
    end_section_header();
    reset_dialog(out);
    if (p.session_start != 0) text_dim("Since %s.", common::local_clock(p.session_start).c_str());

    if (p.feed.empty()) {
        empty_state(ICON_SWORDS, "No kills, deaths or assists yet",
                    "Each shows here as it happens, with the other player and what it earned or cost.");
        end_card();
        return;
    }
    const Column cols[] = {
        {"Time", 52.0f, nullptr, 3},
        {"Result", 74.0f, nullptr, 0},
        {"Player", 0.0f,
         "Whom you killed or helped kill, or who killed you, as the game showed them then. A violet sparkle marks one "
         "who was transformed, with their transformation's tier.",
         0},
        {"Abyss rank", 150.0f, "Their rank in the Abyss, from the record the game sends of each player.", 4},
        {"GS", 50.0f, "Their gear score: the item level their record carries.", 5},
        {"CP", 70.0f, "Their combat power, as their character page shows it.", 2},
        {"Skill", 150.0f, "The killing blow: yours on a kill, theirs on a death, whoever's on an assist.", 6},
        {"Damage", 64.0f, "Dealt to them on a kill or an assist, taken from them on a death.", 1},
        {"RP", 64.0f, "The ranking points it earned or cost.", 1},
        {"AP", 64.0f, "The Abyss Points it earned.", 2},
        {"Legion", 110.0f, "The killer's legion, as the game named it: a death's alone.", 7},
        {"Map", 150.0f, nullptr, 8},
    };
    // What the card has left under what it holds already, less its bottom padding.
    const float left = room - ImGui::GetCursorPosY() - m(metrics::CardPad);
    const float table_h = std::min(fit_table_height(p.feed.size()), std::max(left, fit_table_height(2)));
    if (begin_table("##PvpFeed", cols, static_cast<int>(std::size(cols)), table_h)) {
        for (const pvp::PvpRecord& r : p.feed) {
            ImGui::TableNextRow();
            cell(0, colors::TextDim, common::local_clock(r.ts));
            if (ImGui::TableSetColumnIndex(1)) {
                ImGui::PushFont(bold_font());
                text_colored_u32(kind_color(r.kind), "%s%s", r.kind == pvp::PvpKind::Death ? ICON_SKULL " " : "",
                                 pvp_kind_label(r.kind));
                ImGui::PopFont();
            }
            player_cell(2, r.opponent.name.empty() ? std::string("?") : r.opponent.name, r.opponent.cls,
                        class_or(r.opponent.cls, colors::TextBody), false,
                        r.opponent.transformed ? transform_badge(r.opponent.transform_tier) : std::string());
            const std::string_view rank = game::abyss_rank_name(r.opponent.abyss_rank);
            cell(3, colors::Gold, rank.empty() ? std::string("-") : std::string(rank));
            cell(4, colors::TextBody, r.opponent.item_level != 0 ? format_grouped(r.opponent.item_level) : "-");
            cell(5, colors::TextBody, format_power(r.opponent.combat_power));
            if (r.skill != 0) {
                skill_cell(6, r.skill, colors::TextMuted);
            } else {
                cell(6, colors::TextDim, "-");
            }
            cell(7, colors::TextPrimary, r.damage != 0 ? format_amount(r.damage) : std::string("-"));
            if (r.damage != 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", format_grouped(r.damage).c_str());
            cell(8, r.has_ranking_points ? ranking_color(r.ranking_points) : colors::TextDim,
                 r.has_ranking_points       ? format_points(r.ranking_points)
                 : r.ranking_points_unknown ? std::string(kUnknownPoints)
                                            : std::string("-"));
            cell(9, r.has_abyss_points && r.abyss_points > 0 ? colors::AccentHover : colors::TextDim,
                 r.has_abyss_points       ? format_points(r.abyss_points)
                 : r.abyss_points_unknown ? std::string(kUnknownPoints)
                                          : std::string("-"));
            cell(10, colors::TextMuted, r.opponent.legion.empty() ? std::string("-") : r.opponent.legion);
            cell(11, colors::TextDim, r.map_id != 0 ? game::map_label(r.map_id) : std::string("-"));
        }
        ImGui::EndTable();
    }
    end_card();
}

void display_card(const AppFrameInput& in, AppActions& out) {
    begin_settings_card("##pvp_display", ICON_GAUGE, "WHAT IT SHOWS", colors::Violet);
    PvpSettings& v = in.settings->pvp;
    const PvpSettings def{};
    setting_switch("Points",
                   "The ranking points and Abyss Points the session earned and cost, beside the tally, and each "
                   "record's own.",
                   &v.show_points, out, Applies::Overlay);
    setting_switch("Damage", "The damage dealt to and taken from other players, with a bar that splits the two.",
                   &v.show_damage, out, Applies::Overlay);
    setting_switch("Latest records", "The latest kills, deaths and assists under the figures, newest first.",
                   &v.show_feed, out, Applies::Overlay);
    setting_slider("Records shown", "The most the overlay lists, as its height allows. The page has them all.",
                   &v.feed_rows, kMinPvpFeed, kMaxPvpFeed, def.feed_rows, "%d", out, Applies::Overlay);
    end_settings_card();
}

void source_card() {
    begin_settings_card("##pvp_how", ICON_INFO, "WHERE IT COMES FROM", colors::Accent);
    ImGui::PushTextWrapPos(0.0f);
    text_dim("The game tells you of each player who dies in view, and who killed them. A kill is yours when you "
             "struck the killing blow, a death when another player killed you, and an assist when an enemy you hit "
             "in the 30 seconds before dies to anyone else. Inside an arena or a dungeon the game names no killer, "
             "so the last hit before the death decides.");
    ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
    text_dim("The points are the change the game sends to your own totals in the same instant. A player's rank, "
             "gear score and combat power are what their record said as they came into view. Nothing is sent and "
             "nothing is looked up anywhere, and nothing is saved: the session starts with the meter, or with "
             "Start over.");
    ImGui::PopTextWrapPos();
    end_settings_card();
}

void overlay_card(const AppFrameInput& in, AppActions& out) {
    PvpSettings& v = in.settings->pvp;
    const PvpSettings def{};
    OverlayControls c;
    c.id = "##pvp_overlay";
    c.locked = &v.locked;
    c.opacity = &v.opacity;
    c.default_opacity = def.opacity;
    c.background_opacity = &v.background_opacity;
    c.default_background_opacity = def.background_opacity;
    c.scale = &v.scale;
    c.hide_when_game_unfocused = &v.hide_when_game_unfocused;
    c.reset_position = &out.reset_pvp_position;
    c.position_help = "Back to its spot under the ping overlay's.";
    c.conditions = [&] {
        setting_switch("Hide until something happens",
                       "Hidden until the session's first kill, death, assist or damage against another player.",
                       &v.hide_when_empty, out);
        setting_switch("Hide after a map change",
                       "Hidden each time you change map, and at start, until you next fight another player: a hit "
                       "either way, a kill, a death or an assist. Coming back to life on the same map is no change.",
                       &v.hide_after_map_change, out);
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

void render_pvp_page(const AppFrameInput& in, AppViewState&, AppActions& out) {
    render_plugin_header(in, out, plugins::PluginId::Pvp, plugin_icon(plugins::PluginId::Pvp),
                         "Your kills, deaths and assists against other players, and what they earned");
    if (in.settings == nullptr || render_plugin_disabled_gate(in, out, plugins::PluginId::Pvp)) return;
    const pvp::PvpSnapshot none{};
    const pvp::PvpSnapshot& p = in.snapshot != nullptr ? in.snapshot->pvp : none;
    figures(p);
    // The session first: the settings are a tab away, and the table has the page's height.
    const PageTab tabs[] = {
        {ICON_HISTORY, "Session", [&] { session_tab(p, out); }},
        {ICON_SLIDERS, "Settings", [&] { settings_tab(in, out); }},
    };
    render_tabs("##PvpTabs", tabs, std::size(tabs));
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
