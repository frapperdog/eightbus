#include <unistd.h>

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QRegularExpression>
#include <cstdio>

#include "protocol/params.hpp"
#include "protocol/paths.hpp"

namespace {

constexpr int kTimeoutMs = 3000;

const char* const kUsage =
    "usage: eightbusctl <command>\n"
    "  set <key> <value> [<key> <value> ...]   change values, all or none\n"
    "  get [<pattern> ...]                     show values, * matches anything\n"
    "  route <strip> <bus> on|off              connect a strip to a bus\n"
    "  bind <strip|bus> <node.name>            use a device (in1-in5, A1-A5)\n"
    "  unbind <strip|bus>                      stop using it\n"
    "  devices                                 list devices that can be bound\n"
    "  apps                                    list apps that are playing\n"
    "  move <app|number> v1|v2|v3|default      play an app, or one stream of it, into a strip\n"
    "  remember <app> [v1|v2|v3|default]       do so whenever it starts, by default where it plays now\n"
    "  forget <app>                            stop doing so\n"
    "  level <app> volume <0-100>              set the volume of an app, also when it is remembered\n"
    "  level <app> mute on|off                 the same for mute\n"
    "  remembered                              list remembered apps\n"
    "  status [--json]                         show connections and changed values\n"
    "  buffer [64|128|256|512|1024|2048]       show or set the buffer size to ask PipeWire for\n"
    "  toggle <key>                            switch something on or off\n"
    "  scenes                                  list saved scenes\n"
    "  scene save|load|delete <name>           keep the whole mix under a name\n"
    "  record [<file.wav>]                     record recorder.bus, to your music folder by default\n"
    "  record stop\n"
    "  play <file.wav> | play stop             play a file into player.strip\n"
    "  net                                     show network streams\n"
    "  learn <key>                             let the next MIDI control that moves set this value\n"
    "  unlearn <key>                           forget it\n"
    "  hotkeys                                 list global hotkeys\n"
    "  monitor                                 print changes as they happen\n"
    "  stop                                    stop the daemon and remove its devices\n"
    "  cleanup                                 remove devices left by a crashed daemon\n"
    "strips: in1-in5 v1-v3   buses: A1-A5 B1-B3\n"
    "examples: eightbusctl set strip.v1.gain -6    eightbusctl route v1 A1 on    eightbusctl set app.87.volume 50\n"
    "extras:   eightbusctl set recorder.bus B1    eightbusctl learn strip.in1.gain    eightbusctl set hotkey.strip.in1.mute on\n"
    "network:  eightbusctl set net.out.1.bus A1 net.out.1.to 192.168.1.20 net.out.1.on on    eightbusctl get 'net.in.1.*'\n"
    "effects:  eightbusctl set strip.in1.send.reverb 6 bus.A1.return.reverb 10    eightbusctl get 'reverb.*' 'delay.*'\n";

[[noreturn]] void usage() {
    fputs(kUsage, stderr);
    exit(2);
}

[[noreturn]] void die(const QString& message) {
    fprintf(stderr, "eightbusctl: %s\n", qPrintable(message));
    exit(1);
}

class Connection {
public:
    Connection() {
        socket_.connectToServer(eightbus::socketPath());
        if (!socket_.waitForConnected(kTimeoutMs)) die("the daemon is not running (start eightbusd)");
        request({{"op", "hello"}, {"protocol", 1}, {"client", "eightbusctl"}});
    }
    QJsonObject request(QJsonObject message) {
        message["id"] = ++id_;
        socket_.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        QJsonObject reply = next(kTimeoutMs);
        while (reply.contains("event")) reply = next(kTimeoutMs);
        if (!reply["ok"].toBool()) {
            const QJsonObject error = reply["error"].toObject();
            QString text = error["code"].toString().replace('_', ' ');
            if (error.contains("key")) text = error["key"].toString() + ": " + text;
            if (error.contains("min")) text += QString(" (%1 to %2)").arg(error["min"].toDouble()).arg(error["max"].toDouble());
            if (error.contains("choices")) text += " (use " + error["choices"].toVariant().toStringList().join(", ") + ")";
            if (error.contains("message")) text += ", " + error["message"].toString();
            die(text);
        }
        if (reply["skipped"].toInt() > 0)
            fprintf(stderr, "eightbusctl: %d of %d streams cannot be moved and were skipped\n",
                    reply["skipped"].toInt(), reply["streams"].toInt());
        return reply;
    }
    QJsonObject next(int timeout) {
        while (!socket_.canReadLine())
            if (!socket_.waitForReadyRead(timeout)) die("the daemon stopped answering");
        return QJsonDocument::fromJson(socket_.readLine()).object();
    }

private:
    QLocalSocket socket_;
    int id_ = 0;
};

QJsonValue parseValue(const QString& text) {
    if (text == "on" || text == "true") return true;
    if (text == "off" || text == "false") return false;
    bool ok = false;
    const double number = text.toDouble(&ok);
    return ok ? QJsonValue(number) : QJsonValue(text);
}

QString deviceKey(const QString& target) {
    const auto name = target.toStdString();
    if (const auto s = eightbus::stripIndex(name); s && *s < eightbus::kPhysicalStrips) return "strip." + target + ".device";
    if (const auto b = eightbus::busIndex(name); b && *b < eightbus::kHardwareBuses) return "bus." + target + ".device";
    die(target + ": only in1-in5 and A1-A5 can be bound to a device");
}

void printValues(const QJsonObject& values) {
    for (auto it = values.begin(); it != values.end(); ++it) {
        const QString text = it->isBool() ? (it->toBool() ? "on" : "off") : it->toVariant().toString();
        printf("%s %s\n", qPrintable(it.key()), qPrintable(text));
    }
}

QJsonObject extras(const QJsonObject& reply) { return reply["extras"].toObject(); }

void printStreams(const QString& way, const QJsonArray& streams, const QJsonObject& values) {
    for (int n = 1; n <= streams.size(); ++n) {
        const QJsonObject s = streams[n - 1].toObject();
        const QString key = QString("net.%1.%2.").arg(way).arg(n), state = s["state"].toString();
        if (state == "off") continue;
        const QString name = values[key + "name"].toString();
        printf("%s %d  %s  %s", qPrintable(way), n, qPrintable(name.isEmpty() ? QString("Stream%1").arg(n) : name), qPrintable(QString(state).replace('_', ' ')));
        if (state == "playing")
            printf("  from %s  %d Hz  %d channels  %d packets lost  %d gaps", qPrintable(s["from"].toString()), s["rate"].toInt(), s["channels"].toInt(), s["lost"].toInt(), s["gaps"].toInt());
        printf("\n");
    }
}

void printStatus(const QJsonObject& status) {
    printf("PipeWire: %s\n", status["pipewire"].toBool() ? "connected" : "not connected");
    for (const char* group : {"strips", "buses"}) {
        printf("%s:", group);
        const QJsonObject all = status[group].toObject();
        for (auto it = all.begin(); it != all.end(); ++it) printf(" %s=%s", qPrintable(it.key()), it->toBool() ? "connected" : "-");
        printf("\n");
    }
    const QJsonObject late = status["added_ms"].toObject();
    for (auto it = late.begin(); it != late.end(); ++it) printf("%s is heard %g ms later because of noise removal or pitch\n", qPrintable(it.key()), it->toDouble());
    printValues(status["values"].toObject());
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) usage();
    const QString command = args[0];
    const int count = static_cast<int>(args.size()) - 1;

    if (command == "--help" || command == "help") {
        fputs(kUsage, stdout);
        return 0;
    }
    if (command == "cleanup" && count == 0) {
        const QByteArray sibling = (QCoreApplication::applicationDirPath() + "/eightbusd").toUtf8();
        execl(sibling.constData(), "eightbusd", "--cleanup", nullptr);
        die("cannot run eightbusd");
    }

    if (command == "set" && count >= 2 && count % 2 == 0) {
        QJsonObject values;
        for (int i = 1; i < args.size(); i += 2) values[args[i]] = parseValue(args[i + 1]);
        Connection().request({{"op", "set"}, {"values", values}});
    } else if (command == "get") {
        printValues(Connection().request({{"op", "get"}, {"keys", QJsonArray::fromStringList(args.mid(1))}})["values"].toObject());
    } else if (command == "route" && count == 3 && (args[3] == "on" || args[3] == "off")) {
        const QString key = "strip." + args[1] + ".route." + args[2] + ".on";
        Connection().request({{"op", "set"}, {"values", QJsonObject{{key, args[3] == "on"}}}});
    } else if ((command == "bind" && count == 2) || (command == "unbind" && count == 1)) {
        const QString key = deviceKey(args[1]);
        Connection().request({{"op", "set"}, {"values", QJsonObject{{key, command == "bind" ? args[2] : QString()}}}});
    } else if (command == "devices" && count == 0) {
        for (const auto& item : Connection().request({{"op", "devices"}})["devices"].toArray()) {
            const QJsonObject d = item.toObject();
            printf("%-6s  %s  (%s)\n", qPrintable(d["direction"].toString()), qPrintable(d["name"].toString()),
                   qPrintable(d["description"].toString()));
        }
    } else if (command == "apps" && count == 0) {
        for (const auto& item : Connection().request({{"op", "apps"}})["apps"].toArray()) {
            const QJsonObject a = item.toObject();
            const QString strip = a["strip"].toString();
            printf("app.%d  %s  %s  %s  volume %g%s%s\n", a["id"].toInt(), qPrintable(strip.isEmpty() ? "-" : strip), qPrintable(a["app"].toString()), qPrintable(a["name"].toString()),
                   a["volume"].toDouble(), a["mute"].toBool() ? "  muted" : "",
                   a["route"].toString().isEmpty() ? "" : qPrintable("  " + a["route"].toString()));
        }
    } else if (command == "move" && count == 2) {
        bool isStream = false;
        const int id = QString(args[1]).remove(QRegularExpression("^app\\.")).toInt(&isStream);
        QJsonObject message{{"op", "app.move"}, {"strip", args[2]}};
        if (isStream) message["stream"] = id;
        else message["app"] = args[1];
        Connection().request(message);
    } else if (command == "remember" && (count == 1 || count == 2)) {
        Connection().request({{"op", "app.remember"}, {"app", args[1]}, {"strip", count == 2 ? args[2] : QString()}});
    } else if (command == "forget" && count == 1) {
        Connection().request({{"op", "app.forget"}, {"app", args[1]}});
    } else if (command == "level" && count == 3 && (args[2] == "volume" || args[2] == "mute")) {
        Connection().request({{"op", "app.set"}, {"app", args[1]}, {"levels", QJsonObject{{args[2], parseValue(args[3])}}}});
    } else if (command == "remembered" && count == 0) {
        for (const auto& item : Connection().request({{"op", "apps"}})["saved"].toArray()) {
            const QJsonObject a = item.toObject();
            printf("%s  %s  %s%s\n", qPrintable(a["app"].toString()), qPrintable(a["strip"].toString()), qPrintable(a["name"].toString()), a["running"].toBool() ? "  playing" : "");
        }
    } else if (command == "buffer" && count <= 1) {
        QJsonObject message{{"op", "buffer"}};
        if (count) message["frames"] = parseValue(args[1]);
        const QJsonObject reply = Connection().request(message), buffer = reply["buffer"].toObject();
        printf("asking for %d frames%s\n", buffer["requested"].toInt(), buffer["fixed"].toBool() ? ", set by EIGHTBUS_QUANTUM" : "");
        if (!count) printf("PipeWire uses %d\n", reply["frames"].toInt());
    } else if (command == "toggle" && count == 1) {
        Connection().request({{"op", "toggle"}, {"key", args[1]}});
    } else if (command == "scenes" && count == 0) {
        for (const auto& scene : extras(Connection().request({{"op", "extras"}}))["scenes"].toArray()) printf("%s\n", qPrintable(scene.toObject()["name"].toString()));
    } else if (command == "scene" && count == 2 && (args[1] == "save" || args[1] == "load" || args[1] == "delete")) {
        Connection().request({{"op", "scene." + args[1]}, {"name", args[2]}});
    } else if (command == "record" && count == 1 && args[1] == "stop") {
        const QJsonObject r = extras(Connection().request({{"op", "record.stop"}}))["recorder"].toObject();
        if (!r["problem"].toString().isEmpty()) die(r["problem"].toString());
        if (r["file"].toString().isEmpty()) die("nothing was recorded");
        printf("%s  %.1f s%s\n", qPrintable(r["file"].toString()), r["seconds"].toDouble(), r["lost"].toDouble() > 0 ? "  parts are missing, the disk was too slow" : "");
    } else if (command == "record" && count <= 1) {
        const QJsonObject r = extras(Connection().request({{"op", "record.start"}, {"path", count ? QDir::current().absoluteFilePath(args[1]) : QString()}}))["recorder"].toObject();
        printf("recording to %s\n", qPrintable(r["file"].toString()));
    } else if (command == "play" && count == 1) {
        if (args[1] == "stop") Connection().request({{"op", "play.stop"}});
        else Connection().request({{"op", "play.start"}, {"path", QDir::current().absoluteFilePath(args[1])}});
    } else if (command == "net" && count == 0) {
        Connection connection;
        const QJsonObject net = extras(connection.request({{"op", "extras"}}))["net"].toObject();
        const QJsonObject values = connection.request({{"op", "get"}, {"keys", QJsonArray{"net.*"}}})["values"].toObject();
        for (const char* way : {"in", "out"}) printStreams(way, net[way].toArray(), values);
    } else if ((command == "learn" || command == "unlearn") && count == 1) {
        Connection connection;
        const QString key = "midi." + args[1];
        if (command == "unlearn") {
            connection.request({{"op", "set"}, {"values", QJsonObject{{key, ""}}}});
            return 0;
        }
        connection.request({{"op", "subscribe"}, {"topics", QJsonArray{"extras", "changes"}}});
        const QJsonArray devices = connection.next(kTimeoutMs)["extras"].toObject()["midi"].toObject()["devices"].toArray();
        if (devices.isEmpty()) die("no MIDI controller found");
        printf("move a fader or push a button on your MIDI controller\n");
        connection.request({{"op", "midi.learn"}, {"key", args[1]}});
        for (bool learning = false;;) {
            const QJsonObject event = connection.next(-1);
            const QString control = event["values"].toObject()[key].toString();
            if (!control.isEmpty()) {
                printf("%s now follows %s\n", qPrintable(args[1]), qPrintable(control));
                return 0;
            }
            if (event["event"] != "extras") continue;
            const bool still = event["extras"].toObject()["midi"].toObject()["learning"] == args[1];
            if (learning && !still) die("nothing was moved");
            learning = still;
        }
    } else if (command == "hotkeys" && count == 0) {
        const QJsonObject hotkeys = extras(Connection().request({{"op", "extras"}}))["hotkeys"].toObject();
        const QString state = hotkeys["state"].toString();
        if (state == "unsupported") die("this desktop does not offer global hotkeys. Bind eightbusctl commands in its own settings instead, for example: eightbusctl toggle strip.in1.mute");
        if (state != "ready") printf("%s\n", qPrintable(state));
        const QJsonObject keys = hotkeys["keys"].toObject();
        for (auto it = keys.begin(); it != keys.end(); ++it) printf("%s  %s\n", qPrintable(it.key()), qPrintable(it->toString().isEmpty() ? QString("no key chosen") : it->toString()));
    } else if (command == "stop" && count == 0) {
        Connection().request({{"op", "stop"}});
    } else if (command == "status" && (count == 0 || (count == 1 && args[1] == "--json"))) {
        const QJsonObject status = Connection().request({{"op", "status"}})["status"].toObject();
        if (count) fputs(QJsonDocument(status).toJson().constData(), stdout);
        else printStatus(status);
    } else if (command == "monitor" && count == 0) {
        Connection connection;
        connection.request({{"op", "subscribe"}, {"topics", QJsonArray{"changes"}}});
        for (;;) {
            printValues(connection.next(-1)["values"].toObject());
            fflush(stdout);
        }
    } else {
        usage();
    }
    return 0;
}
