// ui_dump.h
#include "ui_dump.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "aspect.h"
#include "runtime.h"

namespace ui_dump {
namespace {
std::vector<uint64_t> frames() {
    std::vector<uint64_t> v;
    const char* e = getenv("WWHD_TEST_PANES");
    while (e && *e) {
        char* end;
        v.push_back(strtoull(e, &end, 10));
        e = *end ? end + 1 : end;
    }
    return v;
}
const std::vector<uint64_t> g_frames = frames();
std::string name(uint32_t at) {
    std::string r;
    for (int i = 0; i < 8; i++)
        if (const uint8_t ch = ld8(at + i)) r += ch > 32 && ch < 127 ? char(ch) : '?';
    return r;
}
uint32_t parent_of(uint32_t pane) {
    const uint32_t list = ld32(pane + 0xE4);
    return list ? ld32(list + 0xC) : 0;
}
}  // namespace

bool on() { return !g_frames.empty() && std::find(g_frames.begin(), g_frames.end(), aspect::game_frame()) != g_frames.end(); }

void pane(uint32_t pane, uint32_t ctx, uint32_t sp, const char* how) {
    static std::FILE* f = nullptr;
    static uint64_t open_for = 0;
    const uint64_t frame = aspect::game_frame();
    if (!f || open_for != frame) {
        if (f) std::fclose(f);
        f = std::fopen(("panes_" + std::to_string(frame) + ".tsv").c_str(), "a");
        open_for = frame;
        if (!f) return;
    }
    std::string path = name(pane + 8), chain;
    uint32_t root = pane;
    for (uint32_t p = parent_of(pane); p; p = parent_of(p)) path = name(p + 8) + "/" + path, root = p;
    if (root == pane)
        for (int i = 0; i < 7 && (sp = ld32(sp)); i++) {
            char t[12];
            snprintf(t, sizeof t, "%s%08X", i ? " " : "", ld32(sp + 4));
            chain += t;
        }
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    const uint32_t m = pane + 0x78;
    for (uint32_t bx : {pane + 0x18, pane + 0x20})
        for (uint32_t by : {pane + 0x1C, pane + 0x24}) {
            const double x = ldf32(m) * ldf32(bx) + ldf32(m + 4) * ldf32(by) + ldf32(m + 12);
            const double y = ldf32(m + 16) * ldf32(bx) + ldf32(m + 20) * ldf32(by) + ldf32(m + 28);
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
    const uint32_t kind = ld32(pane + 4) >> 8;
    const char* k = kind == 0x50414E ? "PAN" : kind == 0x504943 ? "PIC" : kind == 0x544258 ? "TBX" : kind == 0x57494E ? "WIN" : "?";
    std::fprintf(f, "%08X\t%08X\t%s\t%s\t%s\t%s\t%u\t%u\t%.1f\t%.1f\t%.1f\t%.1f\t%.4f\t%.4f\t%.1f\t%.1f\t%s\t%s\n", root, pane, path.c_str(), k,
                 name(pane + 16).c_str(), how, ld8(pane + 0xA8), ld8(pane + 0xAA), x0, y0, x1, y1, ldf32(m), ldf32(m + 20), ldf32(ctx + 0xBC),
                 ldf32(ctx + 0xC4), chain.c_str(),
                 root == pane ? aspect::screen_name(root).c_str() : "");
    std::fflush(f);
}
}  // namespace ui_dump
