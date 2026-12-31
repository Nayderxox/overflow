#pragma once

#include <array>
#include <cstddef>

namespace overflow {

template <typename DerivFn>
[[nodiscard]] inline double rk4_step_scalar(double t, double y, double dt, DerivFn&& f) {
    const double k1 = f(t, y);
    const double k2 = f(t + 0.5 * dt, y + 0.5 * dt * k1);
    const double k3 = f(t + 0.5 * dt, y + 0.5 * dt * k2);
    const double k4 = f(t + dt, y + dt * k3);
    return y + (dt / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
}

template <std::size_t N, typename DerivFn>
[[nodiscard]] inline std::array<double, N> rk4_step(
    double t,
    const std::array<double, N>& y,
    double dt,
    DerivFn&& f
) {
    const auto k1 = f(t, y);

    std::array<double, N> y2{};
    for (std::size_t i = 0; i < N; ++i) {
        y2[i] = y[i] + 0.5 * dt * k1[i];
    }
    const auto k2 = f(t + 0.5 * dt, y2);

    std::array<double, N> y3{};
    for (std::size_t i = 0; i < N; ++i) {
        y3[i] = y[i] + 0.5 * dt * k2[i];
    }
    const auto k3 = f(t + 0.5 * dt, y3);

    std::array<double, N> y4{};
    for (std::size_t i = 0; i < N; ++i) {
        y4[i] = y[i] + dt * k3[i];
    }
    const auto k4 = f(t + dt, y4);

    std::array<double, N> next{};
    for (std::size_t i = 0; i < N; ++i) {
        next[i] = y[i] + (dt / 6.0) * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    }
    return next;
}

}  // namespace overflow
