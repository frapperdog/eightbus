// The window's view of the mixer. A plain client of the control socket: it never touches audio.
#pragma once
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QQmlPropertyMap>
#include <QTimer>
#include <QWindow>
#include <QVariantList>
#include <array>

#include "protocol/params.hpp"

namespace eightbus {

class Desk : public QObject {
    Q_OBJECT
    // Every mixer value, with '_' instead of '.' in its name so that QML can bind to it.
    Q_PROPERTY(QQmlPropertyMap* values READ values CONSTANT)
    Q_PROPERTY(bool restarting READ restarting NOTIFY restartingChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool audio READ audio NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY devicesChanged)
    Q_PROPERTY(QVariantMap connected READ connected NOTIFY devicesChanged)
    // The streams that play now, each with the app it belongs to, and the apps the mixer remembers.
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QVariantList savedApps READ savedApps NOTIFY appsChanged)
    // Recorder, player, network, MIDI, hotkeys and scenes, as the mixer reports them.
    Q_PROPERTY(QVariantMap extras READ extras NOTIFY extrasChanged)
    Q_PROPERTY(bool soloActive READ soloActive NOTIFY soloChanged)
    Q_PROPERTY(int meterTick READ meterTick NOTIFY metersChanged)
    Q_PROPERTY(QVariantMap preferences READ preferences NOTIFY preferencesChanged)
    Q_PROPERTY(QString systemInfo READ systemInfo CONSTANT)
    Q_PROPERTY(QVariantMap diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(bool profilesAvailable READ profilesAvailable NOTIFY runningChanged)
    Q_PROPERTY(int sampleRate READ sampleRate NOTIFY formatChanged)
    Q_PROPERTY(int quantum READ quantum NOTIFY formatChanged)
    Q_PROPERTY(int copiedStrip READ copiedStrip NOTIFY copiedChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)

public:
    explicit Desk(QObject* parent = nullptr);
    ~Desk() override;

    QQmlPropertyMap* values() { return &values_; }
    void trackWindow(QWindow* window);
    bool running() const { return greeted_; }
    bool audio() const { return audio_; }
    QVariantList outputs() const { return outputs_; }
    QVariantList inputs() const { return inputs_; }
    QVariantMap connected() const { return connected_; }
    QVariantList apps() const { return apps_; }
    QVariantList savedApps() const { return savedApps_; }
    QVariantMap extras() const { return extras_; }
    bool soloActive() const { return solo_; }
    int meterTick() const { return tick_; }
    QString problem() const { return problem_; }

    QVariantMap preferences() const { return preferences_; }
    QString systemInfo() const;
    QVariantMap diagnostics() const { return diagnostics_; }
    bool profilesAvailable() const { return profilesAvailable_; }
    Q_INVOKABLE void watchApps(bool enabled);
    Q_INVOKABLE double appPeak(const QString& serial, int) const { return appPeaks_.value(serial, -100.0); }
    Q_INVOKABLE QString themeIcon(const QString& name) const;
    int sampleRate() const { return sampleRate_; }
    int quantum() const { return quantum_; }
    int copiedStrip() const { return copied_; }
    Q_INVOKABLE bool option(const QString& key, int value);
    Q_INVOKABLE void copyProcessing(int strip);
    Q_INVOKABLE void applyProcessing(int strip, bool reset);
    Q_INVOKABLE void set(const QString& key, const QVariant& value);
    // Level in dB. Channels count from 0. Pass the tick so bindings follow it.
    Q_INVOKABLE double strip(int strip, int channel, bool afterFader, int tick) const;
    Q_INVOKABLE double bus(int bus, int channel, int tick) const;
    // {min, max, def} of a value, from the same table the mixer uses.
    Q_INVOKABLE QVariantMap limits(const QString& key) const;
    // The combined curve of six EQ bands in dB, at points spaced evenly on a 20 Hz to 20 kHz log scale.
    // The prefix is for example "strip.in1.eq." or "bus.A1.eq.FL.".
    Q_INVOKABLE QVariantList eqCurve(const QString& prefix, int points) const;
    // Asks the mixer to do something, for example run("scene.load", {name: "Late night"}).
    Q_INVOKABLE int run(const QString& op, const QVariantMap& with);
    // Takes a path or a file address, as dropped from a file manager.
    Q_INVOKABLE void play(const QString& file);
    // The newest 50 recordings: {name, path}.
    Q_INVOKABLE QVariantList recordings() const;
    Q_INVOKABLE void openRecordings();
    // This computer's own addresses on its networks.
    Q_INVOKABLE QStringList addresses() const;
    Q_INVOKABLE QVariantMap loadLayout() const;
    Q_INVOKABLE void saveLayout(const QVariantMap& layout);
    Q_INVOKABLE QStringList barColours(const QString& slotName) const;
    Q_INVOKABLE void saveBarColours(const QString& slotName, const QStringList& colours);
    Q_INVOKABLE void startMixer();
    Q_INVOKABLE void stopMixer();
    Q_INVOKABLE void restartMixer();
    bool restarting() const { return restartTimeout_.isActive(); }

signals:
    void diagnosticsChanged();
    void appReply(int id, const QString& error, int skipped, int total);
    void restartingChanged();
    void runningChanged();
    void devicesChanged();
    void appsChanged();
    void extrasChanged();
    void soloChanged();
    void metersChanged();
    void problemChanged();
    void formatChanged();
    void preferencesChanged();
    void copiedChanged();

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void updateMeters();
    void setMetersActive(bool active);
    void connectNow();
    void startDetached();
    void lostConnection();
    void read();
    void handle(const QJsonObject& message);
    void flush();
    void send(QJsonObject message);
    void applyValues(const QJsonObject& values, bool skipPending);
    void setProblem(const QString& text);
    void updateSolo();

    QPointer<QWindow> window_;
    QLocalSocket socket_;
    QTimer retry_, flush_, restartTimeout_, waitForExit_;
    struct Values final : QQmlPropertyMap {
        Values() : QQmlPropertyMap(this, nullptr) {}
    } values_;
    QJsonObject pending_;
    QVariantList outputs_, inputs_, apps_, savedApps_;
    QVariantMap connected_, extras_;
    std::array<double, kInputPorts> before_{}, after_{};
    std::array<double, kOutputPorts> bus_{};
    QVariantMap preferences_;
    QJsonObject clipboard_;
    int sampleRate_ = 0, quantum_ = 0, copied_ = -1;
    double decay_ = 20.0 / 30;
    QString problem_;
    bool metersActive_ = true, watchApps_ = false, profilesAvailable_ = false;
    QVariantMap diagnostics_;
    QHash<QString, double> appPeaks_;
    bool greeted_ = false, audio_ = false, solo_ = false;
    int lastAppRequest_ = 0;
    int self_ = -1, tick_ = 0, nextId_ = 1, helloId_ = 0, getId_ = 0;
};

}  // namespace eightbus
