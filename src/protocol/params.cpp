#include "protocol/params.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace eightbus {
namespace {

constexpr std::array<std::string_view, 7> kCellTypes{"peak", "low-pass", "high-pass", "low-shelf", "high-shelf", "band-pass", "notch"};
constexpr std::array<std::string_view, 4> kBusModes{"direct", "downmix-a", "downmix-b", "auto"};
constexpr std::array<std::string_view, 3> kFileFormats{"24-bit", "16-bit", "float"};
constexpr std::array<std::string_view, 2> kPacketFormats{"16-bit", "24-bit"};
constexpr std::array<double, kEqCells> kCellFreqs{80, 250, 800, 2500, 6000, 12000};

std::vector<Param> buildTable() {
    std::vector<Param> table;
    // Shared by everything added until the next strip or bus.
    std::string base;
    Param where{};
    const auto add = [&](const std::string& name, ParamType type, ParamKind kind, int field, double min, double max, double def) -> Param& {
        Param p = where;
        p.key = base + name;
        p.type = type;
        p.kind = kind;
        p.field = field;
        p.min = min;
        p.max = max;
        p.def = def;
        table.push_back(std::move(p));
        return table.back();
    };
    const auto addSwitch = [&](const std::string& name, ParamKind kind, int field = 0, bool def = false) { add(name, ParamType::Switch, kind, field, 0, 1, def); };
    const auto addNumber = [&](const std::string& name, ParamKind kind, int field, double min, double max, double def) {
        add(name, ParamType::Number, kind, field, min, max, def);
    };
    const auto addChoice = [&](const std::string& name, ParamKind kind, int field, std::span<const std::string_view> choices, int def = 0) {
        add(name, ParamType::Choice, kind, field, 0, static_cast<double>(choices.size() - 1), def).choices = choices;
    };
    const auto addWhole = [&](const std::string& name, ParamKind kind, double min, double max, double def) { add(name, ParamType::Number, kind, 0, min, max, def).whole = true; };
    const auto addGain = [&](const std::string& name, ParamKind kind) { addNumber(name, kind, 0, kMinDb, kMaxDb, 0); };
    const auto addCells = [&](const std::string& prefix, ParamKind kind) {
        for (int n = 0; n < kEqCells; ++n) {
            const std::string band = prefix + std::to_string(n + 1) + ".";
            where.cell = n;
            // Bands start on but flat, so switching the EQ on is enough to begin.
            addSwitch(band + "on", kind, 0, true);
            addChoice(band + "type", kind, 1, kCellTypes);
            addNumber(band + "freq", kind, 2, 20, 20000, kCellFreqs[n]);
            addNumber(band + "gain", kind, 3, -36, 18, 0);
            addNumber(band + "q", kind, 4, 0.3, 100, 1);
        }
        where.cell = -1;
    };

    for (int s = 0; s < kStrips; ++s) {
        base = "strip." + std::string(kStripNames[s]) + ".";
        where = {};
        where.strip = s;
        addGain("gain", ParamKind::StripGain);
        addSwitch("mute", ParamKind::StripMute);
        addSwitch("solo", ParamKind::StripSolo);
        addSwitch("mono", ParamKind::StripPan, 0);
        addNumber("pan.x", ParamKind::StripPan, 1, -1, 1, 0);
        if (s >= kPhysicalStrips) addNumber("pan.y", ParamKind::StripPan, 2, -1, 1, 0);
        addNumber("limiter.ceiling", ParamKind::StripLimiter, 1, -40, 12, 12);
        for (const int effect : {0, 1}) {
            const std::string send = effect ? "send.delay" : "send.reverb";
            addNumber(send, ParamKind::Send, effect, 0, 10, 0);
            addSwitch(send + ".post", ParamKind::SendPost, 2 + effect, true);
        }
        if (s < kPhysicalStrips) {
            addSwitch("denoise.on", ParamKind::Denoise, 0);
            addNumber("denoise.amount", ParamKind::Denoise, 1, 0, 10, 8);
            addSwitch("pitch.on", ParamKind::Pitch, 0);
            addNumber("pitch.shift", ParamKind::Pitch, 1, -12, 12, 0);
            addNumber("pitch.formant", ParamKind::Pitch, 2, -12, 12, 0);
            addNumber("pitch.mix", ParamKind::Pitch, 3, 0, 100, 100);
            addSwitch("gate.on", ParamKind::Gate, 0);
            addNumber("gate.threshold", ParamKind::Gate, 1, -60, -10, -40);
            addNumber("gate.damping", ParamKind::Gate, 2, -60, -10, -60);
            addNumber("gate.sidechain", ParamKind::Gate, 3, 0, 4000, 0);
            addNumber("gate.attack", ParamKind::Gate, 4, 0, 1000, 2);
            addNumber("gate.hold", ParamKind::Gate, 5, 0, 5000, 150);
            addNumber("gate.release", ParamKind::Gate, 6, 0, 5000, 200);
            addSwitch("comp.on", ParamKind::Comp, 0);
            addNumber("comp.in", ParamKind::Comp, 1, -24, 24, 0);
            addNumber("comp.out", ParamKind::Comp, 2, -24, 24, 0);
            addNumber("comp.ratio", ParamKind::Comp, 3, 1, 8, 3);
            addNumber("comp.threshold", ParamKind::Comp, 4, -40, -3, -20);
            addNumber("comp.attack", ParamKind::Comp, 5, 0, 200, 10);
            addNumber("comp.release", ParamKind::Comp, 6, 0, 5000, 150);
            addNumber("comp.knee", ParamKind::Comp, 7, 0, 1, 0.5);
            addSwitch("comp.makeup", ParamKind::Comp, 8);
            addSwitch("eq.on", ParamKind::StripEqOn);
            addCells("eq.", ParamKind::StripEq);
        } else {
            for (int band = 0; band < kFixedBands; ++band) {
                where.cell = band;
                addNumber(std::array{"eq3.low", "eq3.mid", "eq3.high"}[band], ParamKind::FixedEq, 3, -12, 12, 0);
            }
            where.cell = -1;
        }
        for (int b = 0; b < kBuses; ++b) {
            const std::string route = "route." + std::string(kBusNames[b]) + ".";
            where.bus = b;
            addSwitch(route + "on", ParamKind::RouteOn);
            addGain(route + "gain", ParamKind::RouteGain);
        }
    }
    for (int b = 0; b < kBuses; ++b) {
        base = "bus." + std::string(kBusNames[b]) + ".";
        where = {};
        where.bus = b;
        addGain("gain", ParamKind::BusGain);
        addSwitch("mute", ParamKind::BusMute);
        addChoice("mode", ParamKind::BusMix, 0, kBusModes, 3);
        addSwitch("mono", ParamKind::BusMix, 1);
        addSwitch("limiter.on", ParamKind::BusLimiter, 0, b < kHardwareBuses);
        addNumber("limiter.ceiling", ParamKind::BusLimiter, 1, -20, 0, 0);
        addNumber("return.reverb", ParamKind::Return, 0, 0, 10, 0);
        addNumber("return.delay", ParamKind::Return, 1, 0, 10, 0);
        addSwitch("eq.on", ParamKind::BusEqOn);
        for (int c = 0; c < kBusChannels; ++c) {
            const std::string channel(kChannelNames[c]);
            where.channel = c;
            addNumber("trim." + channel, ParamKind::Trim, 0, -24, 24, 0);
            addNumber("delay." + channel, ParamKind::Delay, 1, 0, 500, 0);
            addCells("eq." + channel + ".", ParamKind::BusEq);
        }
    }
    base.clear();
    where = {};
    addNumber("reverb.predelay", ParamKind::Reverb, 0, 0, 1000, 20);
    addNumber("reverb.decay", ParamKind::Reverb, 1, 0.2, 10, 1.8);
    addNumber("reverb.damping", ParamKind::Reverb, 2, 1000, 20000, 6000);
    addNumber("delay.time.left", ParamKind::Echo, 0, 1, 2000, 350);
    addNumber("delay.time.right", ParamKind::Echo, 1, 1, 2000, 525);
    addNumber("delay.feedback", ParamKind::Echo, 2, 0, 95, 35);
    addNumber("delay.lowpass", ParamKind::Echo, 3, 20, 20000, 6000);
    addNumber("delay.highpass", ParamKind::Echo, 4, 20, 20000, 150);

    addChoice("recorder.bus", ParamKind::Extra, 0, kBusNames);
    addWhole("recorder.channels", ParamKind::Extra, 1, kBusChannels, 2);
    addChoice("recorder.format", ParamKind::Extra, 0, kFileFormats);
    addChoice("player.strip", ParamKind::Extra, 0, std::span(kStripNames).subspan(kPhysicalStrips));
    addSwitch("player.loop", ParamKind::Extra);
    addWhole("net.port", ParamKind::Extra, 1024, 65535, 6980);
    for (int n = 1; n <= kNetworkStreams; ++n) {
        base = "net.in." + std::to_string(n) + ".";
        addSwitch("on", ParamKind::Extra);
        addChoice("strip", ParamKind::Extra, 0, kStripNames, kPhysicalStrips);
        base = "net.out." + std::to_string(n) + ".";
        addSwitch("on", ParamKind::Extra);
        addChoice("bus", ParamKind::Extra, 0, kBusNames);
        addWhole("port", ParamKind::Extra, 1024, 65535, 6980);
        addWhole("channels", ParamKind::Extra, 1, kBusChannels, 2);
        addChoice("format", ParamKind::Extra, 0, kPacketFormats);
    }
    // Which switches the desktop should offer a global hotkey for.
    base = "hotkey.";
    const std::size_t mixer = table.size();
    for (std::size_t i = 0; i < mixer; ++i) {
        const ParamKind kind = table[i].kind;
        if (kind == ParamKind::StripMute || kind == ParamKind::StripSolo || kind == ParamKind::RouteOn || kind == ParamKind::BusMute)
            addSwitch(std::string(table[i].key), ParamKind::Extra);
    }
    return table;
}

const std::vector<Param>& table() {
    static const std::vector<Param> instance = buildTable();
    return instance;
}

template <std::size_t N>
std::optional<int> indexOf(const std::array<std::string_view, N>& names, std::string_view name) {
    const auto it = std::find(names.begin(), names.end(), name);
    if (it == names.end()) return std::nullopt;
    return static_cast<int>(it - names.begin());
}

}  // namespace

std::optional<int> stripIndex(std::string_view name) { return indexOf(kStripNames, name); }
std::optional<int> busIndex(std::string_view name) { return indexOf(kBusNames, name); }

std::span<const Param> params() { return table(); }

std::optional<int> findParam(std::string_view key) {
    static const auto index = [] {
        std::unordered_map<std::string_view, int> map;
        for (std::size_t i = 0; i < table().size(); ++i) map.emplace(table()[i].key, static_cast<int>(i));
        return map;
    }();
    const auto it = index.find(key);
    if (it == index.end()) return std::nullopt;
    return it->second;
}

int paramIndex(ParamKind kind, int strip, int bus) {
    const auto all = params();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].kind == kind && all[i].strip == strip && all[i].bus == bus) return static_cast<int>(i);
    return -1;
}

bool globMatch(std::string_view pattern, std::string_view key) {
    std::size_t p = 0, k = 0, star = std::string_view::npos, mark = 0;
    while (k < key.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = k;
        } else if (p < pattern.size() && pattern[p] == key[k]) {
            ++p;
            ++k;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            k = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

float dbToGain(double db) {
    if (db <= kMinDb) return 0.0f;
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

double dbToFader(double db) { return db <= kMinDb ? 0 : std::pow(std::min(1.0, (db - kMinDb) / (kMaxDb - kMinDb)), 1.6); }
double faderToDb(double position) { return std::clamp(kMinDb + (kMaxDb - kMinDb) * std::pow(std::max(0.0, position), 1 / 1.6), kMinDb, kMaxDb); }

float sendToGain(double amount) { return amount <= 0 ? 0.0f : static_cast<float>(std::pow(10.0, (amount - 10) * 4 / 20)); }

}  // namespace eightbus
