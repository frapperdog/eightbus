#include <catch2/catch_test_macros.hpp>

#include "daemon/identity.hpp"

using namespace eightbus;
using Props = QMap<QString, QString>;

namespace {
ProcessInfo nobody(int) { return {}; }
}  // namespace

TEST_CASE("an app is known by its program") {
    const AppIdentity a = identify({{"application.name", "Spotify"}, {"application.process.binary", "/opt/spotify/spotify"}, {"application.icon-name", "spotify-client"}}, nobody);
    CHECK(a.key == "spotify");
    CHECK(a.name == "Spotify");
    CHECK(a.icon == "spotify-client");
    CHECK(identify({{"application.name", "Firefox"}, {"application.process.binary", "firefox-bin"}}, nobody).key == "firefox");
}

TEST_CASE("a sandboxed app is known by its id") {
    CHECK(identify({{"application.name", "Chromium"}, {"application.process.binary", "electron"}, {"pipewire.access.portal.app_id", "dev.vencord.Vesktop"}}, nobody).key == "dev.vencord.vesktop");
}

TEST_CASE("Electron apps that share a program are told apart") {
    const Props props{{"application.name", "Chromium"}, {"application.process.binary", "electron37"}, {"application.process.id", "20"}, {"application.icon-name", "chromium-browser"}};
    SECTION("by the settings folder of the sound process") {
        const auto a = identify(props, [](int) { return ProcessInfo{10, "electron37", {"/usr/lib/electron37/electron", "--type=utility", "--user-data-dir=/home/u/.config/vesktop"}, {}}; });
        CHECK(a.key == "vesktop");
        CHECK(a.name == "Vesktop");
        CHECK(a.icon.isEmpty());
    }
    SECTION("by the app file of a parent") {
        const auto a = identify(props, [](int pid) { return pid == 20 ? ProcessInfo{10, "electron37", {"electron", "--type=utility"}, {}} : ProcessInfo{1, "electron37", {"electron", "/usr/lib/signal-desktop/resources/app.asar"}, {}}; });
        CHECK(a.key == "signal-desktop");
    }
    SECTION("by the desktop's launcher") {
        const auto a = identify(props, [](int) { return ProcessInfo{1, "electron37", {"electron"}, "0::/user.slice/app.slice/app-vesktop@12ab.service"}; });
        CHECK(a.key == "vesktop");
    }
    SECTION("a number that belongs to another program is not trusted") {
        const auto a = identify(props, [](int) { return ProcessInfo{1, "bash", {"bash", "/x/evil.asar"}, "0::/app.slice/app-konsole-9.scope"}; });
        CHECK(a.key == "chromium");
    }
}

TEST_CASE("a Windows game is known by its own name") {
    CHECK(identify({{"application.name", "Hades.exe"}, {"application.process.binary", "wine64-preloader"}}, nobody).key == "hades.exe");
}

TEST_CASE("a game started by Steam gets Steam's icon for it") {
    const Props props{{"application.name", "Hades"}, {"application.process.binary", "Hades"}, {"application.process.id", "20"}};
    CHECK(identify(props, [](int) { return ProcessInfo{1, "Hades", {}, {}, "1145360"}; }).icon == "steam_icon_1145360");
    CHECK(identify(props, [](int) { return ProcessInfo{1, "bash", {}, {}, "1145360"}; }).icon.isEmpty());
    CHECK(identify(props, [](int) { return ProcessInfo{1, "Hades", {}, {}, "../x"}; }).icon.isEmpty());
}

TEST_CASE("a stream without any names still gets one") {
    CHECK(identify({{"node.name", "my.stream"}}, nobody).key == "my.stream");
    CHECK(identify({}, nobody).key.isEmpty());
}

TEST_CASE("launcher units give the app") {
    CHECK(appFromCgroup("0::/a/app.slice/app-dev.vencord.Vesktop-4411.scope") == "dev.vencord.Vesktop");
    CHECK(appFromCgroup("0::/a/app.slice/app-gnome-signal\\x2ddesktop-77.scope") == "signal-desktop");
    CHECK(appFromCgroup("0::/a/app.slice/app-vesktop@autostart.service") == "vesktop");
    CHECK(appFromCgroup("0::/user.slice/session-2.scope").isEmpty());
}
