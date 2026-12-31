#pragma once

#include "overflow/grid.hpp"

#include <vector>

namespace overflow {

struct PathResult {
    bool found{false};
    double total_cost{0.0};
    std::vector<GridPos> path{};
};

// Congestion-weighted 4-connected A* pathfinding on HospitalGrid.
// Movement cost into cell (nx, ny) is 1.0 + max(0.0, grid.congestion_at(nx, ny)).
[[nodiscard]] PathResult find_path_astar(
    const HospitalGrid& grid,
    GridPos start,
    GridPos goal
);

}  // namespace overflow
