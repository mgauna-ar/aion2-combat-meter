#include "test_framework.hpp"

#include "game/abyss_ranks.hpp"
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
    // The other faction, outside a dungeon.
    PlayerBook book = on_map(20);
    book.on_identity(player(227, "Nezekan", 2), 2, at(2));
    book.on_identity(player(228, "Zikel", 1), 2, at(2));
    TEST_ASSERT(book.enemy_by(227) == EnemyBy::Faction);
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

TEST_CASE(AbyssRanks, NamesTheSeasonsNineteen) {
    TEST_ASSERT_EQ(game::abyss_rank_name(1), std::string_view("Supreme Commander"));
    TEST_ASSERT_EQ(game::abyss_rank_name(5), std::string_view("5-Star Officer"));
    TEST_ASSERT_EQ(game::abyss_rank_name(10), std::string_view("First-Class Soldier"));
    TEST_ASSERT_EQ(game::abyss_rank_name(proto::kMaxAbyssRank), std::string_view("Trainee"));
    TEST_ASSERT(game::abyss_rank_name(0).empty());
    TEST_ASSERT(game::abyss_rank_name(proto::kMaxAbyssRank + 1).empty());
}
