#include "overflow/grid.hpp"

#include <algorithm>

namespace overflow {

std::string_view ward_name(WardType w) {
    switch (w) {
        case WardType::Corridor: return "CORRIDOR";
        case WardType::Wall: return "WALL";
        case WardType::AeTriage: return "AE_TRIAGE";
        case WardType::AeResus: return "AE_RESUS";
        case WardType::Amu: return "AMU";
        case WardType::HaematologyWard: return "HAEMATOLOGY_WARD";
        case WardType::HaematologyLab: return "HAEMATOLOGY_LAB";
        case WardType::Icu: return "ICU";
        case WardType::Discharge: return "DISCHARGE";
    }
    return "UNKNOWN";
}

HospitalGrid::HospitalGrid(int width, int height)
    : width_(width),
      height_(height),
      tiles_(static_cast<std::size_t>(width * height), WardType::Corridor),
      congestion_(static_cast<std::size_t>(width * height), 0.0) {}

HospitalGrid HospitalGrid::make_uclh_default() {
    HospitalGrid g(32, 20);

    // Outer perimeter walls
    for (int x = 0; x < 32; ++x) {
        g.set_ward(x, 0, WardType::Wall);
        g.set_ward(x, 19, WardType::Wall);
    }
    for (int y = 0; y < 20; ++y) {
        g.set_ward(0, y, WardType::Wall);
        g.set_ward(31, y, WardType::Wall);
    }

    auto fill = [&](int x0, int y0, int x1, int y1, WardType w) {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                g.set_ward(x, y, w);
            }
        }
    };

    // UCLH 32x20 layout with two central corridors and clear ward bays
    fill(2, 13, 7, 17, WardType::AeTriage);          // South-West A&E Triage entrance
    fill(2, 2, 8, 7, WardType::AeResus);             // North-West A&E Resus
    fill(10, 12, 16, 17, WardType::Amu);             // South-Central Acute Medical Unit
    fill(11, 2, 18, 7, WardType::HaematologyWard);   // North-Central Haematology Ward
    fill(19, 12, 24, 17, WardType::HaematologyLab);  // South-East Haematology Lab (bottleneck)
    fill(21, 2, 28, 7, WardType::Icu);               // North-East ICU
    fill(27, 13, 30, 17, WardType::Discharge);       // Far-East Discharge Lounge

    // Structural dividers creating realistic corridor navigation choices
    for (int x = 1; x <= 30; ++x) {
        if (x != 5 && x != 14 && x != 22 && x != 28) {
            g.set_ward(x, 8, WardType::Wall);
        }
        if (x != 6 && x != 13 && x != 21 && x != 28) {
            g.set_ward(x, 11, WardType::Wall);
        }
    }

    // Internal partition walls between upper and lower bays
    for (int y = 2; y <= 6; ++y) {
        g.set_ward(9, y, WardType::Wall);
        g.set_ward(19, y, WardType::Wall);
    }
    for (int y = 13; y <= 17; ++y) {
        g.set_ward(8, y, WardType::Wall);
        g.set_ward(17, y, WardType::Wall);
        g.set_ward(25, y, WardType::Wall);
    }

    return g;
}

bool HospitalGrid::in_bounds(int x, int y) const {
    return x >= 0 && x < width_ && y >= 0 && y < height_;
}

bool HospitalGrid::is_walkable(int x, int y) const {
    return in_bounds(x, y) && ward_at(x, y) != WardType::Wall;
}

WardType HospitalGrid::ward_at(int x, int y) const {
    if (!in_bounds(x, y)) return WardType::Wall;
    return tiles_[static_cast<std::size_t>(idx(x, y))];
}

void HospitalGrid::set_ward(int x, int y, WardType w) {
    if (!in_bounds(x, y)) return;
    tiles_[static_cast<std::size_t>(idx(x, y))] = w;
}

double HospitalGrid::congestion_at(int x, int y) const {
    if (!in_bounds(x, y)) return 0.0;
    return congestion_[static_cast<std::size_t>(idx(x, y))];
}

void HospitalGrid::set_congestion(int x, int y, double penalty) {
    if (!in_bounds(x, y)) return;
    congestion_[static_cast<std::size_t>(idx(x, y))] = std::max(0.0, penalty);
}

void HospitalGrid::clear_congestion() {
    std::fill(congestion_.begin(), congestion_.end(), 0.0);
}

GridPos HospitalGrid::anchor_for(WardType w) const {
    int sum_x = 0;
    int sum_y = 0;
    int count = 0;
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            if (ward_at(x, y) == w) {
                sum_x += x;
                sum_y += y;
                ++count;
            }
        }
    }
    if (count == 0) return GridPos{1, 1};
    return GridPos{sum_x / count, sum_y / count};
}

}  // namespace overflow
