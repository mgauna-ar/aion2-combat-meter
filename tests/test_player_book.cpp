#include "test_framework.hpp"

#include "game/abyss_ranks.hpp"
#include "game/map_names.hpp"
#include "game/player_book.hpp"
#include "protocol/identity.hpp"

#include <string>

using namespace aion2;
using game::BookChange;
using game::EnemyBy;
using game::MapPlayer;
using game::PlayerBook;

namespace {

constexpr Micros kStart = 1'792'152'000'000'000ULL;
constexpr proto::EntityId kMe = 13119;
/// A Templar skill, by its class digits.
constexpr uint32_t kTemplarSkill = 12240340;

[[nodiscard]] Micros at(double seconds) { return kStart + from_seconds(seconds); }

proto::Identity player(proto::EntityId id, const char* name, uint8_t faction = 1, uint16_t server = 9) {
    proto::Identity i;
    i.id = id;
    i.name = name;
    i.server = server;
    i.faction = faction;
    return i;
}

proto::Identity own(proto::EntityId id, uint8_t side = 0) {
    proto::Identity i = player(id, "Ariel");
    i.own = true;
    i.side = side;
    return i;
}

proto::SkillCast press(proto::EntityId caster, proto::EntityId target) {
    proto::SkillCast c;
    c.caster = caster;
    c.target = target;
    c.skill = kTemplarSkill;
    c.pressed = true;
    return c;
}

proto::Damage hit(proto::EntityId actor, proto::EntityId target) {
    proto::Damage d;
    d.actor = actor;
    d.target = target;
    d.skill = kTemplarSkill;
    return d;
}

/// The server's clock at capture time `ts`, as the heartbeats say: the same, in ms.
[[nodiscard]] uint64_t server_ms(Micros ts) { return ts / kMicrosPerMilli; }

/// The Nov 13 Abyss capture's two transformations: Guardian Lord I and II.
constexpr uint32_t kLordOne = 45003501;
constexpr uint32_t kLordTwo = 45001001;
constexpr uint64_t kTransformMs = 1'200'000;

/// A transformation on `target`, put on at `ts` (or, `listed`, listed in their record
/// with `left_ms` of it to run).
proto::BuffApplied transformation(proto::EntityId target, uint32_t buff_id, uint32_t instance, Micros ts,
                                  bool listed = false, uint64_t left_ms = kTransformMs) {
    proto::BuffApplied b;
    b.target = target;
    b.caster = listed ? 0 : target;
    b.instance = instance;
    b.buff_id = buff_id;
    b.level = 1;
    b.duration_ms = kTransformMs;
    b.expires_server_ms = server_ms(ts) + left_ms;
    b.listed = listed;
    return b;
}

/// Another player's record whose end read, a transformation's instance in it or not.
proto::Identity record(proto::EntityId id, const char* name, uint32_t transform_instance = 0) {
    proto::Identity i = player(id, name);
    i.combat_power = 203'643;
    i.abyss_rank = 4;
    i.transform_instance = transform_instance;
    return i;
}

/// Spacetime Guardian Level 1 and 2: War Mode's effects (game::is_war_mode_effect).
constexpr uint32_t kGuardianOne = 10014;
constexpr uint32_t kGuardianTwo = 10016;

/// A player of `faction` whose record says War Mode (Identity::kWarModeBit) or not.
proto::Identity flagged(proto::EntityId id, const char* name, uint8_t faction, bool war_mode = true) {
    proto::Identity i = player(id, name, faction);
    i.mask = 0x0120'a001 | (war_mode ? proto::Identity::kWarModeBit : 0u);
    return i;
}

/// War Mode's effect on `target`, as a record lists it (`listed`) or put on in view.
proto::BuffApplied war_mode_effect(proto::EntityId target, uint32_t buff_id, bool listed) {
    proto::BuffApplied b;
    b.target = target;
    b.caster = listed ? target : 0;
    b.instance = 61;
    b.buff_id = buff_id;
    b.level = 1;
    b.permanent = true;
    b.listed = listed;
    return b;
}

/// The local player (faction 1) on `map`, over connection 2.
PlayerBook on_map(uint32_t map) {
    PlayerBook book;
    book.on_map_load(proto::MapLoad{1, map}, 2, at(0));
    book.on_identity(own(kMe), 2, at(1));
    return book;
}

} // namespace

TEST_CASE(PlayerBook, ACharacterBackUnderANewIdKeepsWhatWasKnown) {
    PlayerBook book = on_map(20);
    proto::Identity first = player(227, "Nezekan");
    first.combat_power = 134'667;
    first.abyss_rank = 6;
    first.level = 45;
    first.item_level = 2'700;
    TEST_ASSERT(book.on_identity(first, 2, at(2)).replaced);
    book.on_damage(hit(227, kMe), 2);
    TEST_ASSERT(book.on_left_view(proto::LeftView{227, 1}, 2).removed == 227u);
    TEST_ASSERT_FALSE(book.contains(227));

    // Back under another id, their record's end not read this time.
    const BookChange back = book.on_identity(player(301, "Nezekan"), 2, at(30));
    TEST_ASSERT_EQ(back.moved_from, proto::EntityId{0});  // they had left the book
    const MapPlayer* again = book.find(301);
    TEST_ASSERT(again != nullptr);
    TEST_ASSERT_EQ(again->combat_power, 0u);

    // Still in view under the old id: what was known comes along.
    TEST_ASSERT(book.on_identity(first, 2, at(31)).moved_from == 301u);
    proto::Identity unread = player(302, "Nezekan");
    const BookChange moved = book.on_identity(unread, 2, at(32));
    TEST_ASSERT_EQ(moved.moved_from, proto::EntityId{227});
    TEST_ASSERT(moved.replaced);
    TEST_ASSERT_FALSE(book.contains(227));
    const MapPlayer* carried = book.find(302);
    TEST_ASSERT(carried != nullptr);
    TEST_ASSERT_EQ(carried->combat_power, 134'667u);
    TEST_ASSERT_EQ(carried->abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(carried->item_level, 2'700u);
    TEST_ASSERT_EQ(carried->level, uint8_t{45});
}

TEST_CASE(PlayerBook, AnIdNamedForSomeoneElseStartsOver) {
    PlayerBook book = on_map(20);
    proto::Identity first = player(227, "Nezekan", 2);
    first.combat_power = 134'667;
    book.on_identity(first, 2, at(2));
    book.on_cast(press(227, kMe), 2);
    TEST_ASSERT(book.find(227)->cls == game::AionClass::Templar);
    TEST_ASSERT(book.find(227)->fought);

    const BookChange other = book.on_identity(player(227, "Zikel"), 2, at(3));
    TEST_ASSERT(other.replaced);
    TEST_ASSERT_EQ(other.moved_from, proto::EntityId{0});
    const MapPlayer* zikel = book.find(227);
    TEST_ASSERT_EQ(zikel->name, std::string("Zikel"));
    TEST_ASSERT_EQ(zikel->combat_power, 0u);
    TEST_ASSERT(zikel->cls == game::AionClass::Unknown);
    TEST_ASSERT_FALSE(zikel->fought);
    // Their record again is the same player: nothing is replaced.
    TEST_ASSERT_FALSE(book.on_identity(player(227, "Zikel"), 2, at(4)).replaced);
}

TEST_CASE(PlayerBook, TheLocalPlayerIsTheirOwnRecordsOrValuesId) {
    PlayerBook book;
    book.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    book.on_identity(player(kMe, "Lumiel"), 2, at(0.5));
    // Their own record: the id was someone else's on the map before.
    const BookChange mine = book.on_identity(own(kMe), 2, at(1));
    TEST_ASSERT(mine.local_changed);
    TEST_ASSERT_EQ(mine.removed, kMe);
    TEST_ASSERT_EQ(book.local(), kMe);
    TEST_ASSERT_EQ(book.local_faction(), uint8_t{1});
    TEST_ASSERT(book.ours(kMe));
    TEST_ASSERT_FALSE(book.on_identity(own(kMe), 2, at(2)).local_changed);
    // Their own values name them when 33 36 was missed, on a new connection.
    proto::RemainingHp values;
    values.id = 777;
    values.self = true;
    const BookChange fresh = book.on_values(values, 3);
    TEST_ASSERT(fresh.forgot_all);
    TEST_ASSERT(fresh.local_changed);
    TEST_ASSERT_EQ(book.local(), proto::EntityId{777});
    // The faction is the character's: it outlasts the connection.
    TEST_ASSERT_EQ(book.local_faction(), uint8_t{1});
}

TEST_CASE(PlayerBook, AnEnemyIsAskedInOrder) {
    // The other faction, outside a dungeon and in War Mode.
    PlayerBook book = on_map(20);
    book.on_identity(flagged(227, "Nezekan", 2), 2, at(2));
    book.on_identity(player(228, "Zikel", 1), 2, at(2));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::WarMode);
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::None);
    TEST_ASSERT(book.enemy_by(999) == EnemyBy::None);

    // A press between them and the local player, either way, whatever the faction.
    book.on_cast(press(kMe, 228), 2);
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::Fight);
    TEST_ASSERT(book.hostile(228));
    // A party member never is.
    proto::PartyRoster party;
    party.members.push_back(proto::PartyMember{"Nezekan"});
    book.on_party(party);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);
    TEST_ASSERT(book.ours(227));
    TEST_ASSERT(book.in_party("Nezekan"));

    // A dungeon's party mixes both factions.
    PlayerBook dungeon = on_map(600072);
    dungeon.on_identity(player(227, "Nezekan", 2), 2, at(2));
    TEST_ASSERT(dungeon.enemy_by(227) == EnemyBy::None);
}

TEST_CASE(PlayerBook, OnAnOpenMapTheOtherFactionIsAnEnemyOnlyInWarMode) {
    // A rift's players of the other faction: with War Mode off they can neither
    // attack nor be attacked.
    PlayerBook book = on_map(1010);
    book.on_identity(flagged(227, "Nezekan", 2, false), 2, at(2));
    book.on_identity(flagged(228, "Zikel", 2), 2, at(2));
    book.on_identity(flagged(229, "Lumiel", 1), 2, at(2));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);
    TEST_ASSERT_FALSE(book.find(227)->war_mode);
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::WarMode);
    TEST_ASSERT(book.find(228)->war_mode);
    // War Mode makes no enemy of one's own faction.
    TEST_ASSERT(book.enemy_by(229) == EnemyBy::None);

    // Switched on in view: their 54 36, or the effect put on.
    book.on_war_mode(proto::WarMode{227, true}, 2);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::WarMode);
    book.on_war_mode(proto::WarMode{227, false}, 2);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);
    book.on_effect(war_mode_effect(227, kGuardianOne, false), 2, at(3));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::WarMode);
    TEST_ASSERT_EQ(book.find(227)->war_mode_effect, kGuardianOne);
    // The next level's effect taking the first's place, in either order, keeps it.
    book.on_effect(war_mode_effect(227, kGuardianTwo, false), 2, at(4));
    book.on_effect_removed(proto::BuffRemoved{227, kGuardianOne}, 2);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::WarMode);
    // Its effect taken off: switched off.
    book.on_effect_removed(proto::BuffRemoved{227, kGuardianTwo}, 2);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);
    // Over an older connection, nothing.
    book.on_war_mode(proto::WarMode{227, true}, 1);
    book.on_effect(war_mode_effect(227, kGuardianOne, false), 1, at(5));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);

    // The record lists the effect where it sets the bit; a record says it again
    // each time, whatever was said before.
    book.on_identity(flagged(228, "Zikel", 2, false), 2, at(6));
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::None);
    book.on_identity(flagged(228, "Zikel", 2), 2, at(7));
    book.on_effect(war_mode_effect(228, kGuardianOne, true), 2, at(7));
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::WarMode);
    TEST_ASSERT_EQ(book.find(228)->war_mode_effect, kGuardianOne);
    // A record off War Mode with the effect listed still: the effect says it.
    book.on_identity(flagged(228, "Zikel", 2, false), 2, at(8));
    book.on_effect(war_mode_effect(228, kGuardianOne, true), 2, at(8));
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::WarMode);

    // A fight marks one with War Mode off all the same.
    book.on_identity(flagged(230, "Triniel", 2, false), 2, at(9));
    book.on_cast(press(230, kMe), 2);
    TEST_ASSERT(book.enemy_by(230) == EnemyBy::Fight);

    // No map load seen yet (the meter started mid-map): War Mode decides too.
    PlayerBook unknown;
    unknown.on_identity(own(kMe), 2, at(1));
    unknown.on_identity(flagged(227, "Nezekan", 2, false), 2, at(2));
    TEST_ASSERT(unknown.enemy_by(227) == EnemyBy::None);
}

TEST_CASE(PlayerBook, InTheAbyssAndTheArenasTheFactionNeedsNoWarMode) {
    // An arena: the other side is inside, and everyone fights. The arena capture's
    // opponent had the bit clear.
    PlayerBook arena = on_map(61);
    arena.on_identity(flagged(227, "Nezekan", 2, false), 2, at(2));
    TEST_ASSERT(arena.enemy_by(227) == EnemyBy::Faction);
    // The Abyss before the local player's record says their side: a record with a
    // side is the Abyss's. Its enemies who fought had the bit clear.
    PlayerBook abyss;
    abyss.on_map_load(proto::MapLoad{1, 20}, 2, at(0));
    abyss.on_identity(own(kMe), 2, at(1));
    proto::Identity foe = flagged(227, "Nezekan", 2, false);
    foe.side = 2;
    abyss.on_identity(foe, 2, at(2));
    TEST_ASSERT(abyss.enemy_by(227) == EnemyBy::Faction);
    // Once the local player's side is known, the side decides, War Mode or not.
    abyss.on_identity(own(kMe, 1), 2, at(3));
    TEST_ASSERT(abyss.enemy_by(227) == EnemyBy::Side);
    // A record there with no side said: the Abyss still, by the local player's.
    abyss.on_identity(flagged(228, "Zikel", 2, false), 2, at(4));
    TEST_ASSERT(abyss.enemy_by(228) == EnemyBy::Faction);
}

TEST_CASE(PlayerBook, TheAbyssSideComesBeforeTheFaction) {
    PlayerBook book;
    book.on_map_load(proto::MapLoad{1, 23}, 2, at(0));
    book.on_identity(own(kMe, 2), 2, at(1));
    TEST_ASSERT_EQ(book.local_side(), uint8_t{2});
    // The same-faction Abyss: their side is the other, their faction the same.
    proto::Identity foe = player(227, "Nezekan", 1);
    foe.side = 1;
    book.on_identity(foe, 2, at(2));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::Side);
    proto::Identity friend_ = player(228, "Zikel", 2);
    friend_.side = 2;
    book.on_identity(friend_, 2, at(2));
    TEST_ASSERT(book.enemy_by(228) == EnemyBy::None);
}

TEST_CASE(PlayerBook, InAbyssOutlandEveryoneIsAnEnemy) {
    // A solo battle royale: one's own faction, one with War Mode off, one a record
    // puts on the local player's side, and a party member from before the match.
    PlayerBook book;
    book.on_map_load(proto::MapLoad{1, game::kAbyssOutlandMapId}, 2, at(0));
    proto::PartyRoster party;
    party.members.push_back(proto::PartyMember{"Triniel"});
    book.on_party(party);
    book.on_identity(own(kMe, 1), 2, at(1));
    proto::Identity same_side = player(229, "Lumiel", 1);
    same_side.side = 1;
    book.on_identity(player(227, "Nezekan", 1), 2, at(2));
    book.on_identity(flagged(228, "Zikel", 2, false), 2, at(2));
    book.on_identity(same_side, 2, at(2));
    book.on_identity(player(230, "Triniel", 1), 2, at(2));
    for (const proto::EntityId id : {227u, 228u, 229u, 230u}) {
        TEST_ASSERT(book.enemy_by(id) == EnemyBy::FreeForAll);
    }
    // Never the local player, nor an id the book holds no one by.
    TEST_ASSERT(book.enemy_by(kMe) == EnemyBy::None);
    TEST_ASSERT(book.enemy_by(999) == EnemyBy::None);
    // A fight adds nothing to it, and the next map starts over.
    book.on_cast(press(227, kMe), 2);
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::FreeForAll);
    book.on_map_load(proto::MapLoad{2, 1010}, 2, at(3));
    TEST_ASSERT(book.contains(227));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::None);
    TEST_ASSERT(book.enemy_by(230) == EnemyBy::None);
}

TEST_CASE(PlayerBook, AFightIsTheCharactersUntilAnotherMap) {
    PlayerBook book = on_map(20);
    book.on_identity(player(228, "Zikel"), 2, at(2));
    book.on_cast(press(228, kMe), 2);
    book.on_left_view(proto::LeftView{228, 1}, 2);
    book.on_identity(player(305, "Zikel"), 2, at(10));
    TEST_ASSERT(book.enemy_by(305) == EnemyBy::Fight);
    // A self-cast, or a skill not pressed, is no fight.
    book.on_identity(player(306, "Lumiel"), 2, at(10));
    proto::SkillCast proc = press(306, kMe);
    proc.pressed = false;
    book.on_cast(proc, 2);
    book.on_cast(press(306, 306), 2);
    TEST_ASSERT(book.enemy_by(306) == EnemyBy::None);
    // Another map forgets it, but keeps who was named just before its load.
    const BookChange next = book.on_map_load(proto::MapLoad{2, 21}, 2, at(11));
    TEST_ASSERT(next.new_map);
    TEST_ASSERT(book.contains(305));
    TEST_ASSERT(book.enemy_by(305) == EnemyBy::None);
    TEST_ASSERT_FALSE(book.contains(228));
}

TEST_CASE(PlayerBook, IdsBelongToAMap) {
    PlayerBook book = on_map(20);
    book.on_identity(player(227, "Nezekan"), 2, at(2));
    book.on_identity(player(228, "Zikel"), 2, at(5));
    // The same map again is a reload: everyone stays.
    TEST_ASSERT_FALSE(book.on_map_load(proto::MapLoad{2, 20}, 2, at(6)).new_map);
    TEST_ASSERT_EQ(book.size(), size_t{2});
    // Another map keeps those named in the kEarlyArrival before it.
    const BookChange next = book.on_map_load(proto::MapLoad{3, 21}, 2, at(5) + PlayerBook::kEarlyArrival);
    TEST_ASSERT(next.new_map);
    TEST_ASSERT_FALSE(book.contains(227));
    TEST_ASSERT(book.contains(228));
    TEST_ASSERT_EQ(book.map_id(), 21u);
    // An older connection's events are another map's.
    TEST_ASSERT(book.on_identity(player(229, "Lumiel"), 1, at(8)).ignored);
    TEST_ASSERT_FALSE(book.contains(229));
    // A newer one forgets everyone, the local player too.
    const BookChange newer = book.on_map_load(proto::MapLoad{1, 600072}, 3, at(9));
    TEST_ASSERT(newer.forgot_all);
    TEST_ASSERT_EQ(book.size(), size_t{0});
    TEST_ASSERT_EQ(book.local(), proto::EntityId{0});
    // A scan's look-alike names no one.
    proto::Identity scanned = player(230, "Triniel");
    scanned.scanned = true;
    TEST_ASSERT(book.on_identity(scanned, 3, at(10)).ignored);
}

TEST_CASE(PlayerBook, HpAndStepsAreTheirs) {
    PlayerBook book = on_map(20);
    book.on_identity(player(227, "Nezekan"), 2, at(2));
    proto::RemainingHp hp;
    hp.id = 227;
    hp.has_hp = true;
    hp.hp = 0;
    book.on_values(hp, 2);
    TEST_ASSERT(book.find(227)->dead);
    hp.hp = 21'136;
    book.on_values(hp, 2);
    TEST_ASSERT_FALSE(book.find(227)->dead);
    book.on_position(proto::Position{227, proto::Point{100.0f, 200.0f, 300.0f}}, 2);
    TEST_ASSERT(book.find(227)->has_position);
    TEST_ASSERT(book.find(227)->at == (proto::Point{100.0f, 200.0f, 300.0f}));
    // Over another connection, nothing.
    book.on_position(proto::Position{227, proto::Point{1.0f, 2.0f, 3.0f}}, 3);
    TEST_ASSERT(book.find(227)->at == (proto::Point{100.0f, 200.0f, 300.0f}));
    // The local player leaves only their own id's view: they are never in the book.
    TEST_ASSERT_EQ(book.on_left_view(proto::LeftView{kMe, 4}, 2).removed, proto::EntityId{0});
    TEST_ASSERT_EQ(book.local(), kMe);
}

TEST_CASE(PlayerBook, ATransformationListedInARecordRunsToItsEnd) {
    PlayerBook book = on_map(20);
    book.on_heartbeat(server_ms(at(1)), at(1));
    // The capture's General: 857.4 s left of 1,200, listed after their record.
    book.on_identity(record(227, "Nezekan", 79), 2, at(2));
    TEST_ASSERT(book.find(227)->transformed_at(at(2)));
    TEST_ASSERT_EQ(book.find(227)->transform_tier, uint8_t{0});
    book.on_effect(transformation(227, kLordOne, 79, at(2), true, 857'400), 2, at(2));
    const MapPlayer& general = *book.find(227);
    TEST_ASSERT_EQ(general.transform_tier, uint8_t{1});
    TEST_ASSERT_EQ(general.transform_effect, kLordOne);
    TEST_ASSERT_EQ(general.transform_until, at(2) + 857'400 * kMicrosPerMilli);
    TEST_ASSERT(general.transformed_at(at(859)));
    TEST_ASSERT_FALSE(general.transformed_at(at(860)));
    // One listed as over by now is no transformation.
    book.on_identity(record(228, "Kaisinel"), 2, at(3));
    book.on_effect(transformation(228, kLordOne, 12, at(3), true, 0), 2, at(3));
    TEST_ASSERT_FALSE(book.find(228)->transformed_at(at(3)));
}

TEST_CASE(PlayerBook, ATransformationPutOnInViewEndsWithItsRemoval) {
    PlayerBook book = on_map(20);
    book.on_heartbeat(server_ms(at(1)), at(1));
    book.on_identity(record(227, "Nezekan"), 2, at(2));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(2)));
    book.on_effect(transformation(227, kLordTwo, 231, at(5)), 2, at(5));
    TEST_ASSERT(book.find(227)->transformed_at(at(6)));
    TEST_ASSERT_EQ(book.find(227)->transform_tier, uint8_t{2});
    TEST_ASSERT_EQ(book.find(227)->transform_until, at(1205));
    // Their HP at 0 leaves it: the kill notice comes after, and they leave view soon.
    proto::RemainingHp hp;
    hp.id = 227;
    hp.has_hp = true;
    book.on_values(hp, 2);
    TEST_ASSERT(book.find(227)->dead);
    TEST_ASSERT(book.find(227)->transformed_at(at(7)));
    // Another effect taken off says nothing of it; its own does.
    book.on_effect_removed(proto::BuffRemoved{227, 22101031}, 2);
    TEST_ASSERT(book.find(227)->transformed_at(at(8)));
    book.on_effect_removed(proto::BuffRemoved{227, kLordOne}, 2);
    TEST_ASSERT(book.find(227)->transformed_at(at(8)));
    book.on_effect_removed(proto::BuffRemoved{227, kLordTwo}, 2);
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(8)));
    TEST_ASSERT_EQ(book.find(227)->transform_tier, uint8_t{0});
    // A scroll is no transformation.
    book.on_effect(transformation(227, 22101031, 232, at(9)), 2, at(9));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(9)));
    // Nor is one over another connection, whose ids are another map's.
    book.on_effect(transformation(227, kLordTwo, 233, at(10)), 1, at(10));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(10)));
}

TEST_CASE(PlayerBook, ARecordSaysWhetherTheyAreTransformed) {
    PlayerBook book = on_map(20);
    // Its word alone, with no effect to name the tier.
    book.on_identity(record(227, "Nezekan", 79), 2, at(2));
    TEST_ASSERT(book.find(227)->transformed_at(at(2)));
    TEST_ASSERT_EQ(book.find(227)->transform_until, Micros{0});
    // A record whose end did not read says nothing.
    book.on_identity(player(227, "Nezekan"), 2, at(3));
    TEST_ASSERT(book.find(227)->transformed_at(at(3)));
    // The same instance again keeps what an effect said of it.
    book.on_effect(transformation(227, kLordOne, 79, at(4)), 2, at(4));
    book.on_identity(record(227, "Nezekan", 79), 2, at(5));
    TEST_ASSERT_EQ(book.find(227)->transform_tier, uint8_t{1});
    // A record that read and carries none: it ended unseen.
    book.on_identity(record(227, "Nezekan"), 2, at(6));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(6)));
    // A transformation's 1a 92 ends one only the record spoke of.
    book.on_identity(record(227, "Nezekan", 80), 2, at(7));
    book.on_effect_removed(proto::BuffRemoved{227, kLordTwo}, 2);
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(7)));
}

TEST_CASE(PlayerBook, ATransformationGoesWithThePlayer) {
    PlayerBook book = on_map(20);
    book.on_identity(record(227, "Nezekan", 79), 2, at(2));
    book.on_left_view(proto::LeftView{227, 1}, 2);
    // Back in view, their record says again.
    book.on_identity(record(227, "Nezekan"), 2, at(30));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(30)));
    // Someone else on their id is not.
    book.on_identity(record(227, "Nezekan", 79), 2, at(31));
    book.on_identity(player(227, "Israphel"), 2, at(32));
    TEST_ASSERT_FALSE(book.find(227)->transformed_at(at(32)));
    // A reload of the map keeps them; another map forgets them.
    book.on_identity(record(228, "Kaisinel", 12), 2, at(33));
    book.on_map_load(proto::MapLoad{2, 20}, 2, at(40));
    TEST_ASSERT(book.find(228)->transformed_at(at(40)));
    book.on_map_load(proto::MapLoad{3, 23}, 2, at(50));
    TEST_ASSERT(book.find(228) == nullptr);
}

TEST_CASE(AbyssRanks, NamesTheSeasonsNineteen) {
    TEST_ASSERT_EQ(game::abyss_rank_name(1), std::string_view("Supreme Commander"));
    TEST_ASSERT_EQ(game::abyss_rank_name(5), std::string_view("5-Star Officer"));
    TEST_ASSERT_EQ(game::abyss_rank_name(10), std::string_view("First-Class Soldier"));
    TEST_ASSERT_EQ(game::abyss_rank_name(proto::kMaxAbyssRank), std::string_view("Trainee"));
    TEST_ASSERT(game::abyss_rank_name(0).empty());
    TEST_ASSERT(game::abyss_rank_name(proto::kMaxAbyssRank + 1).empty());
}
