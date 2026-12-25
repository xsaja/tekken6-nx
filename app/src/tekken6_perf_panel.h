// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0, GPL-3.0): the performance panels, drawn over the game without taking the
// controller: a corner readout (tekken_profiler_panels) and, with tekken_profiler_windows, the "Profiler" and
// "Profiler (Tekken 6)" windows. Both keys are rows of the game menu. Every figure is measured by accounting the
// renderer already does (renut::frame_stats, banjo::profiler) and by the kernel's thread times; off, the panels cost
// one read a frame and nothing is added to the renderer.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}  // namespace rex::ui

namespace tekken6::perf_panel {

// The dialog (it attaches itself to the drawer). The windows' layout is kept in perf_panels.txt beside the config.
std::unique_ptr<rex::ui::ImGuiDialog> MakeDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path);

// The threads' CPU since the previous call (tekken6_perf_threads.cpp). Nothing off the Switch.
constexpr size_t kMaxThreads = 160;  // the SDK's thread table (switch_perf.cpp)
struct ThreadUse {
  char name[32];
  double cpu;  // percent of one core
  int core;    // the one it ran on most
};
struct ThreadSample {
  std::array<ThreadUse, kMaxThreads> threads;  // those at 0.5 % or more, busiest first
  size_t count = 0;
  double process_cpu = 0.0;  // all threads, percent of one core
  double game_cpu = 0.0;     // "Main XThread", percent of one core
};
// From one thread only (the UI's).
void SampleThreads(ThreadSample& out);
bool Docked();

}  // namespace tekken6::perf_panel
