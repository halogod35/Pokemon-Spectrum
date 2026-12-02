// PS-107 round 2: pokefirered's Teachy TV (src/teachy_tv.c), ported to Emerald's menus. The program list, the POKé DUDE
// walking through Route 1's tall grass on the screen, his talk, and the four battle programs (the POKé DUDE's demo
// battles: src/battle_pokedude.c). pokefirered lists the TM and the item-registering programs only when the player has
// the TM CASE (they open the TM CASE and FireRed's bag); this game has no TM CASE, so the list is pokefirered's
// four-program one. The graphics (graphics/kanto_field_specials/teachy_tv_*) and the texts
// (src/data/kanto_teachy_tv_text.h) are copied from pokefirered by tools/kanto_import --events. The screen's
// background shows Route 1 drawn from Kanto's imported layout and tilesets.
#include "global.h"
#include "battle.h"
#include "battle_main.h"
#include "battle_pokedude.h"
#include "battle_setup.h"
#include "battle_transition.h"
#include "bg.h"
#include "decompress.h"
#include "event_data.h"
#include "event_object_movement.h"
#include "fieldmap.h"
#include "gpu_regs.h"
#include "item_menu.h"
#include "list_menu.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "menu_helpers.h"
#include "overworld.h"
#include "palette.h"
#include "pokemon.h"
#include "random.h"
#include "scanline_effect.h"
#include "sound.h"
#include "sprite.h"
#include "task.h"
#include "teachy_tv.h"
#include "text.h"
#include "window.h"
#include "constants/battle.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/layouts.h"
#include "constants/rgb.h"
#include "constants/songs.h"

#include "data/kanto_teachy_tv_text.h"

extern const struct MapLayout *const gMapLayouts[];
extern const struct SpritePalette gSpritePalette_GeneralFieldEffect1;

struct TeachyTvCtrlBlk
{
    MainCallback callback;
    u8 mode;
    u8 whichScript;
    u16 scrollOffset;
    u16 selectedRow;
};

struct TeachyTvBuf
{
    MainCallback savedCallback;
    u16 screenTilemap[BG_SCREEN_SIZE / 2];
    u16 buffer2[BG_SCREEN_SIZE / 2];
    u16 buffer3[BG_SCREEN_SIZE / 2];
    u16 titleTilemap[BG_SCREEN_SIZE / 2];
    u8 grassAnimCounterLo;
    u8 grassAnimCounterHi;
    u8 grassAnimDisabled;
};

static EWRAM_DATA struct TeachyTvCtrlBlk sStaticResources = {0};
static EWRAM_DATA struct TeachyTvBuf *sResources = NULL;

static void TTVcmd_TransitionRenderBg2TeachyTvGraphicInitNpcPos(u8 taskId);
static void TTVcmd_ClearBg2TeachyTvGraphic(u8 taskId);
static void TTVcmd_NpcMoveAndSetupTextPrinter(u8 taskId);
static void TTVcmd_IdleIfTextPrinterIsActive(u8 taskId);
static void TTVcmd_TextPrinterSwitchStringByOptionChosen(u8 taskId);
static void TTVcmd_TextPrinterSwitchStringByOptionChosen2(u8 taskId);
static void TTVcmd_EraseTextWindowIfKeyPressed(u8 taskId);
static void TTVcmd_StartAnimNpcWalkIntoGrass(u8 taskId);
static void TTVcmd_DudeMoveUp(u8 taskId);
static void TTVcmd_DudeMoveRight(u8 taskId);
static void TTVcmd_DudeTurnLeft(u8 taskId);
static void TTVcmd_DudeMoveLeft(u8 taskId);
static void TTVcmd_RenderAndRemoveBg1EndGraphic(u8 taskId);
static void TTVcmd_TaskBattleOrFadeByOptionChosen(u8 taskId);
static void TTVcmd_End(u8 taskId);
static void TeachyTvCallback(void);
static void TeachyTvMainCallback(void);
static void TeachyTvVblankHandler(void);
static void TeachyTvPostBattleFadeControl(u8 taskId);
static void TeachyTvOptionListController(u8 taskId);
static void TeachyTvQuitFadeControlAndTaskDel(u8 taskId);
static void TeachyTvRenderMsgAndSwitchClusterFuncs(u8 taskId);
static void TeachyTvClearBg1EndGraphicText(void);
static void TeachyTvPrepBattle(u8 taskId);
static void TeachyTvGrassAnimationMain(u8 taskId, s16 x, s16 y, u8 subpriority, bool8 mode);
static void TeachyTvLoadBg3Map(u16 *buffer);
static u8 TeachyTvGrassAnimationCheckIfNeedsToGenerateGrassObj(s16 x, s16 y);
static void TeachyTvGrassAnimationObjCallback(struct Sprite *sprite);
static void TeachyTvRestorePlayerPartyCallback(void);
static void TeachyTvPreBattleAnimAndSetBattleCallback(u8 taskId);

static const u32 sTeachyTv_Gfx[] = INCGFX_U32("graphics/kanto_field_specials/teachy_tv_tiles.png", ".4bpp.lz");
static const u16 sTeachyTv_Pal[] = INCGFX_U16("graphics/kanto_field_specials/teachy_tv.pal", ".gbapal");
static const u16 sTeachyTvScreen_Tilemap[] = INCBIN_U16("graphics/kanto_field_specials/teachy_tv_screen.bin");
static const u16 sTeachyTvTitle_Tilemap[] = INCBIN_U16("graphics/kanto_field_specials/teachy_tv_title.bin");

static const struct BgTemplate sBgTemplates[] =
{
    {
        .bg = 0,
        .charBaseIndex = 0,
        .mapBaseIndex = 31,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 1,
        .baseTile = 0,
    },
    {
        .bg = 1,
        .charBaseIndex = 0,
        .mapBaseIndex = 30,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 0,
        .baseTile = 0,
    },
    {
        .bg = 2,
        .charBaseIndex = 0,
        .mapBaseIndex = 29,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 2,
        .baseTile = 0,
    },
    {
        .bg = 3,
        .charBaseIndex = 2,
        .mapBaseIndex = 28,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 3,
        .baseTile = 0,
    },
};

static const struct WindowTemplate sWindowTemplates[] =
{
    {
        .bg = 1,
        .tilemapLeft = 2,
        .tilemapTop = 15,
        .width = 26,
        .height = 4,
        .paletteNum = 3,
        .baseBlock = 0x0EA,
    },
    {
        .bg = 0,
        .tilemapLeft = 4,
        .tilemapTop = 1,
        .width = 22,
        .height = 12,
        .paletteNum = 3,
        .baseBlock = 0x152,
    },
    DUMMY_WIN_TEMPLATE,
};

// pokefirered's sListMenuItems_NoTMCase (see the top of the file)
static const struct ListMenuItem sListMenuItems[] =
{
    {gKantoTeachyTvString_TeachBattle,    TTVSCR_BATTLE},
    {gKantoTeachyTvString_StatusProblems, TTVSCR_STATUS},
    {gKantoTeachyTvString_TypeMatchups,   TTVSCR_MATCHUPS},
    {gKantoTeachyTvString_CatchPkmn,      TTVSCR_CATCHING},
    {gKantoTeachyTvString_Cancel,         LIST_CANCEL},
};

static void TeachyTvAudioByInput(s32 itemIndex, bool8 onInit, struct ListMenu *list)
{
    if (onInit != TRUE)
        PlaySE(SE_SELECT);
}

static const struct ListMenuTemplate sListMenuTemplate =
{
    .items = sListMenuItems,
    .moveCursorFunc = TeachyTvAudioByInput,
    .itemPrintFunc = NULL,
    .totalItems = ARRAY_COUNT(sListMenuItems),
    .maxShowed = ARRAY_COUNT(sListMenuItems),
    .windowId = 1,
    .header_X = 0,
    .item_X = 8,
    .cursor_X = 0,
    .upText_Y = 14, // pokefirered: (6 + 8) & 0xF for the five-line list
    .cursorPal = 1,
    .fillValue = 0,
    .cursorShadowPal = 2,
    .lettersSpacing = 0,
    .itemVerticalPadding = 0,
    .scrollMultiple = LIST_NO_MULTIPLE_SCROLL,
    .fontId = FONT_NORMAL,
    .cursorKind = CURSOR_BLACK_ARROW,
};

// the step of the program to come back to after its battle (TTVcmd_TextPrinterSwitchStringByOptionChosen2)
static const u8 sWhereToReturnToFromBattle[] = {12, 12, 12, 12};

static void (*const sBattleScript[])(u8) =
{
    TTVcmd_TransitionRenderBg2TeachyTvGraphicInitNpcPos,
    TTVcmd_ClearBg2TeachyTvGraphic,
    TTVcmd_NpcMoveAndSetupTextPrinter,
    TTVcmd_IdleIfTextPrinterIsActive,
    TTVcmd_IdleIfTextPrinterIsActive,
    TTVcmd_TextPrinterSwitchStringByOptionChosen,
    TTVcmd_IdleIfTextPrinterIsActive,
    TTVcmd_EraseTextWindowIfKeyPressed,
    TTVcmd_StartAnimNpcWalkIntoGrass,
    TTVcmd_DudeMoveUp,
    TTVcmd_DudeMoveRight,
    TTVcmd_TaskBattleOrFadeByOptionChosen,
    TTVcmd_TextPrinterSwitchStringByOptionChosen2,
    TTVcmd_IdleIfTextPrinterIsActive,
    TTVcmd_EraseTextWindowIfKeyPressed,
    TTVcmd_DudeTurnLeft,
    TTVcmd_DudeMoveLeft,
    TTVcmd_RenderAndRemoveBg1EndGraphic,
    TTVcmd_End,
};

static void TeachyTvCallback(void)
{
    RunTasks();
    RunTextPrinters(); // pokefirered's RunTextPrinters_CheckActive ran them from the program steps
    AnimateSprites();
    BuildOamBuffer();
    DoScheduledBgTilemapCopiesToVram();
    UpdatePaletteFade();
}

static void TeachyTvVblankHandler(void)
{
    LoadOam();
    ProcessSpriteCopyRequests();
    TransferPlttBuffer();
}

// mode 0: a fresh start (from the bag or the field), 1: back to the program list where it was, 2: back from a battle
void InitTeachyTvController(u8 mode, MainCallback cb)
{
    sStaticResources.mode = mode;
    sStaticResources.callback = cb;
    if (mode == 0)
    {
        sStaticResources.scrollOffset = 0;
        sStaticResources.selectedRow = 0;
        sStaticResources.whichScript = TTVSCR_BATTLE;
    }
    if (mode == 1)
        sStaticResources.mode = 0;
    SetMainCallback2(TeachyTvMainCallback);
}

void CB2_ReturnToTeachyTV(void)
{
    if (sStaticResources.mode == 1)
        InitTeachyTvController(1, sStaticResources.callback);
    else
        InitTeachyTvController(2, sStaticResources.callback);
}

void SetTeachyTvControllerModeToResume(void)
{
    sStaticResources.mode = 1;
}

static void TeachyTvSetupBg(void)
{
    ResetAllBgsCoordinates();
    ResetBgsAndClearDma3BusyFlags(0);
    InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
    SetBgTilemapBuffer(1, sResources->screenTilemap);
    SetBgTilemapBuffer(2, sResources->buffer2);
    SetBgTilemapBuffer(3, sResources->buffer3);
    SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_OBJ_1D_MAP | DISPCNT_OBJ_ON | DISPCNT_WIN0_ON);
    ShowBg(0);
    ShowBg(1);
    ShowBg(2);
    ShowBg(3);
    ChangeBgX(3, 0x1000, BG_COORD_SUB);
    ChangeBgY(3, 0x2800, BG_COORD_ADD);
    sResources->grassAnimCounterLo = 0;
    sResources->grassAnimCounterHi = 3;
    SetGpuReg(REG_OFFSET_BLDCNT, 0);
}

static void TeachyTvLoadGraphic(void)
{
    u16 black = RGB_BLACK;

    ResetTempTileDataBuffers();
    DecompressAndCopyTileDataToVram(1, sTeachyTv_Gfx, 0, 0, 0);
    memcpy(sResources->screenTilemap, sTeachyTvScreen_Tilemap, min(sizeof(sResources->screenTilemap), sizeof(sTeachyTvScreen_Tilemap)));
    memcpy(sResources->titleTilemap, sTeachyTvTitle_Tilemap, min(sizeof(sResources->titleTilemap), sizeof(sTeachyTvTitle_Tilemap)));
    LoadPalette(sTeachyTv_Pal, BG_PLTT_ID(0), min(sizeof(sTeachyTv_Pal), 4 * PLTT_SIZE_4BPP));
    LoadPalette(&black, BG_PLTT_ID(0), sizeof(black));
    LoadSpritePalette(&gSpritePalette_GeneralFieldEffect1);
    TeachyTvLoadBg3Map(sResources->buffer3);
}

static void TeachyTvCreateAndRenderRbox(void)
{
    InitWindows(sWindowTemplates);
    DeactivateAllTextPrinters();
    FillWindowPixelBuffer(0, PIXEL_FILL(0xC));
    PutWindowTilemap(0);
    PutWindowTilemap(1);
    CopyWindowToVram(0, COPYWIN_GFX);
}

static u8 TeachyTvSetupWindow(void)
{
    gMultiuseListMenuTemplate = sListMenuTemplate;
    return ListMenuInit(&gMultiuseListMenuTemplate, sStaticResources.scrollOffset, sStaticResources.selectedRow);
}

static void TeachyTvInitIo(void)
{
    SetGpuReg(REG_OFFSET_WININ, 0x3F);
    SetGpuReg(REG_OFFSET_WINOUT, 0x1F);
    SetGpuReg(REG_OFFSET_BLDCNT, 0xCC);
    SetGpuReg(REG_OFFSET_BLDY, 0x5);
}

static u8 TeachyTvSetupObjEventAndOam(void)
{
    u8 objId = CreateObjectGraphicsSprite(OBJ_EVENT_GFX_KANTO_TEACHY_TV_HOST, SpriteCallbackDummy, 0, 0, 8);

    if (objId == MAX_SPRITES)
        return objId;
    gSprites[objId].oam.priority = 2;
    gSprites[objId].invisible = TRUE;
    return objId;
}

static struct Sprite *TeachyTvGetHostSprite(s16 *data)
{
    static struct Sprite sDummy;

    if ((u16)data[1] >= MAX_SPRITES)
    {
        memset(&sDummy, 0, sizeof(sDummy));
        return &sDummy;
    }
    return &gSprites[data[1]];
}

static void TeachyTvSetSpriteCoordsAndSwitchFrame(u8 objId, u16 x, u16 y, u8 frame)
{
    if (objId >= MAX_SPRITES)
        return;
    gSprites[objId].x2 = x;
    gSprites[objId].y2 = y;
    gSprites[objId].invisible = FALSE;
    StartSpriteAnim(&gSprites[objId], frame);
}

static void TeachyTvSetWindowRegs(void)
{
    SetGpuReg(REG_OFFSET_WIN0V, 0xC64);
    SetGpuReg(REG_OFFSET_WIN0H, 0x1CD4);
}

static void TeachyTvClearWindowRegs(void)
{
    SetGpuReg(REG_OFFSET_WIN0V, 0);
    SetGpuReg(REG_OFFSET_WIN0H, 0);
}

static void TeachyTvBg2AnimController(void)
{
    u16 *tilemapBuffer = GetBgTilemapBuffer(2);
    u8 i, j;

    for (i = 1; i < 13; i++)
    {
        for (j = 2; j < 28; j++)
            tilemapBuffer[32 * i + j] = ((Random() & 3) << 10) + 0x301F;
    }
    ScheduleBgCopyTilemapToVram(2);
}

static void TeachyTvSetupPostBattleWindowAndObj(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    ClearWindowTilemap(1);
    TeachyTvClearWindowRegs();
    TeachyTvSetSpriteCoordsAndSwitchFrame(data[1], 0x78, 0x38, 0);
    ChangeBgX(3, 0x3000, BG_COORD_ADD);
    ChangeBgY(3, 0x3000, BG_COORD_SUB);
    sResources->grassAnimCounterLo += 3;
    sResources->grassAnimCounterHi -= 3;
    data[4] = 0;
    data[5] = 0;
    TeachyTvGrassAnimationMain(taskId, obj->x2, obj->y2, 0, TRUE);
}

static void TeachyTvMainCallback(void)
{
    u8 taskId;

    switch (gMain.state)
    {
    case 0:
        sResources = AllocZeroed(sizeof(struct TeachyTvBuf));
        sResources->savedCallback = NULL;
        sResources->grassAnimDisabled = FALSE;
        SetVBlankHBlankCallbacksToNull();
        ClearScheduledBgCopiesToVram();
        ScanlineEffect_Stop();
        FreeAllSpritePalettes();
        ResetPaletteFade();
        ResetSpriteData();
        ResetTasks();
        TeachyTvSetupBg();
        TeachyTvLoadGraphic();
        gMain.state++;
        break;
    case 1:
        if (FreeTempTileDataBuffersIfPossible() == TRUE)
            return;
        TeachyTvCreateAndRenderRbox();
        TeachyTvInitIo();
        if (sStaticResources.mode == 2)
        {
            taskId = CreateTask(TeachyTvPostBattleFadeControl, 0);
            gTasks[taskId].data[1] = TeachyTvSetupObjEventAndOam();
            TeachyTvSetupPostBattleWindowAndObj(taskId);
        }
        else
        {
            taskId = CreateTask(TeachyTvOptionListController, 0);
            gTasks[taskId].data[0] = TeachyTvSetupWindow();
            gTasks[taskId].data[1] = TeachyTvSetupObjEventAndOam();
            PlayNewMapMusic(MUS_RG_TEACHY_TV_MENU);
            TeachyTvSetWindowRegs();
        }
        ScheduleBgCopyTilemapToVram(0);
        ScheduleBgCopyTilemapToVram(1);
        ScheduleBgCopyTilemapToVram(2);
        ScheduleBgCopyTilemapToVram(3);
        BlendPalettes(PALETTES_ALL, 16, RGB_BLACK);
        BeginNormalPaletteFade(PALETTES_ALL, 0, 16, 0, RGB_BLACK);
        SetVBlankCallback(TeachyTvVblankHandler);
        SetMainCallback2(TeachyTvCallback);
        break;
    }
}

static void TeachyTvInitTextPrinter(const u8 *text)
{
    gTextFlags.autoScroll = FALSE;
    AddTextPrinterParameterized2(0, FONT_NORMAL, text, GetPlayerTextSpeedDelay(), NULL, 1, 0xC, 3);
}

static void TeachyTvFree(void)
{
    Free(sResources);
    sResources = NULL;
    FreeAllWindowBuffers();
}

static void TeachyTvQuitBeginFade(u8 taskId)
{
    BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
    gTasks[taskId].func = TeachyTvQuitFadeControlAndTaskDel;
}

static void TeachyTvQuitFadeControlAndTaskDel(u8 taskId)
{
    if (!gPaletteFade.active)
    {
        if (sResources->savedCallback != NULL)
        {
            SetMainCallback2(sResources->savedCallback);
        }
        else
        {
            Overworld_PlaySpecialMapMusic();
            SetMainCallback2(sStaticResources.callback);
        }
        TeachyTvFree();
        DestroyTask(taskId);
    }
}

static void TeachyTvOptionListController(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    s32 input;

    TeachyTvBg2AnimController();
    if (!gPaletteFade.active)
    {
        input = ListMenu_ProcessInput(data[0]);
        ListMenuGetScrollAndRow(data[0], &sStaticResources.scrollOffset, &sStaticResources.selectedRow);
        if (JOY_NEW(SELECT_BUTTON) && sStaticResources.callback != CB2_ReturnToBagMenuPocket)
        {
            PlaySE(SE_SELECT);
            TeachyTvQuitBeginFade(taskId);
        }
        else
        {
            switch (input)
            {
            case LIST_NOTHING_CHOSEN:
                break;
            case LIST_CANCEL:
                PlaySE(SE_SELECT);
                TeachyTvQuitBeginFade(taskId);
                break;
            default:
                if (input < TTVSCR_BATTLE || input > TTVSCR_CATCHING)
                    break;
                PlaySE(SE_SELECT);
                sStaticResources.whichScript = input;
                DestroyListMenuTask(data[0], &sStaticResources.scrollOffset, &sStaticResources.selectedRow);
                TeachyTvClearWindowRegs();
                ClearWindowTilemap(1);
                ScheduleBgCopyTilemapToVram(0);
                data[3] = 0;
                data[2] = 0;
                gTasks[taskId].func = TeachyTvRenderMsgAndSwitchClusterFuncs;
                break;
            }
        }
    }
}

static void TTVcmd_TransitionRenderBg2TeachyTvGraphicInitNpcPos(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    TeachyTvBg2AnimController();
    if (++data[2] > 63)
    {
        CopyToBgTilemapBufferRect_ChangePalette(2, sResources->titleTilemap, 0, 0, 32, 32, 0x11);
        TeachyTvSetSpriteCoordsAndSwitchFrame(data[1], 8, 0x38, 7);
        ScheduleBgCopyTilemapToVram(2);
        data[2] = 0;
        data[3]++;
        PlayNewMapMusic(MUS_RG_FOLLOW_ME);
    }
}

static void TTVcmd_ClearBg2TeachyTvGraphic(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (++data[2] == 134)
    {
        FillBgTilemapBufferRect_Palette0(2, 0, 2, 1, 26, 12);
        ScheduleBgCopyTilemapToVram(2);
        data[2] = 0;
        data[3]++;
    }
}

static void TTVcmd_NpcMoveAndSetupTextPrinter(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    if (data[2] != 35)
    {
        data[2]++;
    }
    else if (obj->x2 >= 0x78 || (u16)data[1] >= MAX_SPRITES)
    {
        if ((u16)data[1] < MAX_SPRITES)
            StartSpriteAnim(obj, 0);
        TeachyTvInitTextPrinter(gKantoTeachyTvText_PokedudeSaysHello);
        data[2] = 0;
        data[3]++;
    }
    else
    {
        obj->x2++;
    }
}

static void TTVcmd_IdleIfTextPrinterIsActive(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!IsTextPrinterActive(0))
        data[3]++;
}

static void TeachyTvRenderMsgAndSwitchClusterFuncs(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (JOY_NEW(B_BUTTON))
    {
        sResources->grassAnimDisabled = TRUE;
        TeachyTvSetSpriteCoordsAndSwitchFrame(data[1], 0, 0, 0);
        FillWindowPixelBuffer(0, PIXEL_FILL(0xC));
        CopyWindowToVram(0, COPYWIN_GFX);
        TeachyTvClearBg1EndGraphicText();
        data[2] = 0;
        data[3] = 0;
        gTasks[taskId].func = TTVcmd_End;
    }
    else
    {
        if ((u16)data[3] >= ARRAY_COUNT(sBattleScript))
            data[3] = ARRAY_COUNT(sBattleScript) - 1;
        sBattleScript[data[3]](taskId);
    }
}

static void TTVcmd_TextPrinterSwitchStringByOptionChosen(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    static const u8 *const texts[] =
    {
        [TTVSCR_BATTLE]   = gKantoTeachyTvText_BattleScript1,
        [TTVSCR_STATUS]   = gKantoTeachyTvText_StatusScript1,
        [TTVSCR_MATCHUPS] = gKantoTeachyTvText_MatchupsScript1,
        [TTVSCR_CATCHING] = gKantoTeachyTvText_CatchingScript1,
    };

    TeachyTvInitTextPrinter(texts[sStaticResources.whichScript % ARRAY_COUNT(texts)]);
    data[3]++;
}

static void TTVcmd_TextPrinterSwitchStringByOptionChosen2(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    static const u8 *const texts[] =
    {
        [TTVSCR_BATTLE]   = gKantoTeachyTvText_BattleScript2,
        [TTVSCR_STATUS]   = gKantoTeachyTvText_StatusScript2,
        [TTVSCR_MATCHUPS] = gKantoTeachyTvText_MatchupsScript2,
        [TTVSCR_CATCHING] = gKantoTeachyTvText_CatchingScript2,
    };

    TeachyTvInitTextPrinter(texts[sStaticResources.whichScript % ARRAY_COUNT(texts)]);
    data[3]++;
}

static const u16 sBg1EndGraphic[] =
{
    0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8,
    0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8,
};

static const struct Subsprite sSubspriteArray[] =
{
    {
        .x = -8,
        .y = -8,
        .shape = SPRITE_SHAPE(16x8),
        .size = SPRITE_SIZE(16x8),
        .tileOffset = 0,
        .priority = 3,
    },
    {
        .x = -8,
        .y = 0,
        .shape = SPRITE_SHAPE(16x8),
        .size = SPRITE_SIZE(16x8),
        .tileOffset = 2,
        .priority = 2,
    },
};

static const struct SubspriteTable sSubspriteTableArray[] =
{
    {
        .subspriteCount = 0,
        .subsprites = NULL,
    },
    {
        .subspriteCount = ARRAY_COUNT(sSubspriteArray),
        .subsprites = sSubspriteArray,
    },
};

// where the screen's grass is: 16 columns, 18 rows of the Route 1 view
static const u8 sGrassAnimArray[] =
{
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0,
};

static void TTVcmd_EraseTextWindowIfKeyPressed(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (JOY_NEW(A_BUTTON | B_BUTTON))
    {
        FillWindowPixelBuffer(0, PIXEL_FILL(0xC));
        CopyWindowToVram(0, COPYWIN_GFX);
        data[3]++;
    }
}

static void TTVcmd_StartAnimNpcWalkIntoGrass(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if ((u16)data[1] < MAX_SPRITES)
        StartSpriteAnim(&gSprites[data[1]], 5);
    data[2] = 0;
    data[4] = 0;
    data[5] = 1;
    data[3]++;
}

static void TTVcmd_DudeMoveUp(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    ChangeBgY(3, 0x100, BG_COORD_SUB);
    if (!(++data[2] & 0xF))
    {
        sResources->grassAnimCounterHi--;
        TeachyTvGrassAnimationMain(taskId, obj->x2, obj->y2, 0, FALSE);
    }
    if (data[2] == 48)
    {
        data[2] = 0;
        data[4] = -1;
        data[5] = 0;
        if ((u16)data[1] < MAX_SPRITES)
            StartSpriteAnim(obj, 7);
        data[3]++;
    }
}

static void TTVcmd_DudeMoveRight(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    ChangeBgX(3, 0x100, BG_COORD_ADD);
    if (!(++data[2] & 0xF))
        sResources->grassAnimCounterLo++;
    if (!((data[2] + 8) & 0xF))
        TeachyTvGrassAnimationMain(taskId, obj->x2 + 8, obj->y2, 0, FALSE);
    if (data[2] == 48)
    {
        data[2] = 0;
        data[4] = 0;
        data[5] = 0;
        if ((u16)data[1] < MAX_SPRITES)
            StartSpriteAnim(obj, 3);
        data[3]++;
    }
}

static void TTVcmd_DudeTurnLeft(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    if ((u16)data[1] < MAX_SPRITES)
        StartSpriteAnim(obj, 6);
    data[3]++;
    data[4] = 0;
    data[5] = 0;
    TeachyTvGrassAnimationMain(taskId, obj->x2, obj->y2, 0, FALSE);
}

static void TTVcmd_DudeMoveLeft(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    if (!(obj->x2 & 0xF))
        TeachyTvGrassAnimationMain(taskId, obj->x2 - 8, obj->y2, 0, FALSE);
    if (obj->x2 <= 8)
        data[3]++;
    else
        obj->x2--;
}

static void TTVcmd_RenderAndRemoveBg1EndGraphic(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!data[2])
    {
        CopyToBgTilemapBufferRect_ChangePalette(1, sBg1EndGraphic, 20, 10, 8, 2, 0x11);
        ScheduleBgCopyTilemapToVram(1);
    }
    if (++data[2] > 126)
    {
        TeachyTvClearBg1EndGraphicText();
        data[2] = 0;
        data[3]++;
    }
}

static void TeachyTvClearBg1EndGraphicText(void)
{
    FillBgTilemapBufferRect_Palette0(1, 0, 20, 10, 8, 2);
    ScheduleBgCopyTilemapToVram(1);
}

static void TTVcmd_End(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (data[2] == 0)
        PlayNewMapMusic(MUS_RG_TEACHY_TV_MENU);
    TeachyTvBg2AnimController();
    if (++data[2] > 63)
    {
        data[2] = 0;
        data[3] = 0;
        data[0] = TeachyTvSetupWindow();
        gTasks[taskId].func = TeachyTvOptionListController;
        PutWindowTilemap(0);
        TeachyTvSetWindowRegs();
        ScheduleBgCopyTilemapToVram(0);
        ChangeBgX(3, 0, BG_COORD_SET);
        ChangeBgY(3, 0, BG_COORD_SET);
        ChangeBgX(3, 0x1000, BG_COORD_SUB);
        ChangeBgY(3, 0x2800, BG_COORD_ADD);
        sResources->grassAnimCounterLo = 0;
        sResources->grassAnimCounterHi = 3;
        sResources->grassAnimDisabled = FALSE;
    }
}

static void TTVcmd_TaskBattleOrFadeByOptionChosen(u8 taskId)
{
    TeachyTvPrepBattle(taskId); // the four programs of the list all have a battle (TMs / register: see the top of the file)
}

static void TeachyTvPostBattleFadeControl(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!gPaletteFade.active)
    {
        data[3] = sWhereToReturnToFromBattle[sStaticResources.whichScript % ARRAY_COUNT(sWhereToReturnToFromBattle)];
        gTasks[taskId].func = TeachyTvRenderMsgAndSwitchClusterFuncs;
    }
}

static void TeachyTvGrassAnimationMain(u8 taskId, s16 x, s16 y, u8 subpriority, bool8 mode)
{
    struct Sprite *obj;
    u8 spriteId;

    if (sResources->grassAnimDisabled != TRUE && TeachyTvGrassAnimationCheckIfNeedsToGenerateGrassObj(x - 16, y))
    {
        spriteId = CreateSprite(gFieldEffectObjectTemplatePointers[FLDEFFOBJ_TALL_GRASS], 0, 0, subpriority);
        if (spriteId == MAX_SPRITES)
            return;
        obj = &gSprites[spriteId];
        obj->x2 = x;
        obj->y2 = y + 8;
        obj->callback = TeachyTvGrassAnimationObjCallback;
        obj->data[0] = taskId;
        if (mode == TRUE)
        {
            SeekSpriteAnim(obj, 4);
            obj->oam.priority = 2;
        }
        else
        {
            SetSubspriteTables(obj, sSubspriteTableArray);
            obj->subspriteTableNum = 0;
            obj->subspriteMode = SUBSPRITES_IGNORE_PRIORITY;
        }
    }
}

static void TeachyTvGrassAnimationObjCallback(struct Sprite *sprite)
{
    s16 diff1, diff2;
    s16 *data = gTasks[sprite->data[0]].data;
    struct Sprite *obj = TeachyTvGetHostSprite(data);

    if (sResources == NULL || sResources->grassAnimDisabled == TRUE)
    {
        DestroySprite(sprite);
    }
    else
    {
        if (sprite->animCmdIndex == 0)
            sprite->subspriteTableNum = 1;
        else
            sprite->subspriteTableNum = 0;
        sprite->x2 += data[4];
        sprite->y2 += data[5];
        if (sprite->animEnded)
        {
            sprite->subpriority = 0;
            diff1 = sprite->x2 - obj->x2;
            diff2 = sprite->y2 - obj->y2;
            if (diff1 <= -16 || diff1 >= 16 || diff2 <= -16 || diff2 >= 24)
                DestroySprite(sprite);
        }
    }
}

static u8 TeachyTvGrassAnimationCheckIfNeedsToGenerateGrassObj(s16 x, s16 y)
{
    s32 high, low;

    if (x < 0 || y < 0)
        return 0;
    high = ((y >> 4) + sResources->grassAnimCounterHi) << 4;
    low = (x >> 4) + sResources->grassAnimCounterLo;
    if (low < 0 || low >= 16 || high < 0 || high + low >= (s32)ARRAY_COUNT(sGrassAnimArray))
        return 0;
    return sGrassAnimArray[high + low];
}

// pokefirered's TeachyTvPrepBattle: the POKé DUDE's party in place of the player's (src/battle_pokedude.c keeps the
// player's own and gives it back), the battle music, the transition, then the battle
static void TeachyTvPrepBattle(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    TeachyTvFree();
    gSpecialVar_0x8004 = sStaticResources.whichScript;
    gMain.savedCallback = TeachyTvRestorePlayerPartyCallback;
    Pokedude_PrepareBattle(sStaticResources.whichScript);
    PlayMapChosenOrBattleBGM(0);
    if (sStaticResources.whichScript == TTVSCR_BATTLE)
        data[6] = B_TRANSITION_WHITE_BARS_FADE;
    else
        data[6] = B_TRANSITION_SLICE;
    data[7] = 0;
    gTasks[taskId].func = TeachyTvPreBattleAnimAndSetBattleCallback;
}

static void TeachyTvPreBattleAnimAndSetBattleCallback(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    switch (data[7])
    {
    case 0:
        BattleTransition_Start(data[6]); // pokefirered's ..._StartOnField would run the overworld's callback over the TV screen
        data[7]++;
        break;
    case 1:
        if (IsBattleTransitionDone())
        {
            SetMainCallback2(CB2_InitBattle);
            DestroyTask(taskId);
        }
        break;
    }
}

// the battle's end (or B in it): the player's party back, then the program goes on (or the list comes back after B)
static void TeachyTvRestorePlayerPartyCallback(void)
{
    Pokedude_EndBattle();
    if (gBattleOutcome == B_OUTCOME_DREW)
        SetTeachyTvControllerModeToResume();
    else
        PlayNewMapMusic(MUS_RG_FOLLOW_ME);
    CB2_ReturnToTeachyTV();
}

// pokefirered's TeachyTvLoadBg3Map and helpers: the screen's background is Route 1 (the view of the grass the POKé DUDE
// walks through), drawn from Kanto's imported layout (LAYOUT_KANTO_ROUTE1) and its tilesets into BG 3
static void TeachyTvLoadMapTilesetToBuffer(const struct Tileset *ts, u8 *dstBuffer, u16 size)
{
    if (ts)
    {
        if (!ts->isCompressed)
            CpuFastCopy(ts->tiles, dstBuffer, TILE_SIZE_4BPP * size);
        else
            LZDecompressWram(ts->tiles, dstBuffer);
    }
}

static u16 TeachyTvComputePalIndexArrayEntryByMetaTile(u8 *palIndexArrayBuf, u16 metaTile)
{
    u16 i = 0;
    s32 firstEntry, temp;
    u32 pal = metaTile >> 12;

    firstEntry = *palIndexArrayBuf;
    if (firstEntry != (s32)pal)
    {
        if (firstEntry == 0xFF)
        {
            *palIndexArrayBuf = pal;
        }
        else
        {
            while (++i < 16)
            {
                temp = palIndexArrayBuf[i];
                if (temp == (s32)pal)
                    break;
                if (temp == 0xFF)
                {
                    palIndexArrayBuf[i] = pal;
                    break;
                }
            }
        }
    }
    return 0xF - i;
}

static void TeachyTvPushBackNewMapPalIndexArrayEntry(const struct MapLayout *mStruct, u16 *buf1, u8 *palIndexArray, u16 mapEntry, u16 offset)
{
    const u16 *metaTileEntryAddr;

    if (mapEntry < NUM_METATILES_IN_PRIMARY)
        metaTileEntryAddr = &mStruct->primaryTileset->metatiles[8 * mapEntry];
    else
        metaTileEntryAddr = &mStruct->secondaryTileset->metatiles[8 * (mapEntry - NUM_METATILES_IN_PRIMARY)];
    buf1[0] = (TeachyTvComputePalIndexArrayEntryByMetaTile(palIndexArray, metaTileEntryAddr[0]) << 12) + 4 * offset;
    buf1[1] = (TeachyTvComputePalIndexArrayEntryByMetaTile(palIndexArray, metaTileEntryAddr[1]) << 12) + 4 * offset + 1;
    buf1[32] = (TeachyTvComputePalIndexArrayEntryByMetaTile(palIndexArray, metaTileEntryAddr[2]) << 12) + 4 * offset + 2;
    buf1[33] = (TeachyTvComputePalIndexArrayEntryByMetaTile(palIndexArray, metaTileEntryAddr[3]) << 12) + 4 * offset + 3;
}

static void TeachyTvComputeSingleMapTileBlockFromTilesetAndMetaTiles(u8 *blockBuf, const u8 *tile, u8 flip)
{
    u8 buffer[TILE_SIZE_4BPP];
    u8 src[TILE_SIZE_4BPP];
    u8 i, j;

    memcpy(buffer, tile, TILE_SIZE_4BPP);
    if (flip & 1) // horizontal flip
    {
        for (i = 0; i < 8; i++)
        {
            for (j = 0; j < 4; j++)
            {
                u8 value = buffer[(i << 2) + (3 - j)];

                src[(i << 2) + j] = ((value & 0xF) << 4) + ((value & 0xF0) >> 4);
            }
        }
        memcpy(buffer, src, TILE_SIZE_4BPP);
    }
    if (flip & 2) // vertical flip
    {
        for (i = 0; i < 8; i++)
            memcpy(&src[4 * i], &buffer[4 * (7 - i)], 4);
        memcpy(buffer, src, TILE_SIZE_4BPP);
    }
    for (i = 0; i < TILE_SIZE_4BPP; i++)
    {
        if (buffer[i] & 0xF0)
            blockBuf[i] = (blockBuf[i] & 0xF) + (buffer[i] & 0xF0);
        if (buffer[i] & 0xF)
            blockBuf[i] = (blockBuf[i] & 0xF0) + (buffer[i] & 0xF);
    }
}

// a metatile's two layers flattened into its four tiles
static void TeachyTvComputeMapTilesFromTilesetAndMetaTiles(const u16 *metaTilesArray, u8 *blockBuf, const u8 *tileset)
{
    u32 k;

    for (k = 0; k < 4; k++)
    {
        TeachyTvComputeSingleMapTileBlockFromTilesetAndMetaTiles(blockBuf + TILE_SIZE_4BPP * k, &tileset[TILE_SIZE_4BPP * (metaTilesArray[k] & 0x3FF)], (metaTilesArray[k] >> 10) & 3);
        TeachyTvComputeSingleMapTileBlockFromTilesetAndMetaTiles(blockBuf + TILE_SIZE_4BPP * k, &tileset[TILE_SIZE_4BPP * (metaTilesArray[k + 4] & 0x3FF)], (metaTilesArray[k + 4] >> 10) & 3);
    }
}

static void TeachyTvLoadMapPalette(const struct MapLayout *mStruct, const u8 *palIndexArray)
{
    u8 i;
    const u16 *pal;

    for (i = 0; i < 16; i++)
    {
        if (palIndexArray[i] == 0xFF)
            break;
        if (palIndexArray[i] >= NUM_PALS_IN_PRIMARY)
            pal = mStruct->secondaryTileset->palettes[palIndexArray[i]];
        else
            pal = mStruct->primaryTileset->palettes[palIndexArray[i]];
        LoadPalette(pal, BG_PLTT_ID(15 - i), PLTT_SIZE_4BPP);
    }
}

static void TeachyTvLoadBg3Map(u16 *buffer)
{
    u16 *bgTilesBuffer;
    u8 *mapTilesRowBuffer;
    u16 i, j, k;
    u16 currentBlockIdx;
    u8 *tilesetsBuffer;
    u8 *palIndicesBuffer;
    u16 numMapTilesRows = 0;
    const struct MapLayout *layout = gMapLayouts[LAYOUT_KANTO_ROUTE1 - 1];
    u16 *blockIndicesBuffer;

    if (layout == NULL || layout->primaryTileset == NULL || layout->secondaryTileset == NULL || layout->width < 24 || layout->height < 15)
        return;
    blockIndicesBuffer = AllocZeroed(0x800);
    tilesetsBuffer = AllocZeroed(NUM_TILES_TOTAL * TILE_SIZE_4BPP);
    palIndicesBuffer = Alloc(16);
    memset(palIndicesBuffer, 0xFF, 16);

    TeachyTvLoadMapTilesetToBuffer(layout->primaryTileset, tilesetsBuffer, NUM_TILES_IN_PRIMARY);
    TeachyTvLoadMapTilesetToBuffer(layout->secondaryTileset, tilesetsBuffer + NUM_TILES_IN_PRIMARY * TILE_SIZE_4BPP, NUM_TILES_TOTAL - NUM_TILES_IN_PRIMARY);

    for (i = 0; i < 9; i++)
    {
        for (j = 0; j < 16; j++)
        {
            currentBlockIdx = layout->map[8 + (i + 6) * layout->width + j] & MAPGRID_METATILE_ID_MASK;
            for (k = 0; k < (i << 4) + j; k++)
            {
                if (blockIndicesBuffer[k] == 0)
                    break;
                if (blockIndicesBuffer[k] == currentBlockIdx)
                    break;
            }
            if (blockIndicesBuffer[k] == 0)
            {
                blockIndicesBuffer[k] = currentBlockIdx;
                numMapTilesRows++;
            }
            TeachyTvPushBackNewMapPalIndexArrayEntry(layout, &buffer[64 * i + 2 * j], palIndicesBuffer, currentBlockIdx, k);
        }
    }

    bgTilesBuffer = AllocZeroed(numMapTilesRows * 0x80 + 0x80);
    mapTilesRowBuffer = Alloc(0x80);
    for (i = 0; i < numMapTilesRows; i++)
    {
        memset(mapTilesRowBuffer, 0, 0x80);
        if (blockIndicesBuffer[i] < NUM_METATILES_IN_PRIMARY)
            TeachyTvComputeMapTilesFromTilesetAndMetaTiles(layout->primaryTileset->metatiles + blockIndicesBuffer[i] * 8, mapTilesRowBuffer, tilesetsBuffer);
        else
            TeachyTvComputeMapTilesFromTilesetAndMetaTiles(layout->secondaryTileset->metatiles + (blockIndicesBuffer[i] - NUM_METATILES_IN_PRIMARY) * 8, mapTilesRowBuffer, tilesetsBuffer);
        memcpy(bgTilesBuffer + i * 0x40, mapTilesRowBuffer, 0x80);
    }

    LoadBgTiles(3, bgTilesBuffer, numMapTilesRows * 0x80, 0);
    TeachyTvLoadMapPalette(layout, palIndicesBuffer);

    Free(mapTilesRowBuffer);
    Free(bgTilesBuffer);
    Free(palIndicesBuffer);
    Free(tilesetsBuffer);
    Free(blockIndicesBuffer);
}
