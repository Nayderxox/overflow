#include "overflow/simulation.hpp"
#include "overflow/sql_logger.hpp"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

using namespace overflow;

namespace {

struct Stats {
    double mean{0.0};
    double ci95{0.0};
};

Stats summarise(const std::vector<double>& vals) {
    if (vals.empty()) return {};
    const double sum = std::accumulate(vals.begin(), vals.end(), 0.0);
    const double mean = sum / static_cast<double>(vals.size());
    if (vals.size() < 2) return {mean, 0.0};
    double var = 0.0;
    for (double v : vals) {
        const double d = v - mean;
        var += d * d;
    }
    const double sd = std::sqrt(var / static_cast<double>(vals.size() - 1));
    const double ci95 = 1.96 * sd / std::sqrt(static_cast<double>(vals.size()));
    return {mean, ci95};
}

}  // namespace

int main(int argc, char** argv) {
    int num_seeds = 20;
    double duration_hours = 8.0;
    std::string db_path = ":memory:";
    std::string json_out_path;

    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--seeds" && i + 1 < argc) {
            num_seeds = std::max(1, std::stoi(argv[++i]));
        } else if (arg == "--hours" && i + 1 < argc) {
            duration_hours = std::max(1.0, std::stod(argv[++i]));
        } else if (arg == "--db" && i + 1 < argc) {
            db_path = argv[++i];
        } else if (arg == "--json" && i + 1 < argc) {
            json_out_path = argv[++i];
        }
    }

    SqlLogger logger;
    if (!logger.open(db_path) || !logger.apply_default_schema()) {
        std::cerr << "Failed to open SQLite database: " << db_path << "\n";
        return 1;
    }

    std::vector<double> h_score, a_score;
    std::vector<double> h_wait, a_wait;
    std::vector<double> h_disch, a_disch;
    std::vector<double> h_crit, a_crit;
    std::vector<double> h_dmg, a_dmg;
    int autopilot_wins = 0;

    for (int s = 0; s < num_seeds; ++s) {
        const std::uint64_t seed = 1000ULL + static_cast<std::uint64_t>(s) * 37ULL;
        const auto rep = BenchmarkRunner::run_comparison(seed, duration_hours, 2.0, &logger);
        h_score.push_back(rep.human_fifo.score);
        a_score.push_back(rep.autopilot.score);
        h_wait.push_back(rep.human_fifo.mean_wait_min);
        a_wait.push_back(rep.autopilot.mean_wait_min);
        h_disch.push_back(static_cast<double>(rep.human_fifo.discharged_count));
        a_disch.push_back(static_cast<double>(rep.autopilot.discharged_count));
        h_crit.push_back(static_cast<double>(rep.human_fifo.critical_count));
        a_crit.push_back(static_cast<double>(rep.autopilot.critical_count));
        h_dmg.push_back(rep.human_fifo.mean_damage);
        a_dmg.push_back(rep.autopilot.mean_damage);
        if (rep.autopilot_won) ++autopilot_wins;
    }

    const auto hs = summarise(h_score), as = summarise(a_score);
    const auto hw = summarise(h_wait), aw = summarise(a_wait);
    const auto hd = summarise(h_disch), ad = summarise(a_disch);
    const auto hc = summarise(h_crit), ac = summarise(a_crit);
    const auto hdm = summarise(h_dmg), adm = summarise(a_dmg);

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "=== OVERFLOW v1.1.0 MONTE CARLO UCLH BENCHMARK (" << num_seeds
              << " seeds x " << duration_hours << "h, identical physics) ===\n\n";
    std::cout << "| Controller | Composite Score (95% CI) | Discharged | Critical/Deceased | Mean Wait (min) | Mean Organ Damage |\n";
    std::cout << "| :--- | ---: | ---: | ---: | ---: | ---: |\n";
    std::cout << "| `HUMAN_FIFO` | " << hs.mean << " ± " << hs.ci95
              << " | " << hd.mean << " ± " << hd.ci95
              << " | " << hc.mean << " ± " << hc.ci95
              << " | " << hw.mean << " ± " << hw.ci95
              << " | " << hdm.mean << " ± " << hdm.ci95 << " |\n";
    std::cout << "| `AUTOPILOT` (Hungarian + A*) | **" << as.mean << " ± " << as.ci95 << "**"
              << " | **" << ad.mean << " ± " << ad.ci95 << "**"
              << " | **" << ac.mean << " ± " << ac.ci95 << "**"
              << " | **" << aw.mean << " ± " << aw.ci95 << "**"
              << " | **" << adm.mean << " ± " << adm.ci95 << "** |\n\n";
    std::cout << "Autopilot Win Rate: " << autopilot_wins << " / " << num_seeds
              << " (" << (100.0 * autopilot_wins / num_seeds) << "%)\n";
    std::cout << "SQLite Analytics Verified: benchmark_runs=" << logger.query_benchmark_count()
              << ", v_ward_bottlenecks=" << logger.query_view_row_count("v_ward_bottlenecks")
              << ", v_automation_bias_impact=" << logger.query_view_row_count("v_automation_bias_impact")
              << ", v_human_vs_autopilot=" << logger.query_view_row_count("v_human_vs_autopilot") << "\n";

    if (!json_out_path.empty()) {
        std::ofstream jf(json_out_path);
        if (jf) {
            jf << std::fixed << std::setprecision(4)
               << "{\n"
               << "  \"seeds\": " << num_seeds << ",\n"
               << "  \"hours\": " << duration_hours << ",\n"
               << "  \"autopilot_wins\": " << autopilot_wins << ",\n"
               << "  \"human_fifo\": {"
               << "\"score_mean\": " << hs.mean << ", \"score_ci95\": " << hs.ci95
               << ", \"discharged_mean\": " << hd.mean << ", \"discharged_ci95\": " << hd.ci95
               << ", \"critical_mean\": " << hc.mean << ", \"critical_ci95\": " << hc.ci95
               << ", \"wait_mean\": " << hw.mean << ", \"wait_ci95\": " << hw.ci95
               << ", \"damage_mean\": " << hdm.mean << ", \"damage_ci95\": " << hdm.ci95
               << "},\n"
               << "  \"autopilot\": {"
               << "\"score_mean\": " << as.mean << ", \"score_ci95\": " << as.ci95
               << ", \"discharged_mean\": " << ad.mean << ", \"discharged_ci95\": " << ad.ci95
               << ", \"critical_mean\": " << ac.mean << ", \"critical_ci95\": " << ac.ci95
               << ", \"wait_mean\": " << aw.mean << ", \"wait_ci95\": " << aw.ci95
               << ", \"damage_mean\": " << adm.mean << ", \"damage_ci95\": " << adm.ci95
               << "},\n"
               << "  \"per_seed_human_score\": [";
            for (std::size_t i = 0; i < h_score.size(); ++i) {
                if (i > 0) jf << ", ";
                jf << h_score[i];
            }
            jf << "],\n  \"per_seed_autopilot_score\": [";
            for (std::size_t i = 0; i < a_score.size(); ++i) {
                if (i > 0) jf << ", ";
                jf << a_score[i];
            }
            jf << "]\n}\n";
        }
    }
    return 0;
}
