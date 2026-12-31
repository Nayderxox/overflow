#pragma once

#include <cstdint>
#include <string>
#include <string_view>

struct sqlite3;

namespace overflow {

struct BenchmarkMetrics {
    std::uint64_t seed{0};
    std::string controller_mode{"HUMAN_FIFO"};
    double duration_hours{8.0};
    int total_arrivals{0};
    int discharged_count{0};
    int critical_count{0};
    double mean_wait_min{0.0};
    double mean_news2{0.0};
    double mean_damage{0.0};
    double p95_path_cost{0.0};
    int automation_misses{0};
    double score{0.0};
};

class SqlLogger {
public:
    SqlLogger() = default;
    ~SqlLogger();

    SqlLogger(const SqlLogger&) = delete;
    SqlLogger& operator=(const SqlLogger&) = delete;

    bool open(const std::string& path);
    void close();
    [[nodiscard]] bool is_open() const { return db_ != nullptr; }

    bool apply_schema_sql(std::string_view schema_sql);
    bool apply_default_schema();

    std::int64_t start_shift(
        std::uint64_t seed,
        std::string_view controller_mode,
        double duration_hours,
        std::string_view notes = ""
    );

    bool log_event(
        std::int64_t shift_id,
        double sim_time_min,
        std::string_view event_type,
        std::string_view ward,
        int patient_ext_id,
        int staff_id,
        std::string_view severity,
        std::string_view payload_json
    );

    bool upsert_patient(
        std::int64_t shift_id,
        int external_id,
        std::string_view pathology,
        double arrival_min,
        double discharge_min,
        std::string_view outcome,
        int peak_news2,
        double final_damage,
        bool lab_required,
        bool lab_delayed,
        bool automation_bias_miss
    );

    bool log_vitals_snapshot(
        std::int64_t shift_id,
        double sim_time_min,
        int patient_ext_id,
        double c1,
        double c2,
        double damage,
        double spo2,
        double hr,
        int news2,
        std::string_view ward
    );

    bool log_lab_slide(
        std::int64_t shift_id,
        int patient_ext_id,
        double submitted_min,
        double reviewed_min,
        std::string_view ground_truth,
        std::string_view predicted_class,
        double confidence,
        double entropy,
        double bald_mi,
        bool flagged_manual,
        bool skipped_in_surge,
        bool false_negative,
        int queue_depth
    );

    bool log_benchmark(const BenchmarkMetrics& m);

    [[nodiscard]] std::int64_t query_event_count(std::int64_t shift_id) const;
    [[nodiscard]] std::int64_t query_benchmark_count() const;
    [[nodiscard]] std::int64_t query_patient_count(std::int64_t shift_id) const;
    [[nodiscard]] std::int64_t query_lab_slide_count(std::int64_t shift_id) const;
    [[nodiscard]] std::int64_t query_view_row_count(std::string_view view_name) const;

private:
    sqlite3* db_{nullptr};
};

}  // namespace overflow
