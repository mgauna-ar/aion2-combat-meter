#pragma once

#include "common/micros.hpp"
#include "protocol/events.hpp"

#include <cstdint>

namespace aion2::game {

/**
 * @brief The server's clock on the capture clock, from the heartbeats (00 36), for
 * the ends an effect's record states (proto::BuffApplied::expires_server_ms).
 *
 * The protocol's rule for those ends, which EffectBook and PlayerBook share: an end
 * is the truth, brought onto the capture clock through the last heartbeat, so a
 * replay sees what the live meter did. A live record's end further than
 * kExpirySlack from its stated duration is not believed: the duration, from its
 * arrival, stands in. A record's list states the whole duration of an effect put on
 * long before, so there the end alone counts. With no heartbeat yet, the stated
 * duration from the arrival.
 */
class ServerClock {
public:
    /// Renewals ran up to 1.4 s from their stated duration.
    static constexpr Micros kExpirySlack = 5 * kMicrosPerSecond;

    void on_heartbeat(uint64_t server_ms, Micros ts) noexcept;
    /// When an effect stated to end at `b.expires_server_ms`, arriving at `ts`, ends
    /// on the capture clock: `ts` for a listed one over by then.
    [[nodiscard]] Micros expiry(const proto::BuffApplied& b, Micros ts) const noexcept;
    void clear() noexcept;

private:
    /// The server clock less the capture clock, in µs, from the last heartbeat.
    int64_t m_server_offset{0};
    bool m_have_offset{false};
};

} // namespace aion2::game
