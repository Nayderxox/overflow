#include "overflow/hungarian.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace overflow {

HungarianResult solve_hungarian(const std::vector<std::vector<double>>& cost_matrix) {
    HungarianResult out;
    const std::size_t orig_rows = cost_matrix.size();
    if (orig_rows == 0) return out;

    const std::size_t orig_cols = cost_matrix[0].size();
    out.assignment.assign(orig_rows, -1);
    if (orig_cols == 0) return out;

    const bool transposed = orig_rows > orig_cols;
    const std::size_t n = transposed ? orig_cols : orig_rows;
    const std::size_t m = transposed ? orig_rows : orig_cols;

    // 1-indexed standard O(n^2 * m) Kuhn-Munkres implementation (n <= m)
    constexpr double kInf = std::numeric_limits<double>::infinity();
    std::vector<double> u(n + 1, 0.0);
    std::vector<double> v(m + 1, 0.0);
    std::vector<int> p(m + 1, 0);
    std::vector<int> way(m + 1, 0);

    auto get_cost = [&](std::size_t r1, std::size_t c1) -> double {
        const std::size_t r = r1 - 1;
        const std::size_t c = c1 - 1;
        return transposed ? cost_matrix[c][r] : cost_matrix[r][c];
    };

    for (std::size_t i = 1; i <= n; ++i) {
        p[0] = static_cast<int>(i);
        std::size_t j0 = 0;
        std::vector<double> minv(m + 1, kInf);
        std::vector<char> used(m + 1, 0);

        do {
            used[j0] = 1;
            const std::size_t i0 = static_cast<std::size_t>(p[j0]);
            double delta = kInf;
            std::size_t j1 = 0;

            for (std::size_t j = 1; j <= m; ++j) {
                if (!used[j]) {
                    const double cur = get_cost(i0, j) - u[i0] - v[j];
                    if (cur < minv[j]) {
                        minv[j] = cur;
                        way[j] = static_cast<int>(j0);
                    }
                    if (minv[j] < delta) {
                        delta = minv[j];
                        j1 = j;
                    }
                }
            }

            for (std::size_t j = 0; j <= m; ++j) {
                if (used[j]) {
                    u[static_cast<std::size_t>(p[j])] += delta;
                    v[j] -= delta;
                } else {
                    minv[j] -= delta;
                }
            }

            j0 = j1;
        } while (p[j0] != 0);

        do {
            const std::size_t j1 = static_cast<std::size_t>(way[j0]);
            p[j0] = p[j1];
            j0 = j1;
        } while (j0 != 0);
    }

    double total = 0.0;
    for (std::size_t j = 1; j <= m; ++j) {
        if (p[j] > 0) {
            const std::size_t r = static_cast<std::size_t>(p[j] - 1);
            const std::size_t c = j - 1;
            if (!transposed) {
                out.assignment[r] = static_cast<int>(c);
                total += cost_matrix[r][c];
            } else {
                out.assignment[c] = static_cast<int>(r);
                total += cost_matrix[c][r];
            }
        }
    }

    out.total_cost = total;
    return out;
}

}  // namespace overflow
