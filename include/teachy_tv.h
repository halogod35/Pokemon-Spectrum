#ifndef GUARD_TEACHY_TV_H
#define GUARD_TEACHY_TV_H

#include "main.h" // MainCallback

// PS-107 round 2: pokefirered's Teachy TV (src/teachy_tv.c), the key item the Viridian City old man gives.

enum TeachyTvScript
{
    TTVSCR_BATTLE,
    TTVSCR_STATUS,
    TTVSCR_MATCHUPS,
    TTVSCR_CATCHING,
    TTVSCR_TMS,       // pokefirered shows these two only with the TM CASE, which this game does not have
    TTVSCR_REGISTER,
};

void InitTeachyTvController(u8 mode, MainCallback cb);
void CB2_ReturnToTeachyTV(void);
void SetTeachyTvControllerModeToResume(void);

#endif // GUARD_TEACHY_TV_H
