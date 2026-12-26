// Everything that talks to PipeWire: virtual devices, the engine node, links and device binding.
// Lives on the main thread. Only the engine callback runs on the audio thread.
#pragma once
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>

#include <QObject>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "engine/cycle_watch.hpp"
#include "engine/engine.hpp"
#include "protocol/params.hpp"

namespace eightbus {

struct Device {
    QString name;
    QString description;
    bool input;
};

// An app playing sound. Volume is on the 0-1 scale that desktop mixers show.
struct App {
    uint32_t id = 0;
    uint64_t client = 0;  // the connection it came through, by its serial number, which is never used again
    QString key;          // the same for every stream of one app, also after a restart
    QString name;
    QString icon;
    QString media;
    double volume = 1;
    bool mute = false;
    int strip = -1;  // the strip it plays into, -1 when it bypasses the mixer
    bool movable = true;
    bool playing = false;
    QString route;  // moving, connected, unconfirmed, or empty for externally managed streams
    std::optional<int> target;
    uint64_t serial = 0;
};

struct MidiMessage {
    uint8_t status, first, second;
};

class Graph : public QObject {
    Q_OBJECT
public:
    explicit Graph(Engine& engine);
    ~Graph() override;

    void start();
    // Removes our links and virtual devices, then disconnects.
    void shutdown();
    // Only removes virtual devices left behind by an earlier run. Returns how many, or -1 without PipeWire.
    static int cleanup();

    void bindStrip(int strip, const QString& nodeName);
    void bindBus(int bus, const QString& nodeName);

    // The buffer size to ask PipeWire for, in frames at 48 kHz. Takes effect at once, also while playing.
    void requestBuffer(int frames);

    int sampleRate() const { return engine_.rate(); }
    int xruns() const { return xruns_.load(std::memory_order_relaxed); }
    void monitorApps(bool enabled);
    QJsonObject takeAppPeaks();
    int quantum() const { return engine_.frames(); }
    bool connected() const { return core_ != nullptr; }
    bool stripConnected(int strip) const;
    bool busConnected(int bus) const;
    std::vector<Device> devices() const;
    std::vector<App> apps() const;
    bool hasApp(uint32_t id) const { return streams_.contains(id); }
    void setAppVolume(uint32_t id, double volume);
    void setAppMute(uint32_t id, bool mute);
    // Plays an app into a virtual strip, or with -1 wherever the desktop sends it. False if the app refuses to be moved.
    bool moveApp(uint32_t id, int strip);
    bool hasClient(uint64_t serial) const {
        return std::any_of(clients_.begin(), clients_.end(), [serial](const auto& c) { return c.second == serial; });
    }
    // Asked once for every new stream: the strip it belongs in, -1 for the desktop's choice, or nothing to leave it alone.
    using ProfileLookup = std::function<QJsonObject(const QString&)>;
    void setProfileLookup(ProfileLookup lookup) { profile_ = std::move(lookup); }
    using Home = std::function<std::optional<int>(const App&)>;
    void setHome(Home home) { home_ = std::move(home); }

    // Listens to every MIDI controller while on.
    void setMidi(bool on);
    QStringList midiDevices() const;
    bool nextMidi(MidiMessage& message) { return midi_.pop(message); }

signals:
    void devicesChanged();
    void appsChanged();

private:
    struct Node {
        QString name, description, mediaClass;
        uint64_t serial;
    };
    struct Port {
        uint32_t node;
        QString name, channel;
        bool output;
        bool midi;
    };
    struct GraphLink {
        uint32_t outNode, inNode;
    };
    using PortPair = std::pair<uint32_t, uint32_t>;  // output port, input port
    struct OwnLink;
    struct Stream;
    struct Metadata;

    void readMidi();
    static void onProcess(void* data, struct spa_io_position* position);
    static void onCoreDone(void* data, uint32_t id, int seq);
    static void onCoreError(void* data, uint32_t id, int seq, int res, const char* message);
    static void onGlobal(void* data, uint32_t id, uint32_t permissions, const char* type, uint32_t version,
                         const struct spa_dict* props);
    static void onGlobalRemove(void* data, uint32_t id);

    bool connectCore();
    void disconnectCore();
    void createEngineNode();
    void createVirtualDevices();
    void changed();
    void dropStale();
    void reconcile();
    void reconcileLinks();
    bool meterNode(uint32_t id) const;
    void reconcileStreams();
    void sendTarget(Stream& stream);
    void checkLinked(Stream& stream);
    std::optional<uint32_t> destination(int strip) const;
    std::set<uint32_t> peers(uint32_t id) const;
    void targetChanged(uint32_t id, const QString& value);
    bool isController(const Port& port) const;
    std::vector<uint32_t> portsOf(uint32_t node, bool output) const;
    std::optional<uint32_t> findNode(const QString& name) const;
    void linkCapture(std::set<PortPair>& wanted, int strip, uint32_t node) const;
    // Returns the channels that the device plays, one bit each.
    unsigned linkPlayback(std::set<PortPair>& wanted, int bus, uint32_t node) const;
    void roundtrip();

    bool meterApps_ = false;
    std::string latency_ = "256/48000";
    std::atomic<int> xruns_{0};
    CycleWatch watch_;  // audio thread only
    Engine& engine_;
    pw_main_loop* loop_ = nullptr;
    pw_context* context_ = nullptr;
    pw_core* core_ = nullptr;
    pw_registry* registry_ = nullptr;
    pw_filter* filter_ = nullptr;
    spa_hook coreHook_{}, registryHook_{};
    std::unique_ptr<QSocketNotifier> notifier_;
    QTimer reconcileTimer_, reconnectTimer_;
    int reconnectDelay_ = 0;
    int syncSeq_ = -1;
    bool listed_ = false;  // the registry has told us everything that already existed
    bool stopping_ = false;

    std::array<void*, kInputPorts> inPorts_{};
    std::array<void*, kOutputPorts> outPorts_{};
    void* midiPort_ = nullptr;
    Ring<MidiMessage, 1024> midi_;
    bool midiOn_ = false;

    std::array<QString, kPhysicalStrips> stripDevice_;
    std::array<QString, kHardwareBuses> busDevice_;

    std::map<uint32_t, Node> nodes_;
    std::map<uint32_t, Port> ports_;
    std::map<uint32_t, GraphLink> links_;
    std::map<PortPair, std::unique_ptr<OwnLink>> ownLinks_;
    std::map<PortPair, qint64> retryAt_;
    std::map<uint32_t, std::unique_ptr<Stream>> streams_;
    std::map<uint32_t, uint64_t> clients_;  // serial numbers
    std::unique_ptr<Metadata> metadata_;  // the session manager's notes on where streams should go
    ProfileLookup profile_;
    Home home_;
    std::map<QString, pw_proxy*> created_;
    std::vector<pw_proxy*> stale_;  // devices that vanished, waiting to be freed
    std::vector<std::unique_ptr<Stream>> staleStreams_;
};

}  // namespace eightbus
