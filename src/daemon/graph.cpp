#include "daemon/graph.hpp"

#include <pipewire/extensions/metadata.h>
#include <spa/control/control.h>
#include <spa/param/audio/raw.h>
#include <spa/param/props.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/pod/parser.h>

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include "daemon/routing.hpp"
#include <QDebug>
#include <algorithm>
#include <cerrno>
#include <ctime>
#include <cmath>
#include <cstring>

#include "daemon/identity.hpp"
#include "engine/rt_guard.hpp"

namespace eightbus {
namespace {

constexpr const char* kMidiPort = "midi_in";

constexpr int kRetryMs = 2000;
// The session manager puts a new stream back where it was last time. For this long, our own choice wins.
constexpr int kSettleMs = 2000;
// How long after moving a stream to check that it was connected, and how often to ask again.
constexpr int kLinkCheckMs = 300;
constexpr int kLinkChecks = 5;
constexpr const char* kTargetKey = "target.object";

struct VirtualDevice {
    QString name;
    QString description;
    bool sink;
    int index;  // strip for sinks, bus for sources
};

const std::vector<VirtualDevice>& virtualDevices() {
    static const auto list = [] {
        std::vector<VirtualDevice> all;
        for (int i = 0; i < kVirtualStrips; ++i)
            all.push_back({QString("eightbus.sink.v%1").arg(i + 1), QString("Eightbus V%1").arg(i + 1), true, kPhysicalStrips + i});
        for (int i = 0; i < kVirtualBuses; ++i)
            all.push_back({QString("eightbus.source.b%1").arg(i + 1), QString("Eightbus B%1").arg(i + 1), false, kHardwareBuses + i});
        return all;
    }();
    return list;
}

bool isOurs(const QString& name) { return name.startsWith("eightbus."); }

QString prop(const spa_dict* props, const char* key) {
    const char* value = props ? spa_dict_lookup(props, key) : nullptr;
    return value ? QString::fromUtf8(value) : QString();
}

QString latin(std::string_view text) { return QString::fromLatin1(text.data(), static_cast<int>(text.size())); }
// What the session manager is told: a device by name, or -1 for the desktop's own choice.
QString targetFor(int strip) { return strip < 0 ? QString("-1") : QString("eightbus.sink.v%1").arg(strip - kPhysicalStrips + 1); }
QString engineInput(int strip, int channel) { return "in_" + latin(kStripNames[strip]) + "_" + latin(kChannelNames[channel]); }
QString engineOutput(int bus, int channel) { return "out_" + latin(kBusNames[bus]) + "_" + latin(kChannelNames[channel]); }

}  // namespace

// One link that we asked PipeWire to create.
struct Graph::OwnLink {
    Graph* graph;
    PortPair ports;
    pw_proxy* proxy;
    spa_hook hook{};

    OwnLink(Graph* owner, PortPair pair, pw_proxy* p) : graph(owner), ports(pair), proxy(p) {
        static const pw_proxy_events events = [] {
            pw_proxy_events e{};
            e.version = PW_VERSION_PROXY_EVENTS;
            e.removed = [](void* data) { static_cast<OwnLink*>(data)->lost(); };
            e.error = [](void* data, int, int, const char*) { static_cast<OwnLink*>(data)->lost(); };
            return e;
        }();
        pw_proxy_add_listener(proxy, &hook, &events, this);
    }
    ~OwnLink() {
        spa_hook_remove(&hook);
        pw_proxy_destroy(proxy);
    }
    void lost() {
        // Someone removed it or it failed. Try again shortly rather than in a tight loop.
        graph->retryAt_[ports] = QDateTime::currentMSecsSinceEpoch() + kRetryMs;
        Graph* g = graph;
        const PortPair pair = ports;
        QMetaObject::invokeMethod(g, [g, pair] { g->ownLinks_.erase(pair); g->changed(); }, Qt::QueuedConnection);
        QTimer::singleShot(kRetryMs + 50, g, [g] { g->changed(); });
    }
};

// A separate, input-only filter for a visible playback stream. No audio leaves this
// node. Ports are fixed before connecting and only the atomic peak crosses threads.
namespace {
struct PeakTap {
    pw_filter* filter = nullptr;
    spa_hook hook{};
    std::array<void*, kBusChannels> inputs{};
    std::atomic<float> peak{0};
    QString name;
    PeakTap(pw_core* core, uint64_t serial, int channels) : name("eightbus.peak." + QString::number(serial)) {
        const auto n = name.toUtf8();
        filter = pw_filter_new(core, n.constData(), pw_properties_new(
            PW_KEY_NODE_NAME, n.constData(), PW_KEY_NODE_DESCRIPTION, "Eightbus peak meter",
            PW_KEY_NODE_AUTOCONNECT, "false", PW_KEY_NODE_PASSIVE, "true", PW_KEY_NODE_VIRTUAL, "true",
            PW_KEY_MEDIA_CLASS, "Audio/Filter", nullptr));
        if (!filter) return;
        static const pw_filter_events events = [] {
            pw_filter_events e{};
            e.version = PW_VERSION_FILTER_EVENTS;
            e.process = [](void* data, spa_io_position* pos) {
                if (!pos) return;
                const RtScope scope;
                auto& tap = *static_cast<PeakTap*>(data);
                const uint32_t frames = pos->clock.duration;
                float high = 0;
                for (auto* port : tap.inputs) {
                    if (!port) continue;
                    auto* samples = static_cast<const float*>(pw_filter_get_dsp_buffer(port, frames));
                    if (samples)
                        for (uint32_t i = 0; i < frames; ++i) high = std::max(high, std::abs(samples[i]));
                }
                Meters::raise(tap.peak, high);
            };
            return e;
        }();
        pw_filter_add_listener(filter, &hook, &events, this);
        for (int i = 0; i < std::min(channels, kBusChannels); ++i)
            inputs[i] = pw_filter_add_port(filter, PW_DIRECTION_INPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(void*),
                pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME,
                                  qPrintable(QString("peak_%1").arg(i)), PW_KEY_PORT_PASSIVE, "true", nullptr), nullptr, 0);
        if (pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) {
            pw_filter_destroy(filter);
            filter = nullptr;
        }
    }
    ~PeakTap() { if (filter) pw_filter_destroy(filter); }
};
}  // namespace

// One app's playback stream, watched for its name, volume and mute.
struct Graph::Stream {
    Graph* graph;
    pw_proxy* proxy;
    spa_hook hook{};
    App app;
    std::optional<int> wanted;   // where we sent it
    std::unique_ptr<PeakTap> tap;
    QTimer verify;
    int checks = 0;
    bool repair = false;
    bool met = false, muteApplied = false, volumeApplied = false;
    qint64 since = QDateTime::currentMSecsSinceEpoch();
    std::vector<float> balance;  // per channel, 1 for the loudest. Kept at zero volume too.

    Stream(Graph* owner, uint32_t id, pw_proxy* p) : graph(owner), proxy(p) {
        app.id = id;
        app.serial = graph->nodes_.at(id).serial;
        verify.setSingleShot(true);
        QObject::connect(&verify, &QTimer::timeout, &verify, [this] { graph->checkLinked(*this); });
        static const pw_node_events events = [] {
            pw_node_events e{};
            e.version = PW_VERSION_NODE_EVENTS;
            e.info = [](void* data, const pw_node_info* info) {
                // Updates about anything else arrive with an empty property list.
                auto* self = static_cast<Stream*>(data);
                if (info->change_mask & PW_NODE_CHANGE_MASK_STATE) self->app.playing = info->state == PW_NODE_STATE_RUNNING;
                if (info->change_mask & PW_NODE_CHANGE_MASK_PROPS) self->onInfo(info->props);
                else if (info->change_mask & PW_NODE_CHANGE_MASK_STATE) emit self->graph->appsChanged();
            };
            e.param = [](void* data, int, uint32_t param, uint32_t, uint32_t, const spa_pod* pod) {
                if (param == SPA_PARAM_Props && pod) static_cast<Stream*>(data)->onProps(pod);
            };
            return e;
        }();
        pw_node_add_listener(node(), &hook, &events, this);
        uint32_t ids[] = {SPA_PARAM_Props};
        pw_node_subscribe_params(node(), ids, 1);
    }
    ~Stream() {
        spa_hook_remove(&hook);
        pw_proxy_destroy(proxy);
    }
    pw_node* node() const { return reinterpret_cast<pw_node*>(proxy); }

    void onInfo(const spa_dict* props) {
        app.media = prop(props, PW_KEY_MEDIA_NAME);
        if (!met) {
            met = true;
            QMap<QString, QString> all;
            const spa_dict_item* item;
            spa_dict_for_each(item, props) all[QString::fromUtf8(item->key)] = QString::fromUtf8(item->value);
            const AppIdentity who = identify(all);
            app.key = who.key;
            app.name = who.name;
            app.icon = who.icon;
            if (const auto client = graph->clients_.find(all[PW_KEY_CLIENT_ID].toUInt()); client != graph->clients_.end()) app.client = client->second;
            app.movable = all["node.dont-move"] != "true" && all[PW_KEY_NODE_DONT_RECONNECT] != "true";
            if (app.movable && graph->home_) wanted = graph->home_(app);
            if (wanted) graph->sendTarget(*this);
            restoreLevels();
        }
        emit graph->appsChanged();
    }
    void restoreLevels() {
        if (!met || (muteApplied && volumeApplied) || !graph->profile_) return;
        const auto p = graph->profile_(app.key);
        if (!muteApplied && p["mute"].toBool()) setMute(true);
        if (!volumeApplied && !balance.empty()) {
            volumeApplied = true;
            if (p.contains("volume")) setVolume(p["volume"].toDouble() / 100);
        }
        if (!muteApplied && p.contains("mute") && !p["mute"].toBool()) setMute(false);
        muteApplied = true;
    }
    void onProps(const spa_pod* pod) {
        if (const spa_pod_prop* p = spa_pod_find_prop(pod, nullptr, SPA_PROP_mute)) spa_pod_get_bool(&p->value, &app.mute);
        if (const spa_pod_prop* p = spa_pod_find_prop(pod, nullptr, SPA_PROP_channelVolumes)) {
            float values[SPA_AUDIO_MAX_CHANNELS];
            const uint32_t n = spa_pod_copy_array(&p->value, SPA_TYPE_Float, values, SPA_AUDIO_MAX_CHANNELS);
            const float loudest = n ? *std::max_element(values, values + n) : 0;
            if (balance.size() != n) balance.assign(n, 1);
            if (loudest > 0)
                for (uint32_t i = 0; i < n; ++i) balance[i] = values[i] / loudest;
            // Desktop sliders show the cube root of the linear volume.
            app.volume = std::cbrt(loudest);
            restoreLevels();
        }
        emit graph->appsChanged();
    }
    template <typename Write>
    void send(Write write) {
        uint8_t buffer[1024];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
        spa_pod_frame object;
        spa_pod_builder_push_object(&b, &object, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
        write(&b);
        pw_node_set_param(node(), SPA_PARAM_Props, 0, static_cast<const spa_pod*>(spa_pod_builder_pop(&b, &object)));
    }
    void setMute(bool on) {
        send([on](spa_pod_builder* b) {
            spa_pod_builder_prop(b, SPA_PROP_mute, 0);
            spa_pod_builder_bool(b, on);
        });
    }
    void setVolume(double volume) {
        if (balance.empty()) return;
        std::vector<float> channels = balance;
        for (float& c : channels) c *= static_cast<float>(volume * volume * volume);
        send([&channels](spa_pod_builder* b) {
            spa_pod_builder_prop(b, SPA_PROP_channelVolumes, 0);
            spa_pod_builder_array(b, sizeof(float), SPA_TYPE_Float, static_cast<uint32_t>(channels.size()), channels.data());
        });
    }
};

struct Graph::Metadata {
    Graph* graph;
    uint32_t id;
    pw_proxy* proxy;
    spa_hook hook{};

    QString defaultSink;
    Metadata(Graph* owner, uint32_t global, pw_proxy* p) : graph(owner), id(global), proxy(p) {
        static const pw_metadata_events events = [] {
            pw_metadata_events e{};
            e.version = PW_VERSION_METADATA_EVENTS;
            e.property = [](void* data, uint32_t subject, const char* key, const char*, const char* value) {
                auto* meta = static_cast<Metadata*>(data);
                if (key && !std::strcmp(key, kTargetKey)) meta->graph->targetChanged(subject, QString::fromUtf8(value));
                if (subject == 0 && key && !std::strcmp(key, "default.audio.sink")) {
                    meta->defaultSink = QJsonDocument::fromJson(value ? value : "").object()["name"].toString();
                    meta->graph->changed();
                }
                return 0;
            };
            return e;
        }();
        pw_metadata_add_listener(reinterpret_cast<pw_metadata*>(proxy), &hook, &events, this);
    }
    ~Metadata() {
        spa_hook_remove(&hook);
        pw_proxy_destroy(proxy);
    }
};

Graph::Graph(Engine& engine) : engine_(engine) {
    pw_init(nullptr, nullptr);
    loop_ = pw_main_loop_new(nullptr);
    pw_loop* loop = pw_main_loop_get_loop(loop_);
    pw_loop_enter(loop);
    // PipeWire's control loop is driven from Qt's, so all control code shares one thread.
    notifier_ = std::make_unique<QSocketNotifier>(pw_loop_get_fd(loop), QSocketNotifier::Read);
    connect(notifier_.get(), &QSocketNotifier::activated, this, [loop] { pw_loop_iterate(loop, 0); });

    reconcileTimer_.setSingleShot(true);
    reconcileTimer_.setInterval(10);
    connect(&reconcileTimer_, &QTimer::timeout, this, &Graph::reconcile);
    reconnectTimer_.setSingleShot(true);
    connect(&reconnectTimer_, &QTimer::timeout, this, &Graph::start);
}

Graph::~Graph() {
    stopping_ = true;
    disconnectCore();
    notifier_.reset();
    pw_loop_leave(pw_main_loop_get_loop(loop_));
    pw_main_loop_destroy(loop_);
}

void Graph::start() {
    if (stopping_ || core_) return;
    if (connectCore()) {
        reconnectDelay_ = 0;
        return;
    }
    reconnectDelay_ = std::clamp(reconnectDelay_ * 2, 250, 5000);
    reconnectTimer_.start(reconnectDelay_);
}

bool Graph::connectCore() {
    context_ = pw_context_new(pw_main_loop_get_loop(loop_), nullptr, 0);
    if (!context_) return false;
    core_ = pw_context_connect(context_, nullptr, 0);
    if (!core_) {
        pw_context_destroy(context_);
        context_ = nullptr;
        return false;
    }
    static const pw_core_events coreEvents = [] {
        pw_core_events e{};
        e.version = PW_VERSION_CORE_EVENTS;
        e.done = &Graph::onCoreDone;
        e.error = &Graph::onCoreError;
        return e;
    }();
    static const pw_registry_events registryEvents = [] {
        pw_registry_events e{};
        e.version = PW_VERSION_REGISTRY_EVENTS;
        e.global = &Graph::onGlobal;
        e.global_remove = &Graph::onGlobalRemove;
        return e;
    }();
    pw_core_add_listener(core_, &coreHook_, &coreEvents, this);
    registry_ = pw_core_get_registry(core_, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(registry_, &registryHook_, &registryEvents, this);
    createEngineNode();
    syncSeq_ = pw_core_sync(core_, PW_ID_CORE, 0);
    return true;
}

void Graph::disconnectCore() {
    ownLinks_.clear();
    metadata_.reset();
    streams_.clear();
    clients_.clear();
    if (filter_) pw_filter_destroy(filter_);
    filter_ = nullptr;
    dropStale();
    for (auto& [name, proxy] : created_) pw_proxy_destroy(proxy);
    created_.clear();
    if (registry_) {
        spa_hook_remove(&registryHook_);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry_));
        registry_ = nullptr;
    }
    if (core_) {
        spa_hook_remove(&coreHook_);
        pw_core_disconnect(core_);
        core_ = nullptr;
    }
    if (context_) pw_context_destroy(context_);
    context_ = nullptr;
    nodes_.clear();
    ports_.clear();
    links_.clear();
    retryAt_.clear();
    listed_ = false;
}

void Graph::createEngineNode() {
    static const pw_filter_events events = [] {
        pw_filter_events e{};
        e.version = PW_VERSION_FILTER_EVENTS;
        e.process = &Graph::onProcess;
        return e;
    }();
    static spa_hook hook;
    hook = {};
    filter_ = pw_filter_new(core_, "eightbus.engine",
                            pw_properties_new(PW_KEY_NODE_NAME, "eightbus.engine", PW_KEY_NODE_DESCRIPTION, "Eightbus engine",
                                              PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Filter",
                                              PW_KEY_MEDIA_ROLE, "DSP", PW_KEY_NODE_LATENCY, latency_.c_str(),
                                              PW_KEY_NODE_ALWAYS_PROCESS, "true", PW_KEY_NODE_AUTOCONNECT, "false", nullptr));
    pw_filter_add_listener(filter_, &hook, &events, this);

    const auto addPort = [this](pw_direction direction, const QString& name, int channel) {
        return pw_filter_add_port(filter_, direction, PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(void*),
                                  pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME,
                                                    name.toUtf8().constData(), PW_KEY_AUDIO_CHANNEL,
                                                    std::string(kChannelNames[channel]).c_str(), nullptr),
                                  nullptr, 0);
    };
    for (int s = 0; s < kStrips; ++s)
        for (int c = 0; c < stripChannels(s); ++c) inPorts_[inputPort(s, c)] = addPort(PW_DIRECTION_INPUT, engineInput(s, c), c);
    for (int b = 0; b < kBuses; ++b)
        for (int c = 0; c < kBusChannels; ++c) outPorts_[outputPort(b, c)] = addPort(PW_DIRECTION_OUTPUT, engineOutput(b, c), c);
    midiPort_ = pw_filter_add_port(filter_, PW_DIRECTION_INPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(void*),
                                   pw_properties_new(PW_KEY_FORMAT_DSP, "8 bit raw midi", PW_KEY_PORT_NAME, kMidiPort, nullptr), nullptr, 0);

    if (pw_filter_connect(filter_, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) qWarning() << "could not start the engine node";
}

void Graph::requestBuffer(int frames) {
    latency_ = std::to_string(frames) + "/48000";
    if (!filter_) return;
    const spa_dict_item item{PW_KEY_NODE_LATENCY, latency_.c_str()};
    const spa_dict update{0, 1, &item};
    pw_filter_update_properties(filter_, nullptr, &update);
}

void Graph::onProcess(void* data, spa_io_position* position) {
    const RtScope scope;
    auto* self = static_cast<Graph*>(data);
    if (!position) return;
    const auto frames = static_cast<uint32_t>(position->clock.duration);
    const auto& clock = position->clock;
    if (self->watch_.begin({clock.id, clock.rate.denom, clock.position, clock.duration, clock.nsec}))
        self->xruns_.fetch_add(1, std::memory_order_relaxed);
    const float* in[kInputPorts];
    float* out[kOutputPorts];
    for (int i = 0; i < kInputPorts; ++i) in[i] = static_cast<const float*>(pw_filter_get_dsp_buffer(self->inPorts_[i], frames));
    for (int i = 0; i < kOutputPorts; ++i) out[i] = static_cast<float*>(pw_filter_get_dsp_buffer(self->outPorts_[i], frames));
    self->engine_.process(in, out, static_cast<int>(frames), position->clock.rate.denom);
    self->readMidi();
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    self->watch_.end(static_cast<uint64_t>(now.tv_sec) * 1000000000 + static_cast<uint64_t>(now.tv_nsec));
}

void Graph::readMidi() {
    pw_buffer* buffer = midiPort_ ? pw_filter_dequeue_buffer(midiPort_) : nullptr;
    if (!buffer) return;
    const spa_data& data = buffer->buffer->datas[0];
    spa_pod_parser parser;
    spa_pod_frame frame;
    spa_pod_sequence sequence;
    const void *body, *event;
    spa_pod_control control;
    if (data.data) {
        spa_pod_parser_init_from_data(&parser, data.data, data.maxsize, data.chunk->offset, data.chunk->size);
        if (spa_pod_parser_push_sequence_body(&parser, &frame, &sequence, &body) >= 0) {
            while (spa_pod_parser_get_control_body(&parser, &control, &event) >= 0) {
                // A full ring loses the message. The control thread empties it a hundred times a second.
                if (control.type == SPA_CONTROL_Midi && control.value.size >= 2) {
                    const auto* m = static_cast<const uint8_t*>(event);
                    midi_.push({m[0], m[1], control.value.size > 2 ? m[2] : uint8_t{0}});
                } else if (control.type == SPA_CONTROL_UMP && control.value.size >= 4) {
                    // MIDI 1.0 messages inside the newer packet format.
                    const uint32_t word = *static_cast<const uint32_t*>(event);
                    if (word >> 28 == 2) midi_.push({static_cast<uint8_t>(word >> 16), static_cast<uint8_t>(word >> 8 & 0x7f), static_cast<uint8_t>(word & 0x7f)});
                }
            }
        }
    }
    pw_filter_queue_buffer(midiPort_, buffer);
}

void Graph::createVirtualDevices() {
    for (const auto& device : virtualDevices()) {
        if (findNode(device.name) || created_.contains(device.name)) continue;
        pw_properties* props = pw_properties_new(
            PW_KEY_FACTORY_NAME, "support.null-audio-sink", PW_KEY_NODE_NAME, device.name.toUtf8().constData(),
            PW_KEY_NODE_DESCRIPTION, device.description.toUtf8().constData(), PW_KEY_MEDIA_CLASS,
            device.sink ? "Audio/Sink" : "Audio/Source/Virtual", "audio.position", "[ FL FR FC LFE RL RR SL SR ]",
            // Survive a daemon crash, so apps go quiet instead of jumping to the speakers.
            PW_KEY_OBJECT_LINGER, "true",
            // Lowest priority: never volunteer as the default device.
            PW_KEY_PRIORITY_SESSION, "0", nullptr);
        auto* proxy = static_cast<pw_proxy*>(
            pw_core_create_object(core_, "adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, &props->dict, 0));
        pw_properties_free(props);
        if (proxy) created_[device.name] = proxy;
        else qWarning() << "could not create" << device.name;
    }
}

void Graph::onCoreDone(void* data, uint32_t id, int seq) {
    auto* self = static_cast<Graph*>(data);
    if (id != PW_ID_CORE || seq != self->syncSeq_ || self->listed_) return;
    self->listed_ = true;
    self->changed();
}

void Graph::onCoreError(void* data, uint32_t id, int, int res, const char* message) {
    auto* self = static_cast<Graph*>(data);
    if (id != PW_ID_CORE || res != -EPIPE) {
        qWarning() << "PipeWire:" << message;
        return;
    }
    if (self->stopping_) return;
    qWarning() << "PipeWire went away, reconnecting";
    QMetaObject::invokeMethod(self, [self] {
        self->disconnectCore();
        emit self->devicesChanged();
        emit self->appsChanged();
        self->reconnectTimer_.start(250);
    }, Qt::QueuedConnection);
}

void Graph::onGlobal(void* data, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* props) {
    auto* self = static_cast<Graph*>(data);
    const QByteArray kind(type);
    if (kind == PW_TYPE_INTERFACE_Node) {
        self->nodes_[id] = {prop(props, PW_KEY_NODE_NAME), prop(props, PW_KEY_NODE_DESCRIPTION), prop(props, PW_KEY_MEDIA_CLASS), prop(props, PW_KEY_OBJECT_SERIAL).toULongLong()};
    } else if (kind == PW_TYPE_INTERFACE_Port) {
        self->ports_[id] = {prop(props, PW_KEY_NODE_ID).toUInt(), prop(props, PW_KEY_PORT_NAME), prop(props, PW_KEY_AUDIO_CHANNEL),
                            prop(props, PW_KEY_PORT_DIRECTION) == "out", prop(props, PW_KEY_FORMAT_DSP) == "8 bit raw midi"};
        // Hardware ports carry the controller's own name in their alias.
        if (const QString alias = prop(props, PW_KEY_PORT_ALIAS); self->ports_[id].midi && !alias.isEmpty() && prop(props, PW_KEY_PORT_NAME) != kMidiPort) self->ports_[id].name = alias;
    } else if (kind == PW_TYPE_INTERFACE_Link) {
        self->links_[id] = {prop(props, PW_KEY_LINK_OUTPUT_NODE).toUInt(), prop(props, PW_KEY_LINK_INPUT_NODE).toUInt()};
    } else if (kind == PW_TYPE_INTERFACE_Client) {
        self->clients_[id] = prop(props, PW_KEY_OBJECT_SERIAL).toULongLong();
        return;
    } else if (kind == PW_TYPE_INTERFACE_Metadata && prop(props, PW_KEY_METADATA_NAME) == "default" && !self->stopping_) {
        // A new one appears after a restart of the session manager, which then knows nothing of our wishes.
        // Its predecessor is not destroyed here: PipeWire may still be delivering events to it.
        QMetaObject::invokeMethod(self, [self, id] {
            if (!self->registry_) return;
            auto* proxy = static_cast<pw_proxy*>(pw_registry_bind(self->registry_, id, PW_TYPE_INTERFACE_Metadata, PW_VERSION_METADATA, 0));
            if (!proxy) return;
            self->metadata_ = std::make_unique<Metadata>(self, id, proxy);
            for (auto& [stream, s] : self->streams_)
                if (s->wanted) self->sendTarget(*s);
        }, Qt::QueuedConnection);
        return;
    } else {
        return;
    }
    self->changed();
}

void Graph::onGlobalRemove(void* data, uint32_t id) {
    auto* self = static_cast<Graph*>(data);
    if (self->clients_.erase(id)) return;
    if (self->metadata_ && self->metadata_->id == id) {
        QMetaObject::invokeMethod(self, [self, id] { if (self->metadata_ && self->metadata_->id == id) self->metadata_.reset(); }, Qt::QueuedConnection);
        return;
    }
    if (const auto it = self->nodes_.find(id); it != self->nodes_.end()) {
        if (const auto made = self->created_.find(it->second.name); made != self->created_.end()) {
            // Not destroyed here: PipeWire may still be delivering events to it.
            self->stale_.push_back(made->second);
            self->created_.erase(made);
        }
        // Numbers are used again soon, and the next stream must not inherit this one's place.
        if (const auto s = self->streams_.find(id); s != self->streams_.end()) {
            if (s->second->wanted && self->metadata_)
                pw_metadata_set_property(reinterpret_cast<pw_metadata*>(self->metadata_->proxy), id, kTargetKey, nullptr, nullptr);
            s->second->verify.stop();
            self->staleStreams_.push_back(std::move(s->second));
            self->streams_.erase(s);
        }
        self->nodes_.erase(it);
    } else if (!self->ports_.erase(id) && !self->links_.erase(id)) {
        return;
    }
    self->changed();
}

void Graph::changed() {
    if (listed_ && !stopping_ && !reconcileTimer_.isActive()) reconcileTimer_.start();
}

void Graph::dropStale() {
    for (pw_proxy* proxy : stale_) pw_proxy_destroy(proxy);
    stale_.clear();
    staleStreams_.clear();
}

void Graph::reconcile() {
    if (!core_ || stopping_) return;
    dropStale();
    createVirtualDevices();
    reconcileLinks();
    reconcileStreams();
    emit devicesChanged();
    emit appsChanged();
}

std::optional<uint32_t> Graph::findNode(const QString& name) const {
    if (name.isEmpty()) return std::nullopt;
    for (const auto& [id, node] : nodes_)
        if (node.name == name) return id;
    return std::nullopt;
}

std::vector<uint32_t> Graph::portsOf(uint32_t node, bool output) const {
    std::vector<uint32_t> result;
    for (const auto& [id, port] : ports_)
        if (port.node == node && port.output == output) result.push_back(id);
    return result;
}

void Graph::linkCapture(std::set<PortPair>& wanted, int strip, uint32_t node) const {
    const auto engine = findNode("eightbus.engine");
    if (!engine) return;
    const auto from = portsOf(node, true);
    for (const uint32_t to : portsOf(*engine, false)) {
        for (int c = 0; c < stripChannels(strip); ++c) {
            if (ports_.at(to).name != engineInput(strip, c)) continue;
            for (const uint32_t port : from) {
                const QString& channel = ports_.at(port).channel;
                // A one-channel microphone feeds both sides. Pro-audio profiles number their channels.
                if (from.size() == 1 || channel == latin(kChannelNames[c]) || channel == QString("AUX%1").arg(c))
                    wanted.insert({port, to});
            }
        }
    }
}

unsigned Graph::linkPlayback(std::set<PortPair>& wanted, int bus, uint32_t node) const {
    const auto engine = findNode("eightbus.engine");
    if (!engine) return 0;
    unsigned channels = 0;
    const auto to = portsOf(node, false);
    for (const uint32_t from : portsOf(*engine, true)) {
        for (int c = 0; c < kBusChannels; ++c) {
            if (ports_.at(from).name != engineOutput(bus, c)) continue;
            for (const uint32_t port : to) {
                const QString& channel = ports_.at(port).channel;
                if ((to.size() == 1 && c < 2) || channel == latin(kChannelNames[c]) || channel == QString("AUX%1").arg(c)) {
                    wanted.insert({from, port});
                    channels |= 1u << c;
                }
            }
        }
    }
    return channels;
}

void Graph::reconcileLinks() {
    std::set<PortPair> wanted;
    std::array<unsigned, kBuses> channels{};
    for (const auto& device : virtualDevices()) {
        const auto node = findNode(device.name);
        if (!node) continue;
        if (device.sink) linkCapture(wanted, device.index, *node);
        else channels[device.index] = linkPlayback(wanted, device.index, *node);
    }
    for (int s = 0; s < kPhysicalStrips; ++s)
        if (const auto node = findNode(stripDevice_[s])) linkCapture(wanted, s, *node);
    for (int b = 0; b < kHardwareBuses; ++b)
        if (const auto node = findNode(busDevice_[b])) channels[b] = linkPlayback(wanted, b, *node);
    for (int b = 0; b < kBuses; ++b) engine_.setDeviceChannels(b, channels[b]);

    if (midiOn_)
        if (const auto engine = findNode("eightbus.engine"))
            for (const auto& [to, port] : ports_)
                if (port.node == *engine && port.name == kMidiPort)
                    for (const auto& [from, source] : ports_)
                        if (isController(source)) wanted.insert({from, to});

    // A session manager can lose its links while still considering a stream connected.
    // Repair only to the requested virtual sink. Never use another strip as a waypoint.
    for (const auto& [id, stream] : streams_) {
        if (!stream->repair || !stream->wanted || *stream->wanted < 0) continue;
        const auto sink = destination(*stream->wanted);
        const auto linked = peers(id);
        if (!sink || !metadata_ || (!linked.empty() && linked != std::set<uint32_t>{*sink})) {
            stream->repair = false;
            continue;
        }
        const auto inputs = portsOf(*sink, false);
        const auto sources = portsOf(id, true);
        for (const auto from : sources) {
            const auto& source = ports_.at(from);
            if (source.midi || source.channel.isEmpty()) continue;
            for (const auto to : inputs) {
                const auto& channel = ports_.at(to).channel;
                const bool mono = source.channel == "MONO" && (channel == "FL" || channel == "FR");
                if (mono || channel == source.channel) wanted.insert({from, to});
            }
        }
    }

    // Meter links must neither wake paused streams nor count as playback routes.
    std::set<PortPair> passive;
    int available = 32;
    for (auto& [id, stream] : streams_) {
        if (!meterApps_ || !stream->app.serial || available == 0) {
            stream->tap.reset();
            continue;
        }
        const auto from = portsOf(id, true);
        if (from.empty()) continue;
        --available;
        if (!stream->tap) stream->tap = std::make_unique<PeakTap>(core_, stream->app.serial, int(from.size()));
        if (!stream->tap->filter) continue;
        const uint32_t node = pw_filter_get_node_id(stream->tap->filter);
        if (node == PW_ID_ANY || !meterNode(node)) continue;
        for (const auto to : portsOf(node, false)) {
            const auto& name = ports_.at(to).name;
            for (int i = 0; i < std::min(int(from.size()), kBusChannels); ++i)
                if (name == QString("peak_%1").arg(i) && !ports_.at(from[i]).midi) passive.insert({from[i], to});
        }
    }
    wanted.insert(passive.begin(), passive.end());
    std::erase_if(ownLinks_, [&](const auto& item) { return !wanted.contains(item.first); });
    std::erase_if(retryAt_, [&](const auto& item) { return !wanted.contains(item.first); });

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const PortPair& pair : wanted) {
        if (ownLinks_.contains(pair)) continue;
        if (const auto it = retryAt_.find(pair); it != retryAt_.end() && it->second > now) continue;
        pw_properties* props = pw_properties_new(nullptr, nullptr);
        if (passive.contains(pair)) pw_properties_set(props, PW_KEY_LINK_PASSIVE, "true");
        pw_properties_setf(props, PW_KEY_LINK_OUTPUT_PORT, "%u", pair.first);
        pw_properties_setf(props, PW_KEY_LINK_INPUT_PORT, "%u", pair.second);
        auto* proxy = static_cast<pw_proxy*>(
            pw_core_create_object(core_, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props->dict, 0));
        pw_properties_free(props);
        if (proxy) ownLinks_[pair] = std::make_unique<OwnLink>(this, pair, proxy);
    }
}

bool Graph::isController(const Port& port) const {
    const auto node = nodes_.find(port.node);
    return port.midi && port.output && node != nodes_.end() && node->second.mediaClass == "Midi/Bridge";
}

QStringList Graph::midiDevices() const {
    QStringList names;
    for (const auto& [id, port] : ports_)
        // Every system has this one. It is a loop for programs, not a controller.
        if (isController(port) && !port.name.contains("Midi Through")) names << port.name;
    return names;
}

void Graph::setMidi(bool on) {
    if (on == midiOn_) return;
    midiOn_ = on;
    changed();
}

void Graph::monitorApps(bool enabled) {
    if (meterApps_ == enabled) return;
    meterApps_ = enabled;
    changed();
}

// By name, because a meter's links outlive the meter for a moment. A link whose end is already gone
// is no route either.
bool Graph::meterNode(uint32_t id) const {
    const auto node = nodes_.find(id);
    return node == nodes_.end() || node->second.name.startsWith("eightbus.peak.");
}

QJsonObject Graph::takeAppPeaks() {
    QJsonObject result;
    if (meterApps_) for (const auto& [id, stream] : streams_) {
        if (!stream->tap || !stream->tap->filter) continue;
        const float peak = Meters::take(stream->tap->peak);
        result[QString::number(stream->app.serial)] = std::round(200 * std::log10(std::max<double>(peak, 1e-5))) / 10;
    }
    return result;
}

void Graph::reconcileStreams() {
    std::erase_if(streams_, [&](const auto& item) { return !nodes_.contains(item.first); });
    for (const auto& [id, node] : nodes_) {
        if (node.mediaClass != "Stream/Output/Audio" || streams_.contains(id)) continue;
        auto* proxy = static_cast<pw_proxy*>(pw_registry_bind(registry_, id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
        if (proxy) {
            streams_[id] = std::make_unique<Stream>(this, id, proxy);
            if (meterApps_) changed();
        }
    }
    std::map<uint32_t, int> stripOf;
    for (const auto& device : virtualDevices())
        if (const auto id = device.sink ? findNode(device.name) : std::nullopt) stripOf[*id] = device.index;
    std::map<uint32_t, std::set<uint32_t>> byStream;
    for (const auto& [id, link] : links_)
        if (streams_.contains(link.outNode) && !meterNode(link.inNode)) byStream[link.outNode].insert(link.inNode);
    for (auto& [id, stream] : streams_) {
        const auto& linked = byStream[id];
        App& app = stream->app;
        app.strip = -1;
        for (const auto node : linked)
            if (const auto it = stripOf.find(node); it != stripOf.end()) app.strip = it->second;
        app.target = stream->wanted;
        if (!app.target) {
            app.route.clear();
            continue;
        }
        const auto state = checkRoute(destination(*app.target), linked, *app.target >= 0, !stream->verify.isActive());
        app.route = state == RouteCheck::Connected ? "connected" : state == RouteCheck::Unconfirmed ? "unconfirmed" : "moving";
        // Keep the requested selection visible when paused. The route state is separate.
        if (linked.empty()) app.strip = *app.target;
    }
}

std::vector<App> Graph::apps() const {
    std::vector<App> result;
    for (const auto& [id, stream] : streams_) result.push_back(stream->app);
    return result;
}

void Graph::setAppVolume(uint32_t id, double volume) {
    if (const auto it = streams_.find(id); it != streams_.end()) it->second->setVolume(volume);
}

bool Graph::moveApp(uint32_t id, int strip) {
    const auto it = streams_.find(id);
    if (it == streams_.end() || !it->second->app.movable) return false;
    it->second->wanted = strip;
    sendTarget(*it->second);
    changed();
    return true;
}

// Devices go by name. The target then still counts after the mixer was restarted, and the session manager,
// which only remembers targets given by number, does not bring back a move that nobody asked to remember.
void Graph::sendTarget(Stream& stream) {
    stream.repair = false;
    stream.checks = 0;
    if (!stream.wanted) return;
    if (metadata_)
        pw_metadata_set_property(reinterpret_cast<pw_metadata*>(metadata_->proxy), stream.app.id, kTargetKey,
                                 "Spa:String", targetFor(*stream.wanted).toUtf8().constData());
    stream.verify.start(kLinkCheckMs);
    changed();
}

std::optional<uint32_t> Graph::destination(int strip) const {
    if (strip >= 0) return findNode(targetFor(strip));
    return metadata_ ? findNode(metadata_->defaultSink) : std::nullopt;
}

std::set<uint32_t> Graph::peers(uint32_t id) const {
    std::set<uint32_t> result;
    for (const auto& [key, link] : links_)
        if (link.outNode == id && !meterNode(link.inNode)) result.insert(link.inNode);
    return result;
}

void Graph::checkLinked(Stream& stream) {
    if (!stream.wanted || stopping_) return;
    const int strip = *stream.wanted;
    const auto state = checkRoute(destination(strip), peers(stream.app.id), strip >= 0, ++stream.checks >= kLinkChecks);
    if (state == RouteCheck::Repair && metadata_) stream.repair = true;
    if (state == RouteCheck::Wait || state == RouteCheck::Repair)
        stream.verify.start(kLinkCheckMs * (stream.checks + 1));
    else if (state == RouteCheck::Unconfirmed)
        stream.repair = false;
    changed();
}

void Graph::targetChanged(uint32_t id, const QString& value) {
    const auto it = streams_.find(id);
    if (it == streams_.end() || !it->second->wanted) return;
    Stream& stream = *it->second;
    if (value == targetFor(*stream.wanted)) return;
    if (QDateTime::currentMSecsSinceEpoch() - stream.since < kSettleMs) sendTarget(stream);
    else if (!value.isEmpty()) {
        stream.verify.stop();
        stream.repair = false;
        stream.wanted.reset();  // respect later desktop moves
        changed();
    }
}

void Graph::setAppMute(uint32_t id, bool mute) {
    if (const auto it = streams_.find(id); it != streams_.end()) it->second->setMute(mute);
}

void Graph::bindStrip(int strip, const QString& nodeName) {
    stripDevice_[strip] = nodeName;
    changed();
}

void Graph::bindBus(int bus, const QString& nodeName) {
    busDevice_[bus] = nodeName;
    changed();
}

bool Graph::stripConnected(int strip) const {
    return findNode(strip < kPhysicalStrips ? stripDevice_[strip] : QString("eightbus.sink.v%1").arg(strip - kPhysicalStrips + 1)).has_value();
}

bool Graph::busConnected(int bus) const {
    return findNode(bus < kHardwareBuses ? busDevice_[bus] : QString("eightbus.source.b%1").arg(bus - kHardwareBuses + 1)).has_value();
}

std::vector<Device> Graph::devices() const {
    std::vector<Device> result;
    for (const auto& [id, node] : nodes_) {
        if (isOurs(node.name)) continue;
        const bool sink = node.mediaClass == "Audio/Sink" || node.mediaClass == "Audio/Duplex";
        const bool source = node.mediaClass.startsWith("Audio/Source") || node.mediaClass == "Audio/Duplex";
        if (sink) result.push_back({node.name, node.description, false});
        if (source) result.push_back({node.name, node.description, true});
    }
    return result;
}

void Graph::roundtrip() {
    if (!core_) return;
    struct Wait {
        int seq;
        bool done = false;
    } wait{};
    static const pw_core_events events = [] {
        pw_core_events e{};
        e.version = PW_VERSION_CORE_EVENTS;
        e.done = [](void* data, uint32_t, int seq) {
            auto* w = static_cast<Wait*>(data);
            if (seq == w->seq) w->done = true;
        };
        return e;
    }();
    spa_hook hook{};
    pw_core_add_listener(core_, &hook, &events, &wait);
    wait.seq = pw_core_sync(core_, PW_ID_CORE, 0);
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 2000;
    while (!wait.done && QDateTime::currentMSecsSinceEpoch() < deadline)
        if (pw_loop_iterate(pw_main_loop_get_loop(loop_), 100) < 0) break;
    spa_hook_remove(&hook);
}

void Graph::shutdown() {
    stopping_ = true;
    reconcileTimer_.stop();
    reconnectTimer_.stop();
    if (!core_) return;
    ownLinks_.clear();
    streams_.clear();
    for (const auto& device : virtualDevices())
        if (const auto id = findNode(device.name)) pw_registry_destroy(registry_, *id);
    roundtrip();
    disconnectCore();
}

int Graph::cleanup() {
    Engine unused;
    Graph graph(unused);
    // Look only: no engine node and no devices of our own.
    graph.stopping_ = true;
    graph.context_ = pw_context_new(pw_main_loop_get_loop(graph.loop_), nullptr, 0);
    graph.core_ = graph.context_ ? pw_context_connect(graph.context_, nullptr, 0) : nullptr;
    if (!graph.core_) return -1;
    static const pw_core_events coreEvents = [] {
        pw_core_events e{};
        e.version = PW_VERSION_CORE_EVENTS;
        return e;
    }();
    static const pw_registry_events registryEvents = [] {
        pw_registry_events e{};
        e.version = PW_VERSION_REGISTRY_EVENTS;
        e.global = &Graph::onGlobal;
        e.global_remove = &Graph::onGlobalRemove;
        return e;
    }();
    pw_core_add_listener(graph.core_, &graph.coreHook_, &coreEvents, &graph);
    graph.registry_ = pw_core_get_registry(graph.core_, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(graph.registry_, &graph.registryHook_, &registryEvents, &graph);
    graph.roundtrip();
    std::vector<uint32_t> found;
    for (const auto& device : virtualDevices())
        for (const auto& [id, node] : graph.nodes_)
            if (node.name == device.name) found.push_back(id);
    for (const uint32_t id : found) pw_registry_destroy(graph.registry_, id);
    graph.roundtrip();
    return static_cast<int>(found.size());
}

}  // namespace eightbus
