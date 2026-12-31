-- Overflow: UCL Hospital Logistics & Haematology Simulation Schema
-- SQLite3 (WAL mode recommended at connection open)

PRAGMA foreign_keys = ON;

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
    event_id      INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id      INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    sim_time_min  REAL    NOT NULL,
    event_type    TEXT    NOT NULL,
    ward          TEXT,
    patient_ext_id INTEGER,
    staff_id      INTEGER,
    severity      TEXT    NOT NULL DEFAULT 'INFO' CHECK (severity IN ('INFO', 'WARN', 'CRITICAL')),
    payload_json  TEXT    NOT NULL DEFAULT '{}'
);

CREATE TABLE IF NOT EXISTS vitals_snapshots (
    snapshot_id   INTEGER PRIMARY KEY AUTOINCREMENT,
    shift_id      INTEGER NOT NULL REFERENCES shifts(shift_id) ON DELETE CASCADE,
    sim_time_min  REAL    NOT NULL,
    patient_ext_id INTEGER NOT NULL,
    c1            REAL    NOT NULL,
    c2            REAL    NOT NULL,
    damage        REAL    NOT NULL,
    spo2          REAL    NOT NULL,
    hr            REAL    NOT NULL,
    news2         INTEGER NOT NULL CHECK (news2 BETWEEN 0 AND 20),
    ward          TEXT    NOT NULL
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
    run_id              INTEGER PRIMARY KEY AUTOINCREMENT,
    seed                INTEGER NOT NULL,
    controller_mode     TEXT    NOT NULL CHECK (controller_mode IN ('HUMAN_FIFO', 'AUTOPILOT')),
    duration_hours      REAL    NOT NULL,
    total_arrivals      INTEGER NOT NULL,
    discharged_count    INTEGER NOT NULL,
    critical_count      INTEGER NOT NULL,
    mean_wait_min       REAL    NOT NULL,
    mean_news2          REAL    NOT NULL,
    mean_damage         REAL    NOT NULL,
    p95_path_cost       REAL    NOT NULL,
    automation_misses   INTEGER NOT NULL DEFAULT 0,
    score               REAL    NOT NULL,
    created_at_utc      TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))
);

CREATE INDEX IF NOT EXISTS idx_shift_events_shift_time ON shift_events(shift_id, sim_time_min);
CREATE INDEX IF NOT EXISTS idx_shift_events_type ON shift_events(event_type);
CREATE INDEX IF NOT EXISTS idx_vitals_shift_time ON vitals_snapshots(shift_id, sim_time_min);
CREATE INDEX IF NOT EXISTS idx_lab_slides_shift ON lab_slides(shift_id, skipped_in_surge);
CREATE INDEX IF NOT EXISTS idx_benchmark_seed_mode ON benchmark_runs(seed, controller_mode);
