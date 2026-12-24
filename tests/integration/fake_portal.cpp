// A stand-in for the desktop's shortcut portal, written from its published interface.
// Prints what it is asked. A line of input "press <id>" presses a key, "keys" says the keys were changed.
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QSocketNotifier>
#include <QTimer>
#include <iostream>
#include <string>

struct Entry {
    QString id;
    QVariantMap about;
};
QDBusArgument& operator<<(QDBusArgument& a, const Entry& e) { a.beginStructure(); a << e.id << e.about; a.endStructure(); return a; }
const QDBusArgument& operator>>(const QDBusArgument& a, Entry& e) { a.beginStructure(); a >> e.id >> e.about; a.endStructure(); return a; }

class Portal : public QDBusVirtualObject {
public:
    QString introspect(const QString&) const override { return {}; }
    bool handleMessage(const QDBusMessage& m, const QDBusConnection& bus) override {
        const auto arguments = m.arguments();
        const auto say = [](const QString& text) { std::cout << text.toStdString() << std::endl; };
        const auto respond = [&](const QVariantMap& options, const QVariantMap& results) {
            const QString path = "/org/freedesktop/portal/desktop/request/" + m.service().mid(1).replace('.', '_') + "/" + options["handle_token"].toString();
            bus.send(m.createReply(QVariant::fromValue(QDBusObjectPath(path))));
            QDBusMessage signal = QDBusMessage::createSignal(path, "org.freedesktop.portal.Request", "Response");
            signal.setArguments({0u, results});
            QTimer::singleShot(50, [bus, signal] { bus.send(signal); });
        };
        if (m.member() == "Register") {
            say("register " + arguments[0].toString());
            return bus.send(m.createReply());
        }
        if (m.member() == "CreateSession") {
            const auto options = qdbus_cast<QVariantMap>(arguments[0]);
            session_ = "/org/freedesktop/portal/desktop/session/x/" + options["session_handle_token"].toString();
            bound_ = false;
            respond(options, {{"session_handle", session_}});
            return true;
        }
        if (m.member() == "BindShortcuts") {
            if (bound_ || qvariant_cast<QDBusObjectPath>(arguments[0]).path() != session_) {
                say("bind refused");
                return bus.send(m.createErrorReply(QDBusError::InvalidArgs, "already bound"));
            }
            bound_ = true;
            entries_ = qdbus_cast<QList<Entry>>(arguments[1]);
            QString text = "bind";
            int n = 0;
            for (Entry& e : entries_) {
                text += " [" + e.id + "|" + e.about["description"].toString() + "]";
                e.about["trigger_description"] = QString("Ctrl+F%1").arg(++n);
            }
            say(text);
            respond(qdbus_cast<QVariantMap>(arguments[3]), {{"shortcuts", QVariant::fromValue(entries_)}});
            return true;
        }
        say(m.member());
        return bus.send(m.createReply());
    }
    void command(const QString& line) {
        const bool press = line.startsWith("press ");
        QDBusMessage signal = QDBusMessage::createSignal("/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", press ? "Activated" : "ShortcutsChanged");
        const auto session = QVariant::fromValue(QDBusObjectPath(session_));
        for (Entry& e : entries_) e.about["trigger_description"] = "Meta+M";
        if (press) signal.setArguments({session, line.mid(6), QVariant::fromValue<qulonglong>(1), QVariantMap()});
        else signal.setArguments({session, QVariant::fromValue(entries_)});
        QDBusConnection::sessionBus().send(signal);
    }

private:
    QString session_;
    QList<Entry> entries_;
    bool bound_ = false;
};

Q_DECLARE_METATYPE(Entry)

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<Entry>();
    qDBusRegisterMetaType<QList<Entry>>();
    Portal portal;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerVirtualObject("/org/freedesktop/portal/desktop", &portal, QDBusConnection::SubPath) || !bus.registerService("org.freedesktop.portal.Desktop")) return 1;
    std::cout << "ready" << std::endl;
    QSocketNotifier input(0, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        std::string line;
        if (!std::getline(std::cin, line)) return app.quit();
        portal.command(QString::fromStdString(line));
    });
    return app.exec();
}
