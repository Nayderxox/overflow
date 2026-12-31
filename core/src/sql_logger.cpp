#include "overflow/sql_logger.hpp"

#include <sqlite3.h>

#include <iostream>

namespace overflow {

namespace {

constexpr const char* kEmbeddedSchemaSql = R"SQL(
PRAGMA foreign_keys = ON;
PRAGMA journal_mode = WAL;

CREATE TABLE IF NOT EXISTS shifts (
    shift_id        INTEGER PRIMARY KEY AUTOINCREMENT,
    seed            INTEGER NOT NULL,
    controller_mode TEXT    NOT NULL CHECK (controller_mode IN ('HUMAN_FIFO', 'AUTOPILOT', 'MANUAL')),
    duration_hours  REAL    NOT NULL,
    started_at_utc  TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now')),
    notes           TEXT
);

CREATE TABLE IF NOT EXISTS patients (
    patient_id           INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id             INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    external_id          INTEGER NOT NULL,
    pathology            TEXT    NOT NULL,
    arrival_min          REAL    NOT NULL,
    discharge_min        REAL,
    outcome              TEXT    NOT NULL CHECK (outcome IN ('ACTIVE', 'DISCHARGED', 'CRITICAL', 'DECEASED')),
    peak_news2           INTEGER NOT NULL DEFAULT 0 CHECK (peak_news2 BETWEEN 0 AND 20),
    final_damage         REAL    NOT NULL DEFAULT 0.0,
    lab_required         INTEGER NOT NULL DEFAULT 0 CHECK (lab_required IN (0, 1)),
    lab_delayed          INTEGER NOT NULL DEFAULT 0 CHECK (lab_delayed IN (0, 1)),
    automation_bias_miss INTEGER NOT NULL DEFAULT 0 CHECK (automation_bias_miss IN (0, 1)),
    UNIQUE (shift_id, external_id)
);

CREATE TABLE IF NOT EXISTS shift_events (
    event_id       INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id       INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    sim_time_min   REAL    NOT NULL,
    event_type     TEXT    NOT NULL,
    ward           TEXT,
    patient_ext_id INTEGER,
    staff_id       INTEGER,
    severity       TEXT    NOT NULL DEFAULT 'INFO' CHECK (severity IN ('INFO', 'WARN', 'CRITICAL')),
    payload_json   TEXT    NOT NULL DEFAULT '{}'
);

CREATE TABLE IF NOT EXISTS vitals_snapshots (
    snapshot_id    INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id       INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    sim_time_min   REAL    NOT NULL,
    patient_ext_id INTEGER NOT NULL,
    c1             REAL    NOT NULL,
    c2             REAL    NOT NULL,
    damage         REAL    NOT NULL,
    spo2           REAL    NOT NULL,
    hr             REAL    NOT NULL,
    news2          INTEGER NOT NULL CHECK (news2 BETWEEN 0 AND 20),
    ward           TEXT    NOT NULL
);

CREATE TABLE IF NOT EXISTS lab_slides (
    slide_id          INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id          INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    patient_ext_id    INTEGER NOT NULL,
    submitted_min     REAL    NOT NULL,
    reviewed_min      REAL,
    ground_truth      TEXT    NOT NULL,
    predicted_class   TEXT    NOT NULL,
    confidence        REAL    NOT NULL CHECK (confidence BETWEEN 0.0 AND 1.0),
    entropy           REAL    NOT NULL CHECK (entropy >= 0.0),
    bald_mi           REAL    NOT NULL CHECK (bald_mi >= 0.0),
    flagged_manual    INTEGER NOT NULL DEFAULT 0 CHECK (flagged_manual IN (0, 1)),
    skipped_in_surge  INTEGER NOT NULL DEFAULT 0 CHECK (skipped_in_surge IN (0, 1)),
    false_negative    INTEGER NOT NULL DEFAULT 0 CHECK (false_negative IN (0, 1)),
    queue_depth       INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS benchmark_runs (
    run_id            INTEGER PRIMARY KEY AUTOINCREMENT,
    seed              INTEGER NOT NULL,
    controller_mode   TEXT    NOT NULL CHECK (controller_mode IN ('HUMAN_FIFO', 'AUTOPILOT')),
    duration_hours    REAL    NOT NULL,
    total_arrivals    INTEGER NOT NULL,
    discharged_count  INTEGER NOT NULL,
    critical_count    INTEGER NOT NULL,
    mean_wait_min     REAL    NOT NULL,
    mean_news2        REAL    NOT NULL,
    mean_damage       REAL    NOT NULL,
    p95_path_cost     REAL    NOT NULL,
    automation_misses INTEGER NOT NULL DEFAULT 0,
    score             REAL    NOT NULL,
    created_at_utc    TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))
);

CREATE INDEX IF NOT EXISTS idx_shift_events_shift_time ON shift_events(shift_id, sim_time_min);
CREATE INDEX IF NOT EXISTS idx_shift_events_type ON shift_events(event_type);
CREATE INDEX IF NOT EXISTS idx_vitals_shift_time ON vitals_snapshots(shift_id, sim_time_min);
CREATE INDEX IF NOT EXISTS idx_lab_slides_shift ON lab_slides(shift_id, skipped_in_surge);
CREATE INDEX IF NOT EXISTS idx_benchmark_seed_mode ON benchmark_runs(seed, controller_mode);

CREATE VIEW IF NOT EXISTS v_ward_bottlenecks AS
SELECT
    e.shift_id,
    COALESCE(e.ward, 'UNASSIGNED') AS ward,
    COUNT(*) AS total_events,
    SUM(CASE WHEN e.event_type IN ('QUEUE_DELAY', 'LAB_BOTTLENECK', 'TRANSFER_BLOCKED') THEN 1 ELSE 0 END) AS bottleneck_events,
    SUM(CASE WHEN e.severity = 'CRITICAL' THEN 1 ELSE 0 END) AS critical_events,
    MIN(e.sim_time_min) AS first_event_min,
    MAX(e.sim_time_min) AS last_event_min
FROM shift_events e
GROUP BY e.shift_id, COALESCE(e.ward, 'UNASSIGNED');

CREATE VIEW IF NOT EXISTS v_automation_bias_impact AS
SELECT
    s.shift_id,
    s.seed,
    s.controller_mode,
    COUNT(l.slide_id) AS total_slides,
    SUM(l.flagged_manual) AS flagged_slides,
    SUM(l.skipped_in_surge) AS skipped_slides,
    SUM(CASE WHEN l.skipped_in_surge = 1 AND l.false_negative = 1 THEN 1 ELSE 0 END) AS missed_abnormal_slides,
    AVG(l.queue_depth) AS avg_queue_depth,
    AVG(CASE WHEN l.skipped_in_surge = 1 AND l.false_negative = 1 THEN p.final_damage END) AS avg_damage_missed,
    AVG(CASE WHEN l.skipped_in_surge = 0 THEN p.final_damage END) AS avg_damage_reviewed
FROM shifts s
LEFT JOIN lab_slides l ON l.shift_id = s.shift_id
LEFT JOIN patients p ON p.shift_id = l.shift_id AND p.external_id = l.patient_ext_id
GROUP BY s.shift_id, s.seed, s.controller_mode;

CREATE VIEW IF NOT EXISTS v_human_vs_autopilot AS
SELECT
    h.seed,
    h.duration_hours,
    h.discharged_count AS human_discharged,
    a.discharged_count AS autopilot_discharged,
    h.critical_count   AS human_critical,
    a.critical_count   AS autopilot_critical,
    h.mean_wait_min    AS human_mean_wait_min,
    a.mean_wait_min    AS autopilot_mean_wait_min,
    (h.mean_wait_min - a.mean_wait_min) AS wait_reduction_min,
    h.mean_damage      AS human_mean_damage,
    a.mean_damage      AS autopilot_mean_damage,
    h.score            AS human_score,
    a.score            AS autopilot_score,
    (a.score - h.score) AS score_delta
FROM benchmark_runs h
JOIN benchmark_runs a
  ON a.seed = h.seed
 AND a.duration_hours = h.duration_hours
WHERE h.controller_mode = 'HUMAN_FIFO'
  AND a.controller_mode = 'AUTOPILOT';
)SQL";

}  // namespace

SqlLogger::~SqlLogger() {
    close();
}

bool SqlLogger::open(const std::string& path) {
    close();
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        close();
        return false;
    }
    char* err = nullptr;
    const int rc = sqlite3_exec(db_, "PRAGMA foreign_keys = ON; PRAGMA journal_mode = WAL;", nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        sqlite3_free(err);
        return false;
    }
    return true;
}

void SqlLogger::close() {
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool SqlLogger::apply_schema_sql(std::string_view schema_sql) {
    if (!db_) return false;
    const std::string sql_copy(schema_sql);
    char* err = nullptr;
    const int rc = sqlite3_exec(db_, sql_copy.c_str(), nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool SqlLogger::apply_default_schema() {
    return apply_schema_sql(kEmbeddedSchemaSql);
}

std::int64_t SqlLogger::start_shift(
    std::uint64_t seed,
    std::string_view controller_mode,
    double duration_hours,
    std::string_view notes
) {
    if (!db_) return -1;
    constexpr const char* sql =
        "INSERT INTO shifts (seed, controller_mode, duration_hours, notes) VALUES (?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return -1;

    sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(seed));
    sqlite3_bind_text(stmt, 2, controller_mode.data(), static_cast<int>(controller_mode.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, duration_hours);
    sqlite3_bind_text(stmt, 4, notes.data(), static_cast<int>(notes.size()), SQLITE_TRANSIENT);

    std::int64_t shift_id = -1;
    if (sqlite3_step(stmt) == SQLITE_DONE) {
        shift_id = sqlite3_last_insert_rowid(db_);
    }
    sqlite3_finalize(stmt);
    return shift_id;
}

bool SqlLogger::log_event(
    std::int64_t shift_id,
    double sim_time_min,
    std::string_view event_type,
    std::string_view ward,
    int patient_ext_id,
    int staff_id,
    std::string_view severity,
    std::string_view payload_json
) {
    if (!db_ || shift_id < 0) return false;
    constexpr const char* sql =
        "INSERT INTO shift_events "
        "(shift_id, sim_time_min, event_type, ward, patient_ext_id, staff_id, severity, payload_json) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, shift_id);
    sqlite3_bind_double(stmt, 2, sim_time_min);
    sqlite3_bind_text(stmt, 3, event_type.data(), static_cast<int>(event_type.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, ward.data(), static_cast<int>(ward.size()), SQLITE_TRANSIENT);
    if (patient_ext_id >= 0) {
        sqlite3_bind_int(stmt, 5, patient_ext_id);
    } else {
        sqlite3_bind_null(stmt, 5);
    }
    if (staff_id >= 0) {
        sqlite3_bind_int(stmt, 6, staff_id);
    } else {
        sqlite3_bind_null(stmt, 6);
    }
    sqlite3_bind_text(stmt, 7, severity.data(), static_cast<int>(severity.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, payload_json.data(), static_cast<int>(payload_json.size()), SQLITE_TRANSIENT);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool SqlLogger::upsert_patient(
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
) {
    if (!db_ || shift_id < 0) return false;
    constexpr const char* sql =
        "INSERT INTO patients "
        "(shift_id, external_id, pathology, arrival_min, discharge_min, outcome, "
        "peak_news2, final_damage, lab_required, lab_delayed, automation_bias_miss) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(shift_id, external_id) DO UPDATE SET "
        "discharge_min = excluded.discharge_min, "
        "outcome = excluded.outcome, "
        "peak_news2 = excluded.peak_news2, "
        "final_damage = excluded.final_damage, "
        "lab_delayed = excluded.lab_delayed, "
        "automation_bias_miss = excluded.automation_bias_miss;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, shift_id);
    sqlite3_bind_int(stmt, 2, external_id);
    sqlite3_bind_text(stmt, 3, pathology.data(), static_cast<int>(pathology.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 4, arrival_min);
    if (discharge_min >= 0.0) {
        sqlite3_bind_double(stmt, 5, discharge_min);
    } else {
        sqlite3_bind_null(stmt, 5);
    }
    sqlite3_bind_text(stmt, 6, outcome.data(), static_cast<int>(outcome.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 7, peak_news2);
    sqlite3_bind_double(stmt, 8, final_damage);
    sqlite3_bind_int(stmt, 9, lab_required ? 1 : 0);
    sqlite3_bind_int(stmt, 10, lab_delayed ? 1 : 0);
    sqlite3_bind_int(stmt, 11, automation_bias_miss ? 1 : 0);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool SqlLogger::log_vitals_snapshot(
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
) {
    if (!db_ || shift_id < 0) return false;
    constexpr const char* sql =
        "INSERT INTO vitals_snapshots "
        "(shift_id, sim_time_min, patient_ext_id, c1, c2, damage, spo2, hr, news2, ward) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, shift_id);
    sqlite3_bind_double(stmt, 2, sim_time_min);
    sqlite3_bind_int(stmt, 3, patient_ext_id);
    sqlite3_bind_double(stmt, 4, c1);
    sqlite3_bind_double(stmt, 5, c2);
    sqlite3_bind_double(stmt, 6, damage);
    sqlite3_bind_double(stmt, 7, spo2);
    sqlite3_bind_double(stmt, 8, hr);
    sqlite3_bind_int(stmt, 9, news2);
    sqlite3_bind_text(stmt, 10, ward.data(), static_cast<int>(ward.size()), SQLITE_TRANSIENT);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool SqlLogger::log_lab_slide(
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
) {
    if (!db_ || shift_id < 0) return false;
    constexpr const char* sql =
        "INSERT INTO lab_slides "
        "(shift_id, patient_ext_id, submitted_min, reviewed_min, ground_truth, predicted_class, "
        "confidence, entropy, bald_mi, flagged_manual, skipped_in_surge, false_negative, queue_depth) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, shift_id);
    sqlite3_bind_int(stmt, 2, patient_ext_id);
    sqlite3_bind_double(stmt, 3, submitted_min);
    if (reviewed_min >= 0.0) {
        sqlite3_bind_double(stmt, 4, reviewed_min);
    } else {
        sqlite3_bind_null(stmt, 4);
    }
    sqlite3_bind_text(stmt, 5, ground_truth.data(), static_cast<int>(ground_truth.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, predicted_class.data(), static_cast<int>(predicted_class.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 7, confidence);
    sqlite3_bind_double(stmt, 8, entropy);
    sqlite3_bind_double(stmt, 9, bald_mi);
    sqlite3_bind_int(stmt, 10, flagged_manual ? 1 : 0);
    sqlite3_bind_int(stmt, 11, skipped_in_surge ? 1 : 0);
    sqlite3_bind_int(stmt, 12, false_negative ? 1 : 0);
    sqlite3_bind_int(stmt, 13, queue_depth);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool SqlLogger::log_benchmark(const BenchmarkMetrics& m) {
    if (!db_) return false;
    constexpr const char* sql =
        "INSERT INTO benchmark_runs "
        "(seed, controller_mode, duration_hours, total_arrivals, discharged_count, "
        "critical_count, mean_wait_min, mean_news2, mean_damage, p95_path_cost, automation_misses, score) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(m.seed));
    sqlite3_bind_text(stmt, 2, m.controller_mode.c_str(), static_cast<int>(m.controller_mode.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, m.duration_hours);
    sqlite3_bind_int(stmt, 4, m.total_arrivals);
    sqlite3_bind_int(stmt, 5, m.discharged_count);
    sqlite3_bind_int(stmt, 6, m.critical_count);
    sqlite3_bind_double(stmt, 7, m.mean_wait_min);
    sqlite3_bind_double(stmt, 8, m.mean_news2);
    sqlite3_bind_double(stmt, 9, m.mean_damage);
    sqlite3_bind_double(stmt, 10, m.p95_path_cost);
    sqlite3_bind_int(stmt, 11, m.automation_misses);
    sqlite3_bind_double(stmt, 12, m.score);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

std::int64_t SqlLogger::query_event_count(std::int64_t shift_id) const {
    if (!db_) return 0;
    constexpr const char* sql = "SELECT COUNT(*) FROM shift_events WHERE shift_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_int64(stmt, 1, shift_id);
    std::int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

std::int64_t SqlLogger::query_benchmark_count() const {
    if (!db_) return 0;
    constexpr const char* sql = "SELECT COUNT(*) FROM benchmark_runs;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
    std::int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

std::int64_t SqlLogger::query_patient_count(std::int64_t shift_id) const {
    if (!db_) return 0;
    constexpr const char* sql = "SELECT COUNT(*) FROM patients WHERE shift_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_int64(stmt, 1, shift_id);
    std::int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

std::int64_t SqlLogger::query_lab_slide_count(std::int64_t shift_id) const {
    if (!db_) return 0;
    constexpr const char* sql = "SELECT COUNT(*) FROM lab_slides WHERE shift_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
    sqlite3_bind_int64(stmt, 1, shift_id);
    std::int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

std::int64_t SqlLogger::query_view_row_count(std::string_view view_name) const {
    if (!db_) return 0;
    const char* sql = nullptr;
    if (view_name == "v_ward_bottlenecks") {
        sql = "SELECT COUNT(*) FROM v_ward_bottlenecks;";
    } else if (view_name == "v_automation_bias_impact") {
        sql = "SELECT COUNT(*) FROM v_automation_bias_impact;";
    } else if (view_name == "v_human_vs_autopilot") {
        sql = "SELECT COUNT(*) FROM v_human_vs_autopilot;";
    } else {
        return -1;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
    std::int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

}  // namespace overflow
