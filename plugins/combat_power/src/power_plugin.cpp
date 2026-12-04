#include "combat_power/power_plugin.hpp"

#include <variant>

namespace aion2::combat_power {

void PowerPlugin::on_event(const proto::ParsedEvent& event) {
    if (const auto* identity = std::get_if<proto::Identity>(&event.event)) {
        m_tracker.on_identity(*identity, event.connection, event.ts);
    } else if (const auto* cast = std::get_if<proto::SkillCast>(&event.event)) {
        m_tracker.on_cast(*cast, event.connection, event.ts);
    } else if (const auto* damage = std::get_if<proto::Damage>(&event.event)) {
        m_tracker.on_damage(*damage, event.connection, event.ts);
    } else if (const auto* values = std::get_if<proto::RemainingHp>(&event.event)) {
        m_tracker.on_values(*values, event.connection);
    } else if (const auto* position = std::get_if<proto::Position>(&event.event)) {
        m_tracker.on_position(*position, event.connection, event.ts);
    } else if (const auto* effect = std::get_if<proto::BuffApplied>(&event.event)) {
        m_tracker.on_effect(*effect, event.connection, event.ts);
    } else if (const auto* removed = std::get_if<proto::BuffRemoved>(&event.event)) {
        m_tracker.on_effect_removed(*removed, event.connection);
    } else if (const auto* war = std::get_if<proto::WarMode>(&event.event)) {
        m_tracker.on_war_mode(*war, event.connection);
    } else if (const auto* beat = std::get_if<proto::Heartbeat>(&event.event)) {
        m_tracker.on_heartbeat(beat->server_ms, event.ts);
    } else if (const auto* roster = std::get_if<proto::PartyRoster>(&event.event)) {
        m_tracker.on_party(*roster);
    } else if (const auto* left = std::get_if<proto::LeftView>(&event.event)) {
        m_tracker.on_left_view(*left, event.connection);
    } else if (const auto* map = std::get_if<proto::MapLoad>(&event.event)) {
        m_tracker.on_map_load(*map, event.connection, event.ts);
    }
}

} // namespace aion2::combat_power
