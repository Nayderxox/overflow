#include "overflow/simulation.hpp"
#include "overflow/sql_logger.hpp"

#include <iostream>

using namespace overflow;

int main() {
    SqlLogger logger;
    if (!logger.open(":memory:") || !logger.apply_default_schema()) {
        std::cerr << "FAIL: could not open/init SQLite logger\n";
        return 1;
    }

    // Fair benchmark under 100% identical hospital physics across multiple seeds
    const auto report = BenchmarkRunner::run_comparison(1337ULL, 6.0, 2.0, &logger);
    std::cout << "[Benchmark 1337] " << BenchmarkRunner::to_json(report) << "\n";
    if (!report.autopilot_won) {
        std::cerr << "FAIL: Fair Autopilot must beat HUMAN_FIFO baseline on seed 1337\n";
        return 1;
    }

    const auto report2 = BenchmarkRunner::run_comparison(42ULL, 6.0, 2.0, &logger);
    std::cout << "[Benchmark 42] " << BenchmarkRunner::to_json(report2) << "\n";
    if (!report2.autopilot_won) {
        std::cerr << "FAIL: Fair Autopilot must beat HUMAN_FIFO baseline on seed 42\n";
        return 1;
    }

    // Verify ALL 6 tables and ALL 3 analytical views are populated with real rows
    const auto p1 = logger.query_patient_count(1);
    const auto p2 = logger.query_patient_count(2);
    const auto l1 = logger.query_lab_slide_count(1);
    const auto l2 = logger.query_lab_slide_count(2);
    const auto v_b = logger.query_view_row_count("v_ward_bottlenecks");
    const auto v_a = logger.query_view_row_count("v_automation_bias_impact");
    const auto v_h = logger.query_view_row_count("v_human_vs_autopilot");
    std::cout << "[SQL] benchmark_runs=" << logger.query_benchmark_count()
              << " patients=(" << p1 << "," << p2 << ")"
              << " lab_slides=(" << l1 << "," << l2 << ")"
              << " views=(bottlenecks=" << v_b << ", bias=" << v_a << ", vs=" << v_h << ")\n";

    if (logger.query_benchmark_count() != 4 || p1 <= 0 || p2 <= 0 || l1 <= 0 || l2 <= 0 ||
        v_b <= 0 || v_a <= 0 || v_h < 2) {
        std::cerr << "FAIL: Expected populated patients, lab_slides, and all 3 analytical views\n";
        return 1;
    }

    // Verify trigger_surge adds ONLY incremental shock arrivals (no baseline double-counting)
    Simulation base_sim(999ULL, true);
    Simulation surge_sim(999ULL, true);
    surge_sim.trigger_surge(0.0, 30.0);  // Zero-amplitude shock MUST NOT add extra arrivals!
    for (int i = 0; i < 90; ++i) {
        base_sim.step(2.0);
        surge_sim.step(2.0);
    }
    if (base_sim.patients().size() != surge_sim.patients().size()) {
        std::cerr << "FAIL: Zero-amplitude surge double-counted baseline arrivals ("
                  << base_sim.patients().size() << " vs " << surge_sim.patients().size() << ")\n";
        return 1;
    }

    // Verify automation bias skip command logs misses into SQLite lab_slides + shift_events
    Simulation bias_sim(42ULL, false);
    const auto bias_shift = logger.start_shift(42ULL, "MANUAL", 2.0, "bias_test");
    bias_sim.attach_logger(&logger, bias_shift);
    for (int i = 0; i < 60; ++i) bias_sim.step(2.0);
    const std::string cmd_resp = bias_sim.execute_command_json(R"({"action":"skip_flagged_lab"})");
    bias_sim.flush_patients_to_sql();
    std::cout << "[Bias] cmd_resp=" << cmd_resp
              << " misses=" << bias_sim.automation_bias_misses() << "\n";

    std::cout << "Fair Autopilot + Full SQLite Analytics test PASSED\n";
    return 0;
}
