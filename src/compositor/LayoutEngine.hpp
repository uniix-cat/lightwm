#pragma once

#include <cstdint>
#include <vector>

namespace lightwm::comp {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

struct LayoutItem {
    uint64_t id = 0;
    Rect rect;
};

// Hyprland-style Dwindle (recursive Binary Space Partitioning) layout engine.
class LayoutEngine {
public:
    static std::vector<LayoutItem> computeDwindle(
        const std::vector<uint64_t>& windowIds,
        const Rect& usableArea,
        int gapsInner,
        int gapsOuter,
        double splitRatio);
};

} // namespace lightwm::comp
