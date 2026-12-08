#ifndef GUARD_REGION_H
#define GUARD_REGION_H

#include "constants/regions.h"

// PS-071: region table. One entry per region (Hoenn plus the user's own regions). Everything a
// region needs that is not plain map data lives here: name, map section range, region map
// graphics and layout, Fly spots, PokéNav map availability, badge flags, popup theme.
// See docs/regions.md for the "add a region" checklist.

struct RegionalDexInfo; // PS-109: pokedex.h

#define REGION_MAP_WIDTH  28 // cells of the region map that the cursor can visit
#define REGION_MAP_HEIGHT 15

struct RegionFlySpot
{
    mapsec_t mapSecId;    // map section the Fly icon sits on (its gRegionMapEntries position)
    u16 healLocation;     // HEAL_LOCATION_* the player lands on
    u16 visitedFlag;      // FLAG_* that unlocks it (and marks the region as visited)
};

// PS-106 round 2: a region's own battle music (Kanto: pokefirered's GetBattleBGM, the victory themes of HandleEndTurn_BattleWon and
// the wild victory theme, PlayTrainerEncounterMusic). Used for every non-link, non-Frontier / Trainer Hill / e-Reader / secret base
// battle in that region; a NULL RegionInfo.battleMusic keeps Emerald's choice.
struct RegionClassBattleMusic
{
    u8 trainerClass;
    u16 battle;
    u16 victory;
};

struct RegionBattleMusic
{
    u16 wildBattle;
    u16 wildVictory;
    u16 trainerBattle;                              // any class without a classMusic entry
    u16 trainerVictory;
    const struct RegionClassBattleMusic *classMusic; // classes with their own battle / victory theme (gym leaders, ...)
    u8 classMusicCount;
    const u16 *encounterMusic;                      // TRAINER_ENCOUNTER_MUSIC_COUNT songs, by a trainer's encounter music id
};

// PS-114: a region's haunted maps (pokefirered's CheckSilphScopeInPokemonTower): without the unveiling item in the bag every wild
// battle there is a ghost battle (an unidentifiable GHOST that cannot be fought or caught; the player can only flee)
struct RegionGhostMaps
{
    const u16 *maps;  // MAP_* ids (group << 8 | num)
    u8 mapCount;
    u16 unveilItem;   // ITEM_* that identifies the ghosts (Kanto: the SILPH SCOPE)
};

struct RegionInfo
{
    const u8 *name;                                // Fly map, wall map, trainer card, met location. Up to 10 characters fit the Fly window.
    mapsec_t mapSecStart;                          // inclusive map section id range of the region
    mapsec_t mapSecEnd;
    metloc_u8_t metLocation;                       // u8 stored in Pokémon/TV data for maps of this region (0: the map section itself)
    const mapsec_t (*mapLayout)[REGION_MAP_WIDTH]; // REGION_MAP_HEIGHT rows: the map section under each region map cell
    const u32 *mapTilesLZ;                         // region map background: 8bpp tiles (LZ), 64x64 byte tilemap (LZ), 3 palettes
    const u32 *mapTilemapLZ;
    const u16 *mapPalette;
    const struct RegionFlySpot *flySpots;          // NULL for Hoenn: region_map.c keeps the original Hoenn tables
    u8 flySpotCount;
    bool8 hasPokenavMap;                           // FALSE: the PokéNav map shows another visited region that has one
    const u32 *pokenavMapHeaderGfx;               // PS-098: PokéNav left header sheet ("<REGION> MAP" / "FULL VIEW" / "ZOOM VIEW", LZ 4bpp, like gPokenavLeftHeaderHoennMap_Gfx)
    u8 popupTheme;                                 // MAPPOPUP_THEME_* used by map name popups in this region
    u16 firstBadgeFlag;                            // REGION_BADGE_COUNT consecutive flags
    u8 objectPaletteSet;                           // PS-100: OBJ_PAL_SET_* the region's NPC sprites were drawn for (event_object_movement.c loads it into the NPC palette slots on map load)
    const u8 *(*getRivalName)(void);               // PS-100/PS-104: the name {RIVAL} expands to in this region's text (Kanto: the saved rival name, Kanto_GetRivalName); NULL: Emerald's rule (May / Brendan by player gender)
    const u8 *bedroomPcOffScript;                  // PS-100: the script the bedroom PC runs when it is turned off in this region; NULL: Hoenn's Littleroot scripts
    // PS-104: NEW GAME. A region with a startNewGameIntro is offered by the main menu's region chooser; the choice is saved as
    // gSaveBlock2Ptr->startRegion. NewGameInitData() warps to the start region's newGameMap and runs EVERY region's newGameScript
    // (the default flags / vars a region expects, so a player who sails to another region later finds it in its new-game state).
    const u8 *newGameDescription;                  // second line of the chooser entry ("LITTLEROOT TOWN, PROF. BIRCH")
    void (*startNewGameIntro)(u8 mainMenuTaskId);  // starts the professor's speech from the main menu task (main_menu.c owns that task); NULL: the region cannot be started in
    const u8 *newGameScript;                       // run with RunScriptImmediately on every new game, whatever the start region; NULL: none
    void (*newGameFieldCallback)(void);            // gFieldCallback for the first map (Hoenn: the moving truck); NULL: FieldCB_WarpExitFadeFromBlack
    u16 newGameMap;                                // MAP_* the player appears on when this is the start region ...
    s16 newGameX;                                  // ... and where (-1, -1: the map's default position, like Hoenn's truck)
    s16 newGameY;
    bool8 newGameStartsClock;                      // PS-105: TRUE: a new game started here sets the game clock to the computer's time (Kanto: FRLG has no clock and no wall clock scene); FALSE: the region's own story sets it (Hoenn: the bedroom wall clock)
    const struct RegionalDexInfo *regionalDex;      // PS-109: the regional Pokédex of a game STARTED here (until the National Pokédex): Hoenn gRegionalDex_Hoenn, Kanto gRegionalDex_Kanto (pokedex.h); NULL: Hoenn's
    const struct RegionBattleMusic *battleMusic;   // PS-106 round 2: this region's battle / victory / trainer encounter music; NULL: Emerald's (Hoenn)
    const struct RegionGhostMaps *ghostMaps;       // PS-114: haunted maps and the item that unveils their ghosts; NULL: none (Hoenn)
    void (*startCredits)(void);                    // PS-115: what follows this region's Hall of Fame screen (the region the Hall of Fame happened in: Kanto, FireRed's post-Hall-of-Fame scene and credits, KantoCredits_SetWarpsToRollCredits); NULL: Emerald's credits (CB2_StartCreditsSequence)
};

// PS-100: NPC object palette sets (slots PALSLOT_NPC_1..4 and their reflections), see InitObjectEventPalettes()
#define OBJ_PAL_SET_HOENN 0 // Emerald's gObjectEventPal_Npc1..4
#define OBJ_PAL_SET_KANTO 1 // pokefirered's npc_blue / pink / green / white (copied by tools/kanto_import --events)

const struct RegionInfo *GetRegionInfo(u8 region);
u8 GetRegionOfMapSec(mapsec_t mapSecId);
u8 GetRegionOfMap(u8 mapGroup, u8 mapNum);
u8 GetCurrentRegion(void);
u8 GetRegionBadgeCount(u8 region);
bool8 IsRegionBadgeSet(u8 region, u8 badge);
bool8 IsRegionVisited(u8 region);
u8 GetVisitedRegionCount(void);
u8 GetNextVisitedRegion(u8 region, s8 direction);
u8 GetRegionForPokenavMap(u8 region);
const struct RegionFlySpot *GetRegionFlySpot(u8 region, mapsec_t mapSecId);
bool8 MapSecHasName(mapsec_t mapSecId);

// PS-106 round 2: the current region's battle music (struct RegionBattleMusic); 0: the caller keeps Emerald's choice
u16 GetRegionBattleMusic(bool8 victory);
u16 GetRegionTrainerEncounterMusic(u8 encounterMusicId);

// PS-114: ghost battles (struct RegionGhostMaps)
bool8 IsHauntedMapWithoutUnveilItem(u8 mapGroup, u8 mapNum);
bool8 PlayerHasGhostUnveilItem(u8 region);

// Met locations (u8 in Pokémon and TV data)
metloc_u8_t GetMetLocationForMapSec(mapsec_t mapSecId);
metloc_u8_t GetCurrentMetLocation(void);
u8 GetRegionOfMetLocation(metloc_u8_t metLocation);
bool8 MetLocationHasName(metloc_u8_t metLocation);

// Region transit helper (ferry / train NPCs), see data/scripts/region_transit.inc
u8 RegionTransit_BuildList(bool8 includeCurrentRegion);
u8 RegionTransit_GetListCount(void);
u8 *RegionTransit_GetListName(u8 row, u8 *dest);
u8 RegionTransit_GetListDestination(u8 row);
void RegionTransit_CountDestinations(void);
void RegionTransit_Warp(void);

extern const u8 gText_RegionLRButtons[];

#endif // GUARD_REGION_H
