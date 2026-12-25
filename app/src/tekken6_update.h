// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0): the new version's notice and the update from the console, adapted from
// StevensND's nfsmw-nx (app/src/nfsmw/nfsmw_actualizacion*.cpp, GPL-3.0).
//
//   - When the game reaches its menus, a thread on core 3 at the lowest priority asks the GitHub releases API for the
//     latest version. Without a network, without an answer or with nothing new, nothing is shown.
//   - A small notice shows in the menus. The card opens from a row of the game menu; nothing is downloaded until
//     "Update" is pressed.
//   - The NRO is downloaded to a separate file and used only if its SHA-256 is the one GitHub publishes for the asset
//     (the asset's "digest"). Then: installed -> .old, new -> installed. The .old is deleted when the new version
//     reaches the menus.
//   - tekken6.toml: the new version's default (read from inside the downloaded NRO) with what the player had changed
//     (MergeToml). The previous one stays in .old. Saves and game_root are not touched.
//
// A release needs one file, tekken6-nx.nro. The news come from a comment in the release's text:
//   <!-- tekken6-nx-news
//   {"en": ["..."], "es": ["..."]}
//   -->
// Without it, the first lines of the text that start with a dash. A release that needs new shader files says so there
// with "shaders": N (kShaders below): the card then downloads nothing and sends the player to the web installer.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}  // namespace rex::ui

namespace tekken6::update {

// The installer's shader package (deko3d_glsl.bin, kInstalledTag in renut_engine/gpu/banjo_renut_deko3d.cpp) this
// build reads. Raise it when that package changes, and put "shaders": N in the release notes' news comment.
constexpr int kShaders = 1;
constexpr const char* kWebInstaller = "xsaja.github.io/tekken6-nx-installer";
// The game menu's languages, in game_menu_text.h's order.
constexpr int kLanguages = 12;

// The game's state, for "in the menus": set by the character skinning jobs (cpu/tekken_skin_native.cpp), which run while
// fighters are drawn (fights, character select) and not in the menus, the loading screens or the movies. The updater's
// thread reads and clears it once a second.
inline std::atomic<bool> g_characters_skinned{false};
inline void NoteCharacterSkinning() {
  if (!g_characters_skinned.load(std::memory_order_relaxed))  // no write (nor a shared cache line taken) when set
    g_characters_skinned.store(true, std::memory_order_relaxed);
}

enum class Phase { kNone, kAvailable, kDownloading, kReady, kFailed };

struct Release {
  std::string version, nro_url, nro_sha;
  uint64_t nro_bytes = 0;
  int shaders = kShaders;
  std::vector<std::string> news[kLanguages];
};

// Once, after the runtime is set up. config: the player's toml; reference: the default toml this build ships with.
// Nothing on the PC, nor with tekken_update_check = false.
void Start(std::filesystem::path config, std::string reference);

Phase CurrentPhase();
Release CurrentRelease();
bool NoticeSkipped();  // the published version is the one in tekken_update_skip
bool InMenus();
uint64_t DownloadedBytes();
void Download();
void Cancel();
const char* BuildVersion();

// The window (notice and card). language: the game menu's row; quit: closes the game.
std::unique_ptr<rex::ui::ImGuiDialog> MakeDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config,
                                                   std::function<int()> language, std::function<void()> quit);
// The game menu's row (game_menu.cpp): its label and help, and the request to open the card once the menu closes.
std::string MenuLabel(int language);
std::string MenuHelp(int language);
void RequestCard();
// Every text of a language and of the row, for the menu's font.
std::string FontText(int language);

// The new version's toml with what the player had changed in theirs. reference: the toml the installed version shipped
// with. No dependencies (tekken6_update_merge.cpp).
std::string MergeToml(const std::string& latest, const std::string& installed, const std::string& reference);
// The default toml compiled into an NRO (between its first and last comment lines); empty when not found.
std::string DefaultTomlOfNro(const std::filesystem::path& nro);
// true when a is later than b ("1.10.0" > "1.9.2"; a leading "v" does not count). false for what is not a version.
bool IsLaterVersion(const std::string& a, const std::string& b);

}  // namespace tekken6::update
