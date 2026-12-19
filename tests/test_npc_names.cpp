#include "test_framework.hpp"

#include "game/bosses.hpp"
#include "game/npc_names.hpp"

using namespace aion2;
using namespace aion2::game;

// The codes below are questlog.gg's, as npcs.tsv lists them.

TEST_CASE(NpcNames, MobsFromTheFirstCapture) {
    // Every mob spawn in the first capture carried one of these two.
    TEST_ASSERT_EQ(std::string(npc_name(2'100'795)), std::string("Highland Odyle Sparkie"));
    TEST_ASSERT_EQ(std::string(npc_name(2'100'740)), std::string("Docile Highland Brax"));
}

TEST_CASE(NpcNames, ABossHasAnIdPerDifficulty) {
    TEST_ASSERT_EQ(npc_label(2'300'171), std::string("Ultimate Berk"));
    TEST_ASSERT_EQ(npc_label(2'300'172), std::string("Ultimate Berk"));
    // Ludra's Conquest, Easy and Hard tiers: aion2.app's lists gave the first alone.
    TEST_ASSERT_EQ(npc_label(2'301'014), std::string("Eternal Ludra"));
    TEST_ASSERT_EQ(npc_label(2'301'038), std::string("Eternal Ludra"));
    TEST_ASSERT_EQ(npc_label(2'300'290), std::string("Eternal Ludra"));
}

TEST_CASE(NpcNames, MechanicsAndSummonsAreNamed) {
    // From the captures, none on aion2.app's lists: an Elementalist's spirit, a boss
    // mechanic aimed at a player, and a summon Ludra's boss owned.
    TEST_ASSERT_EQ(npc_label(2'920'107), std::string("Fire Spirit"));
    TEST_ASSERT_EQ(npc_label(2'920'360), std::string("Vakron's Thorn Root"));
    TEST_ASSERT_EQ(npc_label(2'920'671), std::string("Abyssal Wings Ketu"));
}

TEST_CASE(NpcNames, UnlistedCodesHaveALabel) {
    // A summon Ludra's boss owned, which questlog.gg names by a developer's
    // identifier (M_Summon_Kashapa_01_V01_018): no name to show.
    TEST_ASSERT(npc_name(2'920'702).empty());
    TEST_ASSERT_EQ(npc_label(2'920'702), std::string("NPC #2920702"));
    // What the old spawn read gave every mob.
    TEST_ASSERT_EQ(npc_label(8206), std::string("NPC #8206"));
}

TEST_CASE(Bosses, DungeonsListTheirBossesByCode) {
    // The 2026-12-19 capture's: Cradle of Nihility's three bosses (Conquest [Hard]),
    // 62.7M to 77M HP, and Urugugu Canyon's captain (Exploration), 112,500.
    TEST_ASSERT(is_listed_boss(2'321'301));  // Afflicted Bakarma
    TEST_ASSERT(is_listed_boss(2'321'303));  // Solemn Valkan
    TEST_ASSERT(is_listed_boss(2'310'206));  // Guardian Captain Raur
    // Every tier's boss has a code of its own: Ludra's on its Easy tier too.
    TEST_ASSERT(is_listed_boss(2'301'038));
    TEST_ASSERT(is_listed_boss(2'300'290));
    // Not Cradle's Strike Force Officer, 1.71M HP, nor a mechanic or a summon.
    TEST_ASSERT_FALSE(is_listed_boss(2'321'314));
    TEST_ASSERT_FALSE(is_listed_boss(2'920'360));
    TEST_ASSERT_FALSE(is_listed_boss(0));
}

TEST_CASE(Bosses, OnlyAPartyDungeonOrARaidListsThem) {
    TEST_ASSERT(map_lists_bosses(600'123));  // Cradle of Nihility (Conquest [Hard])
    TEST_ASSERT(map_lists_bosses(600'011));  // Urugugu Canyon (Exploration)
    TEST_ASSERT(map_lists_bosses(600'083));  // Abyssal Forge: Ludra (Conquest [Hard])
    // The town, the Abyss, an arena, and a map no table knows.
    TEST_ASSERT_FALSE(map_lists_bosses(1010));
    TEST_ASSERT_FALSE(map_lists_bosses(20));
    TEST_ASSERT_FALSE(map_lists_bosses(61));
    TEST_ASSERT_FALSE(map_lists_bosses(699'999));
    TEST_ASSERT_FALSE(map_lists_bosses(0));
}
