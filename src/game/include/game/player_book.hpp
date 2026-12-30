#pragma once

#include "common/micros.hpp"
#include "game/classes.hpp"
#include "game/server_clock.hpp"
#include "protocol/events.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace aion2::game {

using EntityId = proto::EntityId;

/// Why a player is an enemy (PlayerBook, An enemy), in the order it is asked.
enum class EnemyBy : uint8_t {
    None,
    /// The map is a free-for-all (game::is_free_for_all, Abyss Outland): everyone
    /// else on it is one, the local player's faction and party included.
    FreeForAll,
    /// A skill was pressed between them and the local player or their party on
    /// this map, either way.
    Fight,
    /// Their Abyss side is not the local player's (proto::Identity::side).
    Side,
    /// Their faction is not the local player's, where that alone makes them one: an
    /// arena, a battlefield, an instance below the dungeons (game::is_dungeon), the
    /// Abyss before the local player's side is known. Not a dungeon
    /// (game::is_party_instance), and not an open map, which asks WarMode.
    Faction,
    /// Their faction is not the local player's, on an open map (no instance, and their
    /// record says no Abyss side), and they are in War Mode (MapPlayer::war_mode).
    /// There, one of the other faction with it off can neither attack nor be attacked.
    WarMode,
};

/// Another player on the map, as their records and what they did say.
struct MapPlayer {
    EntityId id{0};
    std::string name;
    uint16_t server{0};
    /// From the skills they were seen using; Unknown until one is.
    AionClass cls{AionClass::Unknown};
    /// What their record's end gave (proto::read_record_tail, read_levels); 0 for
    /// none. A record that does not read leaves what an earlier one gave.
    uint32_t combat_power{0};
    uint8_t abyss_rank{0};
    uint8_t level{0};
    uint32_t item_level{0};
    /// Their HP reached 0 (00 8D) and has not risen since. They leave view (47 36)
    /// a second or two later.
    bool dead{false};
    /// Where they last were: their record as they came into view, each step since.
    bool has_position{false};
    proto::Point at;
    /// Identity::faction; 0 for unknown.
    uint8_t faction{0};
    /// Identity::side, as their last record gave it: 0 off the Abyss.
    uint8_t side{0};
    /// Whether they fought the local player or their party on this map.
    bool fought{false};
    /// In War Mode, as far as was last said: their record's bit
    /// (proto::Identity::war_mode), a 54 36 of theirs, or a War Mode effect
    /// (game::is_war_mode_effect) listed in their record, put on in view, or taken off.
    bool war_mode{false};
    /// That effect; 0 for none known (the record's bit, or a 54 36, alone).
    uint32_t war_mode_effect{0};
    /// Capture time of the identity that named them last.
    Micros seen{0};
    /// Transformed, as far as was last said: a transformation (game::is_transformation,
    /// "Transform: Guardian Lord II") listed in their record or put on in view, or
    /// their record's word (proto::Identity::transform_instance). Ask transformed_at:
    /// it ends at transform_until.
    bool transformed{false};
    /// game::transform_tier; 0 where no effect has named it (the record's word alone).
    uint8_t transform_tier{0};
    /// The effect and its instance; 0 for none known.
    uint32_t transform_effect{0};
    uint32_t transform_instance{0};
    /// When it ends, on the capture clock; 0 for no end known.
    Micros transform_until{0};

    /// Transformed at `now`: said so, and not past its end.
    [[nodiscard]] bool transformed_at(Micros now) const noexcept {
        return transformed && (transform_until == 0 || transform_until > now);
    }
};

/// What an event did to the book beyond itself, for a caller that keeps something
/// of its own by id (a target, the local player's position).
struct BookChange {
    /// It came over an older connection than the one followed, or named no one: the
    /// book did nothing with it.
    bool ignored{false};
    /// A newer connection: everyone was forgotten, the local player too.
    bool forgot_all{false};
    /// Another map over the same connection: those not named in the kEarlyArrival
    /// before its load were forgotten, and every fight.
    bool new_map{false};
    /// The local player's id is another now, or none.
    bool local_changed{false};
    /// The player it took off the book: they left view, or their id is the local
    /// player's now. 0 for none.
    EntityId removed{0};
    /// A returning character's old id: their record came under a new one, and what
    /// was known of them came along. 0 for none.
    EntityId moved_from{0};
    /// The record named an id the book held no one by, or someone else by: whatever
    /// was known by that id is not this player's.
    bool replaced{false};
};

/**
 * @brief Who is on the map, and who of them is an enemy: the protocol's rules, which
 * each plugin that needs them keeps a book of, as with EffectBook.
 *
 * - **A player** is an identity read from 45 36, with a name. The same character
 *   (name and server) under a new id left and came back: what was known of them
 *   comes along. An id named for someone else is a new player.
 * - **The local player** is the id of the last own identity (33 36), or of own
 *   values (00 8D) when that was missed. Their faction is the character's and
 *   outlasts the map; their Abyss side is the map's.
 * - **An enemy**, asked in this order:
 *   - on a free-for-all map (game::is_free_for_all) everyone is, whatever else is
 *     said of them: no one has a side there, and the last roster is of a party from
 *     before the match;
 *   - a member of the local player's party (02 97) never is;
 *   - one who fought the local player or their party on this map is: a skill
 *     pressed (02 38, mode 2) by either on the other. In every capture a press
 *     from one player that named another was an attack (heals come back aimed at
 *     their caster), the arena's opponent of the local player's own faction
 *     included. Remembered by character until another map, so leaving view and
 *     coming back keeps it;
 *   - where both Abyss sides are known (Identity::side, sent with the record, so
 *     before they do anything), one on the other side is, whatever their faction:
 *     the Abyss can pair a faction against itself;
 *   - else one of the other faction (Identity::faction) is, but in a dungeon
 *     (game::is_party_instance), whose parties mix both, and on an open map (no
 *     instance, no Abyss side in their record) only in War Mode: one with it off
 *     can neither attack nor be attacked there.
 * - **War Mode:** their record's bit (Identity::war_mode), as they come into view;
 *   then a 54 36 of theirs, or a War Mode effect (game::is_war_mode_effect, "Spacetime
 *   Guardian Level 1") put on or taken off in view. Their record lists that effect on
 *   an open map exactly when the bit is set.
 * - **Transformed:** a transformation (game::is_transformation) on a player, listed
 *   in their record or put on in view, until its stated end or its 1a 92; their
 *   record's own word (Identity::transform_instance) where its end read. A death
 *   does not end it here: they leave view a second or two later, and their record
 *   says again as they come back; and a kill notice comes after the victim's HP 0.
 * - **Who is in view:** a player leaves the book with their 47 36 (they walked out
 *   of range, or died and were taken away), and comes back with their next 45 36.
 * - **Ids belong to a map.** A newer connection (entering or leaving a dungeon or an
 *   arena opens one) forgets everyone; so does another map over the same connection,
 *   but for those named in the kEarlyArrival before it, since a map's players can
 *   come ahead of its 21 36. The same map over the same connection is a reload, and
 *   keeps them. An event over an older connection is another map's, and says nothing.
 */
class PlayerBook {
public:
    /// How long before a map's 21 36 its players may be named.
    static constexpr Micros kEarlyArrival = 2 * kMicrosPerSecond;
    /// Most players kept; a misread flood stops here.
    static constexpr size_t kMaxPlayers = 2048;

    BookChange on_identity(const proto::Identity& identity, uint32_t connection, Micros ts);
    /// 00 8D: the local player's own values name them when 33 36 was missed; anyone
    /// else's HP says whether they are dead.
    BookChange on_values(const proto::RemainingHp& values, uint32_t connection);
    /// A skill going off (02 38): it says the caster's class, and a press between the
    /// local player or their party and another player marks that player as fought.
    void on_cast(const proto::SkillCast& cast, uint32_t connection);
    /// A hit (04 38): the actor's class.
    void on_damage(const proto::Damage& damage, uint32_t connection);
    BookChange on_map_load(const proto::MapLoad& map, uint32_t connection, Micros ts);
    /// A step, or a skill that moved someone: a player's. The local player's own is
    /// not kept here.
    void on_position(const proto::Position& position, uint32_t connection);
    /// An effect put on or renewed, or listed in a record: a live one says where its
    /// caster stands, a transformation on a player that they are transformed, and a
    /// War Mode effect that they are in War Mode.
    void on_effect(const proto::BuffApplied& effect, uint32_t connection, Micros ts);
    /// 1a 92: a transformation taken off a player ends it, and a War Mode effect
    /// their War Mode.
    void on_effect_removed(const proto::BuffRemoved& removed, uint32_t connection);
    /// 54 36: a player switched War Mode. The local player's own is not kept here.
    void on_war_mode(const proto::WarMode& switched, uint32_t connection);
    /// 00 36: the server's clock, for when a transformation ends.
    void on_heartbeat(uint64_t server_ms, Micros ts) noexcept { m_clock.on_heartbeat(server_ms, ts); }
    /// 47 36: a player left view, and the book.
    BookChange on_left_view(const proto::LeftView& left, uint32_t connection);
    /// 02 97: who the local player's party is now.
    void on_party(const proto::PartyRoster& roster);
    void clear();

    [[nodiscard]] EntityId local() const noexcept { return m_local; }
    [[nodiscard]] uint32_t map_id() const noexcept { return m_map_id; }
    /// The local player's faction and Abyss side; 0 for none known.
    [[nodiscard]] uint8_t local_faction() const noexcept { return m_local_faction; }
    [[nodiscard]] uint8_t local_side() const noexcept { return m_local_side; }
    /// Whether `connection` is the one followed: ids from any other are someone
    /// else's.
    [[nodiscard]] bool current(uint32_t connection) const noexcept {
        return m_has_connection && connection == m_connection;
    }
    [[nodiscard]] const MapPlayer* find(EntityId id) const;
    [[nodiscard]] bool contains(EntityId id) const { return m_players.contains(id); }
    [[nodiscard]] size_t size() const noexcept { return m_players.size(); }
    [[nodiscard]] const std::unordered_map<EntityId, MapPlayer>& players() const noexcept { return m_players; }
    [[nodiscard]] EnemyBy enemy_by(const MapPlayer& player) const;
    /// None for an id the book holds no player by.
    [[nodiscard]] EnemyBy enemy_by(EntityId id) const;
    [[nodiscard]] bool hostile(EntityId id) const { return enemy_by(id) != EnemyBy::None; }
    /// The local player, or a player in the book who is a member of their party.
    [[nodiscard]] bool ours(EntityId id) const;
    [[nodiscard]] bool in_party(const std::string& name) const { return m_party.contains(name); }

    /// A character, as the server tells them apart: ids are the map's and handed on.
    [[nodiscard]] static std::string character_key(const std::string& name, uint16_t server);

private:
    /// A newer connection forgets the map before; false for an event from an older
    /// one, which is ignored.
    [[nodiscard]] bool follow(uint32_t connection, BookChange& change);
    void learn_class(EntityId id, uint32_t skill);
    /// A skill pressed from `caster` on `target`: one of them ours, the other a
    /// player who is not, and that one has fought.
    void note_fight(EntityId caster, EntityId target);
    void mark_fought(EntityId id);
    /// Forgets who fought: another map.
    void forget_fights();
    /// `id`, a player's, stands at `at`.
    void place(EntityId id, const proto::Point& at);
    /// A transformation on a player, put on, renewed, listed or ended by a record.
    void note_transform(const proto::BuffApplied& effect, Micros ts);
    /// Whether War Mode decides it for `player` of the other faction: an open map,
    /// neither an instance nor the Abyss (whose records carry a side).
    [[nodiscard]] bool war_mode_decides(const MapPlayer& player) const;

    std::unordered_map<EntityId, MapPlayer> m_players;
    EntityId m_local{0};
    bool m_has_connection{false};
    uint32_t m_connection{0};
    uint32_t m_map_id{0};
    /// The names of the local player's party, as the last roster gave them.
    std::unordered_set<std::string> m_party;
    /// The local player's faction, from their own record. It is the character's, so
    /// it outlasts the map; 0 until a record of theirs is seen.
    uint8_t m_local_faction{0};
    /// Their Abyss side, from their last own record, and when that came: the map's,
    /// so it goes with the map (0 off the Abyss, and until their record comes).
    uint8_t m_local_side{0};
    Micros m_local_record_ts{0};
    /// The characters (character_key) who fought the local player or their party on
    /// this map, so one who leaves view and comes back is still marked. At most
    /// kMaxPlayers.
    std::unordered_set<std::string> m_fought;
    /// For the ends a transformation's record states.
    ServerClock m_clock;
};

} // namespace aion2::game
