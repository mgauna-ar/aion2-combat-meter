#pragma once

#include "common/micros.hpp"
#include "game/classes.hpp"
#include "game/player_book.hpp"
#include "protocol/events.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace aion2::combat_power {

using EntityId = proto::EntityId;

/// Why a player is an enemy, in the order it is asked: game::PlayerBook's rules.
using EnemyBy = game::EnemyBy;

/// One player and their combat power.
struct PowerRow {
    EntityId id{0};
    std::string name;
    uint16_t server{0};
    /// From the skills they were seen using; Unknown until one is.
    game::AionClass cls{game::AionClass::Unknown};
    /// 0 when their record carried none.
    uint32_t combat_power{0};
    /// How far they are from the local player, in metres; negative while either's
    /// position is not known. As fresh as PowerSnapshot::local_position_age says, and
    /// no distance at all once PowerSnapshot::local_position_stale.
    float distance_m{-1.0f};

    /// An enemy (PowerTracker, An enemy): never a member of the local player's
    /// party; else one who fought them or their party on this map, one on the other
    /// Abyss side, or, where no side is known, one of the other faction outside a
    /// dungeon. What the view reads; `enemy_by` says which.
    bool hostile{false};
    /// Hostile, alive and within PowerTracker::kEnemyRange, or at no distance that
    /// can be measured: one who leads the lists. Their place, not their colour.
    bool threat{false};
    /// Their HP reached 0 (00 8D) and has not risen since: no threat, whoever they
    /// are. They leave view (47 36) a second or two later.
    bool dead{false};
    /// Why they are `hostile`; None when they are not.
    EnemyBy enemy_by{EnemyBy::None};
    /// Their Abyss rank (game::abyss_rank_name names it), their level and their item
    /// level, the gear score, as their record's end gave them (game::MapPlayer); 0
    /// for none. Last, so a row written out in order needs no change.
    uint8_t abyss_rank{0};
    uint8_t level{0};
    uint32_t item_level{0};
    /// Transformed at the snapshot's time (game::MapPlayer::transformed_at): a
    /// "Transform: Guardian Lord" on them, which high Abyss ranks put on. Its tier
    /// (game::transform_tier), 0 where no effect has named it.
    bool transformed{false};
    uint8_t transform_tier{0};

    [[nodiscard]] bool has_distance() const noexcept { return distance_m >= 0.0f; }

    bool operator==(const PowerRow&) const = default;
};

/// An order the players can be listed in: the overlay's sort_by_distance and
/// enemies_first.
struct ListOrder {
    /// Nearest first, those at no known distance after all who are; else strongest
    /// first.
    bool by_distance{false};
    /// The threats (PowerRow::threat) ahead of everyone else.
    bool threats_first{true};
};

/// Whether `a` is listed before `b` in `order`: the threats first where the order
/// puts them there, then the nearest or the strongest, then the stronger, by name,
/// by id. The engine cuts its lists by it and the view sorts by it, so the rows a
/// cut keeps are the rows the view would put first.
[[nodiscard]] bool listed_before(const PowerRow& a, const PowerRow& b, ListOrder order) noexcept;

/// What the combat power overlay draws.
struct PowerSnapshot {
    /// The player the local player last used a skill on; `target.id` 0 for none.
    PowerRow target;
    /// The other players on the map a list can show: each that some ListOrder puts
    /// among its first PowerTracker::kMaxListed. All of an arena's opponents or a
    /// dungeon's party; of a crowd, the union of every order's cut, so no crowd of
    /// allies hides an enemy and no order loses a row to another order's cut. In the
    /// first order (threats first, then strongest); list() puts them in any.
    std::vector<PowerRow> players;
    /// The hostile players alone, near or far, alive or dead, the same way: each that
    /// some order puts among the first kMaxListed of them. A crowd's cut of `players`
    /// can leave out an enemy out of range or dead, and a list of enemies only must
    /// not.
    std::vector<PowerRow> enemies;
    /// How many there are, listed or not; how many of them are enemies within
    /// PowerTracker::kEnemyRange and alive, the ones that lead the lists; and how
    /// many are hostile at all, as `enemies` lists them.
    uint32_t in_view{0};
    uint32_t hostile_in_view{0};
    uint32_t enemies_in_view{0};
    /// How many of those leading the lists (hostile, alive, near) are transformed:
    /// the overlay warns of them, locked or not.
    uint32_t transformed_threats{0};
    uint32_t map_id{0};
    /// Whether the local player's position is known, and how long ago it was last
    /// said: the game does not send them their own steps, so every distance is from
    /// where they last acted (PowerTracker, Distance).
    bool has_local_position{false};
    Micros local_position_age{0};
    /// That position is too old to measure from (PowerTracker::kPositionStaleAfter,
    /// sooner after moving fast): the rows' distances are not worked out, and an
    /// enemy leads the lists at any distance, as when it is not known.
    bool local_position_stale{false};

    /// The first `count` of the players, or of the enemies alone, in `order`: at most
    /// PowerTracker::kMaxListed, the most the snapshot holds for every order. With no
    /// distance known (no position of the local player's, or a stale one) the rows
    /// carry none, and by distance is strongest first.
    [[nodiscard]] std::vector<PowerRow> list(bool only_enemies, ListOrder order, size_t count) const;

    bool operator==(const PowerSnapshot&) const = default;
};

/**
 * @brief Other players' combat power, as the game sends it when they come into view.
 *
 * Who is on the map, who is the local player and who of them is an enemy are a
 * game::PlayerBook's, which the plugin keeps its own of: plugins never read each
 * other. What it adds:
 *
 * - **The combat power** is the record's (proto::read_record_tail), kept as sent:
 *   nothing is looked up anywhere, and nothing is worked out from gear. The local
 *   player's own is not known: their record does not end with it.
 * - **The target** is the last other player a skill the local player pressed named
 *   (02 38, mode 2), or one they hit (04 38), for kTargetMemory. A skill pressed on
 *   anything else, a monster, lets go of it. A press on another player marks them
 *   as fought (game::PlayerBook, An enemy), so a target is an enemy but for a party
 *   member. It goes with them when they leave the book, and follows a returning
 *   character to their new id.
 * - **An enemy leads the lists while within kEnemyRange,** or at no known
 *   distance, and alive. The range stays although players now leave the list: the
 *   local player's position can be stale, and an enemy at the edge of view is no
 *   one about to engage. They stay marked either way.
 * - **Who is in view:** the book's players. Dead (their HP, 00 8D, at 0) they stay
 *   listed until they leave view, but lead nothing.
 * - **Transformed:** as the book says (game::PlayerBook, Transformed), at the
 *   snapshot's time. Every row carries it, and the snapshot counts the threats who
 *   are (`transformed_threats`): nothing else of the lists changes for it.
 * - **Distance** is between a player's last position and the local player's, in
 *   metres (the game's units are centimetres). Other players' positions come all
 *   the time: their record as they come into view, every step they take. The local
 *   player's own never do, since the server does not send them their own steps: it
 *   is known from their record on entering the map, from each effect they cast
 *   (which carries the caster's position) and from a skill that moves them. So it
 *   is exact while they fight, and where they last acted while they only walk.
 * - **A stale position measures nothing.** Older than kPositionStaleAfter, or than
 *   kFastPositionStaleAfter once their last two positions put them above
 *   kFastSpeed (flying), it gives no distances and no range. Another map drops it
 *   unless it was said in the book's kEarlyArrival before the load.
 */
class PowerTracker {
public:
    /// How long the last skill used on a player keeps them the target.
    static constexpr Micros kTargetMemory = 30 * kMicrosPerSecond;
    /// How long before a map's 21 36 its players may be named.
    static constexpr Micros kEarlyArrival = game::PlayerBook::kEarlyArrival;
    /// Most players a list of a snapshot's holds (PowerSnapshot::list): of a crowd,
    /// the first in its order.
    static constexpr size_t kMaxListed = 12;
    /// How far an enemy may be and still lead the lists, in metres: about twice as
    /// far as the farthest a player's record first came in the fourth capture.
    static constexpr float kEnemyRange = 200.0f;
    /// Most players remembered; a misread flood stops here.
    static constexpr size_t kMaxPlayers = game::PlayerBook::kMaxPlayers;
    /// How old the local player's position may be and still be measured from: on
    /// foot (under 8 m/s between their positions in the captures) it is a few dozen
    /// metres out by then.
    static constexpr Micros kPositionStaleAfter = 5 * kMicrosPerSecond;
    /// Faster than a run, in metres a second: the fourth capture's local player flew
    /// the Abyss's Flight Circles at about 50, 100 to 400 m between their positions.
    /// A dodge or a charge (10 to 25 on foot) passes it too, but comes amid skills.
    static constexpr float kFastSpeed = 12.0f;
    /// How old the position may be after moving faster than kFastSpeed.
    static constexpr Micros kFastPositionStaleAfter = 1 * kMicrosPerSecond;
    /// The least time between two positions of the local player that their speed is
    /// worked out over: two effects of one skill land a few metres and milliseconds
    /// apart.
    static constexpr Micros kSpeedWindow = 300'000;

    void on_identity(const proto::Identity& identity, uint32_t connection, Micros ts);
    /// 00 8D: the local player's own values name them when 33 36 was missed; anyone
    /// else's HP says whether they are dead.
    void on_values(const proto::RemainingHp& values, uint32_t connection);
    /// A skill going off (02 38): it says the caster's class, a press between the
    /// local player or their party and another player marks that player as fought,
    /// and the local player's press names the target. Over another connection than
    /// the one followed, the ids are another map's, and it says nothing.
    void on_cast(const proto::SkillCast& cast, uint32_t connection, Micros ts);
    /// A hit (04 38): the actor's class, and the local player's hit on an enemy names
    /// the target. Over another connection, nothing.
    void on_damage(const proto::Damage& damage, uint32_t connection, Micros ts);
    void on_map_load(const proto::MapLoad& map, uint32_t connection, Micros ts);
    /// A step, or a skill that moved someone: a listed player's, or the local player's.
    void on_position(const proto::Position& position, uint32_t connection, Micros ts);
    /// An effect put on or renewed: it says where its caster stands. A
    /// transformation, put on or listed, marks the player transformed, and a War Mode
    /// effect in War Mode.
    void on_effect(const proto::BuffApplied& effect, uint32_t connection, Micros ts);
    /// 1a 92: a transformation taken off ends it, and a War Mode effect the player's
    /// War Mode.
    void on_effect_removed(const proto::BuffRemoved& removed, uint32_t connection);
    /// 54 36: a listed player switched War Mode.
    void on_war_mode(const proto::WarMode& switched, uint32_t connection) { m_book.on_war_mode(switched, connection); }
    /// 00 36: the server's clock, for when a transformation ends.
    void on_heartbeat(uint64_t server_ms, Micros ts) noexcept { m_book.on_heartbeat(server_ms, ts); }
    /// 47 36: a listed player left view, and the list.
    void on_left_view(const proto::LeftView& left, uint32_t connection);
    /// 02 97: who the local player's party is now.
    void on_party(const proto::PartyRoster& roster);
    /// Forgets everything: the plugin was switched off.
    void clear();

    [[nodiscard]] EntityId local() const noexcept { return m_book.local(); }
    [[nodiscard]] size_t players() const noexcept { return m_book.size(); }
    [[nodiscard]] PowerSnapshot snapshot(Micros now) const;
    /// Every listed player who is an enemy at `now`, with why (`enemy_by`): uncut,
    /// unordered, and with no distance, for aion2meter-replay --enemies. The
    /// snapshot's lists are cut to what the view can show.
    [[nodiscard]] std::vector<PowerRow> all_enemies(Micros now) const;

private:
    /// Keeps the target and the local player's position in step with what the book
    /// did: who left it, who came back under a new id, a new map.
    void follow_book(const game::BookChange& change, EntityId named, Micros ts);
    void aim(EntityId target, Micros ts);
    /// A row of the player at `now`, with no distance and nothing the book says of
    /// them.
    [[nodiscard]] static PowerRow row_of(const game::MapPlayer& player, Micros now);
    /// A hostile player near enough to lead the lists; at any distance while the
    /// local player's position cannot be measured from (`measurable` false).
    [[nodiscard]] bool threat(const game::MapPlayer& player, bool measurable) const;
    /// Whether the local player's position is too old to measure from at `now`.
    [[nodiscard]] bool local_stale(Micros now) const noexcept;
    /// The local player stands at `at`.
    void place_local(const proto::Point& at, Micros ts);

    game::PlayerBook m_book;
    EntityId m_target{0};
    Micros m_target_at{0};
    /// The local player's position on this map, and when it was last said.
    bool m_has_local_position{false};
    proto::Point m_local_at;
    Micros m_local_at_ts{0};
    /// The position their speed is measured from, at least kSpeedWindow before the
    /// next, and that speed (metres a second; 0 until two are known).
    proto::Point m_speed_from;
    Micros m_speed_from_ts{0};
    float m_local_speed{0.0f};
};

} // namespace aion2::combat_power
