#include "overflow/surge_generator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace overflow {

namespace {

constexpr double kMinPerHr = 60.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kSqrtPiOver2 = 1.2533141373155002512;  // sqrt(pi / 2)

Pathology sample_pathology(std::mt19937_64& rng) {
    // Weighted UCLH A&E + Acute Haematology pathology mix
    std::discrete_distribution<int> dist({
        18,  // Sepsis
        16,  // SickleCrisis (blood smear)
        12,  // AcuteHaemorrhage
        12,  // AcuteLeukaemia (blood smear)
        20,  // Pneumonia
        22,  // StableObservation
    });
    return static_cast<Pathology>(dist(rng));
}

}  // namespace

NHPPSurgeGenerator::NHPPSurgeGenerator(SurgeConfig cfg) : cfg_(std::move(cfg)) {}

double NHPPSurgeGenerator::rate_per_min(double t_min) const {
    const double t_hr = t_min / kMinPerHr;
    double rate_hr = cfg_.base_rate_per_hr +
                     cfg_.diurnal_amp_per_hr * std::cos(kTwoPi * (t_hr - cfg_.diurnal_phase_hr) / 24.0);
    for (const auto& s : cfg_.shocks) {
        if (s.sigma_min <= 0.0) continue;
        const double z = (t_min - s.center_min) / s.sigma_min;
        rate_hr += s.amplitude_per_hr * std::exp(-0.5 * z * z);
    }
    return std::max(0.0, rate_hr) / kMinPerHr;
}

double NHPPSurgeGenerator::analytical_integral(double t0_min, double t1_min) const {
    if (t1_min <= t0_min) return 0.0;
    const double t0_hr = t0_min / kMinPerHr;
    const double t1_hr = t1_min / kMinPerHr;

    double expected = cfg_.base_rate_per_hr * (t1_hr - t0_hr);

    // Exact integral of A * cos(2*pi*(t_hr - phase)/24)
    const double omega = kTwoPi / 24.0;
    expected += (cfg_.diurnal_amp_per_hr / omega) *
                (std::sin(omega * (t1_hr - cfg_.diurnal_phase_hr)) -
                 std::sin(omega * (t0_hr - cfg_.diurnal_phase_hr)));

    // Exact integral of Gaussian shocks via erf
    for (const auto& s : cfg_.shocks) {
        if (s.sigma_min <= 0.0 || s.amplitude_per_hr <= 0.0) continue;
        const double sigma_hr = s.sigma_min / kMinPerHr;
        const double center_hr = s.center_min / kMinPerHr;
        const double z1 = (t1_hr - center_hr) / (sigma_hr * std::numbers::sqrt2);
        const double z0 = (t0_hr - center_hr) / (sigma_hr * std::numbers::sqrt2);
        expected += s.amplitude_per_hr * sigma_hr * kSqrtPiOver2 * (std::erf(z1) - std::erf(z0));
    }

    return std::max(0.0, expected);
}

double NHPPSurgeGenerator::upper_bound_per_min(double /*t0_min*/, double /*t1_min*/) const {
    double max_hr = cfg_.base_rate_per_hr + std::abs(cfg_.diurnal_amp_per_hr);
    for (const auto& s : cfg_.shocks) {
        if (s.amplitude_per_hr > 0.0) {
            max_hr += s.amplitude_per_hr;
        }
    }
    return std::max(1e-6, max_hr / kMinPerHr);
}

std::vector<ArrivalEvent> NHPPSurgeGenerator::generate(
    double t0_min,
    double t1_min,
    std::uint64_t seed
) const {
    std::vector<ArrivalEvent> events;
    if (t1_min <= t0_min) return events;

    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    std::uniform_real_distribution<double> init_dmg(4.0, 12.0);

    const double lambda_max = upper_bound_per_min(t0_min, t1_min);
    double t = t0_min;

    while (true) {
        const double u = std::max(1e-12, u01(rng));
        t += -std::log(u) / lambda_max;
        if (t > t1_min) break;

        const double accept_prob = rate_per_min(t) / lambda_max;
        if (u01(rng) <= accept_prob) {
            events.push_back(ArrivalEvent{
                t,
                sample_pathology(rng),
                init_dmg(rng),
            });
        }
    }

    return events;
}

void NHPPSurgeGenerator::add_shock(const SurgeShock& shock) {
    cfg_.shocks.push_back(shock);
}

}  // namespace overflow
