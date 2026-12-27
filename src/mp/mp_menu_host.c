// Pokemon Spectrum multiplayer: Host Game screen (PS-022, hosting options PS-120, SK-UI).
//
// CB2_MpStartHosting() first shows the hosting options (PS-120), remembered in the PC config
// (pokemon-spectrum.ini [multiplayer], Platform_GetHostOptions / Platform_SaveHostOptions):
//
//   Host Game options:
//   PORT      27500                   Up/Down picks a row, Left/Right changes it, L/R moves the
//   ADAPTER   All adapters            port by 100, digits typed on the keyboard set the port,
//   HOST THE GAME                     SELECT resets both, A / START hosts, B goes back.
//
// The adapter row cycles through "All adapters" (the old behaviour, the default), this PC's
// IPv4 addresses (Platform_GetLanAddresses) and 127.0.0.1 (this PC only). A saved address that
// is no longer this PC's shows as All adapters. Then MP_HostOn(port, address) and one of:
//
//   Hosting on port 27500 (UDP).          | Couldn't open port 27500.
//   Friends can join at:                  | Is another game already hosting
//   192.168.1.20  10.0.0.5                | on this PC?
//   Online play needs port forwarding.    |
//   [A START THE GAME / B STOP HOSTING]   | [A B BACK]
//
// The addresses shown are the ones the host can be reached at: the chosen adapter only, or
// every adapter's (up to four) for All adapters. Success saves the options. A continues the save
// with the session live (the same exit as the main menu's CONTINUE); B stops hosting (MP_Leave)
// and goes back to the options. Failure: A or B acknowledges the error (MP_Leave) and goes back
// to the options. B on the options goes back to the Host/Join sub-menu.

#include <string.h>
#include "global.h"
#include "main.h"
#include "main_menu.h"
#include "menu.h"
#include "overworld.h"
#include "palette.h"
#include "platform.h"
#include "sound.h"
#include "string_util.h"
#include "strings.h"
#include "task.h"
#include "text.h"
#include "window.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "mp/mp.h"
#include "mp_menu.h"

enum
{
    WIN_INFO,
    WIN_HELP,
};

// Tiles 1..0x1A4; frames at 0x200 / 0x214.
static const struct WindowTemplate sWindowTemplates[] =
{
    [WIN_INFO] = {
        .bg = 0,
        .tilemapLeft = 2,
        .tilemapTop = 2,
        .width = 26,
        .height = 11,
        .paletteNum = 15,
        .baseBlock = 1
    },
    [WIN_HELP] = {
        .bg = 0,
        .tilemapLeft = 2,
        .tilemapTop = 15,
        .width = 27,
        .height = 4,
        .paletteNum = 15,
        .baseBlock = 0x11F
    },
    DUMMY_WIN_TEMPLATE
};

#define DLG_FRAME_TILE      0x200
#define DLG_FRAME_PALETTE   15
#define STD_FRAME_TILE      0x214
#define STD_FRAME_PALETTE   14

#define tState      data[0]
#define tExitAction data[1]

enum
{
    STATE_WAIT_FADE_IN,
    STATE_OPTIONS,      // PS-120: port / adapter
    STATE_HOSTING,      // MP_HostOn succeeded: the reachable addresses
    STATE_FAILED,       // MP_HostOn failed: why
    STATE_EXIT,
};

enum
{
    EXIT_CONTINUE,
    EXIT_BACK,
};

enum
{
    ROW_PORT,
    ROW_ADAPTER,
    ROW_HOST,
    ROW_COUNT,
};

// The info window has room for two lines of addresses: four dotted quads.
#define HOST_SCREEN_MAX_ADDRESSES   4
#define ADAPTER_COUNT_MAX           (1 + PLATFORM_LAN_ADDRESSES_MAX + 1) // All, the LAN, 127.0.0.1
#define ADAPTER_LOOPBACK            "127.0.0.1"
#define PORT_BIG_STEP               100

// Options geometry inside WIN_INFO (208 x 88 px).
#define OPTIONS_LABEL_X     8
#define OPTIONS_VALUE_X     72
#define OPTIONS_ROW_Y(row)  (20 + (row) * 18)

static const u8 sTextColor_Normal[]   = {TEXT_COLOR_WHITE, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY};
static const u8 sTextColor_Selected[] = {TEXT_COLOR_WHITE, TEXT_COLOR_RED, TEXT_COLOR_LIGHT_RED};

struct MpHostOptions
{
    u32 portValue;      // what the PORT row shows; a valid port except while typing
    u8 typedDigits;     // keyboard: digits typed into portValue (0 = the next digit starts afresh)
    u8 row;
    u8 adapter;         // index into adapters
    u8 adapterCount;
    char adapters[ADAPTER_COUNT_MAX][MP_HOST_ADDRESS_SIZE]; // [0] = "" (all adapters)
};

static EWRAM_DATA struct MpHostOptions sHost = {0};

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------

// Fills the adapter list: All, this PC's addresses, 127.0.0.1.
static void LoadAdapters(void)
{
    char ascii[PLATFORM_LAN_ADDRESSES_MAX * 16 + 4];
    u32 count = Platform_GetLanAddresses(ascii, sizeof(ascii), PLATFORM_LAN_ADDRESSES_MAX);
    const char *c = ascii;
    u32 i;

    memset(sHost.adapters, 0, sizeof(sHost.adapters));
    sHost.adapterCount = 1;
    for (i = 0; i < count && *c != '\0'; i++)
    {
        char word[MP_HOST_ADDRESS_SIZE];
        u32 len = 0;

        while (*c == ' ')
            c++;
        while (*c != ' ' && *c != '\0')
        {
            if (len < sizeof(word) - 1)
                word[len++] = *c;
            c++;
        }
        word[len] = '\0';
        // The same rules as the config file: a strict dotted quad, never "All".
        if (sHost.adapterCount < ADAPTER_COUNT_MAX - 1
         && MP_ParseHostAddress(word, sHost.adapters[sHost.adapterCount], MP_HOST_ADDRESS_SIZE)
         && sHost.adapters[sHost.adapterCount][0] != '\0')
            sHost.adapterCount++;
    }
    memcpy(sHost.adapters[sHost.adapterCount++], ADAPTER_LOOPBACK, sizeof(ADAPTER_LOOPBACK));
}

static void LoadOptions(void)
{
    char saved[MP_HOST_ADDRESS_SIZE];
    u16 port = MP_DEFAULT_PORT;
    u32 i;

    LoadAdapters();
    Platform_GetHostOptions(&port, saved, sizeof(saved));
    sHost.portValue = MP_StepHostPort(port, 0);
    sHost.typedDigits = 0;
    sHost.row = ROW_HOST;
    sHost.adapter = 0;
    for (i = 1; i < sHost.adapterCount && saved[0] != '\0'; i++)
    {
        if (strcmp(saved, sHost.adapters[i]) == 0)
        {
            sHost.adapter = i;
            break;
        }
    }
    if (saved[0] != '\0' && sHost.adapter == 0)
        DBGPRINTF("[MP] Host Game: the saved adapter %s is not this PC's any more; using all adapters\n", saved);
}

// Typing is over (row left, or hosting): the port back into range.
static void FinishPort(void)
{
    if (sHost.portValue > MP_HOST_PORT_MAX)
        sHost.portValue = MP_HOST_PORT_MAX;
    sHost.portValue = MP_StepHostPort((u16)sHost.portValue, 0);
    sHost.typedDigits = 0;
}

// The adapter's text: "All adapters", "192.168.1.20" or "127.0.0.1 (this PC only)".
static void BufferAdapterText(u8 *dest, u32 destSize, u8 adapter)
{
    if (adapter == 0 || adapter >= sHost.adapterCount)
    {
        StringCopy(dest, gText_MpHostAllAdapters);
        return;
    }
    MpMenu_AsciiToGameString(dest, sHost.adapters[adapter], destSize);
    if (strcmp(sHost.adapters[adapter], ADAPTER_LOOPBACK) == 0)
        StringAppend(dest, gText_MpHostThisPcOnly);
}

static void PrintRow(u8 row, const u8 *label, const u8 *value)
{
    const u8 *color = (row == sHost.row) ? sTextColor_Selected : sTextColor_Normal;

    AddTextPrinterParameterized3(WIN_INFO, FONT_NORMAL, OPTIONS_LABEL_X, OPTIONS_ROW_Y(row), color, TEXT_SKIP_DRAW, label);
    if (value != NULL)
        AddTextPrinterParameterized3(WIN_INFO, FONT_NORMAL, OPTIONS_VALUE_X, OPTIONS_ROW_Y(row), color, TEXT_SKIP_DRAW, value);
}

static void PrintOptions(void)
{
    u8 value[64];

    FillWindowPixelBuffer(WIN_INFO, PIXEL_FILL(TEXT_COLOR_WHITE));
    AddTextPrinterParameterized3(WIN_INFO, FONT_NORMAL, 0, 1, sTextColor_Normal, TEXT_SKIP_DRAW, gText_MpHostOptionsTitle);
    ConvertIntToDecimalStringN(value, sHost.portValue, STR_CONV_MODE_LEFT_ALIGN, 5);
    PrintRow(ROW_PORT, gText_MpHostPort, value);
    BufferAdapterText(value, sizeof(value), sHost.adapter);
    PrintRow(ROW_ADAPTER, gText_MpHostAdapter, value);
    PrintRow(ROW_HOST, gText_MpHostStart, NULL);
    CopyWindowToVram(WIN_INFO, COPYWIN_GFX);
}

static void ShowHelpText(const u8 *text)
{
    FillWindowPixelBuffer(WIN_HELP, PIXEL_FILL(TEXT_COLOR_WHITE));
    AddTextPrinterParameterized(WIN_HELP, FONT_NORMAL, text, 0, 1, TEXT_SKIP_DRAW, NULL);
    CopyWindowToVram(WIN_HELP, COPYWIN_GFX);
}

static void ShowOptions(void)
{
    PrintOptions();
    ShowHelpText(gText_MpHostOptionsHelp);
    Platform_StartTextInput();
}

// Keyboard digits set the port (PC). TRUE if anything changed.
static bool8 HandleTyping(void)
{
    char text[PLATFORM_TEXT_INPUT_QUEUE_SIZE];
    u32 count = Platform_ReadTextInput(text, sizeof(text));
    bool8 changed = FALSE;
    u32 i;

    for (i = 0; i < count; i++)
    {
        if (text[i] == PLATFORM_TEXT_BACKSPACE)
        {
            u32 v;

            sHost.portValue /= 10;
            sHost.typedDigits = 0;
            for (v = sHost.portValue; v != 0; v /= 10)
                sHost.typedDigits++;
            sHost.row = ROW_PORT;
            changed = TRUE;
        }
        else if (text[i] >= '0' && text[i] <= '9')
        {
            if (sHost.row != ROW_PORT)
            {
                sHost.row = ROW_PORT;
                sHost.typedDigits = 0;
            }
            if (MP_TypeHostPortDigit(&sHost.portValue, &sHost.typedDigits, text[i]))
                changed = TRUE;
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Hosting
// ---------------------------------------------------------------------------

// The address(es) friends can reach us at, two per line, as game text.
static void BufferReachableAddresses(u8 *dest, u32 destSize)
{
    char ascii[PLATFORM_LAN_ADDRESSES_MAX * 16 + 4];
    char spaced[HOST_SCREEN_MAX_ADDRESSES * 18 + 4];
    u32 count, i, j = 0, words = 0;

    if (sHost.adapter != 0 && sHost.adapter < sHost.adapterCount)
    {
        BufferAdapterText(dest, destSize, sHost.adapter);
        return;
    }
    count = Platform_GetLanAddresses(ascii, sizeof(ascii), HOST_SCREEN_MAX_ADDRESSES);
    if (count == 0)
    {
        StringCopy(dest, gText_MpNoLanAddress);
        return;
    }
    // "a b c d" -> "a  b\nc  d" (two spaces read better in the proportional font)
    for (i = 0; ascii[i] != '\0' && j < sizeof(spaced) - 3; i++)
    {
        if (ascii[i] == ' ')
        {
            words++;
            if (words % 2 == 0)
            {
                spaced[j++] = '\n';
                continue;
            }
            spaced[j++] = ' ';
        }
        spaced[j++] = ascii[i];
    }
    spaced[j] = '\0';
    MpMenu_AsciiToGameString(dest, spaced, destSize);
}

static void ShowResult(bool8 hosting)
{
    ConvertIntToDecimalStringN(gStringVar1, sHost.portValue, STR_CONV_MODE_LEFT_ALIGN, 5);
    if (hosting)
    {
        BufferReachableAddresses(gStringVar2, sizeof(gStringVar2));
        StringExpandPlaceholders(gStringVar4, gText_MpHostInfo);
    }
    else if (sHost.adapter != 0)
    {
        BufferAdapterText(gStringVar2, sizeof(gStringVar2), sHost.adapter);
        StringExpandPlaceholders(gStringVar4, gText_MpHostFailedAdapter);
    }
    else
    {
        StringExpandPlaceholders(gStringVar4, gText_MpHostFailed);
    }
    FillWindowPixelBuffer(WIN_INFO, PIXEL_FILL(TEXT_COLOR_WHITE));
    AddTextPrinterParameterized(WIN_INFO, FONT_NORMAL, gStringVar4, 0, 1, TEXT_SKIP_DRAW, NULL);
    CopyWindowToVram(WIN_INFO, COPYWIN_GFX);
    ShowHelpText(hosting ? gText_MpHostInfoHelp : gText_MpHostFailedHelp);
}

static void StartHosting(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    const char *address;
    bool8 hosting;

    Platform_StopTextInput();
    FinishPort();
    address = (sHost.adapter != 0 && sHost.adapter < sHost.adapterCount) ? sHost.adapters[sHost.adapter] : NULL;
    if (MP_GetState() != MP_STATE_OFFLINE)
        MP_Leave();
    hosting = MP_HostOn((u16)sHost.portValue, address);
    if (hosting)
    {
        PlaySE(SE_SELECT);
        Platform_SaveHostOptions((u16)sHost.portValue, address != NULL ? address : "");
        tState = STATE_HOSTING;
    }
    else
    {
        PlaySE(SE_BOO);
        DBGPRINTF("[MP] Host Game: could not host on %s:%u (%s)\n", address != NULL ? address : "0.0.0.0",
                  (unsigned int)sHost.portValue, MP_GetReasonName(MP_GetErrorReason()));
        tState = STATE_FAILED;
    }
    ShowResult(hosting);
}

static void BackToOptions(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    MP_Leave(); // stop hosting, or acknowledge the failure (ERROR -> OFFLINE)
    PlaySE(SE_SELECT);
    ShowOptions();
    tState = STATE_OPTIONS;
}

static void StartExit(u8 taskId, u8 action)
{
    s16 *data = gTasks[taskId].data;

    Platform_StopTextInput();
    PlaySE(SE_SELECT);
    BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
    tExitAction = action;
    tState = STATE_EXIT;
}

static void HandleOptionsInput(u8 taskId)
{
    bool8 changed = HandleTyping();
    u8 oldRow = sHost.row;

    if (JOY_NEW(A_BUTTON) || JOY_NEW(START_BUTTON))
    {
        StartHosting(taskId);
        return;
    }
    if (JOY_NEW(B_BUTTON))
    {
        StartExit(taskId, EXIT_BACK);
        return;
    }
    if (JOY_REPEAT(DPAD_UP))
    {
        sHost.row = (sHost.row == 0) ? ROW_COUNT - 1 : sHost.row - 1;
    }
    else if (JOY_REPEAT(DPAD_DOWN))
    {
        sHost.row = (sHost.row + 1) % ROW_COUNT;
    }
    else if (JOY_REPEAT(DPAD_LEFT) || JOY_REPEAT(DPAD_RIGHT))
    {
        s32 dir = JOY_REPEAT(DPAD_LEFT) ? -1 : 1;

        if (sHost.row == ROW_PORT)
        {
            FinishPort();
            sHost.portValue = MP_StepHostPort((u16)sHost.portValue, dir);
            changed = TRUE;
        }
        else if (sHost.row == ROW_ADAPTER && sHost.adapterCount > 1)
        {
            sHost.adapter = (u8)((sHost.adapter + sHost.adapterCount + dir) % sHost.adapterCount);
            changed = TRUE;
        }
    }
    else if (JOY_REPEAT(L_BUTTON) || JOY_REPEAT(R_BUTTON))
    {
        FinishPort();
        sHost.portValue = MP_StepHostPort((u16)sHost.portValue, JOY_REPEAT(L_BUTTON) ? -PORT_BIG_STEP : PORT_BIG_STEP);
        sHost.row = ROW_PORT;
        changed = TRUE;
    }
    else if (JOY_NEW(SELECT_BUTTON))
    {
        sHost.portValue = MP_DEFAULT_PORT;
        sHost.typedDigits = 0;
        sHost.adapter = 0;
        changed = TRUE;
    }

    if (sHost.row != oldRow)
    {
        if (oldRow == ROW_PORT)
            FinishPort();
        changed = TRUE;
    }
    if (changed)
    {
        PlaySE(SE_SELECT);
        PrintOptions();
    }
}

static void Task_MpHostScreen(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    switch (tState)
    {
    case STATE_WAIT_FADE_IN:
        if (!gPaletteFade.active)
        {
            Platform_StartTextInput();
            tState = STATE_OPTIONS;
        }
        break;
    case STATE_OPTIONS:
        HandleOptionsInput(taskId);
        break;
    case STATE_HOSTING:
        if (JOY_NEW(A_BUTTON))
            StartExit(taskId, EXIT_CONTINUE);
        else if (JOY_NEW(B_BUTTON))
            BackToOptions(taskId);
        break;
    case STATE_FAILED:
        if (JOY_NEW(A_BUTTON) || JOY_NEW(B_BUTTON))
            BackToOptions(taskId);
        break;
    case STATE_EXIT:
        if (!gPaletteFade.active)
        {
            if (tExitAction == EXIT_CONTINUE)
            {
                // Same exit as CONTINUE in the main menu. The session stays live.
                gPlttBufferUnfaded[0] = RGB_BLACK;
                gPlttBufferFaded[0] = RGB_BLACK;
                SetMainCallback2(CB2_ContinueSavedGame);
            }
            else
            {
                MP_Leave(); // nothing should be open here; be safe
                SetMainCallback2(CB2_ReinitMainMenuMultiplayerHost);
            }
            DestroyTask(taskId);
            FreeAllWindowBuffers();
        }
        break;
    }
}

void CB2_MpStartHosting(void)
{
    // The menu decides now: a pending --host/--join auto-start must not fire as well
    // when the save continues.
    MP_SetAutoStart(MP_AUTOSTART_NONE, NULL, 0);
    if (MP_GetState() != MP_STATE_OFFLINE)
        MP_Leave();

    LoadOptions();
    MpMenu_InitScreen(sWindowTemplates);
    DrawStdFrameWithCustomTileAndPalette(WIN_INFO, FALSE, STD_FRAME_TILE, STD_FRAME_PALETTE);
    DrawDialogFrameWithCustomTileAndPalette(WIN_HELP, FALSE, DLG_FRAME_TILE, DLG_FRAME_PALETTE);
    PrintOptions();
    ShowHelpText(gText_MpHostOptionsHelp);
    CopyWindowToVram(WIN_INFO, COPYWIN_FULL);
    CopyWindowToVram(WIN_HELP, COPYWIN_FULL);
    ScheduleBgCopyTilemapToVram(0);
    MpMenu_StartScreen(Task_MpHostScreen);
}

#undef tState
#undef tExitAction
