#include "overflow/astar.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <queue>
#include <vector>

namespace overflow {

namespace {

struct QueueNode {
    double f{0.0};
    double g{0.0};
    int index{0};

    bool operator>(const QueueNode& o) const {
        return f > o.f;
    }
};

double manhattan(GridPos a, GridPos b) {
    return static_cast<double>(std::abs(a.x - b.x) + std::abs(a.y - b.y));
}

}  // namespace

PathResult find_path_astar(
    const HospitalGrid& grid,
    GridPos start,
    GridPos goal
) {
    PathResult result;
    if (!grid.is_walkable(start.x, start.y) || !grid.is_walkable(goal.x, goal.y)) {
        return result;
    }
    if (start == goal) {
        result.found = true;
        result.total_cost = 0.0;
        result.path = {start};
        return result;
    }

    const int w = grid.width();
    const int h = grid.height();
    const int total = w * h;
    constexpr double kInf = std::numeric_limits<double>::infinity();

    auto to_idx = [w](int x, int y) { return y * w + x; };

    std::vector<double> g_score(static_cast<std::size_t>(total), kInf);
    std::vector<int> came_from(static_cast<std::size_t>(total), -1);
    std::vector<std::uint8_t> closed(static_cast<std::size_t>(total), 0);

    std::priority_queue<QueueNode, std::vector<QueueNode>, std::greater<QueueNode>> open;

    const int s_idx = to_idx(start.x, start.y);
    const int g_idx = to_idx(goal.x, goal.y);
    g_score[static_cast<std::size_t>(s_idx)] = 0.0;
    open.push(QueueNode{manhattan(start, goal), 0.0, s_idx});

    constexpr std::array<std::array<int, 2>, 4> kDirs = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

    while (!open.empty()) {
        const QueueNode cur = open.top();
        open.pop();

        if (closed[static_cast<std::size_t>(cur.index)]) continue;
        closed[static_cast<std::size_t>(cur.index)] = 1;

        if (cur.index == g_idx) {
            result.found = true;
            result.total_cost = cur.g;
            int trace = g_idx;
            while (trace != -1) {
                result.path.push_back(GridPos{trace % w, trace / w});
                if (trace == s_idx) break;
                trace = came_from[static_cast<std::size_t>(trace)];
            }
            std::reverse(result.path.begin(), result.path.end());
            return result;
        }

        const int cx = cur.index % w;
        const int cy = cur.index / w;

        for (const auto& d : kDirs) {
            const int nx = cx + d[0];
            const int ny = cy + d[1];
            if (!grid.is_walkable(nx, ny)) continue;

            const int n_idx = to_idx(nx, ny);
            if (closed[static_cast<std::size_t>(n_idx)]) continue;

            const double step_cost = 1.0 + std::max(0.0, grid.congestion_at(nx, ny));
            const double tentative_g = cur.g + step_cost;
            if (tentative_g < g_score[static_cast<std::size_t>(n_idx)]) {
                g_score[static_cast<std::size_t>(n_idx)] = tentative_g;
                came_from[static_cast<std::size_t>(n_idx)] = cur.index;
                const double f = tentative_g + manhattan(GridPos{nx, ny}, goal);
                open.push(QueueNode{f, tentative_g, n_idx});
            }
        }
    }

    return result;
}

}  // namespace overflow
