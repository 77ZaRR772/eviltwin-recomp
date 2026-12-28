#pragma once
#include <algorithm>

namespace et {
// Decouples simulation from rendering: gameplay always advances in identical
// steps, rendering interpolates between the last two states with alpha().
class FixedStep {
public:
    explicit FixedStep(double hz = 120.0) : step_(1.0 / hz) {}
    // Returns the number of simulation steps to run for this rendered frame.
    int advance(double frameSeconds) {
        // After a stall (loading, dragging the window) slow down, don't spiral.
        acc_ += std::clamp(frameSeconds, 0.0, 0.1);
        const int n = int((acc_ + 1e-9) / step_);
        acc_ = std::max(0.0, acc_ - n * step_);
        return n;
    }
    float dt() const { return float(step_); }
    float alpha() const { return float(std::min(1.0, acc_ / step_)); }

private:
    double step_, acc_ = 0;
};
}  // namespace et
