#include "combat_power/power_tracker.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace aion2::combat_power {

namespace {

/// The game's units to a metre.
constexpr float kUnitsPerMetre = 100.0f;

[[nodiscard]] float metres_between(const proto::Point& a, const proto::Point& b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) / kUnitsPerMetre;
}

/// What a list orders a player by: a row's fields, or a player's worked out once
/// without copying their name.
struct ListKey {
    bool threat{false};
    uint32_t combat_power{0};
    /// Negative for none known.
    float distance_m{-1.0f};
    std::string_view name;
    EntityId id{0};
};

[[nodiscard]] bool before(const ListKey& a, const ListKey& b, ListOrder order) noexcept {
    if (order.threats_first && a.threat != b.threat) return a.threat;
    if (order.by_distance) {
        const bool a_known = a.distance_m >= 0.0f;
        const bool b_known = b.distance_m >= 0.0f;
        if (a_known != b_known) return a_known;
        if (a_known && a.distance_m != b.distance_m) return a.distance_m < b.distance_m;
    }
    if (a.combat_power != b.combat_power) return a.combat_power > b.combat_power;
    if (a.name != b.name) return a.name < b.name;
    return a.id < b.id;
}

/// Every order the view can list in, the first the snapshot's own.
constexpr ListOrder kOrders[] = {{false, true}, {false, false}, {true, true}, {true, false}};

} // namespace

bool listed_before(const PowerRow& a, const PowerRow& b, ListOrder order) noexcept {
    return before(ListKey{a.threat, a.combat_power, a.distance_m, a.name, a.id},
                  ListKey{b.threat, b.combat_power, b.distance_m, b.name, b.id}, order);
}

std::vector<PowerRow> PowerSnapshot::list(bool only_enemies, ListOrder order, size_t count) const {
    std::vector<PowerRow> rows = only_enemies ? enemies : players;
    const size_t shown = std::min({rows.size(), count, PowerTracker::kMaxListed});
    std::partial_sort(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(shown), rows.end(),
                      [&](const PowerRow& a, const PowerRow& b) { return listed_before(a, b, order); });
    rows.resize(shown);
    return rows;
}

void PowerTracker::follow_book(const game::BookChange& change, EntityId named, Micros ts) {
    if (change.ignored) return;
    // Another server's ids: no one here is who they were.
    if (change.forgot_all) {
        m_target = 0;
        m_has_local_position = false;
    }
    // Another id is another map's: where they stood there says nothing here.
    if (change.local_changed) m_has_local_position = false;
    if (change.removed != 0 && change.removed == m_target) m_target = 0;
    // The id has passed to someone else; or the target came back under it.
    const EntityId target = m_target;
    if (change.replaced && target == named) m_target = 0;
    if (change.moved_from != 0 && change.moved_from == target) m_target = named;
    if (change.new_map) {
        if (!m_book.contains(m_target)) m_target = 0;
        // Theirs too can come ahead of the load: their own record does.
        if (m_local_at_ts + kEarlyArrival < ts) m_has_local_position = false;
    }
}

void PowerTracker::on_identity(const proto::Identity& identity, uint32_t connection, Micros ts) {
    const game::BookChange change = m_book.on_identity(identity, connection, ts);
    follow_book(change, identity.id, ts);
    if (!change.ignored && identity.own && identity.has_position) place_local(identity.position, ts);
}

PowerRow PowerTracker::row_of(const game::MapPlayer& player, Micros now) {
    PowerRow row;
    row.id = player.id;
    row.name = player.name;
    row.server = player.server;
    row.cls = player.cls;
    row.combat_power = player.combat_power;
    row.dead = player.dead;
    row.abyss_rank = player.abyss_rank;
    row.level = player.level;
    row.item_level = player.item_level;
    row.transformed = player.transformed_at(now);
    if (row.transformed) row.transform_tier = player.transform_tier;
    return row;
}

bool PowerTracker::threat(const game::MapPlayer& player, bool measurable) const {
    if (player.dead || m_book.enemy_by(player) == EnemyBy::None) return false;
    if (!measurable || !player.has_position) return true;
    return metres_between(player.at, m_local_at) <= kEnemyRange;
}

bool PowerTracker::local_stale(Micros now) const noexcept {
    if (!m_has_local_position) return false;
    const Micros age = now > m_local_at_ts ? now - m_local_at_ts : 0;
    // Flying, the last position is a hundred metres behind within two seconds.
    return age > (m_local_speed > kFastSpeed ? kFastPositionStaleAfter : kPositionStaleAfter);
}

void PowerTracker::on_party(const proto::PartyRoster& roster) { m_book.on_party(roster); }

void PowerTracker::place_local(const proto::Point& at, Micros ts) {
    if (!m_has_local_position) {
        m_speed_from = at;
        m_speed_from_ts = ts;
        m_local_speed = 0.0f;
    } else if (ts >= m_speed_from_ts + kSpeedWindow) {
        const float seconds = static_cast<float>(ts - m_speed_from_ts) / static_cast<float>(kMicrosPerSecond);
        m_local_speed = metres_between(at, m_speed_from) / seconds;
        m_speed_from = at;
        m_speed_from_ts = ts;
    }
    m_has_local_position = true;
    m_local_at = at;
    m_local_at_ts = ts;
}

void PowerTracker::on_position(const proto::Position& position, uint32_t connection, Micros ts) {
    m_book.on_position(position, connection);
    if (m_book.current(connection) && position.id != 0 && position.id == m_book.local()) place_local(position.at, ts);
}

void PowerTracker::on_effect(const proto::BuffApplied& effect, uint32_t connection, Micros ts) {
    m_book.on_effect(effect, connection, ts);
    // A record's listed effects say where no one stands now.
    if (effect.listed || !m_book.current(connection)) return;
    if (effect.caster != 0 && effect.caster == m_book.local()) place_local(effect.caster_position, ts);
}

void PowerTracker::on_effect_removed(const proto::BuffRemoved& removed, uint32_t connection) {
    m_book.on_effect_removed(removed, connection);
}

void PowerTracker::on_values(const proto::RemainingHp& values, uint32_t connection) {
    follow_book(m_book.on_values(values, connection), values.id, 0);
}

void PowerTracker::on_left_view(const proto::LeftView& left, uint32_t connection) {
    follow_book(m_book.on_left_view(left, connection), left.id, 0);
}

void PowerTracker::aim(EntityId target, Micros ts) {
    m_target = target;
    m_target_at = ts;
}

void PowerTracker::on_cast(const proto::SkillCast& cast, uint32_t connection, Micros ts) {
    m_book.on_cast(cast, connection);
    // Another connection's ids are another map's: its caster is someone else here.
    if (!m_book.current(connection)) return;
    const EntityId local = m_book.local();
    if (local == 0 || cast.caster != local || !cast.pressed) return;
    // A self-cast says nothing of the target.
    if (cast.target == 0 || cast.target == local) return;
    if (m_book.contains(cast.target)) aim(cast.target, ts);
    else m_target = 0;
}

void PowerTracker::on_damage(const proto::Damage& damage, uint32_t connection, Micros ts) {
    m_book.on_damage(damage, connection);
    if (!m_book.current(connection)) return;
    const EntityId local = m_book.local();
    if (local == 0 || damage.actor != local || damage.target == local) return;
    // An area skill hits monsters around a player too: only a press lets go.
    if (!m_book.contains(damage.target)) return;
    // 04 38 carries heals too, and a passive's or a spirit's heal on an ally is no
    // aim: a hit names an enemy, and on anyone else only renews the target.
    if (m_book.hostile(damage.target) || damage.target == m_target) aim(damage.target, ts);
}

void PowerTracker::on_map_load(const proto::MapLoad& map, uint32_t connection, Micros ts) {
    follow_book(m_book.on_map_load(map, connection, ts), 0, ts);
}

void PowerTracker::clear() { *this = PowerTracker{}; }

std::vector<PowerRow> PowerTracker::all_enemies(Micros now) const {
    std::vector<PowerRow> out;
    for (const auto& entry : m_book.players()) {
        const EnemyBy by = m_book.enemy_by(entry.second);
        if (by == EnemyBy::None) continue;
        PowerRow row = row_of(entry.second, now);
        row.enemy_by = by;
        row.hostile = true;
        out.push_back(std::move(row));
    }
    return out;
}

PowerSnapshot PowerTracker::snapshot(Micros now) const {
    PowerSnapshot s;
    s.map_id = m_book.map_id();
    s.in_view = static_cast<uint32_t>(m_book.size());
    s.has_local_position = m_book.local() != 0 && m_has_local_position;
    if (s.has_local_position) s.local_position_age = now > m_local_at_ts ? now - m_local_at_ts : 0;
    s.local_position_stale = s.has_local_position && local_stale(now);
    // Distances, the range and the nearest only from a position worth measuring from.
    const bool measurable = s.has_local_position && !s.local_position_stale;

    // A row with its distance worked out: only for the few a snapshot carries.
    const auto full_row = [&](const game::MapPlayer& player) {
        PowerRow row = row_of(player, now);
        row.enemy_by = m_book.enemy_by(player);
        row.hostile = row.enemy_by != EnemyBy::None;
        row.threat = threat(player, measurable);
        if (measurable && player.has_position) row.distance_m = metres_between(player.at, m_local_at);
        return row;
    };
    if (m_target != 0 && now <= m_target_at + kTargetMemory) {
        if (const game::MapPlayer* target = m_book.find(m_target)) s.target = full_row(*target);
    }

    // Each player as a list sees them, worked out once: a town's crowd is sorted by
    // these, its names not copied.
    struct Ranked {
        const game::MapPlayer* player;
        ListKey key;
        EnemyBy by;
    };
    std::vector<Ranked> everyone;
    everyone.reserve(m_book.size());
    for (const auto& entry : m_book.players()) {
        const game::MapPlayer& player = entry.second;
        const float distance = measurable && player.has_position ? metres_between(player.at, m_local_at) : -1.0f;
        everyone.push_back(Ranked{
            &player, ListKey{threat(player, measurable), player.combat_power, distance, player.name, player.id},
            m_book.enemy_by(player)});
    }
    s.hostile_in_view = static_cast<uint32_t>(
        std::count_if(everyone.begin(), everyone.end(), [](const Ranked& r) { return r.key.threat; }));
    s.transformed_threats = static_cast<uint32_t>(std::count_if(everyone.begin(), everyone.end(), [&](const Ranked& r) {
        return r.key.threat && r.player->transformed_at(now);
    }));

    // Of a crowd, the first kMaxListed in each order the view can pick: cut in one
    // order and sorted in another, a list loses the rows that lead the second (the
    // nearest enemy, cut for being the weakest). Enemies lead the orders that put the
    // threats first, so no crowd of allies hides one.
    const auto listable = [now](std::vector<Ranked>& rows) {
        const auto cut = static_cast<std::ptrdiff_t>(std::min(rows.size(), kMaxListed));
        std::vector<Ranked> kept;
        kept.reserve(static_cast<size_t>(cut) * std::size(kOrders));
        for (const ListOrder order : kOrders) {
            std::partial_sort(rows.begin(), rows.begin() + cut, rows.end(),
                              [&](const Ranked& a, const Ranked& b) { return before(a.key, b.key, order); });
            kept.insert(kept.end(), rows.begin(), rows.begin() + cut);
        }
        std::sort(kept.begin(), kept.end(),
                  [](const Ranked& a, const Ranked& b) { return before(a.key, b.key, kOrders[0]); });
        kept.erase(std::unique(kept.begin(), kept.end(),
                               [](const Ranked& a, const Ranked& b) { return a.player == b.player; }),
                   kept.end());
        std::vector<PowerRow> out;
        out.reserve(kept.size());
        for (const Ranked& r : kept) {
            PowerRow row = row_of(*r.player, now);
            row.enemy_by = r.by;
            row.hostile = r.by != EnemyBy::None;
            row.threat = r.key.threat;
            row.distance_m = r.key.distance_m;
            out.push_back(std::move(row));
        }
        return out;
    };
    s.players = listable(everyone);

    // The enemies on their own: a crowd's cut keeps those that lead, not those out
    // of range or dead, who still have their red name.
    std::vector<Ranked> enemies;
    std::copy_if(everyone.begin(), everyone.end(), std::back_inserter(enemies),
                 [](const Ranked& r) { return r.by != EnemyBy::None; });
    s.enemies_in_view = static_cast<uint32_t>(enemies.size());
    s.enemies = listable(enemies);
    return s;
}

} // namespace aion2::combat_power
