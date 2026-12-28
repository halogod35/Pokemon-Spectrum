#include <stdio.h> // MP: BUG-006 (snprintf for the refusal reasons)
#include <string.h> // MP: PS-121 (memset / memcpy in the direct battle message path)
#include "global.h"
#include "battle.h"
#include "battle_ai_script_commands.h"
#include "battle_anim.h"
#include "battle_controllers.h"
#include "battle_message.h"
#include "cable_club.h"
#include "link.h"
#include "link_rfu.h"
#include "party_menu.h"
#include "recorded_battle.h"
#include "task.h"
#include "util.h"
#include "constants/abilities.h"
#include "constants/battle_string_ids.h" // MP: PS-047 (link message checks)
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/party_menu.h" // MP: PS-122 (the party menu kinds of CHOOSEPOKEMON)
#include "constants/songs.h"
#include "mp/mp.h" // MP: PS-047 link receive-path hardening

static EWRAM_DATA u8 sLinkSendTaskId = 0;
static EWRAM_DATA u8 sLinkReceiveTaskId = 0;
static EWRAM_DATA u8 sUnused = 0; // Debug? Never read
EWRAM_DATA struct UnusedControllerStruct gUnusedControllerStruct = {}; // Debug? Unused code that writes to it, never read
static EWRAM_DATA u8 sBattleBuffersTransferData[0x100] = {};

static void CreateTasksForSendRecvLinkBuffers(void);
static void InitLinkBtlControllers(void);
static void InitSinglePlayerBtlControllers(void);
static void SetBattlePartyIds(void);
static void Task_HandleSendLinkBuffersData(u8 taskId);
static void Task_HandleCopyReceivedLinkBuffersData(u8 taskId);

void HandleLinkBattleSetup(void)
{
    if (gBattleTypeFlags & BATTLE_TYPE_LINK)
    {
        if (gWirelessCommType)
            SetWirelessCommType1();
        if (!gReceivedRemoteLinkPlayers)
            OpenLink();
        CreateTask(Task_WaitForLinkPlayerConnection, 0);
        CreateTasksForSendRecvLinkBuffers();
    }
}

void SetUpBattleVarsAndBirchZigzagoon(void)
{
    s32 i;

    gBattleMainFunc = BeginBattleIntroDummy;

    for (i = 0; i < MAX_BATTLERS_COUNT; i++)
    {
        gBattlerControllerFuncs[i] = BattleControllerDummy;
        gBattlerPositions[i] = 0xFF;
        gActionSelectionCursor[i] = 0;
        gMoveSelectionCursor[i] = 0;
    }

    HandleLinkBattleSetup();
    gBattleControllerExecFlags = 0;
    ClearBattleAnimationVars();
    ClearBattleMonForms();
// UB: at the start of a battle CheckMoveLimitations is called with gActiveBattler 
// from the previous battle, which can lead to multiple arrays being accessed out of bounds
#ifdef UBFIX
    gActiveBattler = 0;
#endif
    BattleAI_HandleItemUseBeforeAISetup(0xF);

    if (gBattleTypeFlags & BATTLE_TYPE_FIRST_BATTLE)
    {
        ZeroEnemyPartyMons();
        CreateMon(&gEnemyParty[0], SPECIES_ZIGZAGOON, 2, USE_RANDOM_IVS, 0, 0, OT_ID_PLAYER_ID, 0);
        i = 0;
        SetMonData(&gEnemyParty[0], MON_DATA_HELD_ITEM, &i);
    }

    // Below are never read
    gUnusedFirstBattleVar1 = 0;
    gUnusedFirstBattleVar2 = 0;
}

void InitBattleControllers(void)
{
    s32 i;

    if (!(gBattleTypeFlags & BATTLE_TYPE_RECORDED))
        RecordedBattle_Init(B_RECORD_MODE_RECORDING);
    else
        RecordedBattle_Init(B_RECORD_MODE_PLAYBACK);

    if (!(gBattleTypeFlags & BATTLE_TYPE_RECORDED))
        RecordedBattle_SaveParties();

    if (gBattleTypeFlags & BATTLE_TYPE_LINK)
        InitLinkBtlControllers();
    else
        InitSinglePlayerBtlControllers();

    SetBattlePartyIds();

    if (!(gBattleTypeFlags & BATTLE_TYPE_MULTI))
    {
        for (i = 0; i < gBattlersCount; i++)
            BufferBattlePartyCurrentOrderBySide(i, 0);
    }

    for (i = 0; i < sizeof(gBattleStruct->tvMovePoints); i++)
        *((u8 *)(&gBattleStruct->tvMovePoints) + i) = 0;

    for (i = 0; i < sizeof(gBattleStruct->tv); i++)
        *((u8 *)(&gBattleStruct->tv) + i) = 0;
}

static void InitSinglePlayerBtlControllers(void)
{
    s32 i;

    if (gBattleTypeFlags & BATTLE_TYPE_INGAME_PARTNER)
    {
        gBattleMainFunc = BeginBattleIntro;

        if (gBattleTypeFlags & BATTLE_TYPE_RECORDED)
        {
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedPlayer;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToPlayerPartner;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;
        }
        else
        {
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToPlayerPartner;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;
        }

        gBattlersCount = MAX_BATTLERS_COUNT;

        BufferBattlePartyCurrentOrderBySide(0, 0);
        BufferBattlePartyCurrentOrderBySide(1, 0);
        BufferBattlePartyCurrentOrderBySide(2, 1);
        BufferBattlePartyCurrentOrderBySide(3, 1);

        gBattlerPartyIndexes[0] = 0;
        gBattlerPartyIndexes[1] = 0;
        gBattlerPartyIndexes[2] = 3;
        gBattlerPartyIndexes[3] = 3;
    }
    else if (!(gBattleTypeFlags & BATTLE_TYPE_DOUBLE))
    {
        gBattleMainFunc = BeginBattleIntro;

        if (gBattleTypeFlags & BATTLE_TYPE_SAFARI)
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToSafari;
        else if (gBattleTypeFlags & BATTLE_TYPE_WALLY_TUTORIAL)
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToWally;
        else
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;

        gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

        gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
        gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

        gBattlersCount = 2;

        if (gBattleTypeFlags & BATTLE_TYPE_RECORDED)
        {
            if (gBattleTypeFlags & BATTLE_TYPE_RECORDED_LINK)
            {
                if (gBattleTypeFlags & BATTLE_TYPE_RECORDED_IS_MASTER)
                {
                    gBattleMainFunc = BeginBattleIntro;

                    gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedPlayer;
                    gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

                    gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToRecordedOpponent;
                    gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

                    gBattlersCount = 2;
                }
                else // see how the banks are switched
                {
                    gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToRecordedPlayer;
                    gBattlerPositions[B_BATTLER_1] = B_POSITION_PLAYER_LEFT;

                    gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedOpponent;
                    gBattlerPositions[B_BATTLER_0] = B_POSITION_OPPONENT_LEFT;

                    gBattlersCount = 2;
                }
            }
            else
            {
                gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

                gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
                gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;
            }
        }
    }
    else
    {
        gBattleMainFunc = BeginBattleIntro;

        gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;
        gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

        gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
        gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

        gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToPlayer;
        gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

        gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
        gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;

        gBattlersCount = MAX_BATTLERS_COUNT;

        if (gBattleTypeFlags & BATTLE_TYPE_RECORDED)
        {
            if (gBattleTypeFlags & BATTLE_TYPE_MULTI && gBattleTypeFlags & BATTLE_TYPE_BATTLE_TOWER)
            {
                gBattleMainFunc = BeginBattleIntro;

                gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

                gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
                gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

                gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

                gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
                gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;

                gBattlersCount = MAX_BATTLERS_COUNT;

                BufferBattlePartyCurrentOrderBySide(0, 0);
                BufferBattlePartyCurrentOrderBySide(1, 0);
                BufferBattlePartyCurrentOrderBySide(2, 1);
                BufferBattlePartyCurrentOrderBySide(3, 1);

                gBattlerPartyIndexes[0] = 0;
                gBattlerPartyIndexes[1] = 0;
                gBattlerPartyIndexes[2] = 3;
                gBattlerPartyIndexes[3] = 3;
            }
            else if (gBattleTypeFlags & BATTLE_TYPE_MULTI)
            {
                u8 multiplayerId;

                for (multiplayerId = gRecordedBattleMultiplayerId, i = 0; i < MAX_LINK_PLAYERS; i++)
                {
                    switch (gLinkPlayers[i].id)
                    {
                    case 0:
                    case 3:
                        BufferBattlePartyCurrentOrderBySide(gLinkPlayers[i].id, 0);
                        break;
                    case 1:
                    case 2:
                        BufferBattlePartyCurrentOrderBySide(gLinkPlayers[i].id, 1);
                        break;
                    }

                    if (i == multiplayerId)
                    {
                        gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToRecordedPlayer;
                        switch (gLinkPlayers[i].id)
                        {
                        case 0:
                        case 3:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_LEFT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                            break;
                        case 1:
                        case 2:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_RIGHT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                            break;
                        }
                    }
                    else if ((!(gLinkPlayers[i].id & 1) && !(gLinkPlayers[multiplayerId].id & 1))
                            || ((gLinkPlayers[i].id & 1) && (gLinkPlayers[multiplayerId].id & 1)))
                    {
                        gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToRecordedPlayer;
                        switch (gLinkPlayers[i].id)
                        {
                        case 0:
                        case 3:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_LEFT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                            break;
                        case 1:
                        case 2:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_RIGHT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                            break;
                        }
                    }
                    else
                    {
                        gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToRecordedOpponent;
                        switch (gLinkPlayers[i].id)
                        {
                        case 0:
                        case 3:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_OPPONENT_LEFT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                            break;
                        case 1:
                        case 2:
                            gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_OPPONENT_RIGHT;
                            gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                            break;
                        }
                    }
                }
            }
            else if (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)
            {
                gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

                gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

                if (gBattleTypeFlags & BATTLE_TYPE_RECORDED_LINK)
                {
                  gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToRecordedOpponent;
                  gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

                  gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToRecordedOpponent;
                  gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;
                }
                else
                {
                  gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
                  gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

                  gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
                  gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;
                }
            }
            else
            {
                gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_1] = B_POSITION_PLAYER_LEFT;

                gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToRecordedPlayer;
                gBattlerPositions[B_BATTLER_3] = B_POSITION_PLAYER_RIGHT;

                if (gBattleTypeFlags & BATTLE_TYPE_RECORDED_LINK)
                {
                    gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToRecordedOpponent;
                    gBattlerPositions[B_BATTLER_0] = B_POSITION_OPPONENT_LEFT;

                    gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToRecordedOpponent;
                    gBattlerPositions[B_BATTLER_2] = B_POSITION_OPPONENT_RIGHT;
                }
                else
                {
                    gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToOpponent;
                    gBattlerPositions[B_BATTLER_0] = B_POSITION_OPPONENT_LEFT;

                    gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToOpponent;
                    gBattlerPositions[B_BATTLER_2] = B_POSITION_OPPONENT_RIGHT;
                }
            }
        }
    }
}

static void InitLinkBtlControllers(void)
{
    s32 i;
    u8 multiplayerId;

    if (!(gBattleTypeFlags & BATTLE_TYPE_DOUBLE))
    {
        if (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)
        {
            gBattleMainFunc = BeginBattleIntro;

            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlersCount = 2;
        }
        else
        {
            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_OPPONENT_LEFT;

            gBattlersCount = 2;
        }
    }
    else if (!(gBattleTypeFlags & BATTLE_TYPE_MULTI) && gBattleTypeFlags & BATTLE_TYPE_DOUBLE)
    {
        if (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)
        {
            gBattleMainFunc = BeginBattleIntro;

            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;

            gBattlersCount = MAX_BATTLERS_COUNT;
        }
        else
        {
            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_OPPONENT_RIGHT;

            gBattlersCount = MAX_BATTLERS_COUNT;
        }
    }
    else if (gBattleTypeFlags & BATTLE_TYPE_BATTLE_TOWER)
    {
        if (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)
        {
            gBattleMainFunc = BeginBattleIntro;

            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToLinkPartner;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToOpponent;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;

            gBattlersCount = MAX_BATTLERS_COUNT;
        }
        else
        {
            gBattlerControllerFuncs[B_BATTLER_0] = SetControllerToLinkPartner;
            gBattlerPositions[B_BATTLER_0] = B_POSITION_PLAYER_LEFT;

            gBattlerControllerFuncs[B_BATTLER_1] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_1] = B_POSITION_OPPONENT_LEFT;

            gBattlerControllerFuncs[B_BATTLER_2] = SetControllerToPlayer;
            gBattlerPositions[B_BATTLER_2] = B_POSITION_PLAYER_RIGHT;

            gBattlerControllerFuncs[B_BATTLER_3] = SetControllerToLinkOpponent;
            gBattlerPositions[B_BATTLER_3] = B_POSITION_OPPONENT_RIGHT;

            gBattlersCount = MAX_BATTLERS_COUNT;
        }

        BufferBattlePartyCurrentOrderBySide(0, 0);
        BufferBattlePartyCurrentOrderBySide(1, 0);
        BufferBattlePartyCurrentOrderBySide(2, 1);
        BufferBattlePartyCurrentOrderBySide(3, 1);
        gBattlerPartyIndexes[0] = 0;
        gBattlerPartyIndexes[1] = 0;
        gBattlerPartyIndexes[2] = 3;
        gBattlerPartyIndexes[3] = 3;
    }
    else
    {
        multiplayerId = GetMultiplayerId();

        if (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)
            gBattleMainFunc = BeginBattleIntro;

        for (i = 0; i < MAX_LINK_PLAYERS; i++)
        {
            switch (gLinkPlayers[i].id)
            {
            case 0:
            case 3:
                BufferBattlePartyCurrentOrderBySide(gLinkPlayers[i].id, 0);
                break;
            case 1:
            case 2:
                BufferBattlePartyCurrentOrderBySide(gLinkPlayers[i].id, 1);
                break;
            }

            if (i == multiplayerId)
            {
                gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToPlayer;
                switch (gLinkPlayers[i].id)
                {
                case 0:
                case 3:
                    gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_LEFT;
                    gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                    break;
                case 1:
                case 2:
                    gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_RIGHT;
                    gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                    break;
                }
            }
            else
            {
                if ((!(gLinkPlayers[i].id & 1) && !(gLinkPlayers[multiplayerId].id & 1))
                 || ((gLinkPlayers[i].id & 1) && (gLinkPlayers[multiplayerId].id & 1)))
                {
                    gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToLinkPartner;
                    switch (gLinkPlayers[i].id)
                    {
                    case 0:
                    case 3:
                        gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_LEFT;
                        gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                        break;
                    case 1:
                    case 2:
                        gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_PLAYER_RIGHT;
                        gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                        break;
                    }
                }
                else
                {
                    gBattlerControllerFuncs[gLinkPlayers[i].id] = SetControllerToLinkOpponent;
                    switch (gLinkPlayers[i].id)
                    {
                    case 0:
                    case 3:
                        gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_OPPONENT_LEFT;
                        gBattlerPartyIndexes[gLinkPlayers[i].id] = 0;
                        break;
                    case 1:
                    case 2:
                        gBattlerPositions[gLinkPlayers[i].id] = B_POSITION_OPPONENT_RIGHT;
                        gBattlerPartyIndexes[gLinkPlayers[i].id] = 3;
                        break;
                    }
                }
            }
        }

        gBattlersCount = MAX_BATTLERS_COUNT;
    }
}

static void SetBattlePartyIds(void)
{
    s32 i, j;

    if (!(gBattleTypeFlags & BATTLE_TYPE_MULTI))
    {
        for (i = 0; i < gBattlersCount; i++)
        {
            for (j = 0; j < PARTY_SIZE; j++)
            {
                if (i < 2)
                {
                    if (GET_BATTLER_SIDE2(i) == B_SIDE_PLAYER)
                    {
                        if (GetMonData(&gPlayerParty[j], MON_DATA_HP) != 0
                         && GetMonData(&gPlayerParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_NONE
                         && GetMonData(&gPlayerParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_EGG
                         && !GetMonData(&gPlayerParty[j], MON_DATA_IS_EGG))
                        {
                            gBattlerPartyIndexes[i] = j;
                            break;
                        }
                    }
                    else
                    {
                        if (GetMonData(&gEnemyParty[j], MON_DATA_HP) != 0
                         && GetMonData(&gEnemyParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_NONE
                         && GetMonData(&gEnemyParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_EGG
                         && !GetMonData(&gEnemyParty[j], MON_DATA_IS_EGG))
                        {
                            gBattlerPartyIndexes[i] = j;
                            break;
                        }
                    }
                }
                else
                {
                    if (GET_BATTLER_SIDE2(i) == B_SIDE_PLAYER)
                    {
                        if (GetMonData(&gPlayerParty[j], MON_DATA_HP) != 0
                         && GetMonData(&gPlayerParty[j], MON_DATA_SPECIES) != SPECIES_NONE  // Probably a typo by Game Freak. The rest use SPECIES2.
                         && GetMonData(&gPlayerParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_EGG
                         && !GetMonData(&gPlayerParty[j], MON_DATA_IS_EGG)
                         && gBattlerPartyIndexes[i - 2] != j)
                        {
                            gBattlerPartyIndexes[i] = j;
                            break;
                        }
                    }
                    else
                    {
                        if (GetMonData(&gEnemyParty[j], MON_DATA_HP) != 0
                         && GetMonData(&gEnemyParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_NONE
                         && GetMonData(&gEnemyParty[j], MON_DATA_SPECIES_OR_EGG) != SPECIES_EGG
                         && !GetMonData(&gEnemyParty[j], MON_DATA_IS_EGG)
                         && gBattlerPartyIndexes[i - 2] != j)
                        {
                            gBattlerPartyIndexes[i] = j;
                            break;
                        }
                    }
                }
            }
        }

        if (gBattleTypeFlags & BATTLE_TYPE_TWO_OPPONENTS)
            gBattlerPartyIndexes[1] = 0, gBattlerPartyIndexes[3] = 3;
    }
}

static void PrepareBufferDataTransfer(u8 bufferId, u8 *data, u16 size)
{
    s32 i;

    if (gBattleTypeFlags & BATTLE_TYPE_LINK)
    {
        PrepareBufferDataTransferLink(bufferId, size, data);
    }
    else
    {
        switch (bufferId)
        {
        case B_COMM_TO_CONTROLLER:
            for (i = 0; i < size; data++, i++)
                gBattleBufferA[gActiveBattler][i] = *data;
            break;
        case B_COMM_TO_ENGINE:
            for (i = 0; i < size; data++, i++)
                gBattleBufferB[gActiveBattler][i] = *data;
            break;
        }
    }
}

#define tInitialDelayTimer      data[10]
#define tState                  data[11]
#define tCurrentBlock_WrapFrom  data[12]
#define tBlockSendDelayTimer    data[13]
#define tCurrentBlock_End       data[14]
#define tCurrentBlock_Start     data[15]
//
// Inbound communications are stored in one buffer; outbound communications
// in another. Both buffers work pretty similarly: the next message will be
// written into the buffer after the previous message (with 4-byte alignment),
// unless we're too close to the end of the buffer, in which case we jump back
// to the start.
//
// Regarding the task variable names above: these variables are altered in-
// place, so the precise operational definition of "current" depends on when
// the variables are being accessed. When data is present in the send and
// receive buffers, "current" refers to the most recently received message;
// but when a message is actually being placed in the buffers, "current"
// refers to the previous message, until such time that we finish updating it
// to refer to the new message.

static void CreateTasksForSendRecvLinkBuffers(void)
{
    sLinkSendTaskId = CreateTask(Task_HandleSendLinkBuffersData, 0);
    gTasks[sLinkSendTaskId].tState                 = 0;
    gTasks[sLinkSendTaskId].tCurrentBlock_WrapFrom = 0;
    gTasks[sLinkSendTaskId].tBlockSendDelayTimer   = 0;
    gTasks[sLinkSendTaskId].tCurrentBlock_End      = 0;
    gTasks[sLinkSendTaskId].tCurrentBlock_Start    = 0;

    sLinkReceiveTaskId = CreateTask(Task_HandleCopyReceivedLinkBuffersData, 0);
    gTasks[sLinkReceiveTaskId].tCurrentBlock_WrapFrom = 0;
    gTasks[sLinkReceiveTaskId].tBlockSendDelayTimer   = 0; // not used by "receive" task
    gTasks[sLinkReceiveTaskId].tCurrentBlock_End      = 0;
    gTasks[sLinkReceiveTaskId].tCurrentBlock_Start    = 0;

    sUnused = 0;
    MP_BattleHostRunBegin(FALSE); // MP: PS-122 off until both games agree (CB2_HandleStartBattle)
}

enum
{
    LINK_BUFF_BUFFER_ID,
    LINK_BUFF_ACTIVE_BATTLER,
    LINK_BUFF_ATTACKER,
    LINK_BUFF_TARGET,
    LINK_BUFF_SIZE_LO,
    LINK_BUFF_SIZE_HI,
    LINK_BUFF_ABSENT_BATTLER_FLAGS,
    LINK_BUFF_EFFECT_BATTLER,
    LINK_BUFF_DATA,
};

// MP: PS-122. The host runs the battle (protocol.md 6.12 "Host-run battles"). Emerald's battle
// engine already runs only on the link master; the slave only runs controllers on the master's
// commands. What made every command a network round trip is the lockstep: the master's engine
// waits until every player's controller said CONTROLLER_IS_DONE. With step 2 on, the master
// waits for the other player only where it needs it: before reading an answer (the reply
// commands below), when the other player is MP_HOST_RUN_WINDOW commands behind, and before the
// battle ends (Cmd_endlinkbattle). The other player plays the stream back at its own pace, with
// the master's concurrency (the mask in the buffer-id byte) and never two commands on one
// controller. Off (the default for every other battle, or --mp-battle-lockstep on either game),
// nothing below changes anything: the PS-121 lockstep path.
#define MP_HOST_RUN_CMD_KEEP    (4 + sizeof(struct ChooseMoveStruct)) // what the reply checks read
#define MP_HOST_RUN_BATCH       16  // messages the copy task may take in one frame (one command at most)

static struct
{
    bool8 on;
    u8 handed[MAX_BATTLERS_COUNT];  // commands handed to this game's controller of the battler
    u8 acked[MAX_BATTLERS_COUNT];   // master: the other player's last acknowledged command
    u8 busy;                        // this game's controllers playing a command (bit = battler)
    u8 lastCmd[MAX_BATTLERS_COUNT][MP_HOST_RUN_CMD_KEEP]; // master: the battler's last command
    u32 streamed;                   // master: commands that did not wait for the other player
    u32 waited;                     // master: commands that waited (answers, the battle end)
    u32 windowWaits;                // master: commands that waited because of the window
    u32 gateWaits;                  // slave: frames a command waited for a controller of ours
} sMpHostRun;

#define MP_HOST_RUN_MASTER() (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)

// Commands whose handling on the other player's game the master's engine needs before it goes
// on: the answers (gBattleBufferB), and the end of the battle. Everything else is presentation
// (all of its data is in the command) and streams. Unknown commands wait (lockstep).
static bool8 MpHostRunNeedsOtherPlayer(u8 cmd)
{
    switch (cmd)
    {
    case CONTROLLER_SETMONDATA:
    case CONTROLLER_LOADMONSPRITE:
    case CONTROLLER_SWITCHINANIM:
    case CONTROLLER_RETURNMONTOBALL:
    case CONTROLLER_DRAWTRAINERPIC:
    case CONTROLLER_TRAINERSLIDE:
    case CONTROLLER_TRAINERSLIDEBACK:
    case CONTROLLER_FAINTANIMATION:
    case CONTROLLER_BALLTHROWANIM:
    case CONTROLLER_MOVEANIMATION:
    case CONTROLLER_PRINTSTRING:
    case CONTROLLER_PRINTSTRINGPLAYERONLY:
    case CONTROLLER_HEALTHBARUPDATE:
    case CONTROLLER_STATUSICONUPDATE:
    case CONTROLLER_STATUSANIMATION:
    case CONTROLLER_HITANIMATION:
    case CONTROLLER_CANTSWITCH:
    case CONTROLLER_PLAYSE:
    case CONTROLLER_PLAYFANFAREORBGM:
    case CONTROLLER_FAINTINGCRY:
    case CONTROLLER_INTROSLIDE:
    case CONTROLLER_INTROTRAINERBALLTHROW:
    case CONTROLLER_DRAWPARTYSTATUSSUMMARY:
    case CONTROLLER_HIDEPARTYSTATUSSUMMARY:
    case CONTROLLER_ENDBOUNCE:
    case CONTROLLER_SPRITEINVISIBILITY:
    case CONTROLLER_BATTLEANIMATION:
    case CONTROLLER_LINKSTANDBYMSG:
    case CONTROLLER_RESETACTIONMOVESELECTION:
        return FALSE;
    default:
        return TRUE;
    }
}

static u8 MpHostRunOtherPlayer(void)
{
    return GetMultiplayerId() ^ 1; // step 2 is on only with two link players (0 = the master)
}

static u32 MpHostRunBehind(void)
{
    u32 i, n = 0;

    for (i = 0; i < MAX_BATTLERS_COUNT; i++)
        n += (u8)(sMpHostRun.handed[i] - sMpHostRun.acked[i]);
    return n;
}

void MP_BattleHostRunBegin(bool8 on)
{
    memset(&sMpHostRun, 0, sizeof(sMpHostRun));
    sMpHostRun.on = on ? TRUE : FALSE;
}

bool8 MP_BattleHostRunActive(void)
{
    return sMpHostRun.on;
}

bool8 MP_BattleHostRunDecide(u16 mine, u16 theirs, u32 battleTypeFlags, u8 linkPlayers)
{
    if (!(mine & MP_HOST_RUN_HEADER_BIT) || !(theirs & MP_HOST_RUN_HEADER_BIT))
        return FALSE;
    if (linkPlayers != 2 || !(battleTypeFlags & BATTLE_TYPE_LINK))
        return FALSE;
    if (battleTypeFlags & (BATTLE_TYPE_MULTI | BATTLE_TYPE_BATTLE_TOWER | BATTLE_TYPE_RECORDED
                         | BATTLE_TYPE_RECORDED_LINK | BATTLE_TYPE_INGAME_PARTNER | BATTLE_TYPE_TWO_OPPONENTS))
        return FALSE;
    return TRUE;
}

bool8 MP_BattleHostRunCaughtUp(void)
{
    if (!sMpHostRun.on || !MP_HOST_RUN_MASTER())
        return TRUE;
    return MpHostRunBehind() == 0;
}

// Slave: the command for `battler` waits while that controller of ours still plays one, or
// while a controller the master had finished when it sent this command still plays here
// (`mask` = the battlers the master had busy then; those may run alongside, as on the master).
static bool8 MpHostRunSlaveMustWait(u8 battler, u8 mask)
{
    if (!sMpHostRun.on || MP_HOST_RUN_MASTER())
        return FALSE;
    if (sMpHostRun.busy & (gBitTable[battler] | (~mask & 0xF)))
    {
        sMpHostRun.gateWaits++;
        return TRUE;
    }
    return FALSE;
}

// A command was handed to our controller of `battler` (after MarkBattlerReceivedLinkData).
// Master: keep the other player's bit only if the engine needs that player here.
static void MpHostRunOnHandOver(u8 battler, bool8 otherWasWaitedFor)
{
    if (!sMpHostRun.on)
        return;
    sMpHostRun.handed[battler]++;
    sMpHostRun.busy |= gBitTable[battler];
    if (!MP_HOST_RUN_MASTER())
        return;
    memcpy(sMpHostRun.lastCmd[battler], gBattleBufferA[battler], MP_HOST_RUN_CMD_KEEP);
    if (MpHostRunNeedsOtherPlayer(gBattleBufferA[battler][0]))
    {
        sMpHostRun.waited++;
        return;
    }
    if (MpHostRunBehind() > MP_HOST_RUN_WINDOW)
    {
        sMpHostRun.windowWaits++;
        return;
    }
    sMpHostRun.streamed++;
    if (!otherWasWaitedFor)
        MARK_BATTLE_CONTROLLER_IDLE_FOR_PLAYER(battler, MpHostRunOtherPlayer());
}

// Master: the other player's CONTROLLER_IS_DONE for `battler`, stamped with how many commands
// for that battler it had then. FALSE = a number we never sent (refused).
static bool8 MpHostRunOnOtherDone(u8 battler, u8 seq)
{
    if ((s8)(seq - sMpHostRun.handed[battler]) > 0)
        return FALSE;
    if ((s8)(seq - sMpHostRun.acked[battler]) > 0)
        sMpHostRun.acked[battler] = seq;
    if (sMpHostRun.acked[battler] == sMpHostRun.handed[battler])
        MARK_BATTLE_CONTROLLER_IDLE_FOR_PLAYER(battler, MpHostRunOtherPlayer());
    return TRUE;
}

static char sMpHostRunReason[112];

#define HR_REFUSE(...) do { snprintf(sMpHostRunReason, sizeof(sMpHostRunReason), __VA_ARGS__); return sMpHostRunReason; } while (0)

// Where a battle message from link id `who` enters the ring: what the peer may send at all.
static const char *MpHostRunSenderProblem(u8 who, const u8 *msg)
{
    u8 bufferId = msg[LINK_BUFF_BUFFER_ID] & 0xF;
    u8 battler = msg[LINK_BUFF_ACTIVE_BATTLER];

    if (!sMpHostRun.on || who == GetMultiplayerId())
        return NULL; // ours, back from the bus
    if (bufferId == B_COMM_TO_CONTROLLER)
    {
        if (MP_HOST_RUN_MASTER())
            HR_REFUSE("host-run: a controller command from the other player (link id %u)", (unsigned)who);
        return NULL;
    }
    if (msg[LINK_BUFF_BUFFER_ID] >> 4)
        HR_REFUSE("host-run: buffer id byte 0x%02X (link id %u)", (unsigned)msg[LINK_BUFF_BUFFER_ID], (unsigned)who);
    if (battler >= MAX_BATTLERS_COUNT)
        return NULL; // the copy task's R4 check refuses it
    if (bufferId == B_COMM_TO_ENGINE)
    {
        if (msg[LINK_BUFF_DATA] != CONTROLLER_DATATRANSFER && GetBattlerSide(battler) != B_SIDE_OPPONENT)
            HR_REFUSE("host-run: answer %u for battler %u, not the sender's (link id %u)", (unsigned)msg[LINK_BUFF_DATA], (unsigned)battler, (unsigned)who);
        return NULL;
    }
    if (bufferId == B_COMM_CONTROLLER_IS_DONE)
    {
        if (msg[LINK_BUFF_DATA] != who)
            HR_REFUSE("host-run: controller-done for player %u from link id %u", (unsigned)msg[LINK_BUFF_DATA], (unsigned)who);
        return NULL;
    }
    HR_REFUSE("host-run: buffer id %u (link id %u)", (unsigned)bufferId, (unsigned)who);
}

static bool8 MpHostRunMonCanEnter(struct Pokemon *party, u8 id)
{
    u16 species = GetMonData(&party[id], MON_DATA_SPECIES_OR_EGG);

    return species != SPECIES_NONE && species != SPECIES_EGG && !GetMonData(&party[id], MON_DATA_IS_EGG)
        && GetMonData(&party[id], MON_DATA_HP) != 0;
}

// Master: an answer from the other player for its battler `battler` (any but DATATRANSFER),
// checked against the question (the battler's last command). NULL = legal. Honest games only
// send what their menus allow; a 0-PP move is legal (the engine says so and asks again).
static const char *MpHostRunAnswerProblem(u8 battler, const u8 *reply)
{
    const u8 *cmd = sMpHostRun.lastCmd[battler];
    struct ChooseMoveStruct moves;
    struct Pokemon *party;
    u8 kind, id;

    switch (cmd[0])
    {
    case CONTROLLER_CHOOSEACTION:
        if (reply[0] != CONTROLLER_TWORETURNVALUES)
            HR_REFUSE("host-run: answer %u to CHOOSEACTION (battler %u)", (unsigned)reply[0], (unsigned)battler);
        switch (reply[1])
        {
        case B_ACTION_USE_MOVE:
        case B_ACTION_USE_ITEM: // the engine answers "items can't be used now" in a link battle
        case B_ACTION_SWITCH:
        case B_ACTION_RUN:      // a forfeit in a link battle
            return NULL;
        case B_ACTION_CANCEL_PARTNER:
            if (gBattleTypeFlags & BATTLE_TYPE_DOUBLE)
                return NULL;
            break;
        }
        HR_REFUSE("host-run: action %u (battler %u)", (unsigned)reply[1], (unsigned)battler);
    case CONTROLLER_CHOOSEMOVE:
        if (reply[0] != CONTROLLER_TWORETURNVALUES)
            HR_REFUSE("host-run: answer %u to CHOOSEMOVE (battler %u)", (unsigned)reply[0], (unsigned)battler);
        if (reply[1] != B_ACTION_EXEC_SCRIPT)
            HR_REFUSE("host-run: move answer action %u (battler %u)", (unsigned)reply[1], (unsigned)battler);
        if ((reply[2] | (reply[3] << 8)) == 0xFFFF)
            return NULL; // back to the action menu
        memcpy(&moves, &cmd[4], sizeof(moves));
        if (reply[2] >= MAX_MON_MOVES || moves.moves[reply[2]] == MOVE_NONE)
            HR_REFUSE("host-run: move slot %u without a move (battler %u)", (unsigned)reply[2], (unsigned)battler);
        return NULL;
    case CONTROLLER_CHOOSEPOKEMON:
        if (reply[0] != CONTROLLER_CHOSENMONRETURNVALUE)
            HR_REFUSE("host-run: answer %u to CHOOSEPOKEMON (battler %u)", (unsigned)reply[0], (unsigned)battler);
        kind = cmd[1] & 0xF;
        id = reply[1];
        if (id == PARTY_SIZE)
        {
            if (kind == PARTY_ACTION_SEND_OUT)
                HR_REFUSE("host-run: no Pokemon chosen for a send-out (battler %u)", (unsigned)battler);
            return NULL;
        }
        if (kind == PARTY_ACTION_CANT_SWITCH || kind == PARTY_ACTION_ABILITY_PREVENTS)
            HR_REFUSE("host-run: a switch the menu does not allow (kind %u, battler %u)", (unsigned)kind, (unsigned)battler);
        party = (GetBattlerSide(battler) == B_SIDE_PLAYER) ? gPlayerParty : gEnemyParty;
        if (id >= PARTY_SIZE || !MpHostRunMonCanEnter(party, id))
            HR_REFUSE("host-run: party slot %u cannot battle (battler %u)", (unsigned)id, (unsigned)battler);
        if (id == gBattlerPartyIndexes[battler]
         || ((gBattleTypeFlags & BATTLE_TYPE_DOUBLE) && id == gBattlerPartyIndexes[BATTLE_PARTNER(battler)])
         || id == cmd[2])
            HR_REFUSE("host-run: party slot %u is in battle or already chosen (battler %u)", (unsigned)id, (unsigned)battler);
        return NULL;
    case CONTROLLER_YESNOBOX:
    case CONTROLLER_TWORETURNVALUES:
    case CONTROLLER_EXPUPDATE:
        if (reply[0] == CONTROLLER_TWORETURNVALUES)
            return NULL;
        break;
    case CONTROLLER_CHOSENMONRETURNVALUE:
        if (reply[0] == CONTROLLER_CHOSENMONRETURNVALUE)
            return NULL;
        break;
    case CONTROLLER_OPENBAG:
    case CONTROLLER_ONERETURNVALUE:
        if (reply[0] == CONTROLLER_ONERETURNVALUE)
            return NULL;
        break;
    case CONTROLLER_ONERETURNVALUE_DUPLICATE:
        if (reply[0] == CONTROLLER_ONERETURNVALUE_DUPLICATE)
            return NULL;
        break;
    }
    HR_REFUSE("host-run: answer %u, but the last question to battler %u was %u", (unsigned)reply[0], (unsigned)battler, (unsigned)cmd[0]);
}

#undef HR_REFUSE

// MP: PS-122, --mp-selftest only: the counters.
void MP_BattleHostRunSelftestInfo(struct MpHostRunInfo *info)
{
    info->on = sMpHostRun.on;
    info->behind = MpHostRunBehind();
    info->busy = sMpHostRun.busy;
    info->streamed = sMpHostRun.streamed;
    info->waited = sMpHostRun.waited;
    info->windowWaits = sMpHostRun.windowWaits;
    info->gateWaits = sMpHostRun.gateWaits;
}

// We want to send a message. Place it into the "send" buffer.
// First argument is a BATTLELINKCOMMTYPE_...
void PrepareBufferDataTransferLink(u8 bufferId, u16 size, u8 *data)
{
    s32 alignedSize;
    s32 i;

    alignedSize = size - size % 4 + 4;
    if (gTasks[sLinkSendTaskId].tCurrentBlock_End + alignedSize + LINK_BUFF_DATA + 1 > BATTLE_BUFFER_LINK_SIZE)
    {
        gTasks[sLinkSendTaskId].tCurrentBlock_WrapFrom = gTasks[sLinkSendTaskId].tCurrentBlock_End;
        gTasks[sLinkSendTaskId].tCurrentBlock_End      = 0;
    }

    #define BYTE_TO_SEND(offset) \
        gLinkBattleSendBuffer[gTasks[sLinkSendTaskId].tCurrentBlock_End + offset]

    BYTE_TO_SEND(LINK_BUFF_BUFFER_ID)            = bufferId;
    BYTE_TO_SEND(LINK_BUFF_ACTIVE_BATTLER)       = gActiveBattler;
    BYTE_TO_SEND(LINK_BUFF_ATTACKER)             = gBattlerAttacker;
    BYTE_TO_SEND(LINK_BUFF_TARGET)               = gBattlerTarget;
    BYTE_TO_SEND(LINK_BUFF_SIZE_LO)              = alignedSize;
    BYTE_TO_SEND(LINK_BUFF_SIZE_HI)              = (alignedSize & 0x0000FF00) >> 8;
    BYTE_TO_SEND(LINK_BUFF_ABSENT_BATTLER_FLAGS) = gAbsentBattlerFlags;
    BYTE_TO_SEND(LINK_BUFF_EFFECT_BATTLER)       = gEffectBattler;

    for (i = 0; i < size; i++)
        BYTE_TO_SEND(LINK_BUFF_DATA + i) = data[i];

    // MP: PS-122. Our engine's commands carry the battlers it had busy (they may play alongside);
    // our CONTROLLER_IS_DONE says how many commands that controller had (byte 1 was unused).
    if (sMpHostRun.on && bufferId == B_COMM_TO_CONTROLLER && MP_HOST_RUN_MASTER())
    {
        u32 f = gBattleControllerExecFlags;

        BYTE_TO_SEND(LINK_BUFF_BUFFER_ID) |= ((f | (f >> 4) | (f >> 8) | (f >> 12) | (f >> 28)) & 0xF) << 4;
    }
    if (sMpHostRun.on && bufferId == B_COMM_CONTROLLER_IS_DONE && gActiveBattler < MAX_BATTLERS_COUNT)
    {
        BYTE_TO_SEND(LINK_BUFF_DATA + 1) = sMpHostRun.handed[gActiveBattler];
        sMpHostRun.busy &= ~gBitTable[gActiveBattler];
    }

    #undef BYTE_TO_SEND

    gTasks[sLinkSendTaskId].tCurrentBlock_End = gTasks[sLinkSendTaskId].tCurrentBlock_End + alignedSize + LINK_BUFF_DATA;
    MP_BattleLinkOnPrepare(bufferId); // MP: PS-121 turn-time measurement (--mp-link-stats)
}

enum {
   SENDTASK_STATE_INITIALIZE        = 0,
   SENDTASK_STATE_INITIAL_DELAY     = 1,
   SENDTASK_STATE_COUNT_PLAYERS     = 2,
   SENDTASK_STATE_BEGIN_SEND_BLOCK  = 3,
   SENDTASK_STATE_FINISH_SEND_BLOCK = 4,
   SENDTASK_STATE_UNUSED_STATE      = 5,
};

// MP: PS-121. On the PC cable every battle message waiting in the send ring goes to the bus at
// once, one LINK_BATTLE each, in ring order: the same bytes SendBlock would have sent, without
// one SendBlock (and its link task, and the one-tick pause) per message. Returns FALSE if the
// first one did not go (not on the PC cable, direct battle messages off, a link callback
// running, or a message above 0x100 bytes): the original code below sends it then.
static bool8 MpBattleLinkSendDirect(u8 taskId)
{
    u16 blockSize;
    bool8 sent = FALSE;

    while (gTasks[taskId].tCurrentBlock_Start != gTasks[taskId].tCurrentBlock_End)
    {
        if (gTasks[taskId].tCurrentBlock_Start >  gTasks[taskId].tCurrentBlock_End
         && gTasks[taskId].tCurrentBlock_Start == gTasks[taskId].tCurrentBlock_WrapFrom)
        {
            gTasks[taskId].tCurrentBlock_WrapFrom = 0;
            gTasks[taskId].tCurrentBlock_Start    = 0;
        }
        blockSize = (gLinkBattleSendBuffer[gTasks[taskId].tCurrentBlock_Start + LINK_BUFF_SIZE_LO]
                  | (gLinkBattleSendBuffer[gTasks[taskId].tCurrentBlock_Start + LINK_BUFF_SIZE_HI] << 8)) + LINK_BUFF_DATA;
        if (gTasks[taskId].tCurrentBlock_Start + blockSize > BATTLE_BUFFER_LINK_SIZE
         || !MP_LinkSendBattleMsg(&gLinkBattleSendBuffer[gTasks[taskId].tCurrentBlock_Start], blockSize))
            break;
        gTasks[taskId].tCurrentBlock_Start = gTasks[taskId].tCurrentBlock_Start + blockSize;
        sent = TRUE;
    }
    return sent;
}

static void Task_HandleSendLinkBuffersData(u8 taskId)
{
    u16 numPlayers;
    u16 blockSize;

    #define BYTE_TO_SEND(offset) \
        gLinkBattleSendBuffer[gTasks[taskId].tCurrentBlock_Start + offset]

    switch (gTasks[taskId].tState)
    {
    case SENDTASK_STATE_INITIALIZE:
        gTasks[taskId].tInitialDelayTimer = 100;
        gTasks[taskId].tState++;
        break;
    case SENDTASK_STATE_INITIAL_DELAY:
        gTasks[taskId].tInitialDelayTimer--;
        if (gTasks[taskId].tInitialDelayTimer == 0)
            gTasks[taskId].tState++;
        break;
    case SENDTASK_STATE_COUNT_PLAYERS:
        if (gWirelessCommType)
        {
            gTasks[taskId].tState++;
        }
        else
        {
            if (gBattleTypeFlags & BATTLE_TYPE_BATTLE_TOWER)
                numPlayers = 2;
            else
                numPlayers = (gBattleTypeFlags & BATTLE_TYPE_MULTI) ? 4 : 2;

            if (GetLinkPlayerCount_2() >= numPlayers)
            {
                if (IsLinkMaster())
                {
                    CheckShouldAdvanceLinkState();
                    gTasks[taskId].tState++;
                }
                else
                {
                    gTasks[taskId].tState++;
                }
            }
        }
        break;
    case SENDTASK_STATE_BEGIN_SEND_BLOCK:
        if (MpBattleLinkSendDirect(taskId)) // MP: PS-121 battle messages straight to the bus
            break;
        if (gTasks[taskId].tCurrentBlock_Start != gTasks[taskId].tCurrentBlock_End)
        {
            if (gTasks[taskId].tBlockSendDelayTimer == 0)
            {
                if (gTasks[taskId].tCurrentBlock_Start >  gTasks[taskId].tCurrentBlock_End
                 && gTasks[taskId].tCurrentBlock_Start == gTasks[taskId].tCurrentBlock_WrapFrom)
                {
                    gTasks[taskId].tCurrentBlock_WrapFrom = 0;
                    gTasks[taskId].tCurrentBlock_Start    = 0;
                }
                blockSize = (BYTE_TO_SEND(LINK_BUFF_SIZE_LO) | (BYTE_TO_SEND(LINK_BUFF_SIZE_HI) << 8)) + LINK_BUFF_DATA;
                SendBlock(BitmaskAllOtherLinkPlayers(), &BYTE_TO_SEND(0), blockSize);
                gTasks[taskId].tState++;
            }
            else
            {
                gTasks[taskId].tBlockSendDelayTimer--;
                break;
            }
        }
        break;
    case SENDTASK_STATE_FINISH_SEND_BLOCK:
        if (IsLinkTaskFinished())
        {
            blockSize = BYTE_TO_SEND(LINK_BUFF_SIZE_LO) | (BYTE_TO_SEND(LINK_BUFF_SIZE_HI) << 8);
            gTasks[taskId].tBlockSendDelayTimer = 1;
            gTasks[taskId].tCurrentBlock_Start  = gTasks[taskId].tCurrentBlock_Start + blockSize + LINK_BUFF_DATA;
            gTasks[taskId].tState = SENDTASK_STATE_BEGIN_SEND_BLOCK;
        }
        break;
    case SENDTASK_STATE_UNUSED_STATE:
        if (--gTasks[taskId].tBlockSendDelayTimer == 0)
        {
            gTasks[taskId].tBlockSendDelayTimer = 1;
            gTasks[taskId].tState = SENDTASK_STATE_BEGIN_SEND_BLOCK;
        }
        break;
    }

    #undef BYTE_TO_SEND
}

// MP: PS-047 (AD-9). Checks for battle messages that arrived over the link, before the
// controllers (B_COMM_TO_CONTROLLER) or the engine (B_COMM_TO_ENGINE) act on them. The link
// master's engine drives the other side's controllers, and the other side answers the engine,
// so either peer can send anything. Fields that index a table, a party slot or a battler, or
// that are memory primitives, are checked here, centrally, by message type (the layouts are
// those of the BtlController_Emit* functions below). Purely cosmetic indices are clamped;
// anything an honest game never sends makes the message be dropped (FALSE) and the caller
// raises a link error. Own messages come back through here too, so nothing an honest engine
// sends may be refused. The engine's own consumers of reply values are clamped where they
// read them (battle_main.c, battle_script_commands.c).
static u16 MpLinkRead16(const u8 *p)
{
    return p[0] | (p[1] << 8);
}

static void MpLinkClampPartyOrder(u8 *order, u32 count)
{
    u32 i;

    for (i = 0; i < count; i++)
    {
        if ((order[i] & 0xF) >= PARTY_SIZE)
            order[i] &= 0xF0;
        if ((order[i] >> 4) >= PARTY_SIZE)
            order[i] &= 0x0F;
    }
}

// MP: BUG-006. Why a message was refused (command, field, value, limit), so a play-test log
// pinpoints any check an honest engine trips.
static char sMpLinkReason[112];

static const char *MpLinkReason(u8 bufferId, const u8 *data, const char *field, u32 value, u32 limit)
{
    snprintf(sMpLinkReason, sizeof(sMpLinkReason), "%s cmd %u: %s = %u, limit %u",
             (bufferId == B_COMM_TO_ENGINE) ? "reply" : "controller", (unsigned)data[0], field, (unsigned)value, (unsigned)limit);
    return sMpLinkReason;
}

#define REFUSE(field, value, limit) return MpLinkReason(bufferId, data, field, value, limit)

// NULL: safe (maybe after clamps). BUG-006: only memory safety is refused; fields an honest
// engine may fill with stale bytes are clamped.
static const char *MpLinkBattleMsgProblem(u8 bufferId, u8 *data)
{
    struct BattlePokemon mon;
    struct BattleMsgData msg;
    struct ChooseMoveStruct moves;
    u32 i;

    // `data` is a whole gBattleBufferA / gBattleBufferB row (0x200 bytes), so every offset
    // read below is in bounds whatever the message size was.
    if (bufferId == B_COMM_TO_ENGINE)
    {
        if (data[0] == CONTROLLER_CHOSENMONRETURNVALUE)
        {
            if (data[1] > PARTY_SIZE) // PARTY_SIZE = nothing chosen
                REFUSE("chosen party slot", data[1], PARTY_SIZE);
            MpLinkClampPartyOrder(&data[2], PARTY_SIZE / 2); // garbage when sent with NULL
        }
        return NULL;
    }
    if (bufferId != B_COMM_TO_CONTROLLER)
        REFUSE("buffer id", bufferId, B_COMM_TO_ENGINE);

    switch (data[0])
    {
    // Never emitted (their Emit functions are UNUSED): raw memory reads / writes, an
    // unchecked DMA to any address on 32-bit builds, a song id with a size.
    case CONTROLLER_GETRAWMONDATA:
    case CONTROLLER_SETRAWMONDATA:
    case CONTROLLER_DMA3TRANSFER:
    case CONTROLLER_PLAYBGM:
    case CONTROLLER_32:
        REFUSE("never-emitted command", data[0], 0);
    case CONTROLLER_SETMONDATA:
        switch (data[1])
        {
        case REQUEST_ALL_BATTLE:
            memcpy(&mon, &data[3], sizeof(mon));
            if (!MP_SanitizeBattleMon(&mon))
                REFUSE("SETMONDATA ALL (species/move/item)", mon.species, NUM_SPECIES);
            memcpy(&data[3], &mon, sizeof(mon)); // with the silent clamps
            break;
        case REQUEST_SPECIES_BATTLE:
            if (MpLinkRead16(&data[3]) >= NUM_SPECIES)
                REFUSE("SETMONDATA species", MpLinkRead16(&data[3]), NUM_SPECIES);
            break;
        case REQUEST_HELDITEM_BATTLE:
            if (MpLinkRead16(&data[3]) >= ITEMS_COUNT)
                REFUSE("SETMONDATA item", MpLinkRead16(&data[3]), ITEMS_COUNT);
            break;
        case REQUEST_MOVES_PP_BATTLE:
            for (i = 0; i < MAX_MON_MOVES; i++)
            {
                if (MpLinkRead16(&data[3 + i * 2]) >= MOVES_COUNT)
                    REFUSE("SETMONDATA moves", MpLinkRead16(&data[3 + i * 2]), MOVES_COUNT);
            }
            break;
        case REQUEST_MOVE1_BATTLE:
        case REQUEST_MOVE2_BATTLE:
        case REQUEST_MOVE3_BATTLE:
        case REQUEST_MOVE4_BATTLE:
            if (MpLinkRead16(&data[3]) >= MOVES_COUNT)
                REFUSE("SETMONDATA move", MpLinkRead16(&data[3]), MOVES_COUNT);
            break;
        }
        break;
    case CONTROLLER_SWITCHINANIM:   // gBattlerPartyIndexes[battler] = data[1]
    case CONTROLLER_EXPUPDATE:      // gPlayerParty[data[1]]
        if (data[1] >= PARTY_SIZE)
            REFUSE("party index", data[1], PARTY_SIZE);
        break;
    case CONTROLLER_MOVEANIMATION:
        if (MpLinkRead16(&data[1]) >= MOVES_COUNT)
            REFUSE("move", MpLinkRead16(&data[1]), MOVES_COUNT);
        break;
    case CONTROLLER_PRINTSTRING:
    case CONTROLLER_PRINTSTRINGPLAYERONLY:
        if (MpLinkRead16(&data[2]) >= BATTLESTRINGS_COUNT)
            REFUSE("string id", MpLinkRead16(&data[2]), BATTLESTRINGS_COUNT);
        // BufferStringBattle copies these into battle globals (gLastUsedItem, the scripting
        // battler, the script party index, ...). The text buffers are bounded where they are
        // expanded (ExpandBattleTextBuffPlaceholders).
        memcpy(&msg, &data[4], sizeof(msg));
        if (msg.currentMove >= MOVES_COUNT)
            msg.currentMove = MOVE_NONE;
        if (msg.originallyUsedMove >= MOVES_COUNT)
            msg.originallyUsedMove = MOVE_NONE;
        if (msg.lastItem >= ITEMS_COUNT)
            msg.lastItem = ITEM_NONE;
        if (msg.lastAbility >= ABILITIES_COUNT)
            msg.lastAbility = ABILITY_NONE;
        if (msg.scrActive >= MAX_BATTLERS_COUNT)
            msg.scrActive = 0;
        if (msg.bakScriptPartyIdx >= PARTY_SIZE)
            msg.bakScriptPartyIdx = 0;
        if (msg.itemEffectBattler >= MAX_BATTLERS_COUNT)
            msg.itemEffectBattler = 0;
        if (msg.moveType >= NUMBER_OF_MON_TYPES)
            msg.moveType = TYPE_NORMAL;
        for (i = 0; i < MAX_BATTLERS_COUNT; i++)
        {
            if (msg.abilities[i] >= ABILITIES_COUNT)
                msg.abilities[i] = ABILITY_NONE;
        }
        memcpy(&data[4], &msg, sizeof(msg));
        break;
    case CONTROLLER_CHOOSEACTION:
        // BUG-006: data[2..3] is gBattleBufferB[0][1..2], the first battler's last reply (any
        // bytes); no controller reads it. It was refused as an item id: the false positive.
        break;
    case CONTROLLER_CHOOSEMOVE:
        memcpy(&moves, &data[4], sizeof(moves));
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            if (moves.moves[i] >= MOVES_COUNT)
                REFUSE("CHOOSEMOVE move", moves.moves[i], MOVES_COUNT);
        }
        if (moves.species >= NUM_SPECIES)
            REFUSE("CHOOSEMOVE species", moves.species, NUM_SPECIES);
        if (moves.monTypes[0] >= NUMBER_OF_MON_TYPES) // only a colour / an effectiveness: clamp
            moves.monTypes[0] = TYPE_NORMAL;
        if (moves.monTypes[1] >= NUMBER_OF_MON_TYPES)
            moves.monTypes[1] = TYPE_NORMAL;
        memcpy(&data[4], &moves, sizeof(moves));
        break;
    case CONTROLLER_CHOOSEPOKEMON:
        // data[1]: party menu type | battler preventing switch-out << 4; data[2]: previous
        // slot; data[3]: ability preventing switch-out; data[4..6]: the party order.
        // BUG-006: clamped, not refused (the slot can be a stale monToSwitchIntoId).
        data[1] &= 0x3F;
        if (data[2] > PARTY_SIZE)
            data[2] = PARTY_SIZE;
        if (data[3] >= ABILITIES_COUNT)
            data[3] = ABILITY_NONE;
        MpLinkClampPartyOrder(&data[4], PARTY_SIZE / 2);
        break;
    case CONTROLLER_OPENBAG:
        MpLinkClampPartyOrder(&data[1], PARTY_SIZE / 2);
        break;
    case CONTROLLER_PLAYSE:
    case CONTROLLER_PLAYFANFAREORBGM:
        if (MpLinkRead16(&data[1]) > LAST_PHONEME_SONG) // gSongTable index
            REFUSE("song", MpLinkRead16(&data[1]), LAST_PHONEME_SONG);
        break;
    case CONTROLLER_BATTLEANIMATION:
        if (data[1] > B_ANIM_WISH_HEAL) // gBattleAnims_General index
            REFUSE("general animation", data[1], B_ANIM_WISH_HEAL);
        break;
    case CONTROLLER_INTROSLIDE:
        if (data[1] > BATTLE_ENVIRONMENT_PLAIN) // sBattleIntroSlideFuncs index
            REFUSE("environment", data[1], BATTLE_ENVIRONMENT_PLAIN);
        break;
    case CONTROLLER_ENDLINKBATTLE:
        data[2] = (data[2] != 0); // frontier.disableRecordBattle goes into the save
        break;
    }
    return NULL;
}

#undef REFUSE

// MP: BUG-006, --mp-selftest only: the filter on a whole 0x200-byte row (NULL = accepted).
const char *MP_BattleLinkSelftestCheckMsg(u8 bufferId, u8 *row)
{
    return MpLinkBattleMsgProblem(bufferId, row);
}

// MP: PS-121. One received battle message (a BLOCK_BUFFER_SIZE block from link id `i`) into the
// receive ring: the original body of TryReceiveLinkBattleData's loop, moved here unchanged so the
// direct path (MP_BattleLinkDeliverDirect) runs exactly the same copy and the same check.
static void MpBattleLinkRingPut(u8 i, const u16 *block)
{
    s32 j;
    const u8 *recvBuffer = (const u8 *)block;
    {
        u8 *dest;
        const u8 *src;
        u16 dataSize = block[2];

        // MP: PS-047 (R3). dataSize comes from the peer; the copy below reads
        // dataSize + 8 bytes out of a BLOCK_BUFFER_SIZE (0x100) buffer and writes them
        // into the 0x1000 ring. Drop anything that does not fit the block buffer.
        if (dataSize + LINK_BUFF_DATA > BLOCK_BUFFER_SIZE)
        {
            MP_LinkRejectDataF("battle block size %u larger than the block buffer (player %u)", (unsigned)dataSize, (unsigned)i); // MP: BUG-006 reason
            return;
        }
        // MP: PS-122. With the host running the battle: what this sender may send at all.
        {
            const char *problem = MpHostRunSenderProblem(i, recvBuffer);

            if (problem != NULL)
            {
                MP_LinkRejectData(problem);
                return;
            }
        }

        if (gTasks[sLinkReceiveTaskId].tCurrentBlock_End + 9 + dataSize > 0x1000)
        {
            gTasks[sLinkReceiveTaskId].tCurrentBlock_WrapFrom = gTasks[sLinkReceiveTaskId].tCurrentBlock_End;
            gTasks[sLinkReceiveTaskId].tCurrentBlock_End = 0;
        }

        dest = &gLinkBattleRecvBuffer[gTasks[sLinkReceiveTaskId].tCurrentBlock_End];
        src = recvBuffer;

        for (j = 0; j < dataSize + 8; j++)
            dest[j] = src[j];

        gTasks[sLinkReceiveTaskId].tCurrentBlock_End = gTasks[sLinkReceiveTaskId].tCurrentBlock_End + dataSize + 8;
    }
}

// We have received a message. Place it into the "receive" buffer.
//
// Counterintuitively, we also "receive" the outbound messages that
// we send to other players. The GBA basically stores communicated
// data for all four players, so inbound and outbound data can be
// handled uniformly unless a game specifically decides to do
// otherwise. Pokemon, evidently, did not specifically decide to do
// otherwise.
void TryReceiveLinkBattleData(void)
{
    u8 i;

    if (gReceivedRemoteLinkPlayers && (gBattleTypeFlags & BATTLE_TYPE_LINK_IN_BATTLE))
    {
        DestroyTask_RfuIdle();
        for (i = 0; i < GetLinkPlayerCount(); i++)
        {
            if (GetBlockReceivedStatus() & gBitTable[i])
            {
                ResetBlockReceivedFlag(i);
                MpBattleLinkRingPut(i, gBlockRecvBuffer[i]); // MP: PS-121, the original code moved into a function
            }
        }
    }
}

// MP: PS-121. Room in the receive ring for a message of `n` bytes without overwriting one the copy
// task has not read yet (the original receive path never checks: on the GBA cable messages could
// not arrive faster than the copy task reads them). `n` = dataSize + 8.
static bool8 MpBattleLinkRingFits(u16 n)
{
    u16 start = gTasks[sLinkReceiveTaskId].tCurrentBlock_Start;
    u16 end = gTasks[sLinkReceiveTaskId].tCurrentBlock_End;
    bool8 wraps = (end + 1 + n > BATTLE_BUFFER_LINK_SIZE); // the "+ 9 + dataSize > 0x1000" rule above

    if (start == end)
        return TRUE; // empty
    if (start < end)
        return !wraps || n < start;
    // The writer is already behind the reader (wrapped): no second wrap, and stay short of the reader.
    return !wraps && end + n < start;
}

// MP: PS-121. A battle message from link id `who` that came as LINK_BATTLE (mp_link_cable.c, in bus
// order, once per message). Same result as SendBlock + TryReceiveLinkBattleData, without the block:
//  MP_BATTLE_DIRECT_TAKEN: in the receive ring (or refused by the same PS-047 check, or a size that
//      does not match its header: a link error either way);
//  MP_BATTLE_DIRECT_WAIT: the ring has no room yet (the copy task reads one message per frame);
//  MP_BATTLE_DIRECT_BLOCK: the battle does not receive now (not in the battle, the ring is gone, or a
//      block from `who` still waits for TryReceiveLinkBattleData): deliver it as a whole block, as
//      before PS-121, so it lands where it always did, in order.
u8 MP_BattleLinkDeliverDirect(u8 who, const u8 *data, u16 size)
{
    u16 block[BLOCK_BUFFER_SIZE / 2];
    u16 dataSize;

    if (!gReceivedRemoteLinkPlayers || !(gBattleTypeFlags & BATTLE_TYPE_LINK_IN_BATTLE) || gLinkBattleRecvBuffer == NULL)
        return MP_BATTLE_DIRECT_BLOCK;
    if (who >= GetLinkPlayerCount() || (GetBlockReceivedStatus() & gBitTable[who]))
        return MP_BATTLE_DIRECT_BLOCK;
    if (data == NULL || size == 0 || size > BLOCK_BUFFER_SIZE)
    {
        MP_LinkRejectDataF("battle message size %u out of range (player %u)", (unsigned)size, (unsigned)who);
        return MP_BATTLE_DIRECT_TAKEN;
    }
    memset(block, 0, sizeof(block));
    memcpy(block, data, size);
    dataSize = block[2];
    if (dataSize + LINK_BUFF_DATA <= BLOCK_BUFFER_SIZE)
    {
        // The send task always sends exactly header + dataSize bytes.
        if (dataSize + LINK_BUFF_DATA != size)
        {
            MP_LinkRejectDataF("battle message of %u bytes with a header size of %u (player %u)", (unsigned)size, (unsigned)dataSize, (unsigned)who);
            return MP_BATTLE_DIRECT_TAKEN;
        }
        if (!MpBattleLinkRingFits(dataSize + LINK_BUFF_DATA))
            return MP_BATTLE_DIRECT_WAIT;
    }
    MpBattleLinkRingPut(who, block); // refuses dataSize + 8 > 0x100 (R3) exactly as before
    return MP_BATTLE_DIRECT_TAKEN;
}

// MP: PS-122. What one call of the copy below did: nothing (empty, or the head waits), a
// controller command (handed over or refused), or another message (an answer, a done).
enum
{
    MP_COPY_NONE,
    MP_COPY_COMMAND,
    MP_COPY_OTHER,
};

static u8 MpCopyOneReceivedLinkMessage(u8 taskId);

// MP: PS-122. In lockstep one message per frame, as always. With the host running the battle,
// answers and dones are taken together, but at most one controller command per frame, which
// ends the frame's batch: each controller sees its command for one CB1 before the done that
// follows it can be applied.
static void Task_HandleCopyReceivedLinkBuffersData(u8 taskId)
{
    u8 n;

    for (n = 0; n < MP_HOST_RUN_BATCH; n++)
    {
        if (MpCopyOneReceivedLinkMessage(taskId) != MP_COPY_OTHER || !sMpHostRun.on)
            break;
    }
}

static u8 MpCopyOneReceivedLinkMessage(u8 taskId) // MP: PS-122, the original copy task body
{
    u16 blockSize;
    u8 battler;
    u8 playerId;
    u8 bufferId, mask; // MP: PS-122
    bool8 otherWaitedFor; // MP: PS-122
    u8 result = MP_COPY_OTHER; // MP: PS-122
    const char *problem; // MP: BUG-006

    #define BYTE_TO_RECEIVE(offset) \
        gLinkBattleRecvBuffer[gTasks[taskId].tCurrentBlock_Start + offset]

    if (gTasks[taskId].tCurrentBlock_Start != gTasks[taskId].tCurrentBlock_End)
    {
        if (gTasks[taskId].tCurrentBlock_Start >  gTasks[taskId].tCurrentBlock_End
         && gTasks[taskId].tCurrentBlock_Start == gTasks[taskId].tCurrentBlock_WrapFrom)
        {
            gTasks[taskId].tCurrentBlock_WrapFrom = 0;
            gTasks[taskId].tCurrentBlock_Start    = 0;
        }
        battler = BYTE_TO_RECEIVE(LINK_BUFF_ACTIVE_BATTLER);
        blockSize = BYTE_TO_RECEIVE(LINK_BUFF_SIZE_LO) | (BYTE_TO_RECEIVE(LINK_BUFF_SIZE_HI) << 8);

        // MP: PS-047 (R4). battler and blockSize come from the peer: battler indexes
        // gBattleBufferA/B ([4][0x200]) and gBitTable, blockSize sizes the memcpy, and the
        // message must lie inside the 0x1000 ring. Anything else: drop what is queued (the
        // ring position can no longer be trusted) and end the link.
        if (battler >= MAX_BATTLERS_COUNT || blockSize > sizeof(gBattleBufferA[0])
         || gTasks[taskId].tCurrentBlock_Start + LINK_BUFF_DATA + blockSize > BATTLE_BUFFER_LINK_SIZE)
        {
            MP_LinkRejectDataF("battle message with a bad battler %u or size %u (ring start %u)", (unsigned)battler, (unsigned)blockSize, (unsigned)gTasks[taskId].tCurrentBlock_Start); // MP: BUG-006 reason
            gTasks[taskId].tCurrentBlock_Start = gTasks[taskId].tCurrentBlock_End;
            return MP_COPY_NONE;
        }

        // MP: PS-122. With the host running the battle, the master's commands carry a mask of
        // the battlers it had busy in the high nibble (0 in lockstep; the ring entry checks it).
        bufferId = BYTE_TO_RECEIVE(LINK_BUFF_BUFFER_ID);
        mask = 0;
        if (sMpHostRun.on)
        {
            mask = bufferId >> 4;
            bufferId &= 0xF;
        }

        switch (bufferId)
        {
        case B_COMM_TO_CONTROLLER:
            if (IS_BATTLE_CONTROLLER_ACTIVE_ON_LOCAL(battler))
                return MP_COPY_NONE;
            if (MpHostRunSlaveMustWait(battler, mask)) // MP: PS-122 one command per controller, the master's concurrency
                return MP_COPY_NONE;

            result = MP_COPY_COMMAND; // MP: PS-122
            memcpy(gBattleBufferA[battler], &BYTE_TO_RECEIVE(LINK_BUFF_DATA), blockSize);
            if ((problem = MpLinkBattleMsgProblem(B_COMM_TO_CONTROLLER, gBattleBufferA[battler])) != NULL) // MP: PS-047, BUG-006
            {
                MP_LinkRejectData(problem);
                gBattleBufferA[battler][0] = CONTROLLER_TERMINATOR_NOP;
                break; // never handed to the controller
            }
            otherWaitedFor = sMpHostRun.on && MP_HOST_RUN_MASTER()
                          && IS_BATTLE_CONTROLLER_ACTIVE_FOR_PLAYER(battler, MpHostRunOtherPlayer()); // MP: PS-122
            MarkBattlerReceivedLinkData(battler);
            MpHostRunOnHandOver(battler, otherWaitedFor); // MP: PS-122

            if (!(gBattleTypeFlags & BATTLE_TYPE_IS_MASTER))
            {
                // MP: PS-047. Battler ids from the peer index gBattleMons and friends.
                gBattlerAttacker    = BYTE_TO_RECEIVE(LINK_BUFF_ATTACKER) % MAX_BATTLERS_COUNT;
                gBattlerTarget      = BYTE_TO_RECEIVE(LINK_BUFF_TARGET) % MAX_BATTLERS_COUNT;
                gAbsentBattlerFlags = BYTE_TO_RECEIVE(LINK_BUFF_ABSENT_BATTLER_FLAGS);
                gEffectBattler      = BYTE_TO_RECEIVE(LINK_BUFF_EFFECT_BATTLER) % MAX_BATTLERS_COUNT;
            }
            break;
        case B_COMM_TO_ENGINE:
            memcpy(gBattleBufferB[battler], &gLinkBattleRecvBuffer[gTasks[taskId].tCurrentBlock_Start + LINK_BUFF_DATA], blockSize);
            if ((problem = MpLinkBattleMsgProblem(B_COMM_TO_ENGINE, gBattleBufferB[battler])) != NULL) // MP: PS-047, BUG-006
            {
                MP_LinkRejectData(problem);
                gBattleBufferB[battler][0] = CONTROLLER_TERMINATOR_NOP;
            }
            // MP: PS-122. The master checks the other player's answers against the question.
            else if (sMpHostRun.on && MP_HOST_RUN_MASTER() && GetBattlerSide(battler) == B_SIDE_OPPONENT
                  && gBattleBufferB[battler][0] != CONTROLLER_DATATRANSFER
                  && (problem = MpHostRunAnswerProblem(battler, gBattleBufferB[battler])) != NULL)
            {
                MP_LinkRejectData(problem);
                gBattleBufferB[battler][0] = CONTROLLER_TERMINATOR_NOP;
            }
            break;
        case B_COMM_CONTROLLER_IS_DONE:
            playerId = BYTE_TO_RECEIVE(LINK_BUFF_DATA);
            // MP: PS-047. playerId is a shift count (playerId * 4) into a 32-bit flag word.
            if (playerId >= MAX_LINK_PLAYERS)
            {
                MP_LinkRejectDataF("battle controller-done for a bad player id %u", (unsigned)playerId); // MP: BUG-006 reason
                break;
            }
            // MP: PS-122. The other player's dones are counted on the master.
            if (sMpHostRun.on && MP_HOST_RUN_MASTER() && playerId != GetMultiplayerId())
            {
                if (!MpHostRunOnOtherDone(battler, BYTE_TO_RECEIVE(LINK_BUFF_DATA + 1)))
                    MP_LinkRejectDataF("host-run: controller-done %u for battler %u, but %u commands were sent",
                                       (unsigned)BYTE_TO_RECEIVE(LINK_BUFF_DATA + 1), (unsigned)battler, (unsigned)sMpHostRun.handed[battler]);
                break;
            }
            MARK_BATTLE_CONTROLLER_IDLE_FOR_PLAYER(battler, playerId);
            break;
        }

        gTasks[taskId].tCurrentBlock_Start = gTasks[taskId].tCurrentBlock_Start + blockSize + LINK_BUFF_DATA;
        return result; // MP: PS-122
    }
    return MP_COPY_NONE; // MP: PS-122

    #undef BYTE_TO_RECEIVE
}

// MP: PS-047, --mp-selftest only. Runs the battle link receive path (TryReceiveLinkBattleData
// and the copy task) on a caller-provided ring of BATTLE_BUFFER_LINK_SIZE bytes, without a
// battle. Begin saves and End restores the receive task id and the ring pointer.
static u8 sMpSelftestSavedTaskId;
static u8 *sMpSelftestSavedRing;

void MP_BattleLinkSelftestBegin(u8 *ring)
{
    sMpSelftestSavedTaskId = sLinkReceiveTaskId;
    sMpSelftestSavedRing = gLinkBattleRecvBuffer;
    gLinkBattleRecvBuffer = ring;
    sLinkReceiveTaskId = CreateTask(Task_HandleCopyReceivedLinkBuffersData, 0);
    gTasks[sLinkReceiveTaskId].tCurrentBlock_WrapFrom = 0;
    gTasks[sLinkReceiveTaskId].tCurrentBlock_End      = 0;
    gTasks[sLinkReceiveTaskId].tCurrentBlock_Start    = 0;
}

void MP_BattleLinkSelftestRunCopy(void)
{
    Task_HandleCopyReceivedLinkBuffersData(sLinkReceiveTaskId);
}

u16 MP_BattleLinkSelftestRingEnd(void)
{
    return gTasks[sLinkReceiveTaskId].tCurrentBlock_End;
}

void MP_BattleLinkSelftestEnd(void)
{
    DestroyTask(sLinkReceiveTaskId);
    sLinkReceiveTaskId = sMpSelftestSavedTaskId;
    gLinkBattleRecvBuffer = sMpSelftestSavedRing;
}

// MP: PS-121, --mp-selftest only: two battle link stacks ("two GBAs") in one process, like
// MP_LinkSelftestState in link.c. Saves (load == FALSE) or restores (load == TRUE) the send and
// receive task ids and rings and the battle globals the link path reads and writes. Returns the
// bytes needed; does nothing if `cap` is smaller.
u32 MP_BattleLinkSelftestState(u8 *buf, u32 cap, bool8 load)
{
    static const struct { void *ptr; u32 size; } sVars[] =
    {
#define MP_BATTLE_VAR(v) { (void *)&(v), sizeof(v) }
        MP_BATTLE_VAR(sLinkSendTaskId), MP_BATTLE_VAR(sLinkReceiveTaskId), MP_BATTLE_VAR(gLinkBattleSendBuffer),
        MP_BATTLE_VAR(gLinkBattleRecvBuffer), MP_BATTLE_VAR(gBattleTypeFlags), MP_BATTLE_VAR(gBattleControllerExecFlags),
        MP_BATTLE_VAR(gBattleBufferA), MP_BATTLE_VAR(gBattleBufferB), MP_BATTLE_VAR(gActiveBattler),
        MP_BATTLE_VAR(gBattlerAttacker), MP_BATTLE_VAR(gBattlerTarget), MP_BATTLE_VAR(gAbsentBattlerFlags),
        MP_BATTLE_VAR(gEffectBattler),
        MP_BATTLE_VAR(sMpHostRun), MP_BATTLE_VAR(gBattlerPositions), MP_BATTLE_VAR(gBattlersCount), // MP: PS-122
        MP_BATTLE_VAR(gBattlerPartyIndexes), MP_BATTLE_VAR(gPlayerParty), MP_BATTLE_VAR(gEnemyParty),
#undef MP_BATTLE_VAR
    };
    u32 i, pos, total = 0;

    for (i = 0; i < ARRAY_COUNT(sVars); i++)
        total += sVars[i].size;
    if (buf == NULL || cap < total)
        return total;
    for (i = 0, pos = 0; i < ARRAY_COUNT(sVars); i++)
    {
        if (load)
            memcpy(sVars[i].ptr, buf + pos, sVars[i].size);
        else
            memcpy(buf + pos, sVars[i].ptr, sVars[i].size);
        pos += sVars[i].size;
    }
    return total;
}

// MP: PS-121, --mp-selftest only. Creates the send and receive tasks of the current battle link
// stack (the send task past its start-up wait: it sends at once), runs them once in task order,
// or destroys them.
void MP_BattleLinkSelftestCreateTasks(void)
{
    CreateTasksForSendRecvLinkBuffers();
    gTasks[sLinkSendTaskId].tState = SENDTASK_STATE_BEGIN_SEND_BLOCK;
}

void MP_BattleLinkSelftestRunTasks(bool8 send, bool8 copy)
{
    if (send)
        Task_HandleSendLinkBuffersData(sLinkSendTaskId);
    if (copy)
        Task_HandleCopyReceivedLinkBuffersData(sLinkReceiveTaskId);
}

void MP_BattleLinkSelftestDestroyTasks(void)
{
    DestroyTask(sLinkSendTaskId);
    DestroyTask(sLinkReceiveTaskId);
}

#undef tInitialDelayTimer
#undef tState
#undef tCurrentBlock_WrapFrom
#undef tBlockSendDelayTimer
#undef tCurrentBlock_End
#undef tCurrentBlock_Start

void BtlController_EmitGetMonData(u8 bufferId, u8 requestId, u8 monToCheck)
{
    sBattleBuffersTransferData[0] = CONTROLLER_GETMONDATA;
    sBattleBuffersTransferData[1] = requestId;
    sBattleBuffersTransferData[2] = monToCheck;
    sBattleBuffersTransferData[3] = 0;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitGetRawMonData(u8 bufferId, u8 monId, u8 bytes)
{
    sBattleBuffersTransferData[0] = CONTROLLER_GETRAWMONDATA;
    sBattleBuffersTransferData[1] = monId;
    sBattleBuffersTransferData[2] = bytes;
    sBattleBuffersTransferData[3] = 0;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitSetMonData(u8 bufferId, u8 requestId, u8 monToCheck, u8 bytes, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_SETMONDATA;
    sBattleBuffersTransferData[1] = requestId;
    sBattleBuffersTransferData[2] = monToCheck;
    for (i = 0; i < bytes; i++)
        sBattleBuffersTransferData[3 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 3 + bytes);
}

static void UNUSED BtlController_EmitSetRawMonData(u8 bufferId, u8 monId, u8 bytes, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_SETRAWMONDATA;
    sBattleBuffersTransferData[1] = monId;
    sBattleBuffersTransferData[2] = bytes;
    for (i = 0; i < bytes; i++)
        sBattleBuffersTransferData[3 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, bytes + 3);
}

void BtlController_EmitLoadMonSprite(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_LOADMONSPRITE;
    sBattleBuffersTransferData[1] = CONTROLLER_LOADMONSPRITE;
    sBattleBuffersTransferData[2] = CONTROLLER_LOADMONSPRITE;
    sBattleBuffersTransferData[3] = CONTROLLER_LOADMONSPRITE;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitSwitchInAnim(u8 bufferId, u8 partyId, bool8 dontClearSubstituteBit)
{
    sBattleBuffersTransferData[0] = CONTROLLER_SWITCHINANIM;
    sBattleBuffersTransferData[1] = partyId;
    sBattleBuffersTransferData[2] = dontClearSubstituteBit;
    sBattleBuffersTransferData[3] = 5;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitReturnMonToBall(u8 bufferId, bool8 skipAnim)
{
    sBattleBuffersTransferData[0] = CONTROLLER_RETURNMONTOBALL;
    sBattleBuffersTransferData[1] = skipAnim;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

void BtlController_EmitDrawTrainerPic(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_DRAWTRAINERPIC;
    sBattleBuffersTransferData[1] = CONTROLLER_DRAWTRAINERPIC;
    sBattleBuffersTransferData[2] = CONTROLLER_DRAWTRAINERPIC;
    sBattleBuffersTransferData[3] = CONTROLLER_DRAWTRAINERPIC;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitTrainerSlide(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_TRAINERSLIDE;
    sBattleBuffersTransferData[1] = CONTROLLER_TRAINERSLIDE;
    sBattleBuffersTransferData[2] = CONTROLLER_TRAINERSLIDE;
    sBattleBuffersTransferData[3] = CONTROLLER_TRAINERSLIDE;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitTrainerSlideBack(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_TRAINERSLIDEBACK;
    sBattleBuffersTransferData[1] = CONTROLLER_TRAINERSLIDEBACK;
    sBattleBuffersTransferData[2] = CONTROLLER_TRAINERSLIDEBACK;
    sBattleBuffersTransferData[3] = CONTROLLER_TRAINERSLIDEBACK;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitFaintAnimation(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_FAINTANIMATION;
    sBattleBuffersTransferData[1] = CONTROLLER_FAINTANIMATION;
    sBattleBuffersTransferData[2] = CONTROLLER_FAINTANIMATION;
    sBattleBuffersTransferData[3] = CONTROLLER_FAINTANIMATION;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitPaletteFade(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_PALETTEFADE;
    sBattleBuffersTransferData[1] = CONTROLLER_PALETTEFADE;
    sBattleBuffersTransferData[2] = CONTROLLER_PALETTEFADE;
    sBattleBuffersTransferData[3] = CONTROLLER_PALETTEFADE;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitSuccessBallThrowAnim(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_SUCCESSBALLTHROWANIM;
    sBattleBuffersTransferData[1] = CONTROLLER_SUCCESSBALLTHROWANIM;
    sBattleBuffersTransferData[2] = CONTROLLER_SUCCESSBALLTHROWANIM;
    sBattleBuffersTransferData[3] = CONTROLLER_SUCCESSBALLTHROWANIM;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitBallThrowAnim(u8 bufferId, u8 caseId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_BALLTHROWANIM;
    sBattleBuffersTransferData[1] = caseId;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

static void UNUSED BtlController_EmitPause(u8 bufferId, u8 toWait, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_PAUSE;
    sBattleBuffersTransferData[1] = toWait;
    for (i = 0; i < toWait * 3; i++)
        sBattleBuffersTransferData[2 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, toWait * 3 + 2);
}

void BtlController_EmitMoveAnimation(u8 bufferId, u16 move, u8 turnOfMove, u16 movePower, s32 dmg, u8 friendship, struct DisableStruct *disableStructPtr, u8 multihit)
{
    sBattleBuffersTransferData[0] = CONTROLLER_MOVEANIMATION;
    sBattleBuffersTransferData[1] = move;
    sBattleBuffersTransferData[2] = (move & 0xFF00) >> 8;
    sBattleBuffersTransferData[3] = turnOfMove;
    sBattleBuffersTransferData[4] = movePower;
    sBattleBuffersTransferData[5] = (movePower & 0xFF00) >> 8;
    sBattleBuffersTransferData[6] = dmg;
    sBattleBuffersTransferData[7] = (dmg & 0x0000FF00) >> 8;
    sBattleBuffersTransferData[8] = (dmg & 0x00FF0000) >> 16;
    sBattleBuffersTransferData[9] = (dmg & 0xFF000000) >> 24;
    sBattleBuffersTransferData[10] = friendship;
    sBattleBuffersTransferData[11] = multihit;
    if (WEATHER_HAS_EFFECT2)
    {
        sBattleBuffersTransferData[12] = gBattleWeather;
        sBattleBuffersTransferData[13] = (gBattleWeather & 0xFF00) >> 8;
    }
    else
    {
        sBattleBuffersTransferData[12] = 0;
        sBattleBuffersTransferData[13] = 0;
    }
    sBattleBuffersTransferData[14] = 0;
    sBattleBuffersTransferData[15] = 0;
    memcpy(&sBattleBuffersTransferData[16], disableStructPtr, sizeof(struct DisableStruct));
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 16 + sizeof(struct DisableStruct));
}

void BtlController_EmitPrintString(u8 bufferId, u16 stringId)
{
    s32 i;
    struct BattleMsgData *stringInfo;

    sBattleBuffersTransferData[0] = CONTROLLER_PRINTSTRING;
    sBattleBuffersTransferData[1] = gBattleOutcome;
    sBattleBuffersTransferData[2] = stringId;
    sBattleBuffersTransferData[3] = (stringId & 0xFF00) >> 8;

    stringInfo = (struct BattleMsgData *)(&sBattleBuffersTransferData[4]);
    stringInfo->currentMove = gCurrentMove;
    stringInfo->originallyUsedMove = gChosenMove;
    stringInfo->lastItem = gLastUsedItem;
    stringInfo->lastAbility = gLastUsedAbility;
    stringInfo->scrActive = gBattleScripting.battler;
    stringInfo->bakScriptPartyIdx = gBattleStruct->scriptPartyIdx;
    stringInfo->hpScale = gBattleStruct->hpScale;
    stringInfo->itemEffectBattler = gPotentialItemEffectBattler;
    stringInfo->moveType = gBattleMoves[gCurrentMove].type;

    for (i = 0; i < MAX_BATTLERS_COUNT; i++)
        stringInfo->abilities[i] = gBattleMons[i].ability;
    for (i = 0; i < TEXT_BUFF_ARRAY_COUNT; i++)
    {
        stringInfo->textBuffs[0][i] = gBattleTextBuff1[i];
        stringInfo->textBuffs[1][i] = gBattleTextBuff2[i];
        stringInfo->textBuffs[2][i] = gBattleTextBuff3[i];
    }
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sizeof(struct BattleMsgData) + 4);
}

void BtlController_EmitPrintSelectionString(u8 bufferId, u16 stringId)
{
    s32 i;
    struct BattleMsgData *stringInfo;

    sBattleBuffersTransferData[0] = CONTROLLER_PRINTSTRINGPLAYERONLY;
    sBattleBuffersTransferData[1] = CONTROLLER_PRINTSTRINGPLAYERONLY;
    sBattleBuffersTransferData[2] = stringId;
    sBattleBuffersTransferData[3] = (stringId & 0xFF00) >> 8;

    stringInfo = (struct BattleMsgData *)(&sBattleBuffersTransferData[4]);
    stringInfo->currentMove = gCurrentMove;
    stringInfo->originallyUsedMove = gChosenMove;
    stringInfo->lastItem = gLastUsedItem;
    stringInfo->lastAbility = gLastUsedAbility;
    stringInfo->scrActive = gBattleScripting.battler;
    stringInfo->bakScriptPartyIdx = gBattleStruct->scriptPartyIdx;

    for (i = 0; i < MAX_BATTLERS_COUNT; i++)
        stringInfo->abilities[i] = gBattleMons[i].ability;
    for (i = 0; i < TEXT_BUFF_ARRAY_COUNT; i++)
    {
        stringInfo->textBuffs[0][i] = gBattleTextBuff1[i];
        stringInfo->textBuffs[1][i] = gBattleTextBuff2[i];
        stringInfo->textBuffs[2][i] = gBattleTextBuff3[i];
    }
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sizeof(struct BattleMsgData) + 4);
}

// itemId only relevant for B_ACTION_USE_ITEM
void BtlController_EmitChooseAction(u8 bufferId, u8 action, u16 itemId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_CHOOSEACTION;
    sBattleBuffersTransferData[1] = action;
    sBattleBuffersTransferData[2] = itemId;
    sBattleBuffersTransferData[3] = (itemId & 0xFF00) >> 8;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

// Only used by the forfeit prompt in the Battle Frontier
// For other Yes/No boxes in battle, see Cmd_yesnobox
void BtlController_EmitYesNoBox(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_YESNOBOX;
    sBattleBuffersTransferData[1] = CONTROLLER_YESNOBOX;
    sBattleBuffersTransferData[2] = CONTROLLER_YESNOBOX;
    sBattleBuffersTransferData[3] = CONTROLLER_YESNOBOX;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitChooseMove(u8 bufferId, bool8 isDoubleBattle, bool8 noPPNumber, struct ChooseMoveStruct *movePPData)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_CHOOSEMOVE;
    sBattleBuffersTransferData[1] = isDoubleBattle;
    sBattleBuffersTransferData[2] = noPPNumber;
    sBattleBuffersTransferData[3] = 0;
    for (i = 0; i < sizeof(*movePPData); i++)
        sBattleBuffersTransferData[4 + i] = *((u8 *)(movePPData) + i);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sizeof(*movePPData) + 4);
}

void BtlController_EmitChooseItem(u8 bufferId, u8 *battlePartyOrder)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_OPENBAG;
    for (i = 0; i < PARTY_SIZE / 2; i++)
        sBattleBuffersTransferData[1 + i] = battlePartyOrder[i];
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitChoosePokemon(u8 bufferId, u8 caseId, u8 slotId, u8 abilityId, u8 *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_CHOOSEPOKEMON;
    sBattleBuffersTransferData[1] = caseId;
    sBattleBuffersTransferData[2] = slotId;
    sBattleBuffersTransferData[3] = abilityId;
    for (i = 0; i < 3; i++)
        sBattleBuffersTransferData[4 + i] = data[i];
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 8);  // Only 7 bytes were written.
}

static void UNUSED BtlController_EmitCmd23(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_23;
    sBattleBuffersTransferData[1] = CONTROLLER_23;
    sBattleBuffersTransferData[2] = CONTROLLER_23;
    sBattleBuffersTransferData[3] = CONTROLLER_23;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

// why is the argument u16 if it's being cast to s16 anyway?
void BtlController_EmitHealthBarUpdate(u8 bufferId, u16 hpValue)
{
    sBattleBuffersTransferData[0] = CONTROLLER_HEALTHBARUPDATE;
    sBattleBuffersTransferData[1] = 0;
    sBattleBuffersTransferData[2] = (s16)hpValue;
    sBattleBuffersTransferData[3] = ((s16)hpValue & 0xFF00) >> 8;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

// why is the argument u16 if it's being cast to s16 anyway?
void BtlController_EmitExpUpdate(u8 bufferId, u8 partyId, u16 expPoints)
{
    sBattleBuffersTransferData[0] = CONTROLLER_EXPUPDATE;
    sBattleBuffersTransferData[1] = partyId;
    sBattleBuffersTransferData[2] = (s16)expPoints;
    sBattleBuffersTransferData[3] = ((s16)expPoints & 0xFF00) >> 8;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitStatusIconUpdate(u8 bufferId, u32 status1, u32 status2)
{
    sBattleBuffersTransferData[0] = CONTROLLER_STATUSICONUPDATE;
    sBattleBuffersTransferData[1] = status1;
    sBattleBuffersTransferData[2] = (status1 & 0x0000FF00) >> 8;
    sBattleBuffersTransferData[3] = (status1 & 0x00FF0000) >> 16;
    sBattleBuffersTransferData[4] = (status1 & 0xFF000000) >> 24;
    sBattleBuffersTransferData[5] = status2;
    sBattleBuffersTransferData[6] = (status2 & 0x0000FF00) >> 8;
    sBattleBuffersTransferData[7] = (status2 & 0x00FF0000) >> 16;
    sBattleBuffersTransferData[8] = (status2 & 0xFF000000) >> 24;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 9);
}

void BtlController_EmitStatusAnimation(u8 bufferId, bool8 status2, u32 status)
{
    sBattleBuffersTransferData[0] = CONTROLLER_STATUSANIMATION;
    sBattleBuffersTransferData[1] = status2;
    sBattleBuffersTransferData[2] = status;
    sBattleBuffersTransferData[3] = (status & 0x0000FF00) >> 8;
    sBattleBuffersTransferData[4] = (status & 0x00FF0000) >> 16;
    sBattleBuffersTransferData[5] = (status & 0xFF000000) >> 24;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 6);
}

static void UNUSED BtlController_EmitStatusXor(u8 bufferId, u8 b)
{
    sBattleBuffersTransferData[0] = CONTROLLER_STATUSXOR;
    sBattleBuffersTransferData[1] = b;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

void BtlController_EmitDataTransfer(u8 bufferId, u16 size, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_DATATRANSFER;
    sBattleBuffersTransferData[1] = CONTROLLER_DATATRANSFER;
    sBattleBuffersTransferData[2] = size;
    sBattleBuffersTransferData[3] = (size & 0xFF00) >> 8;
    for (i = 0; i < size; i++)
        sBattleBuffersTransferData[4 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, size + 4);
}

#ifndef VER_64BIT
static void UNUSED BtlController_EmitDMA3Transfer(u8 bufferId, void *dst, u16 size, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_DMA3TRANSFER;
    sBattleBuffersTransferData[1] = (u32)(dst);
    sBattleBuffersTransferData[2] = ((u32)(dst) & 0x0000FF00) >> 8;
    sBattleBuffersTransferData[3] = ((u32)(dst) & 0x00FF0000) >> 16;
    sBattleBuffersTransferData[4] = ((u32)(dst) & 0xFF000000) >> 24;
    sBattleBuffersTransferData[5] = size;
    sBattleBuffersTransferData[6] = (size & 0xFF00) >> 8;
    for (i = 0; i < size; i++)
        sBattleBuffersTransferData[7 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, size + 7);
}
#endif

static void UNUSED BtlController_EmitPlayBGM(u8 bufferId, u16 songId, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_PLAYBGM;
    sBattleBuffersTransferData[1] = songId;
    sBattleBuffersTransferData[2] = (songId & 0xFF00) >> 8;

    // Nonsense loop using songId as a size
    // Would go out of bounds for any song id after SE_RG_BAG_POCKET (253)
    for (i = 0; i < songId; i++)
        sBattleBuffersTransferData[3 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, songId + 3);
}

static void UNUSED BtlController_EmitCmd32(u8 bufferId, u16 size, void *data)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_32;
    sBattleBuffersTransferData[1] = size;
    sBattleBuffersTransferData[2] = (size & 0xFF00) >> 8;
    for (i = 0; i < size; i++)
        sBattleBuffersTransferData[3 + i] = *(u8 *)(data++);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, size + 3);
}

void BtlController_EmitTwoReturnValues(u8 bufferId, u8 ret8, u16 ret16)
{
    sBattleBuffersTransferData[0] = CONTROLLER_TWORETURNVALUES;
    sBattleBuffersTransferData[1] = ret8;
    sBattleBuffersTransferData[2] = ret16;
    sBattleBuffersTransferData[3] = (ret16 & 0xFF00) >> 8;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitChosenMonReturnValue(u8 bufferId, u8 partyId, u8 *battlePartyOrder)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_CHOSENMONRETURNVALUE;
    sBattleBuffersTransferData[1] = partyId;
#ifdef UBFIX
    if (battlePartyOrder != NULL)
#endif
    {
    for (i = 0; i < (int)ARRAY_COUNT(gBattlePartyCurrentOrder); i++)
        sBattleBuffersTransferData[2 + i] = battlePartyOrder[i];
    }

    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 5);
}

void BtlController_EmitOneReturnValue(u8 bufferId, u16 ret)
{
    sBattleBuffersTransferData[0] = CONTROLLER_ONERETURNVALUE;
    sBattleBuffersTransferData[1] = ret;
    sBattleBuffersTransferData[2] = (ret & 0xFF00) >> 8;
    sBattleBuffersTransferData[3] = 0;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitOneReturnValue_Duplicate(u8 bufferId, u16 ret)
{
    sBattleBuffersTransferData[0] = CONTROLLER_ONERETURNVALUE_DUPLICATE;
    sBattleBuffersTransferData[1] = ret;
    sBattleBuffersTransferData[2] = (ret & 0xFF00) >> 8;
    sBattleBuffersTransferData[3] = 0;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitClearUnkVar(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_CLEARUNKVAR;
    sBattleBuffersTransferData[1] = CONTROLLER_CLEARUNKVAR;
    sBattleBuffersTransferData[2] = CONTROLLER_CLEARUNKVAR;
    sBattleBuffersTransferData[3] = CONTROLLER_CLEARUNKVAR;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitSetUnkVar(u8 bufferId, u8 b)
{
    sBattleBuffersTransferData[0] = CONTROLLER_SETUNKVAR;
    sBattleBuffersTransferData[1] = b;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

static void UNUSED BtlController_EmitClearUnkFlag(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_CLEARUNKFLAG;
    sBattleBuffersTransferData[1] = CONTROLLER_CLEARUNKFLAG;
    sBattleBuffersTransferData[2] = CONTROLLER_CLEARUNKFLAG;
    sBattleBuffersTransferData[3] = CONTROLLER_CLEARUNKFLAG;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

static void UNUSED BtlController_EmitToggleUnkFlag(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_TOGGLEUNKFLAG;
    sBattleBuffersTransferData[1] = CONTROLLER_TOGGLEUNKFLAG;
    sBattleBuffersTransferData[2] = CONTROLLER_TOGGLEUNKFLAG;
    sBattleBuffersTransferData[3] = CONTROLLER_TOGGLEUNKFLAG;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitHitAnimation(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_HITANIMATION;
    sBattleBuffersTransferData[1] = CONTROLLER_HITANIMATION;
    sBattleBuffersTransferData[2] = CONTROLLER_HITANIMATION;
    sBattleBuffersTransferData[3] = CONTROLLER_HITANIMATION;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitCantSwitch(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_CANTSWITCH;
    sBattleBuffersTransferData[1] = CONTROLLER_CANTSWITCH;
    sBattleBuffersTransferData[2] = CONTROLLER_CANTSWITCH;
    sBattleBuffersTransferData[3] = CONTROLLER_CANTSWITCH;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitPlaySE(u8 bufferId, u16 songId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_PLAYSE;
    sBattleBuffersTransferData[1] = songId;
    sBattleBuffersTransferData[2] = (songId & 0xFF00) >> 8;
    sBattleBuffersTransferData[3] = 0;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitPlayFanfareOrBGM(u8 bufferId, u16 songId, bool8 playBGM)
{
    sBattleBuffersTransferData[0] = CONTROLLER_PLAYFANFAREORBGM;
    sBattleBuffersTransferData[1] = songId;
    sBattleBuffersTransferData[2] = (songId & 0xFF00) >> 8;
    sBattleBuffersTransferData[3] = playBGM;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitFaintingCry(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_FAINTINGCRY;
    sBattleBuffersTransferData[1] = CONTROLLER_FAINTINGCRY;
    sBattleBuffersTransferData[2] = CONTROLLER_FAINTINGCRY;
    sBattleBuffersTransferData[3] = CONTROLLER_FAINTINGCRY;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitIntroSlide(u8 bufferId, u8 environmentId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_INTROSLIDE;
    sBattleBuffersTransferData[1] = environmentId;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

void BtlController_EmitIntroTrainerBallThrow(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_INTROTRAINERBALLTHROW;
    sBattleBuffersTransferData[1] = CONTROLLER_INTROTRAINERBALLTHROW;
    sBattleBuffersTransferData[2] = CONTROLLER_INTROTRAINERBALLTHROW;
    sBattleBuffersTransferData[3] = CONTROLLER_INTROTRAINERBALLTHROW;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitDrawPartyStatusSummary(u8 bufferId, struct HpAndStatus *hpAndStatus, u8 flags)
{
    s32 i;

    sBattleBuffersTransferData[0] = CONTROLLER_DRAWPARTYSTATUSSUMMARY;
    sBattleBuffersTransferData[1] = flags & ~PARTY_SUMM_SKIP_DRAW_DELAY; // If true, skip player side
    sBattleBuffersTransferData[2] = (flags & PARTY_SUMM_SKIP_DRAW_DELAY) >> 7; // If true, skip delay after drawing. True during intro
    sBattleBuffersTransferData[3] = CONTROLLER_DRAWPARTYSTATUSSUMMARY;
    for (i = 0; i < (s32)(sizeof(struct HpAndStatus) * PARTY_SIZE); i++)
        sBattleBuffersTransferData[4 + i] = *(i + (u8 *)(hpAndStatus));
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sizeof(struct HpAndStatus) * PARTY_SIZE + 4);
}

void BtlController_EmitHidePartyStatusSummary(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_HIDEPARTYSTATUSSUMMARY;
    sBattleBuffersTransferData[1] = CONTROLLER_HIDEPARTYSTATUSSUMMARY;
    sBattleBuffersTransferData[2] = CONTROLLER_HIDEPARTYSTATUSSUMMARY;
    sBattleBuffersTransferData[3] = CONTROLLER_HIDEPARTYSTATUSSUMMARY;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitEndBounceEffect(u8 bufferId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_ENDBOUNCE;
    sBattleBuffersTransferData[1] = CONTROLLER_ENDBOUNCE;
    sBattleBuffersTransferData[2] = CONTROLLER_ENDBOUNCE;
    sBattleBuffersTransferData[3] = CONTROLLER_ENDBOUNCE;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitSpriteInvisibility(u8 bufferId, bool8 isInvisible)
{
    sBattleBuffersTransferData[0] = CONTROLLER_SPRITEINVISIBILITY;
    sBattleBuffersTransferData[1] = isInvisible;
    sBattleBuffersTransferData[2] = CONTROLLER_SPRITEINVISIBILITY;
    sBattleBuffersTransferData[3] = CONTROLLER_SPRITEINVISIBILITY;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

void BtlController_EmitBattleAnimation(u8 bufferId, u8 animationId, u16 argument)
{
    sBattleBuffersTransferData[0] = CONTROLLER_BATTLEANIMATION;
    sBattleBuffersTransferData[1] = animationId;
    sBattleBuffersTransferData[2] = argument;
    sBattleBuffersTransferData[3] = (argument & 0xFF00) >> 8;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 4);
}

// mode is a LINK_STANDBY_* constant
void BtlController_EmitLinkStandbyMsg(u8 bufferId, u8 mode, bool32 record)
{
    bool8 record_ = record;
    sBattleBuffersTransferData[0] = CONTROLLER_LINKSTANDBYMSG;
    sBattleBuffersTransferData[1] = mode;

    if (record_)
        sBattleBuffersTransferData[3] = sBattleBuffersTransferData[2] = RecordedBattle_BufferNewBattlerData(&sBattleBuffersTransferData[4]);
    else
        sBattleBuffersTransferData[3] = sBattleBuffersTransferData[2] = 0;

    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sBattleBuffersTransferData[2] + 4);
}

void BtlController_EmitResetActionMoveSelection(u8 bufferId, u8 caseId)
{
    sBattleBuffersTransferData[0] = CONTROLLER_RESETACTIONMOVESELECTION;
    sBattleBuffersTransferData[1] = caseId;
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, 2);
}

void BtlController_EmitEndLinkBattle(u8 bufferId, u8 battleOutcome)
{
    sBattleBuffersTransferData[0] = CONTROLLER_ENDLINKBATTLE;
    sBattleBuffersTransferData[1] = battleOutcome;
    sBattleBuffersTransferData[2] = gSaveBlock2Ptr->frontier.disableRecordBattle;
    sBattleBuffersTransferData[3] = gSaveBlock2Ptr->frontier.disableRecordBattle;
    sBattleBuffersTransferData[5] = sBattleBuffersTransferData[4] = RecordedBattle_BufferNewBattlerData(&sBattleBuffersTransferData[6]);
    PrepareBufferDataTransfer(bufferId, sBattleBuffersTransferData, sBattleBuffersTransferData[4] + 6);
}
