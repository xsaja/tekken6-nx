// tekken6-nx (2026-12-25): one store card marked by our hand natives (tekken_skin_native.cpp,
// tekken_particle_native.cpp), as the generated code's REX_CARD does it.
//
// They wrote the card alone (base[ea >> 12] = 0). Since the ultimate base (port 655) Renut's checks on the Switch read
// a byte for each 64 cards first (renut_card_groups, rex/system/xmemory.h): a card zeroed without its group reads as
// "nothing written", and the zeroed card also hides the page from the next marking store, which zeroes the group only
// when it finds the card set. The renderer then kept drawing its old copy of the vertices (pieces of the characters
// left behind). Never seen on the PC, where the groups do not exist.
#pragma once

#include <cstdint>

#include <rex/system/xmemory.h>

namespace tekken {

[[gnu::always_inline]] inline void MarkCard(uint8_t* base, uint32_t ea) {
  volatile uint8_t* const card = base + (ea >> 12);
  if (__builtin_expect(*card != 0, 0)) {
    *card = 0;
#if REX_PLATFORM_SWITCH
    rex::memory::MarkCardGroupsAfterCards(ea >> 12, ea >> 12);  // behind its store barrier
#endif
  }
}

}  // namespace tekken
