#pragma once
#include <cstdint>
#include <optional>
#include <set>

namespace eightbus {

// A node with a link to some other destination is not a successful move.
// WirePlumber owns normal moves. Only repair a completely unlinked virtual input.
enum class RouteCheck { Connected, Repair, Wait, Unconfirmed };
inline RouteCheck checkRoute(std::optional<uint32_t> target, const std::set<uint32_t>& peers,
                             bool virtualInput, bool expired) {
    if (target && peers.size() == 1 && peers.contains(*target)) return RouteCheck::Connected;
    if (expired) return RouteCheck::Unconfirmed;
    if (virtualInput && target && peers.empty()) return RouteCheck::Repair;
    return RouteCheck::Wait;
}

}  // namespace eightbus
