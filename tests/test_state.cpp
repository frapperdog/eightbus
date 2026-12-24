#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "daemon/state.hpp"

using namespace eightbus;

TEST_CASE("state survives a save and load") {
    QTemporaryDir dir;
    const QString path = dir.path() + "/deep/state.json";
    const QJsonObject values{{"strip.v1.gain", -6.5}, {"strip.v1.mute", true}, {"bus.A1.device", "some.node"}};
    REQUIRE(saveState(path, values));
    CHECK(loadState(path).values == values);
}

TEST_CASE("a missing file means defaults, and a damaged one is kept aside") {
    QTemporaryDir dir;
    const QString path = dir.path() + "/state.json";
    CHECK(loadState(path).values.isEmpty());
    for (const char* bad : {"{ half", "{\"schema\":99,\"values\":{}}"}) {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(bad);
        file.close();
        const LoadResult result = loadState(path);
        CHECK(result.values.isEmpty());
        CHECK(QFile::exists(result.setAside));
        CHECK_FALSE(QFile::exists(path));
    }
}
