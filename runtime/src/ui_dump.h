// debug: WWHD_TEST_PANES=<frame>,<frame>,... writes every 2D pane drawn in those TV frames to panes_<frame>.tsv: its screen
// (root) and that screen's callers, path of names, kind, visibility and alpha, rectangle on the screen in the 2D port's
// units, and its scale. For comparing the interface between screen shapes.
#pragma once
#include <cstdint>

namespace ui_dump {
bool on();                                                   // this frame is written
void pane(uint32_t pane, uint32_t ctx, uint32_t sp, const char* how);  // after its draw: its matrix is the one it was drawn with
}  // namespace ui_dump
