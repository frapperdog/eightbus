// Global hotkeys through the desktop's own portal. The desktop lets the person choose the keys.
#pragma once
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

namespace eightbus {

class Hotkeys : public QObject {
    Q_OBJECT
public:
    enum State { Off, Waiting, Asking, Ready, Refused, Unsupported };
    explicit Hotkeys(QObject* parent = nullptr);

    // Maps an action's id to the words the desktop shows for it.
    // 'asked' is true when a person is waiting for this, and not when the mixer has just started.
    void setActions(const QMap<QString, QString>& actions, bool asked);
    // Opens the desktop's own settings for these keys, where it can.
    void configure();
    State state() const { return state_; }
    // The keys that belong to each action, in the desktop's words.
    const QMap<QString, QString>& keys() const { return keys_; }

signals:
    void pressed(const QString& id);
    void changed();

private slots:
    void onCreated(const QDBusMessage& message);
    void onBound(const QDBusMessage& message);
    void onActivated(const QDBusMessage& message);
    void onKeysChanged(const QDBusMessage& message);

private:
    void begin();
    void createSession();
    void bind();
    void end();
    void set(State state);
    void readKeys(const QVariant& shortcuts);
    QString expectReply(const char* slot);
    void call(const QString& interface, const QString& method, const QVariantList& arguments, void (Hotkeys::*done)(bool worked));
    void registered(bool worked);
    void sent(bool worked);

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer settle_;
    QMap<QString, QString> actions_, bound_, keys_;
    QString session_, request_;
    State state_ = Off;
    bool registered_ = false, asked_ = false;
    int count_ = 0;
};

}  // namespace eightbus
