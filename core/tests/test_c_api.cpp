#include "overflow/c_api.h"

#include <cstring>
#include <iostream>
#include <limits>
#include <string>

int main() {
    // Adversarial null-handle checks
    overflow_step(nullptr, 2.0);
    overflow_set_autopilot(nullptr, 1);
    overflow_trigger_surge(nullptr, 5.0, 10.0);
    const std::string null_snap = overflow_snapshot_json(nullptr);
    const std::string null_cmd = overflow_command_json(nullptr, R"({"action":"review_lab"})");
    if (null_snap.find("null_handle") == std::string::npos ||
        null_cmd.find("null_handle") == std::string::npos) {
        std::cerr << "FAIL: null handle must return error json\n";
        return 1;
    }

    auto* sim = overflow_create(2026ULL, 0);
    if (!sim) {
        std::cerr << "FAIL: overflow_create returned null\n";
        return 1;
    }

    // Non-finite / negative dt & surge inputs must be ignored without corrupting state
    overflow_step(sim, -5.0);
    overflow_step(sim, std::numeric_limits<double>::quiet_NaN());
    overflow_trigger_surge(sim, -10.0, -5.0);

    for (int i = 0; i < 20; ++i) {
        overflow_step(sim, 2.0);
    }

    overflow_trigger_surge(sim, 12.0, 25.0);
    overflow_step(sim, 5.0);

    // Malformed / unknown command safety
    const std::string bad_cmd = overflow_command_json(sim, "{not-valid-json");
    if (bad_cmd.find(R"("ok":false)") == std::string::npos) {
        std::cerr << "FAIL: unknown command must return ok:false: " << bad_cmd << "\n";
        overflow_destroy(sim);
        return 1;
    }

    // Manual interactive patient ward assignment (assign_patient)
    const std::string assign_bad = overflow_command_json(sim, R"({"action":"assign_patient","patient_id":1,"ward":"BOGUS"})");
    if (assign_bad.find("invalid_ward") == std::string::npos) {
        std::cerr << "FAIL: invalid ward should be rejected: " << assign_bad << "\n";
        overflow_destroy(sim);
        return 1;
    }

    const std::string cmd = overflow_command_json(sim, R"({"action":"toggle_autopilot","enabled":true})");
    if (cmd.find(R"("ok":true)") == std::string::npos) {
        std::cerr << "FAIL: command json invalid: " << cmd << "\n";
        overflow_destroy(sim);
        return 1;
    }

    const std::string snap = overflow_snapshot_json(sim);
    if (snap.find(R"("patients")") == std::string::npos ||
        snap.find(R"("staff")") == std::string::npos ||
        snap.find(R"("congestion")") == std::string::npos ||
        snap.find(R"("lab_slides")") == std::string::npos) {
        std::cerr << "FAIL: snapshot json missing required fields: " << snap << "\n";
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
    std::cout << "C ABI adversarial + round-trip test PASSED\n";
    return 0;
}
