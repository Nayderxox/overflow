#include "overflow/physiology.hpp"
#include "overflow/rk4.hpp"

#include <cmath>
#include <iostream>
#include <numbers>

using namespace overflow;

static bool check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        return false;
    }
    return true;
}

int main() {
    bool ok = true;

    // 1. Exponential decay oracle: dy/dt = -k*y, error < 1e-8
    {
        constexpr double k = 0.75;
        constexpr double y0 = 3.2;
        constexpr double dt = 0.01;
        constexpr int steps = 200;
        double y = y0;
        double t = 0.0;
        for (int i = 0; i < steps; ++i) {
            y = rk4_step_scalar(t, y, dt, [&](double, double val) { return -k * val; });
            t += dt;
        }
        const double exact = y0 * std::exp(-k * t);
        const double err = std::abs(y - exact);
        std::cout << "[RK4] exp decay error = " << err << "\n";
        ok &= check(err < 1e-8, "RK4 exp decay error must be < 1e-8");
    }

    // 2. Harmonic oscillator oracle over 2*pi: error < 1e-6
    {
        constexpr double t_end = 2.0 * std::numbers::pi;
        constexpr int steps = 600;
        const double dt = t_end / steps;
        std::array<double, 2> state{1.0, 0.0};  // x=1, v=0 -> exact (cos t, -sin t)
        double t = 0.0;
        for (int i = 0; i < steps; ++i) {
            state = rk4_step(t, state, dt, [](double, const std::array<double, 2>& s) {
                return std::array<double, 2>{s[1], -s[0]};
            });
            t += dt;
        }
        const double err_x = std::abs(state[0] - std::cos(t));
        const double err_v = std::abs(state[1] + std::sin(t));
        const double err = std::max(err_x, err_v);
        std::cout << "[RK4] harmonic oscillator error = " << err << "\n";
        ok &= check(err < 1e-6, "RK4 harmonic oscillator error must be < 1e-6");
    }

    // 3. Untreated sepsis hits CRITICAL
    {
        const auto& cfg = get_pathology_config(Pathology::Sepsis);
        PhysiologyState s{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        for (int i = 0; i < 120; ++i) {
            step_physiology(s, cfg, 0.0, false, 1.0);
        }
        const int news2 = compute_news2(s, cfg);
        const auto acuity = classify_acuity(s, news2);
        std::cout << "[PKPD] untreated sepsis: D=" << s.d << " SpO2=" << s.spo2
                  << " HR=" << s.hr << " NEWS2=" << news2
                  << " acuity=" << acuity_name(acuity) << "\n";
        ok &= check(acuity == PatientAcuity::Critical || acuity == PatientAcuity::Deceased,
                    "Untreated sepsis must reach CRITICAL");
    }

    // 4. Therapeutic dosing stabilises D compared to untreated
    {
        const auto& cfg = get_pathology_config(Pathology::Sepsis);
        PhysiologyState untreated{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        PhysiologyState treated{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        for (int i = 0; i < 120; ++i) {
            step_physiology(untreated, cfg, 0.0, false, 1.0);
            step_physiology(treated, cfg, cfg.therapeutic_dose_rate, false, 1.0);
        }
        std::cout << "[PKPD] sepsis D untreated=" << untreated.d
                  << " treated=" << treated.d << "\n";
        ok &= check(treated.d < untreated.d * 0.45,
                    "Therapeutic dosing must substantially reduce D");
    }

    // 5. Overdose increases D above therapeutic dosing (toxicity above C_tox)
    {
        const auto& cfg = get_pathology_config(Pathology::Sepsis);
        PhysiologyState treated{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        PhysiologyState overdose{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        for (int i = 0; i < 120; ++i) {
            step_physiology(treated, cfg, cfg.therapeutic_dose_rate, false, 1.0);
            step_physiology(overdose, cfg, 1.80, false, 1.0);
        }
        std::cout << "[PKPD] sepsis C1 overdose=" << overdose.c1
                  << " D treated=" << treated.d << " overdose=" << overdose.d << "\n";
        ok &= check(overdose.c1 > cfg.c_tox, "Overdose must exceed C_tox");
        ok &= check(overdose.d > treated.d, "Overdose must increase D above therapeutic");
    }

    // 6. Delayed acute haematology lab diagnosis worsens D
    {
        const auto& cfg = get_pathology_config(Pathology::AcuteLeukaemia);
        PhysiologyState timely{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        PhysiologyState delayed{0.0, 0.0, 10.0, cfg.spo2_baseline, cfg.hr_baseline};
        for (int i = 0; i < 90; ++i) {
            step_physiology(timely, cfg, cfg.therapeutic_dose_rate, false, 1.0);
            step_physiology(delayed, cfg, cfg.therapeutic_dose_rate, true, 1.0);
        }
        std::cout << "[PKPD] acute leukaemia D timely=" << timely.d
                  << " delayed=" << delayed.d << "\n";
        ok &= check(delayed.d > timely.d * 1.5,
                    "Delayed blood smear diagnosis must worsen D");
    }

    // 7. Exact RCP NEWS2 (2017) clinical boundary verification
    {
        const auto& stable_cfg = get_pathology_config(Pathology::StableObservation);
        const PhysiologyState healthy{0.0, 0.0, 0.0, 98.0, 72.0};
        const int healthy_news2 = compute_news2(healthy, stable_cfg);
        ok &= check(healthy_news2 == 0, "Healthy baseline must score NEWS2 == 0");

        const PhysiologyState mild_hypoxia{0.0, 0.0, 0.0, 95.0, 92.0};  // SpO2=95 (+1), HR=92 (+1)
        ok &= check(compute_news2(mild_hypoxia, stable_cfg) == 2,
                    "SpO2 95% (+1) + HR 92 (+1) must score NEWS2 == 2");

        const PhysiologyState severe_hypoxia{0.0, 0.0, 0.0, 91.0, 132.0};  // SpO2<=91 (+3) + O2 (+2) + HR>=131 (+3) = 8
        const int severe_score = compute_news2(severe_hypoxia, stable_cfg);
        ok &= check(severe_score == 8, "SpO2 91% (+3) + supp O2 (+2) + HR 132 (+3) must score NEWS2 == 8");
        ok &= check(classify_acuity(severe_hypoxia, severe_score) == PatientAcuity::Critical,
                    "NEWS2 >= 7 must classify as CRITICAL");
    }

    if (!ok) return 1;
    std::cout << "ALL RK4 + PK/PD + NEWS2 tests PASSED\n";
    return 0;
}
