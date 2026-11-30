#ifndef GUARD_KANTO_SPECIALS_H
#define GUARD_KANTO_SPECIALS_H

// PS-100: specials and hooks of the Kanto story import (src/kanto_specials.c). The script specials themselves
// are registered in data/specials.inc; only the engine hooks need a prototype.

void Kanto_UpdateStepCounters(void);
void KantoElevator_GetFloorSelectPos(s16 *scroll, s16 *row); // PS-105: field_specials.c, the Silph Co. floor list opens on the current floor

#endif // GUARD_KANTO_SPECIALS_H
