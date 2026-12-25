// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0, GPL-3.0): the performance panels' thread times (tekken6_perf_panel.h).
// A file of its own, so that <switch.h> meets no SDK or ImGui header.
#include "tekken6_perf_panel.h"

#if defined(__SWITCH__)

#include <algorithm>
#include <cstdint>
#include <cstring>

#include <switch.h>

// sdk/src/ui/switch_perf.cpp
extern "C" size_t RexSwitchPerfListThreads(u32* handles, char (*names)[32], size_t max);

namespace tekken6::perf_panel {

void SampleThreads(ThreadSample& out) {
  static u64 last_tick = 0;
  static u32 last_handle[kMaxThreads];
  static u64 last_ticks[kMaxThreads];
  static u64 last_core[kMaxThreads][4];
  static u32 handles[kMaxThreads];
  static char names[kMaxThreads][32];

  const size_t n = RexSwitchPerfListThreads(handles, names, kMaxThreads);
  const u64 now = armGetSystemTick();
  const double elapsed = double(now - last_tick);
  const bool valid = last_tick != 0 && elapsed > 0.0;
  last_tick = now;
  out.count = 0;
  out.process_cpu = 0.0;
  out.game_cpu = 0.0;
  for (size_t i = 0; i < n; ++i) {
    u64 ticks = 0;
    if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, handles[i], UINT64_MAX))) {
      continue;
    }
    const bool same = handles[i] == last_handle[i];
    int core = 0;
    u64 most = 0;
    for (int c = 0; c < 4; ++c) {
      u64 on_core = 0;
      svcGetInfo(&on_core, InfoType_ThreadTickCount, handles[i], u64(c));
      const u64 before = same ? last_core[i][c] : on_core;
      const u64 delta = on_core >= before ? on_core - before : 0;
      if (delta > most) {
        most = delta;
        core = c;
      }
      last_core[i][c] = on_core;
    }
    const u64 before = same ? last_ticks[i] : ticks;
    last_handle[i] = handles[i];
    last_ticks[i] = ticks;
    if (!valid || !same || ticks < before) {
      continue;
    }
    const double cpu = double(ticks - before) * 100.0 / elapsed;
    out.process_cpu += cpu;
    if (std::strstr(names[i], "Main XThread")) {
      out.game_cpu = cpu;
    }
    if (cpu >= 0.5) {
      ThreadUse& t = out.threads[out.count++];
      std::memcpy(t.name, names[i][0] ? names[i] : "(no name)", names[i][0] ? sizeof(t.name) : sizeof("(no name)"));
      t.name[sizeof(t.name) - 1] = 0;
      t.cpu = cpu;
      t.core = core;
    }
  }
  std::sort(out.threads.begin(), out.threads.begin() + out.count,
            [](const ThreadUse& a, const ThreadUse& b) { return a.cpu > b.cpu; });
}

bool Docked() { return appletGetOperationMode() == AppletOperationMode_Console; }

}  // namespace tekken6::perf_panel

#else

namespace tekken6::perf_panel {
void SampleThreads(ThreadSample& out) {
  out.count = 0;
  out.process_cpu = out.game_cpu = 0.0;
}
bool Docked() { return false; }
}  // namespace tekken6::perf_panel

#endif
