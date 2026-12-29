// One log file per play session, for problem reports: logs/session-<date>-<time>.log in the folder the game runs in, the
// last ten kept. It holds the log lines with their time, once a minute the frame rate, slow frames and memory, and each
// noticeable stutter. Windows, where the game has no console; WWHD_NO_SESSION_LOG=1 turns it off. Nothing is sent anywhere.
#pragma once
#include <cstdint>

namespace session_log {
#ifdef _WIN32
void open();
void line(const char* text);  // under log_msg's lock
void frame();                 // a TV frame was handed to the display
void close(const char* why);
#else
inline void open() {}
inline void line(const char*) {}
inline void frame() {}
inline void close(const char*) {}
#endif
}  // namespace session_log
