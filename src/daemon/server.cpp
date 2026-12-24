#include "daemon/server.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

namespace eightbus {
namespace {
constexpr qint64 kMaxLine = 64 * 1024;
constexpr qint64 kMaxBacklog = 1024 * 1024;

QJsonObject extrasEvent(const QJsonObject& now) { return {{"event", "extras"}, {"extras", now}}; }
}  // namespace

Server::Server(Console& console, Graph& graph, Extras& extras, Assignments& assignments, Meters& meters)
    : console_(console), graph_(graph), extras_(extras), assignments_(assignments), meters_(meters) {
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server_, &QLocalServer::newConnection, this, &Server::accept);
    connect(&console_, &Console::valuesChanged, this, [this](int revision, int origin, const QJsonObject& values) {
        broadcast(&Client::changes, {{"event", "changed"}, {"rev", revision}, {"origin", origin}, {"values", values}});
    });
    connect(&graph_, &Graph::devicesChanged, this, [this] {
        const QJsonObject now = devicesEvent();
        if (now != lastDevices_) broadcast(&Client::devices, now);
        lastDevices_ = now;
    });
    const auto tellApps = [this] {
        const QJsonObject now = appsEvent();
        if (now != lastApps_) broadcast(&Client::apps, now);
        lastApps_ = now;
    };
    connect(&graph_, &Graph::appsChanged, this, tellApps);
    connect(&assignments_, &Assignments::changed, this, tellApps);
    connect(&extras_, &Extras::changed, this, [this](const QJsonObject& now) { broadcast(&Client::extras, extrasEvent(now)); });
    meterTimer_.setInterval(33);
    meterTimer_.setTimerType(Qt::PreciseTimer);
    connect(&meterTimer_, &QTimer::timeout, this, &Server::sendMeters);
}

QJsonObject Server::devicesEvent() const {
    const QJsonObject status = console_.status();
    return {{"event", "devices"}, {"pipewire", status["pipewire"]}, {"devices", deviceList()}, {"strips", status["strips"]}, {"buses", status["buses"]}};
}

// Sockets still open report a disconnect while they are destroyed, when clients_ is already gone.
Server::~Server() {
    for (const auto& [socket, client] : clients_) socket->disconnect(this);
}

QJsonObject Server::appsEvent() const { return {{"event", "apps"}, {"apps", appList()}, {"saved", assignments_.saved()}}; }

void Server::sendMeters() {
    bool wanted = false;
    for (const auto& [socket, client] : clients_) wanted |= client.meters;
    if (!wanted) return meterTimer_.stop();
    const auto decibels = [](auto& peaks) {
        QJsonArray list;
        for (auto& slot : peaks) list.append(std::round(200 * std::log10(std::max<double>(Meters::take(slot), 1e-5))) / 10);
        return list;
    };
    const QByteArray line = QJsonDocument(QJsonObject{{"event", "meters"}, {"rate", graph_.sampleRate()}, {"frames", graph_.quantum()}, {"before", decibels(meters_.before)},
        {"after", decibels(meters_.after)}, {"bus", decibels(meters_.bus)}}).toJson(QJsonDocument::Compact) + '\n';
    // A client that has not read the last few updates skips this one.
    for (const auto& [socket, client] : clients_)
        if (client.meters && socket->bytesToWrite() < 16 * 1024) socket->write(line);
}

bool Server::listen(const QString& path) {
    // The caller holds the instance lock, so a socket file that exists is a leftover.
    QLocalServer::removeServer(path);
    return server_.listen(path);
}

void Server::accept() {
    while (QLocalSocket* socket = server_.nextPendingConnection()) {
        clients_[socket] = Client{nextId_++};
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { read(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            clients_.erase(socket);
            socket->deleteLater();
        });
        read(socket);
    }
}

void Server::read(QLocalSocket* socket) {
    while (clients_.contains(socket) && socket->canReadLine()) {
        const QByteArray line = socket->readLine();
        if (line.size() > kMaxLine) return socket->abort();
        handle(socket, line);
    }
    if (clients_.contains(socket) && socket->bytesAvailable() > kMaxLine) socket->abort();
}

void Server::handle(QLocalSocket* socket, const QByteArray& line) {
    Client& client = clients_.at(socket);
    const auto doc = QJsonDocument::fromJson(line);
    const QJsonObject request = doc.object();
    QJsonObject reply{{"id", request["id"]}, {"ok", true}};
    const auto fail = [&](QJsonObject error) {
        reply["ok"] = false;
        reply["error"] = error;
        send(socket, reply);
    };
    if (!doc.isObject()) return fail({{"code", "bad_json"}});

    const QString op = request["op"].toString();
    if (op == "hello") {
        if (request["protocol"].toInt() != kProtocol)
            return fail({{"code", "unsupported_protocol"}, {"supported", QJsonArray{kProtocol}}});
        client.greeted = true;
        reply["protocol"] = kProtocol;
        reply["server"] = EIGHTBUS_VERSION;
        reply["client"] = client.id;
        return send(socket, reply);
    }
    if (!client.greeted) return fail({{"code", "hello_first"}});

    if (op == "set") {
        if (!request["values"].isObject()) return fail({{"code", "wrong_type"}, {"key", "values"}});
        const QJsonObject error = console_.set(request["values"].toObject(), client.id);
        if (!error.isEmpty()) return fail(error);
        reply["rev"] = console_.revision();
    } else if (op == "get") {
        QStringList patterns;
        for (const auto& key : request["keys"].toArray()) patterns << key.toString();
        reply["values"] = console_.get(patterns);
        reply["rev"] = console_.revision();
    } else if (op == "status") {
        reply["status"] = console_.status();
    } else if (op == "devices") {
        reply["devices"] = deviceList();
    } else if (op == "apps") {
        reply["apps"] = appList();
        reply["saved"] = assignments_.saved();
    } else if (op == "app.move" || op == "app.remember" || op == "app.forget") {
        const QString app = request["app"].toString(), strip = request["strip"].toString();
        if (op == "app.move" && request.contains("stream") && request.contains("serial")) {
            const auto apps = graph_.apps();
            const auto id = static_cast<uint32_t>(request["stream"].toInt());
            const auto serial = request["serial"].toString();
            if (std::none_of(apps.begin(), apps.end(), [&](const App& a) {
                    return a.id == id && QString::number(a.serial) == serial;
                })) return fail({{"code", "unknown_app"}});
        }
        const QJsonObject error = op == "app.remember" ? assignments_.remember(app, strip) : op == "app.forget" ? assignments_.forget(app)
            : request.contains("stream") ? assignments_.moveStream(static_cast<uint32_t>(request["stream"].toInt()), strip) : assignments_.moveApp(app, strip);
        if (!error.isEmpty()) return fail(error);
        if (!request.contains("stream") && (op == "app.move" || (op == "app.remember" && !strip.isEmpty()))) {
            int total = 0, skipped = 0;
            for (const App& a : graph_.apps()) {
                if (a.key != app) continue;
                ++total;
                if (!a.movable) ++skipped;
            }
            reply["streams"] = total;
            reply["skipped"] = skipped;
        }
    } else if (op == "toggle") {
        if (const QJsonObject error = console_.toggle(request["key"].toString(), 0); !error.isEmpty()) return fail(error);
        reply["rev"] = console_.revision();
    } else if (op.startsWith("scene.")) {
        const QString name = request["name"].toString();
        const QJsonObject error = op == "scene.save" ? console_.saveScene(name) : op == "scene.load" ? console_.loadScene(name)
            : op == "scene.delete" ? console_.deleteScene(name) : QJsonObject{{"code", "unknown_op"}};
        if (!error.isEmpty()) return fail(error);
    } else if (op == "extras") {
        reply["extras"] = extras_.now();
    } else if (op == "record.start" || op == "play.start") {
        const QString path = request["path"].toString();
        if (const QJsonObject error = op == "record.start" ? extras_.record(path) : extras_.play(path); !error.isEmpty()) return fail(error);
        reply["extras"] = extras_.now();
    } else if (op == "record.stop") {
        extras_.stopRecording();
        reply["extras"] = extras_.now();
    } else if (op == "play.stop") {
        extras_.stopPlaying();
    } else if (op == "midi.learn") {
        // An empty key gives up.
        if (const QJsonObject error = extras_.learn(request["key"].toString()); !error.isEmpty()) return fail(error);
    } else if (op == "hotkeys.configure") {
        extras_.configureHotkeys();
    } else if (op == "stop") {
        send(socket, reply);
        socket->flush();
        emit stopRequested();
        return;
    } else if (op == "subscribe") {
        const bool enabled = request["enabled"].toBool(true);
        for (const auto& topic : request["topics"].toArray()) {
            if (topic == "changes") client.changes = enabled;
            else if (topic == "devices") client.devices = enabled;
            else if (topic == "apps") client.apps = enabled;
            else if (topic == "meters") client.meters = enabled;
            else if (topic == "extras") client.extras = enabled;
            else return fail({{"code", "unknown_topic"}, {"topic", topic}});
        }
        if (client.meters && !meterTimer_.isActive()) meterTimer_.start();
        if (request["topics"].toArray() == QJsonArray{"meters"}) return send(socket, reply);
        // The current picture follows the reply, so a client never has to ask twice.
        send(socket, reply);
        if (client.devices) send(socket, devicesEvent());
        if (client.apps) send(socket, appsEvent());
        if (client.extras) send(socket, extrasEvent(extras_.now()));
        return;
    } else {
        return fail({{"code", "unknown_op"}});
    }
    send(socket, reply);
}

void Server::send(QLocalSocket* socket, const QJsonObject& message) {
    socket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

void Server::broadcast(bool Client::*topic, const QJsonObject& message) {
    std::vector<QLocalSocket*> stuck;
    for (auto& [socket, client] : clients_) {
        if (!(client.*topic)) continue;
        send(socket, message);
        if (socket->bytesToWrite() > kMaxBacklog) stuck.push_back(socket);
    }
    for (QLocalSocket* socket : stuck) socket->abort();
}

QJsonArray Server::appList() const {
    QJsonArray list;
    for (const App& a : graph_.apps())
        list.append(QJsonObject{{"id", static_cast<int>(a.id)}, {"serial", QString::number(a.serial)},
                                {"route", a.route}, {"target", a.target ? Assignments::placeToText(*a.target) : QString()},
                                {"app", a.key}, {"name", a.name}, {"icon", a.icon}, {"movable", a.movable}, {"playing", a.playing}, {"media", a.media}, {"volume", std::round(a.volume * 1000) / 10},
                                {"mute", a.mute}, {"strip", a.strip < 0 ? QString() : QString::fromLatin1(kStripNames[a.strip].data())}});
    return list;
}

QJsonArray Server::deviceList() const {
    QJsonArray list;
    for (const Device& d : graph_.devices())
        list.append(QJsonObject{{"name", d.name}, {"description", d.description}, {"direction", d.input ? "input" : "output"}});
    return list;
}

}  // namespace eightbus
