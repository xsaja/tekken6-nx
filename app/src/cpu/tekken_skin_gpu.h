// tekken6-nx (2026-12-07): bookkeeping for moving the character skinning to the GPU (docs/gpu-offload-candidates.md).
// Phase 1, a PC census that changes nothing: the skinning jobs (tekken_skin_native.cpp) note their output ranges, and
// the main thread's gather (hot/banjo_hand_natives.h, n_82533C00) checks that the elements it reads are exactly the
// outputs of jobs of the same frame. If they always are, the GPU can build the gathered vertex buffer by itself.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tekken::skin_gpu {

bool CensusOn();
// A job wrote `count` elements of `out_bytes` from guest address `out`, from the records at `rec`.
void NoteJob(uint32_t out, uint32_t out_bytes, uint32_t count, uint32_t rec);
// The gather read `count` elements `stride` bytes apart from `src`.
void NoteGather(uint32_t src, uint32_t stride, uint32_t count);
// The renderer converted `count` vertices `stride` bytes apart from physical offset `phys` (a queued stream fill).
void NoteFill(uint32_t phys, uint32_t stride, uint32_t count, uint32_t endian);

// tekken_skin_side (phase 2): the jobs' output in host order in a side buffer, and the renderer's lookup of it.
bool SideOn();
uint8_t* SideAlloc(uint32_t bytes, uint64_t& ticket);  // nullptr: no room, write guest memory as usual
void SideRegister(uint32_t out_va, uint32_t out_bytes, uint32_t count, uint64_t ticket);
// The job output a fill of `count` vertices `stride` apart at physical `phys` reads exactly, in host order; or nullptr.
const uint8_t* SideLookup(uint32_t phys, uint32_t stride, uint32_t count);

// tekken_skin_side = 4 (phase 3): the jobs run on the GPU (renderer: shaders/host/skin_cs.hlsl, draw.cpp
// DispatchSkinLocked). The worker registers the job with a snapshot of its bones; the render thread takes the pending
// jobs, dispatches them and publishes each output's place; BindStreams looks it up.
struct GpuJob {
  uint64_t id, bone_ticket;
  uint32_t phys, out_bytes, count, full, first_raw, rec_va, bone_bytes;
};
bool GpuOn();
void GpuRegister(const uint8_t* base, uint32_t out_va, uint32_t out_bytes, uint32_t count, bool full,
                 uint32_t first_raw, uint32_t rec_va, uint64_t bone_ticket, uint32_t bone_bytes);
void GpuForget(uint32_t out_va, uint32_t bytes);  // a range the CPU wrote after all
bool GpuTakePending(std::vector<GpuJob>& out);  // swaps the pending jobs in; false when there are none
const uint8_t* GpuGuest(uint32_t va);  // guest memory as the jobs see it
const uint8_t* GpuSide(uint64_t ticket, uint32_t bytes);  // a ticket's bytes in the side ring, or nullptr (stale)
void GpuSetOutput(uint32_t phys, uint64_t id, uint64_t out);
bool GpuLookup(uint32_t phys, uint32_t stride, uint32_t count, uint64_t& out);

// tekken6-nx (2026-12-12, tekken_skin_side 5): zero copy. The renderer owns a GPU-visible, persistently mapped ring
// (draw.cpp, VideoState::skin_ring). After a job has written its guest output as in mode 0, the worker copies that
// output in host order into the ring and registers it; BindStreams binds the ring at the job's place for a raw 8in32
// stream that reads exactly that job's output, so the render thread neither reads nor swaps those vertices.
// Correctness: guest memory is still written, so any refusal (no ring yet, no room, a ring place already reused,
// any stream that is not an exact match) falls back to the normal conversion of up-to-date guest memory.
// Lifetime: the renderer reports the oldest ring place each frame slot bound (RingLookup) and when the slot's fence
// has been waited (RingSlotDone); a worker never takes ring space that an unfinished slot may still read.
// One mutex covers the ring head, the registry and the slots' marks, so allocation, binding and release are ordered.
bool RingOn();
void RingAttach(uint8_t* mapped, uint64_t bytes);  // render thread, once the buffer exists
uint8_t* RingAlloc(uint32_t bytes, uint64_t& ticket);  // worker; nullptr: no ring / no room (counted)
void RingRegister(uint32_t out_va, uint32_t out_bytes, uint32_t count, uint64_t ticket);
void RingForget(uint32_t out_va, uint32_t bytes);  // the job's range is in guest memory only now
// Render thread: the ring offset of the job a raw stream of `count` vertices `stride` apart at physical `phys` reads
// exactly, if its bytes are still in the ring; marks it in use by frame slot `slot`.
bool RingLookup(uint32_t phys, uint32_t stride, uint32_t count, uint32_t slot, uint64_t& offset);
void RingRefused(int why);  // render thread: 0 the stream's byte order is not 8in32, 1 the ring buffer is missing
void RingSlotDone(uint32_t slot);  // the slot's fence has been waited: nothing it bound is read any more
std::string RingReport();  // the 10 s line (empty when mode 5 is off); resets the counters

}  // namespace tekken::skin_gpu
