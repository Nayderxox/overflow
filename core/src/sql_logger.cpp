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

}  // namespace overflow
