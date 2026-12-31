#include "overflow/physiology.hpp"

#include "overflow/rk4.hpp"

#include <algorithm>
#include <cmath>

namespace overflow {

namespace {

// Two-compartment IV PK/PD + Hill E_max + toxicity profiles per acute UCLH pathology
constexpr std::array<PathologyConfig, 6> kPathologyConfigs = {{
    // Sepsis: aggressive untreated deterioration, high benefit from timely antibiotic IV
    {Pathology::Sepsis, "SEPSIS", false,
     0.018, 0.014, 0.010,
     1.35, 3.8, 1.8, 18.0, 0.085,
     0.95, 1.0, 0.14,
     96.5, 86.0, 0.22, 0.95, 0.18},

    // Sickle Crisis: requires blood smear confirmation; delayed diagnosis worsens hypoxia/pain damage
    {Pathology::SickleCrisis, "SICKLE_CRISIS", true,
     0.020, 0.015, 0.012,
     1.05, 4.2, 1.6, 16.0, 0.075,
     0.58, 1.85, 0.10,
     96.0, 82.0, 0.25, 0.85, 0.18},

    // Acute Haemorrhage: rapid shock trajectory
    {Pathology::AcuteHaemorrhage, "ACUTE_HAEMORRHAGE", false,
     0.022, 0.016, 0.011,
     1.20, 3.5, 1.5, 19.0, 0.070,
     0.85, 1.0, 0.12,
     96.0, 90.0, 0.20, 1.05, 0.18},

    // Acute Leukaemia: acute haematology smear critical; high lab_delay_multiplier
    {Pathology::AcuteLeukaemia, "ACUTE_LEUKAEMIA", true,
     0.016, 0.012, 0.009,
     1.10, 4.5, 1.7, 15.0, 0.095,
     0.65, 2.25, 0.09,
     96.5, 84.0, 0.21, 0.90, 0.16},

    // Pneumonia: moderate hypoxia drift
    {Pathology::Pneumonia, "PNEUMONIA", false,
     0.021, 0.014, 0.011,
     0.95, 3.6, 1.5, 18.0, 0.065,
     0.48, 1.0, 0.11,
     95.5, 80.0, 0.24, 0.78, 0.16},

    // Stable Observation: low baseline deterioration
    {Pathology::StableObservation, "STABLE_OBSERVATION", false,
     0.025, 0.015, 0.012,
     0.60, 4.0, 1.4, 16.0, 0.060,
     0.06, 1.0, 0.16,
     98.0, 72.0, 0.12, 0.45, 0.06},
}};

double clamp_val(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

int score_spo2(double spo2) {
    if (spo2 <= 91.0) return 3;
    if (spo2 <= 93.0) return 2;
    if (spo2 <= 95.0) return 1;
    return 0;
}

int score_hr(double hr) {
    if (hr <= 40.0 || hr >= 131.0) return 3;
    if (hr >= 111.0) return 2;
    if (hr <= 50.0 || hr >= 91.0) return 1;
    return 0;
}

int score_rr(double rr) {
    if (rr <= 8.0 || rr >= 25.0) return 3;
    if (rr >= 21.0) return 2;
    if (rr <= 11.0) return 1;
    return 0;
}

int score_sbp(double sbp) {
    if (sbp <= 90.0 || sbp >= 220.0) return 3;
    if (sbp <= 100.0) return 2;
    if (sbp <= 110.0) return 1;
    return 0;
}

int score_temp(double temp_c) {
    if (temp_c <= 35.0) return 3;
    if (temp_c >= 39.1) return 2;
    if (temp_c <= 36.0 || temp_c >= 38.1) return 1;
    return 0;
}

int score_consciousness(double damage) {
    return damage >= 55.0 ? 3 : 0;
}

}  // namespace

const PathologyConfig& get_pathology_config(Pathology p) {
    const auto idx = static_cast<std::size_t>(p);
    if (idx < kPathologyConfigs.size()) {
        return kPathologyConfigs[idx];
    }
    return kPathologyConfigs.back();
}

std::string_view pathology_name(Pathology p) {
    return get_pathology_config(p).name;
}

std::string_view acuity_name(PatientAcuity a) {
    switch (a) {
        case PatientAcuity::Stable: return "STABLE";
        case PatientAcuity::Watch: return "WATCH";
        case PatientAcuity::Urgent: return "URGENT";
        case PatientAcuity::Critical: return "CRITICAL";
        case PatientAcuity::Deceased: return "DECEASED";
    }
    return "UNKNOWN";
}

int compute_news2(const PhysiologyState& s, const PathologyConfig& cfg) {
    const double d_norm = clamp_val(s.d / 100.0, 0.0, 1.0);
    const double est_rr = 14.0 + 16.0 * d_norm;
    const double est_sbp = 122.0 - 44.0 * d_norm;
    const double est_temp = (cfg.pathology == Pathology::Sepsis || cfg.pathology == Pathology::Pneumonia)
        ? (37.0 + 3.0 * d_norm)
        : (36.8 + 1.8 * d_norm);

    const int supplemental_o2 = (s.spo2 < 92.0) ? 2 : 0;
    const int total =
        score_rr(est_rr) +
        score_spo2(s.spo2) +
        supplemental_o2 +
        score_sbp(est_sbp) +
        score_hr(s.hr) +
        score_consciousness(s.d) +
        score_temp(est_temp);

    return std::clamp(total, 0, 20);
}

PatientAcuity classify_acuity(const PhysiologyState& s, int news2) {
    if (s.d >= 98.0 || s.spo2 <= 60.0) {
        return PatientAcuity::Deceased;
    }
    if (news2 >= 7 || s.d >= 55.0) {
        return PatientAcuity::Critical;
    }
    if (news2 >= 5 || s.d >= 32.0) {
        return PatientAcuity::Urgent;
    }
    if (news2 >= 2 || s.d >= 15.0) {
        return PatientAcuity::Watch;
    }
    return PatientAcuity::Stable;
}

void step_physiology(
    PhysiologyState& state,
    const PathologyConfig& cfg,
    double iv_dose_rate,
    bool lab_delayed,
    double dt_min,
    int substeps
) {
    if (dt_min <= 0.0) return;
    const int n_steps = std::max(1, substeps);
    const double h = dt_min / static_cast<double>(n_steps);
    const double delay_mult = (lab_delayed && cfg.requires_blood_smear) ? cfg.lab_delay_multiplier : 1.0;

    auto y = state.to_array();
    auto deriv = [&](double /*t*/, const std::array<double, 5>& v) -> std::array<double, 5> {
        const double c1 = std::max(0.0, v[0]);
        const double c2 = std::max(0.0, v[1]);
        const double d = clamp_val(v[2], 0.0, 100.0);
        const double spo2 = clamp_val(v[3], 50.0, 100.0);
        const double hr = clamp_val(v[4], 35.0, 200.0);

        const double dc1 = iv_dose_rate - (cfg.k_el + cfg.k_12) * c1 + cfg.k_21 * c2;
        const double dc2 = cfg.k_12 * c1 - cfg.k_21 * c2;

        // Hill E_max therapeutic suppression
        const double c_pow = std::pow(c1, cfg.hill_n);
        const double ec_pow = std::pow(cfg.ec50, cfg.hill_n);
        const double hill_effect = (c_pow + ec_pow > 0.0) ? (cfg.e_max * c_pow / (ec_pow + c_pow)) : 0.0;

        // Drug toxicity above C_tox
        const double tox_excess = std::max(0.0, c1 - cfg.c_tox);
        const double toxicity = cfg.k_tox * tox_excess;

        const double progression = cfg.base_deterioration * delay_mult;
        const double natural_recovery = cfg.recovery_rate * (d / 100.0);
        const double dd = progression - hill_effect - natural_recovery + toxicity;

        // Vitals track equilibrium targets determined by damage D and toxicity
        const double target_spo2 = clamp_val(cfg.spo2_baseline - cfg.damage_spo2_gain * d - 0.15 * tox_excess, 50.0, 100.0);
        const double target_hr = clamp_val(cfg.hr_baseline + cfg.damage_hr_gain * d + 1.2 * tox_excess, 35.0, 200.0);
        constexpr double kVitalTauInv = 0.25;  // 1/min relaxation rate
        const double dspo2 = kVitalTauInv * (target_spo2 - spo2);
        const double dhr = kVitalTauInv * (target_hr - hr);

        return {dc1, dc2, dd, dspo2, dhr};
    };

    double t = 0.0;
    for (int i = 0; i < n_steps; ++i) {
        y = rk4_step(t, y, h, deriv);
        y[0] = std::max(0.0, y[0]);
        y[1] = std::max(0.0, y[1]);
        y[2] = clamp_val(y[2], 0.0, 100.0);
        y[3] = clamp_val(y[3], 50.0, 100.0);
        y[4] = clamp_val(y[4], 35.0, 200.0);
        t += h;
    }

    state = PhysiologyState::from_array(y);
}

}  // namespace overflow
