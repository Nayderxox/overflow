#pragma once

#include <vector>

namespace overflow {

struct HungarianResult {
    double total_cost{0.0};
    // assignment[i] = column index assigned to row i, or -1 if unassigned (rows > cols).
    std::vector<int> assignment{};
};

// Exact O(n^3) Kuhn-Munkres (Hungarian) solver for rectangular cost matrices.
// Supports rows <= cols and rows > cols.
[[nodiscard]] HungarianResult solve_hungarian(
    const std::vector<std::vector<double>>& cost_matrix
);

}  // namespace overflow
