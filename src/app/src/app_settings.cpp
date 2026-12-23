#include "app/app_settings.hpp"

#include "common/config/json_file.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace aion2::app {

namespace {

constexpr const char* kWindow = "app";
constexpr const char* kCapture = "capture";
constexpr const char* kOverlay = "overlay";
constexpr const char* kPing = aion2::plugins::PING.config_section;
constexpr const char* kPower = aion2::plugins::COMBAT_POWER.config_section;
constexpr const char* kPvp = aion2::plugins::PVP.config_section;
constexpr const char* kMeter = aion2::plugins::COMBAT_METER.config_section;
constexpr const char* kHistory = "history";

/// An executable name: letters, digits, dot, dash, underscore and space only, so a
/// hand-edited value can only ever name a process, never a path.
bool plausible_exe_name(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
               c == '_' || c == ' ';
    });
}

void write_switches(const aion2::plugins::PluginSwitches& on, config::JsonValue& root) {
    for (const auto& d : aion2::plugins::ALL) root[d.config_section][aion2::plugins::MASTER_SWITCH_KEY] = on.enabled(d.id);
}

aion2::plugins::PluginSwitches read_switches(const config::JsonValue& root) {
    aion2::plugins::PluginSwitches on;
    for (const auto& d : aion2::plugins::ALL) {
        const config::JsonValue& section = root[d.config_section];
        if (section[aion2::plugins::MASTER_SWITCH_KEY].is_bool()) {
            on.set(d.id, section[aion2::plugins::MASTER_SWITCH_KEY].as_bool());
        }
    }
    return on;
}

/// An overlay's opacity before 1.13 was its background's alone, under `opacity`, and
/// the overlay itself was drawn whole. A section with that key and no
/// `background_opacity` is such a file: its figure goes to the background, and the
/// overlay stays whole.
void read_legacy_opacity(const config::JsonValue& section, float& background, float& opacity) {
    if (section["background_opacity"].is_number() || !section["opacity"].is_number()) return;
    background = section["opacity"].as_float(background);
    opacity = 1.0f;
}

} // namespace

void sanitize(AppSettings& s) {
    s.capture.server_port = std::clamp(s.capture.server_port, 1, 65535);
    if (!plausible_exe_name(s.capture.game_process)) s.capture.game_process = CaptureSettings{}.game_process;
    s.overlay.background_opacity = std::clamp(s.overlay.background_opacity, 0.0f, 1.0f);
    s.overlay.opacity = std::clamp(s.overlay.opacity, kMinOverlayOpacity, 1.0f);
    s.overlay.scale = std::clamp(s.overlay.scale, 0.6f, 2.5f);
    s.overlay.width = std::clamp(s.overlay.width, 200, 4000);
    s.overlay.height = std::clamp(s.overlay.height, 90, 4000);
    s.overlay.max_rows = std::clamp(s.overlay.max_rows, 1, 24);
    s.overlay.hide_after_combat_s = std::clamp(s.overlay.hide_after_combat_s, 0.0f, 600.0f);
    s.ping.background_opacity = std::clamp(s.ping.background_opacity, 0.0f, 1.0f);
    s.ping.opacity = std::clamp(s.ping.opacity, kMinOverlayOpacity, 1.0f);
    s.ping.scale = std::clamp(s.ping.scale, 0.6f, 2.5f);
    s.ping.width = std::clamp(s.ping.width, 160, 4000);
    s.ping.height = std::clamp(s.ping.height, 90, 4000);
    s.ping.warn_ms = std::clamp(s.ping.warn_ms, kMinPingThreshold, kMaxPingThreshold);
    s.ping.bad_ms = std::clamp(s.ping.bad_ms, s.ping.warn_ms, kMaxPingThreshold);
    s.power.background_opacity = std::clamp(s.power.background_opacity, 0.0f, 1.0f);
    s.power.opacity = std::clamp(s.power.opacity, kMinOverlayOpacity, 1.0f);
    s.power.scale = std::clamp(s.power.scale, 0.6f, 2.5f);
    s.power.width = std::clamp(s.power.width, 160, 4000);
    s.power.height = std::clamp(s.power.height, 90, 4000);
    s.power.list_max_players = std::clamp(s.power.list_max_players, kMinPowerList, kMaxPowerList);
    s.pvp.background_opacity = std::clamp(s.pvp.background_opacity, 0.0f, 1.0f);
    s.pvp.opacity = std::clamp(s.pvp.opacity, kMinOverlayOpacity, 1.0f);
    s.pvp.scale = std::clamp(s.pvp.scale, 0.6f, 2.5f);
    s.pvp.width = std::clamp(s.pvp.width, 200, 4000);
    s.pvp.height = std::clamp(s.pvp.height, 90, 4000);
    s.pvp.feed_rows = std::clamp(s.pvp.feed_rows, kMinPvpFeed, kMaxPvpFeed);
    s.meter.idle_timeout_s = std::clamp(s.meter.idle_timeout_s, 2.0, 600.0);
    s.meter.boss_idle_timeout_s = std::clamp(s.meter.boss_idle_timeout_s, s.meter.idle_timeout_s, 1800.0);
    s.meter.capture_lost_s = std::clamp(s.meter.capture_lost_s, 5.0, 600.0);
    s.meter.kill_grace_s = std::clamp(s.meter.kill_grace_s, 0.0, 30.0);
    s.meter.min_saved_duration_s = std::clamp(s.meter.min_saved_duration_s, 0.0, 3600.0);
    s.meter.partial_damage_ratio = std::clamp(s.meter.partial_damage_ratio, 0.0, 1.0);
    s.meter.memory_history = std::clamp(s.meter.memory_history, 1, 100);
    s.history.max_fights = std::clamp(s.history.max_fights, 1, 100000);
    s.window.width = std::clamp(s.window.width, 640, 8000);
    s.window.height = std::clamp(s.window.height, 400, 8000);
    s.window.fight_list_width = std::clamp(s.window.fight_list_width, 0, 2000);
}

config::JsonValue settings_to_json(const AppSettings& s) {
    config::JsonValue root;
    config::JsonValue window;
    config::write_keys<WindowSettings>(kWindowKeys, s.window, window);
    root[kWindow] = std::move(window);
    config::JsonValue capture;
    config::write_keys<CaptureSettings>(kCaptureKeys, s.capture, capture);
    capture["game_process"] = s.capture.game_process;
    root[kCapture] = std::move(capture);
    config::JsonValue overlay;
    config::write_keys<OverlaySettings>(kOverlayKeys, s.overlay, overlay);
    root[kOverlay] = std::move(overlay);
    config::JsonValue ping;
    config::write_keys<PingSettings>(kPingKeys, s.ping, ping);
    root[kPing] = std::move(ping);
    config::JsonValue power;
    config::write_keys<PowerSettings>(kPowerKeys, s.power, power);
    root[kPower] = std::move(power);
    config::JsonValue pvp;
    config::write_keys<PvpSettings>(kPvpKeys, s.pvp, pvp);
    root[kPvp] = std::move(pvp);
    config::JsonValue meter;
    config::write_keys<meter::MeterSettings>(meter::kMeterSettingKeys, s.meter, meter);
    root[kMeter] = std::move(meter);
    config::JsonValue history;
    config::write_keys<HistorySettings>(kHistoryKeys, s.history, history);
    root[kHistory] = std::move(history);
    write_switches(s.plugins, root);
    return root;
}

AppSettings settings_from_json(const config::JsonValue& json) {
    AppSettings s;
    s.plugins = read_switches(json);
    config::read_keys<WindowSettings>(kWindowKeys, json[kWindow], s.window);
    config::read_keys<CaptureSettings>(kCaptureKeys, json[kCapture], s.capture);
    if (json[kCapture]["game_process"].is_string()) s.capture.game_process = json[kCapture]["game_process"].as_string();
    config::read_keys<OverlaySettings>(kOverlayKeys, json[kOverlay], s.overlay);
    read_legacy_opacity(json[kOverlay], s.overlay.background_opacity, s.overlay.opacity);
    config::read_keys<PingSettings>(kPingKeys, json[kPing], s.ping);
    read_legacy_opacity(json[kPing], s.ping.background_opacity, s.ping.opacity);
    config::read_keys<PowerSettings>(kPowerKeys, json[kPower], s.power);
    read_legacy_opacity(json[kPower], s.power.background_opacity, s.power.opacity);
    config::read_keys<PvpSettings>(kPvpKeys, json[kPvp], s.pvp);
    config::read_keys<meter::MeterSettings>(meter::kMeterSettingKeys, json[kMeter], s.meter);
    config::read_keys<HistorySettings>(kHistoryKeys, json[kHistory], s.history);
    sanitize(s);
    return s;
}

AppSettings load_settings(const std::filesystem::path& file) {
    const auto json = config::read_json_file(file);
    if (!json) return AppSettings{};
    return settings_from_json(*json);
}

std::string save_settings(const std::filesystem::path& file, const AppSettings& settings) {
    return config::write_json_atomic(file, settings_to_json(settings));
}

} // namespace aion2::app
