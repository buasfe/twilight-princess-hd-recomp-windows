// Saves (/vol/save) that survive a crash, a killed process or a power cut while the game writes them.
//
// TP HD stores a Quest Log by opening it with "w", which empties the file, and writing it whole in one call. It checks
// that call's result only, not the close's. So the game's handle is a file beside the save ("<name>.writing"), and
// each write puts the complete contents into "<name>.new", has the disk store them and then puts that file in the
// save's place in one step. The save is the old one or the new one at every moment, and a write that could not be
// stored comes back to the game as failed, with the old save still there.
//
// The save that a new one replaces is kept first: <save dir>/backups/user/<name>.1 (newest) to .5. A backup that
// cannot be written never stops a save.
#pragma once
#include "filesystem.h"
#include "host.h"

#include <chrono>
#include <string>
#include <system_error>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace host::save_file {

constexpr int kBackups = 5;
inline std::string writing_name(const std::string& path) { return path + ".writing"; }
inline std::string new_name(const std::string& path) { return path + ".new"; }
// a file of this header's, which the game must not see in its save folder
inline bool internal(const std::string& name) { return name.ends_with(".writing") || name.ends_with(".new"); }

inline bool read_all(const std::string& path, std::string& out) {
    out.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[8192];
    while (size_t n = fread(buf, 1, sizeof buf, f)) out.append(buf, n);
    const bool ok = !ferror(f);
    fclose(f);
    return ok;
}
// the whole file, stored by the disk before this returns
inline bool write_durable(const std::string& path, const std::string& bytes) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && fflush(f) == 0;
#ifdef _WIN32
    ok = ok && _commit(fileno(f)) == 0;
#else
    ok = ok && fsync(fileno(f)) == 0;
#endif
    return fclose(f) == 0 && ok;
}
// Another program (a virus scanner, a backup or sync tool) may hold the file for a moment on Windows: up to half a second.
inline bool replace(const std::string& from, const std::string& to) {
    for (int i = 0; i < 20; i++) {
        if (replace_file(from, to)) {
#ifndef _WIN32
            const std::string dir = std::filesystem::path(to).parent_path().string();
            if (int d = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY); d >= 0) { fsync(d); ::close(d); }
#endif
            return true;
        }
#ifdef _WIN32
        const DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
#else
        return false;
#endif
    }
    return false;
}

// The file behind the game's handle. Modes: w (empty), r+ and a (a copy of the save). Null: cannot be opened.
inline FILE* open(const std::string& path, const std::string& mode) {
    std::error_code ec;
    std::filesystem::remove(new_name(path), ec);  // left by a crash
    const std::string tmp = writing_name(path);
    if (mode.find('w') == std::string::npos) {
        std::string old;
        if (!read_all(path, old) && (mode.find('a') == std::string::npos || std::filesystem::exists(path, ec))) return nullptr;
        if (!write_durable(tmp, old)) return nullptr;
        return fopen(tmp.c_str(), mode.find('a') != std::string::npos ? "a+b" : "r+b");
    }
    return fopen(tmp.c_str(), "w+b");
}
// <backups>.1 .. .5: keeps `old`, the save about to be replaced, unless it is the newest backup already
inline bool keep_backup(const std::string& backups, const std::string& old) {
    std::string newest;
    if (read_all(backups + ".1", newest) && newest == old) return true;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(backups).parent_path(), ec);
    if (!write_durable(backups + ".new", old)) return false;
    for (int k = kBackups - 1; k >= 1; k--) {
        const std::string from = backups + "." + std::to_string(k);
        if (std::filesystem::exists(from, ec)) replace_file(from, backups + "." + std::to_string(k + 1));
    }
    return replace(backups + ".new", backups + ".1");
}
// Puts what the game's file `f` holds in the save's place. `backups` empty: the old save is kept already.
enum class Result { Stored, StoredWithoutBackup, Failed };
inline Result store(FILE* f, const std::string& path, const std::string& backups) {
    const int64_t at = file_tell(f);
    std::string bytes, old;
    if (at < 0 || fflush(f) != 0 || !read_all(writing_name(path), bytes)) return Result::Failed;
    bool kept = true;
    if (!backups.empty() && read_all(path, old) && !old.empty() && old != bytes) kept = keep_backup(backups, old);
    if (!write_durable(new_name(path), bytes) || !replace(new_name(path), path)) {
        std::error_code ec;
        std::filesystem::remove(new_name(path), ec);
        return Result::Failed;
    }
    return kept ? Result::Stored : Result::StoredWithoutBackup;
}
inline void close(FILE* f, const std::string& path) {
    fclose(f);
    std::error_code ec;
    std::filesystem::remove(writing_name(path), ec);
}

}  // namespace host::save_file
