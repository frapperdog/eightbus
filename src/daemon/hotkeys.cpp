#include "daemon/hotkeys.hpp"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace eightbus {

// One entry of the portal's a(sa{sv}).
struct Shortcut {
    QString id;
    QVariantMap about;
};
QDBusArgument& operator<<(QDBusArgument& out, const Shortcut& s) {
    out.beginStructure();
    out << s.id << s.about;
    out.endStructure();
    return out;
}
const QDBusArgument& operator>>(const QDBusArgument& in, Shortcut& s) {
    in.beginStructure();
    in >> s.id >> s.about;
    in.endStructure();
    return in;
}

namespace {
const QString kService = "org.freedesktop.portal.Desktop";
const QString kPath = "/org/freedesktop/portal/desktop";
const QString kShortcuts = "org.freedesktop.portal.GlobalShortcuts";
const QString kRequest = "org.freedesktop.portal.Request";
}  // namespace

// A connection of our own, because the portal wants to learn our name before it hears anything else from us.
Hotkeys::Hotkeys(QObject* parent) : QObject(parent), bus_(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "eightbus-hotkeys")) {
    qDBusRegisterMetaType<Shortcut>();
    qDBusRegisterMetaType<QList<Shortcut>>();
    // Ticking several actions in a row asks the desktop once.
    settle_.setSingleShot(true);
    settle_.setInterval(600);
    connect(&settle_, &QTimer::timeout, this, &Hotkeys::begin);
    if (!bus_.isConnected()) return;
    watcher_.setConnection(bus_);
    watcher_.addWatchedService(kService);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString&, const QString&, const QString& owner) {
        registered_ = false;
        session_.clear();
        request_.clear();
        bound_.clear();
        if (actions_.isEmpty()) return;
        set(Waiting);
        if (!owner.isEmpty()) settle_.start();
    });
    bus_.connect(kService, kPath, kShortcuts, "Activated", this, SLOT(onActivated(QDBusMessage)));
    bus_.connect(kService, kPath, kShortcuts, "ShortcutsChanged", this, SLOT(onKeysChanged(QDBusMessage)));
}

void Hotkeys::set(State state) {
    state_ = state;
    emit changed();
}

void Hotkeys::setActions(const QMap<QString, QString>& actions, bool asked) {
    if (actions == actions_) return;
    actions_ = actions;
    asked_ |= asked;
    settle_.start();
}

void Hotkeys::end() {
    if (!session_.isEmpty()) bus_.asyncCall(QDBusMessage::createMethodCall(kService, session_, "org.freedesktop.portal.Session", "Close"));
    session_.clear();
    request_.clear();
    bound_.clear();
    keys_.clear();
}

void Hotkeys::begin() {
    if (actions_ == bound_ && state_ == Ready) return;
    // A session takes its list of shortcuts once, so a changed list needs a new session.
    end();
    if (actions_.isEmpty()) return set(Off);
    if (!bus_.isConnected()) return set(Unsupported);
    // At login the portal must not be started before the desktop is ready for it. Then we wait for it to appear.
    if (!asked_ && !bus_.interface()->isServiceRegistered(kService)) return set(Waiting);
    set(Asking);
    if (registered_) return createSession();
    // Older portals do not know this call. They recognise most programs by themselves.
    call("org.freedesktop.host.portal.Registry", "Register", {QString("eightbus"), QVariantMap()}, &Hotkeys::registered);
}

void Hotkeys::call(const QString& interface, const QString& method, const QVariantList& arguments, void (Hotkeys::*done)(bool)) {
    QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, interface, method);
    message.setArguments(arguments);
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, done](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        (this->*done)(!w->isError());
    });
}

void Hotkeys::registered(bool) {
    registered_ = true;
    createSession();
}

// The answer arrives as a signal on an object whose path we choose beforehand.
QString Hotkeys::expectReply(const char* slot) {
    const QString token = QString("eightbus%1").arg(++count_);
    request_ = kPath + "/request/" + bus_.baseService().mid(1).replace('.', '_') + "/" + token;
    bus_.connect(kService, request_, kRequest, "Response", this, slot);
    return token;
}

void Hotkeys::createSession() {
    const QString token = expectReply(SLOT(onCreated(QDBusMessage)));
    call(kShortcuts, "CreateSession", {QVariantMap{{"handle_token", token}, {"session_handle_token", token}}}, &Hotkeys::sent);
}

void Hotkeys::sent(bool worked) {
    if (!worked) set(Unsupported);
}

void Hotkeys::onCreated(const QDBusMessage& message) {
    if (message.path() != request_) return;
    const auto arguments = message.arguments();
    if (arguments.value(0).toUInt() != 0) return set(Unsupported);
    session_ = qdbus_cast<QVariantMap>(arguments.value(1)).value("session_handle").toString();
    bind();
}

void Hotkeys::bind() {
    QList<Shortcut> list;
    for (auto it = actions_.begin(); it != actions_.end(); ++it) list.append({it.key(), {{"description", it.value()}}});
    bound_ = actions_;
    const QString token = expectReply(SLOT(onBound(QDBusMessage)));
    call(kShortcuts, "BindShortcuts", {QVariant::fromValue(QDBusObjectPath(session_)), QVariant::fromValue(list), QString(), QVariantMap{{"handle_token", token}}}, &Hotkeys::sent);
}

void Hotkeys::onBound(const QDBusMessage& message) {
    if (message.path() != request_) return;
    asked_ = false;
    const auto arguments = message.arguments();
    readKeys(qdbus_cast<QVariantMap>(arguments.value(1)).value("shortcuts"));
    set(arguments.value(0).toUInt() == 0 ? Ready : Refused);
}

void Hotkeys::readKeys(const QVariant& shortcuts) {
    keys_.clear();
    for (const Shortcut& s : qdbus_cast<QList<Shortcut>>(shortcuts))
        if (actions_.contains(s.id)) keys_[s.id] = s.about.value("trigger_description").toString();
}

void Hotkeys::onKeysChanged(const QDBusMessage& message) {
    const auto arguments = message.arguments();
    if (session_.isEmpty() || qvariant_cast<QDBusObjectPath>(arguments.value(0)).path() != session_) return;
    readKeys(arguments.value(1));
    emit changed();
}

void Hotkeys::onActivated(const QDBusMessage& message) {
    const auto arguments = message.arguments();
    if (session_.isEmpty() || qvariant_cast<QDBusObjectPath>(arguments.value(0)).path() != session_) return;
    const QString id = arguments.value(1).toString();
    if (actions_.contains(id)) emit pressed(id);
}

void Hotkeys::configure() {
    if (state_ == Ready || state_ == Refused) {
        QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kShortcuts, "ConfigureShortcuts");
        message.setArguments({QVariant::fromValue(QDBusObjectPath(session_)), QString(), QVariantMap()});
        bus_.asyncCall(message);
    } else if (!actions_.isEmpty()) {
        asked_ = true;
        settle_.start(0);
    }
}

}  // namespace eightbus
