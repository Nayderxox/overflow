#include "overflow/c_api.h"

#include <cstring>
#include <iostream>
#include <string>

int main() {
    auto* sim = overflow_create(2026ULL, 1);
    if (!sim) {
        std::cerr << "FAIL: overflow_create returned null\n";
        return 1;
    }

    for (int i = 0; i < 20; ++i) {
        overflow_step(sim, 2.0);
    }

    overflow_trigger_surge(sim, 12.0, 25.0);
    overflow_set_autopilot(sim, 0);
    overflow_step(sim, 5.0);

    const std::string cmd = overflow_command_json(sim, R"({"action":"toggle_autopilot","enabled":true})");
    if (cmd.find(R"("ok":true)") == std::string::npos) {
        std::cerr << "FAIL: command json invalid: " << cmd << "\n";
        overflow_destroy(sim);
        return 1;
    }

    const std::string snap = overflow_snapshot_json(sim);
    if (snap.find(R"("patients")") == std::string::npos || snap.find(R"("staff")") == std::string::npos) {
        std::cerr << "FAIL: snapshot json invalid: " << snap << "\n";
        overflow_destroy(sim);
        return 1;
    }

    const std::string bench = overflow_run_benchmark_json(99ULL, 4.0);
    if (bench.find(R"("autopilot_won":true)") == std::string::npos) {
        std::cerr << "FAIL: benchmark json did not confirm autopilot win: " << bench << "\n";
        overflow_destroy(sim);
        return 1;
    }

    overflow_destroy(sim);
    std::cout << "C ABI round-trip test PASSED\n";
    return 0;
}
