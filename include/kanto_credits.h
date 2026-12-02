#ifndef GUARD_KANTO_CREDITS_H
#define GUARD_KANTO_CREDITS_H

// PS-115: FireRed's credits (pokefirered's src/credits.c and its post-Hall-of-Fame scene), src/kanto_credits.c

// Kanto's RegionInfo.startCredits: after the Hall of Fame screen, warp to Indigo Plateau for FireRed's scene
// (KantoIndigoPlateau_Exterior_EventScript_Credits), which ends with the special KantoDoCredits
void KantoCredits_SetWarpsToRollCredits(void);

// script special (pokefirered's DoCredits): roll FireRed's credits; they end with a soft reset
void KantoDoCredits(void);

#endif // GUARD_KANTO_CREDITS_H
