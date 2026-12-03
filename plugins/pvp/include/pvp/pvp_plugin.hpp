#pragma once

#include "common/micros.hpp"
#include "game/plugin.hpp"
#include "protocol/events.hpp"
#include "pvp/pvp_tracker.hpp"

namespace aion2::pvp {

/**
 * @brief The PvP plugin: the local player's kills, deaths and assists against other
 * players this session, what each earned or cost, and a feed of them, for its
 * overlay and page.
 *
 * Fed by the pipeline like the others, on the same thread and the same capture
 * clock. Everything it shows the server sent on its own (PvpTracker): it asks no
 * one, the game least of all.
 */
class PvpPlugin final : public game::Plugin {
public:
    void on_event(const proto::ParsedEvent& event) override;
    /// Nothing runs on time alone.
    void tick(Micros /*now*/) override {}
    /// Starts the session over at `now`, as the page's Start over asks.
    void reset(Micros now) { m_tracker.reset(now); }
    /// Forgets everything: the plugin was switched off.
    void clear() { m_tracker.clear(); }

    [[nodiscard]] PvpSnapshot snapshot() const { return m_tracker.snapshot(); }
    [[nodiscard]] const PvpTracker& tracker() const noexcept { return m_tracker; }

private:
    PvpTracker m_tracker;
};

} // namespace aion2::pvp
