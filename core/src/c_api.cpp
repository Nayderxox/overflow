#include "overflow/c_api.h"
#include "overflow/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <string>

struct overflow_sim_handle {
    overflow::Simulation sim;
    std::string last_json;

    overflow_sim_handle(uint64_t seed, bool autopilot)
        : sim(seed, autopilot) {}
};

extern "C" {

overflow_sim_handle* overflow_create(uint64_t seed, int autopilot_enabled) {
    return new overflow_sim_handle(seed, autopilot_enabled != 0);
}

void overflow_destroy(overflow_sim_handle* handle) {
    delete handle;
}

void overflow_step(overflow_sim_handle* handle, double dt_min) {
    if (!handle) return;
    handle->sim.step(dt_min);
}

void overflow_set_autopilot(overflow_sim_handle* handle, int enabled) {
    if (!handle) return;
    handle->sim.set_autopilot(enabled != 0);
}

void overflow_trigger_surge(overflow_sim_handle* handle, double amplitude_per_hr, double sigma_min) {
    if (!handle) return;
    if (!std::isfinite(amplitude_per_hr) || !std::isfinite(sigma_min)) return;
    handle->sim.trigger_surge(std::max(0.0, amplitude_per_hr), std::max(1.0, sigma_min));
}

const char* overflow_command_json(overflow_sim_handle* handle, const char* cmd_json) {
    if (!handle) return R"({"ok":false,"error":"null_handle"})";
    handle->last_json = handle->sim.execute_command_json(cmd_json ? cmd_json : "");
    return handle->last_json.c_str();
}

const char* overflow_snapshot_json(overflow_sim_handle* handle) {
    if (!handle) return R"({"ok":false,"error":"null_handle"})";
    handle->last_json = handle->sim.snapshot_json();
    return handle->last_json.c_str();
}

const char* overflow_run_benchmark_json(uint64_t seed, double duration_hours) {
    thread_local std::string bench_json;
    const double safe_hours = std::isfinite(duration_hours)
        ? std::clamp(duration_hours, 0.5, 48.0)
        : 6.0;
    const auto report = overflow::BenchmarkRunner::run_comparison(seed, safe_hours);
    bench_json = overflow::BenchmarkRunner::to_json(report);
    return bench_json.c_str();
}

}  // extern "C"
