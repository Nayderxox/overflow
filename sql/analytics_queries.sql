-- Overflow Analytical Views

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
