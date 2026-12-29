// menu_layout_table.h
#include "menu_layout_table.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "menu_layout.h"

namespace menu_layout {
namespace {
const std::vector<Rule> kRules = {
    // the selection brackets
    {"n_all:l_d_null,l_u_null,r_d_null", "n_all", kFree, 0},
    // "Confirm" and "Back", over every menu
    {"n_all2:n_ab", "n_ab", kEdge, 1},
    {"n_all2:n_ab,c_n,c_n1", "n_ab", kEdge, 1},
    // the area's name
    {"n_all:base_n,s_font_n", "n_all", kEdge, -1},
    // Collection
    {"n_all:b_base,w_bas06,w_bas05", "title_n", kEdge, -1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas11", kParts, 0},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas12", kParts, 0},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas13", kParts, 0},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas14", kParts, 0},
    {"n_all:b_base,w_bas06,w_bas05", "w_sen01", kFill, 0},
    {"n_all:b_base,w_bas06,w_bas05", "w_sen02", kFill, 0},
    {"n_all:b_base,w_bas06,w_bas05", "heart_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "wolf_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "item_0_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "item_1_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "item_2_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "fish_3_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "lett_4_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "stam_7_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "maki_5_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "kabu_6n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_10", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_07", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_06", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_05", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_21", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_04", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_03", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_02", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "gray_01", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "save_n", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "kazari10", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas07", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas08", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas01", kMove, -1},
    {"n_all:b_base,w_bas06,w_bas05", "kamen_n", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "center_n", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "option_n", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "kazari09", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas09", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas10", kMove, 1},
    {"n_all:b_base,w_bas06,w_bas05", "w_bas02", kMove, 1},
    // Golden Bugs
    {"n_all:base_a_n,info_n,title_n", "title_n", kEdge, -1},
    {"n_all:base_a_n,info_n,title_n", "base_a_n/base_p04", kPaper, 0},
    {"n_all:base_a_n,info_n,title_n", "base_a_n/base_p05", kPaper, 0},
    {"n_all:base_a_n,info_n,title_n", "base_a_n/base_p06", kPaper, 0},
    {"n_all:base_a_n,info_n,title_n", "base_a_n/base_p07", kPaper, 0},
    {"n_all:base_a_n,info_n,title_n", "g_i_null", kMove, -0.5},
    {"n_all:base_a_n,info_n,title_n", "imosen03", kMove, -1},
    {"n_all:in_win_n,w_d_mo_n", "in_win_n", kMove, 0.5},
    // Fish Journal
    {"n_all:base_a_n,menu,pict", "title_n", kEdge, -1},
    {"n_all:base_a_n,menu,pict", "base_a_n/base_p01", kParts, 1},
    {"n_all:base_a_n,menu,pict", "base_a_n/base_p02", kParts, 1},
    {"n_all:base_a_n,menu,pict", "base_a_n/base_p04", kParts, 1},
    {"n_all:base_a_n,menu,pict", "base_a_n/base_p05", kParts, 1},
    {"n_all:base_a_n,menu,pict", "menu", kMove, -0.5},
    {"n_all:base_a_n,menu,pict", "pict", kMove, 0.5},
    {"n_all:base_a_n,menu,pict", "desc", kMove, 0.5},
    {"n_all:base_a_n,menu,pict", "num_size", kMove, 0.5},
    {"n_all:base_a_n,menu,pict", "PICT_016", kMove, 0.5},
    // Skills
    {"n_all:base_a_n,info_n,w_sha_l", "title_n", kEdge, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_00_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_01_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_02_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_03_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_04_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_05_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "let_06_n", kMove, -1},
    {"n_all:base_a_n,info_n,w_sha_l", "base_p04", kMove, 0.6},
    {"n_all:base_a_n,info_n,w_sha_l", "base_p05", kMove, 0.6},
    {"n_all:in_win_n", "in_win_n", kMove, 0.6},
    // Letters
    {"n_all:title_n", "title_n", kEdge, -1},
    {"n_all:menu_sld,menu_itm", "n_all", kMove, -1},
    {"n_all:base_a_n,letter", "letter", kMove, 0.6},
    {"n_all:base_a_n,letter", "pageTurn", kMove, 0.6},
    // Stamps
    {"n_all:bg_n,title_n", "title_n", kEdge, -1},
    {"n_all:n_info,N_arrowl,N_arrowr", "N_postbt", kEdge, 1},
    // Options
    {"n_all:base_a_n,title_n", "title_n", kEdge, -1},
    // the maps: the plate, the area's name on it, and "Back"
    {"n_all:b_base,b_base1,b_base2", "w_black0", kEdge, -1},
    {"n_all1:sub_n_n,name_n,n_all", "name_n", kEdge, -1},
    {"n_all1:sub_n_n,name_n,n_all", "cont_tn1", kEdge, -1},
    {"n_all1:sub_n_n,name_n,n_all", "PICT_001", kEdge, -1},
    {"Null:back_l,light,portal", "Null", kThere, 0},
    // the dungeon map: the plate, the lines, what was found at the right, the floors and what marks them at the left
    {"n_all:b_base,w_bas01,w_bas03", "title_n", kEdge, -1},
    {"n_all:b_base,w_bas01,w_bas03", "w_bas01k", kFill, 1},
    {"n_all:b_base,w_bas01,w_bas03", "w_btn_k2", kFill, 1},
    {"n_all:b_base,w_bas01,w_bas03", "s_n_all", kMove, 0.6},
    {"n_all:s_n_all,rink_nul,boss_nul", "s_n_all", kMove, -0.6},
    {"n_all:s_n_all,rink_nul,boss_nul", "rink_nul", kMove, -0.6},
    {"n_all:s_n_all,rink_nul,boss_nul", "boss_nul", kMove, -0.6},
};

// WWHD_TEST_LAYOUT=<file>: other rules, a line each ("screen pane mode by"), to try a layout without building the game
std::vector<Rule> load() {
    const char* path = getenv("WWHD_TEST_LAYOUT");
    std::FILE* f = path ? std::fopen(path, "r") : nullptr;
    if (!f) return kRules;
    static const char* const kNames[] = {"page", "edge", "move", "fill", "art", "paper", "parts", "there", "free", "hide"};
    std::vector<Rule> v;
    char line[256], screen[96], pane[32], mode[16];
    double by;
    while (std::fgets(line, sizeof line, f)) {
        by = 0;
        if (line[0] == '#' || std::sscanf(line, "%95s %31s %15s %lf", screen, pane, mode, &by) < 3) continue;
        for (int m = kPage; m <= kHide; m++)
            if (!strcmp(mode, kNames[m])) v.push_back({strdup(screen), strdup(pane), (Mode)m, by});
    }
    std::fclose(f);
    return v;
}
}  // namespace

const std::vector<Rule>& rules() {
    static const std::vector<Rule> v = load();
    return v;
}
}  // namespace menu_layout
