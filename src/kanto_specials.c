// PS-100: script specials for the Kanto story import (epic PS-099). The imported pokefirered scripts call
// their specials through tools/kanto_import/specials.tsv: a special with the same name here is used as it is,
// an Emerald twin is renamed, and the rest come here, either as stubs (FRLG-only systems: quest log, help
// system, fame checker, Trainer Tower, walk-away message boxes) or as ports of pokefirered's function, each
// marked `// PS-100:` with the FRLG name. Every special returns a 16- or 32-bit type (PS-090, make checkspecials).
#include "global.h"
#include "credits.h" // PS-105: gHasHallOfFameRecords (KantoEnterHallOfFame)
#include "daycare.h" // PS-105: the Route 5 Day Care uses Emerald's Day Care helpers
#include "event_data.h"
#include "event_object_movement.h" // PS-107: the S.S. ANNE object (KantoDoSSAnneDepartureCutscene)
#include "fieldmap.h"
#include "field_camera.h"
#include "field_player_avatar.h"
#include "hall_of_fame.h" // PS-105
#include "international_string_util.h" // PS-105
#include "kanto_specials.h"
#include "load_save.h" // PS-105: SetContinueGameWarpStatus (KantoEnterHallOfFame)
#include "menu.h" // PS-105: the elevator floor window
#include "overworld.h" // PS-105: music, the continue warp
#include "palette.h" // PS-105: the Pokémon League lighting
#include "party_menu.h" // PS-105: GetCursorSelectionMonId (the Route 5 Day Care)
#include "pokedex.h"
#include "pokemon.h"
#include "random.h" // PS-105
#include "script.h" // PS-104: ScriptContext_Enable (KantoStub_Resume)
#include "script_menu.h" // PS-107: CreateWindowFromRect (the museum fossil picture)
#include "script_pokemon_util.h" // PS-105: HealPlayerParty
#include "sound.h" // PS-105
#include "sprite.h" // PS-107: the fossil picture and the S.S. ANNE wake / smoke sprites
#include "string_util.h" // PS-105
#include "strings.h" // PS-105: the floor names
#include "task.h"
#include "text.h" // PS-105
#include "window.h" // PS-105
#include "constants/flags.h"
#include "constants/event_objects.h" // PS-107: LOCALID_KANTO_SS_ANNE
#include "constants/game_stat.h" // PS-105
#include "constants/heal_locations.h" // PS-105
#include "constants/maps.h" // PS-105: MAP_KANTO_* for the elevator floor table and the League rooms
#include "constants/metatile_labels.h"
#include "constants/rgb.h" // PS-105
#include "constants/songs.h" // PS-105
#include "constants/species.h" // PS-105
#include "constants/vars.h"

// --- stubs ---------------------------------------------------------------------------------------------
// FRLG-only systems that do nothing here (specials.tsv says which pokefirered special maps to which stub)

void KantoStub_Nop(void)
{
}

u16 KantoStub_True(void)
{
    return TRUE;
}

u16 KantoStub_False(void)
{
    return FALSE;
}

// PS-104 (BUG-025): for a pokefirered special that starts something and is followed by waitstate (StartOldManTutorialBattle,
// the old man's Weedle catch demo, which needs pokefirered's BATTLE_TYPE_OLD_MAN_TUTORIAL controller: PS-107). A plain no-op
// would leave the waitstate waiting for a ScriptContext_Enable that never comes (the Viridian City soft-lock). This stub
// re-enables the script on the next frame, so the waitstate is released and the script goes on ("That was educational").
// specials.tsv marks such specials stubwait:KantoStub_Resume; the converter rejects a plain stub followed by waitstate.
static void Task_KantoStubResume(u8 taskId)
{
    ScriptContext_Enable();
    DestroyTask(taskId);
}

u16 KantoStub_Resume(void)
{
    CreateTask(Task_KantoStubResume, 0);
    return 0;
}

// --- ports ---------------------------------------------------------------------------------------------

// PS-100: pokefirered's PcTurnOnUpdateMetatileId (src/field_specials.c). VAR_0x8004: 0 the generic building PC,
// 1 / 2 the player's bedroom PC. The metatile ids are pokefirered's own (the prefix re-pack keeps them).
static void KantoPcSetMetatile(bool16 off)
{
    u16 metatileId;
    s8 deltaX = 0;
    s8 deltaY = 0;

    switch (GetPlayerFacingDirection())
    {
    case DIR_NORTH:
        deltaX = 0;
        deltaY = -1;
        break;
    case DIR_WEST:
        deltaX = -1;
        deltaY = -1;
        break;
    case DIR_EAST:
        deltaX = 1;
        deltaY = -1;
        break;
    }
    if (gSpecialVar_0x8004 == 0)
        metatileId = off ? METATILE_KantoBuilding_PC_Off : METATILE_KantoBuilding_PC_On;
    else
        metatileId = off ? METATILE_KantoGenericBuilding1_PlayersPCOff : METATILE_KantoGenericBuilding1_PlayersPCOn;
    MapGridSetMetatileIdAt(gSaveBlock1Ptr->pos.x + deltaX + MAP_OFFSET, gSaveBlock1Ptr->pos.y + deltaY + MAP_OFFSET, metatileId | MAPGRID_COLLISION_MASK);
}

#define tState data[0]
#define tTimer data[1]

// PS-100: pokefirered's Task_AnimatePcTurnOn: the screen flickers on, off, on, off, on (every 6 frames)
static void Task_KantoAnimatePcTurnOn(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTimer == 6)
    {
        KantoPcSetMetatile(tState & 1);
        DrawWholeMapView();
        tTimer = 0;
        tState++;
        if (tState == 5)
            DestroyTask(taskId);
    }
    tTimer++;
}

// PS-100: pokefirered's AnimatePcTurnOn
void KantoAnimatePcTurnOn(void)
{
    u8 taskId;

    if (FuncIsActiveTask(Task_KantoAnimatePcTurnOn) != TRUE)
    {
        taskId = CreateTask(Task_KantoAnimatePcTurnOn, 8);
        gTasks[taskId].tState = 0;
        gTasks[taskId].tTimer = 0;
    }
}

#undef tState
#undef tTimer

// PS-100: pokefirered's AnimatePcTurnOff
void KantoAnimatePcTurnOff(void)
{
    KantoPcSetMetatile(TRUE);
    DrawWholeMapView();
}

// PS-100: pokefirered's GetPokedexCount. VAR_0x8004 0: the Kanto Pokédex (the first 151), else the National one.
// VAR_0x8005 = seen, VAR_0x8006 = owned; returns whether the National Pokédex is enabled.
u16 KantoGetPokedexCount(void)
{
    if (gSpecialVar_0x8004 == 0)
    {
        gSpecialVar_0x8005 = GetKantoPokedexCount(FLAG_GET_SEEN);
        gSpecialVar_0x8006 = GetKantoPokedexCount(FLAG_GET_CAUGHT);
    }
    else
    {
        gSpecialVar_0x8005 = GetNationalPokedexCount(FLAG_GET_SEEN);
        gSpecialVar_0x8006 = GetNationalPokedexCount(FLAG_GET_CAUGHT);
    }
    return IsNationalPokedexEnabled();
}

// PS-100: pokefirered's DaisyMassageServices: Daisy's massage raises the chosen Pokémon's friendship by
// FRIENDSHIP_EVENT_MASSAGE (+3 at every level in pokefirered's sFriendshipEventDeltas; Emerald has no such
// event, so the delta is applied here) and resets the 500-step cooldown kept by Kanto_UpdateStepCounters().
#define KANTO_MASSAGE_FRIENDSHIP_DELTA 3
#define KANTO_MASSAGE_COOLDOWN_STEPS   500

void KantoDaisyMassageServices(void)
{
    struct Pokemon *mon;
    u16 friendship;

    if (gSpecialVar_0x8004 >= PARTY_SIZE)
        return;
    mon = &gPlayerParty[gSpecialVar_0x8004];
    friendship = GetMonData(mon, MON_DATA_FRIENDSHIP);
    friendship += KANTO_MASSAGE_FRIENDSHIP_DELTA;
    if (friendship > MAX_FRIENDSHIP)
        friendship = MAX_FRIENDSHIP;
    SetMonData(mon, MON_DATA_FRIENDSHIP, &friendship);
    VarSet(VAR_KANTO_MASSAGE_COOLDOWN_STEP_COUNTER, 0);
}

// PS-100: pokefirered's IncrementMassageCooldownStepCounter (field_specials.c), called from the field step
// counter (field_control_avatar.c). The var is a plain counter, whatever region the player walks in.
void Kanto_UpdateStepCounters(void)
{
    u16 count = VarGet(VAR_KANTO_MASSAGE_COOLDOWN_STEP_COUNTER);

    if (count < KANTO_MASSAGE_COOLDOWN_STEPS)
        VarSet(VAR_KANTO_MASSAGE_COOLDOWN_STEP_COUNTER, count + 1);

    // PS-105: pokefirered's ShouldEggHatch (daycare.c) counts the Route 5 Day Care Pokémon's steps here, one
    // experience point each (TakeSelectedPokemonFromDaycare adds them when it is taken back).
    if (GetBoxMonData(&gSaveBlock1Ptr->kantoRoute5DayCareMon.mon, MON_DATA_SANITY_HAS_SPECIES))
        gSaveBlock1Ptr->kantoRoute5DayCareMon.steps++;
}

// =======================================================================================================
// PS-105: the rest of Kanto (every map of maps_ps095.txt). Each port is rewritten from the pokefirered
// function named in its comment; what has no port is a stub above (specials.tsv says which).
// =======================================================================================================

// --- The Route 5 Day Care -------------------------------------------------------------------------------

// PS-105 (user ruling 2026-11-29): pokefirered's Route 5 Day Care (daycare.c: PutMonInRoute5Daycare,
// GetCostToWithdrawRoute5DaycareMon, IsThereMonInRoute5Daycare, GetNumLevelsGainedForRoute5DaycareMon,
// TakePokemonFromRoute5Daycare): one Pokémon, no breeding, in a slot of its own appended to SaveBlock1
// (kantoRoute5DayCareMon; save format 5 grew for it, docs/save-format.md). Storing, the steps-to-experience
// maths, the cost (100 + 100 per level gained) and the retrieval are Emerald's own Day Care helpers
// (daycare.c, public since PS-105); the steps are counted by Kanto_UpdateStepCounters() above. A new game
// clears the slot with the rest of SaveBlock1 (ClearSav1), as pokefirered's does.

void KantoPutMonInRoute5Daycare(void)
{
    u8 monId = GetCursorSelectionMonId();

    if (monId >= PARTY_SIZE) // the script already sends a cancelled menu to "Come again"; never store past the party
        return;
    StorePokemonInDaycare(&gPlayerParty[monId], &gSaveBlock1Ptr->kantoRoute5DayCareMon);
}

// To VAR_0x8005 and gStringVar2 (the Pokémon's nickname to gStringVar1), as pokefirered's GetDaycareCostForSelectedMon.
void KantoGetCostToWithdrawRoute5DaycareMon(void)
{
    gSpecialVar_0x8005 = PrepareDaycareCostStringForSelectedMon(&gSaveBlock1Ptr->kantoRoute5DayCareMon);
}

u16 KantoIsThereMonInRoute5Daycare(void)
{
    return GetBoxMonData(&gSaveBlock1Ptr->kantoRoute5DayCareMon.mon, MON_DATA_SPECIES) != SPECIES_NONE;
}

// The levels gained to VAR_RESULT and gStringVar2, the nickname to gStringVar1.
u16 KantoGetNumLevelsGainedForRoute5DaycareMon(void)
{
    return GetNumLevelsGainedForDaycareMon(&gSaveBlock1Ptr->kantoRoute5DayCareMon);
}

// Returns the species; the Pokémon goes to the last party slot (the script checks for room first).
u16 KantoTakePokemonFromRoute5Daycare(void)
{
    return TakeSelectedPokemonFromDaycare(&gSaveBlock1Ptr->kantoRoute5DayCareMon);
}

// --- Pokédex and party queries ------------------------------------------------------------------------

// PS-105: pokefirered's SetSeenMon (field_specials.c): the Fuchsia Zoo signs and the S.S. Anne gentleman's
// Pokémon pictures mark VAR_0x8004's species as seen.
void KantoSetSeenMon(void)
{
    GetSetPokedexFlag(SpeciesToNationalPokedexNum(gSpecialVar_0x8004), FLAG_SET_SEEN);
}

// PS-105: pokefirered's special IsNationalPokedexEnabled; here it is only a C function (event_data.c)
u16 KantoIsNationalPokedexEnabled(void)
{
    return IsNationalPokedexEnabled() != FALSE;
}

// PS-105: pokefirered's special HasAllKantoMons; pokedex.c's function of that name returns bool8 (PS-090)
u16 KantoHasAllKantoMons(void)
{
    return HasAllKantoMons() != FALSE;
}

// PS-105: pokefirered's GetStarterSpecies / GetStarterSpeciesById (field_specials.c): the Kanto starter chosen
// in Oak's lab (VAR_KANTO_STARTER_MON holds pokefirered's index; Hoenn's VAR_STARTER_MON is another Pokémon)
static const u16 sKantoStarterSpecies[] =
{
    SPECIES_BULBASAUR,
    SPECIES_SQUIRTLE,
    SPECIES_CHARMANDER,
};

u16 KantoGetStarterSpecies(void)
{
    u16 idx = VarGet(VAR_KANTO_STARTER_MON);

    if (idx >= ARRAY_COUNT(sKantoStarterSpecies))
        idx = 0;
    return sKantoStarterSpecies[idx];
}

// PS-105: pokefirered's DoesPlayerPartyContainSpecies (field_specials.c): VAR_0x8004's species (or egg) is in the party
u16 KantoDoesPlayerPartyContainSpecies(void)
{
    u8 partyCount = CalculatePlayerPartyCount();
    u8 i;

    for (i = 0; i < partyCount; i++)
    {
        if (GetMonData(&gPlayerParty[i], MON_DATA_SPECIES_OR_EGG, NULL) == gSpecialVar_0x8004)
            return TRUE;
    }
    return FALSE;
}

// PS-105: pokefirered's NameRaterWasNicknameChanged (field_specials.c): the name rater saved the old nickname
// in STR_VAR_3 before the naming screen; TRUE when VAR_0x8004's Pokémon has another one now
u16 KantoNameRaterWasNicknameChanged(void)
{
    if (gSpecialVar_0x8004 >= PARTY_SIZE)
        return FALSE;
    GetMonData(&gPlayerParty[gSpecialVar_0x8004], MON_DATA_NICKNAME, gStringVar1);
    return StringCompare(gStringVar3, gStringVar1) != 0;
}

// --- Celadon Game Corner -------------------------------------------------------------------------------

// PS-105: pokefirered's GetRandomSlotMachineId / sSlotMachineIndices (field_specials.c): the luck of a slot
// machine is drawn when the player sits down (half of them are the unluckiest kind); the id goes to
// Emerald's playslotmachine, whose SLOT_MACHINE_UNLUCKIEST .. LUCKIEST are the same 0..5
static const u8 sKantoSlotMachineIds[] =
{
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    1, 1,
    2, 2, 2,
    3, 3, 3,
    4, 4,
    5,
};

u16 KantoGetRandomSlotMachineId(void)
{
    return sKantoSlotMachineIds[Random() % ARRAY_COUNT(sKantoSlotMachineIds)];
}

// --- bike, surf, the Vermilion pier -------------------------------------------------------------------

// PS-105: pokefirered's ForcePlayerOntoBike (field_specials.c): the Cycling Road gates (Routes 16 / 18) put the
// player on the bike (FRLG has one bike; the Mach Bike here) with the FRLG cycling theme
void KantoForcePlayerOntoBike(void)
{
    if (gPlayerAvatar.flags & PLAYER_AVATAR_FLAG_ON_FOOT)
        SetPlayerAvatarTransitionFlags(PLAYER_AVATAR_FLAG_MACH_BIKE);
    Overworld_SetSavedMusic(MUS_RG_CYCLING);
    Overworld_ChangeMusicTo(MUS_RG_CYCLING);
}

// PS-105: pokefirered's ForcePlayerToStartSurfing (field_specials.c): Seafoam Islands B4F, the player lands on the water
void KantoForcePlayerToStartSurfing(void)
{
    SetPlayerAvatarTransitionFlags(PLAYER_AVATAR_FLAG_SURFING);
}

// PS-105: pokefirered's SeafoamIslandsB4F_CurrentDumpsPlayerOnLand (field_player_avatar.c): the current's ride
// ends with the player stepping onto the land to the north (the current itself is plain water here, PS-096)
void KantoSeafoamIslandsB4F_CurrentDumpsPlayerOnLand(void)
{
    StopSurfingFromScript(DIR_NORTH);
}

// PS-105: pokefirered's IsPlayerLeftOfVermilionSailor (seagallop.c): whether the Seagallop sailor has to walk the
// player back up the pier
u16 KantoIsPlayerLeftOfVermilionSailor(void)
{
    if (gSaveBlock1Ptr->location.mapGroup == MAP_GROUP(MAP_KANTO_VERMILION_CITY)
     && gSaveBlock1Ptr->location.mapNum == MAP_NUM(MAP_KANTO_VERMILION_CITY)
     && gSaveBlock1Ptr->pos.x < 24)
        return TRUE;
    return FALSE;
}

// --- Vermilion Gym -------------------------------------------------------------------------------------

// PS-105: pokefirered's SetVermilionTrashCans (field_specials.c): VAR_0x8004 = the can with the first switch (1..15),
// VAR_0x8005 = the second, always a neighbour of the first (the Gym's 3x5 grid of cans)
void KantoSetVermilionTrashCans(void)
{
    u16 idx = (Random() % 15) + 1;

    gSpecialVar_0x8004 = idx;
    gSpecialVar_0x8005 = idx;
    switch (gSpecialVar_0x8004)
    {
    case 1:
        idx = Random() % 2;
        if (idx == 0)
            gSpecialVar_0x8005 += 1;
        else
            gSpecialVar_0x8005 += 5;
        break;
    case 2:
    case 3:
    case 4:
        idx = Random() % 3;
        if (idx == 0)
            gSpecialVar_0x8005 += 1;
        else if (idx == 1)
            gSpecialVar_0x8005 += 5;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    case 5:
        idx = Random() % 2;
        if (idx == 0)
            gSpecialVar_0x8005 += 5;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    case 6:
        idx = Random() % 3;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else if (idx == 1)
            gSpecialVar_0x8005 += 1;
        else
            gSpecialVar_0x8005 += 5;
        break;
    case 7:
    case 8:
    case 9:
        idx = Random() % 4;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else if (idx == 1)
            gSpecialVar_0x8005 += 1;
        else if (idx == 2)
            gSpecialVar_0x8005 += 5;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    case 10:
        idx = Random() % 3;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else if (idx == 1)
            gSpecialVar_0x8005 += 5;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    case 11:
        idx = Random() % 2;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else
            gSpecialVar_0x8005 += 1;
        break;
    case 12:
    case 13:
    case 14:
        idx = Random() % 3;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else if (idx == 1)
            gSpecialVar_0x8005 += 1;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    case 15:
        idx = Random() % 2;
        if (idx == 0)
            gSpecialVar_0x8005 -= 5;
        else
            gSpecialVar_0x8005 -= 1;
        break;
    }
    if (gSpecialVar_0x8005 > 15)
    {
        if (gSpecialVar_0x8004 % 5 == 1)
            gSpecialVar_0x8005 = gSpecialVar_0x8004 + 1;
        else if (gSpecialVar_0x8004 % 5 == 0)
            gSpecialVar_0x8005 = gSpecialVar_0x8004 - 1;
        else
            gSpecialVar_0x8005 = gSpecialVar_0x8004 + 1;
    }
}

// --- Elevators (Celadon Dept. Store, Silph Co., Rocket Hideout) ---------------------------------------
// pokefirered's elevator machinery (field_specials.c) with a Kanto floor table. Emerald's own (MoveElevator,
// ShowDeptStoreElevatorFloorSelect) writes the Battle Frontier window metatiles and Lilycove's six floor names,
// so it cannot serve the Kanto maps. The floor the elevator was entered from is gSaveBlock1Ptr->dynamicWarp:
// the engine stores the source map there when a warp leads to a MAP_DYNAMIC warp (field_control_avatar.c
// SetupWarp), as it does for Lilycove's elevator; the scripts' setdynamicwarp chooses the floor to leave to.

struct KantoElevatorFloor
{
    u16 map;    // MAP_KANTO_* the elevator was entered from
    u8 floor;   // pokefirered's floor index: 0 B4F .. 3 B1F, 4 1F .. 14 11F, 15 ROOFTOP (VAR_KANTO_ELEVATOR_FLOOR, sKantoFloorNames)
    u8 scroll;  // the floor menu opens with this scroll offset ...
    u8 cursor;  // ... and this row, so the current floor is selected (pokefirered's InitElevatorFloorSelectMenuPos)
};

static const struct KantoElevatorFloor sKantoElevatorFloors[] =
{
    { MAP_KANTO_CELADON_CITY_DEPARTMENT_STORE_1F,  4, 0, 4 },
    { MAP_KANTO_CELADON_CITY_DEPARTMENT_STORE_2F,  5, 0, 3 },
    { MAP_KANTO_CELADON_CITY_DEPARTMENT_STORE_3F,  6, 0, 2 },
    { MAP_KANTO_CELADON_CITY_DEPARTMENT_STORE_4F,  7, 0, 1 },
    { MAP_KANTO_CELADON_CITY_DEPARTMENT_STORE_5F,  8, 0, 0 },
    { MAP_KANTO_SILPH_CO_1F,                       4, 5, 5 },
    { MAP_KANTO_SILPH_CO_2F,                       5, 5, 4 },
    { MAP_KANTO_SILPH_CO_3F,                       6, 4, 4 },
    { MAP_KANTO_SILPH_CO_4F,                       7, 3, 4 },
    { MAP_KANTO_SILPH_CO_5F,                       8, 2, 4 },
    { MAP_KANTO_SILPH_CO_6F,                       9, 1, 4 },
    { MAP_KANTO_SILPH_CO_7F,                      10, 0, 4 },
    { MAP_KANTO_SILPH_CO_8F,                      11, 0, 3 },
    { MAP_KANTO_SILPH_CO_9F,                      12, 0, 2 },
    { MAP_KANTO_SILPH_CO_10F,                     13, 0, 1 },
    { MAP_KANTO_SILPH_CO_11F,                     14, 0, 0 },
    { MAP_KANTO_ROCKET_HIDEOUT_B1F,                3, 0, 0 },
    { MAP_KANTO_ROCKET_HIDEOUT_B2F,                2, 0, 1 },
    { MAP_KANTO_ROCKET_HIDEOUT_B4F,                0, 0, 2 },
};

// pokefirered's sFloorNamePointers, indexed by the floor index above (Emerald has every string)
static const u8 *const sKantoFloorNames[] =
{
    gText_B4F,
    gText_B3F,
    gText_B2F,
    gText_B1F,
    gText_1F,
    gText_2F,
    gText_3F,
    gText_4F,
    gText_5F,
    gText_6F,
    gText_7F,
    gText_8F,
    gText_9F,
    gText_10F,
    gText_11F,
    gText_Rooftop,
};

#define KANTO_ELEVATOR_DEFAULT_FLOOR 4 // 1F, pokefirered's default when the entrance is not in the table

static EWRAM_DATA u16 sKantoElevatorScroll = 0;
static EWRAM_DATA u16 sKantoElevatorCursorPos = 0;
static EWRAM_DATA u8 sKantoElevatorWindowId = 0;

static const struct KantoElevatorFloor *KantoElevatorFindEntranceFloor(void)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sKantoElevatorFloors); i++)
    {
        if (gSaveBlock1Ptr->dynamicWarp.mapGroup == MAP_GROUP(sKantoElevatorFloors[i].map)
         && gSaveBlock1Ptr->dynamicWarp.mapNum == MAP_NUM(sKantoElevatorFloors[i].map))
            return &sKantoElevatorFloors[i];
    }
    return NULL;
}

// PS-105: pokefirered's GetElevatorFloor: VAR_KANTO_ELEVATOR_FLOOR = the floor the elevator was entered from
void KantoGetElevatorFloor(void)
{
    const struct KantoElevatorFloor *entrance = KantoElevatorFindEntranceFloor();

    VarSet(VAR_KANTO_ELEVATOR_FLOOR, entrance != NULL ? entrance->floor : KANTO_ELEVATOR_DEFAULT_FLOOR);
}

// PS-105: pokefirered's InitElevatorFloorSelectMenuPos: the floor menu's start position (returned: the row, for
// the multichoice menus; kept: scroll and row, for the Silph Co. list through KantoElevator_GetFloorSelectPos)
u16 KantoInitElevatorFloorSelectMenuPos(void)
{
    const struct KantoElevatorFloor *entrance = KantoElevatorFindEntranceFloor();

    sKantoElevatorScroll = 0;
    sKantoElevatorCursorPos = 0;
    if (entrance != NULL)
    {
        sKantoElevatorScroll = entrance->scroll;
        sKantoElevatorCursorPos = entrance->cursor;
    }
    return sKantoElevatorCursorPos;
}

// PS-105: for field_specials.c's scrollable multichoice (SCROLL_MULTI_KANTO_SILPHCO_FLOORS opens on the current floor)
void KantoElevator_GetFloorSelectPos(s16 *scroll, s16 *row)
{
    *scroll = sKantoElevatorScroll;
    *row = sKantoElevatorCursorPos;
}

// PS-105: pokefirered's DrawElevatorCurrentFloorWindow: "Now on:" and the floor name (VAR_0x8005), top right
static const struct WindowTemplate sKantoElevatorFloorWindowTemplate =
{
    .bg = 0,
    .tilemapLeft = 22,
    .tilemapTop = 1,
    .width = 7,
    .height = 4,
    .paletteNum = 15,
    .baseBlock = 8,
};

void KantoDrawElevatorCurrentFloorWindow(void)
{
    const u8 *floorName;
    u16 floor = gSpecialVar_0x8005;

    if (floor >= ARRAY_COUNT(sKantoFloorNames))
        floor = KANTO_ELEVATOR_DEFAULT_FLOOR;
    floorName = sKantoFloorNames[floor];
    sKantoElevatorWindowId = AddWindow(&sKantoElevatorFloorWindowTemplate);
    SetStandardWindowBorderStyle(sKantoElevatorWindowId, FALSE);
    AddTextPrinterParameterized(sKantoElevatorWindowId, FONT_NORMAL, gText_ElevatorNowOn, 0, 2, TEXT_SKIP_DRAW, NULL);
    AddTextPrinterParameterized(sKantoElevatorWindowId, FONT_NORMAL, floorName, 56 - GetStringWidth(FONT_NORMAL, floorName, 0), 16, TEXT_SKIP_DRAW, NULL);
    PutWindowTilemap(sKantoElevatorWindowId);
    CopyWindowToVram(sKantoElevatorWindowId, COPYWIN_FULL);
}

// PS-105: pokefirered's CloseElevatorCurrentFloorWindow
void KantoCloseElevatorCurrentFloorWindow(void)
{
    ClearStdWindowAndFrameToTransparent(sKantoElevatorWindowId, TRUE);
    RemoveWindow(sKantoElevatorWindowId);
}

// PS-105: pokefirered's AnimateElevator / Task_ElevatorShake / AnimateElevatorWindowView: the camera shakes for a
// time that grows with the number of floors (VAR_0x8005 -> VAR_0x8006) while the three window metatiles cycle
// their lights up or down; the shake task releases the script's waitstate. The window is at map (1..3, 0..2)
// on all three elevator layouts (pokefirered's silph_co tileset, whose metatile ids the prefix re-pack keeps).
#define KANTO_ELEVATOR_WINDOW_WIDTH  3
#define KANTO_ELEVATOR_WINDOW_HEIGHT 3
#define KANTO_ELEVATOR_LIGHT_STAGES  3
#define KANTO_MAX_ELEVATOR_TRIP      9

static const u16 sKantoElevatorWindowMetatiles_Ascending[KANTO_ELEVATOR_WINDOW_HEIGHT][KANTO_ELEVATOR_LIGHT_STAGES] =
{
    { METATILE_KantoSilphCo_ElevatorWindow_Top0,    METATILE_KantoSilphCo_ElevatorWindow_Top1,    METATILE_KantoSilphCo_ElevatorWindow_Top2 },
    { METATILE_KantoSilphCo_ElevatorWindow_Mid0,    METATILE_KantoSilphCo_ElevatorWindow_Mid1,    METATILE_KantoSilphCo_ElevatorWindow_Mid2 },
    { METATILE_KantoSilphCo_ElevatorWindow_Bottom0, METATILE_KantoSilphCo_ElevatorWindow_Bottom1, METATILE_KantoSilphCo_ElevatorWindow_Bottom2 },
};

static const u16 sKantoElevatorWindowMetatiles_Descending[KANTO_ELEVATOR_WINDOW_HEIGHT][KANTO_ELEVATOR_LIGHT_STAGES] =
{
    { METATILE_KantoSilphCo_ElevatorWindow_Top0,    METATILE_KantoSilphCo_ElevatorWindow_Top2,    METATILE_KantoSilphCo_ElevatorWindow_Top1 },
    { METATILE_KantoSilphCo_ElevatorWindow_Mid0,    METATILE_KantoSilphCo_ElevatorWindow_Mid2,    METATILE_KantoSilphCo_ElevatorWindow_Mid1 },
    { METATILE_KantoSilphCo_ElevatorWindow_Bottom0, METATILE_KantoSilphCo_ElevatorWindow_Bottom2, METATILE_KantoSilphCo_ElevatorWindow_Bottom1 },
};

static const u8 sKantoElevatorShakeMoves[KANTO_MAX_ELEVATOR_TRIP] = { 8, 16, 24, 32, 38, 46, 53, 56, 57 };
static const u8 sKantoElevatorLightCycles[KANTO_MAX_ELEVATOR_TRIP] = { 3, 6, 9, 12, 15, 18, 21, 24, 27 };

#define tTimer       data[1]
#define tMoveCounter data[2]
#define tVerticalPan data[4]
#define tTotalMoves  data[5]
#define tDescending  data[6]

static void Task_KantoElevatorShake(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    tTimer++;
    if (tTimer % 3 == 0)
    {
        tTimer = 0;
        tMoveCounter++;
        tVerticalPan = -tVerticalPan;
        SetCameraPanning(0, tVerticalPan);
        if (tMoveCounter == tTotalMoves)
        {
            PlaySE(SE_DING_DONG);
            DestroyTask(taskId);
            ScriptContext_Enable();
            InstallCameraPanAheadCallback();
        }
    }
}

#undef tTimer
#undef tMoveCounter
#undef tVerticalPan
#undef tTotalMoves
#undef tDescending

#define tCycle      data[0]
#define tTimer      data[1]
#define tDescending data[2]
#define tCycles     data[3]

static void Task_KantoElevatorWindowLights(u8 taskId)
{
    u8 x, y;
    s16 *data = gTasks[taskId].data;

    if (tTimer == 6)
    {
        tCycle++;
        for (y = 0; y < KANTO_ELEVATOR_WINDOW_HEIGHT; y++)
        {
            for (x = 0; x < KANTO_ELEVATOR_WINDOW_WIDTH; x++)
            {
                u16 metatileId = tDescending ? sKantoElevatorWindowMetatiles_Descending[y][tCycle % KANTO_ELEVATOR_LIGHT_STAGES]
                                             : sKantoElevatorWindowMetatiles_Ascending[y][tCycle % KANTO_ELEVATOR_LIGHT_STAGES];
                MapGridSetMetatileIdAt(x + 1 + MAP_OFFSET, y + MAP_OFFSET, metatileId | MAPGRID_COLLISION_MASK);
            }
        }
        DrawWholeMapView();
        tTimer = 0;
        if (tCycle == tCycles)
            DestroyTask(taskId);
    }
    tTimer++;
}

static void KantoAnimateElevatorWindowLights(u16 floorDelta, bool16 descending)
{
    u8 taskId;

    if (FuncIsActiveTask(Task_KantoElevatorWindowLights) != TRUE)
    {
        taskId = CreateTask(Task_KantoElevatorWindowLights, 8);
        gTasks[taskId].tCycle = 0;
        gTasks[taskId].tTimer = 0;
        gTasks[taskId].tDescending = descending;
        gTasks[taskId].tCycles = sKantoElevatorLightCycles[floorDelta];
    }
}

#undef tCycle
#undef tTimer
#undef tDescending
#undef tCycles

void KantoAnimateElevator(void)
{
    u16 floorDelta;
    bool16 descending;
    u8 taskId = CreateTask(Task_KantoElevatorShake, 9);
    s16 *data = gTasks[taskId].data;

    data[1] = 0; // timer
    data[2] = 0; // moves done
    data[4] = 1; // vertical pan
    if (gSpecialVar_0x8005 > gSpecialVar_0x8006)
    {
        floorDelta = gSpecialVar_0x8005 - gSpecialVar_0x8006;
        descending = TRUE;
    }
    else
    {
        floorDelta = gSpecialVar_0x8006 - gSpecialVar_0x8005;
        descending = FALSE;
    }
    if (floorDelta > KANTO_MAX_ELEVATOR_TRIP - 1)
        floorDelta = KANTO_MAX_ELEVATOR_TRIP - 1;
    data[5] = sKantoElevatorShakeMoves[floorDelta];
    data[6] = descending;
    SetCameraPanningCallback(NULL);
    KantoAnimateElevatorWindowLights(floorDelta, descending);
    PlaySE(SE_ELEVATOR);
}

// --- Bill's Sea Cottage teleporter --------------------------------------------------------------------
// PS-105: pokefirered's AnimateTeleporterHousing / Task_DrawTeleporterHousing and AnimateTeleporterCable /
// Task_DrawTeleporterCable (special_field_anim.c): the teleporter's light and door glow while Bill is
// transferred, then the ball runs along the cable. Metatiles relative to the player's position, as there.

#define tTimer data[0]
#define tState data[1]
#define tX     data[2]
#define tY     data[3]

static void Task_KantoDrawTeleporterHousing(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTimer == 0)
    {
        if ((tState & 1) == 0)
        {
            MapGridSetMetatileIdAt(tX, tY, METATILE_KantoSeaCottage_Teleporter_Light_Yellow | MAPGRID_COLLISION_MASK);
            MapGridSetMetatileIdAt(tX, tY + 2, METATILE_KantoSeaCottage_Teleporter_Door_HalfGlowing | MAPGRID_COLLISION_MASK);
        }
        else
        {
            MapGridSetMetatileIdAt(tX, tY, METATILE_KantoSeaCottage_Teleporter_Light_Red | MAPGRID_COLLISION_MASK);
            MapGridSetMetatileIdAt(tX, tY + 2, METATILE_KantoSeaCottage_Teleporter_Door_FullGlowing | MAPGRID_COLLISION_MASK);
        }
        CurrentMapDrawMetatileAt(tX, tY);
        CurrentMapDrawMetatileAt(tX, tY + 2);
    }
    tTimer++;
    if (tTimer != 16)
        return;
    tTimer = 0;
    tState++;
    if (tState != 13)
        return;
    MapGridSetMetatileIdAt(tX, tY, METATILE_KantoSeaCottage_Teleporter_Light_Green | MAPGRID_COLLISION_MASK);
    MapGridSetMetatileIdAt(tX, tY + 2, METATILE_KantoSeaCottage_Teleporter_Door | MAPGRID_COLLISION_MASK);
    CurrentMapDrawMetatileAt(tX, tY);
    CurrentMapDrawMetatileAt(tX, tY + 2);
    DestroyTask(taskId);
}

// VAR_0x8004: 0 the right teleporter, 1 the left one
void KantoAnimateTeleporterHousing(void)
{
    u8 taskId = CreateTask(Task_KantoDrawTeleporterHousing, 0);
    s16 *data = gTasks[taskId].data;

    tTimer = 0;
    tState = 0;
    PlayerGetDestCoords(&tX, &tY);
    if (gSpecialVar_0x8004 == 0)
    {
        tX += 6;
        tY -= 5;
    }
    else
    {
        tX -= 1;
        tY -= 5;
    }
}

static void Task_KantoDrawTeleporterCable(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTimer == 0)
    {
        if (tState != 0)
        {
            MapGridSetMetatileIdAt(tX, tY, METATILE_KantoSeaCottage_Teleporter_Cable_Top | MAPGRID_COLLISION_MASK);
            MapGridSetMetatileIdAt(tX, tY + 1, METATILE_KantoSeaCottage_Teleporter_Cable_Bottom | MAPGRID_COLLISION_MASK);
            CurrentMapDrawMetatileAt(tX, tY);
            CurrentMapDrawMetatileAt(tX, tY + 1);
            if (tState == 4)
            {
                DestroyTask(taskId);
                return;
            }
            tX--;
        }
        MapGridSetMetatileIdAt(tX, tY, METATILE_KantoSeaCottage_Teleporter_CableBall_Top | MAPGRID_COLLISION_MASK);
        MapGridSetMetatileIdAt(tX, tY + 1, METATILE_KantoSeaCottage_Teleporter_CableBall_Bottom | MAPGRID_COLLISION_MASK);
        CurrentMapDrawMetatileAt(tX, tY);
        CurrentMapDrawMetatileAt(tX, tY + 1);
    }
    tTimer++;
    if (tTimer == 4)
    {
        tTimer = 0;
        tState++;
    }
}

void KantoAnimateTeleporterCable(void)
{
    u8 taskId = CreateTask(Task_KantoDrawTeleporterCable, 0);
    s16 *data = gTasks[taskId].data;

    tTimer = 0;
    tState = 0;
    PlayerGetDestCoords(&tX, &tY);
    tX += 4;
    tY -= 5;
}

#undef tTimer
#undef tState
#undef tX
#undef tY

// --- Pokémon League lighting ---------------------------------------------------------------------------
// PS-105: pokefirered's DoPokemonLeagueLightingEffect / Task_RunPokemonLeagueLightingEffect /
// Task_CancelPokemonLeagueLightingEffect (field_specials.c): the Elite Four rooms cycle background palette 7
// through pokefirered's lighting palettes (copied to graphics/kanto_field_specials by the converter) once the
// room is entered (FLAG_TEMP_2) and not yet left (FLAG_TEMP_5); FLAG_TEMP_3 means the room is already lit and
// the task only waits for the door (FLAG_TEMP_4) to set the final palette. The quest log's global tint is not
// here, so ApplyGlobalTintToPaletteSlot is dropped.

static const u16 sKantoEliteFourLightingPalettes[][16] =
{
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_0.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_1.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_2.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_3.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_4.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_5.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_6.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_7.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_8.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_9.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_10.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/elite_four_lighting_11.pal", ".gbapal"),
};

static const u16 sKantoChampionRoomLightingPalettes[][16] =
{
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_0.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_1.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_2.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_3.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_4.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_5.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_6.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_7.pal", ".gbapal"),
    INCGFX_U16("graphics/kanto_field_specials/champion_room_lighting_8.pal", ".gbapal"),
};

static const u8 sKantoEliteFourLightingTimers[] = { 40, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12 };
static const u8 sKantoChampionRoomLightingTimers[] = { 20, 8, 8, 8, 8, 8, 8, 8 };

#define tTimer  data[0]
#define tStep   data[1]
#define tSteps  data[2]

static bool16 KantoInChampionsRoom(void)
{
    return gSaveBlock1Ptr->location.mapGroup == MAP_GROUP(MAP_KANTO_POKEMON_LEAGUE_CHAMPIONS_ROOM)
        && gSaveBlock1Ptr->location.mapNum == MAP_NUM(MAP_KANTO_POKEMON_LEAGUE_CHAMPIONS_ROOM);
}

static void Task_KantoRunPokemonLeagueLightingEffect(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!gPaletteFade.active && FlagGet(FLAG_TEMP_2) != FALSE && FlagGet(FLAG_TEMP_5) != TRUE && --tTimer == 0)
    {
        if (++tStep == tSteps)
            tStep = 0;
        if (KantoInChampionsRoom())
        {
            tTimer = sKantoChampionRoomLightingTimers[tStep];
            LoadPalette(sKantoChampionRoomLightingPalettes[tStep], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        }
        else
        {
            tTimer = sKantoEliteFourLightingTimers[tStep];
            LoadPalette(sKantoEliteFourLightingPalettes[tStep], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        }
    }
}

static void Task_KantoCancelPokemonLeagueLightingEffect(u8 taskId)
{
    if (FlagGet(FLAG_TEMP_4) != FALSE)
    {
        if (KantoInChampionsRoom())
            LoadPalette(sKantoChampionRoomLightingPalettes[ARRAY_COUNT(sKantoChampionRoomLightingPalettes) - 1], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        else
            LoadPalette(sKantoEliteFourLightingPalettes[ARRAY_COUNT(sKantoEliteFourLightingPalettes) - 1], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        if (gPaletteFade.active)
            BlendPalettes(1 << 7, 16, RGB_BLACK);
        DestroyTask(taskId);
    }
}

void KantoDoPokemonLeagueLightingEffect(void)
{
    u8 taskId = CreateTask(Task_KantoRunPokemonLeagueLightingEffect, 8);
    s16 *data = gTasks[taskId].data;

    if (FlagGet(FLAG_TEMP_3) == TRUE)
    {
        gTasks[taskId].func = Task_KantoCancelPokemonLeagueLightingEffect;
    }
    else
    {
        if (KantoInChampionsRoom())
        {
            tTimer = sKantoChampionRoomLightingTimers[0];
            tSteps = ARRAY_COUNT(sKantoChampionRoomLightingTimers);
            LoadPalette(sKantoChampionRoomLightingPalettes[0], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        }
        else
        {
            tTimer = sKantoEliteFourLightingTimers[0];
            tSteps = ARRAY_COUNT(sKantoEliteFourLightingTimers);
            LoadPalette(sKantoEliteFourLightingPalettes[0], BG_PLTT_ID(7), PLTT_SIZE_4BPP);
        }
        tStep = 0;
    }
}

#undef tTimer
#undef tStep
#undef tSteps

// --- Hall of Fame --------------------------------------------------------------------------------------
// PS-105: pokefirered's EnterHallOfFame (post_battle_event_funcs.c), the Kanto twin of Emerald's GameClear: the
// Kanto league's own clear flag (FLAG_KANTO_SYS_GAME_CLEAR; Hoenn's FLAG_SYS_GAME_CLEAR is the Hoenn league,
// shared_ids.tsv), the first-clear play time, the continue warp to Pallet Town, a Champion Ribbon for the party,
// then Emerald's Hall of Fame screen (it saves; PS-115: Kanto's RegionInfo.startCredits then rolls FireRed's credits, src/kanto_credits.c).
// FRLG's event tickets (REVISION >= 0xA) are not given: the tickets are Emerald's own events.
void KantoEnterHallOfFame(void)
{
    bool8 ribbon = TRUE;
    bool32 gaveRibbon = FALSE;
    u32 i;

    HealPlayerParty();
    // the Hall of Fame save holds records once either league was beaten; a Hoenn champion's records are kept
    gHasHallOfFameRecords = FlagGet(FLAG_KANTO_SYS_GAME_CLEAR) == TRUE || FlagGet(FLAG_SYS_GAME_CLEAR) == TRUE;
    FlagSet(FLAG_KANTO_SYS_GAME_CLEAR);
    if (GetGameStat(GAME_STAT_FIRST_HOF_PLAY_TIME) == 0)
        SetGameStat(GAME_STAT_FIRST_HOF_PLAY_TIME, (gSaveBlock2Ptr->playTimeHours << 16) | (gSaveBlock2Ptr->playTimeMinutes << 8) | gSaveBlock2Ptr->playTimeSeconds);
    SetContinueGameWarpStatus();
    SetContinueGameWarpToHealLocation(HEAL_LOCATION_KANTO_PALLET_TOWN);
    for (i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gPlayerParty[i];

        if (GetMonData(mon, MON_DATA_SANITY_HAS_SPECIES) && !GetMonData(mon, MON_DATA_SANITY_IS_EGG) && !GetMonData(mon, MON_DATA_CHAMPION_RIBBON))
        {
            SetMonData(mon, MON_DATA_CHAMPION_RIBBON, &ribbon);
            gaveRibbon = TRUE;
        }
    }
    if (gaveRibbon)
    {
        IncrementGameStat(GAME_STAT_RECEIVED_RIBBONS);
        FlagSet(FLAG_SYS_RIBBON_GET);
    }
    SetMainCallback2(CB2_DoHallOfFameScreen);
}

// --- PS-107: the cutscenes the import had stubbed -------------------------------------------------------
// (the Viridian old man's catch demo is KantoStartOldManTutorialBattle in src/battle_setup.c)

// PS-107: pokefirered's OpenMuseumFossilPic / CloseMuseumFossilPic / Task_WaitMuseumFossilPic (src/script_menu.c), the Pewter
// Museum's Kabutops and Aerodactyl fossils: the 64x64 picture (VAR_0x8004 = the species) in a framed 8x8 window at tile
// (VAR_0x8005, VAR_0x8006) while the script shows the text; closing removes the picture, then the window. pokefirered loads
// the palette into OBJ slot 13 by hand; here it is a tagged sprite palette, since the overworld hands out its OBJ slots by tag.
// The pictures are pokefirered's graphics/script_menu/*_fossil.png, copied by tools/kanto_import (--events).
#define TAG_KANTO_MUSEUM_FOSSIL 0x2F10 // tiles and palette (pokefirered's GFXTAG_FOSSIL)

static const u32 sKantoMuseumKabutopsFossil_Gfx[] = INCGFX_U32("graphics/kanto_field_specials/museum_kabutops_fossil.png", ".4bpp");
static const u16 sKantoMuseumKabutopsFossil_Pal[] = INCGFX_U16("graphics/kanto_field_specials/museum_kabutops_fossil.png", ".gbapal");
static const u32 sKantoMuseumAerodactylFossil_Gfx[] = INCGFX_U32("graphics/kanto_field_specials/museum_aerodactyl_fossil.png", ".4bpp");
static const u16 sKantoMuseumAerodactylFossil_Pal[] = INCGFX_U16("graphics/kanto_field_specials/museum_aerodactyl_fossil.png", ".gbapal");

static const struct SpriteSheet sKantoMuseumKabutopsFossilSheet = {sKantoMuseumKabutopsFossil_Gfx, sizeof(sKantoMuseumKabutopsFossil_Gfx), TAG_KANTO_MUSEUM_FOSSIL};
static const struct SpriteSheet sKantoMuseumAerodactylFossilSheet = {sKantoMuseumAerodactylFossil_Gfx, sizeof(sKantoMuseumAerodactylFossil_Gfx), TAG_KANTO_MUSEUM_FOSSIL};
static const struct SpritePalette sKantoMuseumKabutopsFossilPalette = {sKantoMuseumKabutopsFossil_Pal, TAG_KANTO_MUSEUM_FOSSIL};
static const struct SpritePalette sKantoMuseumAerodactylFossilPalette = {sKantoMuseumAerodactylFossil_Pal, TAG_KANTO_MUSEUM_FOSSIL};

static const struct OamData sKantoMuseumFossilOam =
{
    .shape = SPRITE_SHAPE(64x64),
    .size = SPRITE_SIZE(64x64),
    .priority = 0,
};

static const union AnimCmd sKantoMuseumFossilAnim[] =
{
    ANIMCMD_FRAME(0, 10),
    ANIMCMD_END,
};

static const union AnimCmd *const sKantoMuseumFossilAnims[] =
{
    sKantoMuseumFossilAnim,
};

static const struct SpriteTemplate sKantoMuseumFossilTemplate =
{
    .tileTag = TAG_KANTO_MUSEUM_FOSSIL,
    .paletteTag = TAG_KANTO_MUSEUM_FOSSIL,
    .oam = &sKantoMuseumFossilOam,
    .anims = sKantoMuseumFossilAnims,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCallbackDummy,
};

#define tState    data[0]
#define tWindowId data[1]
#define tSpriteId data[2]

static void Task_KantoMuseumFossilPic(u8 taskId)
{
    struct Task *task = &gTasks[taskId];

    switch (task->tState)
    {
    case 0:
        task->tState++;
        break;
    case 1:
        // until KantoCloseMuseumFossilPic advances the state
        break;
    case 2:
        DestroySprite(&gSprites[task->tSpriteId]);
        FreeSpriteTilesByTag(TAG_KANTO_MUSEUM_FOSSIL);
        FreeSpritePaletteByTag(TAG_KANTO_MUSEUM_FOSSIL);
        task->tState++;
        break;
    case 3:
        ClearToTransparentAndRemoveWindow(task->tWindowId);
        DestroyTask(taskId);
        break;
    }
}

u16 KantoOpenMuseumFossilPic(void)
{
    const struct SpriteSheet *sheet;
    const struct SpritePalette *palette;
    u8 spriteId;
    u8 taskId;

    if (FindTaskIdByFunc(Task_KantoMuseumFossilPic) != TASK_NONE)
        return FALSE;
    if (gSpecialVar_0x8004 == SPECIES_KABUTOPS)
    {
        sheet = &sKantoMuseumKabutopsFossilSheet;
        palette = &sKantoMuseumKabutopsFossilPalette;
    }
    else if (gSpecialVar_0x8004 == SPECIES_AERODACTYL)
    {
        sheet = &sKantoMuseumAerodactylFossilSheet;
        palette = &sKantoMuseumAerodactylFossilPalette;
    }
    else
    {
        return FALSE;
    }
    if (gSpecialVar_0x8005 > 20 || gSpecialVar_0x8006 > 10) // the 8x8 window and its frame must fit the 30x20 tile screen
        return FALSE;
    LoadSpriteSheet(sheet);
    LoadSpritePalette(palette);
    spriteId = CreateSprite(&sKantoMuseumFossilTemplate, gSpecialVar_0x8005 * 8 + 40, gSpecialVar_0x8006 * 8 + 40, 0);
    if (spriteId == MAX_SPRITES)
    {
        FreeSpriteTilesByTag(TAG_KANTO_MUSEUM_FOSSIL);
        FreeSpritePaletteByTag(TAG_KANTO_MUSEUM_FOSSIL);
        return FALSE;
    }
    taskId = CreateTask(Task_KantoMuseumFossilPic, 80);
    gTasks[taskId].tWindowId = CreateWindowFromRect(gSpecialVar_0x8005, gSpecialVar_0x8006, 8, 8);
    gTasks[taskId].tState = 0;
    gTasks[taskId].tSpriteId = spriteId;
    SetStandardWindowBorderStyle(gTasks[taskId].tWindowId, TRUE);
    ScheduleBgCopyTilemapToVram(0);
    return TRUE;
}

u16 KantoCloseMuseumFossilPic(void)
{
    u8 taskId = FindTaskIdByFunc(Task_KantoMuseumFossilPic);

    if (taskId == TASK_NONE)
        return FALSE;
    if (gTasks[taskId].tState < 2)
        gTasks[taskId].tState = 2;
    return TRUE;
}

#undef tState
#undef tWindowId
#undef tSpriteId

// PS-107: pokefirered's DoSSAnneDepartureCutscene (src/ss_anne.c): the horn, then after 50 frames the S.S. ANNE (the map's
// LOCALID_KANTO_SS_ANNE object) slides left one pixel every five frames with its wake behind it and a puff of smoke from its
// funnel every 70 frames; once it is 120 pixels off the left edge the horn sounds again and 40 frames later the script that
// waits for it (waitstate) goes on and removes the ship object. The wake and the smoke are pokefirered's graphics/ss_anne
// pictures (copied by tools/kanto_import --events), drawn with the ship's palette as in pokefirered.
#define TAG_KANTO_SS_ANNE_WAKE  0x2F11
#define TAG_KANTO_SS_ANNE_SMOKE 0x2F12

static void SpriteCB_KantoSSAnneWake(struct Sprite *sprite);
static void SpriteCB_KantoSSAnneSmoke(struct Sprite *sprite);

static const u32 sKantoSSAnneWake_Gfx[] = INCGFX_U32("graphics/kanto_field_specials/ss_anne_wake.png", ".4bpp");
static const u32 sKantoSSAnneSmoke_Gfx[] = INCGFX_U32("graphics/kanto_field_specials/ss_anne_smoke.png", ".4bpp");

static const struct SpriteSheet sKantoSSAnneSpriteSheets[] =
{
    {sKantoSSAnneWake_Gfx, sizeof(sKantoSSAnneWake_Gfx), TAG_KANTO_SS_ANNE_WAKE},
    {sKantoSSAnneSmoke_Gfx, sizeof(sKantoSSAnneSmoke_Gfx), TAG_KANTO_SS_ANNE_SMOKE},
    {0},
};

static const union AnimCmd sKantoSSAnneWakeAnim[] =
{
    ANIMCMD_FRAME(0, 12),
    ANIMCMD_FRAME(8, 12),
    ANIMCMD_JUMP(0),
};

static const union AnimCmd *const sKantoSSAnneWakeAnims[] =
{
    sKantoSSAnneWakeAnim,
};

static const struct OamData sKantoSSAnneWakeOam =
{
    .shape = SPRITE_SHAPE(16x32),
    .size = SPRITE_SIZE(16x32),
};

static const struct SpriteTemplate sKantoSSAnneWakeTemplate =
{
    .tileTag = TAG_KANTO_SS_ANNE_WAKE,
    .paletteTag = TAG_NONE,
    .oam = &sKantoSSAnneWakeOam,
    .anims = sKantoSSAnneWakeAnims,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCB_KantoSSAnneWake,
};

static const union AnimCmd sKantoSSAnneSmokeAnim[] =
{
    ANIMCMD_FRAME(0, 10),
    ANIMCMD_FRAME(4, 20),
    ANIMCMD_FRAME(8, 20),
    ANIMCMD_FRAME(12, 30),
    ANIMCMD_END,
};

static const union AnimCmd *const sKantoSSAnneSmokeAnims[] =
{
    sKantoSSAnneSmokeAnim,
};

static const struct OamData sKantoSSAnneSmokeOam =
{
    .shape = SPRITE_SHAPE(16x16),
    .size = SPRITE_SIZE(16x16),
};

static const struct SpriteTemplate sKantoSSAnneSmokeTemplate =
{
    .tileTag = TAG_KANTO_SS_ANNE_SMOKE,
    .paletteTag = TAG_NONE,
    .oam = &sKantoSSAnneSmokeOam,
    .anims = sKantoSSAnneSmokeAnims,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCB_KantoSSAnneSmoke,
};

// the ship's sprite, or NULL when the object is not on the map (the cutscene then just ends)
static struct Sprite *GetKantoSSAnneSprite(void)
{
    u8 objectEventId;

    if (TryGetObjectEventIdByLocalIdAndMap(LOCALID_KANTO_SS_ANNE, gSaveBlock1Ptr->location.mapNum, gSaveBlock1Ptr->location.mapGroup, &objectEventId))
        return NULL;
    return &gSprites[gObjectEvents[objectEventId].spriteId];
}

static void CreateKantoSSAnneWake(void)
{
    struct Sprite *ship = GetKantoSSAnneSprite();
    u8 spriteId;

    if (ship == NULL)
        return;
    spriteId = CreateSprite(&sKantoSSAnneWakeTemplate, ship->x + ship->x2 + 80, 109, 0xFF);
    if (spriteId != MAX_SPRITES)
    {
        gSprites[spriteId].oam.priority = 2;
        gSprites[spriteId].oam.paletteNum = ship->oam.paletteNum;
    }
}

static void SpriteCB_KantoSSAnneWake(struct Sprite *sprite)
{
    struct Sprite *ship = GetKantoSSAnneSprite();

    if (ship == NULL)
    {
        DestroySprite(sprite);
        return;
    }
    sprite->x = ship->x + ship->x2 + 80;
    if (sprite->data[0] / 6 < 22)
        sprite->data[0]++;
    sprite->x2 = sprite->data[0] / 6;
    if (sprite->x + sprite->x2 < -18)
        DestroySprite(sprite);
}

static void CreateKantoSSAnneSmoke(void)
{
    struct Sprite *ship = GetKantoSSAnneSprite();
    s16 x;
    u8 spriteId;

    if (ship == NULL)
        return;
    x = ship->x + ship->x2 + 49;
    if (x >= -32)
    {
        spriteId = CreateSprite(&sKantoSSAnneSmokeTemplate, x, 78, 8);
        if (spriteId != MAX_SPRITES)
            gSprites[spriteId].oam.paletteNum = ship->oam.paletteNum;
    }
}

static void SpriteCB_KantoSSAnneSmoke(struct Sprite *sprite)
{
    sprite->data[0]++;
    sprite->x2 = sprite->data[0] / 4;
    if (sprite->animEnded)
        DestroySprite(sprite);
}

#define tTimer      data[0]
#define tSmokeTimer data[1]
#define tMoveTimer  data[2]
#define tEndTimer   data[3]

static void Task_KantoSSAnneFinish(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    u32 i;

    if (++tEndTimer == 40)
    {
        // a puff of smoke can outlive the ship's exit (pokefirered freed its tiles under it): remove what is left first
        for (i = 0; i < MAX_SPRITES; i++)
        {
            if (gSprites[i].inUse && (gSprites[i].callback == SpriteCB_KantoSSAnneWake || gSprites[i].callback == SpriteCB_KantoSSAnneSmoke))
                DestroySprite(&gSprites[i]);
        }
        FreeSpriteTilesByTag(TAG_KANTO_SS_ANNE_WAKE);
        FreeSpriteTilesByTag(TAG_KANTO_SS_ANNE_SMOKE);
        DestroyTask(taskId);
        ScriptContext_Enable();
    }
}

static void Task_KantoSSAnneRun(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *ship = GetKantoSSAnneSprite();

    tSmokeTimer++;
    tMoveTimer++;
    if (tSmokeTimer == 70)
    {
        tSmokeTimer = 0;
        CreateKantoSSAnneSmoke();
    }
    if (ship == NULL || ship->x + ship->x2 < -120)
    {
        PlaySE(SE_RG_SS_ANNE_HORN);
        gTasks[taskId].func = Task_KantoSSAnneFinish;
    }
    else
    {
        ship->x2 = -(tMoveTimer / 5);
    }
}

static void Task_KantoSSAnneInit(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (--tTimer == 0)
    {
        LoadSpriteSheets(sKantoSSAnneSpriteSheets);
        CreateKantoSSAnneWake();
        gTasks[taskId].func = Task_KantoSSAnneRun;
    }
}

u16 KantoDoSSAnneDepartureCutscene(void)
{
    u8 taskId;

    PlaySE(SE_RG_SS_ANNE_HORN);
    taskId = CreateTask(Task_KantoSSAnneInit, 8);
    gTasks[taskId].tTimer = 50;
    return 0;
}

#undef tTimer
#undef tSmokeTimer
#undef tMoveTimer
#undef tEndTimer
