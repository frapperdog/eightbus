#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "daemon/profiles.hpp"

using namespace eightbus;

TEST_CASE("app preferences survive reopening without changing unselected levels") {
    QTemporaryDir dir;
    const auto file = dir.filePath("app-profiles.json");
    Profiles profiles(file);
    REQUIRE(profiles.replace("player", {{"label","Gaming"}, {"volume", 0}, {"icon","audio-headphones"}}));
    CHECK_FALSE(profiles.adjust("player", "mute", true));
    CHECK(profiles.adjust("player", "volume", 27.5));
    CHECK(profiles.flush());
    Profiles again(file);
    CHECK(again.get("player")["volume"].toDouble() == 27.5);
    CHECK(again.get("player")["label"] == "Gaming");
    CHECK(again.get("other").isEmpty());
    CHECK(again.replace("player", {{"mute",false}}));
    CHECK(again.adjust("player","mute",true));
    CHECK(again.replace("player", {}));
    CHECK(Profiles(file).get("player").isEmpty());
}

TEST_CASE("invalid profile data cannot replace saved levels") {
    QTemporaryDir dir;
    Profiles p(dir.filePath("profiles.json"));
    REQUIRE(p.replace("app", {{"mute",true}}));
    CHECK_FALSE(p.replace("app", {{"volume",101}}));
    CHECK_FALSE(p.replace("app", {{"icon","/tmp/foo.svg"}}));
    CHECK_FALSE(p.replace("app", {{"mute",1}}));
    CHECK_FALSE(p.replace("app", {{"label",QString(49,'x')}}));
    CHECK_FALSE(p.adjust("app","mute",3));
    CHECK(p.get("app")["mute"].toBool());
}

TEST_CASE("failed profile writes retain the latest levels until storage recovers") {
    QTemporaryDir dir;
    const auto file = dir.filePath("profiles.json");
    Profiles p(file);
    REQUIRE(p.replace("player", {{"volume", 25}}));
    REQUIRE(p.adjust("player", "volume", 50));
    // A directory at the destination also blocks writes when testing as root.
    REQUIRE(QFile::remove(file));
    REQUIRE(QDir().mkdir(file));
    REQUIRE_FALSE(p.flush());
    CHECK(p.get("player")["volume"].toInt() == 50);
    REQUIRE(p.adjust("player", "volume", 75));
    REQUIRE(QDir().rmdir(file));
    REQUIRE(p.flush());
    CHECK(Profiles(file).get("player")["volume"].toInt() == 75);
    REQUIRE(QFile::remove(file));
    CHECK(p.flush());
    CHECK_FALSE(QFile::exists(file));
}
