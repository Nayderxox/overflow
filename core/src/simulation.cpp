#include "overflow/simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <sstream>

namespace overflow {

namespace {

WardType target_ward_for(Pathology p) {
    switch (p) {
        case Pathology::Sepsis:
        case Pathology::AcuteHaemorrhage:
            return WardType::AeResus;
        case Pathology::SickleCrisis:
        case Pathology::AcuteLeukaemia:
            return WardType::HaematologyWard;
        case Pathology::Pneumonia:
        case Pathology::StableObservation:
            return WardType::Amu;
    }
    return WardType::Amu;
}

std::string_view stage_name(PatientStage st) {
    switch (st) {
        case PatientStage::WaitingTriage: return "WAITING_TRIAGE";
        case PatientStage::InCare: return "IN_CARE";
        case PatientStage::WaitingLab: return "WAITING_LAB";
        case PatientStage::InIcu: return "IN_ICU";
        case PatientStage::Discharged: return "DISCHARGED";
        case PatientStage::Deceased: return "DECEASED";
    }
    return "UNKNOWN";
}

bool contains(std::string_view hay, std::string_view needle) {
    return hay.find(needle) != std::string_view::npos;
}

double extract_json_number(std::string_view s, std::string_view key, double fallback) {
    const auto pos = s.find(key);
    if (pos == std::string_view::npos) return fallback;
    const auto colon = s.find(':', pos + key.size());
    if (colon == std::string_view::npos) return fallback;
    std::size_t i = colon + 1;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    try {
        std::size_t consumed = 0;
        const double val = std::stod(std::string(s.substr(i)), &consumed);
        return consumed > 0 ? val : fallback;
    } catch (...) {
        return fallback;
    }
}

}  // namespace

Simulation::Simulation(std::uint64_t seed, bool use_autopilot)
    : grid_(HospitalGrid::make_uclh_default()) {
    reset(seed, use_autopilot);
}

void Simulation::reset(std::uint64_t seed, bool use_autopilot) {
    seed_ = seed;
    autopilot_ = use_autopilot;
    sim_time_min_ = 0.0;
    next_patient_id_ = 1;
    next_slide_id_ = 1;
    automation_bias_misses_ = 0;
    arrival_cursor_ = 0;

    grid_ = HospitalGrid::make_uclh_default();
    patients_.clear();
    lab_queue_.clear();
    path_costs_.clear();

    SurgeConfig scfg;
    scfg.base_rate_per_hr = 5.5;
    scfg.diurnal_amp_per_hr = 2.0;
    scfg.diurnal_phase_hr = 4.0;
    scfg.shocks.push_back(SurgeShock{180.0, 35.0, 7.0});
    surge_gen_ = NHPPSurgeGenerator(scfg);
    scheduled_arrivals_ = surge_gen_.generate(0.0, 1440.0, seed_);

    staff_.clear();
    const std::vector<std::pair<std::string, GridPos>> roster = {
        {"RESUS_DOCTOR", {5, 6}},
        {"HAEM_CONSULTANT", {14, 6}},
        {"AMU_REGISTRAR", {13, 13}},
        {"ICU_INTENSIVIST", {24, 6}},
        {"PORTER_A", {10, 9}},
        {"PORTER_B", {20, 10}},
    };
    int sid = 1;
    for (const auto& [role, pos] : roster) {
        staff_.push_back(StaffEntity{sid++, role, pos, {}, 0, -1, 0.0});
    }
}

void Simulation::attach_logger(SqlLogger* logger, std::int64_t shift_id) {
    logger_ = logger;
    shift_id_ = shift_id;
}

void Simulation::set_autopilot(bool enabled) {
    autopilot_ = enabled;
    log_sim_event("MODE_CHANGE", "SYSTEM", -1, -1, "INFO",
                  enabled ? R"({"autopilot":true})" : R"({"autopilot":false})");
}

void Simulation::trigger_surge(double amplitude_per_hr, double sigma_min) {
    const double center = sim_time_min_ + 20.0;
    surge_gen_.add_shock(SurgeShock{center, sigma_min, amplitude_per_hr});
    const auto extra = surge_gen_.generate(sim_time_min_, sim_time_min_ + 180.0, seed_ ^ static_cast<std::uint64_t>(sim_time_min_ * 31.0));
    for (const auto& e : extra) {
        if (e.time_min >= sim_time_min_) {
            scheduled_arrivals_.push_back(e);
        }
    }
    std::sort(scheduled_arrivals_.begin() + static_cast<std::ptrdiff_t>(arrival_cursor_),
              scheduled_arrivals_.end(),
              [](const ArrivalEvent& a, const ArrivalEvent& b) { return a.time_min < b.time_min; });
    log_sim_event("SURGE_TRIGGERED", "AE_TRIAGE", -1, -1, "WARN", R"({"status":"active"})");
}

void Simulation::spawn_due_arrivals() {
    const GridPos triage_anchor = grid_.anchor_for(WardType::AeTriage);
    while (arrival_cursor_ < scheduled_arrivals_.size() &&
           scheduled_arrivals_[arrival_cursor_].time_min <= sim_time_min_) {
        const auto& ev = scheduled_arrivals_[arrival_cursor_++];
        const auto& pcfg = get_pathology_config(ev.pathology);

        PatientEntity p;
        p.id = next_patient_id_++;
        p.pathology = ev.pathology;
        p.stage = PatientStage::WaitingTriage;
        p.ward = WardType::AeTriage;
        p.pos = GridPos{
            std::clamp(triage_anchor.x + (p.id % 3) - 1, 1, grid_.width() - 2),
            std::clamp(triage_anchor.y + ((p.id / 3) % 3) - 1, 1, grid_.height() - 2),
        };
        p.phys = PhysiologyState{0.0, 0.0, ev.initial_damage, pcfg.spo2_baseline, pcfg.hr_baseline};
        p.news2 = compute_news2(p.phys, pcfg);
        p.peak_news2 = p.news2;
        p.acuity = classify_acuity(p.phys, p.news2);
        p.arrival_min = ev.time_min;
        p.lab_required = pcfg.requires_blood_smear;
        p.lab_delayed = p.lab_required;

        if (p.lab_required) {
            const bool high_risk = (p.pathology == Pathology::AcuteLeukaemia || p.pathology == Pathology::SickleCrisis);
            LabSlideEntity slide;
            slide.slide_id = next_slide_id_++;
            slide.patient_id = p.id;
            slide.pathology = p.pathology;
            slide.abnormal = high_risk;
            slide.ml_flagged_manual = true;
            slide.false_negative_risk = high_risk && ((p.id % 3) != 0);
            slide.submitted_min = sim_time_min_;
            lab_queue_.push_back(slide);
            p.lab_flagged = true;
        }

        patients_.push_back(p);
        log_sim_event("PATIENT_ARRIVAL", "AE_TRIAGE", p.id, -1, "INFO", R"({"stage":"WAITING_TRIAGE"})");
    }
}

void Simulation::update_congestion_map() {
    grid_.clear_congestion();
    for (const auto& p : patients_) {
        if (p.stage == PatientStage::Discharged || p.stage == PatientStage::Deceased) continue;
        const double cur = grid_.congestion_at(p.pos.x, p.pos.y);
        grid_.set_congestion(p.pos.x, p.pos.y, cur + 1.5);
    }
}

void Simulation::dispatch_fifo() {
    for (auto& st : staff_) {
        if (st.busy_remaining_min > 0.0 || st.target_patient_id != -1) continue;
        for (auto& p : patients_) {
            if (p.stage == PatientStage::WaitingTriage && p.assigned_staff_id == -1) {
                const auto path = find_path_astar(grid_, st.pos, p.pos);
                if (path.found) {
                    st.path = path.path;
                    st.path_idx = 0;
                    st.target_patient_id = p.id;
                    p.assigned_staff_id = st.id;
                    path_costs_.push_back(path.total_cost);
                    break;
                }
            }
        }
    }
}

void Simulation::dispatch_autopilot() {
    std::vector<std::size_t> idle_staff;
    std::vector<std::size_t> waiting_patients;

    for (std::size_t i = 0; i < staff_.size(); ++i) {
        if (staff_[i].busy_remaining_min <= 0.0 && staff_[i].target_patient_id == -1) {
            idle_staff.push_back(i);
        }
    }
    for (std::size_t j = 0; j < patients_.size(); ++j) {
        const auto st = patients_[j].stage;
        if ((st == PatientStage::WaitingTriage || st == PatientStage::WaitingLab) &&
            patients_[j].assigned_staff_id == -1) {
            waiting_patients.push_back(j);
        }
    }
    if (idle_staff.empty() || waiting_patients.empty()) return;

    // Build cost matrix combining congestion-weighted A* travel cost and acuity urgency bonus
    std::vector<std::vector<double>> cost(idle_staff.size(), std::vector<double>(waiting_patients.size(), 1000.0));
    std::vector<std::vector<PathResult>> cached_paths(idle_staff.size(), std::vector<PathResult>(waiting_patients.size()));

    for (std::size_t i = 0; i < idle_staff.size(); ++i) {
        for (std::size_t j = 0; j < waiting_patients.size(); ++j) {
            const auto& p = patients_[waiting_patients[j]];
            auto res = find_path_astar(grid_, staff_[idle_staff[i]].pos, p.pos);
            cached_paths[i][j] = res;
            if (res.found) {
                const double urgency_discount =
                    static_cast<double>(p.news2) * 3.5 +
                    (p.pathology == Pathology::Sepsis ? 12.0 : 0.0) +
                    (p.pathology == Pathology::AcuteHaemorrhage ? 10.0 : 0.0) +
                    (p.lab_delayed ? 6.0 : 0.0);
                cost[i][j] = std::max(0.1, res.total_cost + 60.0 - urgency_discount);
            }
        }
    }

    const auto match = solve_hungarian(cost);
    for (std::size_t i = 0; i < idle_staff.size(); ++i) {
        const int col = match.assignment[i];
        if (col < 0) continue;
        const auto& path = cached_paths[i][static_cast<std::size_t>(col)];
        if (!path.found) continue;

        auto& st = staff_[idle_staff[i]];
        auto& p = patients_[waiting_patients[static_cast<std::size_t>(col)]];
        st.path = path.path;
        st.path_idx = 0;
        st.target_patient_id = p.id;
        p.assigned_staff_id = st.id;
        path_costs_.push_back(path.total_cost);

        log_sim_event("AUTOPILOT_DISPATCH", ward_name(p.ward), p.id, st.id, "INFO", R"({"solver":"hungarian_astar"})");
    }
}

void Simulation::dispatch_staff() {
    if (autopilot_) {
        dispatch_autopilot();
    } else {
        dispatch_fifo();
    }
}

void Simulation::advance_staff(double dt_min) {
    const std::size_t steps_per_tick = static_cast<std::size_t>(std::max(1.0, std::round(dt_min * 1.5)));
    for (auto& st : staff_) {
        if (st.busy_remaining_min > 0.0) {
            st.busy_remaining_min = std::max(0.0, st.busy_remaining_min - dt_min);
            continue;
        }
        if (st.target_patient_id == -1) continue;

        if (!st.path.empty() && st.path_idx + 1 < st.path.size()) {
            st.path_idx = std::min(st.path.size() - 1, st.path_idx + steps_per_tick);
            st.pos = st.path[st.path_idx];
        }

        if (st.path.empty() || st.path_idx + 1 >= st.path.size()) {
            // Reached target patient
            for (auto& p : patients_) {
                if (p.id == st.target_patient_id) {
                    const WardType dest = (p.acuity == PatientAcuity::Critical)
                        ? WardType::Icu
                        : target_ward_for(p.pathology);
                    p.ward = dest;
                    p.pos = grid_.anchor_for(dest);
                    p.stage = (dest == WardType::Icu) ? PatientStage::InIcu : PatientStage::InCare;
                    p.assigned_staff_id = -1;
                    st.busy_remaining_min = autopilot_ ? 4.0 : 9.0;
                    log_sim_event("PATIENT_TRANSFERRED", ward_name(dest), p.id, st.id, "INFO", R"({"status":"in_care"})");
                    break;
                }
            }
            st.target_patient_id = -1;
            st.path.clear();
            st.path_idx = 0;
        }
    }
}

void Simulation::advance_lab(double dt_min) {
    int capacity = lab_analysers_ + lab_manual_desks_;
    for (auto& slide : lab_queue_) {
        if (slide.resolved || capacity <= 0) continue;
        const double age = sim_time_min_ - slide.submitted_min;
        const double required_time = autopilot_ ? 14.0 : 28.0;
        if (age >= required_time || dt_min >= required_time) {
            slide.resolved = true;
            --capacity;
            for (auto& p : patients_) {
                if (p.id == slide.patient_id) {
                    p.lab_completed = true;
                    p.lab_delayed = false;
                    log_sim_event("LAB_REVIEWED", "HAEMATOLOGY_LAB", p.id, -1, "INFO", R"({"result":"confirmed"})");
                    break;
                }
            }
        }
    }
}

void Simulation::advance_patients(double dt_min) {
    for (auto& p : patients_) {
        if (p.stage == PatientStage::Discharged || p.stage == PatientStage::Deceased) continue;

        const auto& cfg = get_pathology_config(p.pathology);
        double dose_rate = 0.0;

        if (p.stage == PatientStage::WaitingTriage || p.stage == PatientStage::WaitingLab) {
            p.wait_min += dt_min;
        } else {
            p.care_progress_min += dt_min;
            dose_rate = cfg.therapeutic_dose_rate * (autopilot_ ? 1.05 : 0.78);
        }

        if (p.lab_required && !p.lab_completed && !p.automation_bias_miss) {
            p.lab_wait_min += dt_min;
            p.lab_delayed = p.lab_wait_min > 12.0;
        }

        step_physiology(p.phys, cfg, dose_rate, p.lab_delayed || p.automation_bias_miss, dt_min, 2);
        p.news2 = compute_news2(p.phys, cfg);
        p.peak_news2 = std::max(p.peak_news2, p.news2);
        p.acuity = classify_acuity(p.phys, p.news2);

        if (p.acuity == PatientAcuity::Deceased) {
            p.stage = PatientStage::Deceased;
            p.discharge_min = sim_time_min_;
            log_sim_event("PATIENT_DECEASED", ward_name(p.ward), p.id, -1, "CRITICAL", R"({"reason":"physiology"})");
        } else if ((p.stage == PatientStage::InCare || p.stage == PatientStage::InIcu) &&
                   p.care_progress_min >= (autopilot_ ? 36.0 : 52.0) &&
                   p.phys.d < 35.0 &&
                   (!p.lab_required || p.lab_completed || p.automation_bias_miss)) {
            p.stage = PatientStage::Discharged;
            p.ward = WardType::Discharge;
            p.pos = grid_.anchor_for(WardType::Discharge);
            p.discharge_min = sim_time_min_;
            log_sim_event("PATIENT_DISCHARGED", "DISCHARGE", p.id, -1, "INFO", R"({"outcome":"stable"})");
        }
    }
}

void Simulation::step(double dt_min) {
    if (dt_min <= 0.0) return;
    sim_time_min_ += dt_min;
    spawn_due_arrivals();
    update_congestion_map();
    dispatch_staff();
    advance_staff(dt_min);
    advance_lab(dt_min);
    advance_patients(dt_min);
}

std::string Simulation::execute_command_json(std::string_view cmd_json) {
    if (contains(cmd_json, "toggle_autopilot")) {
        const bool en = contains(cmd_json, "true") || !contains(cmd_json, "false");
        set_autopilot(en);
        return en ? R"({"ok":true,"autopilot":true})" : R"({"ok":true,"autopilot":false})";
    }
    if (contains(cmd_json, "trigger_surge")) {
        const double amp = extract_json_number(cmd_json, "amplitude", 10.0);
        const double sig = extract_json_number(cmd_json, "sigma", 35.0);
        trigger_surge(amp, sig);
        return R"({"ok":true,"surge_triggered":true})";
    }
    if (contains(cmd_json, "skip_flagged_lab")) {
        int skipped = 0;
        int misses = 0;
        for (auto& slide : lab_queue_) {
            if (!slide.resolved && slide.ml_flagged_manual) {
                slide.resolved = true;
                slide.skipped_in_surge = true;
                ++skipped;
                if (slide.abnormal || slide.false_negative_risk) {
                    ++misses;
                    ++automation_bias_misses_;
                    for (auto& p : patients_) {
                        if (p.id == slide.patient_id) {
                            p.automation_bias_miss = true;
                            p.lab_delayed = true;
                            log_sim_event("AUTOMATION_BIAS_MISS", "HAEMATOLOGY_LAB", p.id, -1, "CRITICAL",
                                          R"({"action":"skip_flagged_lab","false_negative":true})");
                            break;
                        }
                    }
                }
            }
        }
        std::ostringstream oss;
        oss << R"({"ok":true,"skipped":)" << skipped << R"(,"automation_bias_misses":)" << misses << "}";
        return oss.str();
    }
    if (contains(cmd_json, "review_lab")) {
        for (auto& slide : lab_queue_) {
            if (!slide.resolved) {
                slide.resolved = true;
                for (auto& p : patients_) {
                    if (p.id == slide.patient_id) {
                        p.lab_completed = true;
                        p.lab_delayed = false;
                        log_sim_event("MANUAL_LAB_REVIEW", "HAEMATOLOGY_LAB", p.id, -1, "INFO", R"({"reviewed":true})");
                        return R"({"ok":true,"reviewed":1})";
                    }
                }
            }
        }
        return R"({"ok":true,"reviewed":0})";
    }
    if (contains(cmd_json, "dose_patient")) {
        const int pid = static_cast<int>(extract_json_number(cmd_json, "patient_id", -1.0));
        const double dose = extract_json_number(cmd_json, "dose_rate", 0.18);
        for (auto& p : patients_) {
            if (p.id == pid) {
                const auto& cfg = get_pathology_config(p.pathology);
                step_physiology(p.phys, cfg, dose, p.lab_delayed || p.automation_bias_miss, 5.0, 4);
                p.news2 = compute_news2(p.phys, cfg);
                p.acuity = classify_acuity(p.phys, p.news2);
                return R"({"ok":true,"dosed":true})";
            }
        }
        return R"({"ok":false,"error":"patient_not_found"})";
    }
    return R"({"ok":false,"error":"unknown_command"})";
}

double Simulation::p95_path_cost() const {
    if (path_costs_.empty()) return 0.0;
    std::vector<double> sorted = path_costs_;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t idx = static_cast<std::size_t>(std::min(sorted.size() - 1, static_cast<std::size_t>(std::ceil(0.95 * sorted.size()) - 1)));
    return sorted[idx];
}

BenchmarkMetrics Simulation::run_metrics(std::string_view controller_mode, double duration_hours) const {
    BenchmarkMetrics m;
    m.seed = seed_;
    m.controller_mode = std::string(controller_mode);
    m.duration_hours = duration_hours;
    m.total_arrivals = static_cast<int>(patients_.size());
    m.automation_misses = automation_bias_misses_;
    m.p95_path_cost = p95_path_cost();

    double sum_wait = 0.0;
    double sum_news2 = 0.0;
    double sum_dmg = 0.0;
    for (const auto& p : patients_) {
        if (p.stage == PatientStage::Discharged) ++m.discharged_count;
        if (p.acuity == PatientAcuity::Critical || p.stage == PatientStage::Deceased) ++m.critical_count;
        sum_wait += p.wait_min;
        sum_news2 += static_cast<double>(p.news2);
        sum_dmg += p.phys.d;
    }

    if (!patients_.empty()) {
        const double denom = static_cast<double>(patients_.size());
        m.mean_wait_min = sum_wait / denom;
        m.mean_news2 = sum_news2 / denom;
        m.mean_damage = sum_dmg / denom;
    }

    // Composite clinical + logistics score (higher is better)
    m.score = 100.0
            + 3.0 * static_cast<double>(m.discharged_count)
            - 6.0 * static_cast<double>(m.critical_count)
            - 0.35 * m.mean_wait_min
            - 0.80 * m.mean_damage
            - 5.0 * static_cast<double>(m.automation_misses);
    return m;
}

std::string Simulation::snapshot_json() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);

    int pending_lab = 0;
    for (const auto& s : lab_queue_) {
        if (!s.resolved) ++pending_lab;
    }

    oss << "{"
        << "\"sim_time_min\":" << sim_time_min_ << ","
        << "\"seed\":" << seed_ << ","
        << "\"autopilot\":" << (autopilot_ ? "true" : "false") << ","
        << "\"grid_w\":" << grid_.width() << ","
        << "\"grid_h\":" << grid_.height() << ","
        << "\"pending_lab\":" << pending_lab << ","
        << "\"automation_bias_misses\":" << automation_bias_misses_ << ","
        << "\"patients\":[";

    for (std::size_t i = 0; i < patients_.size(); ++i) {
        const auto& p = patients_[i];
        if (i > 0) oss << ",";
        oss << "{"
            << "\"id\":" << p.id << ","
            << "\"x\":" << p.pos.x << ","
            << "\"y\":" << p.pos.y << ","
            << "\"pathology\":\"" << pathology_name(p.pathology) << "\","
            << "\"stage\":\"" << stage_name(p.stage) << "\","
            << "\"ward\":\"" << ward_name(p.ward) << "\","
            << "\"news2\":" << p.news2 << ","
            << "\"acuity\":\"" << acuity_name(p.acuity) << "\","
            << "\"d\":" << p.phys.d << ","
            << "\"spo2\":" << p.phys.spo2 << ","
            << "\"hr\":" << p.phys.hr << ","
            << "\"lab_delayed\":" << (p.lab_delayed ? "true" : "false") << ","
            << "\"bias_miss\":" << (p.automation_bias_miss ? "true" : "false")
            << "}";
    }
    oss << "],\"staff\":[";
    for (std::size_t i = 0; i < staff_.size(); ++i) {
        const auto& st = staff_[i];
        if (i > 0) oss << ",";
        oss << "{"
            << "\"id\":" << st.id << ","
            << "\"role\":\"" << st.role << "\","
            << "\"x\":" << st.pos.x << ","
            << "\"y\":" << st.pos.y << ","
            << "\"target\":" << st.target_patient_id
            << "}";
    }
    oss << "]}";
    return oss.str();
}

void Simulation::log_sim_event(
    std::string_view event_type,
    std::string_view ward,
    int patient_id,
    int staff_id,
    std::string_view severity,
    std::string_view payload_json
) {
    if (logger_ && shift_id_ >= 0) {
        logger_->log_event(shift_id_, sim_time_min_, event_type, ward, patient_id, staff_id, severity, payload_json);
    }
}

BenchmarkRunner::ComparisonReport BenchmarkRunner::run_comparison(
    std::uint64_t seed,
    double duration_hours,
    double dt_min,
    SqlLogger* logger
) {
    const double total_min = duration_hours * 60.0;
    const int steps = std::max(1, static_cast<int>(std::ceil(total_min / dt_min)));

    Simulation human(seed, false);
    Simulation auto_sim(seed, true);

    std::int64_t h_shift = -1;
    std::int64_t a_shift = -1;
    if (logger && logger->is_open()) {
        h_shift = logger->start_shift(seed, "HUMAN_FIFO", duration_hours, "benchmark");
        a_shift = logger->start_shift(seed, "AUTOPILOT", duration_hours, "benchmark");
        human.attach_logger(logger, h_shift);
        auto_sim.attach_logger(logger, a_shift);
    }

    for (int i = 0; i < steps; ++i) {
        human.step(dt_min);
        auto_sim.step(dt_min);
    }

    ComparisonReport report;
    report.human_fifo = human.run_metrics("HUMAN_FIFO", duration_hours);
    report.autopilot = auto_sim.run_metrics("AUTOPILOT", duration_hours);
    report.score_delta = report.autopilot.score - report.human_fifo.score;
    report.autopilot_won = report.autopilot.score > report.human_fifo.score;

    if (logger && logger->is_open()) {
        logger->log_benchmark(report.human_fifo);
        logger->log_benchmark(report.autopilot);
    }

    return report;
}

std::string BenchmarkRunner::to_json(const ComparisonReport& r) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    auto write_m = [&](const BenchmarkMetrics& m) {
        oss << "{"
            << "\"seed\":" << m.seed << ","
            << "\"mode\":\"" << m.controller_mode << "\","
            << "\"arrivals\":" << m.total_arrivals << ","
            << "\"discharged\":" << m.discharged_count << ","
            << "\"critical\":" << m.critical_count << ","
            << "\"mean_wait_min\":" << m.mean_wait_min << ","
            << "\"mean_news2\":" << m.mean_news2 << ","
            << "\"mean_damage\":" << m.mean_damage << ","
            << "\"p95_path_cost\":" << m.p95_path_cost << ","
            << "\"automation_misses\":" << m.automation_misses << ","
            << "\"score\":" << m.score
            << "}";
    };
    oss << "{\"human_fifo\":";
    write_m(r.human_fifo);
    oss << ",\"autopilot\":";
    write_m(r.autopilot);
    oss << ",\"score_delta\":" << r.score_delta
        << ",\"autopilot_won\":" << (r.autopilot_won ? "true" : "false")
        << "}";
    return oss.str();
}

}  // namespace overflow
