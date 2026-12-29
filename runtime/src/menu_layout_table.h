// Which pieces of the menus go with the screen's edges, or open up, on screens wider than 16:9 (menu_layout.h has the modes).
#pragma once
#include <vector>

namespace menu_layout {
struct Rule;
const std::vector<Rule>& rules();
}  // namespace menu_layout
