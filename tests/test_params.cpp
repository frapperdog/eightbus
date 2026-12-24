#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <set>

#include "protocol/params.hpp"

using namespace eightbus;

TEST_CASE("the table lists every parameter once") {
    std::set<std::string> keys;
    for (const Param& p : params()) keys.insert(p.key);
    const std::size_t cells = 6 * 5;
    const std::size_t strips = 8 * (6 + 4 + 8 * 2) + 5 * (2 + 4 + 7 + 9 + 1 + cells) + 3 * (1 + 3);
    const std::size_t extras = 5 + 1 + 8 * (2 + 5) + (8 * (2 + 8) + 8);
    CHECK(params().size() == strips + 8 * (9 + 8 * (2 + cells)) + 3 + 5 + extras);
    for (const Param& p : params()) CHECK((p.def >= p.min && p.def <= p.max));
    CHECK(keys.size() == params().size());
    CHECK(findParam("strip.v1.route.A1.gain"));
    CHECK(findParam("bus.B3.mute"));
    CHECK_FALSE(findParam("strip.v9.gain"));
}

TEST_CASE("ports are laid out without gaps or overlap") {
    std::set<int> in, out;
    for (int s = 0; s < kStrips; ++s)
        for (int c = 0; c < stripChannels(s); ++c) in.insert(inputPort(s, c));
    for (int b = 0; b < kBuses; ++b)
        for (int c = 0; c < kBusChannels; ++c) out.insert(outputPort(b, c));
    CHECK(in.size() == 34);
    CHECK(*in.rbegin() == 33);
    CHECK(out.size() == 64);
    CHECK(*out.rbegin() == 63);
}

TEST_CASE("patterns match keys") {
    CHECK(globMatch("strip.v1.*", "strip.v1.gain"));
    CHECK(globMatch("*.gain", "strip.v1.route.A1.gain"));
    CHECK(globMatch("strip.*.mute", "strip.in3.mute"));
    CHECK_FALSE(globMatch("strip.v1.*", "strip.v2.gain"));
    CHECK_FALSE(globMatch("gain", "strip.v1.gain"));
}

TEST_CASE("the bottom of a fader is silence") {
    CHECK(dbToGain(-60) == 0.0f);
    CHECK(dbToGain(0) == 1.0f);
}

TEST_CASE("a fader position turns into a level and back") {
    CHECK(faderToDb(0) == -60);
    CHECK(faderToDb(1) == 12);
    for (const double db : {-59.0, -20.0, 0.0, 11.0}) CHECK(std::abs(faderToDb(dbToFader(db)) - db) < 1e-9);
}
