#pragma once
#include <cmath>
#include <algorithm>

namespace rbc {

struct AnalyticalSpring1D {
    float position = 0.0f;
    float velocity = 0.0f;
    float target   = 0.0f;
    float omega0   = 28.0f;
    float zeta     = 0.82f;

    void Step(float dt) {
        if (dt <= 0.0f) return;
        dt = std::min(dt, 0.1f);
        const float x0 = position - target;
        const float v0 = velocity;

        if (std::abs(x0) < 1e-5f && std::abs(v0) < 1e-4f) {
            position = target;
            velocity = 0.0f;
            return;
        }

        if (zeta < 0.9999f) {
            const float wd = omega0 * std::sqrt(1.0f - zeta * zeta);
            const float decay = std::exp(-zeta * omega0 * dt);
            const float cosTerm = std::cos(wd * dt);
            const float sinTerm = std::sin(wd * dt);
            const float c2 = (v0 + zeta * omega0 * x0) / wd;

            position = target + decay * (x0 * cosTerm + c2 * sinTerm);
            velocity = decay * ((c2 * wd - x0 * zeta * omega0) * cosTerm -
                                (x0 * wd + c2 * zeta * omega0) * sinTerm);
        } else if (zeta <= 1.0001f) {
            const float decay = std::exp(-omega0 * dt);
            const float c2 = v0 + omega0 * x0;
            position = target + decay * (x0 + c2 * dt);
            velocity = decay * (c2 - omega0 * (x0 + c2 * dt));
        } else {
            const float s = std::sqrt(zeta * zeta - 1.0f);
            const float r1 = -omega0 * (zeta - s);
            const float r2 = -omega0 * (zeta + s);
            const float c2 = (v0 - r1 * x0) / (r2 - r1);
            const float c1 = x0 - c2;
            const float e1 = std::exp(r1 * dt);
            const float e2 = std::exp(r2 * dt);
            position = target + c1 * e1 + c2 * e2;
            velocity = c1 * r1 * e1 + c2 * r2 * e2;
        }
    }

    void ComputeSquashStretch(float maxDeform, float& outScaleX, float& outScaleY) const {
        const float normVel = std::clamp(velocity / 1200.0f, -1.0f, 1.0f);
        const float stretch = 1.0f + std::abs(normVel) * maxDeform;
        outScaleX = stretch;
        outScaleY = 1.0f / stretch;
    }
};

} // namespace rbc
