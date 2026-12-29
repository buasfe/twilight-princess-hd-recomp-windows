// Twilight Princess HD: the program a release starts (SDL3 + Dear ImGui).
//
// The release contains no game code, so the first start prepares the game once (choose the dump,
// keys for a disc image, then extract/translate/compile); later starts launch the built game directly, without a
// window of their own. Holding Shift while starting (macOS, Windows) or --setup opens the setup
// screens again (repair, update, change the game).
//
// Only a front end. Everything the installation does (keys, extraction, recompiling, compiling,
// the app) is tools/installer/setup.py, which this program runs as a child process
// through the release's own launcher ("Install Twilight Princess HD.command" or install.sh; they also fetch Python
// where needed) or, on Windows, directly with the embeddable Python the release ships in tools\python
// (console_setup_win.cpp), with --gui-protocol: JSON lines on the child's stdout (events) and stdin (requests).
// See tools/installer/README.md.
//
// Keys: a pasted Wii U common key is sent once over the stdin pipe and the buffer is cleared;
// it is never shown, logged, stored or put on a command line.
//
// Options (any other arguments are passed on to setup.py, e.g. --data-dir DIR --app-dir DIR):
//   --automate FILE      scripted run for tests (see run_automation below)
//   --screenshots DIR    where --automate / --self-test write PNG screenshots
//   --self-test          start setup.py, wait for its hello, render the welcome screen, exit 0
//   --console-setup ARGS (Windows, first argument only) the setup in the console window this program was
//                        started from: run setup.py ARGS with the bundled Python, exit with its exit code
//                        (tools\Setup in a console window.bat)
// With SDL_VIDEO_DRIVER=offscreen the window is never shown (software rendering).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <cerrno>

#ifdef _WIN32
#include <windows.h>

#include "console_setup_win.h"
#ifdef WWHD_SETUP_VULKAN_CHECK
#include "vulkan_preflight_win.h"
#endif
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#endif

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

// the release's terminal setup (the fallback), as the player sees it in the release folder
#if defined(__APPLE__)
#define SETUP_IN_TERMINAL "tools/Setup in Terminal.command"
#elif defined(_WIN32)
#define SETUP_IN_TERMINAL "tools\\Setup in a console window.bat"
#else
#define SETUP_IN_TERMINAL "tools/setup-in-terminal.sh"
#endif

// ---------------------------------------------------------------------------------------------
// minimal JSON (the protocol's own messages only)

struct J {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<J> a;
    std::vector<std::pair<std::string, J>> o;

    const J* get(const char* k) const {
        for (auto& kv : o)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string str(const char* k, const std::string& def = "") const {
        const J* v = get(k);
        return v && v->t == Str ? v->s : def;
    }
    bool boolean(const char* k) const {
        const J* v = get(k);
        return v && v->t == Bool && v->b;
    }
    double num(const char* k) const {
        const J* v = get(k);
        return v && v->t == Num ? v->n : 0;
    }
    bool is_null(const char* k) const {
        const J* v = get(k);
        return !v || v->t == Null;
    }
};

struct JParser {
    const char* p;
    const char* e;
    bool ok = true;
    void ws() {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    }
    static void put_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) out += (char)(0xC0 | (cp >> 6)), out += (char)(0x80 | (cp & 0x3F));
        else if (cp < 0x10000)
            out += (char)(0xE0 | (cp >> 12)), out += (char)(0x80 | ((cp >> 6) & 0x3F)), out += (char)(0x80 | (cp & 0x3F));
        else
            out += (char)(0xF0 | (cp >> 18)), out += (char)(0x80 | ((cp >> 12) & 0x3F)),
                out += (char)(0x80 | ((cp >> 6) & 0x3F)), out += (char)(0x80 | (cp & 0x3F));
    }
    unsigned hex4() {
        if (e - p < 4) return ok = false, 0;
        unsigned v = 0;
        for (int i = 0; i < 4; i++) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else ok = false;
        }
        return v;
    }
    std::string string() {
        std::string out;
        p++;  // opening quote
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                p++;
                char c = *p++;
                switch (c) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        p += 2;
                        unsigned lo = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    put_utf8(out, cp);
                    break;
                }
                default: out += c;
                }
            } else {
                out += *p++;
            }
        }
        if (p < e) p++;
        else ok = false;
        return out;
    }
    J value() {
        J v;
        ws();
        if (p >= e) return ok = false, v;
        if (*p == '{') {
            v.t = J::Obj;
            p++;
            ws();
            if (p < e && *p == '}') return p++, v;
            while (ok && p < e) {
                ws();
                if (p >= e || *p != '"') return ok = false, v;
                std::string k = string();
                ws();
                if (p >= e || *p != ':') return ok = false, v;
                p++;
                v.o.emplace_back(k, value());
                ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == '}') { p++; break; }
                return ok = false, v;
            }
        } else if (*p == '[') {
            v.t = J::Arr;
            p++;
            ws();
            if (p < e && *p == ']') return p++, v;
            while (ok && p < e) {
                v.a.push_back(value());
                ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == ']') { p++; break; }
                return ok = false, v;
            }
        } else if (*p == '"') {
            v.t = J::Str;
            v.s = string();
        } else if (!strncmp(p, "true", 4)) {
            v.t = J::Bool, v.b = true, p += 4;
        } else if (!strncmp(p, "false", 5)) {
            v.t = J::Bool, p += 5;
        } else if (!strncmp(p, "null", 4)) {
            p += 4;
        } else {
            char* end = nullptr;
            v.t = J::Num;
            v.n = SDL_strtod(p, &end);
            if (end == p) ok = false;
            p = end;
        }
        return v;
    }
};

static bool parse_json(const std::string& s, J& out) {
    JParser jp{s.data(), s.data() + s.size()};
    out = jp.value();
    return jp.ok && out.t == J::Obj;
}

static std::string jstr(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += (char)c;
        else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else o += (char)c;
    }
    return o + "\"";
}

// ---------------------------------------------------------------------------------------------
// the setup.py child process

struct Child {
    SDL_Process* proc = nullptr;
    std::string partial;
    std::deque<std::string> lines;
    bool exited = false;
    int exit_code = 0;

    bool start(const std::vector<std::string>& args, const std::string& cwd) {
        std::vector<const char*> argv;
        for (auto& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)argv.data());
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, cwd.c_str());
#ifdef _WIN32
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // no console window
#endif
        proc = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        return proc != nullptr;
    }

    void poll() {
        if (!proc) return;
        SDL_IOStream* out = SDL_GetProcessOutput(proc);
        char buf[16384];
        for (;;) {
            size_t n = out ? SDL_ReadIO(out, buf, sizeof buf) : 0;
            if (n == 0) break;
            partial.append(buf, n);
        }
        size_t pos;
        while ((pos = partial.find('\n')) != std::string::npos) {
            std::string l = partial.substr(0, pos);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            partial.erase(0, pos + 1);
        }
        if (!exited && SDL_WaitProcess(proc, false, &exit_code)) exited = true;
    }

    bool send(const std::string& json) {
        if (!proc || exited) return false;
        SDL_IOStream* in = SDL_GetProcessInput(proc);
        if (!in) return false;
        std::string l = json + "\n";
        bool ok = SDL_WriteIO(in, l.data(), l.size()) == l.size();
        SDL_FlushIO(in);
        return ok;
    }

    void stop(bool kill) {
        if (!proc) return;
        if (kill && !exited) SDL_KillProcess(proc, true);
        else if (!exited) {
            send("{\"cmd\":\"quit\"}");
            for (int i = 0; i < 50 && !SDL_WaitProcess(proc, false, &exit_code); i++) SDL_Delay(20);
            if (!SDL_WaitProcess(proc, false, &exit_code)) SDL_KillProcess(proc, true);
        }
        SDL_DestroyProcess(proc);
        proc = nullptr;
    }
};

static bool run_quick(const std::vector<std::string>& args) {
    std::vector<const char*> argv;
    for (auto& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) return false;
    int code = -1;
    SDL_WaitProcess(p, true, &code);
    SDL_DestroyProcess(p);
    return code == 0;
}

// ---------------------------------------------------------------------------------------------
// starting the built game

static std::string g_exe, g_game_dir, g_data_dir;  // set when the game is ready to start

// Replaces this process with the game (macOS, Linux; the Dock keeps showing "Twilight Princess HD") or starts
// it and returns (Windows). The game runs in the data folder (its crash logs go to data/captures).
static bool launch_game() {
    std::string save = g_data_dir + "/save";
#ifdef _WIN32
    auto wide = [](const std::string& u) {
        int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 1) MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, w.data(), n);
        return w;
    };
    std::wstring cmd = L"\"" + wide(g_exe) + L"\" --game \"" + wide(g_game_dir) + L"\" --save \"" + wide(save) + L"\"";
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    std::wstring cwd = wide(g_data_dir);
    if (!CreateProcessW(wide(g_exe).c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    if (chdir(g_data_dir.c_str()) != 0) return false;
    const char* argv[] = {g_exe.c_str(), "--game", g_game_dir.c_str(), "--save", save.c_str(), nullptr};
    execv(g_exe.c_str(), (char* const*)argv);
    return false;  // only reached when exec failed
#endif
}

static bool shift_held() {
#if defined(__APPLE__)
    return (CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & kCGEventFlagMaskShift) != 0;
#elif defined(_WIN32)
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
#else
    return false;  // Linux: start with --setup (also a menu action of the shortcut)
#endif
}

// ---------------------------------------------------------------------------------------------
// state

enum class Screen { Starting, NeedCLT, Menu, Welcome, Update, Location, Source, Keys, Installing, Error, Save, Cinematic, Done, Fatal };

static const char* screen_name(Screen s) {
    switch (s) {
    case Screen::Starting: return "starting";
    case Screen::NeedCLT: return "clt";
    case Screen::Menu: return "menu";
    case Screen::Welcome: return "welcome";
    case Screen::Location: return "location";
    case Screen::Update: return "update";
    case Screen::Source: return "source";
    case Screen::Keys: return "keys";
    case Screen::Installing: return "installing";
    case Screen::Error: return "error";
    case Screen::Save: return "save";
    case Screen::Cinematic: return "cinematic";
    case Screen::Done: return "done";
    case Screen::Fatal: return "fatal";
    }
    return "?";
}

struct Step {
    std::string id, title;
    int state = 0;  // 0 waiting, 1 running, 2 done, 3 failed
    double done = 0, total = 0;
    std::string detail;
};

struct App {
    std::string pkg;                   // the unpacked release folder
    std::vector<std::string> passthru;  // arguments for setup.py
    Child child;
    Screen screen = Screen::Starting;
    bool reset_scroll = true;
    std::string fatal;         // what failed (shown under "Setup could not continue")
    std::string fatal_hint;    // what to do about it
    std::string fatal_folder;  // a folder the fatal screen offers to show (e.g. where the app really is)
    std::string fatal_log;     // where the failure was written down

    // hello
    bool hello = false;
    std::string version, data_dir, app_dir, log_path, platform;
    bool installed = false, game_files = false;
    std::string installed_version;

    // requests
    int next_id = 1, pending_id = 0;
    std::string pending_cmd;

    // source and keys
    std::string source_path, source_kind;  // kind: image | archive (Cemu .wua, no keys) | folder
    std::string probe_msg;
    bool probe_ok = false;
    std::string disc_key_found, disc_key_file, common_key_found, common_key_file;
    int common_mode = 0;  // 0 key file, 1 paste
    char paste[128] = {};
    std::string keys_msg;

    // install
    std::vector<Step> steps;
    int current = -1;
    std::string install_source, install_dir, location_msg;
    double location_free = 0;
    bool location_ok = true;
    std::string previous_dir, previous_version, previous_msg;  // an earlier installation to copy from (setup.py: previous)
    std::string error_msg, error_back;  // error_back: screen name for Retry
    std::string result_app;

    // portable release
    bool portable = false;
    std::string package, game_dir;
    double free_bytes = 0, source_bytes = 0, toolchain_bytes = 0;
    bool opt_remove_toolchain = true, opt_shortcut = false;
    std::deque<std::pair<std::string, std::string>> queue;  // requests to send one after another
    std::string after;                                       // then: play | quit | open
    bool exec_game = false;                                  // start the game when the window has closed

    // save import (Cemu or Wii U)
    std::string cemu_save, save_msg;  // cemu_save: Cemu's save of the game, when setup.py found one
    bool save_ok = false;
    Screen save_back = Screen::Menu;

#ifdef _WIN32
    std::string cinematic_iso, cinematic_ffmpeg, cinematic_message;
    bool cinematic_ready = false, cinematic_ok = false;
    Screen cinematic_back = Screen::Menu;
#endif

    // log
    std::vector<std::string> log;
    bool log_scroll = false;
    std::string toast;
    double toast_until = 0;

    // file dialogs answer on any thread
    std::mutex dlg_mu;
    std::string dlg_target, dlg_result;
    bool dlg_done = false;

    // CLT (macOS)
    double clt_next_check = 0;
    bool clt_install_started = false;

    // automation
    bool self_test = false;
    std::string shots_dir;
    J script;
    size_t script_pos = 0;
    int stable_frames = 0, ready_frames = 0;
    bool shot_taken = false;
    double step_started = 0;
    std::string autoclick;
    std::string shot_pending;
    int exit_code = -1;
    std::string last_screen;
};

static App A;

static void addlog(const std::string& s) {
    A.log.push_back(s);
    A.log_scroll = true;
}

static void go(Screen s) {
    A.screen = s;
    A.reset_scroll = true;
}

static void fail(const std::string& what, const std::string& todo, const std::string& folder = "");

static int request(const std::string& cmd, const std::string& fields) {
    int id = A.next_id++;
    std::string json = "{\"cmd\":" + jstr(cmd) + ",\"id\":" + std::to_string(id) + (fields.empty() ? "" : "," + fields) + "}";
    A.pending_id = id;
    A.pending_cmd = cmd;
    if (!A.child.send(json))
        fail("The setup process is not running any more (request \"" + cmd + "\" could not be sent" +
                 (A.child.exited ? ", it ended with exit code " + std::to_string(A.child.exit_code) : std::string()) + ").",
             "Open Twilight Princess HD again; finished steps are kept. If it happens again, click \"Copy log\" and attach the "
             "log to a bug report.");
    return id;
}

static bool busy() { return A.pending_id != 0; }

// ---------------------------------------------------------------------------------------------
// look

static ImFont* g_font = nullptr;
static ImFont* g_display_font = nullptr;
static const ImVec4 ACCENT(0.50f, 0.78f, 0.72f, 1.0f);
static const ImVec4 GOLD(0.89f, 0.76f, 0.52f, 1.0f);
static const ImVec4 GOOD(0.58f, 0.81f, 0.69f, 1.0f);
static const ImVec4 BAD(0.99f, 0.64f, 0.58f, 1.0f);
static const ImVec4 MUTED(0.66f, 0.73f, 0.69f, 1.0f);
static const ImVec4 INK(0.08f, 0.11f, 0.11f, 1.0f);

static float ui(float value) { return value * ImGui::GetStyle().FontScaleDpi; }

static void load_fonts() {
    ImGuiIO& io = ImGui::GetIO();
#ifdef _WIN32
    wchar_t windows[MAX_PATH];
    UINT chars = GetWindowsDirectoryW(windows, MAX_PATH);
    std::string fonts;
    if (chars > 0 && chars < MAX_PATH) {
        int bytes = WideCharToMultiByte(CP_UTF8, 0, windows, (int)chars, nullptr, 0, nullptr, nullptr);
        if (bytes > 0) {
            fonts.resize(bytes);
            WideCharToMultiByte(CP_UTF8, 0, windows, (int)chars, fonts.data(), bytes, nullptr, nullptr);
            fonts += "/Fonts/";
        }
    }
    if (!fonts.empty()) {
        std::string body = fonts + "segoeui.ttf";
        std::string title = fonts + "georgia.ttf";
        SDL_PathInfo info;
        if (SDL_GetPathInfo(body.c_str(), &info))
            g_font = io.Fonts->AddFontFromFileTTF(body.c_str(), 17.0f);
        if (SDL_GetPathInfo(title.c_str(), &info))
            g_display_font = io.Fonts->AddFontFromFileTTF(title.c_str(), 28.0f);
    }
#endif
    if (!g_font) {
        ImFontConfig cfg;
        cfg.SizePixels = 17.0f;
        g_font = io.Fonts->AddFontDefaultVector(&cfg);
    }
    io.FontDefault = g_font;
    if (!g_display_font) g_display_font = g_font;
}

static void apply_style(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(30, 22);
    st.FramePadding = ImVec2(13, 8);
    st.ItemSpacing = ImVec2(10, 10);
    st.FrameRounding = 4;
    st.GrabRounding = 4;
    st.ChildRounding = 6;
    st.PopupRounding = 6;
    st.WindowRounding = 0;
    st.FrameBorderSize = 1;
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = INK;
    c[ImGuiCol_PopupBg] = ImVec4(.10f, .16f, .16f, 1);
    c[ImGuiCol_ChildBg] = ImVec4(.11f, .17f, .17f, 1);
    c[ImGuiCol_Border] = ImVec4(.29f, .37f, .34f, 1);
    c[ImGuiCol_Text] = ImVec4(.94f, .91f, .83f, 1);
    c[ImGuiCol_TextDisabled] = MUTED;
    c[ImGuiCol_Button] = ImVec4(.14f, .22f, .22f, 1);
    c[ImGuiCol_ButtonHovered] = ImVec4(.22f, .33f, .31f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(.27f, .40f, .38f, 1);
    c[ImGuiCol_FrameBg] = ImVec4(.09f, .14f, .14f, 1);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered];
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive];
    c[ImGuiCol_CheckMark] = GOLD;
    c[ImGuiCol_Header] = c[ImGuiCol_Button];
    c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered];
    c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive];
    c[ImGuiCol_NavCursor] = GOLD;
    c[ImGuiCol_Separator] = c[ImGuiCol_Border];
    c[ImGuiCol_TextSelectedBg] = ImVec4(.31f, .48f, .43f, .65f);
    st.ScaleAllSizes(scale);
    st.FontScaleDpi = scale;
}

static void heading(const char* text, float size = 28.0f) {
    ImGui::PushFont(g_display_font, size);
    ImGui::TextWrapped("%s", text);
    ImGui::PopFont();
}

// An original diamond seal and angular linework drawn from primitives.
static void diamond(ImDrawList* draw, ImVec2 c, float x, float y, ImU32 color, float stroke) {
    const ImVec2 points[] = {{c.x, c.y - y}, {c.x + x, c.y}, {c.x, c.y + y}, {c.x - x, c.y}};
    draw->AddPolyline(points, 4, color, stroke, ImDrawFlags_Closed);
}

static void lower_artwork(ImDrawList* draw, ImVec2 p, ImVec2 size) {
    const ImVec2 center(p.x + size.x * .57f, p.y + size.y - ui(48));
    const float width = std::min(ui(290), size.x * .29f);
    const float height = ui(110);
    for (float scale : {1.0f, .83f, .55f}) {
        diamond(draw, center, width * scale, height * scale, IM_COL32(152, 176, 145, 28), ui(1));
    }
    diamond(draw, center, ui(13), ui(22), IM_COL32(224, 190, 122, 48), ui(1));
    for (float side : {-1.0f, 1.0f}) {
        const ImVec2 branch[] = {
            {center.x + side * ui(26), center.y - ui(18)},
            {center.x + side * width * .25f, center.y - ui(44)},
            {center.x + side * width * .40f, center.y - ui(44)},
            {center.x + side * width * .54f, center.y - ui(65)},
            {center.x + side * width * .64f, center.y - ui(65)}
        };
        draw->AddPolyline(branch, 5, IM_COL32(113, 190, 175, 48), ui(1));
        diamond(draw, branch[4], ui(4), ui(4), IM_COL32(224, 190, 122, 58), ui(1));
    }
}

static void atmosphere() {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    ImVec2 p = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImVec2 q(p.x + size.x, p.y + size.y);
    d->PushClipRect(p, q, false);
    d->AddRectFilledMultiColor(p, q, IM_COL32(15, 22, 24, 255), IM_COL32(29, 51, 50, 255),
                               IM_COL32(19, 31, 35, 255), IM_COL32(11, 17, 22, 255));
    ImVec2 c(q.x - ui(93), p.y + ui(50));
    for (int i = 0; i < 5; ++i) {
        float r = ui(38.0f + i * 18.0f);
        diamond(d, c, r, r * .60f, IM_COL32(135, 184, 169, 25 - i * 3), ui(1));
    }
    for (int i = 0; i < 13; ++i) {
        ImVec2 speck(q.x - ui(20 + (i * 47) % 220), p.y + ui(12 + (i * 31) % 104));
        d->AddCircleFilled(speck, ui(i % 4 == 0 ? 1.5f : 0.8f), IM_COL32(215, 188, 128, 48));
    }
    // Contours sit below the page copy, with no texture or imported artwork.
    for (int i = 0; i < 5; ++i) {
        const float y = q.y - ui(25.0f + i * 15.0f);
        const ImVec2 ridge[] = {{p.x + size.x * .33f, q.y}, {p.x + size.x * .56f, y}, {p.x + size.x * .70f, y},
                                {p.x + size.x * .84f, y - ui(51)}, {q.x, y - ui(51)}};
        d->AddPolyline(ridge, 5, IM_COL32(100, 151, 142, 15 + i * 2), ui(1));
    }
    lower_artwork(d, p, size);
    d->AddRect(ImVec2(p.x + ui(9), p.y + ui(9)), ImVec2(q.x - ui(9), q.y - ui(9)),
               IM_COL32(175, 156, 109, 72));
    d->AddLine(ImVec2(p.x + ui(25), p.y + ui(9)), ImVec2(p.x + ui(112), p.y + ui(9)),
               IM_COL32(226, 193, 131, 190), ui(2));
    d->PopClipRect();
}

static void masthead() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 seal(p.x + ui(23), p.y + ui(28));
    ImDrawList* d = ImGui::GetWindowDrawList();
    diamond(d, seal, ui(21), ui(25), ImGui::GetColorU32(GOLD), ui(1));
    diamond(d, seal, ui(15), ui(18), ImGui::GetColorU32(ACCENT), ui(1));
    diamond(d, seal, ui(5), ui(9), ImGui::GetColorU32(GOLD), ui(2));
    ImGui::Dummy(ImVec2(ui(45), ui(55)));
    ImGui::SameLine(0, ui(14));
    ImGui::BeginGroup();
    heading("Twilight Princess HD: Recompiled", 26);
    ImGui::TextColored(ACCENT, "%s", A.platform.rfind("windows", 0) == 0
#ifdef _WIN32
                      || A.platform.empty()
#endif
                      ? "WINDOWS EDITION  /  SETUP" : "LOCAL SETUP");
    ImGui::EndGroup();
    ImGui::Separator();
}

static void journey(int active) {
    const char* labels[] = {"Install location", "Game files", "Local build"};
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine(0, ui(24));
        const ImVec4& color = i == active ? GOLD : i < active ? ACCENT : MUTED;
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 c(p.x + ui(5), p.y + ImGui::GetFrameHeight() * .5f);
        diamond(ImGui::GetWindowDrawList(), c, ui(4), ui(4), ImGui::GetColorU32(color), ui(i == active ? 2 : 1));
        ImGui::Dummy(ImVec2(ui(11), ImGui::GetFrameHeight()));
        ImGui::SameLine(0, ui(5));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(color, "%s", labels[i]);
    }
}

static void progress_track(double fraction) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = ui(6);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(10, 18, 20, 255), ui(3));
    d->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(78, 99, 89, 255), ui(3));
    float filled = w * (float)std::clamp(fraction, 0.0, 1.0);
    if (filled > 0)
        d->AddRectFilled(p, ImVec2(p.x + filled, p.y + h), ImGui::GetColorU32(GOLD), ui(3));
    if (filled > ui(4) && filled < w - ui(4))
        diamond(d, ImVec2(p.x + filled, p.y + h * .5f), ui(3), ui(5), ImGui::GetColorU32(GOLD), ui(1));
    ImGui::Dummy(ImVec2(w, h));
}

static void muted(const std::string& t) {
    ImGui::PushStyleColor(ImGuiCol_Text, MUTED);
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
}

static void colored(const ImVec4& col, const std::string& t) {
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::TextWrapped("%s", t.c_str());
    ImGui::PopStyleColor();
}

// The shape, fill and glyph carry the state independently of color.
static void mark(int state) {
    float sz = ImGui::GetFontSize();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 c(p.x + sz * .5f, p.y + sz * .55f);
    float r = sz * .43f;
    const ImVec2 points[] = {{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
    const ImU32 ink = ImGui::GetColorU32(INK);
    if (state == 2) {
        dl->AddConvexPolyFilled(points, 4, ImGui::GetColorU32(GOOD));
        dl->AddLine(ImVec2(c.x - r * .43f, c.y), ImVec2(c.x - r * .08f, c.y + r * .30f), ink, ui(1.5f));
        dl->AddLine(ImVec2(c.x - r * .08f, c.y + r * .30f), ImVec2(c.x + r * .38f, c.y - r * .26f), ink, ui(1.5f));
    } else if (state == 3) {
        dl->AddConvexPolyFilled(points, 4, ImGui::GetColorU32(BAD));
        float d = r * .28f;
        dl->AddLine(ImVec2(c.x - d, c.y - d), ImVec2(c.x + d, c.y + d), ink, ui(1.5f));
        dl->AddLine(ImVec2(c.x - d, c.y + d), ImVec2(c.x + d, c.y - d), ink, ui(1.5f));
    } else if (state == 1) {
        diamond(dl, c, r, r, ImGui::GetColorU32(GOLD), ui(1.4f));
        float pulse = .72f + .20f * std::sin((float)ImGui::GetTime() * 3);
        diamond(dl, c, r * .46f, r * .46f, ImGui::GetColorU32(ImVec4(GOLD.x, GOLD.y, GOLD.z, pulse)), ui(1));
    } else {
        diamond(dl, c, r * .76f, r * .76f, ImGui::GetColorU32(MUTED), ui(1));
    }
    ImGui::Dummy(ImVec2(sz * 1.1f, sz));
    ImGui::SameLine();
}

// a button that the automation can also press by its label
static bool button(const char* label, const ImVec2& size = ImVec2(0, 0), bool primary = false, bool enabled = true) {
    if (!enabled) ImGui::BeginDisabled();
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, ACCENT);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.66f, 0.89f, 0.82f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.43f, 0.69f, 0.64f, 1));
        ImGui::PushStyleColor(ImGuiCol_Text, INK);
    }
    bool pressed = ImGui::Button(label, size);
    if (primary) ImGui::PopStyleColor(4);
    if (!enabled) ImGui::EndDisabled();
    std::string visible = label;
    if (size_t h = visible.find("##"); h != std::string::npos) visible = visible.substr(0, h);
    if (enabled && !A.autoclick.empty() && A.autoclick == visible) {
        A.autoclick.clear();
        pressed = true;
    }
    return pressed;
}

// radio buttons with the regular text height (the frame padding of the big buttons makes them huge)
static bool radio(const char* label, int* v, int value) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
    bool r = ImGui::RadioButton(label, v, value);
    ImGui::PopStyleVar();
    return r;
}

static bool checkbox(const char* label, bool* v) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
    bool r = ImGui::Checkbox(label, v);
    ImGui::PopStyleVar();
    return r;
}

static float button_w(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2 + ui(16);
}

// right-aligned row of buttons at the bottom of the window; returns the index pressed or -1
static int footer(std::initializer_list<const char*> labels, int primary = -1, int disabled_mask = 0) {
    float h = ImGui::GetFrameHeight() + ui(6);
    float y = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - h;
    float total = (labels.size() - 1) * ImGui::GetStyle().ItemSpacing.x;
    for (const char* l : labels) total += button_w(l);
    ImGui::SetCursorPos(ImVec2(std::max(ImGui::GetStyle().WindowPadding.x,
                                       ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - total),
                               std::max(y, ImGui::GetCursorPosY())));
    int i = 0, hit = -1;
    for (const char* l : labels) {
        if (i) ImGui::SameLine();
        if (button(l, ImVec2(button_w(l), h), i == primary, !(disabled_mask & (1 << i)))) hit = i;
        i++;
    }
    return hit;
}

static void show_toast(const std::string& t) {
    A.toast = t;
    A.toast_until = ImGui::GetTime() + 2.5;
}

// ---------------------------------------------------------------------------------------------
// actions

static std::string read_file(const std::string& path) {
    size_t n = 0;
    void* d = path.empty() ? nullptr : SDL_LoadFile(path.c_str(), &n);
    if (!d) return "";
    std::string s((const char*)d, n);
    SDL_free(d);
    return s;
}

static void copy_log() {
    std::string text = read_file(A.log_path);
    text += "\n---- installer window ----\n";
    if (!A.fatal.empty()) text += "Setup could not continue: " + A.fatal + "\n" + A.fatal_hint + "\n";
    for (auto& l : A.log) text += l + "\n";
    SDL_SetClipboardText(text.c_str());
    show_toast("The log is on the clipboard.");
}

static std::string file_url(const std::string& path) {
    std::string u = "file://";
#ifdef _WIN32
    u += "/";
#endif
    for (unsigned char c : path) {
        if (isalnum(c) || strchr("/-_.~:", c)) u += (char)(c == '\\' ? '/' : c);
        else if (c == '\\') u += '/';
        else {
            char b[4];
            snprintf(b, sizeof b, "%%%02X", c);
            u += b;
        }
    }
    return u;
}

static void open_folder(const std::string& path) {
    SDL_OpenURL(file_url(path).c_str());
}

static void SDLCALL dialog_cb(void*, const char* const* files, int) {
    std::lock_guard<std::mutex> lk(A.dlg_mu);
    A.dlg_result = (files && files[0]) ? files[0] : "";
    A.dlg_done = true;
}

static SDL_Window* g_window = nullptr;

static void choose_file(const std::string& target, const SDL_DialogFileFilter* filters, int nf) {
    {
        std::lock_guard<std::mutex> lk(A.dlg_mu);
        A.dlg_target = target;
        A.dlg_done = false;
    }
    SDL_ShowOpenFileDialog(dialog_cb, nullptr, g_window, filters, nf, nullptr, false);
}

static void choose_folder(const std::string& target) {
    {
        std::lock_guard<std::mutex> lk(A.dlg_mu);
        A.dlg_target = target;
        A.dlg_done = false;
    }
    SDL_ShowOpenFolderDialog(dialog_cb, nullptr, g_window, nullptr, false);
}

static void set_source(const std::string& path) {
    A.source_path = path;
    A.probe_ok = false;
    A.probe_msg = "Checking...";
    A.disc_key_found.clear();
    A.common_key_found.clear();
    A.disc_key_file.clear();
    A.keys_msg.clear();
    request("probe", "\"path\":" + jstr(path));
}

// Any change to the key inputs makes the result of the last check stale: drop its message (neutral
// state until the next "Check keys").
static void keys_changed() {
    if (A.pending_cmd != "check_keys") A.keys_msg.clear();
}

static void set_disc_key_file(const std::string& p) { A.disc_key_file = p, keys_changed(); }
static void set_common_key_file(const std::string& p) { A.common_key_file = p, keys_changed(); }
static void set_common_mode(int m) {
    if (A.common_mode != m) A.common_mode = m, keys_changed();
}
static void import_save(const std::string& path) {
    A.save_msg = "Copying the save...";
    request("import_save", "\"path\":" + jstr(path));
}
static void open_save_screen(Screen back) {
    A.save_back = back, A.save_msg.clear();
    go(Screen::Save);
}
#ifdef _WIN32
static void open_cinematic_screen(Screen back) {
    A.cinematic_back = back;
    A.cinematic_ready = false;
    A.cinematic_message.clear();
    request("get_cinematic", "");
    go(Screen::Cinematic);
}
#endif

static void apply_dialog(const std::string& target, const std::string& path) {
    if (path.empty()) return;
    if (target == "source") set_source(path);
    else if (target == "disc_key") set_disc_key_file(path);
    else if (target == "common_key") set_common_key_file(path);
    else if (target == "save") import_save(path);
#ifdef _WIN32
    else if (target == "cinematic_iso") {
        A.cinematic_iso = path;
        A.cinematic_message.clear();
    } else if (target == "cinematic_ffmpeg") {
        A.cinematic_ffmpeg = path;
        A.cinematic_message.clear();
    }
#endif
    else if (target == "previous") {
        A.previous_dir.clear();
        A.previous_msg = "Checking this folder...";
        request("previous", "\"path\":" + jstr(path));
    } else if (target == "location") {
        A.location_ok = false;
        A.location_msg = "Checking this folder...";
        request("location", "\"path\":" + jstr(path));
    }
}

static void start_install(const std::string& source) {
    A.install_source = source;
    A.steps.clear();
    A.current = -1;
    std::string f = "\"source\":" + jstr(source);
    if (source != "installed" && source != "previous") {
        f += ",\"path\":" + jstr(A.source_path);
        if (!A.install_dir.empty()) f += ",\"data_dir\":" + jstr(A.install_dir);
    }
    request("install", f);
    go(Screen::Installing);
}

static void check_keys() {
    std::string f = "\"image\":" + jstr(A.source_path);
    if (!A.disc_key_file.empty()) f += ",\"disc_key_file\":" + jstr(A.disc_key_file);
    if (A.common_mode == 1 && A.paste[0]) f += ",\"common_key_hex\":" + jstr(A.paste);
    else if (A.common_mode == 0 && !A.common_key_file.empty()) f += ",\"common_key_file\":" + jstr(A.common_key_file);
    A.keys_msg = "Checking the keys...";
    request("check_keys", f);
    f.assign(f.size(), '\0');                              // the request held the pasted key
    SDL_memset(A.paste, 0, sizeof A.paste);                // sent once; never kept
}

// ---------------------------------------------------------------------------------------------
// protocol events

static int step_index(const std::string& id) {
    for (size_t i = 0; i < A.steps.size(); i++)
        if (A.steps[i].id == id) return (int)i;
    return -1;
}

static void handle_reply(const J& ev) {
    std::string cmd = ev.str("cmd");
    bool ok = ev.boolean("ok");
    if ((int)ev.num("id") == A.pending_id) A.pending_id = 0, A.pending_cmd.clear();
    if (cmd == "probe") {
        A.probe_ok = ok;
        if (!ok) {
            A.probe_msg = ev.str("message");
            return;
        }
        A.source_kind = ev.str("kind");
        A.source_path = ev.str("path", A.source_path);
        A.disc_key_found = ev.str("disc_key");
        A.common_key_found = ev.str("common_key");
        A.source_bytes = ev.num("bytes");
        if (A.source_kind == "archive")  // setup.py says which title is used and why
            A.probe_msg = ev.str("message");
        else if (A.source_kind == "folder")
            A.probe_msg = ev.boolean("in_place") ? "Extracted game folder: Twilight Princess HD (USA). It is used where it is; "
                                                   "nothing is copied."
                                                 : "Extracted game folder: Twilight Princess HD (USA)";
        else
            A.probe_msg = "Wii U disc image. The game files are extracted from it into this folder (about 4.3 GB).";
    } else if (cmd == "location") {
        A.location_ok = ok;
        if (ok) {
            A.install_dir = ev.str("path");
            A.location_free = ev.num("free_bytes");
            A.location_msg.clear();
        } else {
            A.location_msg = ev.str("message");
        }
    } else if (cmd == "previous") {
        // an installation in a folder of its own becomes the current one: a hello follows and shows the menu
        A.previous_msg = ok ? "" : ev.str("message");
        A.previous_dir = ok && ev.boolean("copy") ? ev.str("data_dir") : "";
        A.previous_version = ev.str("version");
    } else if (cmd == "check_keys") {
        if (ok) {
            A.keys_msg.clear();
            start_install("image");
        } else {
            A.keys_msg = ev.str("message");
        }
    } else if (cmd == "install") {
        if (ok) {
            for (auto& s : A.steps)
                if (s.state != 3) s.state = 2;
            A.result_app = ev.str("app");
            A.toolchain_bytes = ev.num("toolchain_bytes");
            A.game_dir = ev.str("game_dir", A.game_dir);
            A.data_dir = ev.str("data_dir", A.data_dir);
            A.log_path = ev.str("log", A.log_path);
            A.free_bytes = ev.num("free_bytes");
            A.install_dir.clear();
            g_exe = ev.str("exe"), g_game_dir = A.game_dir, g_data_dir = A.data_dir;
            A.installed = true;
            addlog("Setup finished.");
            go(Screen::Done);
        } else {
            if (A.current >= 0 && A.current < (int)A.steps.size()) A.steps[A.current].state = 3;
            A.error_msg = ev.str("message");
            A.error_back = A.install_source == "installed" ? "menu" : A.install_source == "previous" ? "update" : "source";
            go(Screen::Error);
        }
    } else if (cmd == "remove_toolchain" || cmd == "shortcut") {
        if (!ok) addlog(ev.str("message"));
    } else if (cmd == "import_save") {
        A.save_ok = ok;
        A.save_msg = ev.str("message");
#ifdef _WIN32
    } else if (cmd == "get_cinematic") {
        A.cinematic_ready = A.cinematic_ok = ok;
        A.cinematic_iso = ev.str("iso");
        A.cinematic_ffmpeg = ev.str("ffmpeg");
        A.cinematic_message = ev.str("message");
    } else if (cmd == "set_cinematic") {
        A.cinematic_ok = ok;
        if (ok) {
            A.cinematic_iso = ev.str("iso");
            A.cinematic_ffmpeg = ev.str("ffmpeg");
        }
        A.cinematic_message = ev.str("message");
#endif
    }
}

static void handle_event(const J& ev) {
    std::string e = ev.str("event");
    if (e == "hello") {
        A.hello = true;
        if (A.version.empty()) A.version = ev.str("version");
        else if (ev.str("version") != A.version)
            addlog("note: setup.py reports version " + ev.str("version") + ", the package says " + A.version);
        A.data_dir = ev.str("data_dir");
        A.app_dir = ev.str("app_dir");
        A.log_path = ev.str("log");
        A.platform = ev.str("platform");
        A.game_files = ev.boolean("game_files");
        A.portable = ev.boolean("portable");
        A.package = ev.str("package");
        A.game_dir = ev.str("game_dir");
        A.free_bytes = ev.num("free_bytes");
        A.cemu_save = ev.str("cemu_save");
        const J* inst = ev.get("installed");
        A.installed = inst && inst->t == J::Obj;
        A.installed_version = A.installed ? inst->str("version") : "";
        if (A.installed) {
            A.result_app = inst->str("app");
            g_exe = inst->str("exe"), g_game_dir = inst->str("game_dir"), g_data_dir = A.data_dir;
        }
        go(A.installed ? Screen::Menu : Screen::Welcome);
    } else if (e == "log") {
        addlog(ev.str("text"));
    } else if (e == "plan") {
        A.steps.clear();
        if (const J* st = ev.get("steps"))
            for (auto& s : st->a) {
                Step x;
                x.id = s.str("id");
                x.title = s.str("title");
                A.steps.push_back(x);
            }
    } else if (e == "step") {
        int i = step_index(ev.str("id"));
        for (int k = 0; k < i; k++) A.steps[k].state = 2;
        if (i >= 0) A.steps[i].state = 1, A.current = i;
    } else if (e == "progress") {
        if (A.current >= 0) {
            Step& s = A.steps[A.current];
            s.done = ev.num("done");
            s.total = ev.num("total");
            s.detail = ev.str("detail");
        }
    } else if (e == "reply") {
        handle_reply(ev);
    } else if (e == "fatal") {
        fail(ev.str("message"), A.log_path.empty() ? "Fix what the message says and open Twilight Princess HD again."
                                                   : "Fix what the message says and open Twilight Princess HD again. The setup log is " +
                                                         A.log_path + ".");
    }
}

static std::string format_size(double b) {
    char t[32];
    if (b >= 1e9) snprintf(t, sizeof t, "%.1f GB", b / 1e9);
    else snprintf(t, sizeof t, "%.0f MB", b / 1e6);
    return t;
}

static void run_queue() {
    if (busy()) return;
    if (!A.queue.empty()) {
        auto r = A.queue.front();
        A.queue.pop_front();
        request(r.first, r.second);
        return;
    }
    if (A.after.empty()) return;
    std::string a = A.after;
    A.after.clear();
    if (a == "play" && (!A.portable || g_exe.empty())) {
        request("launch", "");  // setup.py starts the game (non-portable installs)
        A.after = "quit";
    } else if (a == "play") A.exec_game = true, A.exit_code = 0;
    else if (a == "quit") A.exit_code = 0;
}

static void pump_child() {
    run_queue();
    A.child.poll();
    while (!A.child.lines.empty()) {
        std::string l = A.child.lines.front();
        A.child.lines.pop_front();
        J ev;
        if (!l.empty() && l[0] == '{' && parse_json(l, ev)) handle_event(ev);
        else if (!l.empty()) addlog(l);  // the launcher's own output (e.g. fetching Python)
    }
    if (A.child.exited && A.screen != Screen::Fatal && A.exit_code < 0 && A.child.proc) {
        std::string code = "exit code " + std::to_string(A.child.exit_code);
        if (A.hello)
            fail("The setup process (tools/installer/setup.py) ended unexpectedly (" + code + ").",
                 "Open Twilight Princess HD again; finished steps are kept. The last lines it wrote are below" +
                     (A.log_path.empty() ? std::string(".") : ", its full log is " + A.log_path + ".") +
                     " If it happens again, click \"Copy log\" and attach the log to a bug report.");
        else
            fail("The setup process ended before it was ready (" + code + "; its output is below).",
                 "Its output usually says what is missing. You can also run the setup in a terminal: " SETUP_IN_TERMINAL
                 " in the release folder. If that fails too, click \"Copy log\" and attach the log to a bug report.");
    }
}

// ---------------------------------------------------------------------------------------------
// screens

static bool details_open = false;  // automation: show the log pane in screenshots

static bool details_header() {
    if (details_open) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    return ImGui::CollapsingHeader("Details");
}

// height left above the footer buttons (the footer is drawn at the bottom of the window)
static float space_above_footer() {
    return ImGui::GetContentRegionAvail().y - (ImGui::GetFrameHeight() + 8) - ImGui::GetStyle().ItemSpacing.y * 3;
}

static void page_header(const char* title, const std::string& sub = "") {
    heading(title);
    if (!sub.empty()) muted(sub);
    ImGui::Spacing();
}

static void log_pane(float height) {
    ImGui::BeginChild("log", ImVec2(0, height), ImGuiChildFlags_Borders);
    ImGui::PushStyleColor(ImGuiCol_Text, MUTED);
    for (auto& l : A.log) ImGui::TextUnformatted(l.c_str());
    ImGui::PopStyleColor();
    if (A.log_scroll) ImGui::SetScrollHereY(1.0f), A.log_scroll = false;
    ImGui::EndChild();
}

static void screen_starting() {
    page_header("Twilight Princess HD");
    ImGui::Spacing();
    mark(1);
    ImGui::TextUnformatted("Preparing the installer...");
    if (!A.log.empty()) log_pane(260);
}

static bool clt_ok() { return run_quick({"/usr/bin/xcode-select", "-p"}) && run_quick({"/usr/bin/xcrun", "--find", "clang"}); }

static void start_child();

static void screen_clt() {
    page_header("Apple's Command Line Tools are needed");
    ImGui::TextWrapped("Setup compiles the game on your Mac with Apple's free Command Line Tools (compiler and "
                       "Python). They are not installed yet.");
    ImGui::Spacing();
    if (!A.clt_install_started) {
        ImGui::TextWrapped("Click the button: Apple's installer opens. Click \"Install\" there and accept the license; it "
                           "takes a few minutes. Setup continues by itself afterwards.");
    } else {
        mark(1);
        ImGui::TextUnformatted("Waiting for the Command Line Tools installation to finish...");
    }
    if (ImGui::GetTime() > A.clt_next_check) {
        A.clt_next_check = ImGui::GetTime() + 3.0;
        if (clt_ok()) start_child();
    }
    int b = footer({"Quit", A.clt_install_started ? "Open Apple's installer again" : "Install Command Line Tools"}, 1);
    if (b == 0) A.exit_code = 0;
    if (b == 1) {
        run_quick({"/usr/bin/xcode-select", "--install"});
        A.clt_install_started = true;
    }
}


static bool can_choose_location() {
#ifdef _WIN32
    for (const auto& arg : A.passthru)
        if (arg == "--data-dir" || arg.rfind("--data-dir=", 0) == 0) return false;
    return A.portable;
#else
    return false;
#endif
}

static void select_location() {
    A.location_msg.clear();
    A.install_dir.clear();
    A.location_ok = true;
    go(can_choose_location() ? Screen::Location : Screen::Source);
}

static void screen_welcome() {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, GOLD);
    heading("Prepare your copy for PC", 38);
    ImGui::PopStyleColor();
    muted("Setup verifies your game and builds the native application on this PC. After setup, open the same launcher to play.");
    ImGui::Spacing();

    ImGui::BeginChild("requirements", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    heading("Before you begin", 23);
    ImGui::TextWrapped("Twilight Princess HD for Wii U, USA Rev 2 (v81). Choose a .wud or .wux image, a .wua Cemu "
                       "archive, or an extracted folder with code, content and meta.");
    muted("Disc images require your disc key and Wii U common key. Your keys and game files stay on this PC.");
#ifdef WWHD_SETUP_VULKAN_CHECK
    static std::string gpu_details;
    if (button("Check Vulkan compatibility", ImVec2(0, 0))) gpu_details = check_vulkan().details;
    if (!gpu_details.empty()) ImGui::TextWrapped("%s", gpu_details.c_str());
#endif
    ImGui::EndChild();
    ImGui::Spacing();
    muted("Windows Edition maintained by buasfe. Based on AsadSi's Twilight Princess HD recompilation, "
          "ZeldaWWHDRecomp and the work of their contributors.");
#ifdef _WIN32
    muted("By continuing, you agree to the Microsoft Distributable Code restrictions in tools/python/LICENSE.txt.");
#endif
    if (can_choose_location()) {  // a newly extracted release: the player may have an earlier one
        int b = footer({"Quit", "Update an earlier version...", "Continue"}, 2);
        if (b == 0) A.exit_code = 0;
        if (b == 1) go(Screen::Update);
        if (b == 2) select_location();
        return;
    }
    int b = footer({"Quit", "Continue"}, 1);
    if (b == 0) A.exit_code = 0;
    if (b == 1) select_location();
}

// Another version's installation: its data is copied into this release, or, when it is in a folder of its own, it
// becomes the current one (setup.py says hello again, which shows the menu with "Update to this release").
static void screen_update() {
    page_header("Update an earlier version", "Your saves, settings, controls and game files are used again. No keys or disc image are needed.");
    ImGui::BeginChild("previous", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    const bool found = !A.previous_dir.empty();
    heading(found ? ("Found " + A.previous_version).c_str() : "Where is it?", 23);
    if (found) ImGui::TextWrapped("%s", A.previous_dir.c_str());
    else ImGui::TextWrapped("Choose the folder you extracted the earlier release to, or the folder the game was installed in.");
    if (button("Choose folder...", ImVec2(0, 0), !found, !busy())) choose_folder("previous");
    if (!A.previous_msg.empty()) colored(busy() ? ACCENT : BAD, A.previous_msg);
    ImGui::EndChild();
    ImGui::Spacing();
    if (found) ImGui::TextWrapped("Everything is copied into this release. The earlier version stays as it is until you delete it.");
    ImGui::TextWrapped("Save in the game before you update: save states only work with the version that made them.");
    int b = footer({"Back", "Update"}, 1, !found || busy() ? 2 : 0);
    if (b == 0) go(Screen::Welcome);
    if (b == 1) start_install("previous");
}

static void screen_location() {
    journey(0);
    page_header("Choose where to install", "Setup keeps the compiled game, settings and saves in this folder.");
    ImGui::BeginChild("destination", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    bool custom = !A.install_dir.empty();
    heading(custom ? "Selected folder" : A.installed ? "Current installation" : "Default folder", 23);
    ImGui::TextWrapped("%s", (custom ? A.install_dir : A.data_dir).c_str());
    muted(format_size(custom ? A.location_free : A.free_bytes) + " free");
    ImGui::EndChild();
    if (button("Choose an empty folder...", ImVec2(0, 0), A.installed, !busy())) choose_folder("location");
    if (!A.installed && (custom || !A.location_ok)) {
        ImGui::SameLine();
        if (button("Use default folder", ImVec2(0, 0), false, !busy())) {
            A.install_dir.clear();
            A.location_msg.clear();
            A.location_ok = true;
        }
    }
    if (!A.location_msg.empty()) colored(A.location_ok || busy() ? ACCENT : BAD, A.location_msg);
    if (A.installed) muted("Setup will build a separate copy and keep your existing installation and saves.");
    else muted("Disc images and Cemu archives need room for the extracted files. Setup also needs free space for "
               "the compiler and build files.");
    int b = footer({"Back", "Continue"}, 1, !A.location_ok || busy() || (A.installed && !custom) ? 2 : 0);
    if (b == 0) go(A.installed ? Screen::Menu : Screen::Welcome);
    if (b == 1) go(Screen::Source);
}

static void screen_menu() {
    bool update = A.installed_version != A.version;
    page_header(A.portable ? "Twilight Princess HD" : "Twilight Princess HD is installed",
                update ? "Prepared with " + A.installed_version + ". This release: " + A.version + "."
                       : "Version " + A.version + ", in " + A.data_dir);
    float w = std::min(ui(520), ImGui::GetContentRegionAvail().x);
    if (update) {
        if (button("Update to this release", ImVec2(w, 0), true)) start_install("installed");
        muted("Rebuilds the game with this release. Your game files and saves are kept, and the saves and settings are "
              "copied to save/backups first. Save states made with " + A.installed_version + " cannot be loaded afterwards: "
              "use the game's own save before updating.");
    }
    if (button("Play", ImVec2(w, 0), !update)) A.after = "play";
    if (button("Repair", ImVec2(w, 0))) start_install("installed");
    muted("Rebuilds the game code from the installed game files.");
    if (can_choose_location()) {
        if (button("Set up in a different location", ImVec2(w, 0))) select_location();
    } else {
#ifndef _WIN32
        if (button("Change the game (disc image, Cemu archive or game folder)", ImVec2(w, 0))) go(Screen::Source);
#endif
    }
    if (button("Import a save from Cemu or a Wii U", ImVec2(w, 0))) open_save_screen(Screen::Menu);
#ifdef _WIN32
    if (button("Title-screen cinematic", ImVec2(w, 0))) open_cinematic_screen(Screen::Menu);
#endif
    if (button("Open the folder", ImVec2(w, 0))) open_folder(A.data_dir);
    if (footer({"Quit"}) == 0) A.exit_code = 0;
}

static void screen_source() {
    journey(1);
    page_header("Choose your game",
                "A Wii U disc image (.wux or .wud), a Cemu archive (.wua) or an already extracted game folder.");
    static const SDL_DialogFileFilter filters[] = {{"Wii U disc image or Cemu archive (.wux, .wud, .wua)", "wux;wud;wua"},
                                                   {"Wii U disc image (.wux, .wud)", "wux;wud"},
                                                   {"Cemu Wii U archive (.wua)", "wua"},
                                                   {"All files", "*"}};
    float width = ImGui::GetContentRegionAvail().x;
    bool columns = width >= ui(670);
    float card = columns ? (width - ImGui::GetStyle().ItemSpacing.x) / 2 : width;
    float height = ui(columns ? 68 : 42);
    if (button("Choose disc image or archive...", ImVec2(card, height), A.source_path.empty(), !busy()))
        choose_file("source", filters, 4);
    if (columns) ImGui::SameLine();
    if (button("Choose extracted game folder...", ImVec2(card, height), false, !busy()))
        choose_folder("source");
    ImGui::Spacing();
    if (!A.source_path.empty()) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui(16), ui(12)));
        ImGui::BeginChild("src", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        if (A.pending_cmd == "probe") mark(1);
        else mark(A.probe_ok ? 2 : 3);
        ImGui::TextWrapped("%s", A.probe_msg.c_str());
        muted(A.source_path);
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }
    int b = footer({"Back", "Next"}, 1, (A.probe_ok && !busy()) ? 0 : 2);
    if (b == 0) go(can_choose_location() ? Screen::Location : A.installed ? Screen::Menu : Screen::Welcome);
    if (b == 1) {
        if (A.source_kind == "folder" || A.source_kind == "archive") start_install(A.source_kind);  // no keys
        else go(Screen::Keys);
    }
}

static std::string base_name(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

static void screen_keys() {
    journey(1);
    page_header("Verify disc keys", base_name(A.source_path));
    static const SDL_DialogFileFilter keyf[] = {{"Key files (.key, .bin, .txt)", "key;bin;txt"}, {"All files", "*"}};

    ImGui::BeginChild("disc", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    heading("Disc key", 20);
    if (!A.disc_key_file.empty()) {
        mark(2);
        ImGui::TextWrapped("Key file: %s", base_name(A.disc_key_file).c_str());
    } else if (!A.disc_key_found.empty()) {
        mark(2);
        ImGui::TextWrapped("Found next to the image: %s", base_name(A.disc_key_found).c_str());
    } else {
        mark(3);
        ImGui::TextWrapped("Not found next to the image. Choose the .key file that was dumped with this disc.");
    }
    if (button(A.disc_key_found.empty() && A.disc_key_file.empty() ? "Choose key file...##disc" : "Choose a different key file...##disc"))
        choose_file("disc_key", keyf, 2);
    ImGui::EndChild();
    ImGui::Spacing();

    ImGui::BeginChild("common", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    heading("Wii U common key", 20);
    muted("16 bytes, the same on every Wii U console, dumped from your own console.");
    if (!A.common_key_found.empty() && A.common_key_file.empty() && A.common_mode == 0) {
        mark(2);
        ImGui::TextWrapped("Found: %s", A.common_key_found.c_str());
    }
    int mode = A.common_mode;
    radio("Key file", &mode, 0);
    ImGui::SameLine(0, 30);
    radio("Paste the key", &mode, 1);
    set_common_mode(mode);
    if (A.common_mode == 0) {
        if (button("Choose key file...##common")) choose_file("common_key", keyf, 2);
        if (!A.common_key_file.empty()) {
            muted(base_name(A.common_key_file));
        }
    } else {
        ImGui::SetNextItemWidth(std::min(ui(460), ImGui::GetContentRegionAvail().x));
        if (ImGui::InputTextWithHint("##paste", "32 hex digits", A.paste, sizeof A.paste,
                                     ImGuiInputTextFlags_Password | ImGuiInputTextFlags_CharsNoBlank))
            keys_changed();
        muted("The key is hidden, used once to check and decrypt, and never saved.");
    }
    ImGui::EndChild();

    if (!A.keys_msg.empty()) {
        ImGui::Spacing();
        if (A.pending_cmd == "check_keys") {
            mark(1);
            ImGui::TextUnformatted(A.keys_msg.c_str());
        } else {
            colored(BAD, A.keys_msg);
        }
    }
    bool have_disc = !A.disc_key_found.empty() || !A.disc_key_file.empty();
    bool have_common = A.common_mode == 1 ? strlen(A.paste) > 0 : (!A.common_key_file.empty() || !A.common_key_found.empty());
    int b = footer({"Back", "Check keys and install"}, 1, (have_disc && have_common && !busy()) ? 0 : 2);
    if (b == 0) go(Screen::Source);
    if (b == 1) check_keys();
}

static void screen_installing() {
    journey(2);
    page_header("Building your game", "Compiling can take several minutes. You can keep using your computer.");
    if (A.steps.empty()) {
        mark(1);
        ImGui::TextUnformatted("Preparing the build...");
        return;
    }
    size_t finished = std::count_if(A.steps.begin(), A.steps.end(), [](const Step& step) { return step.state == 2; });
    ImGui::TextColored(GOLD, "%zu of %zu stages complete", finished, A.steps.size());
    ImGui::BeginChild("steps", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    for (const auto& s : A.steps) {
        mark(s.state);
        std::string title = s.title.substr(0, s.title.find(" ("));
        const ImVec4& color = s.state == 2 ? GOOD : s.state == 1 ? GOLD : s.state == 3 ? BAD : MUTED;
        ImGui::TextColored(color, "%s", title.c_str());
        if (s.state == 1) {
            if (s.total > 0 && s.done < s.total) {
                if (!s.detail.empty()) muted(s.detail);
                progress_track(s.done / s.total);
            } else if (!s.detail.empty()) {
                muted("Finishing this stage...");
            }
        }
    }
    ImGui::EndChild();
    ImGui::Spacing();
    if (details_header()) log_pane(std::max(60.0f, space_above_footer()));
}

static void screen_error() {
    ImGui::PushStyleColor(ImGuiCol_Text, BAD);
    heading("Setup stopped");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    // the first line says what failed; the rest (tool output) goes into a small scrolling box
    std::string head = A.error_msg, rest;
    if (size_t nl = head.find('\n'); nl != std::string::npos) rest = head.substr(nl + 1), head = head.substr(0, nl);
    if (!head.empty()) head[0] = (char)toupper((unsigned char)head[0]);
    ImGui::TextWrapped("%s", head.c_str());
    if (!rest.empty()) {
        float h = std::min(ImGui::GetTextLineHeightWithSpacing() * 8, std::max(60.0f, space_above_footer() * 0.5f));
        ImGui::BeginChild("errdetail", ImVec2(0, h), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::PushStyleColor(ImGuiCol_Text, MUTED);
        ImGui::TextUnformatted(rest.c_str());
        ImGui::PopStyleColor();
        ImGui::EndChild();
    }
    ImGui::Spacing();
    muted("Nothing that was finished is lost. \"Copy log\" puts the details on the clipboard for a bug report; the log "
          "contains no keys.");
    if (details_header()) log_pane(std::max(60.0f, space_above_footer()));
    int b = footer({"Quit", "Copy log", "Retry"}, 2);
    if (b == 0) A.exit_code = 1;
    if (b == 1) copy_log();
    if (b == 2) {
        A.keys_msg.clear();
        if (A.error_back == "menu") go(Screen::Menu);
        else if (A.error_back == "update") go(Screen::Update);
        else {
            if (!A.source_path.empty()) set_source(A.source_path);
            go(Screen::Source);
        }
    }
}

static void screen_save() {
    page_header("Import a save", "A Twilight Princess HD save from Cemu or a Wii U (for example a SaveMii backup).");
    if (!A.cemu_save.empty()) {
        ImGui::BeginChild("cemu", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        heading("Cemu", 20);
        ImGui::TextWrapped("Cemu has a save of the game:");
        muted(A.cemu_save);
        if (button("Import Cemu's save", ImVec2(0, 0), true, !busy())) import_save(A.cemu_save);
        ImGui::EndChild();
        ImGui::Spacing();
    }
    ImGui::TextWrapped("%sthe game's save folder (in Cemu: mlc01/usr/save/00050000/1019e500), its user or 80000001 "
                       "folder, or a folder with the Quest Logs (ZTP00.dat to ZTP02.dat).",
                       A.cemu_save.empty() ? "Choose " : "Or choose ");
    if (button("Choose folder...##save", ImVec2(0, 0), A.cemu_save.empty(), !busy())) choose_folder("save");
    if (!A.save_msg.empty()) {
        ImGui::Spacing();
        if (A.pending_cmd == "import_save") mark(1);
        else mark(A.save_ok ? 2 : 3);
        ImGui::TextWrapped("%s", A.save_msg.c_str());
    }
    ImGui::Spacing();
    muted("The save is copied to " + A.data_dir + "/save/user. A save already there is moved to a backup folder "
          "first.");
    if (footer({"Back"}, -1, busy() ? 1 : 0) == 0) go(A.save_back);
}

static void screen_cinematic() {
#ifdef _WIN32
    page_header("Title-screen cinematic", "Optional. Use your own USA Twilight Princess GameCube ISO. "
                "The cinematic plays when the title screen is left idle.");
    static const SDL_DialogFileFilter iso_filter[] = {{"GameCube ISO (.iso)", "iso"}};
    static const SDL_DialogFileFilter ffmpeg_filter[] = {{"FFmpeg executable (.exe)", "exe"}};
    const bool editable = A.cinematic_ready && !busy();
    if (button("Choose GameCube ISO...", ImVec2(0, 0), false, editable))
        choose_file("cinematic_iso", iso_filter, 1);
    muted(A.cinematic_iso.empty() ? "Wii U title screen" : A.cinematic_iso);
    if (button("Choose FFmpeg...", ImVec2(0, 0), false, editable))
        choose_file("cinematic_ffmpeg", ffmpeg_filter, 1);
    muted(A.cinematic_ffmpeg.empty() ? "Uses FFmpeg on PATH" : A.cinematic_ffmpeg);
    if (!A.cinematic_ffmpeg.empty() && button("Use FFmpeg on PATH", ImVec2(0, 0), false, editable)) {
        A.cinematic_ffmpeg.clear();
        A.cinematic_message.clear();
    }
    if (button("Apply GameCube cinematic", ImVec2(0, 0), true, editable && !A.cinematic_iso.empty()))
        request("set_cinematic", "\"iso\":" + jstr(A.cinematic_iso) + ",\"ffmpeg\":" + jstr(A.cinematic_ffmpeg));
    if (button("Use Wii U title screen", ImVec2(0, 0), false, editable))
        request("set_cinematic", "");
    if (!A.cinematic_message.empty()) {
        mark(A.cinematic_ok ? 2 : 3);
        ImGui::TextWrapped("%s", A.cinematic_message.c_str());
    }
    if (footer({"Back"}, -1, busy() ? 1 : 0) == 0) go(A.cinematic_back);
#endif
}

static void screen_done() {
    page_header("Ready to play");
    mark(2);
    ImGui::TextWrapped(A.portable ? "The game is prepared." : "Twilight Princess HD is installed.");
    ImGui::Spacing();
    if (A.portable) {
        muted("Installation and saves: " + A.data_dir);
        muted("To play, start Twilight Princess HD again: it starts the game directly. To repair, update or change the "
#ifdef __linux__
              "game, start it with --setup (or use the shortcut's Setup action)."
#else
              "game, hold Shift while starting it."
#endif
        );
    } else {
#ifdef __APPLE__
        if (!A.result_app.empty()) muted("The game: " + A.result_app + " (also in Launchpad and Spotlight).");
#elif defined(_WIN32)
        muted("The game: Start menu and desktop shortcut \"Twilight Princess HD\".");
#else
        muted("The game: your applications menu, or " + A.data_dir + "/play.sh.");
#endif
        muted("Game files and saves: " + A.data_dir);
    }
    if (button("Import a save from Cemu or a Wii U", ImVec2(0, 0), false, !busy() && A.after.empty()))
        open_save_screen(Screen::Done);
#ifdef _WIN32
    if (button("Title-screen cinematic", ImVec2(0, 0), false, !busy() && A.after.empty()))
        open_cinematic_screen(Screen::Done);
#endif
    if (A.portable) {
        ImGui::Spacing();
        if (A.toolchain_bytes > 0) {
            checkbox(("Remove the downloaded compiler (" + format_size(A.toolchain_bytes) + ")").c_str(),
                            &A.opt_remove_toolchain);
            muted("It is only needed to repair the game, and is downloaded again then.");
        }
        checkbox(
#if defined(__APPLE__)
            "Add Twilight Princess HD to my Applications folder (a link)",
#elif defined(_WIN32)
            "Add Twilight Princess HD to the Start menu",
#else
            "Add Twilight Princess HD to my applications menu",
#endif
            &A.opt_shortcut);
        muted("Optional. Adds a shortcut to this launcher.");
    }
    int b = footer({"Quit", "Open folder", "Play"}, 2, busy() || !A.after.empty() ? 7 : 0);
    auto queue_options = [] {
        if (A.portable && A.toolchain_bytes > 0 && A.opt_remove_toolchain) A.queue.push_back({"remove_toolchain", ""});
        if (A.portable && A.opt_shortcut) A.queue.push_back({"shortcut", ""});
        A.toolchain_bytes = 0, A.opt_shortcut = false;  // once
    };
    if (b == 0) queue_options(), A.after = "quit";
    if (b == 1) open_folder(A.data_dir);
    if (b == 2) queue_options(), A.after = "play";
}

static void screen_fatal() {
    ImGui::PushStyleColor(ImGuiCol_Text, BAD);
    heading("Setup could not continue");
    ImGui::PopStyleColor();
    ImGui::TextWrapped("%s", A.fatal.c_str());
    if (!A.fatal_hint.empty()) {
        ImGui::Spacing();
        ImGui::TextUnformatted("What to do:");
        ImGui::TextWrapped("%s", A.fatal_hint.c_str());
    }
    if (!A.fatal_log.empty()) {
        ImGui::Spacing();
        muted("This was written to " + A.fatal_log);
    }
    if (!A.log.empty()) log_pane(std::max(60.0f, space_above_footer()));
#ifdef __APPLE__
    const char* show = "Show in Finder";
#else
    const char* show = "Open the folder";
#endif
    int b = A.fatal_folder.empty() ? footer({"Quit", "Copy log"}) : footer({"Quit", "Copy log", show});
    if (b == 0) A.exit_code = 1;
    if (b == 1) copy_log();
    if (b == 2) open_folder(A.fatal_folder);
}

// ---------------------------------------------------------------------------------------------
// startup

// Where the release folder is, and why it was not found (for the message when it isn't).
struct PackageSearch {
    std::string pkg;           // the release folder (ends in a separator), empty when not found
    std::string start;          // the folder the program is in (macOS: the folder containing the original app)
    std::string checked;        // start + tools/installer/setup.py, where it belongs
    std::string error;          // why it is not there (strerror)
    int err = 0;                // errno of that check (0 on Windows)
    bool translocated = false;  // macOS started a temporary read-only copy of the app
    bool original_known = true; // ... and said where the original is
};

#ifdef __APPLE__
// A downloaded (quarantined) app opened from Finder runs from a random read-only copy ("App Translocation",
// /private/var/folders/.../AppTranslocation/<id>/d/Twilight Princess HD.app) that contains only the app, not
// the release folder around it. Security.framework says where the original is.
//
// Ask about the bundle itself: SecTranslocateCreateOriginalPathForURL fails for paths that do not exist,
// and SDL_GetBasePath() is the bundle's Contents/Resources, which the release app does not have (issue #48:
// v0.2.3 asked about Contents/Resources, got nothing back and stopped with "must stay in the unpacked
// release folder").
static bool untranslocate_bundle(const std::string& bundle, std::string& original, bool& known) {
    original = bundle;
    known = true;
    SDL_SharedObject* sec = SDL_LoadObject("/System/Library/Frameworks/Security.framework/Security");
    SDL_SharedObject* cf = SDL_LoadObject("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation");
    using CreateURL = const void* (*)(const void*, const unsigned char*, long, unsigned char);
    using IsTranslocated = unsigned char (*)(const void*, bool*, void**);
    using Original = const void* (*)(const void*, void**);
    using GetFS = unsigned char (*)(const void*, unsigned char, unsigned char*, long);
    using Release = void (*)(const void*);
    auto create = cf ? (CreateURL)SDL_LoadFunction(cf, "CFURLCreateFromFileSystemRepresentation") : nullptr;
    auto getfs = cf ? (GetFS)SDL_LoadFunction(cf, "CFURLGetFileSystemRepresentation") : nullptr;
    auto release = cf ? (Release)SDL_LoadFunction(cf, "CFRelease") : nullptr;
    auto is_tl = sec ? (IsTranslocated)SDL_LoadFunction(sec, "SecTranslocateIsTranslocatedURL") : nullptr;
    auto orig_fn = sec ? (Original)SDL_LoadFunction(sec, "SecTranslocateCreateOriginalPathForURL") : nullptr;
    // without the functions (a future macOS) the path still tells
    bool translocated = bundle.find("/AppTranslocation/") != std::string::npos;
    if (create && getfs && release) {
        const void* url = create(nullptr, (const unsigned char*)bundle.c_str(), (long)bundle.size(), 1);
        if (url) {
            bool t = false;
            if (is_tl && is_tl(url, &t, nullptr)) translocated = t;
            if (translocated) {
                known = false;
                const void* o = orig_fn ? orig_fn(url, nullptr) : nullptr;
                unsigned char buf[4096];
                if (o && getfs(o, 1, buf, sizeof buf)) original = (const char*)buf, known = true;
                if (o) release(o);
            }
            release(url);
        }
    } else if (translocated) {
        known = false;
    }
    if (translocated) SDL_Log("App Translocation: started from %s, original %s", bundle.c_str(),
                              known ? original.c_str() : "unknown");
    return translocated;
}
#endif

static PackageSearch find_package() {
    PackageSearch r;
    if (const char* e = SDL_getenv("WWHD_SETUP_PKG")) return r.pkg = e, r;
    std::string base = SDL_GetBasePath() ? SDL_GetBasePath() : "./";
    r.start = base;
#ifdef __APPLE__
    // base is <bundle>/Contents/Resources/ (SDL), or the executable's folder outside a bundle
    size_t app = base.rfind(".app/Contents/");
    if (app != std::string::npos) {
        std::string bundle = base.substr(0, app + 4), original;
        r.translocated = untranslocate_bundle(bundle, original, r.original_known);
        base = original + base.substr(bundle.size());
        r.start = original.substr(0, original.find_last_of('/') + 1);  // the folder containing the app
    }
#endif
    r.checked = r.start + "tools/installer/setup.py";
    for (int up = 0; up < 5; up++) {
        std::string candidate = base + "tools/installer/setup.py";
        SDL_PathInfo info;
        if (SDL_GetPathInfo(candidate.c_str(), &info)) return r.pkg = base, r;
        if (base == r.start) {  // why it is not next to the app (the place it belongs)
#ifndef _WIN32
            struct stat sb;
            r.err = stat(candidate.c_str(), &sb) == 0 ? 0 : errno;
            r.error = r.err ? strerror(r.err) : "unreadable";
#else
            r.error = SDL_GetError();
#endif
            if (r.err == EPERM || r.err == EACCES) break;  // not allowed to look: that is the answer
        }
        // go one directory up
        if (base.size() > 1) base.pop_back();
        size_t s = base.find_last_of("/\\");
        if (s == std::string::npos) break;
        base = base.substr(0, s + 1);
    }
    return r;
}

// "Setup could not continue" when the release folder was not found: what happened, what to do
static void fail_no_package(const PackageSearch& r) {
    std::string folder = r.start;
    if (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) folder.pop_back();
#ifdef __APPLE__
    if (r.translocated && !r.original_known) {
        fail("macOS started Twilight Princess HD from a temporary read-only copy (App Translocation, because the downloaded "
             "folder is still marked as quarantined), and did not say where the original is, so the release folder "
             "around the app cannot be found.",
             "In Finder, drag \"Twilight Princess HD.app\" out of the unzipped folder (for example onto the Desktop) and back "
             "into the same folder, then open it again: an app moved with Finder is started where it is. Or, in "
             "Terminal: xattr -dr com.apple.quarantine followed by the path of the unzipped folder. Keep the app in "
             "that folder: it needs tools/, sdk/ and portable.txt next to it.");
        return;
    }
    if (r.err == EPERM || r.err == EACCES) {
        fail("macOS did not let Twilight Princess HD read its release folder " + folder + " (checking " + r.checked + ": " +
                 r.error + ").",
             "If you answered \"Don't Allow\" when macOS asked about access to a folder (Downloads, Desktop, "
             "Documents, an external drive), allow Twilight Princess HD in System Settings > Privacy & Security > Files and "
             "Folders, or move the whole unzipped folder to another place (for example your home folder or a Games "
             "folder) and open the app from there.",
             folder);
        return;
    }
    fail("Twilight Princess HD could not find its release files: " + r.checked + " is missing (" + r.error + ").",
         "Keep \"Twilight Princess HD.app\" inside the unzipped release folder, next to tools/, sdk/ and portable.txt. If you "
         "moved only the app (for example into Applications), move it back; to keep the game somewhere else, move "
         "the whole folder.",
         folder);
#else
    fail("Twilight Princess HD could not find its release files: " + r.checked + " is missing or unreadable (" + r.error + ").",
         "Keep this program inside the unzipped release folder, next to tools/, sdk/ and portable.txt. To keep the "
         "game somewhere else, move the whole folder; if files are missing, unzip the release again.",
         folder);
#endif
}

// The game, saves and settings go into the data folder (in the release folder unless --data-dir):
// check it can be written before anything starts, so a read-only place (a disk image, a read-only drive or
// share, a folder of another user) is reported as such and not as a failure halfway through the setup.
static std::string data_dir_of(const std::string& pkg, const std::vector<std::string>& passthru) {
    for (size_t i = 0; i < passthru.size(); i++) {
        if (passthru[i] == "--data-dir" && i + 1 < passthru.size()) return passthru[i + 1];
        if (passthru[i].rfind("--data-dir=", 0) == 0) return passthru[i].substr(11);
    }
#ifdef _WIN32
    J saved;
    if (parse_json(read_file(pkg + "setup-location.json"), saved)) {
        std::string path = saved.str("data_dir");
        if (!path.empty()) {
            bool absolute = path[0] == '/' || path[0] == '\\' || (path.size() > 1 && path[1] == ':');
            return absolute ? path : pkg + path;
        }
    }
#endif
    return pkg + "data";
}

static bool check_writable(const std::string& data) {
    std::string probe = data + "/.write-test";
    std::string what;
    if (!SDL_CreateDirectory(data.c_str())) what = "creating the folder " + data;
    else {
        SDL_IOStream* f = SDL_IOFromFile(probe.c_str(), "wb");
        if (!f) what = "creating the file " + probe;
        else {
            bool ok = SDL_WriteIO(f, "ok\n", 3) == 3;
            ok = SDL_CloseIO(f) && ok;
            if (!ok) what = "writing the file " + probe;
            SDL_RemovePath(probe.c_str());
        }
    }
    if (what.empty()) return true;
    std::string err = SDL_GetError();
    fail("The release folder cannot be written to: " + what + " failed (" + err + "). Setup keeps the game, saves "
         "and settings in " + data + ".",
         "Copy the whole unzipped folder to a place you can write to (for example your home folder or a Games "
         "folder; not a disk image, a read-only drive or another user's folder) and open Twilight Princess HD from there.",
         A.pkg);
    return false;
}

// the failure goes to a log file too: data/setup-window.log in the release folder, or (no release folder or
// not writable) ~/Library/Logs (macOS), %TEMP% (Windows), $TMPDIR or /tmp
static std::string fatal_log_file() {
    if (!A.pkg.empty()) {
        std::string data = data_dir_of(A.pkg, A.passthru);
        if (SDL_CreateDirectory(data.c_str())) {
            std::string p = data + "/setup-window.log";
            if (SDL_IOStream* f = SDL_IOFromFile(p.c_str(), "ab")) return SDL_CloseIO(f), p;
        }
    }
#if defined(__APPLE__)
    const char* home = SDL_getenv("HOME");
    std::string dir = std::string(home ? home : "/tmp") + "/Library/Logs";
    if (!home || !SDL_CreateDirectory(dir.c_str())) dir = "/tmp";
    return dir + "/Twilight Princess HD setup.log";
#elif defined(_WIN32)
    const char* t = SDL_getenv("TEMP");
    return std::string(t ? t : ".") + "\\Twilight Princess HD setup.log";
#else
    const char* t = SDL_getenv("TMPDIR");
    return std::string(t && *t ? t : "/tmp") + "/twilight-princess-hd-setup.log";
#endif
}

static void fail(const std::string& what, const std::string& todo, const std::string& folder) {
    A.fatal = what;
    A.fatal_hint = todo;
    A.fatal_folder = folder;
    go(Screen::Fatal);
    SDL_Log("Setup could not continue: %s", what.c_str());
    SDL_Log("What to do: %s", todo.c_str());
    std::string path = fatal_log_file();
    if (SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "ab")) {
        char when[64] = "";
        SDL_Time t;
        SDL_DateTime dt;
        if (SDL_GetCurrentTime(&t) && SDL_TimeToDateTime(t, &dt, true))
            snprintf(when, sizeof when, "%04d-%02d-%02d %02d:%02d:%02d", dt.year, dt.month, dt.day, dt.hour, dt.minute,
                     dt.second);
        std::string text = std::string("==== ") + when + " Twilight Princess HD" + (A.version.empty() ? "" : " " + A.version) +
                           ": setup could not continue\n" +
                           what + "\nWhat to do: " + todo + "\n";
        const char* bp = SDL_GetBasePath();
        text += std::string("Program: ") + (bp ? bp : "?") + "\nRelease folder: " + (A.pkg.empty() ? "(not found)" : A.pkg) + "\n";
        if (!A.log_path.empty()) text += "Setup log: " + A.log_path + "\n";
        for (auto& l : A.log) text += "  " + l + "\n";
        SDL_WriteIO(f, text.data(), text.size());
        SDL_CloseIO(f);
        A.fatal_log = path;
    } else {
        A.fatal_log.clear();
    }
}

// the release's version, as package.py wrote it (setup.py reports the same file in its hello)
static std::string package_version() {
    J m;
    if (!parse_json(read_file(A.pkg + "sdk/manifest.json"), m)) return "";
    return m.str("version");
}

static void start_child() {
    std::vector<std::string> args;
#if defined(__APPLE__)
    args = {"/bin/bash", A.pkg + "tools/Setup in Terminal.command"};
#elif defined(_WIN32)
    // the official embeddable Python shipped in the release (tools\python; no download, no script host)
    if (!have_bundled_python(A.pkg)) {
        fail("Setup could not start: " + bundled_python(A.pkg) + " is missing.",
             "The release is incomplete: unzip it again (the whole zip, keeping its folders) and start Twilight "
             "Princess HD.exe from the unzipped folder.",
             A.pkg);
        return;
    }
    // The GUI sends UTF-8 paths over the protocol pipe, even on non-UTF-8 Windows locales.
    args = {bundled_python(A.pkg), "-X", "utf8", A.pkg + "tools\\installer\\setup.py"};
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PYTHONDONTWRITEBYTECODE", "1", true);
#else
    args = {"/bin/sh", A.pkg + "tools/setup-in-terminal.sh"};
#endif
    args.push_back("--gui-protocol");
    for (auto& a : A.passthru) args.push_back(a);
    go(Screen::Starting);
    if (!A.child.start(args, A.pkg)) {
        std::string err = SDL_GetError();
        std::string cmd;
        for (auto& a : args) cmd += (cmd.empty() ? "" : " ") + a;
        fail("Could not start the setup process (" + cmd + "): " + err + ".",
             "Check that the release folder is complete (unzip it again if files are missing). You can also run the "
             "setup in a terminal: " SETUP_IN_TERMINAL " in the release folder.",
             A.pkg);
    }
}

// ---------------------------------------------------------------------------------------------
// automation (tests): a JSON array of steps, each run when its screen is showing:
//   {"screen": "keys", "set": {"common_mode": "file", "common_key_file": "..."}, "when_step": "compile",
//    "idle": true, "shot": "03-keys.png", "click": "Check keys and install"}
// "set" fields: source and save (as if chosen in the dialog), disc_key_file, common_key_file, common_mode
// (file|paste), open_details (true). Screenshots are PNG files of the window. The run ends (exit 0)
// after the last step, or with exit 2 on a 45-minute timeout.


static void automation_frame() {
    if (A.script.t != J::Arr) return;
    if (A.script_pos >= A.script.a.size()) {
        if (A.shot_pending.empty()) A.exit_code = 0;
        return;
    }
    const J& st = A.script.a[A.script_pos];
    double now = SDL_GetTicks() / 1000.0;
    if (A.step_started == 0) A.step_started = now;
    if (now - A.step_started > 45 * 60) {
        SDL_Log("automation: timeout waiting for screen %s (at %s)", st.str("screen").c_str(), screen_name(A.screen));
        A.exit_code = 2;
        return;
    }
    if (st.str("screen") != screen_name(A.screen)) {
        A.stable_frames = A.ready_frames = 0;
        A.shot_taken = false;
        return;
    }
    if (A.stable_frames == 0 && st.get("set")) {
        const J& s = *st.get("set");
        for (auto& kv : s.o) {
            const std::string& k = kv.first;
            const std::string v = kv.second.t == J::Str ? kv.second.s : "";
            if (k == "source") set_source(v);
            else if (k == "cinematic_iso" || k == "cinematic_ffmpeg") apply_dialog(k, v);
            else if (k == "location" || k == "previous") apply_dialog(k, v);
            else if (k == "disc_key_file") set_disc_key_file(v);
            else if (k == "common_key_file") set_common_key_file(v);
            else if (k == "common_mode") set_common_mode(v == "paste" ? 1 : 0);
            else if (k == "save") import_save(v);
            else if (k == "open_details") details_open = true;
        }
    }
    if (A.stable_frames == 0 && st.num("width") > 0 && st.num("height") > 0)
        SDL_SetWindowSize(g_window, (int)st.num("width"), (int)st.num("height"));
    A.stable_frames++;  // frames on this screen (the "set" above runs once, at 0)
    if (st.boolean("leaves")) {  // the "set" itself leads to another screen
        A.script_pos++;
        A.stable_frames = 0;
        A.step_started = now;
        return;
    }
    if (st.boolean("idle") && busy()) return;
    if (!st.str("when_step").empty()) {
        int i = step_index(st.str("when_step"));
        if (i < 0 || A.steps[i].state != 1 || A.steps[i].done <= 0) return;
    }
    if (++A.ready_frames < 20) return;  // conditions met: let the layout settle
    if (!st.str("shot").empty() && !A.shot_taken) {
        A.shot_pending = st.str("shot");
        A.shot_taken = true;
        return;
    }
    if (!A.shot_pending.empty()) return;
    A.ready_frames = 0;
    A.shot_taken = false;
    if (!st.str("click").empty()) A.autoclick = st.str("click");
    A.script_pos++;
    A.stable_frames = 0;
    A.step_started = now;
}

static void save_shot(SDL_Renderer* r, const std::string& name) {
    SDL_Surface* s = SDL_RenderReadPixels(r, nullptr);
    if (!s) return;
    std::string path = A.shots_dir + "/" + name;
    if (!SDL_SavePNG(s, path.c_str())) SDL_Log("screenshot %s: %s", path.c_str(), SDL_GetError());
    SDL_DestroySurface(s);
}

// The game in this folder is built for this release and its game files are there: start it directly.
static bool game_ready(const std::string& pkg, const std::vector<std::string>& passthru) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo((pkg + "portable.txt").c_str(), &info)) return false;  // only portable releases
    std::string data = data_dir_of(pkg, passthru);
    J st, man;
    if (!parse_json(read_file(data + "/install.json"), st) || !parse_json(read_file(pkg + "sdk/manifest.json"), man))
        return false;
    if (st.str("version") != man.str("version") || st.boolean("placeholder_code")) return false;
    auto resolve = [&](std::string p) {  // install.json keeps paths inside data/ relative to it
        bool abs = !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':'));
        return p.empty() || abs ? p : data + "/" + p;
    };
    std::string exe = resolve(st.str("exe")), game = resolve(st.str("game_dir"));
    if (exe.empty() || game.empty() || !SDL_GetPathInfo(exe.c_str(), &info) ||
        !SDL_GetPathInfo((game + "/code/Zelda.rpx").c_str(), &info))
        return false;
    g_exe = exe, g_game_dir = game, g_data_dir = data;
    return true;
}

int main(int argc, char** argv) {
#ifdef WWHD_SETUP_VULKAN_CHECK
    if (argc == 2 && !strcmp(argv[1], "--vulkan-check")) {
        const auto result = check_vulkan();
        SDL_Log("%s", result.details.c_str());
        return result.compatible ? 0 : 1;
    }
#endif
#ifdef _WIN32
    if (argc > 1 && !strcmp(argv[1], "--console-setup")) {
        return console_setup(find_package().pkg, std::vector<std::string>(argv + 2, argv + argc));
    }
#endif
    std::string automate;
    bool want_setup = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--automate" && i + 1 < argc) automate = argv[++i];
        else if (a == "--screenshots" && i + 1 < argc) A.shots_dir = argv[++i];
        else if (a == "--self-test") A.self_test = true;
        else if (a == "--setup") want_setup = true;
        else if (a.rfind("-psn_", 0) == 0) continue;  // macOS Finder's process serial number
        else A.passthru.push_back(a);
    }
    if (!automate.empty()) {
        std::string text = read_file(automate);
        JParser jp{text.data(), text.data() + text.size()};
        A.script = jp.value();
        if (!jp.ok || A.script.t != J::Arr) {
            SDL_Log("automation script %s is not a JSON array", automate.c_str());
            return 2;
        }
    }

    // prepared already: start the game right away, no window of our own (Shift / --setup: the setup)
    if (!want_setup && automate.empty() && !A.self_test && !shift_held()) {
        std::string pkg = find_package().pkg;
        if (!pkg.empty() && game_ready(pkg, A.passthru) && launch_game()) return 0;
    }

    SDL_SetHint(SDL_HINT_APP_NAME, "Twilight Princess HD: Recompiled");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    bool offscreen = SDL_GetCurrentVideoDriver() && !strcmp(SDL_GetCurrentVideoDriver(), "offscreen");
    if (offscreen) SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    else if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) SDL_Log("Gamepad initialization: %s", SDL_GetError());  // tests and CI: no GPU, nothing on screen
    float scale = offscreen ? 1.0f : SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0) scale = 1.0f;
    {
        SDL_PropertiesID wp = SDL_CreateProperties();
        SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Twilight Princess HD");
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, (int)(960 * scale));
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, (int)(640 * scale));
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        // offscreen (tests): no OpenGL default on macOS; the software renderer needs no context
        if (offscreen) SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);
        g_window = SDL_CreateWindowWithProperties(wp);
        SDL_DestroyProperties(wp);
    }
    if (!g_window) {
        SDL_Log("SDL_CreateWindow: %s", SDL_GetError());
        return 1;
    }
    SDL_SetWindowMinimumSize(g_window, (int)(640 * scale), (int)(500 * scale));
    SDL_Renderer* renderer = SDL_CreateRenderer(g_window, offscreen ? "software" : nullptr);
    if (!renderer) {
        SDL_Log("SDL_CreateRenderer: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    if (!offscreen) SDL_ShowWindow(g_window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    apply_style(scale);
    load_fonts();
    ImGui_ImplSDL3_InitForSDLRenderer(g_window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    PackageSearch found = find_package();
    A.pkg = found.pkg;
    if (!A.pkg.empty()) {
        A.version = package_version();
        if (!A.version.empty()) SDL_SetWindowTitle(g_window, ("Twilight Princess HD: Recompiled - " + A.version).c_str());
        if (found.translocated)
            addlog("macOS started a temporary copy of the app (App Translocation); the release folder is " + A.pkg);
    }
    if (A.pkg.empty()) {
        fail_no_package(found);
    } else if (!check_writable(data_dir_of(A.pkg, A.passthru))) {
        // fail() has shown why
    } else {
#ifdef __APPLE__
        if (!clt_ok()) go(Screen::NeedCLT);
        else start_child();
#else
        start_child();
#endif
    }

    double self_test_deadline = SDL_GetTicks() / 1000.0 + 600;
    int self_test_frames = 0;
    bool quit_requested = false;
    while (A.exit_code < 0) {
        SDL_Event ev;
        bool idle = A.script.t != J::Arr && !A.self_test && A.screen != Screen::Installing && A.screen != Screen::Starting &&
                    !busy() && A.screen != Screen::NeedCLT;
        if (idle) SDL_WaitEventTimeout(nullptr, 35);
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT || (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && ev.window.windowID == SDL_GetWindowID(g_window)))
                quit_requested = true;
        }
        pump_child();
        {
            std::string target, result;
            bool done = false;
            {
                std::lock_guard<std::mutex> lk(A.dlg_mu);
                if (A.dlg_done) done = true, target = A.dlg_target, result = A.dlg_result, A.dlg_done = false;
            }
            if (done) apply_dialog(target, result);
        }
        automation_frame();

        if (!offscreen) {
            float current_scale = SDL_GetWindowDisplayScale(g_window);
            if (current_scale > 0 && current_scale != scale) {
                scale = current_scale;
                ImGui::GetStyle() = ImGuiStyle();
                apply_style(scale);
            }
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        if (A.reset_scroll) {
            ImGui::SetNextWindowScroll(ImVec2(0, 0));
            A.reset_scroll = false;
        }
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##main", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground);
        atmosphere();
        masthead();
        switch (A.screen) {
        case Screen::Starting: screen_starting(); break;
        case Screen::NeedCLT: screen_clt(); break;
        case Screen::Menu: screen_menu(); break;
        case Screen::Welcome: screen_welcome(); break;
        case Screen::Update: screen_update(); break;
        case Screen::Location: screen_location(); break;
        case Screen::Source: screen_source(); break;
        case Screen::Keys: screen_keys(); break;
        case Screen::Installing: screen_installing(); break;
        case Screen::Error: screen_error(); break;
        case Screen::Save: screen_save(); break;
        case Screen::Cinematic: screen_cinematic(); break;
        case Screen::Done: screen_done(); break;
        case Screen::Fatal: screen_fatal(); break;
        }
        if (!A.toast.empty() && ImGui::GetTime() < A.toast_until) {
            ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x,
                                       ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - ImGui::GetFrameHeight()));
            colored(GOOD, A.toast);
        }
        if (quit_requested) {
            if (A.screen == Screen::Installing) ImGui::OpenPopup("Stop setup?");
            else A.exit_code = 0;
            quit_requested = false;
        }
        if (ImGui::BeginPopupModal("Stop setup?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Setup is still working. Stop it now?");
            muted("You can run Setup again later; finished steps are kept.");
            if (button("Stop setup", ImVec2(180, 0), true)) {
                A.child.stop(true);
                A.exit_code = 1;
            }
            ImGui::SameLine();
            if (button("Continue", ImVec2(180, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::End();
        ImGui::Render();

        SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(renderer, 15, 22, 24, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        if (!A.shot_pending.empty()) {
            if (!A.shots_dir.empty()) save_shot(renderer, A.shot_pending);
            A.shot_pending.clear();
        }
        if (A.self_test) {
            if (A.screen == Screen::Welcome || A.screen == Screen::Menu) {
                if (++self_test_frames == 30) {
                    if (!A.shots_dir.empty()) save_shot(renderer, std::string("selftest-") + screen_name(A.screen) + ".png");
                    SDL_Log("self-test: setup.py answered (%s %s), %s screen rendered", A.version.c_str(),
                            A.platform.c_str(), screen_name(A.screen));
                    A.exit_code = 0;
                }
            } else if (A.screen == Screen::Fatal || A.screen == Screen::NeedCLT ||
                       SDL_GetTicks() / 1000.0 > self_test_deadline) {
                SDL_Log("self-test failed at the %s screen: %s", screen_name(A.screen), A.fatal.c_str());
                if (!A.fatal_hint.empty()) SDL_Log("  what to do: %s", A.fatal_hint.c_str());
                for (auto& l : A.log) SDL_Log("  %s", l.c_str());
                A.exit_code = 1;
            }
        }
        SDL_RenderPresent(renderer);
        if (offscreen) SDL_Delay(8);
        if (A.last_screen != screen_name(A.screen)) {
            A.last_screen = screen_name(A.screen);
            if (A.script.t == J::Arr || A.self_test) SDL_Log("screen: %s", A.last_screen.c_str());
        }
    }
    SDL_memset(A.paste, 0, sizeof A.paste);
    A.child.stop(false);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    if (A.exec_game && !launch_game()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Twilight Princess HD", ("Could not start " + g_exe).c_str(), nullptr);
        return 1;
    }
    return A.exit_code;
}
