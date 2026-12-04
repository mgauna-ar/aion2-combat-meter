#include "game/server_clock.hpp"

#include <algorithm>

namespace aion2::game {

void ServerClock::on_heartbeat(uint64_t server_ms, Micros ts) noexcept {
    m_server_offset = static_cast<int64_t>(server_ms * kMicrosPerMilli) - static_cast<int64_t>(ts);
    m_have_offset = true;
}

Micros ServerClock::expiry(const proto::BuffApplied& b, Micros ts) const noexcept {
    // Short of all ones (permanent), a duration past kForever is as good as none, and
    // must not wrap round to an end before it starts.
    constexpr uint64_t kLongestMs = kForever / kMicrosPerMilli;
    const Micros stated = ts + std::min<uint64_t>(b.duration_ms, kLongestMs) * kMicrosPerMilli;
    if (!m_have_offset || b.expires_server_ms == 0 || b.expires_server_ms > kLongestMs) return stated;
    const int64_t at = static_cast<int64_t>(b.expires_server_ms * kMicrosPerMilli) - m_server_offset;
    // A record's list states the end and the whole duration, applied long before:
    // the end is the truth, and one past is over.
    if (b.listed) return at <= static_cast<int64_t>(ts) ? ts : static_cast<Micros>(at);
    if (at <= static_cast<int64_t>(ts)) return stated;
    const auto end = static_cast<Micros>(at);
    const Micros apart = end > stated ? end - stated : stated - end;
    return apart > kExpirySlack ? stated : end;
}

void ServerClock::clear() noexcept {
    m_server_offset = 0;
    m_have_offset = false;
}

} // namespace aion2::game
