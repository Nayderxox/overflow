#include "overflow/hungarian.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

using namespace overflow;

static double brute_force_min(const std::vector<std::vector<double>>& mat) {
    const std::size_t n = mat.size();
    std::vector<int> perm(n);
    std::iota(perm.begin(), perm.end(), 0);
    double best = std::numeric_limits<double>::infinity();
    do {
        double cost = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            cost += mat[i][static_cast<std::size_t>(perm[i])];
        }
        best = std::min(best, cost);
    } while (std::next_permutation(perm.begin(), perm.end()));
    return best;
}

int main() {
    std::mt19937_64 rng(0xBADA55ULL);
    std::uniform_real_distribution<double> dist(0.0, 50.0);

    double max_err = 0.0;
    for (int trial = 0; trial < 50; ++trial) {
        const std::size_t n = static_cast<std::size_t>((trial % 7) + 1);  // N = 1..7
        std::vector<std::vector<double>> mat(n, std::vector<double>(n));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                mat[i][j] = dist(rng);
            }
        }
        const auto res = solve_hungarian(mat);
        const double exact = brute_force_min(mat);
        const double err = std::abs(res.total_cost - exact);
        max_err = std::max(max_err, err);
        if (err > 1e-9) {
            std::cerr << "FAIL on trial " << trial << " (N=" << n << "): got "
                      << res.total_cost << " expected " << exact << "\n";
            return 1;
        }
    }

    // Rectangular smoke checks: 3x5 and 5x3
    {
        std::vector<std::vector<double>> rect = {
            {9, 2, 7, 8, 6},
            {6, 4, 3, 7, 5},
            {5, 8, 1, 8, 2},
        };
        const auto r = solve_hungarian(rect);
        if (r.assignment.size() != 3 || std::abs(r.total_cost - 7.0) > 1e-9) {
            std::cerr << "FAIL rectangular 3x5: got " << r.total_cost << " expected 7\n";
            return 1;
        }
    }
    {
        std::vector<std::vector<double>> tall = {
            {9, 6, 5},
            {2, 4, 8},
            {7, 3, 1},
            {8, 7, 8},
            {6, 5, 2},
        };
        const auto r = solve_hungarian(tall);
        int assigned = 0;
        for (int a : r.assignment) {
            if (a >= 0) ++assigned;
        }
        if (assigned != 3 || std::abs(r.total_cost - 7.0) > 1e-9) {
            std::cerr << "FAIL rectangular 5x3: assigned=" << assigned << " cost=" << r.total_cost << "\n";
            return 1;
        }
    }

    std::cout << "Hungarian 50-case brute-force oracle + rectangular PASSED (max_err=" << max_err << ")\n";
    return 0;
}
