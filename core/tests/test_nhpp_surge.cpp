#include "overflow/surge_generator.hpp"

#include <cmath>
#include <iostream>
#include <numeric>
#include <vector>

using namespace overflow;

int main() {
    SurgeConfig cfg;
    cfg.base_rate_per_hr = 4.0;
    cfg.diurnal_amp_per_hr = 2.0;
    cfg.diurnal_phase_hr = 14.0;
    cfg.shocks.push_back(SurgeShock{600.0, 45.0, 6.0});
    cfg.shocks.push_back(SurgeShock{1080.0, 60.0, 4.5});

    NHPPSurgeGenerator gen(cfg);
    constexpr double t0 = 0.0;
    constexpr double t1 = 1440.0;  // 24 hours
    constexpr int runs = 500;

    const double expected_mean = gen.analytical_integral(t0, t1);
    std::vector<double> counts;
    counts.reserve(runs);

    for (int i = 0; i < runs; ++i) {
        const auto arrivals = gen.generate(t0, t1, 0xC0FFEEULL + static_cast<std::uint64_t>(i));
        counts.push_back(static_cast<double>(arrivals.size()));
    }

    const double sum = std::accumulate(counts.begin(), counts.end(), 0.0);
    const double emp_mean = sum / runs;

    double var_acc = 0.0;
    for (double c : counts) {
        const double diff = c - emp_mean;
        var_acc += diff * diff;
    }
    const double emp_var = var_acc / (runs - 1);
    const double fano = emp_var / emp_mean;
    const double rel_err = std::abs(emp_mean - expected_mean) / expected_mean;

    std::cout << "[NHPP] analytical_mean=" << expected_mean
              << " empirical_mean=" << emp_mean
              << " rel_err=" << (rel_err * 100.0) << "%"
              << " fano=" << fano << "\n";

    if (rel_err > 0.03) {
        std::cerr << "FAIL: empirical mean outside 3% of analytical integral\n";
        return 1;
    }
    if (fano < 0.85 || fano > 1.15) {
        std::cerr << "FAIL: Fano factor outside [0.85, 1.15]\n";
        return 1;
    }

    std::cout << "NHPP Lewis-Shedler surge oracle PASSED\n";
    return 0;
}
