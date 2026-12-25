// The buffer size that the mixer asks PipeWire for. Kept apart from the mix, so that scenes leave it alone.
#pragma once
#include <QByteArray>
#include <QDebug>
#include <QJsonObject>
#include <string>

#include "daemon/state.hpp"
#include "protocol/quantum.hpp"

namespace eightbus {

class BufferRequest {
public:
    static constexpr int kDefault = 256;
    static bool valid(int frames) { return frames > 0 && nodeLatency(std::to_string(frames)); }

    // A valid value from the environment wins over the saved one and cannot be changed while running.
    BufferRequest(QString path, const QByteArray& environment) : path_(std::move(path)) {
        const int saved = loadState(path_).values["buffer"].toInt(kDefault);
        frames_ = valid(saved) ? saved : kDefault;
        if (environment.isEmpty()) return;
        fixed_ = nodeLatency(environment.toStdString()) != nullptr;
        if (fixed_) frames_ = environment.toInt();
        else qWarning() << "ignored EIGHTBUS_QUANTUM, use 64, 128, 256, 512, 1024 or 2048. Asking for" << frames_;
    }
    int frames() const { return frames_; }
    bool fixed() const { return fixed_; }
    // Returns an error code, or nothing on success. A size that cannot be saved is not used.
    const char* set(int frames) {
        if (!valid(frames)) return "unknown_choice";
        if (fixed_) return "set_by_environment";
        if (!saveState(path_, {{"buffer", frames}})) return "cannot_save";
        frames_ = frames;
        return nullptr;
    }
    QJsonObject json() const { return {{"requested", frames_}, {"fixed", fixed_}}; }

private:
    QString path_;
    int frames_ = kDefault;
    bool fixed_ = false;
};

}  // namespace eightbus
