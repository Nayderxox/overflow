#pragma once

#include "overflow/physiology.hpp"

#include <cstdint>
#include <vector>

namespace overflow {

struct SurgeShock {
    double center_min{720.0};    // peak time (min from shift start)
    double sigma_min{60.0};      // standard deviation (min)
    double amplitude_per_hr{6.0};// peak extra arrivals/hour
};

struct SurgeConfig {
    double base_rate_per_hr{4.0};
    double diurnal_amp_per_hr{2.2};
    double diurnal_phase_hr{14.0};  // NHS A&E afternoon/early-evening peak
    std::vector<SurgeShock> shocks{};
};

struct ArrivalEvent {
    double time_min{0.0};
    Pathology pathology{Pathology::StableObservation};
    double initial_damage{6.0};
};

class NHPPSurgeGenerator {
public:
    explicit NHPPSurgeGenerator(SurgeConfig cfg = {});

    // Instantaneous arrival rate lambda(t) in arrivals per minute.
    [[nodiscard]] double rate_per_min(double t_min) const;

    // Exact analytical integral int_{t0}^{t1} lambda(t) dt (expected arrivals).
    [[nodiscard]] double analytical_integral(double t0_min, double t1_min) const;

    // Tight upper bound lambda_max over [t0, t1] for Lewis-Shedler thinning.
    [[nodiscard]] double upper_bound_per_min(double t0_min, double t1_min) const;

    // Exact Lewis-Shedler thinning over [t0_min, t1_min] with deterministic seed.
    [[nodiscard]] std::vector<ArrivalEvent> generate(
        double t0_min,
        double t1_min,
        std::uint64_t seed
    ) const;

    void add_shock(const SurgeShock& shock);
    [[nodiscard]] const SurgeConfig& config() const { return cfg_; }

private:
    SurgeConfig cfg_;
};

}  // namespace overflow
