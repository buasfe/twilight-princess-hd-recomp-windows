// Quitting on the SDL host: the TV window's close button, Alt+F4 and the settings menu's Quit button. While a save
// file is being played they ask first, in the settings overlay (overlay.h ask_quit), so a controller can answer too;
// quit_prompt.h decides, as for the macOS prompt (gfx/quit_prompt.mm). Everything here runs on the main thread.
//
// The prompt never keeps a stuck game open: asked again while the picture has stood still for two seconds, it quits.
//
// Test aids, as on macOS: WWHD_TEST_CLOSE_TV_AT=frame closes the TV window at that frame;
// WWHD_TEST_QUIT_ANSWER=quit|cancel|save answers after 1.5 s, also in scripted runs.
#ifdef WWHD_SDL_HOST
#include "backend.h"
#include "input.h"
#include "overlay/hostui.h"
#include "overlay/overlay.h"
#include "quit_prompt.h"
#include "runtime.h"
#include "savestate.h"
#include "session_log.h"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <string>

namespace gx2 { void checkpoint_vulkan_caches(); }

namespace gfxvk {
namespace {
constexpr double kStuck = 2.0;       // seconds without a picture
constexpr uint64_t kSaveLimit = 60'000;  // ms for a save state: normally written within a few seconds
const char* env(const char* name) { return getenv(name); }
bool g_asking = false;
int g_saving = 0;           // the running save for a quit (its number; 0: none)
uint64_t g_save_started = 0, g_asked_at = 0;
bool g_test_answered = false;

[[noreturn]] void quit_now() {
  input::stop_rumble_now();  // controllers keep their last motor level after the process (issue #35)
  gx2::checkpoint_vulkan_caches();
  session_log::close("the player quit");
  std::_Exit(0);
}

void answered(overlay::QuitAnswer a);
void ask(const std::string& problem) {
  g_asking = true;
  g_asked_at = SDL_GetTicks();
  g_test_answered = false;
  if (SDL_GetWindowFlags(R.tv.window) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(R.tv.window);  // closed from the taskbar
  SDL_RaiseWindow(R.tv.window);
  overlay::ask_quit(problem, answered);
}
void save_failed(const std::string& why) {
  LOG("[quit] save state not written (%s)", why.c_str());
  ask(why);
}
void save_and_quit() {
  static int number = 0;
  const int n = ++number;
  g_saving = n;
  g_save_started = SDL_GetTicks();
  overlay::show_quit_saving();
  LOG("[quit] saving state slot %d before quitting", quitprompt::kSaveSlot);
  ss::request_save(quitprompt::kSaveSlot, [n](bool ok, const std::string& why) {
    ::hostui::post([n, ok, why] {
      if (g_saving != n) return;  // took too long before
      g_saving = 0;
      if (ok) {
        LOG("[quit] save state slot %d written; quitting", quitprompt::kSaveSlot);
        quit_now();
      }
      save_failed(why);
    });
  });
}
void answered(overlay::QuitAnswer a) {
  if (!g_asking) return;
  g_asking = false;
  LOG("[quit] answer: %s", a == overlay::QuitAnswer::Quit ? "Quit" : a == overlay::QuitAnswer::Cancel ? "Keep playing" : "Save State and Quit");
  if (a == overlay::QuitAnswer::Quit) quit_now();
  if (a == overlay::QuitAnswer::SaveStateAndQuit) save_and_quit();
}
}  // namespace

void quit_request(const char* from) {
  quitprompt::Request r;
  r.busy = g_asking || g_saving;
  r.game_window = R.tv.window && frame_count() > 0;
  r.gameplay = r.game_window && ss::in_gameplay();
  r.suppressed = quitprompt::suppressed(env);
  r.test_answer = quitprompt::test_answer(env) != quitprompt::Answer::None || getenv("WWHD_TEST_CLICK");  // answers itself
  switch (quitprompt::decide(r)) {
  case quitprompt::Action::Quit:
    LOG("[quit] %s: quitting (%s)", from, !r.game_window ? "game not started" : !r.gameplay ? "no game in progress" : "test run");
    quit_now();
  case quitprompt::Action::Ignore:
    if (overlay::quit_prompt_age() < kStuck) return;
    LOG("[quit] %s again while the picture stands still: quitting", from);
    quit_now();
  case quitprompt::Action::Ask:
    LOG("[quit] %s while a game is in progress", from);
    ask("");
  }
}

void quit_poll() {
  if (g_saving && SDL_GetTicks() - g_save_started > kSaveLimit) {
    g_saving = 0;
    save_failed("the game did not save within a minute");
  }
  static const char* close_at = getenv("WWHD_TEST_CLOSE_TV_AT");
  if (close_at && frame_count() >= std::strtoull(close_at, nullptr, 10)) {
    close_at = nullptr;
    LOG("[quit] test: closing the TV window at frame %llu (%s)", (unsigned long long)frame_count(),
        ss::in_gameplay() ? "in game" : "not in game");
    SDL_Event e{};
    e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    e.window.windowID = SDL_GetWindowID(R.tv.window);
    SDL_PushEvent(&e);
  }
  static const quitprompt::Answer test = quitprompt::test_answer(env);
  if (g_asking && !g_test_answered && test != quitprompt::Answer::None && SDL_GetTicks() - g_asked_at > 1500) {
    g_test_answered = true;
    if (test == quitprompt::Answer::Cancel) return overlay::set_open(false);  // as Esc
    overlay::answer_quit(test == quitprompt::Answer::Quit ? overlay::QuitAnswer::Quit : overlay::QuitAnswer::SaveStateAndQuit);
  }
}
}  // namespace gfxvk

namespace hostui {
void request_quit() { gfxvk::quit_request("Quit button"); }
}  // namespace hostui
#endif  // WWHD_SDL_HOST
