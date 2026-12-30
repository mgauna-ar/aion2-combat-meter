# Combat Power: Agent Guidelines

The rules of the Combat Power plugin (`plugins/combat_power`, namespace
`aion2::combat_power`). The repository's [`AGENTS.md`](../../AGENTS.md) holds what
every plugin shares: Passive only, the engineering principles, the layering, the
threads, the protocol (the figure is under "Identity", Combat power) and the
self-update. What a user sees and sets is in this plugin's [`README.md`](README.md).

**What it is:** `PowerPlugin` (a `game::Plugin`) owns one part, `PowerTracker`, fed
on the engine thread and the capture clock: identities (`33 36`, `45 36`), casts
(`02 38`), damage (`04 38`), own values (`00 8D`), map loads (`21 36`), the party's roster (`02 97`), for
distance the movement packets and effects (`2a 38`, `2b 38`), and for
transformations effects put on and taken off (`2a 38`, `2b 38`, `1a 92`) and the
heartbeats (`00 36`), whose clock their ends are on, and for War Mode those effects
too and its switch (`54 36`). It keeps its own record
of who is on the map, and who fought whom there: no fight of the meter's, no NPC.
That record is a `game::PlayerBook`, whose rules are written down here (Who is on
the map, Enemies): the PvP plugin keeps one too, and marks the same enemies. The
tracker keeps the rest: the target, the local player's position and speed, the
lists. A change to the book's rules is a change to both plugins.

The app draws it: the combat power overlay (`src/app/src/power_view.cpp`) and the
Combat Power page (`src/app/src/ui/view_power.cpp`).

**What it may use:** the protocol and game layers. Never another plugin. Switched off, the
pipeline feeds it nothing and clears it.

---

## 🔒 Passive, here too

The figure is the one the server sent on its own (`Identity::combat_power`). The
plugin must never fetch one: no character page, no armory, no API, whatever a name
would find there (the repository's Passive only, and its one network exception is
the update check). It works nothing out from gear either. A player whose record
carried no figure shows "-".

---

## 👥 Who is on the map (`game::PlayerBook`)

- **A player** is an identity read from `45 36`, with a name. A scan's look-alike
  (`Identity::scanned`) names no one, as in the other plugins.
- **The figure is kept as sent.** A record sent again whose end did not read (0)
  leaves the figure it gave before. So do the Abyss rank, the level and the item
  level (`Identity::abyss_rank`, `level`, `item_level`; the gear score is the item
  level), which every row carries (`PowerRow`, last so a row written out in order
  needs no change) and nothing works out from gear either.
- **One row a character.** The same name and server under a new id is that player
  come back: the old row goes, and what was known of them (class, figure, being the
  target) moves to the new id. An id that passes to another character starts clean.
- **The local player** is the id of the last own identity or own values, unless that
  id is a listed player's. They are never listed, and their figure is not known:
  `33 36` does not end with it.
- **The class** comes from the skills they are seen using (`game::class_of_skill`),
  as everywhere: the record's "class" u32 is not the class.
- **Ids belong to a map** (`follow`, `on_map_load`):
  - A newer connection forgets everyone and the local player's id: entering or
    leaving a dungeon or an arena opens one. An event from an older connection is
    ignored, casts and hits too: their ids are another map's, so a town's last
    cast could teach a class to whoever holds that id in the dungeon, or let go of
    the target.
  - Another map over the same connection forgets everyone but those named in the
    `kEarlyArrival` (2 s) before its `21 36`, since a map's records can come ahead of
    it.
  - The same map over the same connection is a reload, and keeps them.
- **Leaving view** (`on_left_view`): a player's `47 36` (`LeftView`) takes them off
  the list, and the target with them. They walked out of range, or died and were
  taken away a second or two later, or left the map. Back in view, the game sends
  their record again, and that lists them again.
  - On the current connection only. The local player's own id gets one too (once,
    as they were moved 1.1 km): they are never listed, and stay the local player.
  - **No silence timeout.** A player standing still sends nothing and is still
    there: a town's idle crowd would empty out. A `47 36` lost to a capture gap
    leaves that player listed until the next map, as every player was before.
  - `kMaxPlayers` (2,048) still bounds the map's record.
- **Dead** (`PowerRow::dead`): another player's HP (`00 8D`, not the local
  player's own) at 0 marks them, above 0 clears it. A dead player stays listed
  until their `47 36`, but is no threat (below). A new holder of their id starts
  alive.
- **Transformed** (`MapPlayer::transformed_at`, `transform_tier`; the repository's
  Transformations): a "Transform: Guardian Lord" running on them, which high Abyss
  ranks put on. What a transformation is, is `game::is_transformation` and
  `transform_tier`: its own name in `effects.tsv`, so a new tier or a re-import needs
  no code.
  - **Their record says so** (`on_identity`): a transform instance in its end
    marks them; a record whose end read with none (its combat power read) clears it,
    one that ended unseen. A record whose end did not read changes nothing.
  - **The effect says which, and until when** (`on_effect`, `note_transform`): one
    listed in their record, or a `2a 38` or `2b 38` of one on them, sets the tier,
    the effect, the instance and its end, the server's clock taken to the capture's
    by the heartbeats (`game::ServerClock`, `game::EffectBook`'s rule: a listed end is the
    truth, a live one within `kExpirySlack`). A permanent one has no end. A listed
    one already over, or a marker of no length, clears it, when its instance is the
    one running.
  - **A `1a 92` of the running one ends it** (`on_effect_removed`), by its effect id.
  - **It is the player's**, kept on their `MapPlayer`: it goes wherever they go (left
    view, another map, a newer connection) and moves with a character come back
    under a new id, as the figure does.
  - **A death does not end it.** The dead leave view in a second or two, and their
    record says again as they come back; and a victim's HP 0 comes some 50 ms before
    the kill notice, which must still find their killer, or them, transformed.
  - On the current connection only, as everything the book takes.
- **War Mode** (`MapPlayer::war_mode`, `war_mode_effect`; the repository's War
  Mode): the game's switch for fighting the other faction outside the Abyss. It
  decides whether a player of the other faction on an open map is an enemy
  (Enemies, below).
  - **Their record says so** (`on_identity`): its mask's bit
    (`Identity::war_mode`), each record, either way. Any effect known before is
    dropped: the record lists it again.
  - **So does its effect** (`on_effect`): a War Mode effect
    (`game::is_war_mode_effect`, "Spacetime Guardian Level 1") listed in their record,
    or a `2a 38` or `2b 38` of one on them, sets it and keeps the effect's id. On an
    open map a record lists one exactly where its bit is set.
  - **Its `1a 92` clears it** (`on_effect_removed`), when it is the effect kept or
    none is: one level's effect giving way to the next's, in either order, keeps it.
  - **A `54 36` of theirs** (`on_war_mode`) sets it either way. The game has been
    seen sending one to the local player only, for their own switch.
  - It is the player's, as the transformation is, and on the current connection
    only.

## 🎯 The target

- **A press names it, and so does a hit on an enemy:** the last other player a
  skill the local player pressed named (`SkillCast`, mode 2), or a hostile player
  they hit (`Damage`), for `kTargetMemory` (30 s) after the last of either.
- **A hit on anyone else only renews the target it lands on.** `04 38` carries heals
  too (the repository's Protocol, Damage), and a passive's or a spirit's heal on an
  ally, with no press behind it, took the target off the enemy being fought. A
  same-faction arena opponent is an enemy from the first press between them (Enemies,
  below), so their hits aim too.
- **A press on anything else lets go:** a monster, an object. A hit on a monster
  does not, since an area skill hits whatever stands beside a player.
- **Not a press:** someone else's skill, a self-cast, a passive going off (mode 0).
- **A party member is a target too, and the one target that is no enemy:** a press
  on anyone else marks them as fought (Enemies, below). No capture has shown a heal
  aimed at another player: the game sends heals aimed at their caster.

## 📋 The list

- **One order, two places** (`ListOrder`, `listed_before`): the threats first or
  not (`enemies_first`), then strongest or nearest first (`sort_by_distance`; those
  at no known distance after all who are), then the stronger, by name, by id. The
  engine cuts by it and the view sorts by it.
- **A snapshot holds every row a list can show:** `players` (and `enemies`, below)
  is the union of the first `kMaxListed` (12) in each of the four orders, a few
  dozen rows at most, in the first (threats, then strongest). `list()` sorts and
  cuts it for one order. `in_view` counts them all.
  - **Why the union:** cut in one order and sorted in another, a list loses the
    rows that lead the second. Twelve enemies cut by strength, then sorted by
    distance, left out the two nearest; a cut that put the enemies first, sorted
    back into one order with `enemies_first` off, listed weak enemies in place of
    strong allies. No setting crosses to the engine thread, so the snapshot holds
    each order's first rows.
- **The view narrows it** (`power_layout`): `show_list` and `list_max_players` are
  the user's, and what the list leaves out is counted under it ("+N more"). A
  target in the list is marked in its row; one outside it, or with the list off,
  has a line of its own above.
- **Figures in the overlay are short** (`format_power_short`: three figures, 135k,
  98.3k, 1.23M): the row's room goes to the name and the distance. The page's tiles
  keep `format_power`'s whole figure. The bars compare the whole figures.
- **The rank and the gear score where a row has room** (`show_rank_and_gear_score`,
  on by default; `RowExtras::fit`, data the tests check): the rank in gold caption
  type after the name (`game::abyss_rank_name`), the gear score (`format_gear_score`,
  "2,700 GS", as the PvP overlay writes it) dim, right-aligned in a column left of
  the widest combat power. The user's calls (2026-12-03): shown by default behind a
  switch, and the rank first.
  - **The rank first:** cut to fit its row, after the whole name, and left out when
    less room than four dots' width is left, which a stub ("F...") would be. The
    name is never cut for it.
  - **The gear scores are one column or none:** drawn only where every row that has
    one keeps its whole name and its whole rank beside it, and then every rank stops
    before it. Decided row by row, rows showed a gear score here and a rank there:
    a long name, or the distance's column, took one row's room and not another's.
    At the default width (260) the ranks show and the gear scores do not; widened
    (360 in the README's picture), both.
  - **Every row is planned before any is drawn** (`plan_row`, `row_columns`): the
    column needs every row's widths, and the figures' column is the widest figure's.
- **The distance has a column right of the bar,** on the window's dark ground, in
  a yellow badge (a border and a faint fill, as tall as the bar) so it stands apart
  from names and figures, one width for every row so they line up. Drawn in muted grey
  on a class's bar it was hard to read. A window too narrow for it drops it.
- **Only enemies** (`only_enemies`): the view lists `enemies` instead, the
  snapshot's hostile players, near or far, alive or dead, in the same orders (by
  distance: the threats first, then nearest). "+N more" counts
  `enemies_in_view`. **The target stays, whoever they are:** a party member aimed
  at shows on a line of their own. It was how an arena's opponent of the local
  player's own faction showed, before a fight marked them (Enemies, below); the
  user chose it over losing the opponent.
- **The page's Players tab** (`players_tab`, `src/app/src/ui/view_power.cpp`) lists
  what `power_layout` gives for the overlay's settings with the list on and at its
  longest (`kMaxPowerList`, `kMaxListed`): the overlay's order, its `only_enemies`,
  the target first where the list leaves them out. Not the snapshot's whole
  `players`: a union of four orders' cuts, shown in one, would list a weak player
  near by over a stronger one in no cut. Its columns are the PvP page's, dropped by
  priority on a narrow window (the distance, the gear score, then the rank); the
  distance's only while the layout draws distances. An enemy's name is red, the
  target's bold, a dead player's dimmed. The settings are a tab away, as on the PvP
  page.
- **Transformed players are marked** (`PowerRow::transformed`, `transform_tier`), the
  user's calls (2026-12-04): a violet badge after the name, `ICON_SPARKLE` and the
  tier's numeral (`transform_badge`: "✦II", "✦" where no effect named it), and a
  warning line, not a new order.
  - **The badge takes its room first** (`RowExtras::fit`, `RowWidths::badge`): the
    rank is fitted to what the name and the badge leave, and the name is cut for
    the badge, which is never dropped. A mark that can drop out is no warning.
  - **The warning** (`PowerSnapshot::transformed_threats`: transformed threats, so
    hostile, alive and within `kEnemyRange` or at no known distance): a bold violet
    line above the target's and the rows (`transform_warning`: "✦ 1 transformed
    enemy near"), locked or not, list on or off. `power_layout` carries the count,
    and a layout with one is never `empty()`, so Hide when empty keeps the overlay
    up for it.
  - **The page** writes the badge after the name in the Players tab
    (`ui::player_cell`'s badge, the PvP page's too) and on the target's tile, and
    counts the transformed threats on the in-view tile.
- **Hide when empty** (`hide_when_empty`): while locked, `power_shown` hides the
  overlay when `power_layout(...).empty()` (no target, no rows, no transformed
  threat), which the UI thread works out each frame into
  `OverlayConditions::power_empty`.
- **Never empty in a crowd.** The list once went away above `list_max_players`, and
  in a town that read as the overlay losing its players a few seconds after it
  showed them. A crowd shows its strongest instead.
- **Why not the arena's map:** an arena's map id is known for one arena (61). A rule
  by id would miss every other, and the strongest few need none.

## ⚔️ Enemies (`enemies_first`)

- **Hostile** (`PowerRow::hostile`; why in `PowerRow::enemy_by`) is asked in this
  order (`game::PlayerBook::enemy_by`, which the PvP plugin asks too), but on a
  free-for-all map (`EnemyBy::FreeForAll`, below), where everyone is:
  1. **A member of the local player's party** (the last `02 97`, by name) never is,
     whatever else is said of them.
  2. **Fought** (`EnemyBy::Fight`): a skill pressed (`02 38`, mode 2) by the local
     player or a party member on them, or by them on one of those, on this map.
     Whatever their faction or side, in a dungeon too.
  3. **Side** (`EnemyBy::Side`): where both the local player's Abyss side and theirs
     are known (`Identity::side`, the repository's Protocol, Identity), one on the
     other side, whatever their faction.
  4. **Faction** (`EnemyBy::Faction`): else one whose faction (`Identity::faction`)
     is known and is not the local player's, outside a dungeon
     (`game::is_party_instance`: 600000 and up, so not an arena or a battlefield,
     whose other side is inside), where no War Mode is asked: an instance
     (`game::is_dungeon`: an arena, a battlefield), or the Abyss (their record or
     the local player's carries a side).
  5. **War Mode** (`EnemyBy::WarMode`): on an open map, anywhere else (the open
     world, a rift, a map not known yet), one of the other faction only while in War
     Mode (`MapPlayer::war_mode`; `PlayerBook::war_mode_decides`).
- **A free-for-all** (`game::is_free_for_all`: Abyss Outland, map 190) comes before
  all of these, the party too: some 100 players each fight alone until one is left
  (NCSOFT's 30 December 2026 notes), so no faction or side is an ally there, and a
  roster is of a party from before the match. By the other rules it was an open map,
  and marked only the other faction in War Mode. No capture has it yet (the
  repository's Unknowns).
- **Why the side:** the Abyss pairs servers, and can pair a faction against itself.
  The user was matched Elyos against Elyos (2026-11-27), and the faction marked no
  one. In that capture all 22 records read faction 1; 21 read side 2, the local
  player's, and 1 read side 1: the one player who fought them, 2.2 s after their
  record came. In the Nov 13 Abyss capture, both factions meeting, the side was the
  faction in all 67 records.
- **Why a press:** in every capture, a press of one player's that named another
  player was an attack: the arena's opponent of the local player's own faction 122
  on them and 160 back, map 20's 42 and 22 across the factions and 33 between others,
  the same-faction Abyss's side-1 player 19 on them and 9 back. Heals and buffs come
  back aimed at their caster: the Ludra capture's Cleric and two Chanters named no
  other player in 7,676 casts, while 978 of their heal records (`04 38`) landed on
  the party, and the dungeon capture's party named none either. A `04 38` proves
  nothing: it carries heals. The user's call (2026-11-27): a fight marks them until
  the map changes.
  - **Not a press:** a passive going off (mode 0), a self-cast, a press between two
    others, a press on a dead player (a corpse would be raised, not hurt, should the
    game ever aim one), a press over an older connection.
  - **By character** (the book's `m_fought`, name@server): one who fought, left view and came
    back under a new id is still marked; another character on their old id is not.
  - **The map's:** forgotten with another map or a newer connection; a reload of the
    same map keeps it (the same as the players, Who is on the map).
- **The sides are the map's too.** The local player's comes with each own record (0
  off the Abyss), and goes with another map, but for a record said in the
  `kEarlyArrival` before its `21 36`; a player's with each of their records. Until the
  local player's own record says theirs on a map (the meter started mid-map), the
  faction decides there.
- The dungeon rule is not caution: two of the dungeon capture's party were of the
  other faction. The roster rule covers a mixed party anywhere else.
- The local player's faction is their own record's, kept across maps and ids: it is
  the character's. Unknown until one is seen, and then no one is marked but by a
  fight.
- **Known on sight.** The faction and the side come with the record that brings a
  player into view, so they are marked before they act. That is the feature: do not
  make them wait on a hit or a cast. A fight is the one mark that waits, for those
  neither says: an arena's opponent of the local player's own faction.
- **A threat** (`PowerRow::threat`) is a hostile player within `kEnemyRange`
  (200 m), or at no known distance. Threats lead the orders with `enemies_first`,
  ahead of the cut at `kMaxListed`, so a crowd of stronger or nearer allies never
  hides one; `hostile_in_view` counts them.
  - **The other hostile players can be cut.** Out of range or dead, they sort among
    the allies, and a crowd's cut drops them. So the snapshot carries `enemies`:
    the hostile players alone, cut the same way (the first `kMaxListed` of them in
    each order), and `enemies_in_view` counting them all. The view's
    `only_enemies` reads it, never a filter of `players`.
  - **A dead enemy is no threat:** marked still, they lead nothing, and the view
    dims their row until they leave.
  - Why a range, now that players leave the list: the local player's position can
    be well out of date (below), and an enemy at the edge of view is not about to
    engage. Before `47 36` was read it was what kept an enemy passed ten minutes
    ago off the top.
  - It leans on the local player's position, stale as that can be (below): an
    enemy may keep or lose the lead a little late. The red name does not depend
    on it.
- **Why War Mode:** in a rift, a player of the other faction with War Mode off can
  neither attack nor be attacked (the user). They were marked all the same until
  2026-12-04, before their War Mode was read, and the user saw them listed with Only
  enemies on.
  - **Not in the Abyss or an instance:** everyone there fights, War Mode or not. The
    Abyss captures' enemies who fought the local player had the bit clear, as had the
    arena's opponent.
  - **A fight marks them all the same,** War Mode or not: a press between players was
    an attack in every capture.
  - **The local player's own War Mode is not asked.** Whether one of the other
    faction in War Mode can fight a local player with it off is not known (the
    repository's Unknowns).
  - **Not seen yet:** a player of the other faction outside the Abyss. The rule
    rests on the local player's own faction's town records (the repository's
    Identity, the mask), and on the game saying it alike of the other.
- **A battlefield's teams** are told apart by the faction, and by a fight: whether a
  battlefield sends a side is not known.
- **The view** (`power_layout`) lists the threats first, or with `enemies_first`
  off everyone in one order: the strongest or the nearest of all, whatever their
  faction. The red name is drawn either way.

## 📏 Distance (`sort_by_distance`)

- **A player's position** is their last: their record's (`Identity::position`), a
  movement packet's (`Position`, flying included: `28 37`), or an effect of theirs
  (`BuffApplied`, which carries its caster's; not one a record lists, put on long
  before). Only listed players and the local player are placed.
- **The local player's is never streamed.** The server does not send them their own
  steps. It is known from their own record on each map, from every effect they
  cast, and from a skill that moves them (`3c 37`). In the arena capture's fight
  that was 202 effects in 133 s, a median 0.1 s apart and 10.9 s at worst; walking
  with no skill, nothing.
- **So a distance is from where they last acted,** and the snapshot says how long
  ago that was (`local_position_age`). Never extrapolate the local player's
  position: there is nothing to extrapolate from.
- **A stale position measures nothing** (`local_position_stale`): older than
  `kPositionStaleAfter` (5 s), or than `kFastPositionStaleAfter` (1 s) once their
  last two positions put them above `kFastSpeed` (12 m/s).
  - **Why the speed:** in the map-20 capture the local player flew the Abyss's
    Flight Circles at about 50 m/s, their positions (the circles' effects) 100 to
    400 m apart. An enemy who came into view as they arrived read 360 m off, from a
    position 15 s old, and 1.9 m at their first skill. On foot, the captures' speeds
    between positions were under 8 m/s but for dodges and charges (10 to 25), which
    come amid other skills.
  - **The speed is measured** between two positions at least `kSpeedWindow` (0.3
    s) apart, since one skill's effects land a few milliseconds apart; a new map or
    connection starts it over.
  - **Stale, the snapshot gives no distances** (rows at -1), so **by distance is
    strongest first,** and **no range:** an enemy leads at any distance, as with no position. An enemy
    beside a player who flew in would otherwise read as out of range.
  - **The view** keeps the distance column and draws "?" in it, faded, and lists
    the strongest first: an order by distance from a stale point is no order. The
    page's tile goes back to the strongest. A number there was a guess drawn as a
    fact, and dimming it did not say so.
- **Metres:** the game's units are centimetres. Height counts.
- **No local position, no distances:** the rows carry none, so the view lists the
  strongest, as with the sort off, rather than an order it cannot stand behind.
- **Forgotten with the map:** the local player's position goes with a new
  connection, a new id of theirs, or another map (but for one said in the
  `kEarlyArrival` before its load); a player's goes with the player, and when their
  id passes to someone else.
- **The pressed cast's position is not used.** A press's tail (`02 38`, mode 2) holds
  a heading and a point that was often the target's last position to the unit, and
  at other times some metres off it: an aim point, perhaps. Not read until it is
  understood.

---

## 🧪 Tests

`tests/test_combat_power.cpp` (the tracker, the layout, the rows' rank and gear score
and where they fit, the transformed rows, the badge and the warning),
`tests/test_player_book.cpp` (the book's rules on their own, transformations
included, and War Mode on an open map, in the Abyss and in an arena),
`tests/test_skill_names.cpp` (which effects are transformations, and their tiers,
and which are War Mode's) and `tests/test_parser.cpp` (the record's end, built by
`wire::player_body` in each shape the capture showed, a transformed player's
included, the side and the War Mode bit). To check a real capture: `aion2meter-replay
<capture> --events` prints `cp N`, `rank N`, `level N il N`, `faction`, `side`,
`mask`, `flags`, `war` (the War Mode bit) and `transform N` (the instance) per
player, and `--enemies` who the plugin takes for an enemy, when, and why (side,
fought, faction, or faction with war mode), and whether they are transformed.
