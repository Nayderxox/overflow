#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace overflow {

enum class WardType : std::uint8_t {
    Corridor = 0,
    Wall = 1,
    AeTriage = 2,
    AeResus = 3,
    Amu = 4,
    HaematologyWard = 5,
    HaematologyLab = 6,
    Icu = 7,
    Discharge = 8,
};

struct GridPos {
    int x{0};
    int y{0};

    bool operator==(const GridPos& o) const = default;
};

[[nodiscard]] std::string_view ward_name(WardType w);

class HospitalGrid {
public:
    HospitalGrid(int width, int height);

    static HospitalGrid make_uclh_default();

    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] bool in_bounds(int x, int y) const;
    [[nodiscard]] bool is_walkable(int x, int y) const;

    [[nodiscard]] WardType ward_at(int x, int y) const;
    void set_ward(int x, int y, WardType w);

    [[nodiscard]] double congestion_at(int x, int y) const;
    void set_congestion(int x, int y, double penalty);
    void clear_congestion();

    [[nodiscard]] GridPos anchor_for(WardType w) const;

private:
    int idx(int x, int y) const { return y * width_ + x; }

    int width_{0};
    int height_{0};
    std::vector<WardType> tiles_;
    std::vector<double> congestion_;
};

}  // namespace overflow
