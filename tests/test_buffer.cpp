#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QTemporaryDir>
#include <string>
#include "daemon/buffer.hpp"

using eightbus::BufferRequest;

TEST_CASE("the buffer size is saved and only known sizes are taken") {
    QTemporaryDir dir;
    const auto file = dir.filePath("settings.json");
    BufferRequest b(file, "");
    CHECK(b.frames() == 256);
    CHECK(b.set(128) == nullptr);
    for (const int wrong : {0, -64, 100, 4096}) CHECK(b.set(wrong) == std::string("unknown_choice"));
    CHECK(BufferRequest(file, "").frames() == 128);
}

TEST_CASE("the environment wins over the saved buffer size, unless it makes no sense") {
    QTemporaryDir dir;
    const auto file = dir.filePath("settings.json");
    REQUIRE(BufferRequest(file, "").set(512) == nullptr);
    BufferRequest fixed(file, "1024");
    CHECK((fixed.fixed() && fixed.frames() == 1024));
    CHECK(fixed.set(64) == std::string("set_by_environment"));
    const BufferRequest typo(file, "1023");
    CHECK((!typo.fixed() && typo.frames() == 512));
}

TEST_CASE("a buffer size that cannot be saved is not used") {
    QTemporaryDir dir;
    const auto file = dir.filePath("settings.json");
    BufferRequest b(file, "");
    REQUIRE(QDir().mkdir(file));
    CHECK(b.set(64) == std::string("cannot_save"));
    CHECK(b.frames() == 256);
}
