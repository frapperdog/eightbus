#include <catch2/catch_test_macros.hpp>
#include "daemon/routing.hpp"

using namespace eightbus;

TEST_CASE("only the requested destination confirms a route") {
    CHECK(checkRoute(12, {12}, true, false) == RouteCheck::Connected);
    CHECK(checkRoute(12, {11}, true, false) == RouteCheck::Wait);
    CHECK(checkRoute(12, {11, 12}, true, true) == RouteCheck::Unconfirmed);
    CHECK(checkRoute(12, {12}, false, true) == RouteCheck::Connected);
}

TEST_CASE("recovery requires a known virtual input, no existing links and time left") {
    CHECK(checkRoute(12, {}, true, false) == RouteCheck::Repair);
    CHECK(checkRoute(12, {}, false, false) == RouteCheck::Wait);
    CHECK(checkRoute(std::nullopt, {}, true, false) == RouteCheck::Wait);
    CHECK(checkRoute(12, {}, true, true) == RouteCheck::Unconfirmed);
    CHECK(checkRoute(12, {11}, true, true) == RouteCheck::Unconfirmed);
}
