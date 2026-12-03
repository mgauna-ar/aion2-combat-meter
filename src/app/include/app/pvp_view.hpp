#pragma once

#include "app/app_settings.hpp"
#include "app/overlay_view.hpp"
#include "pipeline/pipeline.hpp"
#include "pvp/pvp_tracker.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace aion2::app {

/// One frame's inputs for the PvP overlay. The snapshot may be null before the first.
struct PvpFrameInput {
    const pipeline::LiveSnapshot* snapshot{nullptr};
    const PvpSettings* settings{nullptr};
    /// The settings' scale times the monitor's DPI scale.
    float scale{1.0f};
};

/// The side of a class emblem in the feed's rows, in pixels before the scale: what
/// the window's atlas holds the game's icons at (OverlayWindow::set_icon_px), so the
/// two-line rows' emblems are not stretched.
inline constexpr float kPvpEmblemPx = 26.0f;

/// "1,303,252": a figure grouped by thousands.
[[nodiscard]] std::string format_grouped(uint64_t value);

/// "+5,289", "-1,000", "0": points as the change they are.
[[nodiscard]] std::string format_points(int64_t points);

/// What a record shows for points it earned or cost by as much as is not known: a
/// change that came before the meter knew the total, started mid-map
/// (PvpRecord::ranking_points_unknown).
inline constexpr const char* kUnknownPoints = "?";

/// "3.00": kills over deaths, a session with none taken as one, so a clean run
/// reads as its kills.
[[nodiscard]] std::string format_kd(uint32_t kills, uint32_t deaths);

/// "KILL", "ASSIST", "DEATH".
[[nodiscard]] const char* pvp_kind_label(pvp::PvpKind kind) noexcept;

/// "3,169 GS · 204k CP": the opponent's item level (their gear score) and combat
/// power, each left out while not known; empty for neither, as for a killer the
/// kill notice alone named.
[[nodiscard]] std::string opponent_stats(const pvp::Opponent& opponent);

/// What the overlay draws, as data: no ImGui here, so the tests check it on the Mac.
struct PvpLayout {
    /// The records drawn, newest first: feed_rows of them at most, none with the
    /// feed off.
    std::vector<pvp::PvpRecord> rows;
    /// The header's points: show_points.
    bool points{false};
    /// Each row has a column for what it earned or cost: show_points, and a row
    /// drawn carries some, or a change of a size not known. The arena paid none.
    bool points_column{false};
    /// The line of damage dealt and taken: show_damage.
    bool damage{false};
    /// The local player's share of the damage exchanged, 0 to 1, where the bar
    /// splits: one half with none either way.
    float dealt_share{0.5f};
    /// The session has nothing yet: no kill, death or assist, and no damage dealt
    /// or taken. Its hide_when_empty hides it then.
    bool empty{true};
};

[[nodiscard]] PvpLayout pvp_layout(const pvp::PvpSnapshot& pvp, const PvpSettings& settings);

/// Draws the PvP overlay into the frame the caller has begun: a header to drag it by
/// while unlocked, then the session's kills, deaths and assists in large figures,
/// the ranking and Abyss Points they earned at the right, the damage dealt and
/// taken over a bar that splits them, and the latest records, each with the other
/// player's emblem, name, Abyss rank, gear score and combat power, what it earned
/// and the damage. A no-op where ImGui is not built (HAVE_IMGUI unset).
OverlayActions draw_pvp(const PvpFrameInput& input);

} // namespace aion2::app
