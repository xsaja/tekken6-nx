// tekken6-nx (2026-11-10): native version of sub_82548758, the hottest function of the first console profile (37 % of
// the six job-pool threads' time in a fight, out/console_runs/console1). It is a job the pool calls through the
// dispatch table (no direct caller), so a plain hook replaces it.
//
// The job (r3) holds: +4 table B, +8 table A, +12 (u16) the first matrix index, +16 output, +20 records, +24 count.
// Each 96-byte record is T (+0), W (+16), P (+32), Q (+48), four matrix indices (+64), weights S (+80); each makes
// four output vectors (64 bytes), with M_k = the k-th indexed 64-byte matrix (rows M[0..3]):
//   out+0  = sum_k S_k * (((B_k[0]*T0 + B_k[3]) + B_k[1]*T1) + B_k[2]*T2)
//   out+16 = sum_k S_k * ((A_k[0]*W0 + A_k[1]*W1) + A_k[2]*W2)        (same for P at +32 and Q at +48)
// with every sum taken in k order: ((t0*S0 + t1*S1) + t2*S2) + t3*S3. The original's operations exactly: separate
// multiplies and adds (vmulfp128 / vmaddfp as the generated code computes them; -ffp-contract=off on the target), in
// the same association, under the same flush mode, so the stored bytes are the same. The generated loop runs 368 A57
// instructions a record (68 loads for 34 vectors, 16 stack spills); this one loads each vector once and multiplies by
// lane. The timer calls around the loop (sub_8254A3C8 / sub_8254A400, the game's own job timing) are kept as they are.
//
// tekken6-nx (2026-11-10, second console profile): sub_825481F8, the next job of the workers (10.6 %), is the same
// blend with only the T and W outputs (64-byte records: T +0, W +16, indices +32, S +48; 32 bytes out); one kernel
// (Run<kFull>) serves both, hooked the same way (only called through the dispatch table).
//
// tekken_native_skin_check compares every call with the original (it runs both): for PC and Ryujinx tests only.
//
// tekken6-nx (2026-11-20 night): the console profile out/console_runs/dieta_2223 put 41 % of this function's samples
// (3,256 of 7,890) on one instruction, the loop's first load (the record's matrix indices at +64): the record stream
// misses the caches (each record is read once a frame, 96 bytes apart; the A57's prefetcher does not keep ahead of
// it). The loop now prefetches the records tekken_native_skin_prefetch records ahead (two lines a 96-byte record,
// one a 64-byte one); nothing else changes, so the stored bytes are the same. tekken_native_skin_prefetch_out also
// prefetches the output lines for writing (off by default: untested on the console).
// tekken_native_skin_check_control: the check with the original on both sides (the harness's own noise).
//
// tekken6-nx (2026-11-27, console profile prueba_T_perfil_skinning): with the prefetch the record loads no longer
// stand out; the samples spread over the loop's 288 instructions a record, 37 of them byte swaps and 33 address masks
// of the four bone matrices (7 vectors each, loaded and swapped again for every record that names the bone), and 17
// stack spills. tekken_native_skin_bones: a pre-pass over the job's records swaps every named bone's 7 vectors once
// into a per-thread table (the same 16-byte-aligned guest vectors, the same swap: the same values), and the loop
// reads them from there: 187 instructions a record, 8 spills, the 112 multiplies and adds untouched (same order). The
// table has 256 slots by index minus the job's first index; a job naming an index outside them runs the old loop.
// Checked against the old loop on 800 random jobs (a standalone host test) and in Ryujinx with
// tekken_native_skin_check: 89 million records, 0 differ, no job past the table.
// Console A/B (Cemetery, 1020 MHz, sampling on in both): the first version (no prefetch in the pre-pass) lost 3.4 fps
// (the pre-pass paid a cache miss a record); with the pre-pass prefetch the kernel's samples fell 24 % (91 -> 69 a
// 10 s report) and the fight went from 56.4 to 57.2 fps. On by default.
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/xmemory.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "cpu/tekken_card_mark.h"
#include "cpu/tekken_skin_gpu.h"
#include "renut_engine/gpu/render/render_census.h"
#include "tekken6_update.h"  // NoteCharacterSkinning (the updater's "in the menus")

#if defined(__aarch64__)
#include <arm_neon.h>
#else
#include <simde/x86/ssse3.h>
#endif

REXCVAR_DEFINE_BOOL(tekken_native_skin, true, "Tekken6/CPU",
                    "Native version of the matrix blend job sub_82548758 (character skinning); same results")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tekken_native_skin_check, false, "Tekken6/CPU",
                    "Run the original after the native version on every call and log any difference (tests only)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tekken_native_skin_check_control, false, "Tekken6/CPU",
                    "With tekken_native_skin_check: run the original on both sides (measures the check's own noise)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tekken_native_skin_prefetch, 8, "Tekken6/CPU",
                     "Native skinning: prefetch the input records this many records ahead (0 = no prefetch)")
    .range(0, 64)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tekken_native_skin_prefetch_out, 0, "Tekken6/CPU",
                     "Native skinning: prefetch the output lines for writing this many records ahead (0 = no)")
    .range(0, 64)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tekken_native_skin_bones, true, "Tekken6/CPU",
                    "Native skinning: byte-swap each bone matrix once a job instead of once a record (same results)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// tekken6-nx (2026-12-07): diagnostic for moving the skinning to the GPU. Are a job's input records (the mesh's rest
// data, indices and weights) the same bytes every time the same address comes back? If they are, a GPU version only
// needs to upload the bone matrices each frame. PC / tests only: it hashes every job's records.
REXCVAR_DEFINE_BOOL(tekken_skin_census, false, "Tekken6/CPU",
                    "Diagnostic: log whether the skinning jobs' input records change between frames (tests only)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(tekken_skin_gpu_census, false, "Tekken6/CPU",
                    "Diagnostic: check that the main thread's vertex gather reads only this frame's skinning outputs "
                    "(tests only; needs tekken_hand_skin_gather)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_INT32(tekken_skin_side, 0, "Tekken6/CPU",
                     "Skinning on the GPU, phase 2 (tests): the jobs also write their output in host order to a side "
                     "buffer and the renderer copies it from there. 0 off; 1 guest memory written as usual too; 2 "
                     "guest output poisoned (NaN: shows any other reader); 3 guest output not written; 4 computed on the GPU "
                     "(skin_cs), guest output not written; 5 zero copy: guest memory written as usual and the host-order "
                     "output put in a GPU-visible ring the draws bind directly (needs tekken_vertex_raw_layout)")
    .range(0, 5)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_82548758);
REX_EXTERN(__imp__sub_825481F8);
REX_EXTERN(__imp__sub_8254A3C8);
REX_EXTERN(__imp__sub_8254A400);

namespace {

inline uint32_t Load32(const uint8_t* base, uint32_t va) {
  uint32_t w;
  std::memcpy(&w, base + va, 4);
  return __builtin_bswap32(w);
}

// A guest vector of four floats in guest lane order (lane i = the word at +4i), and back.
#if defined(__aarch64__)
using V = float32x4_t;
inline V Load(const uint8_t* base, uint32_t va) {
  return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(base + (va & ~0xFu))));
}
inline void Store(uint8_t* p, V v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }
inline V Add(V a, V b) { return vaddq_f32(a, b); }
template <int L>
inline V MulLane(V a, V b) {
  return vmulq_laneq_f32(a, b, L);
}
#else
using V = simde__m128;
inline simde__m128i Swap32(simde__m128i v) {
  return simde_mm_shuffle_epi8(v, simde_mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3));
}
inline V Load(const uint8_t* base, uint32_t va) {
  return simde_mm_castsi128_ps(Swap32(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(base + (va & ~0xFu)))));
}
inline void Store(uint8_t* p, V v) {
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(p), Swap32(simde_mm_castps_si128(v)));
}
inline V Add(V a, V b) { return simde_mm_add_ps(a, b); }
template <int L>
inline V MulLane(V a, V b) {
  return simde_mm_mul_ps(a, simde_mm_shuffle_ps(b, b, SIMDE_MM_SHUFFLE(L, L, L, L)));
}
#endif

// (m0*v.x + m1*v.y) + m2*v.z, the original's order.
inline V Rows3(V m0, V m1, V m2, V v) { return Add(Add(MulLane<0>(m0, v), MulLane<1>(m1, v)), MulLane<2>(m2, v)); }

// Matrix k of a record: its terms, added to the blends ((t0*s0 + t1*s1) + t2*s2) + t3*s3 in k order (no arrays:
// GCC kept arrays of vectors on the stack and cleared them with a memset call a record). kFull: also P and Q.
template <bool kFull, int K>
[[gnu::always_inline]] inline void Matrix(const uint8_t* base, uint32_t index_va, uint32_t table_a, uint32_t table_b,
                                          V t, V w, V p, V q, V s, V& u, V& x, V& y, V& z) {
  const uint32_t index = Load32(base, index_va + 4 * K) << 6;
  const uint32_t a = index + table_a, b = index + table_b;
  const V a0 = Load(base, a), a1 = Load(base, a + 16), a2 = Load(base, a + 32);
  const V b0 = Load(base, b), b1 = Load(base, b + 16), b2 = Load(base, b + 32), b3 = Load(base, b + 48);
  const V uk = Add(Add(Add(MulLane<0>(b0, t), b3), MulLane<1>(b1, t)), MulLane<2>(b2, t));
  const V xk = Rows3(a0, a1, a2, w);
  if constexpr (K == 0) {
    u = MulLane<0>(uk, s);
    x = MulLane<0>(xk, s);
  } else {
    u = Add(u, MulLane<K>(uk, s));
    x = Add(x, MulLane<K>(xk, s));
  }
  if constexpr (kFull) {
    const V yk = Rows3(a0, a1, a2, p), zk = Rows3(a0, a1, a2, q);
    if constexpr (K == 0) {
      y = MulLane<0>(yk, s);
      z = MulLane<0>(zk, s);
    } else {
      y = Add(y, MulLane<K>(yk, s));
      z = Add(z, MulLane<K>(zk, s));
    }
  }
}

// tekken_native_skin_bones (2026-11-27): the job's bone matrices swapped once. Slot = index - the job's first index
// (the tables start there), tagged with the job's generation (no clearing between jobs). 128 bytes a slot (a shift).
#if defined(__aarch64__)
inline V LoadHost(const float* p) { return vld1q_f32(p); }
inline void StoreHost(float* p, V v) { vst1q_f32(p, v); }
#else
inline V LoadHost(const float* p) { return simde_mm_loadu_ps(p); }
inline void StoreHost(float* p, V v) { simde_mm_storeu_ps(p, v); }
#endif

constexpr uint32_t kBoneSlots = 256;
struct Bone {
  float a[3][4];
  float b[4][4];
  float pad[4];
};
struct BoneTable {
  uint32_t gen[kBoneSlots] = {};
  Bone bone[kBoneSlots];
  uint32_t current = 0;
};
std::atomic<uint64_t> g_bone_jobs{0}, g_bone_fallbacks{0};

BoneTable& ThreadBones() {
  thread_local BoneTable* table = new BoneTable();  // ~33 KB a worker thread, once
  return *table;
}

// Swaps the 7 vectors of every bone the job's records name into the table. False when an index falls outside the
// 256 slots (the caller then runs the old loop).
template <bool kFull>
bool PrepareBones(BoneTable& c, const uint8_t* base, uint32_t rec, int32_t count, uint32_t first_raw,
                  uint32_t table_a, uint32_t table_b) {
  constexpr uint32_t kRecord = kFull ? 96 : 64, kIndex = kFull ? 64 : 32;
  const uint32_t gen = ++c.current;
  // 2026-11-27 (console A/B prueba_U): without this the pass took a full cache miss a record (the records are cold;
  // the A57's prefetcher does not keep up with them): the workers' CPU went from 8.4 to 13.7 ms a frame. All the
  // record's lines, so the main loop then finds them in the cache too.
  constexpr uint32_t kAhead = 16 * kRecord;
  for (int32_t j = 0; j < count; ++j, rec += kRecord) {
    const uint8_t* ahead = base + uint32_t(rec + kAhead);
    __builtin_prefetch(ahead, 0, 3);
    __builtin_prefetch(ahead + 64, 0, 3);
    if constexpr (kFull) __builtin_prefetch(ahead + 95, 0, 3);
    for (uint32_t k = 0; k < 4; ++k) {
      const uint32_t raw = Load32(base, rec + kIndex + 4 * k);
      const uint32_t slot = raw - first_raw;
      if (slot >= kBoneSlots) return false;
      if (c.gen[slot] == gen) continue;
      const uint32_t index = raw << 6;
      const uint32_t a = index + table_a, b = index + table_b;
      Bone& o = c.bone[slot];
      for (int r = 0; r < 3; ++r) StoreHost(o.a[r], Load(base, a + 16 * r));
      for (int r = 0; r < 4; ++r) StoreHost(o.b[r], Load(base, b + 16 * r));
      c.gen[slot] = gen;
    }
  }
  return true;
}

// Matrix k from the table: the same vectors and the same operations as Matrix.
template <bool kFull, int K>
[[gnu::always_inline]] inline void BoneMatrix(const Bone& m, V t, V w, V p, V q, V s, V& u, V& x, V& y, V& z) {
  const V a0 = LoadHost(m.a[0]), a1 = LoadHost(m.a[1]), a2 = LoadHost(m.a[2]);
  const V b0 = LoadHost(m.b[0]), b1 = LoadHost(m.b[1]), b2 = LoadHost(m.b[2]), b3 = LoadHost(m.b[3]);
  const V uk = Add(Add(Add(MulLane<0>(b0, t), b3), MulLane<1>(b1, t)), MulLane<2>(b2, t));
  const V xk = Rows3(a0, a1, a2, w);
  if constexpr (K == 0) {
    u = MulLane<0>(uk, s);
    x = MulLane<0>(xk, s);
  } else {
    u = Add(u, MulLane<K>(uk, s));
    x = Add(x, MulLane<K>(xk, s));
  }
  if constexpr (kFull) {
    const V yk = Rows3(a0, a1, a2, p), zk = Rows3(a0, a1, a2, q);
    if constexpr (K == 0) {
      y = MulLane<0>(yk, s);
      z = MulLane<0>(zk, s);
    } else {
      y = Add(y, MulLane<K>(yk, s));
      z = Add(z, MulLane<K>(zk, s));
    }
  }
}

// The job's loop: writes each record's output (64 or 32 bytes) to out(j) (guest memory, or a buffer for the check).
// kFull (sub_82548758): 96-byte records T, W, P, Q, indices +64, S +80. Else (sub_825481F8): 64-byte records T, W,
// indices +32, S +48, and only the T and W outputs.
// Prefetches (2026-11-20): `ahead` records ahead of the one being read (0 = none), and the output `ahead_out`
// records ahead for writing (out_va: the guest output address and its record size; 0 = none). A prefetch never
// faults (past the end, or on an unmapped page, it is dropped) and changes no value.
struct Prefetch {
  uint32_t ahead = 0, ahead_out = 0, out_va = 0, out_bytes = 0;
};

// kHost (2026-12-07, tekken_skin_side): the output in host order (little-endian floats) instead of the guest's.
template <bool kHost>
inline void Put(uint8_t* d, V v) {
  if constexpr (kHost) StoreHost(reinterpret_cast<float*>(d), v);
  else Store(d, v);
}

template <bool kFull, bool kHost = false, class Out>
inline void Run(const uint8_t* base, uint32_t job, Out out, const Prefetch& pf = {}, bool bones = false) {
  constexpr uint32_t kRecord = kFull ? 96 : 64, kIndex = kFull ? 64 : 32, kWeights = kFull ? 80 : 48;
  const int32_t count = int32_t(Load32(base, job + 24));
  if (count <= 0) return;
  const uint32_t first_raw = Load32(base, job + 12) >> 16;  // lhz at +12
  const uint32_t first = first_raw << 6;
  const uint32_t table_a = Load32(base, job + 8) - first;
  const uint32_t table_b = Load32(base, job + 4) - first;
  uint32_t rec = Load32(base, job + 20);
  const uint32_t pf_step = pf.ahead * kRecord;
  const uint32_t pf_out_step = pf.ahead_out * pf.out_bytes;
  uint32_t pf_out = pf.out_va;
  if (bones) {
    BoneTable& c = ThreadBones();
    g_bone_jobs.fetch_add(1, std::memory_order_relaxed);
    if (PrepareBones<kFull>(c, base, rec, count, first_raw, table_a, table_b)) {
      const Bone* table = c.bone;
      for (int32_t j = 0; j < count; ++j, rec += kRecord) {
        if (pf_step != 0) {
          const uint8_t* p = base + uint32_t(rec + pf_step);
          __builtin_prefetch(p, 0, 3);
          if constexpr (kFull) __builtin_prefetch(p + 64, 0, 3);
        }
        if (pf_out_step != 0) {
          const uint8_t* p = base + uint32_t(pf_out + pf_out_step);
          __builtin_prefetch(p, 1, 3);
          if constexpr (kFull) __builtin_prefetch(p + 48, 1, 3);
          pf_out += pf.out_bytes;
        }
        const V t = Load(base, rec), w = Load(base, rec + 16), s = Load(base, rec + kWeights);
        V p = t, q = t, u, x, y = t, z = t;
        if constexpr (kFull) {
          p = Load(base, rec + 32);
          q = Load(base, rec + 48);
        }
        // In range: PrepareBones checked every index of the job.
        const uint32_t i0 = Load32(base, rec + kIndex) - first_raw, i1 = Load32(base, rec + kIndex + 4) - first_raw;
        const uint32_t i2 = Load32(base, rec + kIndex + 8) - first_raw, i3 = Load32(base, rec + kIndex + 12) - first_raw;
        BoneMatrix<kFull, 0>(table[i0 & (kBoneSlots - 1)], t, w, p, q, s, u, x, y, z);
        BoneMatrix<kFull, 1>(table[i1 & (kBoneSlots - 1)], t, w, p, q, s, u, x, y, z);
        BoneMatrix<kFull, 2>(table[i2 & (kBoneSlots - 1)], t, w, p, q, s, u, x, y, z);
        BoneMatrix<kFull, 3>(table[i3 & (kBoneSlots - 1)], t, w, p, q, s, u, x, y, z);
        uint8_t* d = out(j);
        Put<kHost>(d, u);
        Put<kHost>(d + 16, x);
        if constexpr (kFull) {
          Put<kHost>(d + 32, y);
          Put<kHost>(d + 48, z);
        }
      }
      return;
    }
    g_bone_fallbacks.fetch_add(1, std::memory_order_relaxed);
  }
  for (int32_t j = 0; j < count; ++j, rec += kRecord) {
    if (pf_step != 0) {
      // A 96-byte record at any offset: the lines of +0 and +64 here, the third (if any) by the next record's +0.
      const uint8_t* p = base + uint32_t(rec + pf_step);
      __builtin_prefetch(p, 0, 3);
      if constexpr (kFull) __builtin_prefetch(p + 64, 0, 3);
    }
    if (pf_out_step != 0) {
      const uint8_t* p = base + uint32_t(pf_out + pf_out_step);
      __builtin_prefetch(p, 1, 3);
      if constexpr (kFull) __builtin_prefetch(p + 48, 1, 3);  // its 16-byte-aligned last vector
      pf_out += pf.out_bytes;
    }
    const V t = Load(base, rec), w = Load(base, rec + 16), s = Load(base, rec + kWeights);
    V p = t, q = t, u, x, y = t, z = t;
    if constexpr (kFull) {
      p = Load(base, rec + 32);
      q = Load(base, rec + 48);
    }
    Matrix<kFull, 0>(base, rec + kIndex, table_a, table_b, t, w, p, q, s, u, x, y, z);
    Matrix<kFull, 1>(base, rec + kIndex, table_a, table_b, t, w, p, q, s, u, x, y, z);
    Matrix<kFull, 2>(base, rec + kIndex, table_a, table_b, t, w, p, q, s, u, x, y, z);
    Matrix<kFull, 3>(base, rec + kIndex, table_a, table_b, t, w, p, q, s, u, x, y, z);
    uint8_t* d = out(j);
    Put<kHost>(d, u);
    Put<kHost>(d + 16, x);
    if constexpr (kFull) {
      Put<kHost>(d + 32, y);
      Put<kHost>(d + 48, z);
    }
  }
}

// tekken_skin_side = 4 (2026-12-07): the job handed to the GPU. Its bones are swapped into the thread's table (the
// pre-pass the CPU loop uses) and that table, up to the highest slot named, is copied to the side ring for the render
// thread to upload; the records stay in guest memory (static: docs/gpu-offload-candidates.md). False (the CPU runs the
// job): an index past the table, or no room.
template <bool kFull>
bool GpuJobRegistered(const uint8_t* base, uint32_t job, uint32_t out, uint32_t out_bytes, int32_t count);

// tekken6-nx (2026-12-12, tekken_skin_side 5): the job's guest output (just written, so in this core's cache) copied in
// host order into the renderer's ring. The ring is write-combined / uncached for the CPU, so each block is swapped
// into a small cached scratch first and leaves in one sequential memcpy (no scattered 16-byte stores into it). No
// room (the GPU may still read every free place, or the ring is not made yet): the range is forgotten and draws
// convert guest memory, which holds the same output.
void RingCopyOut(const uint8_t* base, uint32_t from, uint32_t out_bytes, int32_t count) {
  const uint32_t bytes = uint32_t(count) * out_bytes;
  uint64_t ticket = 0;
  uint8_t* dst = tekken::skin_gpu::RingAlloc(bytes, ticket);
  if (!dst) {
    tekken::skin_gpu::RingForget(from, bytes);
    return;
  }
  alignas(64) float scratch[1024];  // 4 KB
  for (uint32_t k = 0; k < bytes; k += uint32_t(sizeof(scratch))) {
    const uint32_t n = std::min<uint32_t>(uint32_t(sizeof(scratch)), bytes - k);  // a multiple of 16 (32 / 64 a record)
    for (uint32_t i = 0; i < n; i += 16) StoreHost(scratch + i / 4, Load(base, from + k + i));
    std::memcpy(dst + k, scratch, n);
  }
  // The writes leave this core before the registration makes them visible (the registry's mutex orders them for the
  // render thread; this fence also drains the write-combining buffers before the GPU can be handed the place).
  std::atomic_thread_fence(std::memory_order_seq_cst);
  tekken::skin_gpu::RingRegister(from, out_bytes, uint32_t(count), ticket);
}

// One job's fixed values: output bytes a record, the thread block offsets its two timer reads go to, the return
// addresses of its three calls (the generated code's ctx.lr), its original.
struct Job {
  uint32_t out_bytes, start_at, end_at, lr_start, lr_end, lr_report;
  PPCFunc* original;
  const char* name;
};

std::atomic<uint64_t> g_checked{0}, g_differ{0}, g_records{0};

// tekken_skin_census: per record address, the last hash of the job's records (and its count and record size).
struct CensusEntry {
  uint64_t hash;
  uint32_t count, rec_bytes;
};
std::mutex g_census_mutex;
std::unordered_map<uint32_t, CensusEntry> g_census;
std::unordered_map<uint32_t, uint32_t> g_census_out;  // output address -> the record address last seen with it
uint64_t g_census_jobs = 0, g_census_records = 0, g_census_new = 0, g_census_same = 0, g_census_changed = 0,
         g_census_same_records = 0, g_census_out_moved = 0;

uint64_t HashBytes(const uint8_t* p, size_t n) {
  uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
  size_t i = 0;
  for (; i + 8 <= n; i += 8) {
    uint64_t w;
    std::memcpy(&w, p + i, 8);
    h = (h ^ w) * 0x100000001B3ull;
    h ^= h >> 29;
  }
  for (; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}

void Census(const uint8_t* base, uint32_t job, int32_t count, uint32_t rec_bytes) {
  const uint32_t rec = Load32(base, job + 20) & ~0xFu, out = Load32(base, job + 16);
  const uint64_t h = HashBytes(base + rec, size_t(count) * rec_bytes);
  std::lock_guard<std::mutex> lock(g_census_mutex);
  ++g_census_jobs;
  g_census_records += uint64_t(count);
  auto [it, inserted] = g_census.try_emplace(rec, CensusEntry{h, uint32_t(count), rec_bytes});
  if (inserted) {
    ++g_census_new;
  } else if (it->second.hash == h && it->second.count == uint32_t(count) && it->second.rec_bytes == rec_bytes) {
    ++g_census_same;
    g_census_same_records += uint64_t(count);
  } else {
    ++g_census_changed;
    it->second = CensusEntry{h, uint32_t(count), rec_bytes};
  }
  auto [o, fresh] = g_census_out.try_emplace(out, rec);
  if (!fresh && o->second != rec) {
    ++g_census_out_moved;
    o->second = rec;
  }
  if (g_census_jobs % 20000 == 0)
    std::fprintf(stderr, "[skin_census] %llu jobs (%llu records): first seen %llu, same bytes %llu (%llu records), "
                 "changed %llu; %zu record addresses, %zu output addresses, output reused by another job %llu\n",
                 (unsigned long long)g_census_jobs, (unsigned long long)g_census_records,
                 (unsigned long long)g_census_new, (unsigned long long)g_census_same,
                 (unsigned long long)g_census_same_records, (unsigned long long)g_census_changed, g_census.size(),
                 g_census_out.size(), (unsigned long long)g_census_out_moved);
}

// The original around its loop: the job timer read before and after (stored in the thread block) and handed to
// sub_8254A400 as the generated code does, with the registers it leaves set for that call.
template <bool kFull>
void Native(PPCContext& __restrict ctx, uint8_t* base, const Job& job_info) {
  const uint32_t job = ctx.r3.u32;
  constexpr uint32_t kTimer = 0x829CA000;  // lis r11,-32099; addi rN,r11,-24576
  const uint32_t block = Load32(base, ctx.r13.u32);
  ctx.r3.u64 = kTimer;
  ctx.lr = job_info.lr_start;
  __imp__sub_8254A3C8(ctx, base);
  rex::memory::store_and_swap<uint64_t>(base + block + job_info.start_at, ctx.r3.u64);
  rex::memory::MarkStoreCardsAt(base, block + job_info.start_at, 8);

  const int32_t count = int32_t(Load32(base, job + 24));
  static const bool census = REXCVAR_GET(tekken_skin_census);
  if (census && count > 0) Census(base, job, count, kFull ? 96u : 64u);
  if (count > 0 && tekken::skin_gpu::CensusOn())
    tekken::skin_gpu::NoteJob(Load32(base, job + 16), job_info.out_bytes, uint32_t(count), Load32(base, job + 20));
  if (count > 0) {
    ctx.fpscr.enableFlushMode();  // as the original's first vector multiply
    const uint32_t out = Load32(base, job + 16);
    static const uint32_t ahead = uint32_t(REXCVAR_GET(tekken_native_skin_prefetch));
    static const uint32_t ahead_out = uint32_t(REXCVAR_GET(tekken_native_skin_prefetch_out));
    static const bool bones = REXCVAR_GET(tekken_native_skin_bones);
    static const int32_t side = REXCVAR_GET(tekken_skin_side);
    if (side == 4 && GpuJobRegistered<kFull>(base, job, out, job_info.out_bytes, count)) goto timed_end;
    {
    const uint32_t side_bytes = uint32_t(count) * job_info.out_bytes;
    uint64_t side_ticket = 0;
    // tekken6-nx (2026-12-12, tekken_skin_side 5): mode 5 takes no side buffer; it writes guest memory as mode 0.
    uint8_t* side_out = side >= 1 && side <= 3 ? tekken::skin_gpu::SideAlloc(side_bytes, side_ticket) : nullptr;
    if (side_out && side >= 2) {
      // tekken_skin_side 2 / 3 (2026-12-07): the output only in the side buffer, in host order.
      Run<kFull, true>(base, job, [&](int32_t j) { return side_out + job_info.out_bytes * uint32_t(j); },
                       Prefetch{ahead, 0, 0, 0}, bones);
      if (side == 2) {  // poison: NaN in every word (a draw reading guest memory loses those vertices)
        std::memset(base + (out & ~0xFu), 0xFF, side_bytes);
        rex::memory::MarkStoreCardsAt(base, out & ~0xFu, side_bytes);
      }
      tekken::skin_gpu::SideRegister(out & ~0xFu, job_info.out_bytes, uint32_t(count), side_ticket);
    } else {
    const Prefetch pf{ahead, ahead_out, out, job_info.out_bytes};
    Run<kFull>(base, job, [&](int32_t j) {
      const uint32_t va = (out + job_info.out_bytes * uint32_t(j)) & ~0xFu;
      // The store cards of the 16-byte stores (REX_CARD: their first byte's page): the first's and the last's.
      // Inline: MarkStoreCardsAt's loop became a memset call a record.
      tekken::MarkCard(base, va);
      tekken::MarkCard(base, va + job_info.out_bytes - 16);
      return base + va;
    }, pf, bones);
    if (side_out) {  // tekken_skin_side 1: the guest output swapped into the side buffer as well
      const uint32_t from = out & ~0xFu;
      for (uint32_t k = 0; k < side_bytes; k += 16)
        StoreHost(reinterpret_cast<float*>(side_out + k), Load(base, from + k));
      tekken::skin_gpu::SideRegister(from, job_info.out_bytes, uint32_t(count), side_ticket);
    }
    if (side == 5) RingCopyOut(base, out & ~0xFu, job_info.out_bytes, count);
    }
    // stderr: rex_stderr.log on the Switch. How often a job fell back to the old loop (an index past the table).
    if (bones) {
      const uint64_t n = g_bone_jobs.load(std::memory_order_relaxed);
      if (n % 200000 == 0)
        std::fprintf(stderr, "[tekken_native_skin] bones: %llu jobs, %llu ran the old loop (index past 256 slots)\n",
                     (unsigned long long)n, (unsigned long long)g_bone_fallbacks.load(std::memory_order_relaxed));
    }
    }
    if (renut::gpu::render_census::Enabled())  // tekken6-nx (2026-11-23): which conversions read skinned vertices
      renut::gpu::render_census::NoteSkinOutput(base + (out & ~0xFu), uint32_t(count) * job_info.out_bytes);
  }

timed_end:
  ctx.r3.u64 = kTimer;
  ctx.lr = job_info.lr_end;
  __imp__sub_8254A3C8(ctx, base);
  const uint64_t end = ctx.r3.u64;
  rex::memory::store_and_swap<uint64_t>(base + block + job_info.end_at, end);
  rex::memory::MarkStoreCardsAt(base, block + job_info.end_at, 8);
  if constexpr (kFull) {  // li r10,304; mr r9,r3; li r11,312
    ctx.r9.u64 = end;
    ctx.r10.s64 = job_info.end_at;
    ctx.r11.s64 = job_info.start_at;
  } else {  // li r11,272; mr r10,r3
    ctx.r10.u64 = end;
    ctx.r11.s64 = job_info.end_at;
  }
  ctx.r3.u64 = kTimer;
  ctx.r5.u64 = end;
  ctx.r4.u64 = rex::memory::load_and_swap<uint64_t>(base + block + job_info.start_at);
  ctx.lr = job_info.lr_report;
  __imp__sub_8254A400(ctx, base);
}

// Both: the native result into a buffer, then the original into guest memory, compared. The control
// (tekken_native_skin_check_control): the original twice instead (the first copied out, the registers set back).
template <bool kFull>
void Check(PPCContext& __restrict ctx, uint8_t* base, const Job& job_info) {
  static const bool control = REXCVAR_GET(tekken_native_skin_check_control);
  static const uint32_t ahead = uint32_t(REXCVAR_GET(tekken_native_skin_prefetch));
  static const uint32_t ahead_out = uint32_t(REXCVAR_GET(tekken_native_skin_prefetch_out));
  const uint32_t job = ctx.r3.u32;
  const int32_t count = int32_t(Load32(base, job + 24));
  const uint32_t out = Load32(base, job + 16);
  const uint32_t bytes = job_info.out_bytes;
  std::vector<uint8_t> mine(count > 0 ? size_t(count) * bytes : 0);
  if (control) {
    const PPCContext saved = ctx;
    rex::ppc::CallGuest(job_info.original, ctx, base);
    for (int32_t j = 0; j < count; ++j)
      std::memcpy(mine.data() + size_t(j) * bytes, base + ((out + bytes * uint32_t(j)) & ~0xFu), bytes);
    ctx = saved;
    rex::platform::FPSCRPlatform::setcsr(ctx.fpscr.csr);
  } else if (count > 0) {
    ctx.fpscr.enableFlushMode();
    static const bool bones = REXCVAR_GET(tekken_native_skin_bones);
    const Prefetch pf{ahead, ahead_out, out, bytes};
    Run<kFull>(base, job, [&](int32_t j) { return mine.data() + size_t(j) * bytes; }, pf, bones);
  }
  rex::ppc::CallGuest(job_info.original, ctx, base);
  const uint64_t n = g_checked.fetch_add(1, std::memory_order_relaxed) + 1;
  if (count > 0) g_records.fetch_add(uint64_t(count), std::memory_order_relaxed);
  for (int32_t j = 0; j < count; ++j) {
    const uint8_t* theirs = base + ((out + bytes * uint32_t(j)) & ~0xFu);
    if (std::memcmp(mine.data() + size_t(j) * bytes, theirs, bytes) != 0) {
      if (g_differ.fetch_add(1, std::memory_order_relaxed) < 8)
        std::fprintf(stderr, "[tekken_native_skin] DIFFERENCE: %s job %08X record %d of %d\n", job_info.name, job, j,
                     count);
    }
  }
  // stderr: rex_stderr.log on the Switch, where the built-in settings turn the log off.
  if (n % 2000 == 0)
    std::fprintf(stderr, "[tekken_native_skin] checked %llu calls (%llu records)%s, %llu records differ; bones: %llu "
                 "jobs, %llu ran the old loop\n",
                 (unsigned long long)n, (unsigned long long)g_records.load(), control ? " [control]" : "",
                 (unsigned long long)g_differ.load(), (unsigned long long)g_bone_jobs.load(),
                 (unsigned long long)g_bone_fallbacks.load());
}

constexpr Job kFullJob = {64, 312, 304, 0x8254878C, 0x82548AC4, 0x82548AE4, __imp__sub_82548758, "sub_82548758"};
constexpr Job kHalfJob = {32, 280, 272, 0x8254822C, 0x82548434, 0x82548450, __imp__sub_825481F8, "sub_825481F8"};

template <bool kFull>
void Dispatch(PPCContext& __restrict ctx, uint8_t* base, const Job& job) {
  static const bool on = REXCVAR_GET(tekken_native_skin);
  static const bool check = REXCVAR_GET(tekken_native_skin_check);
  if (check) {
    Check<kFull>(ctx, base, job);
  } else if (on) {
    Native<kFull>(ctx, base, job);
  } else {
    rex::ppc::CallGuest(job.original, ctx, base);
  }
}

}  // namespace

REX_HOOK_RAW(sub_82548758) {
  tekken6::update::NoteCharacterSkinning();  // tekken6-nx (2026-12-22): fighters on screen, so not in the menus
  Dispatch<true>(ctx, base, kFullJob);
}
REX_HOOK_RAW(sub_825481F8) {
  tekken6::update::NoteCharacterSkinning();
  Dispatch<false>(ctx, base, kHalfJob);
}

// tekken_skin_gpu_census (2026-12-07, tekken_skin_gpu.h). The jobs' output ranges by start address (a new job at the
// same start replaces the old one: the outputs are recycled), and the gathers checked against them.
namespace tekken::skin_gpu {
namespace {
struct JobRange {
  uint32_t end, out_bytes, count, rec;
  bool read;  // a fill read it
};
// Guest virtual address -> physical offset (the renderer's PhysicalOf for the 0xA0000000+ views).
uint32_t Phys(uint32_t va) {
  if (va >= 0xA0000000u) return (va & 0x1FFFFFFFu) + (va >= 0xE0000000u ? 0x1000u : 0u);
  return va;
}
uint64_t g_fills = 0, g_fill_exact = 0, g_fill_inside = 0, g_fill_partial = 0, g_fill_none = 0, g_fill_skin_bytes = 0,
         g_fill_bytes = 0, g_jobs_noted = 0, g_jobs_dropped = 0, g_jobs_dropped_unread = 0, g_fill_endian[4] = {};
std::mutex g_mutex;
std::map<uint32_t, JobRange> g_jobs;
uint64_t g_gathers = 0, g_elements = 0, g_one_job = 0, g_several_jobs = 0, g_uncovered = 0, g_stride_mismatch = 0,
         g_misaligned = 0, g_strides[3] = {};
}  // namespace

bool CensusOn() {
  static const bool on = REXCVAR_GET(tekken_skin_gpu_census);
  return on;
}

void NoteJob(uint32_t out, uint32_t out_bytes, uint32_t count, uint32_t rec) {
  out = Phys(out & ~0xFu);
  const uint32_t end = out + out_bytes * count;
  std::lock_guard<std::mutex> lock(g_mutex);
  // Drop the older ranges this one overlaps (their memory now holds this job's output).
  auto it = g_jobs.lower_bound(out);
  if (it != g_jobs.begin()) {
    auto prev = std::prev(it);
    if (prev->second.end > out) it = prev;
  }
  while (it != g_jobs.end() && it->first < end) {
    ++g_jobs_dropped;
    if (!it->second.read) ++g_jobs_dropped_unread;
    it = g_jobs.erase(it);
  }
  ++g_jobs_noted;
  g_jobs[out] = JobRange{end, out_bytes, count, rec, false};
}

void NoteGather(uint32_t src, uint32_t stride, uint32_t count) {
  if (!count) return;
  const uint32_t first = Phys(src & ~0xFu);
  const uint32_t last_end = first + (count - 1) * stride + 48;
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_gathers;
  g_elements += count;
  g_strides[stride == 64 ? 0 : stride == 32 ? 1 : 2]++;
  if (g_gathers <= 12 || g_gathers % 20000 == 0) {
    auto near = g_jobs.upper_bound(first);
    uint32_t prev_start = 0, prev_end = 0, next_start = 0;
    if (near != g_jobs.end()) next_start = near->first;
    if (near != g_jobs.begin()) { --near; prev_start = near->first; prev_end = near->second.end; }
    std::fprintf(stderr, "[skin_gpu_census] gather src %08X stride %u count %u; job before %08X-%08X, next %08X\n",
                 src, stride, count, prev_start, prev_end, next_start);
  }
  auto it = g_jobs.upper_bound(first);
  if (it == g_jobs.begin()) {
    ++g_uncovered;
  } else {
    --it;
    const JobRange& j = it->second;
    if (j.end <= first) {
      ++g_uncovered;
    } else if (j.out_bytes != stride) {
      ++g_stride_mismatch;
    } else if ((first - it->first) % j.out_bytes != 0) {
      ++g_misaligned;
    } else if (last_end <= j.end) {
      ++g_one_job;
    } else {
      // Spans several jobs: covered only if the following ranges are contiguous up to the end.
      uint32_t reach = j.end;
      auto next = std::next(it);
      while (next != g_jobs.end() && next->first == reach && next->second.out_bytes == stride && reach < last_end) {
        reach = next->second.end;
        ++next;
      }
      if (reach >= last_end) ++g_several_jobs; else ++g_uncovered;
    }
  }
  if (g_gathers % 5000 == 0)
    std::fprintf(stderr, "[skin_gpu_census] %llu gathers (%llu elements; stride 64/32/other %llu/%llu/%llu): one job "
                 "%llu, several jobs %llu, not covered %llu, other stride %llu, misaligned %llu; %zu job ranges\n",
                 (unsigned long long)g_gathers, (unsigned long long)g_elements, (unsigned long long)g_strides[0],
                 (unsigned long long)g_strides[1], (unsigned long long)g_strides[2], (unsigned long long)g_one_job,
                 (unsigned long long)g_several_jobs, (unsigned long long)g_uncovered,
                 (unsigned long long)g_stride_mismatch, (unsigned long long)g_misaligned, g_jobs.size());
}

void NoteFill(uint32_t phys, uint32_t stride, uint32_t count, uint32_t endian) {
  if (!count || phys == UINT32_MAX) return;
  const uint32_t end = phys + (count - 1) * stride + 16;
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_fills;
  g_fill_bytes += uint64_t(count) * stride;
  auto it = g_jobs.upper_bound(phys);
  bool hit = false;
  if (it != g_jobs.begin()) {
    auto j = std::prev(it);
    if (j->second.end > phys) {
      hit = true;
      j->second.read = true;
      g_fill_skin_bytes += uint64_t(count) * stride;
      g_fill_endian[endian & 3]++;
      if (j->first == phys && j->second.out_bytes == stride && j->second.count == count) ++g_fill_exact;
      else if (end <= j->second.end && j->second.out_bytes == stride && (phys - j->first) % stride == 0) ++g_fill_inside;
      else {
        ++g_fill_partial;
        if (g_fill_partial <= 10 || g_fill_partial % 20000 == 0) {
          // The jobs this fill covers, while contiguous.
          uint32_t reach = j->second.end, n = 1;
          for (auto k = std::next(j); k != g_jobs.end() && k->first == reach && reach < end; ++k, ++n)
            reach = k->second.end;
          std::fprintf(stderr, "[skin_gpu_fills] partial: fill %08X stride %u count %u (end %08X); job %08X-%08X "
                       "out %u count %u; contiguous jobs %u reach %08X\n",
                       phys, stride, count, end, j->first, j->second.end, j->second.out_bytes, j->second.count, n,
                       reach);
        }
      }
    }
  }
  if (!hit) {
    if (it != g_jobs.end() && it->first < end) { ++g_fill_partial; it->second.read = true; }
    else ++g_fill_none;
  }
  if (g_fills % 50000 == 0)
    std::fprintf(stderr, "[skin_gpu_fills] %llu fills (%.1f MB, %.1f MB reading job outputs): exact job %llu, inside one "
                 "job %llu, partial %llu, none %llu; endian 0/1/2/3 %llu/%llu/%llu/%llu; jobs %llu, replaced %llu of "
                 "which never read by a fill %llu\n",
                 (unsigned long long)g_fills, g_fill_bytes / 1e6, g_fill_skin_bytes / 1e6,
                 (unsigned long long)g_fill_exact, (unsigned long long)g_fill_inside,
                 (unsigned long long)g_fill_partial, (unsigned long long)g_fill_none,
                 (unsigned long long)g_fill_endian[0], (unsigned long long)g_fill_endian[1],
                 (unsigned long long)g_fill_endian[2], (unsigned long long)g_fill_endian[3],
                 (unsigned long long)g_jobs_noted, (unsigned long long)g_jobs_dropped,
                 (unsigned long long)g_jobs_dropped_unread);
}

// tekken_skin_side (2026-12-07): the side buffer, a ring of host memory the jobs take their output space from, and
// the registry of the ranges it holds (by physical start, the latest job of a range; overlapped older ones dropped).
namespace {
constexpr uint64_t kSideRing = 64ull << 20;
uint8_t* g_side_ring = nullptr;
std::atomic<uint64_t> g_side_head{0};
struct SideEntry {
  uint32_t end, out_bytes, count;
  uint64_t ticket;  // its absolute ring offset (stale once the ring has wrapped past it)
};
std::mutex g_side_mutex;
std::map<uint32_t, SideEntry> g_side;
uint64_t g_side_jobs = 0, g_side_served = 0, g_side_missed = 0, g_side_stale = 0;
}  // namespace

bool SideOn() {
  static const bool on = REXCVAR_GET(tekken_skin_side) != 0;
  return on;
}

uint8_t* SideAlloc(uint32_t bytes, uint64_t& ticket) {
  static uint8_t* const ring = [] {
    void* p = nullptr;
#if defined(_WIN32)
    p = _aligned_malloc(size_t(kSideRing), 64);
#else
    p = std::aligned_alloc(64, size_t(kSideRing));
#endif
    return static_cast<uint8_t*>(p);
  }();
  g_side_ring = ring;
  if (!ring || bytes == 0 || bytes > kSideRing / 8) return nullptr;
  const uint64_t size = (uint64_t(bytes) + 63) & ~uint64_t(63);
  for (;;) {
    uint64_t head = g_side_head.load(std::memory_order_relaxed);
    uint64_t start = head;
    if (start % kSideRing + size > kSideRing) start += kSideRing - start % kSideRing;  // no wrap inside a job
    if (g_side_head.compare_exchange_weak(head, start + size, std::memory_order_relaxed)) {
      ticket = start;
      return ring + start % kSideRing;
    }
  }
}

void SideRegister(uint32_t out_va, uint32_t out_bytes, uint32_t count, uint64_t ticket) {
  const uint32_t start = Phys(out_va), end = start + out_bytes * count;
  std::lock_guard<std::mutex> lock(g_side_mutex);
  auto it = g_side.lower_bound(start);
  if (it != g_side.begin()) {
    auto prev = std::prev(it);
    if (prev->second.end > start) it = prev;
  }
  while (it != g_side.end() && it->first < end) it = g_side.erase(it);
  g_side[start] = SideEntry{end, out_bytes, count, ticket};
  ++g_side_jobs;
}

const uint8_t* SideLookup(uint32_t phys, uint32_t stride, uint32_t count) {
  if (phys == UINT32_MAX) return nullptr;
  std::lock_guard<std::mutex> lock(g_side_mutex);
  const auto it = g_side.find(phys);
  const uint8_t* result = nullptr;
  if (it == g_side.end() || it->second.out_bytes != stride || it->second.count != count) {
    ++g_side_missed;
  } else if (g_side_head.load(std::memory_order_relaxed) - it->second.ticket >
             kSideRing - uint64_t(stride) * count) {
    ++g_side_stale;
  } else {
    ++g_side_served;
    result = g_side_ring + it->second.ticket % kSideRing;
  }
  const uint64_t n = g_side_served + g_side_missed + g_side_stale;
  if (n % 100000 == 0)
    std::fprintf(stderr, "[skin_side] %llu jobs registered; fills looked up %llu: served %llu, not a job %llu, "
                 "stale %llu\n",
                 (unsigned long long)g_side_jobs, (unsigned long long)n, (unsigned long long)g_side_served,
                 (unsigned long long)g_side_missed, (unsigned long long)g_side_stale);
  return result;
}

// tekken_skin_side = 4: the GPU jobs' registry (by physical start, the latest job of a range) and the pending queue.
namespace {
struct GpuEntry {
  uint32_t end, out_bytes, count;
  uint64_t id, out;  // out: UINT64_MAX until dispatched
};
std::mutex g_gpu_mutex;
std::map<uint32_t, GpuEntry> g_gpu;
std::vector<GpuJob> g_gpu_pending;
uint64_t g_gpu_next_id = 1, g_gpu_lookups = 0, g_gpu_hits = 0, g_gpu_undispatched = 0;
const uint8_t* g_guest_base = nullptr;
}  // namespace

bool GpuOn() {
  static const bool on = REXCVAR_GET(tekken_skin_side) == 4;
  return on;
}

const uint8_t* GpuGuest(uint32_t va) { return g_guest_base + va; }

const uint8_t* GpuSide(uint64_t ticket, uint32_t bytes) {
  if (g_side_head.load(std::memory_order_relaxed) - ticket > kSideRing - bytes) return nullptr;
  return g_side_ring + ticket % kSideRing;
}

void GpuRegister(const uint8_t* base, uint32_t out_va, uint32_t out_bytes, uint32_t count, bool full,
                 uint32_t first_raw, uint32_t rec_va, uint64_t bone_ticket, uint32_t bone_bytes) {
  g_guest_base = base;
  const uint32_t start = Phys(out_va), end = start + out_bytes * count;
  std::lock_guard<std::mutex> lock(g_gpu_mutex);
  auto it = g_gpu.lower_bound(start);
  if (it != g_gpu.begin()) {
    auto prev = std::prev(it);
    if (prev->second.end > start) it = prev;
  }
  while (it != g_gpu.end() && it->first < end) it = g_gpu.erase(it);
  const uint64_t id = g_gpu_next_id++;
  g_gpu[start] = GpuEntry{end, out_bytes, count, id, UINT64_MAX};
  g_gpu_pending.push_back(GpuJob{id, bone_ticket, start, out_bytes, count, full ? 1u : 0u, first_raw, rec_va,
                                 bone_bytes});
}

void GpuForget(uint32_t out_va, uint32_t bytes) {
  const uint32_t start = Phys(out_va), end = start + bytes;
  std::lock_guard<std::mutex> lock(g_gpu_mutex);
  auto it = g_gpu.lower_bound(start);
  if (it != g_gpu.begin()) {
    auto prev = std::prev(it);
    if (prev->second.end > start) it = prev;
  }
  while (it != g_gpu.end() && it->first < end) it = g_gpu.erase(it);
}

bool GpuTakePending(std::vector<GpuJob>& out) {
  out.clear();
  std::lock_guard<std::mutex> lock(g_gpu_mutex);
  if (g_gpu_pending.empty()) return false;
  out.swap(g_gpu_pending);
  return true;
}

void GpuSetOutput(uint32_t phys, uint64_t id, uint64_t out) {
  std::lock_guard<std::mutex> lock(g_gpu_mutex);
  const auto it = g_gpu.find(phys);
  if (it != g_gpu.end() && it->second.id == id) it->second.out = out;
}

bool GpuLookup(uint32_t phys, uint32_t stride, uint32_t count, uint64_t& out) {
  if (phys == UINT32_MAX) return false;
  std::lock_guard<std::mutex> lock(g_gpu_mutex);
  ++g_gpu_lookups;
  const auto it = g_gpu.find(phys);
  bool hit = false;
  if (it != g_gpu.end() && it->second.out_bytes == stride && it->second.count == count) {
    if (it->second.out == UINT64_MAX) {
      ++g_gpu_undispatched;
    } else {
      out = it->second.out;
      hit = true;
      ++g_gpu_hits;
    }
  }
  if (g_gpu_lookups % 200000 == 0)
    std::fprintf(stderr, "[skin_gpu] lookups %llu: GPU stream bound %llu, registered but not dispatched %llu\n",
                 (unsigned long long)g_gpu_lookups, (unsigned long long)g_gpu_hits,
                 (unsigned long long)g_gpu_undispatched);
  return hit;
}

// tekken6-nx (2026-12-12, tekken_skin_side 5): the zero-copy ring (tekken_skin_gpu.h). Positions are absolute byte
// counts (ticket % size is the place in the buffer). A job's place never wraps. Every rule below runs under g_ring_mutex:
// - A worker takes [start, end) only if end - size <= the oldest place any unfinished frame slot bound: the bytes it
//   overwrites, [start - size, end - size), then lie below every place the GPU may still read.
// - The render thread binds a registered job only while its bytes are intact (head - ticket <= size - bytes) and in
//   the same locked step lowers its slot's mark to that place, so no worker can take it until the slot is done.
// - A job is registered only after its bytes are written, and a later job (or a job that wrote guest memory only)
//   over the same range removes it: a lookup finds only the latest, complete output.
namespace {
constexpr uint32_t kRingSlots = 4;  // at least the renderer's frames in flight (2)
std::mutex g_ring_mutex;
uint8_t* g_ring = nullptr;
uint64_t g_ring_size = 0, g_ring_head = 0;
uint64_t g_ring_mark[kRingSlots] = {UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX};
struct RingEntry {
  uint32_t end, out_bytes, count;
  uint64_t ticket;
};
std::map<uint32_t, RingEntry> g_ring_jobs;
// The 10 s line's counters (under g_ring_mutex).
uint64_t g_ring_binds = 0, g_ring_bound_bytes = 0, g_ring_written = 0, g_ring_jobs_put = 0, g_ring_no_buffer = 0,
         g_ring_too_big = 0, g_ring_busy = 0, g_ring_stale = 0, g_ring_not_job = 0, g_ring_endian = 0,
         g_ring_missing = 0;

void RingDropOverlapsLocked(uint32_t start, uint32_t end) {
  auto it = g_ring_jobs.lower_bound(start);
  if (it != g_ring_jobs.begin()) {
    auto prev = std::prev(it);
    if (prev->second.end > start) it = prev;
  }
  while (it != g_ring_jobs.end() && it->first < end) it = g_ring_jobs.erase(it);
}
}  // namespace

bool RingOn() {
  static const bool on = REXCVAR_GET(tekken_skin_side) == 5;
  return on;
}

void RingAttach(uint8_t* mapped, uint64_t bytes) {
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  g_ring = mapped;
  g_ring_size = bytes;
}

uint8_t* RingAlloc(uint32_t bytes, uint64_t& ticket) {
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  if (!g_ring) {
    ++g_ring_no_buffer;
    return nullptr;
  }
  const uint64_t size = (uint64_t(bytes) + 255) & ~uint64_t(255);  // 256: any backend's vertex buffer offset rule
  if (bytes == 0 || size > g_ring_size / 8) {
    ++g_ring_too_big;
    return nullptr;
  }
  uint64_t start = g_ring_head;
  if (start % g_ring_size + size > g_ring_size) start += g_ring_size - start % g_ring_size;  // no wrap inside a job
  const uint64_t end = start + size;
  uint64_t oldest = UINT64_MAX;
  for (const uint64_t mark : g_ring_mark) oldest = std::min(oldest, mark);
  if (oldest != UINT64_MAX && end > oldest + g_ring_size) {
    ++g_ring_busy;  // the GPU may still read what this would overwrite
    return nullptr;
  }
  g_ring_head = end;
  ticket = start;
  g_ring_written += bytes;
  return g_ring + start % g_ring_size;
}

void RingRegister(uint32_t out_va, uint32_t out_bytes, uint32_t count, uint64_t ticket) {
  const uint32_t start = Phys(out_va), end = start + out_bytes * count;
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  RingDropOverlapsLocked(start, end);
  g_ring_jobs[start] = RingEntry{end, out_bytes, count, ticket};
  ++g_ring_jobs_put;
}

void RingForget(uint32_t out_va, uint32_t bytes) {
  const uint32_t start = Phys(out_va);
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  RingDropOverlapsLocked(start, start + bytes);
}

bool RingLookup(uint32_t phys, uint32_t stride, uint32_t count, uint32_t slot, uint64_t& offset) {
  if (phys == UINT32_MAX || slot >= kRingSlots) return false;
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  const auto it = g_ring_jobs.find(phys);
  if (it == g_ring_jobs.end() || it->second.out_bytes != stride || it->second.count != count) {
    ++g_ring_not_job;
    return false;
  }
  const uint64_t bytes = uint64_t(stride) * count;
  if (g_ring_head - it->second.ticket > g_ring_size - bytes) {
    ++g_ring_stale;  // its place has been taken again since: guest memory still holds the output
    g_ring_jobs.erase(it);
    return false;
  }
  g_ring_mark[slot] = std::min(g_ring_mark[slot], it->second.ticket);
  ++g_ring_binds;
  g_ring_bound_bytes += bytes;
  offset = it->second.ticket % g_ring_size;
  return true;
}

void RingRefused(int why) {
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  ++(why == 0 ? g_ring_endian : g_ring_missing);
}

void RingSlotDone(uint32_t slot) {
  if (slot >= kRingSlots) return;
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  g_ring_mark[slot] = UINT64_MAX;
}

std::string RingReport() {
  if (!RingOn()) return {};
  std::lock_guard<std::mutex> lock(g_ring_mutex);
  char line[768];
  std::snprintf(line, sizeof(line),
                "skinning zero copy (tekken_skin_side 5): %llu stream binds from the ring (%.1f MB not converted), "
                "%llu jobs put in it (%.1f MB written by the workers), ring %.0f MB; fallbacks to guest memory: "
                "workers %llu no ring yet, %llu too big, %llu no room (GPU still reading); binds %llu place reused, "
                "%llu not 8in32, %llu no buffer; raw streams that are no job %llu",
                (unsigned long long)g_ring_binds, double(g_ring_bound_bytes) / 1048576.0,
                (unsigned long long)g_ring_jobs_put, double(g_ring_written) / 1048576.0,
                double(g_ring_size) / 1048576.0, (unsigned long long)g_ring_no_buffer,
                (unsigned long long)g_ring_too_big, (unsigned long long)g_ring_busy, (unsigned long long)g_ring_stale,
                (unsigned long long)g_ring_endian, (unsigned long long)g_ring_missing,
                (unsigned long long)g_ring_not_job);
  g_ring_binds = g_ring_bound_bytes = g_ring_written = g_ring_jobs_put = g_ring_no_buffer = g_ring_too_big = 0;
  g_ring_busy = g_ring_stale = g_ring_not_job = g_ring_endian = g_ring_missing = 0;
  return line;
}

}  // namespace tekken::skin_gpu

namespace {
// 2026-12-07 (bones optimisation): the bone indices a mesh's records name, found once per mesh and thread (the records
// are static: docs/gpu-offload-candidates.md), so a job no longer reads its records to find its bones. Kept by
// (address, count, kind), checked against the first record's first 8 bytes.
struct MeshBones {
  uint64_t sample = 0;
  uint32_t lo = 0, hi = 0;          // the lowest and highest raw index named
  std::vector<uint32_t> raw;        // each named index once
};

template <bool kFull>
const MeshBones& MeshBonesOf(const uint8_t* base, uint32_t rec, int32_t count) {
  constexpr uint32_t kRecord = kFull ? 96 : 64, kIndex = kFull ? 64 : 32;
  thread_local std::unordered_map<uint64_t, MeshBones> meshes;
  uint64_t sample;
  std::memcpy(&sample, base + rec, 8);
  const uint64_t key = (uint64_t(rec) << 32) ^ (uint64_t(uint32_t(count)) << 1) ^ (kFull ? 1u : 0u);
  MeshBones& m = meshes[key];
  if (!m.raw.empty() && m.sample == sample) return m;
  m.sample = sample;
  m.raw.clear();
  m.lo = UINT32_MAX;
  m.hi = 0;
  for (int32_t j = 0; j < count; ++j)
    for (uint32_t k = 0; k < 4; ++k) {
      const uint32_t raw = Load32(base, rec + uint32_t(j) * kRecord + kIndex + 4 * k);
      if (std::find(m.raw.begin(), m.raw.end(), raw) == m.raw.end()) m.raw.push_back(raw);
      m.lo = std::min(m.lo, raw);
      m.hi = std::max(m.hi, raw);
    }
  return m;
}

template <bool kFull>
bool GpuJobRegistered(const uint8_t* base, uint32_t job, uint32_t out, uint32_t out_bytes, int32_t count) {
  const uint32_t first_raw = Load32(base, job + 12) >> 16;
  const uint32_t first = first_raw << 6;
  const uint32_t table_a = Load32(base, job + 8) - first, table_b = Load32(base, job + 4) - first;
  const uint32_t rec = Load32(base, job + 20);
  g_bone_jobs.fetch_add(1, std::memory_order_relaxed);
  const MeshBones& m = MeshBonesOf<kFull>(base, rec, count);
  // The CPU table's slots (index - first) up to the highest: the shader reads slot (index - first) * 128.
  if (m.raw.empty() || m.lo < first_raw || m.hi - first_raw >= kBoneSlots) {
    tekken::skin_gpu::GpuForget(out & ~0xFu, uint32_t(count) * out_bytes);
    return false;
  }
  const uint32_t bytes = (m.hi - first_raw + 1) * uint32_t(sizeof(Bone));
  uint64_t ticket = 0;
  uint8_t* dst = tekken::skin_gpu::SideAlloc(bytes, ticket);
  if (!dst) {
    tekken::skin_gpu::GpuForget(out & ~0xFu, uint32_t(count) * out_bytes);
    return false;
  }
  // As PrepareBones, for the named bones only (the other slots stay unset: no record names them).
  Bone* table = reinterpret_cast<Bone*>(dst);
  for (const uint32_t raw : m.raw) {
    const uint32_t index = raw << 6;
    const uint32_t a = index + table_a, b = index + table_b;
    Bone& o = table[raw - first_raw];
    for (int r = 0; r < 3; ++r) StoreHost(o.a[r], Load(base, a + 16 * r));
    for (int r = 0; r < 4; ++r) StoreHost(o.b[r], Load(base, b + 16 * r));
  }
  tekken::skin_gpu::GpuRegister(base, out & ~0xFu, out_bytes, uint32_t(count), kFull, first_raw, rec, ticket, bytes);
  return true;
}
}  // namespace
