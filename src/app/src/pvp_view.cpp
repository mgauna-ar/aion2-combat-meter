#include "app/pvp_view.hpp"

#include "app/display_format.hpp"
#include "app/imgui_guard.hpp"
#include "app/power_view.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace aion2::app {

namespace {

/// " · ", between two facts on one line. Escaped: the source stays ASCII.
const char* const kDot = " \xC2\xB7 ";

} // namespace

std::string format_grouped(uint64_t value) {
    std::string digits = std::to_string(value);
    for (size_t at = digits.size(); at > 3;) {
        at -= 3;
        digits.insert(at, ",");
    }
    return digits;
}

std::string format_points(int64_t points) {
    if (points == 0) return "0";
    // The magnitude, without negating the least int64_t.
    const uint64_t magnitude =
        points < 0 ? static_cast<uint64_t>(-(points + 1)) + 1 : static_cast<uint64_t>(points);
    return (points < 0 ? "-" : "+") + format_grouped(magnitude);
}

std::string format_kd(uint32_t kills, uint32_t deaths) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(kills) / static_cast<double>(std::max(deaths, 1u)));
    return buf;
}

const char* pvp_kind_label(pvp::PvpKind kind) noexcept {
    switch (kind) {
        case pvp::PvpKind::Kill: return "KILL";
        case pvp::PvpKind::Death: return "DEATH";
        case pvp::PvpKind::Assist: return "ASSIST";
    }
    return "";
}

std::string opponent_stats(const pvp::Opponent& o) {
    std::string out = format_gear_score(o.item_level);
    if (o.combat_power != 0) {
        if (!out.empty()) out += kDot;
        out += format_power_short(o.combat_power) + " CP";
    }
    return out;
}

PvpLayout pvp_layout(const pvp::PvpSnapshot& p, const PvpSettings& s) {
    PvpLayout layout;
    layout.points = s.show_points;
    layout.damage = s.show_damage;
    if (p.damage_dealt != 0 || p.damage_taken != 0) {
        const double dealt = static_cast<double>(p.damage_dealt);
        layout.dealt_share = static_cast<float>(dealt / (dealt + static_cast<double>(p.damage_taken)));
    }
    layout.empty = p.empty() && p.damage_dealt == 0 && p.damage_taken == 0;
    if (s.show_feed) {
        const size_t n = std::min(p.feed.size(), static_cast<size_t>(std::max(s.feed_rows, 0)));
        layout.rows.assign(p.feed.begin(), p.feed.begin() + static_cast<std::ptrdiff_t>(n));
    }
    layout.points_column = layout.points && std::any_of(layout.rows.begin(), layout.rows.end(), [](const pvp::PvpRecord& r) {
                               return r.has_ranking_points || r.has_abyss_points || r.ranking_points_unknown ||
                                      r.abyss_points_unknown;
                           });
    return layout;
}

} // namespace aion2::app

#ifdef HAVE_IMGUI

#include "app/game_icons.hpp"
#include "app/overlay_chrome.hpp"
#include "app/ui/icons.hpp"
#include "game/abyss_ranks.hpp"
#include "game/skill_names.hpp"

namespace aion2::app {

using chrome::rgba;
using chrome::u32;

namespace {

/// A death's label: a skull, as the meter's rows mark one.
const char* const kDeathLabel = ICON_SKULL " DEATH";

Rgb kind_color(pvp::PvpKind kind) noexcept {
    switch (kind) {
        case pvp::PvpKind::Kill: return colors::Good;
        case pvp::PvpKind::Death: return colors::Death;
        case pvp::PvpKind::Assist: return colors::Accent;
    }
    return colors::Text;
}

/// Ranking points gained in green, lost in red; none dim.
Rgb ranking_color(int64_t points) noexcept {
    return points > 0 ? colors::Good : points < 0 ? colors::Death : colors::TextDim;
}

/// Abyss Points, which a death never costs, in the accent: apart from the ranking
/// points beside them.
Rgb abyss_color(int64_t points) noexcept {
    return points > 0 ? chrome::lighten(colors::Accent, 0.25f) : points < 0 ? colors::Death : colors::TextDim;
}

/// A figure of the header, in the display font, over its caption.
struct Figure {
    std::string value;
    const char* caption;
    Rgb color;
};

float figure_width(const Figure& f) {
    float value_w = 0.0f;
    {
        const chrome::DisplayScope display;
        value_w = ImGui::CalcTextSize(f.value.c_str()).x;
    }
    const chrome::CaptionScope caption;
    return std::max(value_w, ImGui::CalcTextSize(f.caption).x);
}

/// `f` with its edge at `x`: its left edge, or with `right` its right edge.
void draw_figure(ImDrawList* dl, const Figure& f, float x, float y, float display_h, bool right) {
    {
        const chrome::DisplayScope display;
        if (right) chrome::text_right(dl, x, y, u32(f.color), f.value);
        else dl->AddText(ImVec2(x, y), u32(f.color), f.value.c_str());
    }
    const chrome::CaptionScope caption;
    if (right) chrome::text_right(dl, x, y + display_h, u32(colors::TextDim), f.caption);
    else dl->AddText(ImVec2(x, y + display_h), u32(colors::TextDim), f.caption);
}

/// The session's kills, deaths and assists at the left, and the points they earned
/// at the right edge: the Abyss Points go first where there is no room for both.
void draw_summary(const pvp::PvpSnapshot& p, const PvpLayout& layout, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float display_h = 0.0f;
    {
        const chrome::DisplayScope display;
        display_h = ImGui::GetTextLineHeight();
    }
    float caption_h = 0.0f;
    {
        const chrome::CaptionScope caption;
        caption_h = ImGui::GetTextLineHeight();
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, display_h + caption_h));
    if (width <= 0.0f) return;

    const float gap = 14.0f * scale;
    const Figure tally[] = {
        {std::to_string(p.kills), "KILLS", colors::Good},
        {std::to_string(p.deaths), "DEATHS", colors::Death},
        {std::to_string(p.assists), "ASSISTS", colors::Text},
    };
    float x = origin.x;
    for (const Figure& f : tally) {
        draw_figure(dl, f, x, origin.y, display_h, false);
        x += figure_width(f) + gap;
    }
    if (!layout.points) return;
    const Figure ranking{format_points(p.ranking_points_gained), "RANKING PTS", ranking_color(p.ranking_points_gained)};
    const Figure abyss{format_points(p.abyss_points_gained), "ABYSS PTS", abyss_color(p.abyss_points_gained)};
    const float ranking_w = figure_width(ranking);
    const float abyss_w = figure_width(abyss);
    const float right = origin.x + width;
    const float room = right - x;
    if (ranking_w + gap + abyss_w <= room) {
        draw_figure(dl, abyss, right, origin.y, display_h, true);
        draw_figure(dl, ranking, right - abyss_w - gap, origin.y, display_h, true);
    } else if (ranking_w <= room) {
        draw_figure(dl, ranking, right, origin.y, display_h, true);
    }
}

/// "DEALT 1.23M" at the left and "456k TAKEN" at the right, over a bar split where
/// the one ends and the other begins: the damage dealt in green from the left, the
/// damage taken in red from the right.
void draw_damage(const pvp::PvpSnapshot& p, const PvpLayout& layout, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float line = ImGui::GetTextLineHeight();
    const float bar_h = 5.0f * scale;
    const float gap = 3.0f * scale;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, line + gap + bar_h));
    if (width <= 0.0f) return;

    const float drop = chrome::caption_drop();
    const float label_gap = 5.0f * scale;
    const std::string dealt = format_amount(p.damage_dealt);
    const std::string taken = format_amount(p.damage_taken);
    float left = origin.x;
    float right = origin.x + width;
    {
        const chrome::CaptionScope caption;
        dl->AddText(ImVec2(left, origin.y + drop), u32(colors::TextDim), "DEALT");
        left += ImGui::CalcTextSize("DEALT").x + label_gap;
        chrome::text_right(dl, right, origin.y + drop, u32(colors::TextDim), "TAKEN");
        right -= ImGui::CalcTextSize("TAKEN").x + label_gap;
    }
    {
        const chrome::BoldScope bold;
        dl->AddText(ImVec2(left, origin.y), u32(p.damage_dealt != 0 ? colors::Text : colors::TextDim), dealt.c_str());
        chrome::text_right(dl, right, origin.y, u32(p.damage_taken != 0 ? colors::Text : colors::TextDim), taken);
    }

    const ImVec2 b0(origin.x, origin.y + line + gap);
    const ImVec2 b1(origin.x + width, b0.y + bar_h);
    const float rounding = bar_h * 0.5f;
    dl->AddRectFilled(b0, b1, u32(colors::Text, 0.08f), rounding);
    if (p.damage_dealt == 0 && p.damage_taken == 0) return;
    // A hair of the track between the two, where both have some.
    const float split = b0.x + width * layout.dealt_share;
    const float hair = p.damage_dealt != 0 && p.damage_taken != 0 ? 1.0f * scale : 0.0f;
    if (p.damage_dealt != 0) {
        dl->AddRectFilled(b0, ImVec2(std::max(b0.x + 1.0f, split - hair), b1.y), u32(colors::Good, 0.85f), rounding,
                          p.damage_taken != 0 ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersAll);
    }
    if (p.damage_taken != 0) {
        dl->AddRectFilled(ImVec2(std::min(b1.x - 1.0f, split + hair), b0.y), b1, u32(colors::Live, 0.85f), rounding,
                          p.damage_dealt != 0 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersAll);
    }
}

/// The widths the rows share, so their columns line up: what each record was and
/// its damage at the right edge, and what it earned left of that.
struct FeedColumns {
    float result{0.0f};
    float points{0.0f};
};

std::string damage_text(const pvp::PvpRecord& r) { return r.damage != 0 ? format_amount(r.damage) : std::string("-"); }

FeedColumns feed_columns(const PvpLayout& layout) {
    FeedColumns c;
    {
        const chrome::CaptionScope caption;
        c.result = std::max({ImGui::CalcTextSize("KILL").x, ImGui::CalcTextSize("ASSIST").x,
                             ImGui::CalcTextSize(kDeathLabel).x});
    }
    for (const pvp::PvpRecord& r : layout.rows) {
        c.result = std::max(c.result, chrome::bold_text_width(damage_text(r)));
        if (!layout.points_column) continue;
        if (r.has_ranking_points) {
            c.points = std::max(c.points, chrome::bold_text_width(format_points(r.ranking_points) + " RP"));
        } else if (r.ranking_points_unknown) {
            c.points = std::max(c.points, chrome::bold_text_width(kUnknownPoints + std::string(" RP")));
        }
        if (r.has_abyss_points) {
            c.points = std::max(c.points, ImGui::CalcTextSize((format_points(r.abyss_points) + " AP").c_str()).x);
        } else if (r.abyss_points_unknown) {
            c.points = std::max(c.points, ImGui::CalcTextSize((kUnknownPoints + std::string(" AP")).c_str()).x);
        }
    }
    return c;
}

/// A row's height: two lines, and a little room above and below them.
float record_height(float scale) { return 2.0f * ImGui::GetTextLineHeight() + 8.0f * scale; }

/// One record across the content width, two lines high, tinted by what it was:
/// - the other player's emblem;
/// - their name in bold, a violet badge after it when they were transformed, their
///   Abyss rank after that in gold, and under them their gear score and combat power
///   (the killing skill, for a killer the notice alone named);
/// - what it earned or cost: the ranking points over the Abyss Points;
/// - at the right edge, KILL, ASSIST or DEATH over the damage exchanged with them.
void draw_record(const pvp::PvpRecord& r, const PvpLayout& layout, const FeedColumns& cols, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float line = ImGui::GetTextLineHeight();
    const float row_h = record_height(scale);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, row_h));
    if (width <= 0.0f) return;

    const ImVec2 row_max(origin.x + width, origin.y + row_h);
    const Rgb tint = kind_color(r.kind);
    const float rounding = 4.0f * scale;
    dl->AddRectFilled(origin, row_max, u32(tint, r.kind == pvp::PvpKind::Assist ? 0.08f : 0.12f), rounding);
    dl->AddRectFilled(origin, ImVec2(origin.x + 3.0f * scale, row_max.y), u32(tint, 0.90f), rounding,
                      ImDrawFlags_RoundCornersLeft);

    const float pad = 7.0f * scale;
    const float y1 = origin.y + (row_h - 2.0f * line) * 0.5f;
    const float y2 = y1 + line;
    const float drop = chrome::caption_drop();
    const float emblem = std::min(kPvpEmblemPx * scale, row_h - 4.0f * scale);
    const float emblem_x = origin.x + pad;
    const int icon = class_icon(r.opponent.cls);
    if (icon != kNoIcon) draw_icon(dl, icon, emblem_x, origin.y + (row_h - emblem) * 0.5f, emblem, 1.0f, 3.0f * scale);
    const float name_x = emblem_x + emblem + pad;

    // What it was, over the damage.
    const float right = row_max.x - pad;
    {
        const chrome::CaptionScope caption;
        chrome::text_right(dl, right, y1 + drop, u32(chrome::lighten(tint, 0.15f)),
                           r.kind == pvp::PvpKind::Death ? kDeathLabel : pvp_kind_label(r.kind));
    }
    {
        const chrome::BoldScope bold;
        chrome::text_right(dl, right, y2, u32(r.damage != 0 ? colors::Text : colors::TextDim), damage_text(r));
    }
    float middle_end = right - cols.result - pad;
    if (layout.points_column) {
        if (r.has_ranking_points) {
            const chrome::BoldScope bold;
            chrome::text_right(dl, middle_end, y1, u32(ranking_color(r.ranking_points)),
                               format_points(r.ranking_points) + " RP");
        } else if (r.ranking_points_unknown) {
            const chrome::BoldScope bold;
            chrome::text_right(dl, middle_end, y1, u32(colors::TextDim), kUnknownPoints + std::string(" RP"));
        }
        if (r.has_abyss_points) {
            chrome::text_right(dl, middle_end, y2, u32(abyss_color(r.abyss_points)), format_points(r.abyss_points) + " AP");
        } else if (r.abyss_points_unknown) {
            chrome::text_right(dl, middle_end, y2, u32(colors::TextDim), kUnknownPoints + std::string(" AP"));
        }
        middle_end -= cols.points + pad;
    }

    const float middle_w = middle_end - name_x;
    if (middle_w <= 0.0f) return;
    // A transformed opponent's badge is never left out: the name is cut for it, and
    // the rank goes first.
    const float gap = 6.0f * scale;
    const std::string badge = r.opponent.transformed ? transform_badge(r.opponent.transform_tier) : std::string();
    const float badge_w = badge.empty() ? 0.0f : chrome::bold_text_width(badge);
    const float badge_room = badge.empty() ? 0.0f : badge_w + gap;
    float name_w = 0.0f;
    {
        const chrome::BoldScope bold;
        const std::string name = chrome::fit(r.opponent.name.empty() ? std::string("?") : r.opponent.name,
                                             std::max(middle_w - badge_room, 0.0f));
        name_w = ImGui::CalcTextSize(name.c_str()).x;
        dl->AddText(ImVec2(name_x, y1), u32(colors::Text), name.c_str());
        if (!badge.empty()) {
            dl->AddText(ImVec2(name_x + name_w + gap, y1), u32(chrome::lighten(colors::Transform, 0.15f)),
                        badge.c_str());
        }
    }
    const std::string_view rank = game::abyss_rank_name(r.opponent.abyss_rank);
    if (!rank.empty()) {
        const chrome::CaptionScope caption;
        const float rank_x = name_x + name_w + gap + badge_room;
        const float room = middle_end - rank_x;
        if (room > 2.0f * ImGui::CalcTextSize("...").x) {
            const std::string text = chrome::fit(std::string(rank), room);
            dl->AddText(ImVec2(rank_x, y1 + drop), u32(chrome::lighten(colors::Warn, 0.10f)), text.c_str());
        }
    }
    std::string stats = opponent_stats(r.opponent);
    if (stats.empty() && r.skill != 0) stats = game::skill_label(r.skill);
    if (!stats.empty()) {
        const std::string text = chrome::fit(stats, middle_w);
        dl->AddText(ImVec2(name_x, y2), u32(colors::TextDim), text.c_str());
    }
}

} // namespace

OverlayActions draw_pvp(const PvpFrameInput& in) {
    OverlayActions out;
    const PvpSettings defaults{};
    const PvpSettings& s = in.settings != nullptr ? *in.settings : defaults;
    const float scale = in.scale;
    const bool interactive = !s.locked;

    if (chrome::begin("##aion2pvp", s.background_opacity, scale, interactive)) {
        // Header, while it can be moved: a title and the buttons. Locked, the window
        // is only its figures and feed.
        if (interactive) {
            ImGui::TextColored(rgba(colors::TextDim), "PVP");
            chrome::HeaderButtons buttons;
            buttons.scale = scale;
            buttons.app_tooltip = "Open the app: the whole session and the PvP settings are on its page.";
            buttons.lock_tooltip = "Click-through and fixed in place. Unlock it in the app.";
            chrome::finish_header(buttons, out);
        }

        const pvp::PvpSnapshot none{};
        const pvp::PvpSnapshot& p = in.snapshot != nullptr ? in.snapshot->pvp : none;
        const PvpLayout layout = pvp_layout(p, s);
        draw_summary(p, layout, scale);
        if (layout.damage) {
            ImGui::Dummy(ImVec2(0.0f, 1.0f * scale));
            draw_damage(p, layout, scale);
        }
        if (s.show_feed) {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (!layout.rows.empty()) {
                const FeedColumns cols = feed_columns(layout);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(chrome::item_spacing(scale).x, 3.0f * scale));
                for (const pvp::PvpRecord& r : layout.rows) {
                    // Whole rows only: the ones the window has no room for wait on the page.
                    if (ImGui::GetContentRegionAvail().y < record_height(scale)) break;
                    draw_record(r, layout, cols, scale);
                }
                ImGui::PopStyleVar();
            } else if (interactive) {
                // Nothing yet is said only while it can be moved: locked, the figures
                // say it.
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(rgba(colors::TextDim), "No kills, deaths or assists yet.");
                ImGui::PopTextWrapPos();
            }
        }

        if (interactive) out.resize_grip = chrome::resize_grip(scale);
    }
    chrome::end();
    return out;
}

} // namespace aion2::app

#else // !HAVE_IMGUI

namespace aion2::app {

OverlayActions draw_pvp(const PvpFrameInput&) { return {}; }

} // namespace aion2::app

#endif
