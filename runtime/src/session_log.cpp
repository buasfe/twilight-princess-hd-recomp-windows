// session_log.h
#ifdef _WIN32
#include "session_log.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "runtime.h"
#include <windows.h>
#include <psapi.h>

namespace interp { uint64_t logic_steps(); uint64_t passes_left_out(); }
namespace session_log {
namespace {
constexpr size_t kKeep = 10;
constexpr long kMost = 20 << 20;  // bytes; a session that logs more is cut off
std::FILE* g_file = nullptr;      // set before other threads run
}  // namespace

void open() {
    const char* off = getenv("WWHD_NO_SESSION_LOG");
    if (off && *off && *off != '0') return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories("logs", ec);
    std::vector<fs::path> old;
    for (const auto& e : fs::directory_iterator("logs", ec)) {
        const std::string name = e.path().filename().string();
        if (name.starts_with("session-") && name.ends_with(".log")) old.push_back(e.path());
    }
    std::sort(old.begin(), old.end());  // the name is the time
    for (size_t i = 0; i + kKeep <= old.size(); i++) fs::remove(old[i], ec);
    char path[64];
    const time_t t = time(nullptr);
    struct tm now;
    localtime_s(&now, &t);
    strftime(path, sizeof path, "logs/session-%Y%m%d-%H%M%S.log", &now);
    g_file = std::fopen(path, "wx");  // two games started in the same second: the first one has it
}

void line(const char* text) {
    if (!g_file || std::ftell(g_file) > kMost) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(g_file, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, text);
    std::fflush(g_file);  // it has to survive the end of the process
}

void frame() {
    if (!g_file) return;
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last, minute;
    static int frames = 0, slow = 0, told = 0;
    static double worst = 0;
    const auto now = Clock::now();
    if (last == Clock::time_point{}) {
        last = minute = now;
        return;
    }
    const double ms = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    frames++;
    worst = std::max(worst, ms);
    if (ms > 50) {
        slow++;
        if (ms > 100 && told++ < 20) LOG("[session] a frame took %.0f ms", ms);
    }
    const double seconds = std::chrono::duration<double>(now - minute).count();
    if (seconds < 60) return;
    PROCESS_MEMORY_COUNTERS_EX m{};
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    static uint64_t steps = 0, left_out = 0;  // the game's speed: 29.97 logic steps a second are 100%
    const uint64_t s = interp::logic_steps(), l = interp::passes_left_out();
    LOG("[session] %.1f fps, longest frame %.0f ms, %d over 50 ms; game speed %.0f%%, %llu pictures left out; memory %zu MB",
        frames / seconds, worst, slow, (s - steps) / seconds / 29.97 * 100, (unsigned long long)(l - left_out), size_t(m.PrivateUsage >> 20));
    steps = s, left_out = l;
    minute = now, frames = slow = told = 0, worst = 0;
}

void close(const char* why) {
    if (g_file) LOG("[session] ends: %s", why);
}
}  // namespace session_log
#endif
