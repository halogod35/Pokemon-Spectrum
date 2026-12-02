// PS-107 round 2: the POKé DUDE's demo battles of the Teachy TV, ported from pokefirered's battle_controller_pokedude.c.
//
// pokefirered gives both battlers a controller of their own (BATTLE_TYPE_POKEDUDE) that plays scripted inputs and stops
// the battle at fixed points for the POKé DUDE's comments. Here the battle is a plain wild battle (no battle type bit:
// pokefirered's BATTLE_TYPE_POKEDUDE is Emerald's BATTLE_TYPE_DOME, so the Battle Dome is untouched) on Emerald's own
// player and opponent controllers, and this file holds what pokefirered's controller adds: the parties, the scripted
// action / move choices (Pokedude_StepInput, called by the two controllers' input functions), the comments
// (Pokedude_TryStartVoiceover, called first in both controllers' run-command functions) and the bookkeeping that leaves
// the player's party and save as they were (Pokedude_PrepareBattle / Pokedude_EndBattle). Every hook in an Emerald file
// is marked `// PS-107:` and asks IsPokedudeBattle(). The scripted bag and party menu are in item_menu.c / party_menu.c.
#include "global.h"
#include "battle.h"
#include "battle_anim.h"
#include "battle_controllers.h"
#include "battle_gfx_sfx_util.h"
#include "battle_main.h"
#include "battle_message.h"
#include "battle_pokedude.h"
#include "main.h"
#include "palette.h"
#include "pokemon.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "teachy_tv.h"
#include "text.h"
#include "constants/battle_string_ids.h"
#include "constants/moves.h"
#include "constants/pokemon.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "constants/species.h"

// pokefirered's data/text/pokedude.inc, generated into src/data/kanto_teachy_tv_text.h (included by src/teachy_tv.c)
extern const u8 gKantoPokedude_Text_SpeedierBattlerGoesFirst[];
extern const u8 gKantoPokedude_Text_MyRattataFasterThanPidgey[];
extern const u8 gKantoPokedude_Text_BattlersTakeTurnsAttacking[];
extern const u8 gKantoPokedude_Text_MyRattataWonGetsEXP[];
extern const u8 gKantoPokedude_Text_UhOhRattataPoisoned[];
extern const u8 gKantoPokedude_Text_HealStatusRightAway[];
extern const u8 gKantoPokedude_Text_UsingItemTakesTurn[];
extern const u8 gKantoPokedude_Text_YayWeManagedToWin[];
extern const u8 gKantoPokedude_Text_WaterNotVeryEffectiveAgainstGrass[];
extern const u8 gKantoPokedude_Text_GrassEffectiveAgainstWater[];
extern const u8 gKantoPokedude_Text_LetsTryShiftingMons[];
extern const u8 gKantoPokedude_Text_ShiftingUsesTurn[];
extern const u8 gKantoPokedude_Text_ButterfreeDoubleResistsGrass[];
extern const u8 gKantoPokedude_Text_ButterfreeGoodAgainstOddish[];
extern const u8 gKantoPokedude_Text_YeahWeWon[];
extern const u8 gKantoPokedude_Text_WeakenMonBeforeCatching[];
extern const u8 gKantoPokedude_Text_BestIfTargetStatused[];
extern const u8 gKantoPokedude_Text_CantDoubleUpOnStatus[];
extern const u8 gKantoPokedude_Text_LetMeThrowBall[];
extern const u8 gKantoPokedude_Text_PickBestKindOfBall[];

#define POKEDUDE_BATTLERS 2 // the demos are single battles: battler 0 is the POKé DUDE's, battler 1 the wild one

// pokefirered's PokedudeInputScript: per battler, the cursor position to choose and the frames to wait first.
// Action cursor: 0 FIGHT, 1 BAG, 2 POKéMON, 3 RUN, 4 = start the list again. Move cursor: the move slot, 255 = again.
struct PokedudeInputScript
{
    u8 cursorPos[POKEDUDE_BATTLERS];
    u8 delay[POKEDUDE_BATTLERS];
};

static const struct PokedudeInputScript sInputScripts_ChooseAction_Battle[] =
{
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {4, 4}, .delay = {0, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseAction_Status[] =
{
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {1, 0}, .delay = {64, 0}},
    {.cursorPos = {0, 0}, .delay = {64, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseAction_Matchups[] =
{
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {2, 0}, .delay = {64, 0}},
    {.cursorPos = {0, 0}, .delay = {64, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseAction_Catching[] =
{
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {1, 0}, .delay = {64, 0}},
};

static const struct PokedudeInputScript *const sInputScripts_ChooseAction[] =
{
    [TTVSCR_BATTLE]   = sInputScripts_ChooseAction_Battle,
    [TTVSCR_STATUS]   = sInputScripts_ChooseAction_Status,
    [TTVSCR_MATCHUPS] = sInputScripts_ChooseAction_Matchups,
    [TTVSCR_CATCHING] = sInputScripts_ChooseAction_Catching,
};

static const u8 sInputScriptLength_ChooseAction[] =
{
    [TTVSCR_BATTLE]   = ARRAY_COUNT(sInputScripts_ChooseAction_Battle),
    [TTVSCR_STATUS]   = ARRAY_COUNT(sInputScripts_ChooseAction_Status),
    [TTVSCR_MATCHUPS] = ARRAY_COUNT(sInputScripts_ChooseAction_Matchups),
    [TTVSCR_CATCHING] = ARRAY_COUNT(sInputScripts_ChooseAction_Catching),
};

static const struct PokedudeInputScript sInputScripts_ChooseMove_Battle[] =
{
    {.cursorPos = {2, 2}, .delay = {64, 0}},
    {.cursorPos = {255, 255}, .delay = {0, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseMove_Status[] =
{
    {.cursorPos = {2, 2}, .delay = {64, 0}},
    {.cursorPos = {2, 0}, .delay = {64, 0}},
    {.cursorPos = {2, 0}, .delay = {64, 0}},
    {.cursorPos = {255, 255}, .delay = {0, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseMove_Matchups[] =
{
    {.cursorPos = {2, 0}, .delay = {64, 0}},
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {0, 0}, .delay = {64, 0}},
    {.cursorPos = {255, 255}, .delay = {0, 0}},
};

static const struct PokedudeInputScript sInputScripts_ChooseMove_Catching[] =
{
    {.cursorPos = {0, 2}, .delay = {64, 0}},
    {.cursorPos = {2, 2}, .delay = {64, 0}},
    {.cursorPos = {255, 255}, .delay = {0, 0}},
};

static const struct PokedudeInputScript *const sInputScripts_ChooseMove[] =
{
    [TTVSCR_BATTLE]   = sInputScripts_ChooseMove_Battle,
    [TTVSCR_STATUS]   = sInputScripts_ChooseMove_Status,
    [TTVSCR_MATCHUPS] = sInputScripts_ChooseMove_Matchups,
    [TTVSCR_CATCHING] = sInputScripts_ChooseMove_Catching,
};

static const u8 sInputScriptLength_ChooseMove[] =
{
    [TTVSCR_BATTLE]   = ARRAY_COUNT(sInputScripts_ChooseMove_Battle),
    [TTVSCR_STATUS]   = ARRAY_COUNT(sInputScripts_ChooseMove_Status),
    [TTVSCR_MATCHUPS] = ARRAY_COUNT(sInputScripts_ChooseMove_Matchups),
    [TTVSCR_CATCHING] = ARRAY_COUNT(sInputScripts_ChooseMove_Catching),
};

// pokefirered's PokedudeTextScriptHeader: the comment comes when this controller command reaches this battler (and, for
// PRINTSTRING, with this string). NONE: the header is passed without a comment.
enum
{
    VOICEOVER_NONE,
    VOICEOVER_PLAIN,       // pokefirered's PokedudeAction_PrintVoiceoverMessage
    VOICEOVER_HEALTHBOX,   // pokefirered's PokedudeAction_PrintMessageWithHealthboxPals: the POKé DUDE's healthbox stays lit
};

struct PokedudeTextScriptHeader
{
    u8 btlcmd;
    u8 battler;
    u16 stringId;
    u8 kind;
    const u8 *text;
};

static const struct PokedudeTextScriptHeader sTextScripts_Battle[] =
{
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_SpeedierBattlerGoesFirst},
    {CONTROLLER_PRINTSTRING,  B_SIDE_OPPONENT, STRINGID_USEDMOVE,     VOICEOVER_PLAIN, gKantoPokedude_Text_MyRattataFasterThanPidgey},
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_BattlersTakeTurnsAttacking},
    {CONTROLLER_PRINTSTRING,  B_SIDE_PLAYER,   STRINGID_PKMNGAINEDEXP, VOICEOVER_PLAIN, gKantoPokedude_Text_MyRattataWonGetsEXP},
};

static const struct PokedudeTextScriptHeader sTextScripts_Status[] =
{
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                     VOICEOVER_NONE,      NULL},
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                     VOICEOVER_HEALTHBOX, gKantoPokedude_Text_UhOhRattataPoisoned},
    {CONTROLLER_OPENBAG,      B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN,     gKantoPokedude_Text_HealStatusRightAway},
    {CONTROLLER_PRINTSTRING,  B_SIDE_OPPONENT, STRINGID_USEDMOVE,     VOICEOVER_PLAIN,     gKantoPokedude_Text_UsingItemTakesTurn},
    {CONTROLLER_PRINTSTRING,  B_SIDE_PLAYER,   STRINGID_PKMNGAINEDEXP, VOICEOVER_PLAIN,    gKantoPokedude_Text_YayWeManagedToWin},
};

static const struct PokedudeTextScriptHeader sTextScripts_Matchups[] =
{
    {CONTROLLER_PRINTSTRING,   B_SIDE_OPPONENT, STRINGID_USEDMOVE,     VOICEOVER_PLAIN, gKantoPokedude_Text_WaterNotVeryEffectiveAgainstGrass},
    {CONTROLLER_CHOOSEACTION,  B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_GrassEffectiveAgainstWater},
    {CONTROLLER_CHOOSEPOKEMON, B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_LetsTryShiftingMons},
    {CONTROLLER_PRINTSTRING,   B_SIDE_OPPONENT, STRINGID_USEDMOVE,     VOICEOVER_PLAIN, gKantoPokedude_Text_ShiftingUsesTurn},
    {CONTROLLER_CHOOSEACTION,  B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_ButterfreeDoubleResistsGrass},
    {CONTROLLER_CHOOSEMOVE,    B_SIDE_PLAYER,   0,                     VOICEOVER_PLAIN, gKantoPokedude_Text_ButterfreeGoodAgainstOddish},
    {CONTROLLER_PRINTSTRING,   B_SIDE_PLAYER,   STRINGID_PKMNGAINEDEXP, VOICEOVER_PLAIN, gKantoPokedude_Text_YeahWeWon},
};

// pokefirered's last comment comes on CONTROLLER_ENDLINKBATTLE, which its caught-message script sends; Emerald's player
// controller ends the battle (and writes the save's record-battle flag) on that command, so the caught script here
// (BattleScript_PokedudeCaughtMessage) prints STRINGID_EMPTYSTRING3 after "Gotcha!" instead and the comment comes there.
static const struct PokedudeTextScriptHeader sTextScripts_Catching[] =
{
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                       VOICEOVER_PLAIN, gKantoPokedude_Text_WeakenMonBeforeCatching},
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                       VOICEOVER_NONE,  NULL},
    {CONTROLLER_CHOOSEACTION, B_SIDE_PLAYER,   0,                       VOICEOVER_PLAIN, gKantoPokedude_Text_BestIfTargetStatused},
    {CONTROLLER_PRINTSTRING,  B_SIDE_OPPONENT, STRINGID_PKMNFASTASLEEP, VOICEOVER_PLAIN, gKantoPokedude_Text_CantDoubleUpOnStatus},
    {CONTROLLER_OPENBAG,      B_SIDE_PLAYER,   0,                       VOICEOVER_PLAIN, gKantoPokedude_Text_LetMeThrowBall},
    {CONTROLLER_PRINTSTRING,  B_SIDE_PLAYER,   STRINGID_EMPTYSTRING3,   VOICEOVER_PLAIN, gKantoPokedude_Text_PickBestKindOfBall},
};

static const struct PokedudeTextScriptHeader *const sTextScripts[] =
{
    [TTVSCR_BATTLE]   = sTextScripts_Battle,
    [TTVSCR_STATUS]   = sTextScripts_Status,
    [TTVSCR_MATCHUPS] = sTextScripts_Matchups,
    [TTVSCR_CATCHING] = sTextScripts_Catching,
};

static const u8 sTextScriptLength[] =
{
    [TTVSCR_BATTLE]   = ARRAY_COUNT(sTextScripts_Battle),
    [TTVSCR_STATUS]   = ARRAY_COUNT(sTextScripts_Status),
    [TTVSCR_MATCHUPS] = ARRAY_COUNT(sTextScripts_Matchups),
    [TTVSCR_CATCHING] = ARRAY_COUNT(sTextScripts_Catching),
};

struct PokedudeBattlePartyInfo
{
    u8 side;
    u8 level;
    u16 species;
    u16 moves[MAX_MON_MOVES];
    u8 nature;
    u8 gender;
};

static const struct PokedudeBattlePartyInfo sParties_Battle[] =
{
    {B_SIDE_PLAYER,   15, SPECIES_RATTATA, {MOVE_TACKLE, MOVE_TAIL_WHIP, MOVE_HYPER_FANG, MOVE_QUICK_ATTACK}, NATURE_LONELY, MALE},
    {B_SIDE_OPPONENT, 18, SPECIES_PIDGEY,  {MOVE_TACKLE, MOVE_SAND_ATTACK, MOVE_GUST, MOVE_QUICK_ATTACK}, NATURE_NAUGHTY, MALE},
    {0xFF},
};

static const struct PokedudeBattlePartyInfo sParties_Status[] =
{
    {B_SIDE_PLAYER,   15, SPECIES_RATTATA, {MOVE_TACKLE, MOVE_TAIL_WHIP, MOVE_HYPER_FANG, MOVE_QUICK_ATTACK}, NATURE_LONELY, MALE},
    {B_SIDE_OPPONENT, 14, SPECIES_ODDISH,  {MOVE_ABSORB, MOVE_SWEET_SCENT, MOVE_POISON_POWDER}, NATURE_RASH, MALE},
    {0xFF},
};

static const struct PokedudeBattlePartyInfo sParties_Matchups[] =
{
    {B_SIDE_PLAYER,   15, SPECIES_POLIWAG,    {MOVE_WATER_GUN, MOVE_HYPNOSIS, MOVE_BUBBLE}, NATURE_RASH, MALE},
    {B_SIDE_PLAYER,   15, SPECIES_BUTTERFREE, {MOVE_CONFUSION, MOVE_POISON_POWDER, MOVE_STUN_SPORE, MOVE_SLEEP_POWDER}, NATURE_RASH, MALE},
    {B_SIDE_OPPONENT, 14, SPECIES_ODDISH,     {MOVE_ABSORB, MOVE_SWEET_SCENT, MOVE_POISON_POWDER}, NATURE_RASH, MALE},
    {0xFF},
};

static const struct PokedudeBattlePartyInfo sParties_Catching[] =
{
    {B_SIDE_PLAYER,   15, SPECIES_BUTTERFREE, {MOVE_CONFUSION, MOVE_POISON_POWDER, MOVE_SLEEP_POWDER, MOVE_STUN_SPORE}, NATURE_RASH, MALE},
    {B_SIDE_OPPONENT, 11, SPECIES_JIGGLYPUFF, {MOVE_SING, MOVE_DEFENSE_CURL, MOVE_POUND}, NATURE_CAREFUL, MALE},
    {0xFF},
};

static const struct PokedudeBattlePartyInfo *const sParties[] =
{
    [TTVSCR_BATTLE]   = sParties_Battle,
    [TTVSCR_STATUS]   = sParties_Status,
    [TTVSCR_MATCHUPS] = sParties_Matchups,
    [TTVSCR_CATCHING] = sParties_Catching,
};

struct PokedudeBattlerState
{
    u8 actionIdx;
    u8 moveIdx;
    u8 timer;
};

struct PokedudeVoiceover
{
    bool8 active;
    u8 battler;
    u8 kind;
    u8 state;
    u16 stringId;
    u16 savedBg0Y;
    u32 fadeMask;
    const u8 *text;
    void (*returnFunc)(void);
};

static EWRAM_DATA bool8 sIsPokedudeBattle = FALSE;
static EWRAM_DATA u8 sScript = 0;
static EWRAM_DATA u8 sMessageNo = 0;
static EWRAM_DATA struct PokedudeBattlerState sBattlerStates[POKEDUDE_BATTLERS] = {0};
static EWRAM_DATA struct PokedudeVoiceover sVoiceover = {0};
// the player's own party while the POKé DUDE's is in gPlayerParty (pokefirered used SavePlayerParty, which writes the
// save block's copy; this one stays in RAM), and the save's record-battle flag, which every battle start clears
static EWRAM_DATA struct Pokemon sPartyBackup[PARTY_SIZE] = {0};
static EWRAM_DATA u8 sPartyCountBackup = 0;
static EWRAM_DATA bool8 sDisableRecordBattleBackup = FALSE;

bool32 IsPokedudeBattle(void)
{
    return sIsPokedudeBattle;
}

u8 Pokedude_GetScript(void)
{
    return sScript;
}

bool32 Pokedude_IsVoiceoverActive(void)
{
    return sIsPokedudeBattle && sVoiceover.active;
}

// pokefirered's InitPokedudePartyAndOpponent (and TeachyTvPrepBattle's SavePlayerParty)
void Pokedude_PrepareBattle(u8 script)
{
    const struct PokedudeBattlePartyInfo *data;
    s32 i, j, myIdx = 0, opIdx = 0;

    if (script > TTVSCR_CATCHING)
        script = TTVSCR_BATTLE;
    memcpy(sPartyBackup, gPlayerParty, sizeof(sPartyBackup));
    sPartyCountBackup = gPlayerPartyCount;
    sDisableRecordBattleBackup = gSaveBlock2Ptr->frontier.disableRecordBattle;
    sScript = script;
    sMessageNo = 0;
    memset(sBattlerStates, 0, sizeof(sBattlerStates));
    memset(&sVoiceover, 0, sizeof(sVoiceover));
    gBattleTypeFlags = 0;
    sIsPokedudeBattle = TRUE;

    ZeroPlayerPartyMons();
    ZeroEnemyPartyMons();
    data = sParties[script];
    for (i = 0; data[i].side != 0xFF; i++)
    {
        struct Pokemon *mon;

        if (data[i].side == B_SIDE_PLAYER)
        {
            if (myIdx >= PARTY_SIZE)
                continue;
            mon = &gPlayerParty[myIdx++];
        }
        else
        {
            if (opIdx >= PARTY_SIZE)
                continue;
            mon = &gEnemyParty[opIdx++];
        }
        CreateMonWithGenderNatureLetter(mon, data[i].species, data[i].level, 0, data[i].gender, data[i].nature, 0);
        for (j = 0; j < MAX_MON_MOVES; j++)
            SetMonMoveSlot(mon, data[i].moves[j], j);
    }
    CalculatePlayerPartyCount();
}

// the battle is over (or was quit): the player's own party and the save's flag come back
void Pokedude_EndBattle(void)
{
    if (!sIsPokedudeBattle)
        return;
    memcpy(gPlayerParty, sPartyBackup, sizeof(sPartyBackup));
    gPlayerPartyCount = sPartyCountBackup;
    gSaveBlock2Ptr->frontier.disableRecordBattle = sDisableRecordBattleBackup;
    ZeroEnemyPartyMons();
    sVoiceover.active = FALSE;
    sIsPokedudeBattle = FALSE;
}

// B in the scripted bag or party menu: pokefirered's FreeRestoreBattleData + LoadPlayerParty, then the Teachy TV's menu
void CB2_Pokedude_AbortToTeachyTv(void)
{
    FreeRestoreBattleData();
    Pokedude_EndBattle();
    SetTeachyTvControllerModeToResume();
    SetMainCallback2(CB2_ReturnToTeachyTV);
}

// pokefirered's PokedudeSimulateInputChooseAction / PokedudeSimulateInputChooseMove, for gActiveBattler: the controller
// moves its cursor on MOVE_CURSOR and emits *cursor on CONFIRM
u8 Pokedude_StepInput(bool32 chooseMove, u8 currentCursor, u8 *cursor)
{
    const struct PokedudeInputScript *script;
    struct PokedudeBattlerState *state;
    u8 *idx, length, repeat, battler = gActiveBattler;

    if (battler >= POKEDUDE_BATTLERS)
    {
        *cursor = 0;
        return POKEDUDE_INPUT_CONFIRM;
    }
    state = &sBattlerStates[battler];
    if (chooseMove)
    {
        script = sInputScripts_ChooseMove[sScript];
        length = sInputScriptLength_ChooseMove[sScript];
        idx = &state->moveIdx;
        repeat = 255;
    }
    else
    {
        script = sInputScripts_ChooseAction[sScript];
        length = sInputScriptLength_ChooseAction[sScript];
        idx = &state->actionIdx;
        repeat = 4;
    }
    if (*idx >= length || script[*idx].cursorPos[battler] == repeat)
        *idx = 0;

    if (script[*idx].delay[battler] == state->timer)
    {
        state->timer = 0;
        *cursor = script[*idx].cursorPos[battler];
        (*idx)++;
        if (*idx >= length || script[*idx].cursorPos[battler] == repeat)
            *idx = 0;
        return POKEDUDE_INPUT_CONFIRM;
    }
    if (currentCursor != script[*idx].cursorPos[battler] && script[*idx].delay[battler] / 2 == state->timer)
    {
        *cursor = script[*idx].cursorPos[battler];
        state->timer++;
        return POKEDUDE_INPUT_MOVE_CURSOR;
    }
    state->timer++;
    return POKEDUDE_INPUT_WAIT;
}

// the palettes a comment dims: everything but the message box (BG palette 0); the healthbox kind keeps the POKé DUDE's
// healthbox lit too (pokefirered lit it with palettes of its own)
static u32 GetVoiceoverFadeMask(u8 kind)
{
    u32 mask = PALETTES_ALL & ~1;

    if (kind == VOICEOVER_HEALTHBOX)
    {
        u8 healthbox = gHealthboxSpriteIds[GetBattlerAtPosition(B_POSITION_PLAYER_LEFT)];

        if (healthbox < MAX_SPRITES)
        {
            u8 healthbar = gSprites[healthbox].data[5]; // battle_interface.c hMain_HealthBarSpriteId

            mask &= ~(1u << (16 + gSprites[healthbox].oam.paletteNum));
            if (healthbar < MAX_SPRITES)
                mask &= ~(1u << (16 + gSprites[healthbar].oam.paletteNum));
        }
    }
    return mask;
}

// the controller function while a comment is up: dim, print in the message box, wait for A, undim, then back to the
// controller's run-command function, which runs the command it stopped at (the header is used up by then)
static void Pokedude_VoiceoverStep(void)
{
    switch (sVoiceover.state)
    {
    case 0:
        if (!gPaletteFade.active)
        {
            sVoiceover.fadeMask = GetVoiceoverFadeMask(sVoiceover.kind);
            BeginNormalPaletteFade(sVoiceover.fadeMask, 4, 0, 8, RGB_BLACK);
            sVoiceover.state++;
        }
        break;
    case 1:
        if (!gPaletteFade.active)
        {
            sVoiceover.savedBg0Y = gBattle_BG0_Y;
            gBattle_BG0_Y = 0;
            BattleStringExpandPlaceholdersToDisplayedString(sVoiceover.text);
            BattlePutTextOnWindow(gDisplayedStringBattle, B_WIN_MSG);
            sVoiceover.state++;
        }
        break;
    case 2:
        if (!IsTextPrinterActive(B_WIN_MSG) && JOY_NEW(A_BUTTON))
        {
            PlaySE(SE_SELECT);
            BeginNormalPaletteFade(sVoiceover.fadeMask, 4, 8, 0, RGB_BLACK);
            sVoiceover.state++;
        }
        break;
    case 3:
        if (!gPaletteFade.active)
        {
            if (sVoiceover.stringId == STRINGID_PKMNGAINEDEXP)
            {
                BattleStopLowHpSound();
                PlayBGM(MUS_RG_VICTORY_WILD);
            }
            BattlePutTextOnWindow(gText_EmptyString3, B_WIN_MSG);
            gBattle_BG0_Y = sVoiceover.savedBg0Y;
            sVoiceover.active = FALSE;
            gBattlerControllerFuncs[sVoiceover.battler] = sVoiceover.returnFunc;
        }
        break;
    }
}

// pokefirered's HandlePokedudeVoiceoverEtc, called by the player's and the opponent's run-command function before a
// command runs: TRUE when a comment takes over (the command runs once it is done)
bool32 Pokedude_TryStartVoiceover(void)
{
    const struct PokedudeTextScriptHeader *header;
    u8 cmd = gBattleBufferA[gActiveBattler][0];

    if (!sIsPokedudeBattle || sVoiceover.active || sMessageNo >= sTextScriptLength[sScript])
        return FALSE;
    header = &sTextScripts[sScript][sMessageNo];
    if (cmd != header->btlcmd || gActiveBattler != header->battler)
        return FALSE;
    if (cmd == CONTROLLER_PRINTSTRING && header->stringId != (gBattleBufferA[gActiveBattler][2] | (gBattleBufferA[gActiveBattler][3] << 8)))
        return FALSE;
    sMessageNo++;
    if (header->kind == VOICEOVER_NONE || header->text == NULL)
        return FALSE;
    sVoiceover.active = TRUE;
    sVoiceover.battler = gActiveBattler;
    sVoiceover.kind = header->kind;
    sVoiceover.state = 0;
    sVoiceover.stringId = header->stringId;
    sVoiceover.text = header->text;
    sVoiceover.returnFunc = gBattlerControllerFuncs[gActiveBattler];
    gBattlerControllerFuncs[gActiveBattler] = Pokedude_VoiceoverStep;
    return TRUE;
}
