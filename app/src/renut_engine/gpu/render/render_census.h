// tekken6-nx: the render census's interface as the CPU natives use it (tekken_skin_native.cpp,
// tekken_particle_native.cpp). tekken6-nx's census (tekken_render_census, a diagnostic, off) lives in its draw.cpp; this
// tree does not carry it, so the natives' notes compile to nothing.
#pragma once

#include <cstdint>

namespace renut::gpu::render_census {

inline bool Enabled() { return false; }
inline void NoteParticlePool(const uint8_t *, bool) {}
inline void NoteSkinOutput(const uint8_t *, uint32_t) {}

}  // namespace renut::gpu::render_census
