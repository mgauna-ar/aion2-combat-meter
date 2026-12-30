#include "game/player_book.hpp"

#include "game/map_names.hpp"
#include "game/skill_names.hpp"

#include <string>

namespace aion2::game {

namespace {

/// What was known of a transformation, gone: it ended, or a record says there is none.
void end_transform(MapPlayer& player) noexcept {
    player.transformed = false;
    player.transform_tier = 0;
    player.transform_effect = 0;
    player.transform_instance = 0;
    player.transform_until = 0;
}

} // namespace

std::string PlayerBook::character_key(const std::string& name, uint16_t server) {
    return name + '@' + std::to_string(server);
}

bool PlayerBook::follow(uint32_t connection, BookChange& change) {
    if (!m_has_connection) {
        m_has_connection = true;
        m_connection = connection;
        return true;
    }
    if (connection < m_connection) return false;
    if (connection > m_connection) {
        // Another server's ids: no one here is who they were. The local player's
        // comes with their own record, or their own values.
        m_connection = connection;
        m_players.clear();
        m_local = 0;
        m_map_id = 0;
        m_local_side = 0;
        m_fought.clear();
        change.forgot_all = true;
    }
    return true;
}

BookChange PlayerBook::on_identity(const proto::Identity& identity, uint32_t connection, Micros ts) {
    BookChange change;
    // A scan's look-alike pairs a name with some other number.
    if (identity.id == 0 || identity.scanned || !follow(connection, change)) {
        change.ignored = true;
        return change;
    }
    if (identity.own) {
        if (m_local != identity.id) change.local_changed = true;
        m_local = identity.id;
        if (identity.faction != 0) m_local_faction = identity.faction;
        // The map's: none off the Abyss, so every own record says it.
        m_local_side = identity.side;
        m_local_record_ts = ts;
        // The id was someone else's on the map before.
        if (m_players.erase(identity.id) != 0) change.removed = identity.id;
        return change;
    }
    if (identity.id == m_local) {
        m_local = 0;
        change.local_changed = true;
    }
    if (identity.name.empty()) return change;

    // The same character under a new id: they left and came back, and what was
    // known of them comes along.
    MapPlayer carried;
    EntityId moved_from = 0;
    std::erase_if(m_players, [&](const auto& entry) {
        const MapPlayer& p = entry.second;
        if (entry.first == identity.id || p.name != identity.name || p.server != identity.server) return false;
        carried = p;
        moved_from = entry.first;
        return true;
    });

    const auto found = m_players.find(identity.id);
    if (found == m_players.end() && m_players.size() >= kMaxPlayers) return change;
    change.moved_from = moved_from;
    MapPlayer& player = found == m_players.end() ? m_players[identity.id] : found->second;
    const bool same = player.name == identity.name && player.server == identity.server;
    if (!same) {
        // The id has passed to someone else.
        change.replaced = true;
        player = moved_from != 0 ? carried : MapPlayer{};
        // Back in view: whatever killed them before, they were sent again.
        player.dead = false;
        // Where the last holder of the id stood is not where this one does, nor is
        // their faction this one's.
        player.has_position = false;
        player.faction = 0;
    }
    player.id = identity.id;
    player.name = identity.name;
    player.server = identity.server;
    // A record whose end did not read leaves what it gave before.
    if (identity.combat_power != 0) player.combat_power = identity.combat_power;
    if (identity.abyss_rank != 0) player.abyss_rank = identity.abyss_rank;
    if (identity.level != 0) {
        player.level = identity.level;
        player.item_level = identity.item_level;
    }
    player.seen = ts;
    if (identity.faction != 0) player.faction = identity.faction;
    // Each record says the side, or that there is none (off the Abyss).
    player.side = identity.side;
    // Fights are the character's: one who fought, left view and came back is
    // still marked, and a new holder of the id is not.
    player.fought = m_fought.contains(character_key(player.name, player.server));
    // Each record says War Mode; the effect it lists next, on an open map, says it
    // again.
    player.war_mode = identity.war_mode();
    player.war_mode_effect = 0;
    if (identity.has_position) {
        player.has_position = true;
        player.at = identity.position;
    }
    // The record's word on a transformation, where its end read: none, or the
    // instance of one, whose effect the record lists next and names.
    if (identity.combat_power != 0) {
        if (identity.transform_instance == 0) {
            end_transform(player);
        } else if (!player.transformed || player.transform_instance != identity.transform_instance) {
            end_transform(player);
            player.transformed = true;
            player.transform_instance = identity.transform_instance;
        }
    }
    return change;
}

const MapPlayer* PlayerBook::find(EntityId id) const {
    const auto found = m_players.find(id);
    return found == m_players.end() ? nullptr : &found->second;
}

EnemyBy PlayerBook::enemy_by(const MapPlayer& player) const {
    // Everyone fights alone there: a roster is one from before the match.
    if (is_free_for_all(m_map_id)) return EnemyBy::FreeForAll;
    // The party fights alongside, whatever else is said of them.
    if (m_party.contains(player.name)) return EnemyBy::None;
    // A press between players was an attack in every capture, a dungeon's too
    // (none was seen there), whatever the faction or the side.
    if (player.fought) return EnemyBy::Fight;
    // The Abyss: each record says the side, and a pairing can put a faction
    // against itself, which the faction would not tell.
    if (m_local_side != 0 && player.side != 0) return player.side != m_local_side ? EnemyBy::Side : EnemyBy::None;
    if (m_local_faction == 0 || player.faction == 0 || player.faction == m_local_faction) return EnemyBy::None;
    // A dungeon's party mixes both factions, and no one else is in there.
    if (is_party_instance(m_map_id)) return EnemyBy::None;
    // An open map: the other faction can fight only in War Mode.
    if (war_mode_decides(player)) return player.war_mode ? EnemyBy::WarMode : EnemyBy::None;
    return EnemyBy::Faction;
}

bool PlayerBook::war_mode_decides(const MapPlayer& player) const {
    // An arena, a battlefield, an instance: everyone inside can fight, and the
    // record's bit, set or not, counts for nothing. Every Abyss record carries a
    // side, and everyone there can fight too: the Nov 13 and Nov 27 captures'
    // enemies who did had the bit clear, as had the arena's opponent.
    return !is_dungeon(m_map_id) && player.side == 0 && m_local_side == 0;
}

EnemyBy PlayerBook::enemy_by(EntityId id) const {
    const MapPlayer* player = find(id);
    return player != nullptr ? enemy_by(*player) : EnemyBy::None;
}

bool PlayerBook::ours(EntityId id) const {
    if (id == 0) return false;
    if (id == m_local) return true;
    const MapPlayer* player = find(id);
    return player != nullptr && m_party.contains(player->name);
}

void PlayerBook::note_fight(EntityId caster, EntityId target) {
    if (ours(caster)) {
        mark_fought(target);
    } else if (ours(target)) {
        mark_fought(caster);
    }
}

void PlayerBook::mark_fought(EntityId id) {
    const auto found = m_players.find(id);
    if (found == m_players.end()) return;
    MapPlayer& player = found->second;
    // The party fights alongside; and a press on a corpse would raise it, not hurt
    // it, should the game ever aim one.
    if (player.fought || player.dead || m_party.contains(player.name)) return;
    if (m_fought.size() >= kMaxPlayers) return;
    m_fought.insert(character_key(player.name, player.server));
    player.fought = true;
}

void PlayerBook::forget_fights() {
    m_fought.clear();
    for (auto& entry : m_players) entry.second.fought = false;
}

void PlayerBook::on_party(const proto::PartyRoster& roster) {
    m_party.clear();
    for (const proto::PartyMember& member : roster.members) m_party.insert(member.name);
}

void PlayerBook::place(EntityId id, const proto::Point& at) {
    if (id == 0 || id == m_local) return;
    if (const auto player = m_players.find(id); player != m_players.end()) {
        player->second.has_position = true;
        player->second.at = at;
    }
}

void PlayerBook::on_position(const proto::Position& position, uint32_t connection) {
    if (current(connection)) place(position.id, position.at);
}

void PlayerBook::on_effect(const proto::BuffApplied& effect, uint32_t connection, Micros ts) {
    if (!current(connection)) return;
    if (is_transformation(effect.buff_id)) note_transform(effect, ts);
    if (is_war_mode_effect(effect.buff_id)) {
        if (const auto player = m_players.find(effect.target); player != m_players.end()) {
            player->second.war_mode = true;
            player->second.war_mode_effect = effect.buff_id;
        }
    }
    // A record's listed effects say where no one stands now.
    if (!effect.listed) place(effect.caster, effect.caster_position);
}

void PlayerBook::note_transform(const proto::BuffApplied& effect, Micros ts) {
    const auto found = m_players.find(effect.target);
    if (found == m_players.end()) return;
    MapPlayer& player = found->second;
    const Micros until = effect.permanent ? 0 : m_clock.expiry(effect, ts);
    if (!effect.permanent && (effect.duration_ms == 0 || until <= ts)) {
        // A marker that ends as it starts, or a listed one over by now.
        if (player.transform_instance == effect.instance) end_transform(player);
        return;
    }
    player.transformed = true;
    player.transform_tier = transform_tier(effect.buff_id);
    player.transform_effect = effect.buff_id;
    player.transform_instance = effect.instance;
    player.transform_until = until;
}

void PlayerBook::on_effect_removed(const proto::BuffRemoved& removed, uint32_t connection) {
    if (!current(connection)) return;
    const bool transformation = is_transformation(removed.buff_id);
    const bool war_mode = is_war_mode_effect(removed.buff_id);
    if (!transformation && !war_mode) return;
    const auto found = m_players.find(removed.target);
    if (found == m_players.end()) return;
    MapPlayer& player = found->second;
    // 1a 92 names the effect: theirs, or one only their record spoke of.
    if (transformation && (player.transform_effect == removed.buff_id || player.transform_effect == 0)) {
        end_transform(player);
    }
    // War Mode switched off; not a level's effect giving way to the next one's, which
    // may come first.
    if (war_mode && (player.war_mode_effect == removed.buff_id || player.war_mode_effect == 0)) {
        player.war_mode = false;
        player.war_mode_effect = 0;
    }
}

void PlayerBook::on_war_mode(const proto::WarMode& switched, uint32_t connection) {
    if (!current(connection)) return;
    const auto found = m_players.find(switched.id);
    if (found == m_players.end()) return;
    MapPlayer& player = found->second;
    player.war_mode = switched.on;
    // Off, the effect goes too; on, it follows.
    if (!switched.on) player.war_mode_effect = 0;
}

BookChange PlayerBook::on_values(const proto::RemainingHp& values, uint32_t connection) {
    BookChange change;
    if (values.id == 0) {
        change.ignored = true;
        return change;
    }
    if (!values.self) {
        // Anyone else's HP: 0 is dead, anything above it up again.
        if (!values.has_hp || !current(connection)) return change;
        if (const auto player = m_players.find(values.id); player != m_players.end()) {
            player->second.dead = values.hp == 0;
        }
        return change;
    }
    if (!follow(connection, change)) {
        change.ignored = true;
        return change;
    }
    if (m_players.contains(values.id)) return change;
    if (m_local != values.id) change.local_changed = true;
    m_local = values.id;
    return change;
}

BookChange PlayerBook::on_left_view(const proto::LeftView& left, uint32_t connection) {
    BookChange change;
    // The local player's own id comes too (once, reason 4): they are never in the book.
    if (!current(connection) || left.id == m_local) return change;
    if (m_players.erase(left.id) != 0) change.removed = left.id;
    return change;
}

void PlayerBook::learn_class(EntityId id, uint32_t skill) {
    const auto player = m_players.find(id);
    if (player == m_players.end()) return;
    const AionClass cls = class_of_skill(skill);
    if (cls != AionClass::Unknown) player->second.cls = cls;
}

void PlayerBook::on_cast(const proto::SkillCast& cast, uint32_t connection) {
    // Another connection's ids are another map's: its caster is someone else here.
    if (!current(connection)) return;
    learn_class(cast.caster, cast.skill);
    // Not a passive going off (mode 0) nor a self-cast: a press aimed at someone.
    if (cast.pressed && cast.target != cast.caster) note_fight(cast.caster, cast.target);
}

void PlayerBook::on_damage(const proto::Damage& damage, uint32_t connection) {
    if (current(connection)) learn_class(damage.actor, damage.skill);
}

BookChange PlayerBook::on_map_load(const proto::MapLoad& map, uint32_t connection, Micros ts) {
    BookChange change;
    if (!follow(connection, change)) {
        change.ignored = true;
        return change;
    }
    if (m_map_id != 0 && m_map_id != map.map_id) {
        std::erase_if(m_players, [&](const auto& entry) { return entry.second.seen + kEarlyArrival < ts; });
        // Theirs too can come ahead of the load: their own record does.
        if (m_local_record_ts + kEarlyArrival < ts) m_local_side = 0;
        // A fight is the map's: on the next, they may be on the same side.
        forget_fights();
        change.new_map = true;
    }
    m_map_id = map.map_id;
    return change;
}

void PlayerBook::clear() { *this = PlayerBook{}; }

} // namespace aion2::game
