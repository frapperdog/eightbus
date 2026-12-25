#include <catch2/catch_test_macros.hpp>
#include "engine/cycle_watch.hpp"

using eightbus::CycleWatch;

TEST_CASE("steady cycles and a changed buffer size are not dropouts") {
    CycleWatch w;
    CHECK_FALSE(w.begin({1, 48000, 5000, 256, 100}));
    CHECK_FALSE(w.end(90));
    CHECK_FALSE(w.begin({1, 48000, 5256, 128, 200}));
    CHECK_FALSE(w.end(200));
    CHECK_FALSE(w.begin({1, 48000, 5384, 128, 0}));
    CHECK_FALSE(w.end(999));  // no deadline known
}

TEST_CASE("skipped cycles count once and a new driver starts afresh") {
    CycleWatch w;
    w.begin({1, 48000, 0, 256, 0});
    CHECK(w.begin({1, 48000, 2560, 256, 0}));
    CHECK_FALSE(w.begin({1, 48000, 2816, 256, 0}));
    CHECK_FALSE(w.begin({2, 48000, 99, 256, 0}));
    CHECK_FALSE(w.begin({2, 44100, 7, 256, 0}));
}

TEST_CASE("a late cycle and the gap that it causes are one dropout") {
    CycleWatch w;
    w.begin({1, 48000, 0, 256, 100});
    CHECK(w.end(101));
    CHECK_FALSE(w.begin({1, 48000, 1024, 256, 200}));
    CHECK_FALSE(w.end(150));
    CHECK(w.begin({1, 48000, 2048, 256, 300}));
}
