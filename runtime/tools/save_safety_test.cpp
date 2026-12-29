// Quest Log and COMMON.dat writes survive the process being killed at any moment, and a write that cannot
// be stored is reported to the game. Drives the real nn_save / FS handlers (hle/fs.cpp) the way TP HD does:
// SAVEOpenFile "w", one FSWriteFile of the whole file, FSCloseFile. Everything happens in a new folder under
// the system's temporary folder; no player's save is ever opened.
//   save_safety_test            unit checks
//   save_safety_test kill [n]   n times (default 100): a child process saves over and over, is killed after a
//                               random time, and the file must be one complete save
//   save_safety_test writer <save dir>   that child
#include "runtime.h"
#include "savestate.h"
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
namespace {
std::map<std::string, PpcFunc>& functions() { static std::map<std::string, PpcFunc> f; return f; }
constexpr uint32_t base = 0x10000000;
constexpr uint32_t kQuestLog = 0xE00;  // ZTPnn.dat
}
HleReg::HleReg(const char* lib, const char* name, PpcFunc fn) { functions()[std::string(lib) + ":" + name] = fn; }
bool g_trace_hle = false;
void log_msg(const char*, ...) {}
namespace config { std::string game_dir, save_dir; }
namespace mem {
std::string read_cstr(uint32_t ea) { return reinterpret_cast<const char*>(ptr(ea)); }
void write_cstr(uint32_t ea, const std::string& s, uint32_t max) {
    if (max) { auto n = std::min<size_t>(max - 1, s.size()); memcpy(ptr(ea), s.data(), n); ptr(ea)[n] = 0; }
}
}
namespace threads { void block_begin() {} void block_end() {} }
namespace wwatch { void host_write_begin(uint32_t, uint32_t) {} void host_write_end(uint32_t, uint32_t) {} }
uint32_t guest_call(Cpu*, uint32_t, std::initializer_list<uint32_t>) { return 0; }
bool os_send_message(uint32_t, const std::array<uint32_t, 4>&, uint32_t) { return true; }
void fs_ss_save(ss::Writer&);
void fs_ss_load(ss::Reader&);

namespace {
int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; failures++; } } while (0)

int32_t call(const char* name, std::initializer_list<uint32_t> args) {
    Cpu c{}; size_t i = 3;
    for (auto a : args) c.r[i++] = a;
    functions().at(name)(&c);
    return int32_t(c.r[3]);
}
void map_memory() {
    auto address = mem::ptr(base);
#ifdef _WIN32
    auto m = VirtualAlloc(address, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    auto m = mmap(address, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if (m != address) { std::cerr << "cannot map guest memory\n"; exit(2); }
}
std::string text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
// one complete save: every byte is the save's number, so a torn or short file cannot look complete
std::string quest_log(int n) { return std::string(kQuestLog, char('A' + n % 26)); }
bool complete(const std::string& s) { return s.size() == kQuestLog && s.find_first_not_of(s[0]) == std::string::npos; }

int32_t open_save(const char* name, const char* mode, uint32_t& handle) {
    mem::write_cstr(base, name, 1024);
    mem::write_cstr(base + 1024, mode, 32);
    int32_t r = call("nn_save:SAVEOpenFile", {0, 0, 1, base, base + 1024, base + 1100, 0});
    handle = ld32(base + 1100);
    return r;
}
int32_t write(uint32_t handle, const std::string& bytes) {
    memcpy(mem::ptr(base + 8192), bytes.data(), bytes.size());
    return call("coreinit:FSWriteFile", {0, 0, base + 8192, 1, (uint32_t)bytes.size(), handle, 0});
}
void close(uint32_t handle) { call("coreinit:FSCloseFile", {0, 0, handle}); }
// what the game does to store a Quest Log; true if it would tell the player it was saved
bool save(const char* name, const std::string& bytes) {
    uint32_t h;
    if (open_save(name, "w", h) != 0) return false;
    bool ok = write(h, bytes) == (int32_t)bytes.size();
    close(h);
    return ok;
}
fs::path new_root(const char* what) {
    auto r = fs::temp_directory_path() / (std::string("tphd-save-safety-") + what + "-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(r / "save");
    fs::create_directories(r / "game");
    config::game_dir = (r / "game").string();
    config::save_dir = (r / "save").string();
    return r;
}
std::vector<std::string> listed() {
    std::vector<std::string> names;
    mem::write_cstr(base, "", 1024);
    if (call("nn_save:SAVEOpenDir", {0, 0, 1, base, base + 1100, 0}) != 0) return names;
    uint32_t d = ld32(base + 1100);
    while (call("coreinit:FSReadDir", {0, 0, d, base + 2048, 0}) == 0) names.push_back(mem::read_cstr(base + 2048 + 0x64));
    call("coreinit:FSCloseDir", {0, 0, d});
    return names;
}

void unit() {
    auto root = new_root("unit");
    auto live = root / "save" / "user" / "ZTP00.dat", backups = root / "save" / "backups" / "user";
    CHECK(save("ZTP00.dat", quest_log(0)));
    CHECK(text(live) == quest_log(0));

    // opened for writing and never written (killed, or the game stops there): the old save stays
    uint32_t h;
    CHECK(open_save("ZTP00.dat", "w", h) == 0);
    CHECK(text(live) == quest_log(0));
    CHECK(write(h, quest_log(1)) == (int32_t)kQuestLog);
    CHECK(text(live) == quest_log(1));  // stored once the game was told so, before the close
    close(h);
    CHECK(text(live) == quest_log(1));

    // the last five different saves are kept, newest first
    for (int n = 2; n < 9; n++) CHECK(save("ZTP00.dat", quest_log(n)));
    CHECK(save("ZTP00.dat", quest_log(8)));  // the same again uses no backup
    for (int k = 1; k <= 5; k++) CHECK(text(backups / ("ZTP00.dat." + std::to_string(k))) == quest_log(8 - k));
    CHECK(!fs::exists(backups / "ZTP00.dat.6"));
    CHECK(save("COMMON.dat", std::string(0x200, 'c')));
    CHECK(text(root / "save" / "user" / "COMMON.dat") == std::string(0x200, 'c'));

    // the game reads back what it wrote and sees only its own files
    CHECK(open_save("ZTP00.dat", "r", h) == 0);
    CHECK(call("coreinit:FSReadFile", {0, 0, base + 8192, 1, kQuestLog, h, 0}) == (int32_t)kQuestLog);
    CHECK(!memcmp(mem::ptr(base + 8192), quest_log(8).data(), kQuestLog));
    close(h);
    std::ofstream(live.string() + ".new") << "left by a crash";
    std::ofstream(live.string() + ".writing") << "left by a crash";
    CHECK(listed().size() == 2);
    CHECK(save("ZTP00.dat", quest_log(9)));
    CHECK(!fs::exists(live.string() + ".new") && !fs::exists(live.string() + ".writing"));

    // a save that cannot be stored: the game is told, and the old one stays
#ifdef _WIN32
    {
        HANDLE lock = CreateFileW(live.wstring().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(lock != INVALID_HANDLE_VALUE);
        CHECK(!save("ZTP00.dat", quest_log(10)));
        CloseHandle(lock);
        CHECK(text(live) == quest_log(9));
        CHECK(save("ZTP00.dat", quest_log(10)));  // and works again afterwards
        // another program holds it for a moment (a virus scanner, a backup tool): stored all the same
        lock = CreateFileW(live.wstring().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        std::thread release([lock] { Sleep(120); CloseHandle(lock); });
        CHECK(save("ZTP00.dat", quest_log(11)));
        release.join();
        CHECK(text(live) == quest_log(11));
    }
#endif
    // backups that cannot be written never stop a save
    fs::remove_all(root / "save" / "backups");
    std::ofstream(root / "save" / "backups") << "a file where the folder should be";
    CHECK(save("ZTP00.dat", quest_log(12)));
    CHECK(text(live) == quest_log(12));
    fs::remove(root / "save" / "backups");

    // update and append modes keep what is there
    CHECK(open_save("ZTP00.dat", "r+", h) == 0);
    CHECK(write(h, "new") == 3);
    close(h);
    CHECK(text(live) == "new" + quest_log(12).substr(3));
    CHECK(open_save("ZTP00.dat", "a", h) == 0);
    CHECK(write(h, "end") == 3);
    close(h);
    CHECK(text(live) == "new" + quest_log(12).substr(3) + "end");

    // a save state taken while a save file is open: loading it neither damages the save nor loses the handle
    CHECK(save("ZTP00.dat", quest_log(13)));
    CHECK(open_save("ZTP00.dat", "w", h) == 0);
    ss::Writer state;
    fs_ss_save(state);
    ss::Reader r(state.b.data(), state.b.size());
    fs_ss_load(r);
    CHECK(r.ok && r.at_end());
    CHECK(text(live) == quest_log(13));
    CHECK(write(h, quest_log(14)) == (int32_t)kQuestLog);
    close(h);
    CHECK(text(live) == quest_log(14));

    // deleting a Quest Log deletes it for the game; its backups stay
    mem::write_cstr(base, "ZTP00.dat", 1024);
    CHECK(call("nn_save:SAVERemove", {0, 0, 1, base, 0}) == 0);
    CHECK(!fs::exists(live));
    CHECK(fs::exists(backups / "ZTP00.dat.1"));
    fs::remove_all(root);
}

int writer(const char* dir) {
    config::save_dir = dir;
    config::game_dir = dir;
    for (int n = 1;; n++) save("ZTP00.dat", quest_log(n));
}

int kill_test(const char* self, int rounds) {
    auto root = new_root("kill");
    auto live = root / "save" / "user" / "ZTP00.dat";
    std::mt19937 rng(20261229);
    int torn = 0, empty = 0, missing = 0, versions = 0;
    std::string last;
    for (int i = 0; i < rounds; i++) {
        save("ZTP00.dat", quest_log(0));
        // from the first save to well into the loop, in microseconds
        const auto wait = std::chrono::microseconds(std::uniform_int_distribution<int>(500, 40000)(rng));
#ifdef _WIN32
        std::string cmd = std::string("\"") + self + "\" writer \"" + config::save_dir + "\"";
        STARTUPINFOA si{sizeof si}; PROCESS_INFORMATION pi{};
        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return 2;
        for (int t = 0; t < 2000 && text(live) == quest_log(0); t++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::this_thread::sleep_for(wait);
        TerminateProcess(pi.hProcess, 9);
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
#else
        pid_t pid = fork();
        if (!pid) { execl(self, self, "writer", config::save_dir.c_str(), (char*)nullptr); _exit(2); }
        for (int t = 0; t < 2000 && text(live) == quest_log(0); t++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::this_thread::sleep_for(wait);
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
#endif
        std::string s = text(live);
        if (!fs::exists(live)) missing++;
        else if (s.empty()) empty++;
        else if (!complete(s)) torn++;
        if (s != last) versions++;
        last = s;
    }
    std::cout << "killed while saving " << rounds << " times: " << empty << " empty, " << torn << " incomplete, " << missing
              << " missing (" << versions << " different results)\n";
    std::error_code ec;
    fs::remove_all(root, ec);
    return empty || torn || missing ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
    map_memory();
    if (argc > 2 && !strcmp(argv[1], "writer")) return writer(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "kill")) return kill_test(argv[0], argc > 2 ? atoi(argv[2]) : 100);
    unit();
    if (!failures) std::cout << "save_safety_test: passed\n";
    return failures ? 1 : 0;
}
