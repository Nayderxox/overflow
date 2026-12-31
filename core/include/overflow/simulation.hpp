#pragma once

#include "overflow/astar.hpp"
#include "overflow/grid.hpp"
#include "overflow/hungarian.hpp"
#include "overflow/physiology.hpp"
#include "overflow/sql_logger.hpp"
#include "overflow/surge_generator.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace overflow {

enum class PatientStage : std::uint8_t {
    WaitingTriage = 0,
    InCare = 1,
    WaitingLab = 2,
    InIcu = 3,
    Discharged = 4,
    Deceased = 5,
};

struct PatientEntity {
    int id{0};
    Pathology pathology{Pathology::StableObservation};
    PatientStage stage{PatientStage::WaitingTriage};
    WardType ward{WardType::AeTriage};
    GridPos pos{4, 15};
    PhysiologyState phys{};
    int news2{0};
    int peak_news2{0};
    PatientAcuity acuity{PatientAcuity::Stable};
    double arrival_min{0.0};
    double discharge_min{-1.0};
    double wait_min{0.0};
    double care_progress_min{0.0};
    double lab_wait_min{0.0};
    bool lab_required{false};
    bool lab_flagged{false};
    bool lab_completed{false};
    bool lab_delayed{false};
    bool automation_bias_miss{false};
    int assigned_staff_id{-1};
    WardType manual_target_ward{WardType::Wall};
};

struct StaffEntity {
    int id{0};
    std::string role{"CLINICIAN"};
    GridPos pos{10, 10};
    std::vector<GridPos> path{};
    std::size_t path_idx{0};
    int target_patient_id{-1};
    double busy_remaining_min{0.0};
};

struct LabSlideEntity {
    int slide_id{0};
    int patient_id{0};
    Pathology pathology{Pathology::StableObservation};
    bool abnormal{false};
    bool ml_flagged_manual{false};
    bool false_negative_risk{false};
    double submitted_min{0.0};
    bool resolved{false};
    bool skipped_in_surge{false};
};

class Simulation {
public:
    explicit Simulation(std::uint64_t seed = 42, bool use_autopilot = true);

    void reset(std::uint64_t seed, bool use_autopilot);
    void step(double dt_min);
    void set_autopilot(bool enabled);
    void trigger_surge(double amplitude_per_hr = 10.0, double sigma_min = 35.0);

    // Commands: {"action":"skip_flagged_lab"} | {"action":"review_lab"} |
    //           {"action":"dose_patient","patient_id":1,"dose_rate":0.22} |
    //           {"action":"assign_patient","patient_id":1,"ward":"ICU"} |
    //           {"action":"toggle_autopilot","enabled":true} |
    //           {"action":"trigger_surge","amplitude":10.0}
    std::string execute_command_json(std::string_view cmd_json);

    [[nodiscard]] std::string snapshot_json() const;
    [[nodiscard]] BenchmarkMetrics run_metrics(std::string_view controller_mode, double duration_hours) const;

    [[nodiscard]] const HospitalGrid& grid() const { return grid_; }
    [[nodiscard]] const std::vector<PatientEntity>& patients() const { return patients_; }
    [[nodiscard]] const std::vector<StaffEntity>& staff() const { return staff_; }
    [[nodiscard]] const std::vector<LabSlideEntity>& lab_queue() const { return lab_queue_; }
    [[nodiscard]] double sim_time_min() const { return sim_time_min_; }
    [[nodiscard]] bool autopilot_enabled() const { return autopilot_; }
    [[nodiscard]] int automation_bias_misses() const { return automation_bias_misses_; }
    [[nodiscard]] double p95_path_cost() const;

    void attach_logger(SqlLogger* logger, std::int64_t shift_id);
    void flush_patients_to_sql() const;
    [[nodiscard]] int ward_capacity(WardType w) const;
    [[nodiscard]] int occupied_beds(WardType w) const;

private:
    void spawn_due_arrivals();
    void update_congestion_map();
    void dispatch_staff();
    void dispatch_fifo();
    void dispatch_autopilot();
    void advance_staff(double dt_min);
    void advance_lab(double dt_min);
    void advance_patients(double dt_min);
    [[nodiscard]] WardType select_destination_ward(const PatientEntity& p, bool allow_overflow) const;
    void log_sim_event(
        std::string_view event_type,
        std::string_view ward,
        int patient_id,
        int staff_id,
        std::string_view severity,
        std::string_view payload_json
    );

    std::uint64_t seed_{42};
    bool autopilot_{true};
    double sim_time_min_{0.0};
    double last_vitals_log_min_{-100.0};
    int next_patient_id_{1};
    int next_slide_id_{1};
    int automation_bias_misses_{0};
    int lab_analysers_{2};
    int lab_manual_desks_{1};

    HospitalGrid grid_;
    NHPPSurgeGenerator surge_gen_;
    std::vector<ArrivalEvent> scheduled_arrivals_;
    std::size_t arrival_cursor_{0};

    std::vector<PatientEntity> patients_;
    std::vector<StaffEntity> staff_;
    std::vector<LabSlideEntity> lab_queue_;
    std::vector<double> path_costs_;

    SqlLogger* logger_{nullptr};
    std::int64_t shift_id_{-1};
};

class BenchmarkRunner {
public:
    struct ComparisonReport {
        BenchmarkMetrics human_fifo{};
        BenchmarkMetrics autopilot{};
        double score_delta{0.0};
        bool autopilot_won{false};
    };

    static ComparisonReport run_comparison(
        std::uint64_t seed,
        double duration_hours = 8.0,
        double dt_min = 2.0,
        SqlLogger* logger = nullptr
    );

    static std::string to_json(const ComparisonReport& report);
};

}  // namespace overflow
