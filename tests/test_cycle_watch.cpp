#include <catch2/catch_test_macros.hpp>
#include "engine/cycle_watch.hpp"

using eightbus::CycleWatch;

TEST_CASE("steady cycles and a changed buffer size are not dropouts") {
    CycleWatch w;
    CHECK_FALSE(w.begin({1, 48000, 5000, 256, 100}));
    w.end(190);
    CHECK_FALSE(w.begin({1, 48000, 5256, 128, 200}));
    w.end(290);
    CHECK_FALSE(w.begin({1, 48000, 5384, 128, 300}));
}

TEST_CASE("a cycle that takes long is in time if the sound card starts the next one later") {
    CycleWatch w;
    w.begin({1, 48000, 0, 256, 100});
    w.end(215);  // the next one was due at 200
    CHECK_FALSE(w.begin({1, 48000, 256, 256, 220}));
}

TEST_CASE("skipped cycles count once and a new driver starts afresh") {
    CycleWatch w;
    w.begin({1, 48000, 0, 256, 100});
    w.end(150);
    CHECK(w.begin({1, 48000, 2560, 256, 1100}));
    w.end(1150);
    CHECK_FALSE(w.begin({1, 48000, 2816, 256, 1200}));
    w.end(1250);
    CHECK_FALSE(w.begin({2, 48000, 99, 256, 1240}));
    CHECK_FALSE(w.begin({2, 44100, 7, 256, 1300}));
}

TEST_CASE("an overrun counts once, with or without a gap after it") {
    CycleWatch w;
    w.begin({1, 48000, 0, 256, 100});
    w.end(205);
    CHECK(w.begin({1, 48000, 256, 256, 200}));
    w.end(420);
    CHECK(w.begin({1, 48000, 1024, 256, 400}));
    w.end(450);
    CHECK_FALSE(w.begin({1, 48000, 1280, 256, 500}));
}
