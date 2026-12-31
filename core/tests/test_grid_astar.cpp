#include "overflow/astar.hpp"
#include "overflow/grid.hpp"

#include <iostream>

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

    // 1. U-shaped obstacle detour
    {
        HospitalGrid g(10, 10);
        // Build U wall blocking direct east path from (2,5) to (7,5)
        for (int y = 2; y <= 7; ++y) g.set_ward(5, y, WardType::Wall);
        g.set_ward(4, 2, WardType::Wall);
        g.set_ward(3, 2, WardType::Wall);
        g.set_ward(4, 7, WardType::Wall);
        g.set_ward(3, 7, WardType::Wall);

        const auto res = find_path_astar(g, {2, 5}, {7, 5});
        std::cout << "[A*] U-obstacle found=" << res.found << " cost=" << res.total_cost << "\n";
        ok &= check(res.found, "A* must navigate around U-shaped obstacle");
        ok &= check(res.path.front() == GridPos{2, 5}, "Path must start at start");
        ok &= check(res.path.back() == GridPos{7, 5}, "Path must end at goal");
        ok &= check(res.total_cost > 5.0, "Detour cost must exceed straight-line distance");
    }

    // 2. Unreachable target
    {
        HospitalGrid g(8, 8);
        g.set_ward(5, 4, WardType::Wall);
        g.set_ward(5, 6, WardType::Wall);
        g.set_ward(4, 5, WardType::Wall);
        g.set_ward(6, 5, WardType::Wall);

        const auto res = find_path_astar(g, {1, 1}, {5, 5});
        std::cout << "[A*] unreachable found=" << res.found << "\n";
        ok &= check(!res.found, "A* must report unreachable target");
    }

    // 3. Detour around congested corridor
    {
        HospitalGrid g(12, 7);
        const auto free_res = find_path_astar(g, {1, 3}, {10, 3});
        for (int x = 3; x <= 8; ++x) {
            g.set_congestion(x, 3, 20.0);
        }
        const auto cong_res = find_path_astar(g, {1, 3}, {10, 3});
        bool avoided_congested = true;
        for (const auto& p : cong_res.path) {
            if (p.x >= 3 && p.x <= 8 && p.y == 3) {
                avoided_congested = false;
            }
        }
        std::cout << "[A*] free_cost=" << free_res.total_cost
                  << " cong_detour_cost=" << cong_res.total_cost
                  << " avoided=" << avoided_congested << "\n";
        ok &= check(cong_res.found && avoided_congested,
                    "A* must detour around heavily congested corridor");
    }

    // 4. Default UCLH 32x20 topology connectivity check
    {
        const auto uclh = HospitalGrid::make_uclh_default();
        ok &= check(uclh.width() == 32 && uclh.height() == 20, "UCLH grid must be 32x20");
        const auto p1 = find_path_astar(uclh, uclh.anchor_for(WardType::AeTriage), uclh.anchor_for(WardType::AeResus));
        const auto p2 = find_path_astar(uclh, uclh.anchor_for(WardType::AeTriage), uclh.anchor_for(WardType::HaematologyLab));
        const auto p3 = find_path_astar(uclh, uclh.anchor_for(WardType::HaematologyLab), uclh.anchor_for(WardType::Icu));
        const auto p4 = find_path_astar(uclh, uclh.anchor_for(WardType::Amu), uclh.anchor_for(WardType::Discharge));
        ok &= check(p1.found && p2.found && p3.found && p4.found,
                    "All key UCLH wards must be mutually reachable");
    }

    if (!ok) return 1;
    std::cout << "ALL Grid + A* tests PASSED\n";
    return 0;
}
