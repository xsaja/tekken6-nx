// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0, GPL-3.0): the performance panels (tekken6_perf_panel.h).
#include "tekken6_perf_panel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>  // the resize corner keeps the window's automatic height (DC.CursorMaxPos)

#include <rex/cvar.h>
#include <rex/platform.h>
#include <rex/ui/imgui_dialog.h>

#include "game_menu.h"  // blur::GameMenuLook: the menu's font
#include "profiler/profiler.h"
#include "renut_engine/overlays/app_imgui.h"
#include "renut_engine/perf/frame_stats.h"

REXCVAR_DEFINE_BOOL(tekken_profiler_panels, false, "Tekken6",
                    "The performance readout in a corner (FPS, game thread, render thread, GPU). A row of the game menu");
REXCVAR_DEFINE_BOOL(tekken_profiler_windows, false, "Tekken6",
                    "With tekken_profiler_panels: the two profiler windows too (graph, frame pacing, waits, threads). "
                    "A row of the game menu");

namespace tekken6::perf_panel {
namespace {

// The series of the graph and the table.
enum Series { kApp, kUpdate, kDraw, kGpu, kPresent, kSeries };
struct SeriesStyle {
  const char* name;
  ImU32 color;
};
const SeriesStyle kStyle[kSeries] = {
    {"Application", IM_COL32(230, 237, 245, 255)},
    {"Update (game thread CPU)", IM_COL32(111, 183, 238, 255)},
    {"Draw (render thread)", IM_COL32(240, 163, 90, 255)},
    {"GPU Frame", IM_COL32(122, 203, 115, 255)},
    {"Present", IM_COL32(238, 122, 184, 255)},
};
constexpr int kHistory = 240;

struct Window {
  float base;   // width at which the text is at scale 1, in 720-line pixels
  float x, y;   // as a fraction of the screen
  float width;  // in 720-line pixels
  bool place = true;
};

class PanelsDialog final : public rex::ui::ImGuiDialog {
 public:
  PanelsDialog(rex::ui::ImGuiDrawer* drawer, const std::filesystem::path& config_path)
      : rex::ui::ImGuiDialog(drawer), file_(config_path.parent_path() / "perf_panels.txt") {
    Load();
  }
  ~PanelsDialog() override {
    if (dirty_) {
      Save();
    }
  }

  bool WantsFrame() const override { return REXCVAR_GET(tekken_profiler_panels); }

 protected:
  void OnDraw(ImGuiIO& io) override {
    // Also called when another dialog asks for the frame.
    if (!REXCVAR_GET(tekken_profiler_panels)) {
      count_ = 0;
      index_ = 0;
      age_ = kSamplePeriod;
      return;
    }
    if (!AppImGuiReady() || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
      return;
    }
    const bool windows = REXCVAR_GET(tekken_profiler_windows);
    Sample(io);
    const blur::GameMenuStyle look = blur::GameMenuLook(io);
    font_ = look.small_font ? look.small_font : ImGui::GetFont();
    Corner(windows_[0], io);
    if (windows) {
      Main(windows_[1], io);
      Detail(windows_[2], io);
    }
    if (dirty_ && ImGui::GetTime() - last_change_ > 1.0) {
      Save();
    }
  }

 private:
  static constexpr float kSamplePeriod = 0.5f;
  static constexpr ImGuiWindowFlags kPassive =
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize;

  static std::array<Window, 3> Initial() {
    // The corner readout under the life bars.
    return {{{150.0f, 0.006f, 0.17f, 150.0f}, {560.0f, 0.555f, 0.018f, 560.0f}, {760.0f, 0.012f, 0.56f, 760.0f}}};
  }

  void Load() {
    if (std::FILE* f = std::fopen(file_.string().c_str(), "r")) {
      for (Window& w : windows_) {
        float x, y, width;
        if (std::fscanf(f, "%f %f %f", &x, &y, &width) == 3 && x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f) {
          w.x = x;
          w.y = y;
          w.width = width;
        }
      }
      std::fclose(f);
    }
  }
  void Save() {
    dirty_ = false;
    if (std::FILE* f = std::fopen(file_.string().c_str(), "w")) {
      for (const Window& w : windows_) {
        std::fprintf(f, "%.4f %.4f %.1f\n", w.x, w.y, w.width);
      }
      std::fclose(f);
    }
  }
  void Changed() {
    dirty_ = true;
    last_change_ = ImGui::GetTime();
  }

  void Sample(ImGuiIO& io) {
    using Profiler = banjo::profiler::Series;
    age_ += io.DeltaTime;
    if (age_ >= kSamplePeriod) {
      age_ = 0.0f;
      pacing_ = renut::frame_stats::GetPacingSnapshot();
      SampleThreads(threads_);
    }
    const auto now = [](Profiler s) { return float(banjo::profiler::Current(s)); };
    const float values[kSeries] = {now(Profiler::kApplication),
                                   float(threads_.game_cpu) * 0.01f * Mean(kApp),
                                   now(Profiler::kRenderThread), now(Profiler::kGpuFrame), now(Profiler::kPresent)};
    for (int s = 0; s < kSeries; ++s) {
      history_[s][size_t(index_)] = values[s];
    }
    index_ = (index_ + 1) % kHistory;
    count_ = std::min(count_ + 1, kHistory);
  }

  float Last(int s) const { return history_[s][size_t((index_ + kHistory - 1) % kHistory)]; }
  float Mean(int s) const {
    if (count_ == 0) {
      return 0.0f;
    }
    float sum = 0.0f;
    for (int i = 0; i < count_; ++i) {
      sum += history_[s][size_t((index_ + kHistory - 1 - i) % kHistory)];
    }
    return sum / float(count_);
  }

  // What the three share: size by width (the height comes from the content), inside the screen, draggable and with a
  // triangle to resize (touch screen or mouse).
  void Begin(Window& w, const char* title, ImGuiIO& io, ImGuiWindowFlags flags) {
    const float ui = io.DisplaySize.y / 720.0f;
    w.width = std::clamp(w.width, w.base * 0.55f, std::min(w.base * 1.8f, io.DisplaySize.x / ui));
    ImGui::PushFont(font_, 16.0f * ui * w.width / w.base);
    ImGui::SetNextWindowSize(ImVec2(w.width * ui, 0.0f), ImGuiCond_Always);
    if (w.place || io.DisplaySize.y != display_h_[&w - windows_.data()]) {  // also handheld <-> TV
      ImGui::SetNextWindowPos(ImVec2(w.x * io.DisplaySize.x, w.y * io.DisplaySize.y), ImGuiCond_Always);
      w.place = false;
      display_h_[&w - windows_.data()] = io.DisplaySize.y;
    }
    ImGui::Begin(title, nullptr, flags);
  }

  void End(Window& w, ImGuiIO& io) {
    const float ui = io.DisplaySize.y / 720.0f;
    const ImVec2 pos = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    // The triangle at the bottom right; its area is the size of a finger.
    const float side = 24.0f * ui;
    const float area = std::min(52.0f * ui, std::min(size.x, size.y) * 0.5f);
    const ImVec2 corner(pos.x + size.x, pos.y + size.y);
    ImGui::PushClipRect(pos, corner, false);
    ImGui::SetCursorScreenPos(ImVec2(corner.x - area, corner.y - area));
    // Not counted as content: otherwise the window's automatic height would grow at each frame.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 max_pos = window->DC.CursorMaxPos;
    ImGui::InvisibleButton("##size", ImVec2(area, area));
    window->DC.CursorMaxPos = max_pos;
    const bool resizing = ImGui::IsItemActive();
    if (resizing && io.MouseDelta.x != 0.0f) {
      w.width += io.MouseDelta.x * 0.5f / ui;  // at half speed, for precision with the finger
      Changed();
    }
    ImGui::GetWindowDrawList()->AddTriangleFilled(
        ImVec2(corner.x - side, corner.y), corner, ImVec2(corner.x, corner.y - side),
        resizing ? IM_COL32(240, 140, 34, 255) : IM_COL32(52, 120, 214, 150));
    ImGui::PopClipRect();
    // Kept as a fraction, and whole inside the screen.
    const float x = std::clamp(pos.x, 0.0f, std::max(0.0f, io.DisplaySize.x - size.x));
    const float y = std::clamp(pos.y, 0.0f, std::max(0.0f, io.DisplaySize.y - size.y));
    if (x != pos.x || y != pos.y) {
      ImGui::SetWindowPos(ImVec2(x, y));
    }
    const float fx = x / io.DisplaySize.x;
    const float fy = y / io.DisplaySize.y;
    // With a placement pending (Reset Layout) the requested coordinates win.
    if (!w.place && (std::abs(fx - w.x) > 0.002f || std::abs(fy - w.y) > 0.002f) && ImGui::IsWindowFocused() &&
        ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      w.x = fx;
      w.y = fy;
      Changed();
    }
    ImGui::End();
    ImGui::PopFont();
  }

  void Corner(Window& w, ImGuiIO& io) {
    ImGui::SetNextWindowBgAlpha(0.35f);
    Begin(w, "##tk_perf_corner", io, kPassive | ImGuiWindowFlags_NoTitleBar);
    const ImVec4 red(1.0f, 0.3f, 0.3f, 1.0f);
    const float app = Mean(kApp);
    ImGui::TextColored(red, "%.0f FPS", app > 0.0f ? 1000.0f / app : 0.0f);
    ImGui::TextColored(red, "cpu %.1fms", Mean(kUpdate));
    ImGui::TextColored(red, "render %.1fms", Mean(kDraw));
    ImGui::TextColored(red, "gpu %.1fms", Mean(kGpu));
    End(w, io);
  }

  void Graph() {
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = width * 0.25f;
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));
    ImDrawList* list = ImGui::GetWindowDrawList();
    constexpr float kTop = 60.0f;
    const auto y_of = [&](float ms) { return a.y + height - std::min(ms, kTop) / kTop * height; };
    for (const float mark : {16.67f, 33.33f, 50.0f}) {
      const float y = y_of(mark);
      list->AddLine(ImVec2(a.x, y), ImVec2(a.x + width, y), IM_COL32(60, 75, 95, 255));
      char text[8];
      std::snprintf(text, sizeof(text), "%.0f", mark);
      list->AddText(ImVec2(a.x + 2.0f, y - ImGui::GetTextLineHeight()), IM_COL32(159, 176, 196, 255), text);
    }
    for (int s = kUpdate; s < kSeries; ++s) {
      ImVec2 previous;
      for (int i = 0; i < count_; ++i) {
        const int j = (index_ + kHistory - count_ + i) % kHistory;
        const ImVec2 p(a.x + width * float(i) / float(kHistory - 1), y_of(history_[s][size_t(j)]));
        if (i > 0) {
          list->AddLine(previous, p, kStyle[s].color);
        }
        previous = p;
      }
    }
  }

  void Main(Window& w, ImGuiIO& io) {
    ImGui::SetNextWindowBgAlpha(0.6f);
    Begin(w, "Profiler###tk_perf_main", io, kPassive);
    ImGui::TextUnformatted("Frame Time (ms)");
    Graph();
    ImGui::Separator();
    const float width = ImGui::GetContentRegionAvail().x;
    for (int s = 0; s < kSeries; ++s) {
      const float mean = Mean(s);
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kStyle[s].color));
      ImGui::TextUnformatted(kStyle[s].name);
      ImGui::SameLine(width * 0.40f);
      ImGui::Text("%6.2f ms", Last(s));
      ImGui::SameLine(width * 0.56f);
      ImGui::Text("(avg %.2f ms, %.1f FPS)", mean, mean > 0.0f ? 1000.0f / mean : 0.0f);
      ImGui::PopStyleColor();
    }
    ImGui::Separator();
    ImGui::Text("Renderer: %s", banjo::profiler::RendererApi().c_str());
#if REX_PLATFORM_SWITCH
    ImGui::Text("Device: NVIDIA Tegra X1 (%s)", Docked() ? "docked" : "handheld");
#endif
    if (ImGui::CollapsingHeader("Thread CPU use")) {
      for (size_t i = 0; i < threads_.count; ++i) {
        const ThreadUse& t = threads_.threads[i];
        ImGui::TextUnformatted(t.name);
        ImGui::SameLine(width * 0.60f);
        ImGui::Text("%5.1f%%", t.cpu);
        ImGui::SameLine(width * 0.80f);
        ImGui::Text("core %d", t.core);
      }
    }
    if (ImGui::Button("Reset Layout")) {
      windows_ = Initial();
      Changed();
    }
    End(w, io);
  }

  void Detail(Window& w, ImGuiIO& io) {
    ImGui::SetNextWindowBgAlpha(0.6f);
    Begin(w, "Profiler (Tekken 6)###tk_perf_detail", io, kPassive);
    const renut::frame_stats::PacingSnapshot& p = pacing_;
    ImGui::Text("Frame pacing (last %d game frames): best %.1f ms, worst %.1f ms, median %.1f ms", p.count, p.best_ms,
                p.worst_ms, p.median_ms);
    ImGui::Text("  average %.1f FPS, 1%% low %.1f FPS, stutters (> 2x median): %d, over 45 ms: %d", p.avg_fps, p.low1_fps,
                p.stutters, p.hitches_45ms);
    ImGui::Text("  vblanks per frame:  1: %d%%  2: %d%%  3: %d%%  4: %d%%  5+: %d%%", p.vblank_pct[0], p.vblank_pct[1],
                p.vblank_pct[2], p.vblank_pct[3], p.vblank_pct[4]);
    ImGui::Text("Process CPU (all threads): %.0f%% of one core, %.0f%% of the four", threads_.process_cpu,
                threads_.process_cpu * 0.25);
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.44f, 0.72f, 0.93f, 1.0f), "Game thread on the CPU: %.2f ms (%.0f%%)", Mean(kUpdate),
                       threads_.game_cpu);
    ImGui::TextColored(ImVec4(0.94f, 0.64f, 0.35f, 1.0f), "Render thread busy: %.2f ms (avg %.2f ms)", p.cur_render_ms,
                       p.avg_render_ms);
    ImGui::TextColored(ImVec4(0.48f, 0.80f, 0.45f, 1.0f), "GPU busy: %.2f ms (avg %.2f ms)", p.cur_gpu_ms,
                       p.avg_gpu_ms);
    ImGui::Text("Game thread waiting, avg ms a frame: fences %.2f, Swap (ahead) %.2f, display %.2f, limiter %.2f",
                p.avg_wait_fence_ms, p.avg_wait_swap_ms, p.avg_wait_display_ms, p.avg_wait_limiter_ms);
    End(w, io);
  }

  std::filesystem::path file_;
  std::array<Window, 3> windows_ = Initial();
  std::array<float, 3> display_h_{};
  ImFont* font_ = nullptr;
  bool dirty_ = false;
  double last_change_ = 0.0;
  std::array<std::array<float, kHistory>, kSeries> history_{};
  int index_ = 0;
  int count_ = 0;
  float age_ = kSamplePeriod;
  renut::frame_stats::PacingSnapshot pacing_{};
  ThreadSample threads_{};
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> MakeDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path) {
  return std::make_unique<PanelsDialog>(drawer, config_path);
}

}  // namespace tekken6::perf_panel
