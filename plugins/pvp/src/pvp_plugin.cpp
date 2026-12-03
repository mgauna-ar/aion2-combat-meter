#include "pvp/pvp_plugin.hpp"

namespace aion2::pvp {

void PvpPlugin::on_event(const proto::ParsedEvent& event) { m_tracker.on_event(event); }

} // namespace aion2::pvp
