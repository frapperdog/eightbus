#pragma once

namespace eightbus {

// A gain that moves to its target in a straight line, so changes never click.
class Ramp {
public:
    void snap(float value) {
        current_ = target_ = value;
        left_ = 0;
    }
    void moveTo(float target, int samples) {
        if (target == target_) return;
        target_ = target;
        left_ = samples;
        step_ = (target - current_) / static_cast<float>(samples);
    }
    bool moving() const { return left_ > 0; }
    bool silent() const { return left_ == 0 && current_ == 0.0f; }
    float value() const { return current_; }
    float target() const { return target_; }
    float next() {
        if (left_ > 0) {
            current_ += step_;
            if (--left_ == 0) current_ = target_;
        }
        return current_;
    }
    void fill(float* out, int n) {
        for (int i = 0; i < n; ++i) out[i] = next();
    }

private:
    float current_ = 0, target_ = 0, step_ = 0;
    int left_ = 0;
};

}  // namespace eightbus
