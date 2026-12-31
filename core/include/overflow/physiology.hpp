#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace overflow {

enum class Pathology : std::uint8_t {
    Sepsis = 0,
    SickleCrisis = 1,
    AcuteHaemorrhage = 2,
    AcuteLeukaemia = 3,
    Pneumonia = 4,
    StableObservation = 5,
};

enum class PatientAcuity : std::uint8_t {
    Stable = 0,
    Watch = 1,
    Urgent = 2,
    Critical = 3,
    Deceased = 4,
};

// L7-HOOK: CLINICAL_PKPD_PARAMS
// Tune compartmental clearance rates, Hill E_max curves, toxicity thresholds,
// and acute haematology lab-delay multipliers against clinical literature / PK data.
struct PathologyConfig {
    Pathology pathology{Pathology::StableObservation};
    const char* name{"STABLE_OBSERVATION"};
    bool requires_blood_smear{false};

    // Two-compartment IV pharmacokinetics (units: 1/min)
    double k_el{0.020};     // elimination rate constant from central compartment C1
    double k_12{0.015};     // transfer C1 -> peripheral C2
    double k_21{0.012};     // transfer C2 -> central C1

    // Pharmacodynamics: Hill E_max model
    double e_max{0.55};     // max disease-progression suppression
    double ec50{4.0};       // concentration for half-maximal effect
    double hill_n{1.6};     // Hill coefficient
    double c_tox{18.0};     // toxicity threshold above which drug causes harm
    double k_tox{0.040};    // toxicity slope above c_tox

    // Disease progression & vitals coupling
    double base_deterioration{0.25};   // untreated damage rate (D units / min)
    double lab_delay_multiplier{1.0};  // extra deterioration multiplier if smear delayed/missed
    double recovery_rate{0.08};        // natural healing when drug effect dominates
    double spo2_baseline{97.0};        // %
    double hr_baseline{78.0};          // bpm
    double damage_spo2_gain{0.18};     // % SpO2 drop per unit damage
    double damage_hr_gain{0.85};       // bpm HR increase per unit damage
    double therapeutic_dose_rate{0.18};// nominal maintenance IV dose rate
};

// 5-state physiology ODE vector:
//   [0] C1   : central compartment drug concentration (>= 0)
//   [1] C2   : peripheral compartment drug concentration (>= 0)
//   [2] D    : cumulative organ/tissue damage score (0..100)
//   [3] SpO2 : blood oxygen saturation (50..100 %)
//   [4] HR   : heart rate (35..200 bpm)
struct PhysiologyState {
    double c1{0.0};
    double c2{0.0};
    double d{5.0};
    double spo2{97.0};
    double hr{78.0};

    [[nodiscard]] std::array<double, 5> to_array() const {
        return {c1, c2, d, spo2, hr};
    }

    static PhysiologyState from_array(const std::array<double, 5>& v) {
        return PhysiologyState{v[0], v[1], v[2], v[3], v[4]};
    }
};

[[nodiscard]] const PathologyConfig& get_pathology_config(Pathology p);
[[nodiscard]] std::string_view pathology_name(Pathology p);
[[nodiscard]] std::string_view acuity_name(PatientAcuity a);

// NHS National Early Warning Score 2 (0..20)
[[nodiscard]] int compute_news2(const PhysiologyState& s, const PathologyConfig& cfg);
[[nodiscard]] PatientAcuity classify_acuity(const PhysiologyState& s, int news2);

// Advance 5-state PK/PD ODE using RK4 sub-stepping.
void step_physiology(
    PhysiologyState& state,
    const PathologyConfig& cfg,
    double iv_dose_rate,
    bool lab_delayed,
    double dt_min,
    int substeps = 4
);

}  // namespace overflow
