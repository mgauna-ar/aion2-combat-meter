#include "test_framework.hpp"
#include "synthetic_session.hpp"

#include "capture/capture_file.hpp"
#include "game/skill_names.hpp"
#include "meter/fight_detail.hpp"
#include "meter/history_store.hpp"
#include "pipeline/pipeline.hpp"
#include "protocol/entity_id.hpp"

#include <algorithm>
#include <functional>

using namespace aion2;
using namespace aion2::pipeline;
using namespace aion2::test::synthetic;

namespace {

/// Runs `bytes` (a capture file) through a pipeline, as aion2meter-replay does.
/// `before` sees each packet's time first.
std::vector<meter::FightSummary> replay(const Bytes& bytes, Pipeline& p,
                                        const std::function<void(Micros)>& before = {}) {
    std::string error;
    auto reader = capture::CaptureFileReader::from_bytes(bytes, error);
    if (!reader) throw std::runtime_error(error);
    capture::CapturedPacket pkt;
    Micros last = 0;
    while (reader->next(pkt)) {
        if (before) before(pkt.ts);
        p.on_packet(pkt.link_type, pkt.data, pkt.ts);
        last = pkt.ts;
    }
    p.tick(last + 60 * kMicrosPerSecond);
    return p.take_finished();
}

PipelineOptions only(bool meter, bool auras) {
    PipelineOptions o;
    o.plugins.combat_meter = meter;
    o.plugins.auras = auras;
    return o;
}

} // namespace

TEST_CASE(Pipeline, SyntheticBossFightEndToEnd) {
    const Session session = boss_session();
    Pipeline p;
    const auto fights = replay(session.pcapng, p);

    TEST_ASSERT_EQ(fights.size(), size_t{1});
    const meter::FightSummary& f = fights[0];
    TEST_ASSERT(f.end_reason == meter::EndReason::BossKilled);
    TEST_ASSERT_EQ(f.map_id, kDungeon);
    TEST_ASSERT(f.boss.is_boss);
    TEST_ASSERT(f.boss.killed);
    TEST_ASSERT_EQ(f.boss.npc_code, kBossNpc);
    TEST_ASSERT_EQ(f.boss.label, std::string("Ultimate Berk"));
    TEST_ASSERT_EQ(f.boss.max_hp, kBossHp);
    TEST_ASSERT_FALSE(f.quality.partial);
    TEST_ASSERT(f.quality.clean());
    TEST_ASSERT_NEAR(f.duration_s, session.truth.last_hit_s - session.truth.first_hit_s, 1e-6);

    TEST_ASSERT_EQ(f.combatants.size(), size_t{3});
    uint64_t total = 0;
    for (const auto& c : f.combatants) {
        TEST_ASSERT_EQ(c.damage, session.truth.damage.at(c.id));
        total += c.damage;
        TEST_ASSERT(c.in_party);
    }
    TEST_ASSERT_EQ(f.total_damage, total);
    TEST_ASSERT_EQ(total, session.truth.boss_damage);
    // Each ally's combat power, from their record; none for the local player, whose
    // own record carries none.
    for (const auto& c : f.combatants) {
        const uint32_t want = c.id == kAlly ? kAllyPower : c.id == kAlly2 ? kAlly2Power : 0;
        TEST_ASSERT_EQ(c.combat_power, want);
    }
    // Every press, the opening one before the first hit included; no proc.
    TEST_ASSERT(f.has_casts);
    for (const auto& c : f.combatants) TEST_ASSERT_EQ(c.casts, session.truth.casts.at(c.id));

    // Its detail: every second of every row, the death, the boss's line, the effects.
    TEST_ASSERT(f.detail != nullptr);
    const meter::FightDetail& d = *f.detail;
    for (const auto& c : f.combatants) {
        const meter::TimelineRow* row = d.timeline.row(c.id);
        TEST_ASSERT(row != nullptr);
        uint64_t binned = 0;
        for (const auto& bin : row->bins) binned += bin.damage;
        TEST_ASSERT_EQ(binned, c.damage);
    }
    TEST_ASSERT_EQ(d.deaths.size(), session.truth.deaths.size());
    const DeathTruth& died = session.truth.deaths[0];
    TEST_ASSERT_EQ(d.deaths[0].player, died.player);
    TEST_ASSERT_EQ(d.deaths[0].name, std::string("Lumiel"));
    TEST_ASSERT_NEAR(d.deaths[0].time_s, died.at_s - session.truth.first_hit_s, 1e-3);
    TEST_ASSERT_NEAR(d.deaths[0].up_after_s, died.up_s - died.at_s, 1e-3);
    TEST_ASSERT(d.deaths[0].killing_blow() != nullptr);
    TEST_ASSERT_EQ(d.deaths[0].killing_blow()->amount, died.amount);
    TEST_ASSERT_EQ(d.deaths[0].killing_blow()->skill, game::skill_key(died.skill));
    TEST_ASSERT(d.deaths[0].killing_blow()->crit);
    // Its first figure comes with the first hit, in second 0.
    TEST_ASSERT(d.timeline.boss_hp.at(0) > 950);
    TEST_ASSERT_EQ(d.timeline.boss_hp.permille.back(), uint16_t{0});
    TEST_ASSERT_EQ(d.timeline.buffs.size(), size_t{2});
    const auto row_named = [&f](const char* name) {
        return *std::find_if(f.combatants.begin(), f.combatants.end(), [&](const auto& c) { return c.name == name; });
    };
    TEST_ASSERT(row_named("Lumiel").active_s < row_named("Ariel").active_s);
    TEST_ASSERT(row_named("Zikel").active_s < row_named("Ariel").active_s);
    const bool curse = std::any_of(d.effects.begin(), d.effects.end(), [](const meter::EffectUptimeRow& r) {
        return r.side == meter::EffectSide::OnEnemy && r.caster == "Ariel" && r.uptime(47.0) > 0.8;
    });
    TEST_ASSERT(curse);

    const auto names = [&f] {
        std::vector<std::string> out;
        for (const auto& c : f.combatants) out.push_back(c.name);
        return out;
    }();
    TEST_ASSERT(std::find(names.begin(), names.end(), "Ariel") != names.end());
    TEST_ASSERT(std::find(names.begin(), names.end(), "Zikel") != names.end());

    const auto& stats = p.parser().stats();
    TEST_ASSERT_EQ(stats.failed, uint64_t{0});
    TEST_ASSERT_EQ(p.demux().game_resyncs(), uint64_t{0});
}

TEST_CASE(Pipeline, SnapshotReportsCaptureState) {
    const Session session = boss_session();
    Pipeline p;
    TEST_ASSERT(p.snapshot(0).capture == CaptureState::Waiting);
    (void)replay(session.pcapng, p);
    const Micros end = kStartMs * kMicrosPerMilli + 80 * kMicrosPerSecond;
    const LiveSnapshot live = p.snapshot(end);
    TEST_ASSERT(live.capture == CaptureState::Live);
    TEST_ASSERT_EQ(live.local_name, std::string("Ariel"));
    TEST_ASSERT_EQ(live.map_id, kTown);
    TEST_ASSERT_EQ(live.recent.size(), size_t{1});
    TEST_ASSERT(p.snapshot(end + Pipeline::kQuietAfter).capture == CaptureState::Quiet);
}

TEST_CASE(Pipeline, ReplayIsDeterministic) {
    const Session session = boss_session();
    Pipeline a;
    Pipeline b;
    const auto fa = replay(session.pcapng, a);
    const auto fb = replay(session.pcapng, b);
    TEST_ASSERT_EQ(fa.size(), fb.size());
    TEST_ASSERT_EQ(fa[0].total_damage, fb[0].total_damage);
    TEST_ASSERT_EQ(fa[0].end_ts, fb[0].end_ts);
}

TEST_CASE(Pipeline, APluginSwitchedOffGetsNothing) {
    const Session session = boss_session();
    const Micros end = kStartMs * kMicrosPerMilli + 80 * kMicrosPerSecond;

    Pipeline both;
    const auto fights = replay(session.pcapng, both);
    TEST_ASSERT_EQ(fights.size(), size_t{1});
    TEST_ASSERT(!both.snapshot(end).auras.seen.empty());

    Pipeline meter_only(only(true, false));
    const auto same = replay(session.pcapng, meter_only);
    TEST_ASSERT_EQ(same.size(), size_t{1});
    TEST_ASSERT_EQ(same[0].total_damage, fights[0].total_damage);
    TEST_ASSERT(meter_only.snapshot(end).auras == auras::AuraSnapshot{});

    Pipeline auras_only(only(false, true));
    TEST_ASSERT(replay(session.pcapng, auras_only).empty());
    TEST_ASSERT(auras_only.snapshot(end).fight.id == 0);
    TEST_ASSERT(auras_only.snapshot(end).auras.seen == both.snapshot(end).auras.seen);
}

TEST_CASE(Pipeline, TheMapAndTheLocalNameDoNotHangOnTheMeter) {
    // Every overlay's "only in dungeons" reads the map, and the dashboard the name.
    const Session session = boss_session();
    const Micros in_dungeon = kStartMs * kMicrosPerMilli + 30 * kMicrosPerSecond;
    const Micros end = kStartMs * kMicrosPerMilli + 80 * kMicrosPerSecond;
    PipelineOptions none = only(false, false);
    none.plugins.ping = false;
    none.plugins.combat_power = false;
    Pipeline p(none);
    uint32_t map_then = 0;
    (void)replay(session.pcapng, p, [&](Micros ts) {
        if (map_then == 0 && ts >= in_dungeon) map_then = p.snapshot(ts).map_id;
    });
    TEST_ASSERT_EQ(map_then, kDungeon);
    TEST_ASSERT_EQ(p.snapshot(end).map_id, kTown);
    TEST_ASSERT_EQ(p.snapshot(end).local_name, std::string("Ariel"));
}

TEST_CASE(Pipeline, SwitchingTheMeterOffEndsItsFightAndTheAurasForget) {
    const Session session = boss_session();
    const Micros cut = kStartMs * kMicrosPerMilli + from_seconds(session.truth.first_hit_s + 1.0);
    Pipeline p;
    bool switched = false;
    const auto fights = replay(session.pcapng, p, [&](Micros ts) {
        if (switched || ts < cut) return;
        switched = true;
        TEST_ASSERT(p.snapshot(ts).fight.live);
        TEST_ASSERT(!p.snapshot(ts).auras.seen.empty());
        p.set_plugins(aion2::plugins::PluginSwitches{false, false}, ts);
        TEST_ASSERT(p.snapshot(ts).auras == auras::AuraSnapshot{});
    });
    TEST_ASSERT(switched);
    TEST_ASSERT_EQ(fights.size(), size_t{1});
    TEST_ASSERT(fights[0].end_reason == meter::EndReason::Manual);
    TEST_ASSERT(fights[0].total_damage < session.truth.boss_damage);
}

TEST_CASE(Pipeline, TheMeterBackOnIsWhereTheGameIs) {
    // On in a dungeon, off across a load into the open world, back on there. It
    // used to keep the dungeon: the open-world fight was filed under it (so
    // save_only_dungeons kept it), and a stranger counted, as every player does in
    // a dungeon. The local player is on a new id there, named while it was off.
    constexpr uint64_t kMeThere = 1101;
    constexpr uint64_t kStranger = 1500;
    constexpr uint64_t kMobRaw = 2'000'500;
    std::vector<std::pair<double, Bytes>> script;
    for (int i = 0; i <= 60 * 20; ++i) script.emplace_back(i * 0.05, heartbeat(kStartMs + static_cast<uint64_t>(i) * 50));
    script.emplace_back(0.001, opcode_frame(proto::opcode::OwnCharacter, own_identity_body(kMe, "Ariel", 0x0123, 7)));
    script.emplace_back(0.002, opcode_frame(proto::opcode::MapLoad, map_load_body(1, kDungeon)));
    script.emplace_back(20.0, opcode_frame(proto::opcode::MapLoad, map_load_body(2, kTown)));
    script.emplace_back(20.05, opcode_frame(proto::opcode::OwnCharacter, own_identity_body(kMeThere, "Ariel", 0x0123, 7)));
    script.emplace_back(20.1, opcode_frame(proto::opcode::OtherPlayer, identity_body(kStranger, "Strangr", 0x0123, 3)));
    SpawnSpec mob;
    mob.raw_id = kMobRaw;
    mob.cur_hp = mob.max_hp = 200'000;
    script.emplace_back(20.2, opcode_frame(proto::opcode::Spawn, spawn_body(mob)));
    const auto target = static_cast<uint64_t>(proto::normalize_entity_id(kMobRaw));
    for (int t = 31; t <= 55; ++t) {
        DamageSpec mine;
        mine.target = target;
        mine.actor = kMeThere;
        mine.skill = 15210000;
        mine.amount = 100;
        DamageSpec theirs = mine;
        theirs.actor = kStranger;
        theirs.skill = 11010000;
        theirs.amount = 900;
        script.emplace_back(static_cast<double>(t), opcode_frame(proto::opcode::Damage, damage_body({mine})));
        script.emplace_back(t + 0.01, opcode_frame(proto::opcode::Damage, damage_body({theirs})));
    }
    std::stable_sort(script.begin(), script.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    SessionWriter w;
    for (const auto& [t, frame] : script) w.at(t, frame);

    Pipeline p;
    const Micros off_at = kStartMs * kMicrosPerMilli + from_seconds(10.0);
    const Micros on_at = kStartMs * kMicrosPerMilli + from_seconds(30.0);
    int step = 0;
    const auto fights = replay(w.finish(), p, [&](Micros ts) {
        if (step == 0 && ts >= off_at) {
            p.set_plugins(aion2::plugins::PluginSwitches{false, false}, ts);
            step = 1;
        } else if (step == 1 && ts >= on_at) {
            p.set_plugins(aion2::plugins::PluginSwitches{true, false}, ts);
            step = 2;
        }
    });
    TEST_ASSERT_EQ(step, 2);
    TEST_ASSERT_EQ(p.engine().map_id(), kTown);
    TEST_ASSERT_EQ(fights.size(), size_t{1});
    const meter::FightSummary& f = fights[0];
    TEST_ASSERT_EQ(f.map_id, kTown);
    TEST_ASSERT_EQ(f.combatants.size(), size_t{1});
    TEST_ASSERT_EQ(f.combatants[0].name, std::string("Ariel"));
    TEST_ASSERT(f.combatants[0].is_local);
    TEST_ASSERT_EQ(f.total_damage, uint64_t{25 * 100});
    meter::MeterSettings dungeons_only;
    dungeons_only.save_only_dungeons = true;
    TEST_ASSERT_FALSE(meter::worth_saving(f, dungeons_only));
}

TEST_CASE(Pipeline, ThePvpSwitchedOnMidMapKnowsTheTotals) {
    // In the Abyss, the PvP plugin switched on after the local player's record came.
    // The first change it sees, a death's, still has a total to go from: it used to
    // be taken for the first total, and the death showed no points.
    constexpr uint64_t kFoe = 1700;
    constexpr uint32_t kCombustion = 16042450;
    std::vector<std::pair<double, Bytes>> script;
    for (int i = 0; i <= 30 * 20; ++i) script.emplace_back(i * 0.05, heartbeat(kStartMs + static_cast<uint64_t>(i) * 50));
    script.emplace_back(0.001, opcode_frame(proto::opcode::MapLoad, map_load_body(1, 20)));
    script.emplace_back(0.002, opcode_frame(proto::opcode::OwnCharacter,
                                            own_player_body(kMe, "Ariel", 9, kTownX, kTownY, kTownZ, 1, true, {}, 0,
                                                            1'298'955)));
    script.emplace_back(0.003, opcode_frame(proto::opcode::AbyssPoints, abyss_points_body(409'152, 3'500'000)));
    // A monster's, while the plugin is off.
    script.emplace_back(5.0, opcode_frame(proto::opcode::RankingPoints, ranking_points_body(1'298'963)));
    // Of 0 is no total, and leaves the last that is.
    script.emplace_back(6.0, opcode_frame(proto::opcode::RankingPoints, ranking_points_body(0)));
    // The local player's own values, every second in game, name them all the same.
    script.emplace_back(15.0, opcode_frame(proto::opcode::RemainingHp, self_values_body(kMe)));
    script.emplace_back(20.0, opcode_frame(proto::opcode::KillNotice, kill_notice_body(kMe, kCombustion, kFoe, "Zikel")));
    script.emplace_back(20.0, opcode_frame(proto::opcode::RankingPoints, ranking_points_body(1'297'963)));
    std::stable_sort(script.begin(), script.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    SessionWriter w;
    for (const auto& [t, frame] : script) w.at(t, frame);

    PipelineOptions options;
    options.plugins.pvp = false;
    Pipeline p(options);
    const Micros on_at = kStartMs * kMicrosPerMilli + from_seconds(10.0);
    Micros switched = 0;
    (void)replay(w.finish(), p, [&](Micros ts) {
        if (switched != 0 || ts < on_at) return;
        TEST_ASSERT(p.snapshot(ts).pvp == pvp::PvpSnapshot{});
        p.set_plugins(aion2::plugins::ALL_ON, ts);
        switched = ts;
    });
    TEST_ASSERT(switched != 0);
    const pvp::PvpSnapshot s = p.snapshot(kStartMs * kMicrosPerMilli + from_seconds(30.0)).pvp;
    TEST_ASSERT_EQ(s.deaths, 1u);
    TEST_ASSERT(s.feed[0].has_ranking_points);
    TEST_ASSERT_EQ(s.feed[0].ranking_points, int64_t{-1'000});
    TEST_ASSERT_EQ(s.ranking_points_gained, int64_t{-1'000});
    TEST_ASSERT(s.has_abyss_points);
    TEST_ASSERT_EQ(s.abyss_points, uint64_t{409'152});
    TEST_ASSERT_EQ(s.map_id, 20u);
    // Its session starts as it was switched on, not with what it was handed.
    TEST_ASSERT_EQ(s.session_start, switched);
}

TEST_CASE(Pipeline, ThePingPluginReadsThePongsAgainstTheCounter) {
    // Thirty seconds of heartbeats, each arriving 200 ms after its server time, and
    // a pong at 5, 15 and 25 s: 80 ms, then 90, then 100.
    const Micros start = kStartMs * kMicrosPerMilli;
    const Micros offset = start - 3'600 * kMicrosPerSecond;  // the machine an hour up
    const auto client_ms = [&](double at_s, uint64_t rtt_ms) {
        return ping::kClientClockBaseMs + (start + from_seconds(at_s) - offset) / kMicrosPerMilli - rtt_ms;
    };
    std::vector<std::pair<double, Bytes>> script;
    for (int i = 0; i <= 30 * 20; ++i) script.emplace_back(i * 0.05, heartbeat(kStartMs + static_cast<uint64_t>(i) * 50 - 200));
    script.emplace_back(5.0, pong(client_ms(5.0, 80), kStartMs + 4'960));
    script.emplace_back(15.0, pong(client_ms(15.0, 90), kStartMs + 14'955));
    script.emplace_back(25.0, pong(client_ms(25.0, 100), kStartMs + 24'950));
    std::stable_sort(script.begin(), script.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    SessionWriter w;
    for (const auto& [t, frame] : script) w.at(t, frame);
    const Bytes capture = w.finish();
    const Micros end = start + 30 * kMicrosPerSecond;

    Pipeline live;
    live.set_counter_offset(offset);
    (void)replay(capture, live);
    const ping::PingSnapshot seen = live.snapshot(end).ping;
    TEST_ASSERT(seen.state == ping::PingState::Measured);
    TEST_ASSERT_NEAR(seen.ping_ms, 100.0f, 1e-3f);
    TEST_ASSERT_EQ(seen.samples, uint32_t{3});
    TEST_ASSERT_NEAR(seen.min_ms, 80.0f, 1e-3f);
    TEST_ASSERT_NEAR(seen.avg_ms, 90.0f, 1e-3f);
    TEST_ASSERT(seen.has_jitter);
    TEST_ASSERT_NEAR(seen.jitter_ms, 0.0f, 1e-3f);
    TEST_ASSERT_EQ(seen.seconds.size(), size_t{31});
    TEST_ASSERT_EQ(live.parser().stats().failed, uint64_t{0});

    // A capture file has no counter: the pongs are seen, and give no ping.
    Pipeline replayed;
    (void)replay(capture, replayed);
    TEST_ASSERT(replayed.snapshot(end).ping.state == ping::PingState::NoCounter);
    TEST_ASSERT_EQ(replayed.snapshot(end).ping.pongs, uint64_t{3});
    TEST_ASSERT(replayed.snapshot(end).ping.has_jitter);

    // Switched off it is fed nothing; switched off midway it forgets.
    PipelineOptions off;
    off.plugins.ping = false;
    Pipeline without(off);
    without.set_counter_offset(offset);
    (void)replay(capture, without);
    TEST_ASSERT_EQ(without.snapshot(end).ping.pongs, uint64_t{0});
    TEST_ASSERT(without.snapshot(end).ping.seconds.empty());

    aion2::plugins::PluginSwitches no_ping = aion2::plugins::ALL_ON;
    no_ping.ping = false;
    live.set_plugins(no_ping, end);
    TEST_ASSERT(live.snapshot(end).ping.state == ping::PingState::Waiting);
    live.set_plugins(aion2::plugins::ALL_ON, end);
    TEST_ASSERT_EQ(live.snapshot(end).ping.pongs, uint64_t{0});
}

// The game closing its connection reaches the Ping plugin: its silence after is no
// stall. Nor is it once a newer connection's first frame came, one the parser does
// not read (a zone's first is such a frame). Without either, the silence is one.
TEST_CASE(Pipeline, AClosedConnectionIsNoStallForThePing) {
    const Micros start = kStartMs * kMicrosPerMilli;
    enum class Then { Nothing, Close, NewConnection };
    const auto run = [&](Then then, Micros& last) {
        Pipeline p;
        test::wire::TcpSpec spec;
        spec.flags = capture::tcp_flag::Syn | capture::tcp_flag::Ack;
        p.on_packet(capture::link_type::Ethernet, test::wire::ethernet_tcp(spec, Bytes{}), start);
        spec.seq += 1;
        spec.flags = capture::tcp_flag::Ack | capture::tcp_flag::Psh;
        for (int i = 1; i <= 40; ++i) {
            last = start + static_cast<Micros>(i) * 50 * kMicrosPerMilli;
            const Bytes hb = heartbeat(last / kMicrosPerMilli - 200);
            p.on_packet(capture::link_type::Ethernet, test::wire::ethernet_tcp(spec, hb), last);
            spec.seq += static_cast<uint32_t>(hb.size());
        }
        if (then == Then::Close) {
            spec.flags = capture::tcp_flag::Fin | capture::tcp_flag::Ack;
            p.on_packet(capture::link_type::Ethernet, test::wire::ethernet_tcp(spec, Bytes{}), last + kMicrosPerMilli);
        } else if (then == Then::NewConnection) {
            test::wire::TcpSpec zone;
            zone.src_ip = test::wire::ip4(10, 0, 0, 9);
            zone.dst_port = static_cast<uint16_t>(test::wire::kClientPort + 1);
            zone.flags = capture::tcp_flag::Syn | capture::tcp_flag::Ack;
            const Micros at = last + 150 * kMicrosPerMilli;
            p.on_packet(capture::link_type::Ethernet, test::wire::ethernet_tcp(zone, Bytes{}), at);
            zone.seq += 1;
            zone.flags = capture::tcp_flag::Ack | capture::tcp_flag::Psh;
            p.on_packet(capture::link_type::Ethernet,
                        test::wire::ethernet_tcp(zone, opcode_frame(0x5b42, Bytes(40, 0x11))), at);
        }
        p.tick(last + 3 * kMicrosPerSecond);
        return p.snapshot(last + 3 * kMicrosPerSecond).ping;
    };
    Micros last = 0;
    const ping::PingSnapshot open = run(Then::Nothing, last);
    TEST_ASSERT(open.seconds.back().late_ms > 2'000.0f);
    TEST_ASSERT(open.has_jitter);
    for (const Then then : {Then::Close, Then::NewConnection}) {
        const ping::PingSnapshot ended = run(then, last);
        TEST_ASSERT(ended.seconds.back().ts < last + kMicrosPerSecond);
        TEST_ASSERT(ended.seconds.back().late_ms < 1.0f);
        TEST_ASSERT_FALSE(ended.has_jitter);
    }
}

TEST_CASE(Pipeline, TheAurasSeeTheLocalPlayersHpAndChainSkills) {
    const Session session = boss_session();
    const Micros scene = kStartMs * kMicrosPerMilli + 30 * kMicrosPerSecond;
    const Micros later = kStartMs * kMicrosPerMilli + 45 * kMicrosPerSecond;
    Pipeline p;
    auras::AuraSnapshot at_scene;
    auras::AuraSnapshot after;
    (void)replay(session.pcapng, p, [&](Micros ts) {
        if (ts >= scene && at_scene.max_hp == 0) at_scene = p.snapshot(ts).auras;
        if (ts >= later && after.max_hp == 0) after = p.snapshot(ts).auras;
    });
    // At 30 s: her max from her login, her HP after the hit, and the chain on offer.
    TEST_ASSERT_EQ(at_scene.max_hp, kMeMaxHp);
    TEST_ASSERT_EQ(at_scene.hp, uint64_t{6'100});
    TEST_ASSERT_EQ(at_scene.chains.size(), size_t{1});
    TEST_ASSERT_EQ(at_scene.chains[0].label, std::string("Burst"));
    // By 45 s both offers were withdrawn, and her HP is full again.
    TEST_ASSERT(after.chains.empty());
    TEST_ASSERT_EQ(after.hp, kMeMaxHp);
}
