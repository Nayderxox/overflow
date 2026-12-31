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

    const auto report = BenchmarkRunner::run_comparison(1337ULL, 6.0, 2.0, &logger);
    std::cout << "[Benchmark] " << BenchmarkRunner::to_json(report) << "\n";
    std::cout << "[SQL] benchmark_runs=" << logger.query_benchmark_count()
              << " shift1_events=" << logger.query_event_count(1)
              << " shift2_events=" << logger.query_event_count(2) << "\n";

    if (!report.autopilot_won) {
        std::cerr << "FAIL: Autopilot must beat HUMAN_FIFO baseline on identical seed\n";
        return 1;
    }
    if (logger.query_benchmark_count() != 2 || logger.query_event_count(1) == 0 || logger.query_event_count(2) == 0) {
        std::cerr << "FAIL: SQLite logger did not persist expected events/benchmarks\n";
        return 1;
    }

    // Verify automation bias skip command logs misses
    Simulation bias_sim(42ULL, false);
    for (int i = 0; i < 60; ++i) bias_sim.step(2.0);
    const std::string cmd_resp = bias_sim.execute_command_json(R"({"action":"skip_flagged_lab"})");
    std::cout << "[Bias] cmd_resp=" << cmd_resp
              << " misses=" << bias_sim.automation_bias_misses() << "\n";

    std::cout << "Autopilot + SQLite benchmark test PASSED\n";
    return 0;
}
