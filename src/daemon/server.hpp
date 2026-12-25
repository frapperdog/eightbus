// The control socket: one JSON object per line. See docs/architecture.md, section 6.
#pragma once
#include <QJsonArray>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <map>

#include "daemon/assignments.hpp"
#include "daemon/buffer.hpp"
#include "daemon/console.hpp"
#include "daemon/extras.hpp"

namespace eightbus {

inline constexpr int kProtocol = 1;

class Server : public QObject {
    Q_OBJECT
public:
    Server(Console& console, Graph& graph, Extras& extras, Assignments& assignments, BufferRequest& buffer, Meters& meters);
    ~Server() override;
    bool listen(const QString& path);
    QString errorString() const { return server_.errorString(); }

signals:
    void stopRequested();

private:
    struct Client {
        int id;
        bool greeted = false;
        bool changes = false;
        bool devices = false;
        bool apps = false;
        bool meters = false, peaks = false;
        bool extras = false;
    };
    void accept();
    void read(QLocalSocket* socket);
    void handle(QLocalSocket* socket, const QByteArray& line);
    void send(QLocalSocket* socket, const QJsonObject& message);
    void broadcast(bool Client::*topic, const QJsonObject& message);
    QJsonArray deviceList() const;
    QJsonArray appList() const;
    QJsonObject devicesEvent() const;
    QJsonObject appsEvent() const;
    void sendMeters();

    Console& console_;
    Graph& graph_;
    Extras& extras_;
    Assignments& assignments_;
    BufferRequest& buffer_;
    Meters& meters_;
    void syncTaps();
    QElapsedTimer cpuClock_;
    qint64 lastCpu_ = -1;
    QTimer meterTimer_;
    QLocalServer server_;
    std::map<QLocalSocket*, Client> clients_;
    int nextId_ = 1;
    QJsonObject lastDevices_, lastApps_;
};

}  // namespace eightbus
