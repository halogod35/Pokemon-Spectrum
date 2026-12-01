#ifndef GUARD_POKEDEX_H
#define GUARD_POKEDEX_H

extern u8 gUnusedPokedexU8;
extern void (*gPokedexVBlankCB)(void);

enum
{
    DEX_MODE_HOENN,
    DEX_MODE_NATIONAL,
    DEX_MODE_KANTO, // PS-109: the KANTO regional Pokédex of a game started in Kanto (pokedex.mode is a u8: no layout change)
};

enum
{
    FLAG_GET_SEEN,
    FLAG_GET_CAUGHT,
    FLAG_SET_SEEN,
    FLAG_SET_CAUGHT
};

// PS-109: a regional Pokédex. The player has the one of the START region (RegionInfo.regionalDex of
// gSaveBlock2Ptr->startRegion) until the National Pokédex is enabled; it is also what the summary screen numbers,
// the trade gate, the trainer card and the save boxes count. Hoenn: gRegionalDex_Hoenn (Emerald's), Kanto:
// gRegionalDex_Kanto (FRLG's: national numbers 1..KANTO_DEX_COUNT).
struct RegionalDexInfo
{
    u8 mode;                                    // DEX_MODE_* shown (and saved in pokedex.mode) while this dex is selected
    u8 seenOwnLabelAnim;                        // the label sprite next to its SEEN / OWN counts once the National Pokédex is on (pokedex.c)
    u16 count;                                  // regional numbers 1..count
    u16 completeCount;                          // HasAllRegionalMons: regional numbers 1..completeCount owned (Hoenn: no Jirachi / Deoxys, Kanto: no Mew)
    u16 (*toNational)(u16 regionalNum);         // regional number -> national number
    u16 (*fromNational)(u16 nationalNum);       // national number -> regional number, above count when the species is not in this dex
    u16 (*speciesToRegional)(u16 species);      // species -> regional number, above count when not in this dex
    const u8 *modeTitle;                        // the search screen's MODE option ("HOENN DEX")
    const u8 *modeDescription;
};

struct PokedexEntry
{
    /*0x00*/ u8 categoryName[12];
    /*0x0C*/ u16 height; //in decimeters
    /*0x0E*/ u16 weight; //in hectograms
    /*0x10*/ const u8 *description;
    /*0x14*/ u16 unused;
    /*0x16*/ u16 pokemonScale;
    /*0x18*/ u16 pokemonOffset;
    /*0x1A*/ u16 trainerScale;
    /*0x1C*/ u16 trainerOffset;
};  /*size = 0x20*/

void ResetPokedex(void);
u16 GetPokedexHeightWeight(u16 dexNum, u8 data);
u16 GetNationalPokedexCount(u8 caseID);
u16 GetHoennPokedexCount(u8 caseID);
u16 GetKantoPokedexCount(u8 caseID); // PS-100: used by KantoGetPokedexCount (src/kanto_specials.c)
u8 DisplayCaughtMonDexPage(u16 dexNum, u32 otId, u32 personality);
s8 GetSetPokedexFlag(u16 nationalDexNo, u8 caseID);
u16 CreateMonSpriteFromNationalDexNumber(u16 nationalNum, s16 x, s16 y, u16 paletteSlot);
bool16 HasAllHoennMons(void);
bool8 HasAllKantoMons(void); // PS-105: the Kanto diploma (pokedex.c had it undeclared and unused; KantoHasAllKantoMons wraps it as u16)
void ResetPokedexScrollPositions(void);
bool16 HasAllMons(void);
void CB2_OpenPokedex(void);

// PS-109: the player's regional Pokédex (see struct RegionalDexInfo)
extern const struct RegionalDexInfo gRegionalDex_Hoenn;
extern const struct RegionalDexInfo gRegionalDex_Kanto;
const struct RegionalDexInfo *GetRegionalDex(void);
u8 GetRegionalDexMode(void);
u16 RegionalToNationalOrder(u16 regionalNum);
u16 NationalToRegionalOrder(u16 nationalNum);
u16 GetRegionalPokedexCount(u8 caseID);
bool16 HasAllRegionalMons(void);

#endif // GUARD_POKEDEX_H
