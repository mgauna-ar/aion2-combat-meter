#include "test_framework.hpp"
#include "wire_builder.hpp"

#include "app/display_format.hpp"
#include "app/power_view.hpp"
#include "combat_power/power_plugin.hpp"
#include "combat_power/power_tracker.hpp"
#include "pipeline/pipeline.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace aion2;
using namespace aion2::combat_power;

namespace {

constexpr Micros kStart = 1'792'152'000'000'000ULL;
constexpr EntityId kMe = 13119;
/// Templar and Sorcerer skills, by their class digits.
constexpr uint32_t kTemplarSkill = 12240340;
constexpr uint32_t kSorcererSkill = 15010230;

[[nodiscard]] Micros at(double seconds) { return kStart + from_seconds(seconds); }

proto::Identity player(EntityId id, const char* name, uint32_t power, uint16_t server = 9) {
    proto::Identity i;
    i.id = id;
    i.name = name;
    i.server = server;
    i.combat_power = power;
    return i;
}

proto::Identity own(EntityId id) {
    proto::Identity i = player(id, "Ariel", 0);
    i.own = true;
    i.faction = 1;
    return i;
}

/// A player of `faction`, standing `metres` east of the origin, in War Mode unless
/// said: one of the other faction is an enemy then, on an open map as anywhere else.
proto::Identity placed(EntityId id, const char* name, uint32_t power, uint8_t faction, float metres,
                       bool war_mode = true) {
    proto::Identity i = player(id, name, power);
    i.faction = faction;
    if (war_mode) i.mask = proto::Identity::kWarModeBit;
    i.has_position = true;
    i.position = proto::Point{metres * 100.0f, 0.0f, 2400.0f};
    return i;
}

proto::SkillCast press(EntityId caster, EntityId target, uint32_t skill = kTemplarSkill) {
    proto::SkillCast c;
    c.caster = caster;
    c.target = target;
    c.skill = skill;
    c.pressed = true;
    return c;
}

proto::Damage hit(EntityId actor, EntityId target, uint32_t skill = kTemplarSkill) {
    proto::Damage d;
    d.actor = actor;
    d.target = target;
    d.skill = skill;
    d.amount = 1000;
    return d;
}

proto::Position step(EntityId id, float x, float y, float z = 2400.0f) {
    return proto::Position{id, proto::Point{x, y, z}};
}

/// An effect cast by `caster` from where they stand.
proto::BuffApplied effect_from(EntityId caster, float x, float y, float z = 2400.0f) {
    proto::BuffApplied b;
    b.target = caster;
    b.caster = caster;
    b.buff_id = 120'900'001;
    b.caster_position = proto::Point{x, y, z};
    return b;
}

/// The server's clock at capture time `ts`, as the heartbeats say: the same, in ms.
[[nodiscard]] uint64_t server_ms(Micros ts) { return ts / kMicrosPerMilli; }

/// A "Transform: Guardian Lord" on `target` (45003501 is I, 45001001 II), put on at
/// `ts`, or listed in their record with `left_ms` to run.
proto::BuffApplied transformation(EntityId target, uint32_t buff_id, uint32_t instance, Micros ts, bool listed,
                                  uint64_t left_ms = 1'200'000) {
    proto::BuffApplied b;
    b.target = target;
    b.caster = listed ? 0 : target;
    b.instance = instance;
    b.buff_id = buff_id;
    b.duration_ms = 1'200'000;
    b.expires_server_ms = server_ms(ts) + left_ms;
    b.listed = listed;
    return b;
}

/// The local player and an arena opponent, on connection 2.
PowerTracker duel() {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 61}, 2, at(0));
    t.on_identity(own(kMe), 2, at(1));
    t.on_identity(player(227, "Nezekan", 134'667), 2, at(1.4));
    return t;
}

/// Map 20, both factions in view, the local player (faction 1) at the origin.
PowerTracker open_world() {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    return t;
}

/// The snapshot's list nearest first, threats leading, as the overlay sorted by
/// distance shows it: empty while no distance is known.
std::vector<PowerRow> nearest(const PowerSnapshot& s) {
    if (!s.has_local_position || s.local_position_stale) return {};
    return s.list(false, ListOrder{true, true}, PowerTracker::kMaxListed);
}

} // namespace

TEST_CASE(CombatPower, AnArenaOpponentIsListedAsTheMatchLoads) {
    const PowerTracker t = duel();
    const PowerSnapshot s = t.snapshot(at(2));
    TEST_ASSERT_EQ(s.map_id, 61u);
    TEST_ASSERT_EQ(s.in_view, 1u);
    TEST_ASSERT_EQ(s.players.size(), size_t{1});
    TEST_ASSERT_EQ(s.players[0].name, std::string("Nezekan"));
    TEST_ASSERT_EQ(s.players[0].combat_power, 134'667u);
    // No skill used on them yet: listed, and no target.
    TEST_ASSERT_EQ(s.target.id, EntityId{0});
    // The local player is not in their own list.
    TEST_ASSERT_EQ(t.local(), kMe);
}

TEST_CASE(CombatPower, TheTargetIsThePlayerASkillWasPressedOn) {
    PowerTracker t = duel();
    t.on_cast(press(kMe, 227), 2, at(5));
    TEST_ASSERT_EQ(t.snapshot(at(6)).target.id, EntityId{227});
    TEST_ASSERT_EQ(t.snapshot(at(6)).target.combat_power, 134'667u);
    // It lasts kTargetMemory after the last skill, and a hit renews it.
    TEST_ASSERT_EQ(t.snapshot(at(5) + PowerTracker::kTargetMemory).target.id, EntityId{227});
    TEST_ASSERT_EQ(t.snapshot(at(5.1) + PowerTracker::kTargetMemory).target.id, EntityId{0});
    t.on_damage(hit(kMe, 227), 2, at(40));
    TEST_ASSERT_EQ(t.snapshot(at(41)).target.id, EntityId{227});
}

TEST_CASE(CombatPower, OnlyTheLocalPlayersPressesAim) {
    PowerTracker t = duel();
    t.on_identity(player(300, "Zikel", 90'000), 2, at(2));
    // Someone else's skill, a self-cast and a passive going off say nothing.
    t.on_cast(press(227, 300), 2, at(3));
    t.on_cast(press(kMe, kMe), 2, at(3));
    proto::SkillCast proc = press(kMe, 300);
    proc.pressed = false;
    t.on_cast(proc, 2, at(3));
    TEST_ASSERT_EQ(t.snapshot(at(4)).target.id, EntityId{0});

    t.on_cast(press(kMe, 300), 2, at(5));
    TEST_ASSERT_EQ(t.snapshot(at(6)).target.id, EntityId{300});
    // An area skill's hit on a monster beside them keeps the target.
    t.on_damage(hit(kMe, 9001), 2, at(7));
    TEST_ASSERT_EQ(t.snapshot(at(8)).target.id, EntityId{300});
    // A skill pressed on the monster lets go of it.
    t.on_cast(press(kMe, 9001), 2, at(9));
    TEST_ASSERT_EQ(t.snapshot(at(10)).target.id, EntityId{0});
}

TEST_CASE(CombatPower, AHitNamesAnEnemyAndAHealOnAnAllyNoOne) {
    PowerTracker t = open_world();
    t.on_identity(placed(227, "Nezekan", 134'667, 2, 10.0f), 2, at(2));  // an enemy
    t.on_identity(placed(300, "Lumiel", 90'000, 1, 5.0f), 2, at(2));     // an ally, of the party
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Lumiel"}};
    t.on_party(roster);
    t.on_cast(press(kMe, 227), 2, at(3));
    // 04 38 carries heals: a passive's or a spirit's on the ally, no press behind
    // it, keeps the enemy being fought.
    proto::Damage heal = hit(kMe, 300, 16110000);
    heal.amount = 2'000;
    t.on_damage(heal, 2, at(4));
    TEST_ASSERT_EQ(t.snapshot(at(5)).target.id, EntityId{227});
    // A hit on another enemy names them, as a press would.
    t.on_identity(placed(228, "Zikel", 120'000, 2, 12.0f), 2, at(5));
    t.on_damage(hit(kMe, 228), 2, at(6));
    TEST_ASSERT_EQ(t.snapshot(at(7)).target.id, EntityId{228});
    // A skill pressed on a party member names them, and a heal on them renews it.
    // On anyone else it would be a fight: the captures never aimed a heal at one.
    t.on_cast(press(kMe, 300), 2, at(8));
    t.on_damage(heal, 2, at(30));
    const PowerSnapshot later = t.snapshot(at(8) + PowerTracker::kTargetMemory + from_seconds(1.0));
    TEST_ASSERT_EQ(later.target.id, EntityId{300});
    TEST_ASSERT_FALSE(later.target.hostile);
}

TEST_CASE(CombatPower, PlayersAreListedStrongestFirstAndOfACrowdTheStrongest) {
    PowerTracker t = duel();
    t.on_identity(player(300, "Zikel", 201'900), 2, at(2));
    t.on_identity(player(301, "Vaizel", 0), 2, at(2));  // a record whose end did not read
    PowerSnapshot s = t.snapshot(at(3));
    TEST_ASSERT_EQ(s.players.size(), size_t{3});
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(s.players[1].name, std::string("Nezekan"));
    TEST_ASSERT_EQ(s.players[2].combat_power, 0u);

    // A town: more than a snapshot lists. The strongest stay, and all are counted.
    for (EntityId id = 1000; id < 1000 + PowerTracker::kMaxListed; ++id) {
        t.on_identity(player(id, ("Crowd" + std::to_string(id)).c_str(), 50'000 + id), 2, at(4));
    }
    // A party member: anyone else pressed on has fought, and leads as an enemy.
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Vaizel"}};
    t.on_party(roster);
    t.on_cast(press(kMe, 301), 2, at(5));
    s = t.snapshot(at(6));
    TEST_ASSERT_EQ(s.players.size(), PowerTracker::kMaxListed);
    TEST_ASSERT_EQ(s.in_view, static_cast<uint32_t>(3 + PowerTracker::kMaxListed));
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(s.players[1].name, std::string("Nezekan"));
    TEST_ASSERT(s.players.back().combat_power > 50'000u);
    // The target is whoever was aimed at, listed or not.
    TEST_ASSERT_EQ(s.target.name, std::string("Vaizel"));
}

TEST_CASE(CombatPower, TheClassComesFromTheSkillsTheyUse) {
    PowerTracker t = duel();
    TEST_ASSERT(t.snapshot(at(2)).players[0].cls == game::AionClass::Unknown);
    t.on_damage(hit(227, kMe, kSorcererSkill), 2, at(3));
    TEST_ASSERT(t.snapshot(at(4)).players[0].cls == game::AionClass::Sorcerer);
    // A code that names no class leaves the one known.
    t.on_cast(press(227, kMe, 3000019), 2, at(5));
    TEST_ASSERT(t.snapshot(at(6)).players[0].cls == game::AionClass::Sorcerer);
}

TEST_CASE(CombatPower, ANewConnectionForgetsTheMapBefore) {
    PowerTracker t = duel();
    t.on_cast(press(kMe, 227), 2, at(5));
    // Back to town: another connection, where every id is someone else's.
    t.on_values(proto::RemainingHp{4987, true, false, 0, false, 0}, 3);
    TEST_ASSERT_EQ(t.players(), size_t{0});
    TEST_ASSERT_EQ(t.local(), EntityId{4987});
    TEST_ASSERT_EQ(t.snapshot(at(60)).target.id, EntityId{0});
    t.on_map_load(proto::MapLoad{1, 1010}, 3, at(60));
    // The local player's old id is now another player's.
    t.on_identity(player(kMe, "Triniel", 88'002), 3, at(61));
    TEST_ASSERT_EQ(t.local(), EntityId{4987});
    TEST_ASSERT_EQ(t.snapshot(at(62)).players.size(), size_t{1});
    // A straggler from the connection before is ignored.
    t.on_identity(player(227, "Nezekan", 134'667), 2, at(62));
    TEST_ASSERT_EQ(t.players(), size_t{1});
}

TEST_CASE(CombatPower, AnOlderConnectionsCastsAndHitsSayNothing) {
    PowerPlugin plugin;
    proto::ParsedEvent e;
    e.connection = 2;  // the town
    e.ts = at(0);
    e.event = proto::MapLoad{1, 1010};
    plugin.on_event(e);
    // A dungeon: a new connection, its ids another map's.
    e.connection = 3;
    e.ts = at(10);
    e.event = proto::MapLoad{1, 600072};
    plugin.on_event(e);
    e.event = own(kMe);
    plugin.on_event(e);
    e.event = player(300, "Zikel", 120'000);
    plugin.on_event(e);
    e.event = press(kMe, 300);
    plugin.on_event(e);
    // The town's last packets, from whoever held those ids there: no class for
    // Zikel, and the local player's id there pressing on a monster lets go of nothing.
    e.connection = 2;
    e.ts = at(11);
    e.event = press(300, 301, kSorcererSkill);
    plugin.on_event(e);
    e.event = hit(300, 301, kSorcererSkill);
    plugin.on_event(e);
    e.event = press(kMe, 9001);
    plugin.on_event(e);
    PowerSnapshot s = plugin.snapshot(at(12));
    TEST_ASSERT(s.players[0].cls == game::AionClass::Unknown);
    TEST_ASSERT_EQ(s.target.id, EntityId{300});
    // Over the dungeon's own, the same say what they should.
    e.connection = 3;
    e.event = hit(300, kMe, kSorcererSkill);
    plugin.on_event(e);
    e.event = press(kMe, 9001);
    plugin.on_event(e);
    s = plugin.snapshot(at(12));
    TEST_ASSERT(s.players[0].cls == game::AionClass::Sorcerer);
    TEST_ASSERT_EQ(s.target.id, EntityId{0});
}

TEST_CASE(CombatPower, AnotherMapOverTheSameConnectionKeepsOnlyEarlyArrivals) {
    PowerTracker t = duel();
    // Named just ahead of the next map's load: they are on that map.
    t.on_identity(player(400, "Lumiel", 120'000), 2, at(99));
    t.on_map_load(proto::MapLoad{2, 1010}, 2, at(100));
    const PowerSnapshot s = t.snapshot(at(101));
    TEST_ASSERT_EQ(s.players.size(), size_t{1});
    TEST_ASSERT_EQ(s.players[0].name, std::string("Lumiel"));
    // The same map again is a reload: everyone stays.
    t.on_map_load(proto::MapLoad{3, 1010}, 2, at(200));
    TEST_ASSERT_EQ(t.players(), size_t{1});
}

TEST_CASE(CombatPower, ACharacterSeenAgainKeepsOneRow) {
    PowerTracker t = duel();
    t.on_cast(press(kMe, 227), 2, at(2));
    // Sent again, its end unread this time: the figure stays.
    t.on_identity(player(227, "Nezekan", 0), 2, at(3));
    TEST_ASSERT_EQ(t.snapshot(at(4)).players[0].combat_power, 134'667u);
    // Back under a new id: one row, and still the target.
    t.on_identity(player(555, "Nezekan", 135'000), 2, at(5));
    PowerSnapshot s = t.snapshot(at(6));
    TEST_ASSERT_EQ(s.players.size(), size_t{1});
    TEST_ASSERT_EQ(s.players[0].id, EntityId{555});
    TEST_ASSERT_EQ(s.target.id, EntityId{555});
    // The id handed to someone else is no longer the target.
    t.on_identity(player(555, "Marchutan", 60'000), 2, at(7));
    s = t.snapshot(at(8));
    TEST_ASSERT_EQ(s.players[0].name, std::string("Marchutan"));
    TEST_ASSERT_EQ(s.target.id, EntityId{0});
    // A scan's look-alike names no one.
    proto::Identity scanned = player(777, "Israphel", 99'999);
    scanned.scanned = true;
    t.on_identity(scanned, 2, at(9));
    TEST_ASSERT_EQ(t.players(), size_t{1});
}

TEST_CASE(CombatPower, ThePipelineFeedsItOnlyWhileSwitchedOn) {
    using namespace aion2::test::wire;
    PowerPlugin plugin;
    proto::ParsedEvent e;
    e.connection = 1;
    e.ts = at(0);
    e.event = own(kMe);
    plugin.on_event(e);
    e.event = player(227, "Nezekan", 134'667);
    plugin.on_event(e);
    e.event = press(kMe, 227);
    plugin.on_event(e);
    TEST_ASSERT_EQ(plugin.snapshot(at(1)).target.combat_power, 134'667u);
    e.event = proto::LeftView{227, 1};
    plugin.on_event(e);
    TEST_ASSERT_EQ(plugin.snapshot(at(1)).in_view, 0u);
    plugin.clear();
    TEST_ASSERT_EQ(plugin.snapshot(at(1)).in_view, 0u);

    // Off by default in the app; the pipeline's own default feeds every plugin.
    pipeline::Pipeline live;
    TEST_ASSERT(live.plugin_switches().combat_power);
    aion2::plugins::PluginSwitches off = aion2::plugins::ALL_ON;
    off.combat_power = false;
    live.set_plugins(off, at(2));
    TEST_ASSERT_EQ(live.snapshot(at(2)).power.in_view, 0u);
}

TEST_CASE(CombatPower, DistanceIsFromWhereTheLocalPlayerLastActed) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 61}, 2, at(0));
    // Their own record places them on entering the map.
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    proto::Identity foe = player(227, "Nezekan", 134'667);
    foe.has_position = true;
    foe.position = proto::Point{3000.0f, 4000.0f, 2400.0f};
    t.on_identity(foe, 2, at(1.4));
    PowerSnapshot s = t.snapshot(at(2));
    TEST_ASSERT(s.has_local_position);
    TEST_ASSERT_EQ(s.local_position_age, from_seconds(1.0));
    TEST_ASSERT_NEAR(s.players[0].distance_m, 50.0f, 1e-3f);  // 5,000 units
    TEST_ASSERT_NEAR(nearest(s)[0].distance_m, 50.0f, 1e-3f);

    // The opponent's steps are sent; the local player's are not.
    t.on_position(step(227, 300.0f, 400.0f), 2, at(3));
    s = t.snapshot(at(4));
    TEST_ASSERT_NEAR(s.players[0].distance_m, 5.0f, 1e-3f);
    TEST_ASSERT_EQ(s.local_position_age, from_seconds(3.0));
    TEST_ASSERT_FALSE(s.local_position_stale);
    // Ten seconds on, where they stood says nothing of where they are.
    s = t.snapshot(at(11));
    TEST_ASSERT(s.has_local_position && s.local_position_stale);
    TEST_ASSERT_EQ(s.local_position_age, from_seconds(10.0));
    TEST_ASSERT_FALSE(s.players[0].has_distance());
    TEST_ASSERT(nearest(s).empty());
    // An effect they cast says where they stand now; so does a skill moving them.
    t.on_effect(effect_from(kMe, 300.0f, 100.0f), 2, at(12));
    s = t.snapshot(at(12));
    TEST_ASSERT_NEAR(s.players[0].distance_m, 3.0f, 1e-3f);
    TEST_ASSERT_EQ(s.local_position_age, Micros{0});
    t.on_position(step(kMe, 300.0f, 400.0f, 2500.0f), 2, at(13));
    TEST_ASSERT_NEAR(t.snapshot(at(13)).players[0].distance_m, 1.0f, 1e-3f);  // height counts
    // The opponent's own effect moves the opponent, and the target carries it too.
    t.on_cast(press(kMe, 227), 2, at(14));
    t.on_effect(effect_from(227, 300.0f, 1400.0f, 2500.0f), 2, at(14));
    TEST_ASSERT_NEAR(t.snapshot(at(15)).target.distance_m, 10.0f, 1e-3f);

    // Someone not listed, another connection's packet: no one is placed by them.
    t.on_position(step(9001, 0.0f, 0.0f), 2, at(16));
    t.on_position(step(227, 0.0f, 0.0f), 1, at(16));
    t.on_effect(effect_from(kMe, 9000.0f, 9000.0f), 3, at(16));
    TEST_ASSERT_NEAR(t.snapshot(at(17)).target.distance_m, 10.0f, 1e-3f);
    // An effect a record lists was put on long ago: where its caster stood then.
    proto::BuffApplied listed = effect_from(227, 9000.0f, 9000.0f);
    listed.listed = true;
    t.on_effect(listed, 2, at(17));
    TEST_ASSERT_NEAR(t.snapshot(at(17)).target.distance_m, 10.0f, 1e-3f);
}

TEST_CASE(CombatPower, AfterFlyingThePositionIsStaleInASecond) {
    PowerTracker t = duel();
    t.on_position(step(227, 300.0f, 400.0f), 2, at(2));
    // On foot: four metres in a second, measured from for five.
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(2));
    t.on_effect(effect_from(kMe, 400.0f, 0.0f), 2, at(3));
    TEST_ASSERT_FALSE(t.snapshot(at(7.5)).local_position_stale);
    TEST_ASSERT(t.snapshot(at(8.5)).local_position_stale);
    // Standing, then a hundred metres in two seconds: flying a Flight Circle.
    t.on_effect(effect_from(kMe, 400.0f, 0.0f), 2, at(10));
    t.on_effect(effect_from(kMe, 10'400.0f, 0.0f), 2, at(12));
    TEST_ASSERT_FALSE(t.snapshot(at(12.5)).local_position_stale);
    PowerSnapshot s = t.snapshot(at(13.5));
    TEST_ASSERT(s.local_position_stale);
    TEST_ASSERT_FALSE(s.players[0].has_distance());
    // Two effects of one skill a tenth of a second apart measure no speed: still
    // flying.
    t.on_effect(effect_from(kMe, 10'450.0f, 0.0f), 2, at(12.1));
    TEST_ASSERT(t.snapshot(at(13.5)).local_position_stale);
    // Landed and fighting: a few metres in eight seconds is on foot again.
    t.on_effect(effect_from(kMe, 10'500.0f, 0.0f), 2, at(20));
    TEST_ASSERT_FALSE(t.snapshot(at(23)).local_position_stale);
    // A new map starts the measure over: one position is no speed.
    t.on_map_load(proto::MapLoad{2, 1010}, 2, at(100));
    t.on_effect(effect_from(kMe, 90'000.0f, 0.0f), 2, at(101));
    TEST_ASSERT_FALSE(t.snapshot(at(103)).local_position_stale);
}

TEST_CASE(CombatPower, AnEnemyLeadsAtAnyDistanceFromAStalePosition) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    // They flew 300 m with no skill used: the enemy beside them reads 300 m off.
    t.on_identity(placed(300, "Zikel", 90'000, 2, 300.0f), 2, at(1));
    t.on_identity(placed(301, "Lumiel", 204'221, 1, 5.0f), 2, at(1));
    PowerSnapshot s = t.snapshot(at(2));
    TEST_ASSERT_EQ(s.hostile_in_view, 0u);
    TEST_ASSERT_EQ(s.players[0].name, std::string("Lumiel"));
    // Once that position is stale, the range says nothing: the enemy leads.
    s = t.snapshot(at(1) + PowerTracker::kPositionStaleAfter + 1);
    TEST_ASSERT_EQ(s.hostile_in_view, 1u);
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
}

TEST_CASE(CombatPower, WithNoPositionThereIsNoDistance) {
    // The meter started mid-map: no record of the local player's own.
    PowerTracker t = duel();
    t.on_position(step(227, 300.0f, 400.0f), 2, at(2));
    PowerSnapshot s = t.snapshot(at(3));
    TEST_ASSERT_FALSE(s.has_local_position);
    TEST_ASSERT_FALSE(s.players[0].has_distance());
    TEST_ASSERT(nearest(s).empty());
    // Once the local player acts, there is one.
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(4));
    s = t.snapshot(at(5));
    TEST_ASSERT_NEAR(s.players[0].distance_m, 5.0f, 1e-3f);
    // A player never placed has none, and comes last among the nearest.
    t.on_identity(player(300, "Zikel", 201'900), 2, at(6));
    s = t.snapshot(at(7));
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT_FALSE(s.players[0].has_distance());
    TEST_ASSERT_EQ(nearest(s).size(), size_t{2});
    TEST_ASSERT_EQ(nearest(s)[0].name, std::string("Nezekan"));
    TEST_ASSERT_EQ(nearest(s)[1].name, std::string("Zikel"));
}

TEST_CASE(CombatPower, OfACrowdTheNearestAreListedNearestFirst) {
    PowerTracker t = duel();
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(2));
    // A town: each one a metre farther than the last, the farthest the strongest.
    const size_t crowd = PowerTracker::kMaxListed + 8;
    for (size_t i = 0; i < crowd; ++i) {
        const auto id = static_cast<EntityId>(1000 + i);
        proto::Identity someone = player(id, ("Crowd" + std::to_string(i)).c_str(), static_cast<uint32_t>(50'000 + i));
        someone.has_position = true;
        someone.position = proto::Point{100.0f * static_cast<float>(i + 1), 0.0f, 2400.0f};
        t.on_identity(someone, 2, at(3));
    }
    PowerSnapshot s = t.snapshot(at(4));
    TEST_ASSERT_EQ(nearest(s).size(), PowerTracker::kMaxListed);
    TEST_ASSERT_EQ(nearest(s)[0].name, std::string("Crowd0"));
    TEST_ASSERT_NEAR(nearest(s)[0].distance_m, 1.0f, 1e-3f);
    TEST_ASSERT_NEAR(nearest(s).back().distance_m, static_cast<float>(PowerTracker::kMaxListed), 1e-3f);
    // The strongest are still the strongest: Nezekan, then the farthest.
    TEST_ASSERT_EQ(s.players[0].name, std::string("Nezekan"));
    TEST_ASSERT_EQ(s.players[1].name, "Crowd" + std::to_string(crowd - 1));
    // One of them walks up.
    t.on_position(step(static_cast<EntityId>(1000 + crowd - 1), 10.0f, 0.0f), 2, at(5));
    s = t.snapshot(at(6));
    TEST_ASSERT_EQ(nearest(s)[0].name, "Crowd" + std::to_string(crowd - 1));
    TEST_ASSERT_NEAR(nearest(s)[0].distance_m, 0.1f, 1e-3f);
}

TEST_CASE(CombatPower, AnotherMapForgetsWhereEveryoneStood) {
    PowerTracker t = duel();
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(2));
    t.on_position(step(227, 300.0f, 400.0f), 2, at(2));
    TEST_ASSERT(t.snapshot(at(3)).has_local_position);
    // The same connection, another map: the local player's old spot is gone, but
    // for a record of theirs that came just ahead of the load.
    t.on_map_load(proto::MapLoad{2, 1010}, 2, at(100));
    TEST_ASSERT_FALSE(t.snapshot(at(101)).has_local_position);
    t.on_effect(effect_from(kMe, 50.0f, 50.0f), 2, at(199));
    t.on_map_load(proto::MapLoad{3, 62}, 2, at(200));
    TEST_ASSERT(t.snapshot(at(201)).has_local_position);
    // A newer connection, and a new id on it: nothing carries over.
    t.on_identity(own(4987), 3, at(300));
    TEST_ASSERT_FALSE(t.snapshot(at(301)).has_local_position);
    // An id that passes to someone else does not keep the last holder's spot.
    t.on_effect(effect_from(4987, 0.0f, 0.0f), 3, at(302));
    proto::Identity first = player(700, "Lumiel", 90'000);
    first.has_position = true;
    first.position = proto::Point{500.0f, 0.0f, 2400.0f};
    t.on_identity(first, 3, at(303));
    TEST_ASSERT_NEAR(t.snapshot(at(304)).players[0].distance_m, 5.0f, 1e-3f);
    t.on_identity(player(700, "Marchutan", 60'000), 3, at(305));
    TEST_ASSERT_FALSE(t.snapshot(at(306)).players[0].has_distance());
}

TEST_CASE(PowerView, SortedByDistanceTheNearestAreListedWithTheirDistance) {
    PowerTracker t = duel();
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(2));
    t.on_position(step(227, 1200.0f, 0.0f), 2, at(2));
    proto::Identity strong = player(300, "Zikel", 201'900);
    strong.has_position = true;
    strong.position = proto::Point{4000.0f, 0.0f, 2400.0f};
    t.on_identity(strong, 2, at(2));
    app::PowerSettings settings;

    // Off: strongest first, and no distances drawn.
    app::PowerLayout layout = app::power_layout(t.snapshot(at(3)), settings);
    TEST_ASSERT_FALSE(layout.distances);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    // On: nearest first; the bars still measure against the strongest drawn.
    settings.sort_by_distance = true;
    layout = app::power_layout(t.snapshot(at(3)), settings);
    TEST_ASSERT(layout.distances);
    TEST_ASSERT_FALSE(layout.stale);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Nezekan"));
    TEST_ASSERT_NEAR(layout.rows[0].distance_m, 12.0f, 1e-3f);
    TEST_ASSERT_EQ(layout.rows[1].name, std::string("Zikel"));
    TEST_ASSERT_EQ(layout.top, 201'900u);
    // Of more than the list holds, the nearest stay and the rest are counted.
    settings.list_max_players = 1;
    layout = app::power_layout(t.snapshot(at(3)), settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{1});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Nezekan"));
    TEST_ASSERT_EQ(layout.more, 1u);
    // The local player has not acted for a while: the column stays, with no
    // distances in it, and the list is strongest first until they act.
    settings.list_max_players = 8;
    layout = app::power_layout(t.snapshot(at(2) + PowerTracker::kPositionStaleAfter + 1), settings);
    TEST_ASSERT(layout.distances && layout.stale);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    TEST_ASSERT_FALSE(layout.rows[0].has_distance());
    settings.enemies_first = false;
    layout = app::power_layout(t.snapshot(at(2) + PowerTracker::kPositionStaleAfter + 1), settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    settings.enemies_first = true;
    // Their position not known at all: strongest first, as with the sort off.
    const PowerTracker lost = duel();
    layout = app::power_layout(lost.snapshot(at(3)), settings);
    TEST_ASSERT_FALSE(layout.distances);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{1});
}

TEST_CASE(CombatPower, APlayerOfTheOtherFactionIsHostile) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    // Before the local player's own record: no one can be called an enemy.
    t.on_identity(placed(300, "Zikel", 204'221, 2, 30.0f), 2, at(1));
    TEST_ASSERT_FALSE(t.snapshot(at(1)).players[0].hostile);
    TEST_ASSERT_EQ(t.snapshot(at(1)).hostile_in_view, 0u);
    t.on_identity(own(kMe), 2, at(2));
    t.on_identity(placed(301, "Lumiel", 90'000, 1, 5.0f), 2, at(2));
    t.on_identity(player(302, "Vaizel", 120'000), 2, at(2));  // faction not read
    const PowerSnapshot s = t.snapshot(at(3));
    TEST_ASSERT_EQ(s.hostile_in_view, 1u);
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT(s.players[0].hostile);
    TEST_ASSERT_FALSE(s.players[1].hostile);
    TEST_ASSERT_FALSE(s.players[2].hostile);
    // The target says so too.
    PowerTracker fight = t;
    fight.on_cast(press(kMe, 300), 2, at(4));
    TEST_ASSERT(fight.snapshot(at(5)).target.hostile);

    // A member of the party is no enemy, whatever their faction; nor is anyone in
    // a dungeon, whose parties mix both.
    PowerTracker grouped = t;
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Zikel"}};
    grouped.on_party(roster);
    TEST_ASSERT_FALSE(grouped.snapshot(at(4)).players[0].hostile);
    TEST_ASSERT_EQ(grouped.snapshot(at(4)).hostile_in_view, 0u);
    grouped.on_party(proto::PartyRoster{});
    TEST_ASSERT_EQ(grouped.snapshot(at(4)).hostile_in_view, 1u);
    PowerTracker instanced = t;
    instanced.on_map_load(proto::MapLoad{1, 600072}, 2, at(4));
    instanced.on_identity(placed(300, "Zikel", 204'221, 2, 30.0f), 2, at(5));
    TEST_ASSERT_FALSE(instanced.snapshot(at(6)).players[0].hostile);

    // The faction is the character's: it outlasts the map and its ids.
    t.on_values(proto::RemainingHp{4987, true, false, 0, false, 0}, 3);
    t.on_identity(placed(700, "Triniel", 50'000, 2, 10.0f), 3, at(60));
    TEST_ASSERT(t.snapshot(at(61)).players[0].hostile);
    // An id that passes to an ally is no enemy's any more.
    t.on_identity(placed(700, "Marchutan", 60'000, 1, 10.0f), 3, at(62));
    TEST_ASSERT_FALSE(t.snapshot(at(63)).players[0].hostile);
}

namespace {

/// A player of `faction` on Abyss side `side` (0: none, off the Abyss).
proto::Identity sided(EntityId id, const char* name, uint8_t faction, uint8_t side) {
    proto::Identity i = placed(id, name, 100'000, faction, 30.0f);
    i.side = side;
    return i;
}

/// The row of `name` in the snapshot's list; a row with id 0 if it is not there.
PowerRow row_named(const PowerSnapshot& s, const char* name) {
    for (const PowerRow& row : s.players) {
        if (row.name == name) return row;
    }
    return PowerRow{};
}

} // namespace

TEST_CASE(CombatPower, ASideOtherThanTheLocalPlayersIsAnEnemyWhateverTheirFaction) {
    // The same-faction Abyss capture: every record of faction 1, the local player
    // on side 2, the one who fought them on side 1.
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 1010}, 2, at(0));
    t.on_identity(own(kMe), 2, at(0.1));
    t.on_map_load(proto::MapLoad{2, 20}, 2, at(0.4));
    // On the map before the local player's record says their side, the faction
    // decides, as with the meter started mid-map.
    t.on_identity(sided(303, "Vaizel", 2, 2), 2, at(0.5));
    TEST_ASSERT(row_named(t.snapshot(at(0.6)), "Vaizel").enemy_by == EnemyBy::Faction);
    proto::Identity me = own(kMe);
    me.side = 2;
    t.on_identity(me, 2, at(1));
    t.on_identity(sided(300, "Zikel", 1, 1), 2, at(2));
    t.on_identity(sided(301, "Lumiel", 1, 2), 2, at(2));
    t.on_identity(placed(302, "Triniel", 90'000, 2, 30.0f), 2, at(2));  // no side said: the faction
    const PowerSnapshot s = t.snapshot(at(3));
    TEST_ASSERT(row_named(s, "Zikel").hostile);
    TEST_ASSERT(row_named(s, "Zikel").enemy_by == EnemyBy::Side);
    TEST_ASSERT(row_named(s, "Zikel").threat);
    TEST_ASSERT_FALSE(row_named(s, "Lumiel").hostile);
    // Of the other faction, on the local player's side: no enemy.
    TEST_ASSERT_FALSE(row_named(s, "Vaizel").hostile);
    TEST_ASSERT(row_named(s, "Triniel").enemy_by == EnemyBy::Faction);
    TEST_ASSERT_EQ(s.enemies_in_view, 2u);
    // On sight, and a fight after it says so instead.
    t.on_cast(press(300, kMe), 2, at(4));
    TEST_ASSERT(row_named(t.snapshot(at(5)), "Zikel").enemy_by == EnemyBy::Fight);

    // The side is the map's: in town, neither the local player's nor theirs.
    t.on_map_load(proto::MapLoad{2, 1010}, 2, at(10));
    t.on_identity(own(kMe), 2, at(11));
    t.on_identity(sided(310, "Hadis", 1, 0), 2, at(12));
    t.on_identity(sided(311, "Marchutan", 2, 0), 2, at(12));
    const PowerSnapshot town = t.snapshot(at(13));
    TEST_ASSERT_FALSE(row_named(town, "Hadis").hostile);
    TEST_ASSERT(row_named(town, "Marchutan").enemy_by == EnemyBy::WarMode);
    // A party member is none, whatever their side.
    PowerTracker grouped;
    grouped.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    grouped.on_identity(me, 2, at(1));
    grouped.on_identity(sided(300, "Zikel", 1, 1), 2, at(2));
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Zikel"}};
    grouped.on_party(roster);
    TEST_ASSERT_FALSE(row_named(grouped.snapshot(at(3)), "Zikel").hostile);
}

TEST_CASE(CombatPower, OnAnOpenMapOnlyTheOtherFactionInWarModeIsAnEnemy) {
    // A rift into the local player's lands: two of the other faction, one with War
    // Mode on. The one with it off can neither attack nor be attacked.
    PowerPlugin plugin;
    proto::ParsedEvent e;
    e.connection = 2;
    e.ts = at(0);
    e.event = proto::MapLoad{1, 1010};
    plugin.on_event(e);
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    e.ts = at(1);
    e.event = me;
    plugin.on_event(e);
    e.ts = at(2);
    e.event = placed(300, "Zikel", 204'221, 2, 30.0f);
    plugin.on_event(e);
    e.event = placed(301, "Nezekan", 215'000, 2, 20.0f, false);
    plugin.on_event(e);
    e.event = placed(302, "Lumiel", 90'000, 1, 10.0f);
    plugin.on_event(e);
    PowerSnapshot s = plugin.snapshot(at(3));
    TEST_ASSERT_EQ(s.enemies_in_view, 1u);
    TEST_ASSERT_EQ(s.enemies.size(), size_t{1});
    TEST_ASSERT_EQ(s.enemies[0].name, std::string("Zikel"));
    TEST_ASSERT(s.enemies[0].enemy_by == EnemyBy::WarMode);
    TEST_ASSERT_FALSE(row_named(s, "Nezekan").hostile);
    // Only enemies lists the one in War Mode alone.
    app::PowerSettings settings;
    settings.only_enemies = true;
    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{1});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(layout.more, 0u);

    // Switched on in view (its 54 36), and off by its effect taken off.
    e.ts = at(4);
    e.event = proto::WarMode{301, true};
    plugin.on_event(e);
    s = plugin.snapshot(at(5));
    TEST_ASSERT_EQ(s.enemies_in_view, 2u);
    TEST_ASSERT(row_named(s, "Nezekan").hostile);
    proto::BuffApplied guardian;
    guardian.target = 300;
    guardian.instance = 61;
    guardian.buff_id = 10014;  // Spacetime Guardian Level 1
    guardian.permanent = true;
    e.event = guardian;
    plugin.on_event(e);
    e.ts = at(6);
    e.event = proto::BuffRemoved{300, 10014};
    plugin.on_event(e);
    s = plugin.snapshot(at(7));
    TEST_ASSERT_FALSE(row_named(s, "Zikel").hostile);
    TEST_ASSERT_EQ(s.enemies_in_view, 1u);
    TEST_ASSERT_EQ(s.enemies[0].name, std::string("Nezekan"));
}

TEST_CASE(CombatPower, WhoeverFightsIsAnEnemyWhateverTheirFaction) {
    // The arena capture: an opponent of the local player's own faction, and no side.
    const auto arena = [] {
        PowerTracker t;
        t.on_map_load(proto::MapLoad{1, 61}, 2, at(0));
        t.on_identity(own(kMe), 2, at(1));
        t.on_identity(placed(227, "Nezekan", 134'667, 1, 20.0f), 2, at(1.4));
        return t;
    };
    PowerTracker t = arena();
    TEST_ASSERT_FALSE(t.snapshot(at(2)).players[0].hostile);
    // Their first skill on the local player marks them...
    t.on_cast(press(227, kMe), 2, at(30));
    PowerSnapshot s = t.snapshot(at(31));
    TEST_ASSERT(s.players[0].hostile);
    TEST_ASSERT(s.players[0].enemy_by == EnemyBy::Fight);
    TEST_ASSERT(s.players[0].threat);
    TEST_ASSERT_EQ(s.enemies_in_view, 1u);
    TEST_ASSERT_EQ(s.hostile_in_view, 1u);
    // ...and so does the local player's on them.
    PowerTracker first = arena();
    first.on_cast(press(kMe, 227), 2, at(30));
    TEST_ASSERT(first.snapshot(at(31)).players[0].enemy_by == EnemyBy::Fight);

    // Out of view and back under a new id, the character is still marked.
    t.on_left_view(proto::LeftView{227, 1}, 2);
    TEST_ASSERT_EQ(t.snapshot(at(39)).enemies_in_view, 0u);
    t.on_identity(placed(228, "Nezekan", 134'667, 1, 20.0f), 2, at(40));
    TEST_ASSERT(t.snapshot(at(41)).players[0].hostile);
    // Someone else on their old id is not.
    t.on_identity(placed(227, "Lumiel", 90'000, 1, 5.0f), 2, at(42));
    TEST_ASSERT_FALSE(row_named(t.snapshot(at(43)), "Lumiel").hostile);
    // A reload of the map keeps it; another map forgets it.
    t.on_map_load(proto::MapLoad{2, 61}, 2, at(50));
    TEST_ASSERT(row_named(t.snapshot(at(51)), "Nezekan").hostile);
    t.on_map_load(proto::MapLoad{3, 1010}, 2, at(60));
    t.on_identity(placed(229, "Nezekan", 134'667, 1, 20.0f), 2, at(61));
    TEST_ASSERT_FALSE(row_named(t.snapshot(at(62)), "Nezekan").hostile);
    // So does a newer connection: back in town, say.
    PowerTracker after = arena();
    after.on_cast(press(227, kMe), 2, at(30));
    after.on_identity(own(kMe + 1), 3, at(70));
    after.on_identity(placed(229, "Nezekan", 134'667, 1, 20.0f), 3, at(71));
    TEST_ASSERT_FALSE(after.snapshot(at(72)).players[0].hostile);
}

TEST_CASE(CombatPower, OnlyAPressBetweenThePartyAndAnotherPlayerMarksThem) {
    PowerTracker t = open_world();
    // A party member and six strangers, all of the local player's faction.
    t.on_identity(placed(301, "Lumiel", 90'000, 1, 5.0f), 2, at(2));
    const char* const strangers[] = {"Zikel", "Triniel", "Vaizel", "Hadis", "Marchutan", "Kaisinel"};
    for (EntityId i = 0; i < 6; ++i) t.on_identity(placed(400 + i, strangers[i], 90'000, 1, 10.0f), 2, at(2));
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Lumiel"}};
    t.on_party(roster);

    // A party member's press on a stranger, and a stranger's on a party member.
    t.on_cast(press(301, 400), 2, at(3));
    t.on_cast(press(401, 301), 2, at(3));
    // None of these: a press between two strangers; a passive going off; a
    // self-cast; the party on the local player and back; a press on a corpse; a
    // press over an older connection.
    t.on_cast(press(402, 403), 2, at(3));
    proto::SkillCast proc = press(kMe, 404);
    proc.pressed = false;
    t.on_cast(proc, 2, at(3));
    t.on_cast(press(404, 404), 2, at(3));
    t.on_cast(press(301, kMe), 2, at(3));
    t.on_cast(press(kMe, 301), 2, at(3));
    t.on_values(proto::RemainingHp{405, false, true, 0, false, 0}, 2);
    t.on_cast(press(kMe, 405), 2, at(4));
    t.on_cast(press(kMe, 402), 1, at(4));

    const PowerSnapshot s = t.snapshot(at(5));
    TEST_ASSERT(row_named(s, "Zikel").enemy_by == EnemyBy::Fight);
    TEST_ASSERT(row_named(s, "Triniel").enemy_by == EnemyBy::Fight);
    for (const char* name : {"Lumiel", "Vaizel", "Hadis", "Marchutan", "Kaisinel"}) {
        TEST_ASSERT_FALSE(row_named(s, name).hostile);
    }
    TEST_ASSERT_EQ(s.enemies_in_view, 2u);
    // all_enemies, what aion2meter-replay --enemies follows, is the same two.
    TEST_ASSERT_EQ(t.all_enemies(at(5)).size(), size_t{2});
}

TEST_CASE(CombatPower, EnemiesLeadBothListsAndNoCrowdHidesOne) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    // A crowd of allies, every one stronger and nearer than the two enemies.
    for (size_t i = 0; i < PowerTracker::kMaxListed + 6; ++i) {
        t.on_identity(placed(static_cast<EntityId>(1000 + i), ("Ally" + std::to_string(i)).c_str(),
                             static_cast<uint32_t>(200'000 + i), 1, static_cast<float>(i + 1)),
                      2, at(2));
    }
    t.on_identity(placed(300, "Zikel", 60'000, 2, 90.0f), 2, at(3));
    t.on_identity(placed(301, "Triniel", 80'000, 2, 120.0f), 2, at(3));
    const PowerSnapshot s = t.snapshot(at(4));
    TEST_ASSERT_EQ(s.hostile_in_view, 2u);
    TEST_ASSERT_EQ(s.list(false, ListOrder{}, PowerTracker::kMaxListed + 5).size(), PowerTracker::kMaxListed);
    // Strongest first within each group.
    TEST_ASSERT_EQ(s.players[0].name, std::string("Triniel"));
    TEST_ASSERT_EQ(s.players[1].name, std::string("Zikel"));
    TEST_ASSERT_EQ(s.players[2].name, "Ally" + std::to_string(PowerTracker::kMaxListed + 5));
    // Nearest first within each group.
    TEST_ASSERT_EQ(nearest(s)[0].name, std::string("Zikel"));
    TEST_ASSERT_NEAR(nearest(s)[0].distance_m, 90.0f, 1e-3f);
    TEST_ASSERT_EQ(nearest(s)[1].name, std::string("Triniel"));
    TEST_ASSERT_EQ(nearest(s)[2].name, std::string("Ally0"));

    // One who has fallen out of reach keeps their mark and loses their lead.
    PowerTracker later = t;
    later.on_position(step(301, 100.0f * (PowerTracker::kEnemyRange + 50.0f), 0.0f), 2, at(5));
    const PowerSnapshot far = later.snapshot(at(6));
    TEST_ASSERT_EQ(far.hostile_in_view, 1u);
    TEST_ASSERT_EQ(nearest(far)[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(nearest(far)[1].name, std::string("Ally0"));
    TEST_ASSERT_EQ(far.players[0].name, std::string("Zikel"));
    TEST_ASSERT_FALSE(far.players[1].hostile);

    // The view keeps them first, or with the switch off puts all in one order.
    app::PowerSettings settings;
    settings.list_max_players = 3;
    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Triniel"));
    TEST_ASSERT(layout.rows[0].hostile && layout.rows[1].hostile && !layout.rows[2].hostile);
    settings.enemies_first = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_FALSE(layout.rows[0].hostile);
    TEST_ASSERT_EQ(layout.rows[0].name, "Ally" + std::to_string(PowerTracker::kMaxListed + 5));
    settings.sort_by_distance = true;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Ally0"));
    settings.enemies_first = true;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
}

TEST_CASE(PowerView, EnemiesFirstOffListsTheStrongestOrTheNearestOfAll) {
    PowerTracker t = open_world();
    // A crowd of allies a metre apart, stronger than six enemies in reach.
    for (size_t i = 0; i < 20; ++i) {
        t.on_identity(placed(static_cast<EntityId>(1000 + i), ("Ally" + std::to_string(i)).c_str(),
                             static_cast<uint32_t>(200'000 + i), 1, static_cast<float>(i + 1)),
                      2, at(2));
    }
    for (size_t i = 0; i < 6; ++i) {
        t.on_identity(placed(static_cast<EntityId>(300 + i), ("Enemy" + std::to_string(i)).c_str(),
                             static_cast<uint32_t>(40'000 + i), 2, 100.0f),
                      2, at(2));
    }
    const PowerSnapshot s = t.snapshot(at(3));
    app::PowerSettings settings;  // eight rows
    // Enemies first: the six, then the strongest allies.
    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{8});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Enemy5"));
    TEST_ASSERT_EQ(layout.rows[6].name, std::string("Ally19"));
    // Off: the strongest eight of all. A cut that put the enemies first left two of
    // them in rows 7 and 8.
    settings.enemies_first = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{8});
    for (const PowerRow& row : layout.rows) TEST_ASSERT_FALSE(row.hostile);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Ally19"));
    TEST_ASSERT_EQ(layout.rows[7].name, std::string("Ally12"));
    // By distance, the nearest eight of all.
    settings.sort_by_distance = true;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Ally0"));
    TEST_ASSERT_EQ(layout.rows[7].name, std::string("Ally7"));
    TEST_ASSERT_EQ(layout.more, 18u);
}

TEST_CASE(PowerView, OnlyEnemiesByDistanceListsTheNearestOfACrowdOfThem) {
    PowerTracker t = open_world();
    // More enemies in reach than a list holds, the nearer the weaker.
    for (size_t i = 0; i < PowerTracker::kMaxListed + 2; ++i) {
        t.on_identity(placed(static_cast<EntityId>(300 + i), ("Enemy" + std::to_string(i)).c_str(),
                             static_cast<uint32_t>(50'000 + 1000 * i), 2, 10.0f + 5.0f * static_cast<float>(i)),
                      2, at(2));
    }
    const PowerSnapshot s = t.snapshot(at(3));
    app::PowerSettings settings;
    settings.only_enemies = true;
    settings.sort_by_distance = true;
    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT(layout.distances && !layout.stale);
    // The nearest first: cut to the strongest twelve before the sort, the two
    // nearest were gone.
    TEST_ASSERT_EQ(layout.rows.size(), size_t{8});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Enemy0"));
    TEST_ASSERT_NEAR(layout.rows[0].distance_m, 10.0f, 1e-3f);
    TEST_ASSERT_EQ(layout.rows[7].name, std::string("Enemy7"));
    TEST_ASSERT_EQ(layout.more, 6u);
    // By strength, the strongest.
    settings.sort_by_distance = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, "Enemy" + std::to_string(PowerTracker::kMaxListed + 1));
}

TEST_CASE(PowerView, OnlyEnemiesListsEveryEnemyAndKeepsTheTarget) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    // A crowd of allies, every one stronger and nearer than the enemies.
    for (size_t i = 0; i < PowerTracker::kMaxListed + 6; ++i) {
        t.on_identity(placed(static_cast<EntityId>(1000 + i), ("Ally" + std::to_string(i)).c_str(),
                             static_cast<uint32_t>(200'000 + i), 1, static_cast<float>(i + 1)),
                      2, at(2));
    }
    // One enemy in reach, one out of it, one dead.
    t.on_identity(placed(300, "Zikel", 60'000, 2, 90.0f), 2, at(3));
    t.on_identity(placed(301, "Triniel", 80'000, 2, PowerTracker::kEnemyRange + 50.0f), 2, at(3));
    t.on_identity(placed(302, "Hadis", 70'000, 2, 30.0f), 2, at(3));
    t.on_values(proto::RemainingHp{302, false, true, 0, false, 0}, 2);
    // A skill pressed on a party member: the target, though no enemy.
    proto::PartyRoster roster;
    roster.members = {proto::PartyMember{"Ariel"}, proto::PartyMember{"Ally0"}};
    t.on_party(roster);
    t.on_cast(press(kMe, 1000), 2, at(4));
    const PowerSnapshot s = t.snapshot(at(4));

    // The crowd's cut keeps the one that leads and loses the other two...
    const auto among_players = [&](const char* name) {
        return std::any_of(s.players.begin(), s.players.end(), [&](const PowerRow& row) { return row.name == name; });
    };
    TEST_ASSERT_FALSE(among_players("Triniel"));
    TEST_ASSERT_FALSE(among_players("Hadis"));
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT_FALSE(s.players[1].hostile);
    // ...which the enemies' own list keeps, the one in reach first.
    TEST_ASSERT_EQ(s.enemies_in_view, 3u);
    TEST_ASSERT_EQ(s.hostile_in_view, 1u);
    TEST_ASSERT_EQ(s.enemies.size(), size_t{3});
    TEST_ASSERT_EQ(s.enemies[0].name, std::string("Zikel"));
    TEST_ASSERT(s.enemies[0].threat);
    TEST_ASSERT_EQ(s.enemies[1].name, std::string("Triniel"));
    TEST_ASSERT_FALSE(s.enemies[1].threat);
    TEST_ASSERT_EQ(s.enemies[2].name, std::string("Hadis"));
    TEST_ASSERT(s.enemies[2].dead);

    app::PowerSettings settings;
    settings.only_enemies = true;
    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{3});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(layout.rows[1].name, std::string("Triniel"));
    TEST_ASSERT_EQ(layout.rows[2].name, std::string("Hadis"));
    TEST_ASSERT_EQ(layout.more, 0u);
    // The ally they aimed at still shows, on a line of their own.
    TEST_ASSERT_EQ(layout.target_line.name, std::string("Ally0"));
    TEST_ASSERT_EQ(layout.target, EntityId{0});
    // The rest counted are enemies, not the crowd.
    settings.list_max_players = 2;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{2});
    TEST_ASSERT_EQ(layout.more, 1u);

    // By distance: the one in reach still leads, then the nearest.
    settings.list_max_players = 8;
    settings.sort_by_distance = true;
    layout = app::power_layout(s, settings);
    TEST_ASSERT(layout.distances);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(layout.rows[1].name, std::string("Hadis"));
    TEST_ASSERT_EQ(layout.rows[2].name, std::string("Triniel"));
    // Enemies first off: one order for them all.
    settings.enemies_first = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Hadis"));
    TEST_ASSERT_EQ(layout.rows[1].name, std::string("Zikel"));
    settings.sort_by_distance = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Triniel"));
    TEST_ASSERT_EQ(layout.rows[2].name, std::string("Zikel"));

    // An enemy aimed at is marked in their row.
    t.on_cast(press(kMe, 301), 2, at(5));
    layout = app::power_layout(t.snapshot(at(5)), settings);
    TEST_ASSERT_EQ(layout.target, EntityId{301});
    TEST_ASSERT_EQ(layout.target_line.id, EntityId{0});

    // No enemies and no target: nothing to draw, though the map is full.
    PowerSnapshot allies = s;
    allies.enemies.clear();
    allies.enemies_in_view = 0;
    allies.target = PowerRow{};
    TEST_ASSERT(app::power_layout(allies, settings).empty());
    TEST_ASSERT_FALSE(app::power_layout(allies, app::PowerSettings{}).empty());
}

TEST_CASE(CombatPower, APlayerWhoLeavesViewLeavesTheList) {
    PowerTracker t = duel();
    t.on_identity(player(300, "Zikel", 90'000), 2, at(2));
    t.on_cast(press(kMe, 227), 2, at(3));
    TEST_ASSERT_EQ(t.snapshot(at(4)).in_view, 2u);

    // Another connection's, and the local player's own, say nothing of this list.
    t.on_left_view(proto::LeftView{300, 1}, 1);
    t.on_left_view(proto::LeftView{kMe, 4}, 2);
    TEST_ASSERT_EQ(t.snapshot(at(4)).in_view, 2u);
    TEST_ASSERT_EQ(t.local(), kMe);

    t.on_left_view(proto::LeftView{300, 1}, 2);
    PowerSnapshot s = t.snapshot(at(5));
    TEST_ASSERT_EQ(s.in_view, 1u);
    TEST_ASSERT_EQ(s.players.size(), size_t{1});
    TEST_ASSERT_EQ(s.players[0].name, std::string("Nezekan"));
    // The target leaving takes the target with them.
    t.on_left_view(proto::LeftView{227, 10}, 2);
    s = t.snapshot(at(6));
    TEST_ASSERT_EQ(s.in_view, 0u);
    TEST_ASSERT_EQ(s.target.id, EntityId{0});
    // Back in view, their record comes again, and so do they.
    t.on_identity(player(300, "Zikel", 90'000), 2, at(20));
    TEST_ASSERT_EQ(t.snapshot(at(21)).players[0].name, std::string("Zikel"));
}

TEST_CASE(CombatPower, ADeadEnemyLeadsNothing) {
    PowerTracker t;
    t.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    proto::Identity me = own(kMe);
    me.has_position = true;
    me.position = proto::Point{0.0f, 0.0f, 2400.0f};
    t.on_identity(me, 2, at(1));
    t.on_identity(placed(300, "Zikel", 60'000, 2, 10.0f), 2, at(2));
    t.on_identity(placed(301, "Lumiel", 200'000, 1, 5.0f), 2, at(2));
    TEST_ASSERT_EQ(t.snapshot(at(3)).players[0].name, std::string("Zikel"));

    // HP 0: still listed, still marked, but no threat.
    t.on_values(proto::RemainingHp{300, false, true, 0, false, 0}, 2);
    PowerSnapshot s = t.snapshot(at(4));
    TEST_ASSERT_EQ(s.in_view, 2u);
    TEST_ASSERT_EQ(s.hostile_in_view, 0u);
    TEST_ASSERT_EQ(s.players[0].name, std::string("Lumiel"));
    TEST_ASSERT(s.players[1].dead);
    TEST_ASSERT(s.players[1].hostile);
    TEST_ASSERT_EQ(nearest(s)[0].name, std::string("Lumiel"));
    // Another connection's HP is someone else's.
    t.on_values(proto::RemainingHp{300, false, true, 18'000, false, 0}, 1);
    TEST_ASSERT(t.snapshot(at(5)).players[1].dead);
    // Up again, they lead again.
    t.on_values(proto::RemainingHp{300, false, true, 18'000, false, 0}, 2);
    s = t.snapshot(at(6));
    TEST_ASSERT_EQ(s.hostile_in_view, 1u);
    TEST_ASSERT_EQ(s.players[0].name, std::string("Zikel"));
    TEST_ASSERT_FALSE(s.players[0].dead);
    // HP of someone not listed changes nothing, and names no local player.
    t.on_values(proto::RemainingHp{999, false, true, 0, false, 0}, 2);
    TEST_ASSERT_EQ(t.snapshot(at(7)).in_view, 2u);
    TEST_ASSERT_EQ(t.local(), kMe);
    // An id that passes to someone else starts alive.
    t.on_values(proto::RemainingHp{300, false, true, 0, false, 0}, 2);
    t.on_identity(placed(300, "Triniel", 70'000, 2, 10.0f), 2, at(8));
    TEST_ASSERT_FALSE(t.snapshot(at(9)).players[0].dead);
}

TEST_CASE(PowerView, FormatsADistanceInWholeMetres) {
    TEST_ASSERT_EQ(app::format_distance(-1.0f), std::string("-"));
    TEST_ASSERT_EQ(app::format_distance(0.2f), std::string("0 m"));
    TEST_ASSERT_EQ(app::format_distance(11.6f), std::string("12 m"));
    TEST_ASSERT_EQ(app::format_distance(1240.0f), std::string("1,240 m"));
}

TEST_CASE(PowerView, FormatsWithThousandsSeparators) {
    TEST_ASSERT_EQ(app::format_power(0), std::string("-"));
    TEST_ASSERT_EQ(app::format_power(999), std::string("999"));
    TEST_ASSERT_EQ(app::format_power(4'756), std::string("4,756"));
    TEST_ASSERT_EQ(app::format_power(134'667), std::string("134,667"));
    TEST_ASSERT_EQ(app::format_power(1'234'567), std::string("1,234,567"));
}

TEST_CASE(PowerView, ShortensTheOverlaysFiguresToThreeDigits) {
    TEST_ASSERT_EQ(app::format_power_short(0), std::string("-"));
    TEST_ASSERT_EQ(app::format_power_short(999), std::string("999"));
    TEST_ASSERT_EQ(app::format_power_short(4'756), std::string("4.76k"));
    TEST_ASSERT_EQ(app::format_power_short(9'996), std::string("10.0k"));
    TEST_ASSERT_EQ(app::format_power_short(98'300), std::string("98.3k"));
    TEST_ASSERT_EQ(app::format_power_short(99'960), std::string("100k"));
    TEST_ASSERT_EQ(app::format_power_short(100'000), std::string("100k"));
    TEST_ASSERT_EQ(app::format_power_short(134'667), std::string("135k"));
    TEST_ASSERT_EQ(app::format_power_short(999'600), std::string("1.00M"));
    TEST_ASSERT_EQ(app::format_power_short(1'234'567), std::string("1.23M"));
}

TEST_CASE(PowerView, TheListMarksTheTargetOrShowsItAboveTheStrongest) {
    PowerTracker t = duel();
    t.on_identity(player(300, "Zikel", 201'900), 2, at(2));
    t.on_cast(press(kMe, 227), 2, at(3));
    const PowerSnapshot s = t.snapshot(at(4));
    app::PowerSettings settings;

    app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{2});
    TEST_ASSERT_EQ(layout.target, EntityId{227});
    TEST_ASSERT_EQ(layout.target_line.id, EntityId{0});  // marked in its row instead
    TEST_ASSERT_EQ(layout.top, 201'900u);

    TEST_ASSERT_EQ(layout.more, 0u);

    // The opponent pressed on has fought: an enemy, who leads with enemies first.
    settings.list_max_players = 1;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{1});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Nezekan"));
    TEST_ASSERT(layout.rows[0].hostile);
    TEST_ASSERT_EQ(layout.target, EntityId{227});

    // More players than the setting lists: the strongest, a count of the rest, and
    // the target on a line of their own when they are not among them.
    settings.enemies_first = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{1});
    TEST_ASSERT_EQ(layout.rows[0].name, std::string("Zikel"));
    TEST_ASSERT_EQ(layout.more, 1u);
    TEST_ASSERT_EQ(layout.target, EntityId{0});
    TEST_ASSERT_EQ(layout.target_line.id, EntityId{227});
    TEST_ASSERT_EQ(layout.top, 201'900u);
    TEST_ASSERT_FALSE(layout.empty());
    // The list switched off: the target alone.
    settings = app::PowerSettings{};
    settings.show_list = false;
    layout = app::power_layout(s, settings);
    TEST_ASSERT(layout.rows.empty());
    TEST_ASSERT_EQ(layout.more, 0u);
    TEST_ASSERT_EQ(layout.target_line.name, std::string("Nezekan"));
    TEST_ASSERT_EQ(layout.top, 134'667u);
    // With no target, a crowd still lists its strongest.
    PowerSnapshot crowd = s;
    crowd.target = PowerRow{};
    crowd.in_view = 40;
    layout = app::power_layout(crowd, app::PowerSettings{});
    TEST_ASSERT_EQ(layout.rows.size(), size_t{2});
    TEST_ASSERT_EQ(layout.more, 38u);

    // Nothing to draw before anyone is seen.
    TEST_ASSERT(app::power_layout(PowerSnapshot{}, app::PowerSettings{}).empty());
}

namespace {

/// `who`, with the Abyss rank, level and item level their record's end gave.
proto::Identity ranked(proto::Identity who, uint8_t rank, uint8_t level, uint32_t item_level) {
    who.abyss_rank = rank;
    who.level = level;
    who.item_level = item_level;
    return who;
}

} // namespace

TEST_CASE(CombatPower, RowsCarryTheRankAndLevelsTheirRecordGave) {
    PowerTracker t = duel();
    // The arena capture's opponent: item level 2,700, their character page's.
    t.on_identity(ranked(player(227, "Nezekan", 134'667), 6, 45, 2'700), 2, at(2));
    t.on_identity(player(300, "Zikel", 90'000), 2, at(2));  // a record whose end gave neither
    t.on_cast(press(kMe, 227), 2, at(3));
    PowerSnapshot s = t.snapshot(at(4));
    const PowerRow opponent = row_named(s, "Nezekan");
    TEST_ASSERT_EQ(opponent.abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(opponent.level, uint8_t{45});
    TEST_ASSERT_EQ(opponent.item_level, 2'700u);
    TEST_ASSERT_EQ(row_named(s, "Zikel").abyss_rank, uint8_t{0});
    TEST_ASSERT_EQ(row_named(s, "Zikel").level, uint8_t{0});
    TEST_ASSERT_EQ(row_named(s, "Zikel").item_level, 0u);
    // The target, the enemies' list and replay's --enemies carry them too.
    TEST_ASSERT_EQ(s.target.abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(s.target.item_level, 2'700u);
    TEST_ASSERT_EQ(s.enemies.size(), size_t{1});
    TEST_ASSERT_EQ(s.enemies[0].level, uint8_t{45});
    TEST_ASSERT_EQ(s.enemies[0].item_level, 2'700u);
    TEST_ASSERT_EQ(t.all_enemies(at(5)).size(), size_t{1});
    TEST_ASSERT_EQ(t.all_enemies(at(5))[0].abyss_rank, uint8_t{6});
    // Sent again with an end that did not read: what it gave stays, as the figure does.
    t.on_identity(player(227, "Nezekan", 0), 2, at(5));
    s = t.snapshot(at(6));
    TEST_ASSERT_EQ(row_named(s, "Nezekan").abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(row_named(s, "Nezekan").item_level, 2'700u);
    // A character back under a new id brings them along; whoever is given an id
    // brings their own.
    t.on_identity(player(555, "Nezekan", 0), 2, at(7));
    t.on_identity(player(300, "Marchutan", 60'000), 2, at(7));
    s = t.snapshot(at(8));
    TEST_ASSERT_EQ(row_named(s, "Nezekan").id, EntityId{555});
    TEST_ASSERT_EQ(row_named(s, "Nezekan").abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(row_named(s, "Marchutan").item_level, 0u);
}

TEST_CASE(PowerView, FormatsTheGearScoreAsThePvpOverlayDoes) {
    TEST_ASSERT(app::format_gear_score(0).empty());
    TEST_ASSERT_EQ(app::format_gear_score(887), std::string("887 GS"));
    TEST_ASSERT_EQ(app::format_gear_score(3'169), std::string("3,169 GS"));
}

TEST_CASE(CombatPower, ATransformedEnemyNearIsMarkedAndCounted) {
    PowerTracker t = open_world();
    t.on_heartbeat(server_ms(at(1)), at(1));
    // The Nov 13 Abyss capture's General, of the other faction here, 30 m off: their
    // record says it, and lists the transformation, 857.4 s of it left.
    proto::Identity general = placed(227, "Nezekan", 203'643, 2, 30.0f);
    general.transform_instance = 79;
    t.on_identity(general, 2, at(2));
    t.on_effect(transformation(227, 45003501, 79, at(2), true, 857'400), 2, at(2));
    // An ally transforms in view; an enemy far off is transformed too.
    t.on_identity(placed(228, "Kaisinel", 217'168, 1, 20.0f), 2, at(2));
    t.on_effect(transformation(228, 45001001, 231, at(2.5), false), 2, at(2.5));
    t.on_identity(placed(229, "Zikel", 190'000, 2, 500.0f), 2, at(2));
    t.on_effect(transformation(229, 45001001, 12, at(2), true), 2, at(2));

    PowerSnapshot s = t.snapshot(at(3));
    const auto row = [&](const char* name) {
        const auto found = std::find_if(s.players.begin(), s.players.end(),
                                        [&](const PowerRow& r) { return r.name == name; });
        return found != s.players.end() ? *found : PowerRow{};
    };
    TEST_ASSERT(row("Nezekan").transformed);
    TEST_ASSERT_EQ(row("Nezekan").transform_tier, uint8_t{1});
    TEST_ASSERT(row("Nezekan").threat);
    TEST_ASSERT(row("Kaisinel").transformed);
    TEST_ASSERT_EQ(row("Kaisinel").transform_tier, uint8_t{2});
    TEST_ASSERT_FALSE(row("Kaisinel").hostile);
    TEST_ASSERT(row("Zikel").transformed);
    TEST_ASSERT_FALSE(row("Zikel").threat);
    // Only the enemy near counts: no ally, and none out of range.
    TEST_ASSERT_EQ(s.transformed_threats, 1u);
    TEST_ASSERT_EQ(t.all_enemies(at(3)).size(), size_t{2});
    TEST_ASSERT(std::all_of(s.enemies.begin(), s.enemies.end(), [](const PowerRow& r) { return r.transformed; }));
    // The target carries it.
    t.on_cast(press(kMe, 227), 2, at(4));
    s = t.snapshot(at(4));
    TEST_ASSERT(s.target.transformed);
    TEST_ASSERT_EQ(s.target.transform_tier, uint8_t{1});

    // Its 1a 92 ends the ally's; the General's runs out at its stated end.
    t.on_effect_removed(proto::BuffRemoved{228, 45001001}, 2);
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(858));
    s = t.snapshot(at(858));
    TEST_ASSERT_FALSE(row("Kaisinel").transformed);
    TEST_ASSERT(row("Nezekan").transformed);
    TEST_ASSERT_EQ(s.transformed_threats, 1u);
    t.on_effect(effect_from(kMe, 0.0f, 0.0f), 2, at(860));
    s = t.snapshot(at(860));
    TEST_ASSERT_FALSE(row("Nezekan").transformed);
    TEST_ASSERT_EQ(row("Nezekan").transform_tier, uint8_t{0});
    TEST_ASSERT_EQ(s.transformed_threats, 0u);
}

TEST_CASE(PowerView, ATransformedEnemyNearIsSaidAboveTheRows) {
    PowerSnapshot s;
    s.transformed_threats = 1;
    app::PowerSettings settings;
    settings.show_list = false;
    // With the list off and no target, the warning alone keeps the overlay up.
    const app::PowerLayout layout = app::power_layout(s, settings);
    TEST_ASSERT_EQ(layout.transformed_threats, 1u);
    TEST_ASSERT_FALSE(layout.empty());
    TEST_ASSERT(app::power_layout(PowerSnapshot{}, settings).empty());
    const std::string one = app::transform_warning(1);
    TEST_ASSERT(one.ends_with(" 1 transformed enemy near"));
    TEST_ASSERT(app::transform_warning(3).ends_with(" 3 transformed enemies near"));
    TEST_ASSERT(app::transform_badge(2).ends_with("II"));
    TEST_ASSERT_FALSE(app::transform_badge(0).ends_with("I"));
}

TEST_CASE(PowerView, ATransformedPlayersBadgeTakesTheRankRoomFirst) {
    using app::RowExtras;
    using app::RowWidths;
    constexpr float kGap = 6.0f;
    constexpr float kLeast = 20.0f;
    // Room for the name, a whole rank and the gear scores' column without a badge
    // (60 + 6 + 80 + 6 + 50 = 202); a 30-wide badge takes 36 of it first.
    const RowWidths plain{210.0f, 60.0f, 80.0f, 50.0f, 0.0f};
    const RowWidths transformed{210.0f, 60.0f, 80.0f, 50.0f, 30.0f};
    TEST_ASSERT(RowExtras::fit({plain}, kGap, kLeast).gear_scores);
    RowExtras e = RowExtras::fit({transformed}, kGap, kLeast);
    TEST_ASSERT_FALSE(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[0], 80.0f);
    // Narrower: the rank is cut for the badge (140 - 36 - 60 - 6 = 38), and then left
    // out, the badge still drawn.
    e = RowExtras::fit({RowWidths{140.0f, 60.0f, 80.0f, 50.0f, 30.0f}}, kGap, kLeast);
    TEST_ASSERT_EQ(e.ranks[0], 38.0f);
    e = RowExtras::fit({RowWidths{120.0f, 60.0f, 80.0f, 50.0f, 30.0f}}, kGap, kLeast);
    TEST_ASSERT_EQ(e.ranks[0], 0.0f);
}

TEST_CASE(PowerView, TheRowsShowTheRankAndGearScoreWhereThereIsRoom) {
    using app::RowExtras;
    using app::RowWidths;
    constexpr float kGap = 6.0f;
    constexpr float kLeast = 20.0f;
    // Two rows with room for everything: each rank whole, and the gear scores in a
    // column as wide as the wider (50).
    const RowWidths a{260.0f, 60.0f, 80.0f, 50.0f, 0.0f};
    const RowWidths b{260.0f, 50.0f, 100.0f, 46.0f, 0.0f};
    RowExtras e = RowExtras::fit({a, b}, kGap, kLeast);
    TEST_ASSERT(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks.size(), size_t{2});
    TEST_ASSERT_EQ(e.ranks[0], 80.0f);
    TEST_ASSERT_EQ(e.ranks[1], 100.0f);

    // Narrower: the rank comes first. Short of room for the first row's whole rank
    // beside the column (60 + 6 + 80 + 6 + 50 = 202), no row has a gear score.
    const auto at_room = [](RowWidths r, float room) {
        r.room = room;
        return r;
    };
    e = RowExtras::fit({at_room(a, 200.0f), at_room(b, 200.0f)}, kGap, kLeast);
    TEST_ASSERT_FALSE(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[0], 80.0f);
    TEST_ASSERT_EQ(e.ranks[1], 100.0f);
    // Narrower still: the ranks are cut to their rows.
    e = RowExtras::fit({at_room(a, 140.0f), at_room(b, 140.0f)}, kGap, kLeast);
    TEST_ASSERT_FALSE(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[0], 74.0f);
    TEST_ASSERT_EQ(e.ranks[1], 84.0f);

    // A row with no gear score holds no column back, and its rank stops before it;
    // one with no rank needs room for its name and the column alone.
    const RowWidths no_score{260.0f, 60.0f, 200.0f, 0.0f, 0.0f};
    const RowWidths no_rank{260.0f, 190.0f, 0.0f, 50.0f, 0.0f};
    e = RowExtras::fit({a, b, no_score, no_rank}, kGap, kLeast);
    TEST_ASSERT(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[2], 138.0f);  // 260 - 60 - 6 - (50 + 6)
    TEST_ASSERT_EQ(e.ranks[3], 0.0f);

    // Too little room for more than a stub of the rank: none.
    e = RowExtras::fit({RowWidths{100.0f, 80.0f, 80.0f, 0.0f, 0.0f}}, kGap, kLeast);
    TEST_ASSERT_EQ(e.ranks[0], 0.0f);  // 14 left
    // A name cut to its row: neither.
    e = RowExtras::fit({RowWidths{180.0f, 200.0f, 80.0f, 50.0f, 0.0f}}, kGap, kLeast);
    TEST_ASSERT_FALSE(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[0], 0.0f);
    // Nothing known of anyone: nothing.
    e = RowExtras::fit({RowWidths{220.0f, 60.0f, 0.0f, 0.0f, 0.0f}}, kGap, kLeast);
    TEST_ASSERT_FALSE(e.gear_scores);
    TEST_ASSERT_EQ(e.ranks[0], 0.0f);
    TEST_ASSERT(RowExtras::fit({}, kGap, kLeast).ranks.empty());

    // The layout draws them unless switched off.
    app::PowerSettings settings;
    TEST_ASSERT(app::power_layout(PowerSnapshot{}, settings).rank_and_gear_score);
    settings.show_rank_and_gear_score = false;
    TEST_ASSERT_FALSE(app::power_layout(PowerSnapshot{}, settings).rank_and_gear_score);
}
