// PS-104: Kanto's new-game intro, ported by hand from pokefirered's src/oak_speech.c (functions keep pokefirered's names
// so the two files read side by side). What is here: the three "In the world which you are about to enter" pages with
// the Pikachu (pokefirered's "Pikachu intro", MUS_RG_NEW_GAME_INTRO / MUS_RG_NEW_GAME_EXIT), then Oak's speech
// (MUS_RG_ROUTE24): Oak's picture, the Nidoran♀ released from and returned to its ball, boy or girl, the player's name
// (FireRed's preset list or the naming screen), the rival's picture and name (FireRed's four presets or the naming
// screen), "your very own POKéMON legend is about to unfold", the shrink into the field, CB2_NewGame.
// What is not: pokefirered's controls guide (the three GBA button pages before the Pikachu intro; PC controls differ,
// nothing replaces them, card PS-104) and its blinking text cursor (this engine has no CreateTextCursorSprite).
// The player is drawn with Emerald's Brendan / May trainer picture (a 64x64 sprite, as in Birch's speech) instead of
// pokefirered's Red / Leaf BG picture, so the intro matches the in-field player sprite; Oak and the rival are
// pokefirered's 64x96 BG2 pictures. Because the player is a sprite, the exit uses Emerald's sprite shrink
// (main_menu.c's Birch speech) where pokefirered scales BG2.
// Text comes from pokefirered's data/text/new_game_intro.inc through tools/kanto_import --events (shared_roots.tsv ->
// data/scripts/kanto_shared.inc, labels gKanto*); the pictures are pokefirered's graphics/oak_speech copied to
// graphics/kanto_oak_speech/ by the same run.
#include "global.h"
#include "kanto_oak_speech.h"
#include "battle.h"              // gMonSpritesGfxPtr: the Nidoran♀ is a battle-style mon sprite (see CreateNidoranFSprite)
#include "battle_gfx_sfx_util.h" // AllocateMonSpritesGfx / FreeMonSpritesGfx
#include "bg.h"
#include "data.h"
#include "decompress.h"
#include "event_data.h"
#include "field_effect.h"
#include "gpu_regs.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "naming_screen.h"
#include "overworld.h"
#include "palette.h"
#include "pokeball.h"
#include "pokemon.h"
#include "random.h"
#include "region.h" // PS-116: the player's look (Red / Leaf)
#include "scanline_effect.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "strings.h"
#include "task.h"
#include "text.h"
#include "text_window.h"
#include "trainer_pokemon_sprites.h"
#include "window.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "constants/trainers.h"

#define INTRO_SPECIES SPECIES_NIDORAN_F

// pokefirered's text (data/text/new_game_intro.inc), imported into data/scripts/kanto_shared.inc
extern const u8 gKantoOtherText_NewName[];
extern const u8 gKantoNameChoice_Red[];
extern const u8 gKantoNameChoice_Fire[];
extern const u8 gKantoNameChoice_Ash[];
extern const u8 gKantoNameChoice_Kene[];
extern const u8 gKantoNameChoice_Geki[];
extern const u8 gKantoNameChoice_Jak[];
extern const u8 gKantoNameChoice_Janne[];
extern const u8 gKantoNameChoice_Jonn[];
extern const u8 gKantoNameChoice_Kamon[];
extern const u8 gKantoNameChoice_Karl[];
extern const u8 gKantoNameChoice_Taylor[];
extern const u8 gKantoNameChoice_Oscar[];
extern const u8 gKantoNameChoice_Hiro[];
extern const u8 gKantoNameChoice_Max[];
extern const u8 gKantoNameChoice_Jon[];
extern const u8 gKantoNameChoice_Ralph[];
extern const u8 gKantoNameChoice_Kay[];
extern const u8 gKantoNameChoice_Tosh[];
extern const u8 gKantoNameChoice_Roak[];
extern const u8 gKantoNameChoice_Omi[];
extern const u8 gKantoNameChoice_Jodi[];
extern const u8 gKantoNameChoice_Amanda[];
extern const u8 gKantoNameChoice_Hillary[];
extern const u8 gKantoNameChoice_Makey[];
extern const u8 gKantoNameChoice_Michi[];
extern const u8 gKantoNameChoice_Paula[];
extern const u8 gKantoNameChoice_June[];
extern const u8 gKantoNameChoice_Cassie[];
extern const u8 gKantoNameChoice_Rey[];
extern const u8 gKantoNameChoice_Seda[];
extern const u8 gKantoNameChoice_Kiko[];
extern const u8 gKantoNameChoice_Mina[];
extern const u8 gKantoNameChoice_Norie[];
extern const u8 gKantoNameChoice_Sai[];
extern const u8 gKantoNameChoice_Momo[];
extern const u8 gKantoNameChoice_Suzi[];
extern const u8 gKantoNameChoice_Green[];
extern const u8 gKantoNameChoice_Gary[];
extern const u8 gKantoNameChoice_Kaz[];
extern const u8 gKantoNameChoice_Toru[];
extern const u8 gKantoPikachuIntro_Text_Page1[];
extern const u8 gKantoPikachuIntro_Text_Page2[];
extern const u8 gKantoPikachuIntro_Text_Page3[];
extern const u8 gKantoOakSpeech_Text_WelcomeToTheWorld[];
extern const u8 gKantoOakSpeech_Text_ThisWorld[];
extern const u8 gKantoOakSpeech_Text_IsInhabitedFarAndWide[];
extern const u8 gKantoOakSpeech_Text_IStudyPokemon[];
extern const u8 gKantoOakSpeech_Text_TellMeALittleAboutYourself[];
extern const u8 gKantoOakSpeech_Text_AskPlayerGender[];
extern const u8 gKantoOakSpeech_Text_YourNameWhatIsIt[];
extern const u8 gKantoOakSpeech_Text_SoYourNameIsPlayer[];
extern const u8 gKantoOakSpeech_Text_WhatWasHisName[];
extern const u8 gKantoOakSpeech_Text_YourRivalsNameWhatWasIt[];
extern const u8 gKantoOakSpeech_Text_ConfirmRivalName[];
extern const u8 gKantoOakSpeech_Text_RememberRivalsName[];
extern const u8 gKantoOakSpeech_Text_LetsGo[];

enum
{
    WIN_TEXTBOX,      // the standard message box, window 0 so that DrawDialogueFrame's tiles belong to it
    NUM_INTRO_WINDOWS,
};

struct OakSpeechResources
{
    u16 hasPlayerBeenNamed; // FALSE while the player is being named, TRUE for the rival
    u16 currentPage;        // Pikachu intro page; reused as the exit animation's timer
    u8 textSpeed;
    u8 playerSpriteId;      // the Brendan / May trainer sprite (SPRITE_NONE when not created)
    u8 platformPalSlot;     // OBJ palette slot of the platform (faded to black at the exit)
    u16 bg1TilemapBuffer[0x400];
    u16 bg2TilemapBuffer[0x400];
};

static EWRAM_DATA struct OakSpeechResources *sOakSpeechResources = NULL;

static void Task_NewGameScene(u8);
static void Task_PikachuIntro_LoadPage1(u8);
static void Task_PikachuIntro_HandleInput(u8);
static void Task_PikachuIntro_Clear(u8);
static void Task_OakSpeech_Init(u8);
static void Task_OakSpeech_WelcomeToTheWorld(u8);
static void Task_OakSpeech_ThisWorld(u8);
static void Task_OakSpeech_ReleaseNidoranFFromPokeBall(u8);
static void Task_OakSpeech_IsInhabitedFarAndWide(u8);
static void Task_OakSpeech_IStudyPokemon(u8);
static void Task_OakSpeech_ReturnNidoranFToPokeBall(u8);
static void Task_OakSpeech_TellMeALittleAboutYourself(u8);
static void Task_OakSpeech_FadeOutOak(u8);
static void Task_OakSpeech_AskPlayerGender(u8);
static void Task_OakSpeech_ShowGenderOptions(u8);
static void Task_OakSpeech_HandleGenderInput(u8);
static void Task_OakSpeech_ClearGenderWindows(u8);
static void Task_OakSpeech_LoadPlayerPic(u8);
static void Task_OakSpeech_YourNameWhatIsIt(u8);
static void Task_OakSpeech_FadeOutForPlayerNamingScreen(u8);
static void Task_OakSpeech_MoveRivalDisplayNameOptions(u8);
static void Task_OakSpeech_RepeatNameQuestion(u8);
static void Task_OakSpeech_HandleRivalNameInput(u8);
static void Task_OakSpeech_DoNamingScreen(u8);
static void Task_OakSpeech_ConfirmName(u8);
static void Task_OakSpeech_HandleConfirmNameInput(u8);
static void Task_OakSpeech_FadeOutPlayerPic(u8);
static void Task_OakSpeech_FadeOutRivalPic(u8);
static void Task_OakSpeech_FadeInRivalPic(u8);
static void Task_OakSpeech_AskRivalsName(u8);
static void Task_OakSpeech_ReshowPlayersPic(u8);
static void Task_OakSpeech_LetsGo(u8);
static void Task_OakSpeech_FadeOutBGM(u8);
static void Task_OakSpeech_SetUpExitAnimation(u8);
static void Task_OakSpeech_ShrinkPlayerPic(u8);
static void Task_OakSpeech_WaitForPlayerShrink(u8);
static void Task_OakSpeech_FadePlayerPicWhite(u8);
static void Task_OakSpeech_FreeResources(u8);
static void CB2_ReturnFromNamingScreen(void);
static void CreateNidoranFSprite(u8);
static void DestroyNidoranFSprite(u8);
static void CreatePikachuSprites(u8);
static void DestroyPikachuSprites(u8);
static void CreatePlatformSprites(u8);
static void DestroyPlatformSprites(u8);
static void LoadTrainerPic(u8, u8);
static void ClearTrainerPic(u8);
static void CreateFadeInTask(u8, u8);
static void CreateFadeOutTask(u8, u8);
static void PrintNameChoiceOptions(u8, u8);
static void GetDefaultName(u8, u8);
static void SpriteCB_MovePlayerDownWhileShrinking(struct Sprite *);

// pokefirered's graphics/oak_speech, copied by tools/kanto_import --events (KantoEvents.pm @OAK_SPEECH_FILES)
static const u16 sIntroBg_Pal[] = INCGFX_U16("graphics/kanto_oak_speech/intro_tiles.png", ".gbapal"); // 4 palettes, shared by the Pikachu intro and Oak's speech
static const u32 sIntroBg_Tiles[] = INCGFX_U32("graphics/kanto_oak_speech/intro_tiles.png", ".4bpp.lz");
static const u32 sIntroBg_Tilemap[] = INCGFX_U32("graphics/kanto_oak_speech/intro_tilemap.bin", ".lz");
static const u32 sOakSpeechBg_Tiles[] = INCGFX_U32("graphics/kanto_oak_speech/bg.png", ".4bpp.lz");
static const u32 sOakSpeechBg_Tilemap[] = INCGFX_U32("graphics/kanto_oak_speech/bg.bin", ".lz");
static const u16 sOak_Pal[] = INCGFX_U16("graphics/kanto_oak_speech/oak.pal", ".gbapal");
static const u32 sOak_Tiles[] = INCGFX_U32("graphics/kanto_oak_speech/oak.png", ".8bpp.lz");
static const u16 sRival_Pal[] = INCGFX_U16("graphics/kanto_oak_speech/rival.pal", ".gbapal");
static const u32 sRival_Tiles[] = INCGFX_U32("graphics/kanto_oak_speech/rival.png", ".8bpp.lz");
static const u16 sPlatform_Pal[] = INCGFX_U16("graphics/kanto_oak_speech/platform.pal", ".gbapal");
static const u32 sPlatform_Gfx[] = INCGFX_U32("graphics/kanto_oak_speech/platform.png", ".4bpp.lz");
static const u16 sPikachu_Pal[] = INCGFX_U16("graphics/kanto_oak_speech/pikachu.pal", ".gbapal");
static const u32 sPikachuBody_Gfx[] = INCGFX_U32("graphics/kanto_oak_speech/pikachu_body.png", ".4bpp.lz");
static const u32 sPikachuEars_Gfx[] = INCGFX_U32("graphics/kanto_oak_speech/pikachu_ears.png", ".4bpp.lz");
static const u32 sPikachuEyes_Gfx[] = INCGFX_U32("graphics/kanto_oak_speech/pikachu_eyes.png", ".4bpp.lz");

// pokefirered's BG layout: BG0 windows (char base 2, the dialogue / std frames at 0x200+ spill into char base 3),
// BG1 the picture tiles (char base 0, map 30), BG2 Oak's / the rival's 8bpp picture (char base 0 from tile 24 = VRAM
// 0x600, map 28). BG2 is a plain 32x32 map here (pokefirered used a 64x32 one for its BG scaling exit, which this
// port does not need).
static const struct BgTemplate sBgTemplates[] =
{
    {
        .bg = 0,
        .charBaseIndex = 2,
        .mapBaseIndex = 31,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 0,
        .baseTile = 0
    },
    {
        .bg = 1,
        .charBaseIndex = 0,
        .mapBaseIndex = 30,
        .screenSize = 0,
        .paletteMode = 0,
        .priority = 2,
        .baseTile = 0
    },
    {
        .bg = 2,
        .charBaseIndex = 0,
        .mapBaseIndex = 28,
        .screenSize = 0,
        .paletteMode = 1,
        .priority = 1,
        .baseTile = 0
    }
};

// Window tiles live in BG0's char base 2 (512 tiles); the frames (LoadMessageBoxAndBorderGfx) start at tile 0x200.
#define TEXTBOX_BASE_BLOCK      0x001 // 27x4 = 108 tiles
#define BOYGIRL_BASE_BLOCK      0x06D // 9x4 = 36
#define YESNO_BASE_BLOCK        0x091 // 6x4 = 24
#define NAMES_BASE_BLOCK        0x0A9 // 12x10 = 120
#define INTRO_TEXT_BASE_BLOCK   0x001 // 28x15 = 420, only during the Pikachu intro (no other window is shown then)
#define TOP_BAR_BASE_BLOCK      0x1A5 // 30x2 = 60, Pikachu intro only
#define STD_FRAME_BASE_TILE     0x214 // LoadMessageBoxAndBorderGfx's std frame (menu.c STD_WINDOW_BASE_TILE_NUM)
#define STD_FRAME_PALETTE       14
#define TOP_BAR_PALETTE         13

static const struct WindowTemplate sWindowTemplates[NUM_INTRO_WINDOWS + 1] =
{
    [WIN_TEXTBOX] = // Emerald's standard message box (menu.c sStandardTextBox_WindowTemplates)
    {
        .bg = 0,
        .tilemapLeft = 2,
        .tilemapTop = 15,
        .width = 27,
        .height = 4,
        .paletteNum = 15,
        .baseBlock = TEXTBOX_BASE_BLOCK
    },
    DUMMY_WIN_TEMPLATE
};

static const struct WindowTemplate sWindowTemplate_BoyGirl =
{
    .bg = 0,
    .tilemapLeft = 18,
    .tilemapTop = 9,
    .width = 9,
    .height = 4,
    .paletteNum = 15,
    .baseBlock = BOYGIRL_BASE_BLOCK
};

static const struct WindowTemplate sWindowTemplate_YesNo =
{
    .bg = 0,
    .tilemapLeft = 2,
    .tilemapTop = 2,
    .width = 6,
    .height = 4,
    .paletteNum = 15,
    .baseBlock = YESNO_BASE_BLOCK
};

static const struct WindowTemplate sWindowTemplate_Names =
{
    .bg = 0,
    .tilemapLeft = 2,
    .tilemapTop = 2,
    .width = 12,
    .height = 10,
    .paletteNum = 15,
    .baseBlock = NAMES_BASE_BLOCK
};

static const struct WindowTemplate sWindowTemplate_IntroText =
{
    .bg = 0,
    .tilemapLeft = 1,
    .tilemapTop = 4,
    .width = 28,
    .height = 15,
    .paletteNum = 15,
    .baseBlock = INTRO_TEXT_BASE_BLOCK
};

static const u8 sTextColor_IntroPage[] = { TEXT_COLOR_TRANSPARENT, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY };
static const u8 sTextColor_Menu[] = { TEXT_COLOR_WHITE, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY };

static const u8 sText_ABUTTONNext[] = _("{A_BUTTON}NEXT");
static const u8 sText_ABUTTONNext_BBUTTONBack[] = _("{A_BUTTON}NEXT {B_BUTTON}BACK");

enum
{
    PIKACHU_INTRO_PAGE_1,
    PIKACHU_INTRO_PAGE_2,
    PIKACHU_INTRO_PAGE_3,
    NUM_PIKACHU_INTRO_PAGES,
};

static const u8 *const sPikachuIntro_Strings[NUM_PIKACHU_INTRO_PAGES] =
{
    [PIKACHU_INTRO_PAGE_1] = gKantoPikachuIntro_Text_Page1,
    [PIKACHU_INTRO_PAGE_2] = gKantoPikachuIntro_Text_Page2,
    [PIKACHU_INTRO_PAGE_3] = gKantoPikachuIntro_Text_Page3
};

#define GFX_TAG_PLATFORM     0x1000
#define GFX_TAG_PIKACHU      0x1001
#define GFX_TAG_PIKACHU_EARS 0x1002
#define GFX_TAG_PIKACHU_EYES 0x1003

#define PAL_TAG_PLATFORM     0x1000
#define PAL_TAG_PIKACHU      0x1001

enum
{
    PIKACHU_BODY_PLATFORM_LEFT, // Pikachu and the platform are each three sprites
    PIKACHU_EARS_PLATFORM_MIDDLE,
    PIKACHU_EYES_PLATFORM_RIGHT,
    NUM_PIKACHU_PLATFORM_SPRITES,
};

static const struct CompressedSpriteSheet sPikachuIntro_Pikachu_SpriteSheets[] =
{
    [PIKACHU_BODY_PLATFORM_LEFT]  = { .data = sPikachuBody_Gfx, .size = 0x400, .tag = GFX_TAG_PIKACHU },
    [PIKACHU_EARS_PLATFORM_MIDDLE] = { .data = sPikachuEars_Gfx, .size = 0x200, .tag = GFX_TAG_PIKACHU_EARS },
    [PIKACHU_EYES_PLATFORM_RIGHT]  = { .data = sPikachuEyes_Gfx, .size = 0x80,  .tag = GFX_TAG_PIKACHU_EYES },
};

static const struct CompressedSpriteSheet sOakSpeech_Platform_SpriteSheet =
{
    .data = sPlatform_Gfx,
    .size = 0x600,
    .tag = GFX_TAG_PLATFORM
};

static const struct SpritePalette sPikachuIntro_Pikachu_SpritePalette = { .data = sPikachu_Pal, .tag = PAL_TAG_PIKACHU };
static const struct SpritePalette sOakSpeech_Platform_SpritePalette = { .data = sPlatform_Pal, .tag = PAL_TAG_PLATFORM };

static const struct OamData sOamData_16x8 =
{
    .y = 0,
    .affineMode = ST_OAM_AFFINE_OFF,
    .objMode = ST_OAM_OBJ_NORMAL,
    .bpp = ST_OAM_4BPP,
    .shape = SPRITE_SHAPE(16x8),
    .x = 0,
    .size = SPRITE_SIZE(16x8),
    .tileNum = 0,
    .priority = 0,
    .paletteNum = 0,
};

static const struct OamData sOamData_32x16 =
{
    .y = 0,
    .affineMode = ST_OAM_AFFINE_OFF,
    .objMode = ST_OAM_OBJ_NORMAL,
    .bpp = ST_OAM_4BPP,
    .shape = SPRITE_SHAPE(32x16),
    .x = 0,
    .size = SPRITE_SIZE(32x16),
    .tileNum = 0,
    .priority = 0,
    .paletteNum = 0,
};

static const struct OamData sOamData_32x32 =
{
    .y = 0,
    .affineMode = ST_OAM_AFFINE_OFF,
    .objMode = ST_OAM_OBJ_NORMAL,
    .bpp = ST_OAM_4BPP,
    .shape = SPRITE_SHAPE(32x32),
    .x = 0,
    .size = SPRITE_SIZE(32x32),
    .tileNum = 0,
    .priority = 0,
    .paletteNum = 0,
};

static const struct OamData sOamData_Blend_32x32 =
{
    .y = 0,
    .affineMode = ST_OAM_AFFINE_OFF,
    .objMode = ST_OAM_OBJ_BLEND,
    .bpp = ST_OAM_4BPP,
    .shape = SPRITE_SHAPE(32x32),
    .x = 0,
    .size = SPRITE_SIZE(32x32),
    .tileNum = 0,
    .priority = 0,
    .paletteNum = 0,
};

static const union AnimCmd sOakSpeech_PlatformLeft_Anim[] =   { ANIMCMD_FRAME( 0, 0), ANIMCMD_END };
static const union AnimCmd sOakSpeech_PlatformMiddle_Anim[] = { ANIMCMD_FRAME(16, 0), ANIMCMD_END };
static const union AnimCmd sOakSpeech_PlatformRight_Anim[] =  { ANIMCMD_FRAME(32, 0), ANIMCMD_END };
static const union AnimCmd *const sOakSpeech_PlatformLeft_Anims[] =   { sOakSpeech_PlatformLeft_Anim };
static const union AnimCmd *const sOakSpeech_PlatformMiddle_Anims[] = { sOakSpeech_PlatformMiddle_Anim };
static const union AnimCmd *const sOakSpeech_PlatformRight_Anims[] =  { sOakSpeech_PlatformRight_Anim };

static const struct SpriteTemplate sOakSpeech_Platform_SpriteTemplates[NUM_PIKACHU_PLATFORM_SPRITES] =
{
    [PIKACHU_BODY_PLATFORM_LEFT] =
    {
        .tileTag = GFX_TAG_PLATFORM,
        .paletteTag = PAL_TAG_PLATFORM,
        .oam = &sOamData_Blend_32x32,
        .anims = sOakSpeech_PlatformLeft_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    },
    [PIKACHU_EARS_PLATFORM_MIDDLE] =
    {
        .tileTag = GFX_TAG_PLATFORM,
        .paletteTag = PAL_TAG_PLATFORM,
        .oam = &sOamData_Blend_32x32,
        .anims = sOakSpeech_PlatformMiddle_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    },
    [PIKACHU_EYES_PLATFORM_RIGHT] =
    {
        .tileTag = GFX_TAG_PLATFORM,
        .paletteTag = PAL_TAG_PLATFORM,
        .oam = &sOamData_Blend_32x32,
        .anims = sOakSpeech_PlatformRight_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    },
};

static const union AnimCmd sPikachuIntro_PikachuBody_Anim[] =
{
    ANIMCMD_FRAME( 0, 30),
    ANIMCMD_FRAME(16, 30),
    ANIMCMD_JUMP(0)
};

static const union AnimCmd sPikachuIntro_PikachuEars_Anim[] =
{
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(8, 12),
    ANIMCMD_FRAME(0, 12),
    ANIMCMD_FRAME(8, 12),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(8, 12),
    ANIMCMD_FRAME(0, 12),
    ANIMCMD_FRAME(8, 12),
    ANIMCMD_JUMP(0)
};

static const union AnimCmd sPikachuIntro_PikachuEyes_Anim[] =
{
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(2,  8),
    ANIMCMD_FRAME(0,  8),
    ANIMCMD_FRAME(2,  8),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(2,  8),
    ANIMCMD_FRAME(0,  8),
    ANIMCMD_FRAME(2,  8),
    ANIMCMD_JUMP(0)
};

static const union AnimCmd *const sPikachuIntro_PikachuBody_Anims[] = { sPikachuIntro_PikachuBody_Anim };
static const union AnimCmd *const sPikachuIntro_PikachuEars_Anims[] = { sPikachuIntro_PikachuEars_Anim };
static const union AnimCmd *const sPikachuIntro_PikachuEyes_Anims[] = { sPikachuIntro_PikachuEyes_Anim };

static const struct SpriteTemplate sPikachuIntro_Pikachu_SpriteTemplates[NUM_PIKACHU_PLATFORM_SPRITES] =
{
    [PIKACHU_BODY_PLATFORM_LEFT] =
    {
        .tileTag = GFX_TAG_PIKACHU,
        .paletteTag = PAL_TAG_PIKACHU,
        .oam = &sOamData_32x32,
        .anims = sPikachuIntro_PikachuBody_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    },
    [PIKACHU_EARS_PLATFORM_MIDDLE] =
    {
        .tileTag = GFX_TAG_PIKACHU_EARS,
        .paletteTag = PAL_TAG_PIKACHU,
        .oam = &sOamData_32x16,
        .anims = sPikachuIntro_PikachuEars_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    },
    [PIKACHU_EYES_PLATFORM_RIGHT] =
    {
        .tileTag = GFX_TAG_PIKACHU_EYES,
        .paletteTag = PAL_TAG_PIKACHU,
        .oam = &sOamData_16x8,
        .anims = sPikachuIntro_PikachuEyes_Anims,
        .images = NULL,
        .affineAnims = gDummySpriteAffineAnimTable,
        .callback = SpriteCallbackDummy
    }
};

// Emerald's Birch speech shrink (main_menu.c sSpriteAffineAnim_PlayerShrink), used because the player is a sprite here
static const union AffineAnimCmd sSpriteAffineAnim_PlayerShrink[] =
{
    AFFINEANIMCMD_FRAME(-2, -2, 0, 0x30),
    AFFINEANIMCMD_END
};

static const union AffineAnimCmd *const sSpriteAffineAnimTable_PlayerShrink[] =
{
    sSpriteAffineAnim_PlayerShrink
};

// FireRed's name presets (pokefirered's sMaleNameChoices / sFemaleNameChoices / sRivalNameChoices, FIRERED branch)
static const u8 *const sMaleNameChoices[] =
{
    gKantoNameChoice_Red,
    gKantoNameChoice_Fire,
    gKantoNameChoice_Ash,
    gKantoNameChoice_Kene,
    gKantoNameChoice_Geki,
    gKantoNameChoice_Jak,
    gKantoNameChoice_Janne,
    gKantoNameChoice_Jonn,
    gKantoNameChoice_Kamon,
    gKantoNameChoice_Karl,
    gKantoNameChoice_Taylor,
    gKantoNameChoice_Oscar,
    gKantoNameChoice_Hiro,
    gKantoNameChoice_Max,
    gKantoNameChoice_Jon,
    gKantoNameChoice_Ralph,
    gKantoNameChoice_Kay,
    gKantoNameChoice_Tosh,
    gKantoNameChoice_Roak
};

static const u8 *const sFemaleNameChoices[] =
{
    gKantoNameChoice_Red,
    gKantoNameChoice_Fire,
    gKantoNameChoice_Omi,
    gKantoNameChoice_Jodi,
    gKantoNameChoice_Amanda,
    gKantoNameChoice_Hillary,
    gKantoNameChoice_Makey,
    gKantoNameChoice_Michi,
    gKantoNameChoice_Paula,
    gKantoNameChoice_June,
    gKantoNameChoice_Cassie,
    gKantoNameChoice_Rey,
    gKantoNameChoice_Seda,
    gKantoNameChoice_Kiko,
    gKantoNameChoice_Mina,
    gKantoNameChoice_Norie,
    gKantoNameChoice_Sai,
    gKantoNameChoice_Momo,
    gKantoNameChoice_Suzi
};

static const u8 *const sRivalNameChoices[] =
{
    gKantoNameChoice_Green,
    gKantoNameChoice_Gary,
    gKantoNameChoice_Kaz,
    gKantoNameChoice_Toru
};

#define NUM_NAME_CHOICES_SHOWN ARRAY_COUNT(sRivalNameChoices) // the list shows NEW NAME plus the first four presets, as pokefirered does

enum
{
    MALE_PLAYER_PIC,
    FEMALE_PLAYER_PIC,
    RIVAL_PIC,
    OAK_PIC
};

// ---------------------------------------------------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------------------------------------------------

const u8 *Kanto_GetRivalName(void)
{
    const u8 *name = gSaveBlock2Ptr->rivalName;
    u32 i;

    if (name[0] == EOS)
        return sRivalNameChoices[0];
    for (i = 0; i < PLAYER_NAME_LENGTH + 1; i++)
    {
        if (name[i] == EOS)
            return name;
    }
    return sRivalNameChoices[0]; // no terminator inside the field (a damaged save): never read past it
}

static void VBlankCB_NewGameScene(void)
{
    LoadOam();
    ProcessSpriteCopyRequests();
    TransferPlttBuffer();
}

static void CB2_NewGameScene(void)
{
    RunTasks();
    RunTextPrinters();
    AnimateSprites();
    BuildOamBuffer();
    UpdatePaletteFade();
}

// pokefirered's StartNewGameScene, entered from the main menu's region chooser (the menu has cleared its windows and
// faded to black; its task is ours to destroy)
void Kanto_StartNewGameOakSpeech(u8 mainMenuTaskId)
{
    DestroyTask(mainMenuTaskId);
    gPlttBufferUnfaded[0] = RGB_BLACK;
    gPlttBufferFaded[0] = RGB_BLACK;
    CreateTask(Task_NewGameScene, 0);
    SetMainCallback2(CB2_NewGameScene);
}

// ---------------------------------------------------------------------------------------------------------------------
// Task data
// ---------------------------------------------------------------------------------------------------------------------

#define tState                      data[0] // scene set-up step, then the Pikachu intro's input state
#define tTrainerPicPosX             data[1]
#define tTrainerPicFadeState        data[2]
#define tTimer                      data[3]
#define tNidoranFSpriteId           data[4]
#define tBlendTarget                data[5] // Pikachu intro page fades
#define tPokeBallSpriteId           data[6]
#define tPikachuPlatformSpriteId(i) data[7 + (i)] // data[7..9]: the three Pikachu / platform sprites
#define tMenuWindowId               data[13]
#define tTextboxWindowId            data[14]
#define tNameNotConfirmed           data[15]

// ---------------------------------------------------------------------------------------------------------------------
// Scene set-up (pokefirered's Task_NewGameScene cases 0..10, without the controls guide)
// ---------------------------------------------------------------------------------------------------------------------

static void Task_NewGameScene(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    switch (tState)
    {
    case 0:
        SetVBlankCallback(NULL);
        SetHBlankCallback(NULL);
        DmaFill16(3, 0, VRAM, VRAM_SIZE);
        DmaFill32(3, 0, OAM, OAM_SIZE);
        DmaFill16(3, 0, PLTT + sizeof(u16), PLTT_SIZE - 2);
        ResetPaletteFade();
        ScanlineEffect_Stop();
        ResetSpriteData();
        FreeAllSpritePalettes();
        ResetAllPicSprites();
        break;
    case 1:
        sOakSpeechResources = AllocZeroed(sizeof(*sOakSpeechResources));
        sOakSpeechResources->playerSpriteId = SPRITE_NONE;
        break;
    case 2:
        SetGpuReg(REG_OFFSET_WIN0H, 0);
        SetGpuReg(REG_OFFSET_WIN0V, 0);
        SetGpuReg(REG_OFFSET_WIN1H, 0);
        SetGpuReg(REG_OFFSET_WIN1V, 0);
        SetGpuReg(REG_OFFSET_WININ, 0);
        SetGpuReg(REG_OFFSET_WINOUT, 0);
        SetGpuReg(REG_OFFSET_BLDCNT, 0);
        SetGpuReg(REG_OFFSET_BLDALPHA, 0);
        SetGpuReg(REG_OFFSET_BLDY, 0);
        break;
    case 3:
        ResetBgsAndClearDma3BusyFlags(0);
        InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
        SetBgTilemapBuffer(1, sOakSpeechResources->bg1TilemapBuffer);
        SetBgTilemapBuffer(2, sOakSpeechResources->bg2TilemapBuffer);
        ChangeBgX(1, 0, BG_COORD_SET);
        ChangeBgY(1, 0, BG_COORD_SET);
        ChangeBgX(2, 0, BG_COORD_SET);
        ChangeBgY(2, 0, BG_COORD_SET);
        gSpriteCoordOffsetX = 0;
        gSpriteCoordOffsetY = 0;
        break;
    case 4:
        gPaletteFade.bufferTransferDisabled = TRUE;
        InitWindows(sWindowTemplates);
        DeactivateAllTextPrinters();
        LoadMessageBoxAndBorderGfx(); // the dialogue frame (palette 15) and the std frame (palette 14) for BG0
        LoadPalette(sIntroBg_Pal, BG_PLTT_ID(0), sizeof(sIntroBg_Pal));
        LoadPalette(GetTextWindowPalette(2) + 15, BG_PLTT_ID(0), PLTT_SIZEOF(1)); // the backdrop colour
        break;
    case 5:
        sOakSpeechResources->textSpeed = GetPlayerTextSpeedDelay();
        gTextFlags.canABSpeedUpPrint = TRUE;
        LZ77UnCompVram(sIntroBg_Tiles, (void *)BG_CHAR_ADDR(0));
        break;
    case 6:
        FillBgTilemapBufferRect_Palette0(1, 0, 0, 0, 32, 32);
        CopyBgTilemapBufferToVram(1);
        break;
    case 7:
        // the Pikachu intro's frame: the two top bar rows (the top bar window covers them) and the page border rows
        HofPCTopBar_AddWindow(0, 30, 0, TOP_BAR_PALETTE, TOP_BAR_BASE_BLOCK);
        FillBgTilemapBufferRect_Palette0(1, 0xD00F, 0,  0, 30, 2);
        FillBgTilemapBufferRect_Palette0(1, 0xD002, 0,  2, 30, 1);
        FillBgTilemapBufferRect_Palette0(1, 0xD00E, 0, 19, 30, 1);
        gPaletteFade.bufferTransferDisabled = FALSE;
        BlendPalettes(PALETTES_ALL, 16, RGB_BLACK);
        break;
    case 8:
        SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_MODE_0 | DISPCNT_OBJ_1D_MAP | DISPCNT_OBJ_ON);
        ShowBg(0);
        ShowBg(1);
        SetVBlankCallback(VBlankCB_NewGameScene);
        tTimer = 0;
        gTasks[taskId].func = Task_PikachuIntro_LoadPage1;
        return;
    }
    tState++;
}

// ---------------------------------------------------------------------------------------------------------------------
// The three intro pages with the Pikachu (pokefirered's Task_PikachuIntro_*)
// ---------------------------------------------------------------------------------------------------------------------

enum
{
    PIKACHU_INTRO_SET_GPU_REGS,
    PIKACHU_INTRO_HANDLE_INPUT,
    PIKACHU_INTRO_FADE_OUT_PAGE,
    PIKACHU_INTRO_FADE_IN_PAGE,
    PIKACHU_INTRO_EXIT,
    PIKACHU_INTRO_WAIT_EXIT,
};

static void Task_PikachuIntro_LoadPage1(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    void *tilemap;

    if (tTimer != 0)
    {
        tTimer--;
        return;
    }
    PlayBGM(MUS_RG_NEW_GAME_INTRO);
    HofPCTopBar_Print(sText_ABUTTONNext, 20, TRUE);
    tilemap = AllocZeroed(30 * 18 * sizeof(u16));
    LZ77UnCompWram(sIntroBg_Tilemap, tilemap);
    CopyToBgTilemapBufferRect(1, tilemap, 0, 2, 30, 18); // pokefirered's intro tilemap is 30x18, placed under the top bar
    CopyBgTilemapBufferToVram(1);
    Free(tilemap);
    tTextboxWindowId = AddWindow(&sWindowTemplate_IntroText);
    PutWindowTilemap(tTextboxWindowId);
    FillWindowPixelBuffer(tTextboxWindowId, PIXEL_FILL(0));
    CopyWindowToVram(tTextboxWindowId, COPYWIN_FULL);
    sOakSpeechResources->currentPage = PIKACHU_INTRO_PAGE_1;
    tState = PIKACHU_INTRO_SET_GPU_REGS;
    tBlendTarget = 16;
    AddTextPrinterParameterized4(tTextboxWindowId, FONT_NORMAL, 3, 5, 1, 0, sTextColor_IntroPage, 0, sPikachuIntro_Strings[PIKACHU_INTRO_PAGE_1]);
    CreatePikachuSprites(taskId);
    BeginNormalPaletteFade(PALETTES_ALL, 2, 16, 0, RGB_BLACK);
    gTasks[taskId].func = Task_PikachuIntro_HandleInput;
}

static void Task_PikachuIntro_HandleInput(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    switch (tState)
    {
    case PIKACHU_INTRO_SET_GPU_REGS:
        if (!gPaletteFade.active)
        {
            // the page text (BG0) blends against the picture (BG1) when it changes; the top bar stays out of the blend
            SetGpuReg(REG_OFFSET_WIN0H, DISPLAY_WIDTH);
            SetGpuReg(REG_OFFSET_WIN0V, WIN_RANGE(16, DISPLAY_HEIGHT));
            SetGpuReg(REG_OFFSET_WININ, WININ_WIN0_BG_ALL | WININ_WIN0_CLR | WININ_WIN0_OBJ);
            SetGpuReg(REG_OFFSET_WINOUT, WINOUT_WIN01_BG_ALL | WINOUT_WIN01_OBJ);
            SetGpuRegBits(REG_OFFSET_DISPCNT, DISPCNT_WIN0_ON);
            tState = PIKACHU_INTRO_HANDLE_INPUT;
        }
        break;
    case PIKACHU_INTRO_HANDLE_INPUT:
        if (JOY_NEW(A_BUTTON | B_BUTTON))
        {
            if (JOY_NEW(A_BUTTON))
            {
                sOakSpeechResources->currentPage++;
            }
            else // B_BUTTON
            {
                if (sOakSpeechResources->currentPage != PIKACHU_INTRO_PAGE_1)
                    sOakSpeechResources->currentPage--;
                else
                    break;
            }
            PlaySE(SE_SELECT);
            if (sOakSpeechResources->currentPage == NUM_PIKACHU_INTRO_PAGES)
            {
                tState = PIKACHU_INTRO_EXIT;
            }
            else
            {
                SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG0 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_BG1);
                SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(tBlendTarget, 16 - tBlendTarget));
                tState = PIKACHU_INTRO_FADE_OUT_PAGE;
            }
        }
        break;
    case PIKACHU_INTRO_FADE_OUT_PAGE:
        tBlendTarget -= 2;
        SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(tBlendTarget, 16 - tBlendTarget));
        if (tBlendTarget <= 0)
        {
            FillWindowPixelBuffer(tTextboxWindowId, PIXEL_FILL(0));
            AddTextPrinterParameterized4(tTextboxWindowId, FONT_NORMAL, 3, 5, 1, 0, sTextColor_IntroPage, 0, sPikachuIntro_Strings[sOakSpeechResources->currentPage]);
            if (sOakSpeechResources->currentPage == PIKACHU_INTRO_PAGE_1)
                HofPCTopBar_Print(sText_ABUTTONNext, 20, TRUE);
            else
                HofPCTopBar_Print(sText_ABUTTONNext_BBUTTONBack, 20, TRUE);
            tState = PIKACHU_INTRO_FADE_IN_PAGE;
        }
        break;
    case PIKACHU_INTRO_FADE_IN_PAGE:
        tBlendTarget += 2;
        SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(tBlendTarget, 16 - tBlendTarget));
        if (tBlendTarget >= 16)
        {
            tBlendTarget = 16;
            SetGpuReg(REG_OFFSET_BLDCNT, 0);
            SetGpuReg(REG_OFFSET_BLDALPHA, 0);
            tState = PIKACHU_INTRO_HANDLE_INPUT;
        }
        break;
    case PIKACHU_INTRO_EXIT:
        PlayBGM(MUS_RG_NEW_GAME_EXIT);
        tBlendTarget = 24;
        tState = PIKACHU_INTRO_WAIT_EXIT;
        break;
    case PIKACHU_INTRO_WAIT_EXIT:
    default:
        if (tBlendTarget != 0)
        {
            tBlendTarget--;
        }
        else
        {
            sOakSpeechResources->currentPage = 0;
            SetGpuReg(REG_OFFSET_WIN0H, 0);
            SetGpuReg(REG_OFFSET_WIN0V, 0);
            SetGpuReg(REG_OFFSET_WININ, 0);
            SetGpuReg(REG_OFFSET_WINOUT, 0);
            ClearGpuRegBits(REG_OFFSET_DISPCNT, DISPCNT_WIN0_ON);
            BeginNormalPaletteFade(PALETTES_ALL, 2, 0, 16, RGB_BLACK);
            gTasks[taskId].func = Task_PikachuIntro_Clear;
        }
        break;
    }
}

static void Task_PikachuIntro_Clear(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!gPaletteFade.active)
    {
        HofPCTopBar_RemoveWindow();
        FillWindowPixelBuffer(tTextboxWindowId, PIXEL_FILL(0));
        ClearWindowTilemap(tTextboxWindowId);
        CopyWindowToVram(tTextboxWindowId, COPYWIN_FULL);
        RemoveWindow(tTextboxWindowId);
        tTextboxWindowId = 0;
        FillBgTilemapBufferRect_Palette0(1, 0, 0, 0, 30, 20);
        CopyBgTilemapBufferToVram(1);
        DestroyPikachuSprites(taskId);
        tTimer = 80;
        gTasks[taskId].func = Task_OakSpeech_Init;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Oak's speech
// ---------------------------------------------------------------------------------------------------------------------

static void Task_OakSpeech_Init(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTimer != 0)
    {
        tTimer--;
    }
    else
    {
        LZ77UnCompVram(sOakSpeechBg_Tiles, (void *)BG_CHAR_ADDR(0));
        CopyToBgTilemapBuffer(1, sOakSpeechBg_Tilemap, 0, 0);
        CopyBgTilemapBufferToVram(1);
        CreateNidoranFSprite(taskId);
        LoadTrainerPic(taskId, OAK_PIC);
        CreatePlatformSprites(taskId);
        PlayBGM(MUS_RG_ROUTE24);
        BeginNormalPaletteFade(PALETTES_ALL, 5, 16, 0, RGB_BLACK);
        tTimer = 80;
        ShowBg(2);
        gTasks[taskId].func = Task_OakSpeech_WelcomeToTheWorld;
    }
}

static void OakSpeechPrintMessage(const u8 *str, u8 speed)
{
    DrawDialogueFrame(WIN_TEXTBOX, FALSE);
    if (str != gStringVar4)
        StringExpandPlaceholders(gStringVar4, str);
    AddTextPrinterParameterized2(WIN_TEXTBOX, FONT_NORMAL, gStringVar4, speed, NULL, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_WHITE, TEXT_COLOR_LIGHT_GRAY);
    CopyWindowToVram(WIN_TEXTBOX, COPYWIN_FULL);
}

static void Task_OakSpeech_WelcomeToTheWorld(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!gPaletteFade.active)
    {
        if (tTimer != 0)
        {
            tTimer--;
        }
        else
        {
            OakSpeechPrintMessage(gKantoOakSpeech_Text_WelcomeToTheWorld, sOakSpeechResources->textSpeed);
            gTasks[taskId].func = Task_OakSpeech_ThisWorld;
        }
    }
}

static void Task_OakSpeech_ThisWorld(u8 taskId)
{
    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        OakSpeechPrintMessage(gKantoOakSpeech_Text_ThisWorld, sOakSpeechResources->textSpeed);
        gTasks[taskId].tTimer = 30;
        gTasks[taskId].func = Task_OakSpeech_ReleaseNidoranFFromPokeBall;
    }
}

static void Task_OakSpeech_ReleaseNidoranFFromPokeBall(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    u8 spriteId;

    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        if (tTimer != 0)
            tTimer--;
        spriteId = tNidoranFSpriteId;
        gSprites[spriteId].invisible = FALSE;
        CreatePokeballSpriteToReleaseMon(spriteId, gSprites[spriteId].oam.paletteNum, 100, 66, 0, 0, 32, 0xFFFF1FFF, INTRO_SPECIES);
        gTasks[taskId].func = Task_OakSpeech_IsInhabitedFarAndWide;
        tTimer = 0;
    }
}

static void Task_OakSpeech_IsInhabitedFarAndWide(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (IsCryFinished())
    {
        if (tTimer >= 96)
            gTasks[taskId].func = Task_OakSpeech_IStudyPokemon;
    }
    if (tTimer < 0x4000)
    {
        tTimer++;
        if (tTimer == 32)
        {
            OakSpeechPrintMessage(gKantoOakSpeech_Text_IsInhabitedFarAndWide, sOakSpeechResources->textSpeed);
            PlayCry_Normal(INTRO_SPECIES, 0);
        }
    }
}

static void Task_OakSpeech_IStudyPokemon(u8 taskId)
{
    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        OakSpeechPrintMessage(gKantoOakSpeech_Text_IStudyPokemon, sOakSpeechResources->textSpeed);
        gTasks[taskId].func = Task_OakSpeech_ReturnNidoranFToPokeBall;
    }
}

static void Task_OakSpeech_ReturnNidoranFToPokeBall(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    u8 spriteId;

    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        ClearDialogWindowAndFrame(WIN_TEXTBOX, TRUE);
        spriteId = tNidoranFSpriteId;
        tPokeBallSpriteId = CreateTradePokeballSprite(spriteId, gSprites[spriteId].oam.paletteNum, 100, 66, 0, 0, 32, 0xFFFF1F3F);
        tTimer = 48;
        tState = 64; // the ball's lift timer (pokefirered's tSpriteTimer)
        gTasks[taskId].func = Task_OakSpeech_TellMeALittleAboutYourself;
    }
}

static void Task_OakSpeech_TellMeALittleAboutYourself(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tState != 0)
    {
        if (tState < 24)
            gSprites[tNidoranFSpriteId].y--;
        tState--;
    }
    else
    {
        if (tTimer == 48)
            DestroyNidoranFSprite(taskId);
        if (tTimer != 0)
        {
            tTimer--;
        }
        else
        {
            OakSpeechPrintMessage(gKantoOakSpeech_Text_TellMeALittleAboutYourself, sOakSpeechResources->textSpeed);
            gTasks[taskId].func = Task_OakSpeech_FadeOutOak;
        }
    }
}

static void Task_OakSpeech_FadeOutOak(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        ClearDialogWindowAndFrame(WIN_TEXTBOX, TRUE);
        CreateFadeInTask(taskId, 2);
        tTimer = 48;
        gTasks[taskId].func = Task_OakSpeech_AskPlayerGender;
    }
}

static void Task_OakSpeech_AskPlayerGender(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTrainerPicFadeState != 0)
    {
        if (tTimer != 0)
        {
            tTimer--;
        }
        else
        {
            tTrainerPicPosX = -60;
            ClearTrainerPic(taskId);
            OakSpeechPrintMessage(gKantoOakSpeech_Text_AskPlayerGender, sOakSpeechResources->textSpeed);
            gTasks[taskId].func = Task_OakSpeech_ShowGenderOptions;
        }
    }
}

static void Task_OakSpeech_ShowGenderOptions(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        tMenuWindowId = AddWindow(&sWindowTemplate_BoyGirl);
        PutWindowTilemap(tMenuWindowId);
        DrawStdFrameWithCustomTileAndPalette(tMenuWindowId, TRUE, STD_FRAME_BASE_TILE, STD_FRAME_PALETTE);
        FillWindowPixelBuffer(tMenuWindowId, PIXEL_FILL(1));
        AddTextPrinterParameterized3(tMenuWindowId, FONT_NORMAL, 8, 1, sTextColor_Menu, TEXT_SKIP_DRAW, gText_BirchBoy);
        AddTextPrinterParameterized3(tMenuWindowId, FONT_NORMAL, 8, 17, sTextColor_Menu, TEXT_SKIP_DRAW, gText_BirchGirl);
        InitMenuNormal(tMenuWindowId, FONT_NORMAL, 0, 1, 16, 2, 0);
        CopyWindowToVram(tMenuWindowId, COPYWIN_FULL);
        gTasks[taskId].func = Task_OakSpeech_HandleGenderInput;
    }
}

static void Task_OakSpeech_HandleGenderInput(u8 taskId)
{
    s8 input = Menu_ProcessInputNoWrap();

    switch (input)
    {
    case 0: // BOY
        gSaveBlock2Ptr->playerGender = MALE;
        break;
    case 1: // GIRL
        gSaveBlock2Ptr->playerGender = FEMALE;
        break;
    case MENU_B_PRESSED:
    case MENU_NOTHING_CHOSEN:
        return;
    }
    gTasks[taskId].func = Task_OakSpeech_ClearGenderWindows;
}

static void Task_OakSpeech_ClearGenderWindows(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    ClearStdWindowAndFrameToTransparent(tMenuWindowId, TRUE);
    RemoveWindow(tMenuWindowId);
    tMenuWindowId = WIN_TEXTBOX;
    ClearDialogWindowAndFrame(WIN_TEXTBOX, TRUE);
    FillBgTilemapBufferRect_Palette0(0, 0, 0, 0, 30, 20);
    CopyBgTilemapBufferToVram(0);
    gTasks[taskId].func = Task_OakSpeech_LoadPlayerPic;
}

static void Task_OakSpeech_LoadPlayerPic(u8 taskId)
{
    if (gSaveBlock2Ptr->playerGender == MALE)
        LoadTrainerPic(taskId, MALE_PLAYER_PIC);
    else
        LoadTrainerPic(taskId, FEMALE_PLAYER_PIC);
    CreateFadeOutTask(taskId, 2);
    gTasks[taskId].tTimer = 32;
    gTasks[taskId].func = Task_OakSpeech_YourNameWhatIsIt;
}

static void Task_OakSpeech_YourNameWhatIsIt(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTrainerPicFadeState != 0)
    {
        if (tTimer != 0)
        {
            tTimer--;
        }
        else
        {
            tTrainerPicPosX = 0;
            OakSpeechPrintMessage(gKantoOakSpeech_Text_YourNameWhatIsIt, sOakSpeechResources->textSpeed);
            gTasks[taskId].func = Task_OakSpeech_FadeOutForPlayerNamingScreen;
        }
    }
}

static void Task_OakSpeech_FadeOutForPlayerNamingScreen(u8 taskId)
{
    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
        sOakSpeechResources->hasPlayerBeenNamed = FALSE;
        gTasks[taskId].func = Task_OakSpeech_DoNamingScreen;
    }
}

// slides the picture 60 px to the right (BG2 and, through gSpriteCoordOffsetX, the player sprite and the platform) to
// make room for the name list
static void Task_OakSpeech_MoveRivalDisplayNameOptions(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        if (tTrainerPicPosX > -60)
        {
            tTrainerPicPosX -= 2;
            gSpriteCoordOffsetX += 2;
            ChangeBgX(2, 0x200, BG_COORD_SUB);
        }
        else
        {
            tTrainerPicPosX = -60;
            PrintNameChoiceOptions(taskId, sOakSpeechResources->hasPlayerBeenNamed);
            gTasks[taskId].func = Task_OakSpeech_HandleRivalNameInput;
        }
    }
}

static void Task_OakSpeech_RepeatNameQuestion(u8 taskId)
{
    PrintNameChoiceOptions(taskId, sOakSpeechResources->hasPlayerBeenNamed);
    if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
        OakSpeechPrintMessage(gKantoOakSpeech_Text_YourNameWhatIsIt, 0);
    else
        OakSpeechPrintMessage(gKantoOakSpeech_Text_YourRivalsNameWhatWasIt, 0);
    gTasks[taskId].func = Task_OakSpeech_HandleRivalNameInput;
}

// the name list: NEW NAME (the naming screen) or one of the four presets
static void Task_OakSpeech_HandleRivalNameInput(u8 taskId)
{
    s16 *data = gTasks[taskId].data;
    s8 input = Menu_ProcessInput();

    switch (input)
    {
    case 0: // NEW NAME
        PlaySE(SE_SELECT);
        BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
        gTasks[taskId].func = Task_OakSpeech_DoNamingScreen;
        break;
    case 1: // preset names
    case 2:
    case 3:
    case 4:
        PlaySE(SE_SELECT);
        ClearStdWindowAndFrameToTransparent(tMenuWindowId, TRUE);
        RemoveWindow(tMenuWindowId);
        GetDefaultName(sOakSpeechResources->hasPlayerBeenNamed, input - 1);
        tNameNotConfirmed = TRUE;
        gTasks[taskId].func = Task_OakSpeech_ConfirmName;
        break;
    case MENU_B_PRESSED:
        break;
    }
}

static void Task_OakSpeech_DoNamingScreen(u8 taskId)
{
    if (!gPaletteFade.active)
    {
        GetDefaultName(sOakSpeechResources->hasPlayerBeenNamed, 0);
        if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
        {
            DoNamingScreen(NAMING_SCREEN_PLAYER, gSaveBlock2Ptr->playerName, gSaveBlock2Ptr->playerGender, 0, 0, CB2_ReturnFromNamingScreen);
        }
        else
        {
            ClearStdWindowAndFrameToTransparent(gTasks[taskId].tMenuWindowId, TRUE);
            RemoveWindow(gTasks[taskId].tMenuWindowId);
            DoNamingScreen(NAMING_SCREEN_RIVAL, gSaveBlock2Ptr->rivalName, 0, 0, 0, CB2_ReturnFromNamingScreen);
        }
        DestroyPlatformSprites(taskId);
        sOakSpeechResources->playerSpriteId = SPRITE_NONE; // the naming screen resets sprite data; CB2_ReturnFromNamingScreen recreates it
        FreeAllWindowBuffers();
    }
}

static void Task_OakSpeech_ConfirmName(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (!gPaletteFade.active)
    {
        if (tNameNotConfirmed == TRUE)
        {
            if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
                StringExpandPlaceholders(gStringVar4, gKantoOakSpeech_Text_SoYourNameIsPlayer);
            else
                StringExpandPlaceholders(gStringVar4, gKantoOakSpeech_Text_ConfirmRivalName);
            OakSpeechPrintMessage(gStringVar4, sOakSpeechResources->textSpeed);
            tNameNotConfirmed = FALSE;
            tTimer = 25;
        }
        else if (!IsTextPrinterActive(WIN_TEXTBOX))
        {
            if (tTimer != 0)
            {
                tTimer--;
            }
            else
            {
                CreateYesNoMenu(&sWindowTemplate_YesNo, STD_FRAME_BASE_TILE, STD_FRAME_PALETTE, 0);
                gTasks[taskId].func = Task_OakSpeech_HandleConfirmNameInput;
            }
        }
    }
}

static void Task_OakSpeech_HandleConfirmNameInput(u8 taskId)
{
    s8 input = Menu_ProcessInputNoWrapClearOnChoose();

    switch (input)
    {
    case 0: // YES
        PlaySE(SE_SELECT);
        gTasks[taskId].tTimer = 40;
        if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
        {
            ClearDialogWindowAndFrame(WIN_TEXTBOX, TRUE);
            CreateFadeInTask(taskId, 2);
            gTasks[taskId].func = Task_OakSpeech_FadeOutPlayerPic;
        }
        else
        {
            StringExpandPlaceholders(gStringVar4, gKantoOakSpeech_Text_RememberRivalsName);
            OakSpeechPrintMessage(gStringVar4, sOakSpeechResources->textSpeed);
            gTasks[taskId].func = Task_OakSpeech_FadeOutRivalPic;
        }
        break;
    case 1: // NO
    case MENU_B_PRESSED:
        PlaySE(SE_SELECT);
        if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
            gTasks[taskId].func = Task_OakSpeech_FadeOutForPlayerNamingScreen;
        else
            gTasks[taskId].func = Task_OakSpeech_RepeatNameQuestion;
        break;
    }
}

static void Task_OakSpeech_FadeOutPlayerPic(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTrainerPicFadeState != 0)
    {
        ClearTrainerPic(taskId);
        if (tTimer != 0)
            tTimer--;
        else
            gTasks[taskId].func = Task_OakSpeech_FadeInRivalPic;
    }
}

static void Task_OakSpeech_FadeOutRivalPic(u8 taskId)
{
    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        ClearDialogWindowAndFrame(WIN_TEXTBOX, TRUE);
        CreateFadeInTask(taskId, 2);
        gTasks[taskId].func = Task_OakSpeech_ReshowPlayersPic;
    }
}

static void Task_OakSpeech_FadeInRivalPic(u8 taskId)
{
    ChangeBgX(2, 0, BG_COORD_SET);
    gTasks[taskId].tTrainerPicPosX = 0;
    gSpriteCoordOffsetX = 0;
    LoadTrainerPic(taskId, RIVAL_PIC);
    CreateFadeOutTask(taskId, 2);
    gTasks[taskId].func = Task_OakSpeech_AskRivalsName;
}

static void Task_OakSpeech_AskRivalsName(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTrainerPicFadeState != 0)
    {
        OakSpeechPrintMessage(gKantoOakSpeech_Text_WhatWasHisName, sOakSpeechResources->textSpeed);
        sOakSpeechResources->hasPlayerBeenNamed = TRUE;
        gTasks[taskId].func = Task_OakSpeech_MoveRivalDisplayNameOptions;
    }
}

static void Task_OakSpeech_ReshowPlayersPic(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    if (tTrainerPicFadeState != 0)
    {
        ClearTrainerPic(taskId);
        if (tTimer != 0)
        {
            tTimer--;
        }
        else
        {
            gTasks[taskId].tTrainerPicPosX = 0;
            gSpriteCoordOffsetX = 0;
            ChangeBgX(2, 0, BG_COORD_SET);
            if (gSaveBlock2Ptr->playerGender == MALE)
                LoadTrainerPic(taskId, MALE_PLAYER_PIC);
            else
                LoadTrainerPic(taskId, FEMALE_PLAYER_PIC);
            CreateFadeOutTask(taskId, 2);
            gTasks[taskId].func = Task_OakSpeech_LetsGo;
        }
    }
}

static void Task_OakSpeech_LetsGo(u8 taskId)
{
    if (gTasks[taskId].tTrainerPicFadeState != 0)
    {
        StringExpandPlaceholders(gStringVar4, gKantoOakSpeech_Text_LetsGo);
        OakSpeechPrintMessage(gStringVar4, sOakSpeechResources->textSpeed);
        gTasks[taskId].tTimer = 30;
        gTasks[taskId].func = Task_OakSpeech_FadeOutBGM;
    }
}

static void Task_OakSpeech_FadeOutBGM(u8 taskId)
{
    if (!IsTextPrinterActive(WIN_TEXTBOX))
    {
        if (gTasks[taskId].tTimer != 0)
        {
            gTasks[taskId].tTimer--;
        }
        else
        {
            FadeOutBGM(4);
            gTasks[taskId].func = Task_OakSpeech_SetUpExitAnimation;
        }
    }
}

// The exit: pokefirered fades the background and the platform to black, blends its BG player picture to white and
// scales BG2 down; here the player is a sprite, so Emerald's Birch speech exit does the same job: the picture tiles
// (BG palettes 0-3, 6-11, the text box keeps its own) and the platform fade to black while the sprite shrinks, then
// the sprite fades to white and CB2_NewGame takes over.
static void Task_OakSpeech_SetUpExitAnimation(u8 taskId)
{
    u8 spriteId = sOakSpeechResources->playerSpriteId;
    u32 fadePalettes = 0x0FCF;

    if (sOakSpeechResources->platformPalSlot < 16)
        fadePalettes |= 1 << (16 + sOakSpeechResources->platformPalSlot);
    BeginNormalPaletteFade(fadePalettes, 4, 0, 16, RGB_BLACK);
    if (spriteId != SPRITE_NONE)
    {
        gSprites[spriteId].oam.objMode = ST_OAM_OBJ_NORMAL;
        gSprites[spriteId].oam.affineMode = ST_OAM_AFFINE_NORMAL;
        gSprites[spriteId].affineAnims = sSpriteAffineAnimTable_PlayerShrink;
        InitSpriteAffineAnim(&gSprites[spriteId]);
        StartSpriteAffineAnim(&gSprites[spriteId], 0);
        gSprites[spriteId].data[0] = 0;
        gSprites[spriteId].callback = SpriteCB_MovePlayerDownWhileShrinking;
    }
    sOakSpeechResources->currentPage = 0; // the shrink timer
    gTasks[taskId].func = Task_OakSpeech_ShrinkPlayerPic;
}

static void SpriteCB_MovePlayerDownWhileShrinking(struct Sprite *sprite)
{
    u32 y;

    y = (sprite->y << 16) + sprite->data[0] + 0xC000;
    sprite->y = y >> 16;
    sprite->data[0] = y;
}

static void Task_OakSpeech_ShrinkPlayerPic(u8 taskId)
{
    sOakSpeechResources->currentPage++;
    if (sOakSpeechResources->currentPage == 40)
        PlaySE(SE_WARP_IN);
    if (!gPaletteFade.active && gTasks[taskId].tTimer == 0)
    {
        DestroyPlatformSprites(taskId); // faded to black by now
        gTasks[taskId].tTimer = 1;
    }
    if (sOakSpeechResources->playerSpriteId == SPRITE_NONE || gSprites[sOakSpeechResources->playerSpriteId].affineAnimEnded)
        gTasks[taskId].func = Task_OakSpeech_WaitForPlayerShrink;
}

static void Task_OakSpeech_WaitForPlayerShrink(u8 taskId)
{
    if (!gPaletteFade.active)
    {
        if (gTasks[taskId].tTimer == 0)
            DestroyPlatformSprites(taskId);
        if (sOakSpeechResources->playerSpriteId != SPRITE_NONE)
            gSprites[sOakSpeechResources->playerSpriteId].callback = SpriteCallbackDummy;
        BeginNormalPaletteFade(PALETTES_OBJECTS, 0, 0, 16, RGB_WHITEALPHA);
        gTasks[taskId].func = Task_OakSpeech_FadePlayerPicWhite;
    }
}

static void Task_OakSpeech_FadePlayerPicWhite(u8 taskId)
{
    if (!gPaletteFade.active)
        gTasks[taskId].func = Task_OakSpeech_FreeResources;
}

static void Task_OakSpeech_FreeResources(u8 taskId)
{
    FreeAllWindowBuffers();
    ResetAllPicSprites();
    Free(sOakSpeechResources);
    sOakSpeechResources = NULL;
    gTextFlags.canABSpeedUpPrint = FALSE;
    gSpriteCoordOffsetX = 0;
    SetMainCallback2(CB2_NewGame);
    DestroyTask(taskId);
}

// back from the naming screen (the player's or the rival's): rebuild the scene and ask "So your name is X?"
static void CB2_ReturnFromNamingScreen(void)
{
    u8 taskId;

    switch (gMain.state)
    {
    case 0:
        SetVBlankCallback(NULL);
        DmaFill16(3, 0, VRAM, VRAM_SIZE);
        DmaFill32(3, 0, OAM, OAM_SIZE);
        DmaFill16(3, RGB_BLACK, PLTT + sizeof(u16), PLTT_SIZE - sizeof(u16));
        ResetPaletteFade();
        ScanlineEffect_Stop();
        ResetSpriteData();
        FreeAllSpritePalettes();
        ResetAllPicSprites();
        break;
    case 1:
        ResetBgsAndClearDma3BusyFlags(0);
        InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
        SetBgTilemapBuffer(1, sOakSpeechResources->bg1TilemapBuffer);
        SetBgTilemapBuffer(2, sOakSpeechResources->bg2TilemapBuffer);
        ChangeBgX(1, 0, BG_COORD_SET);
        ChangeBgY(1, 0, BG_COORD_SET);
        ChangeBgX(2, 0, BG_COORD_SET);
        ChangeBgY(2, 0, BG_COORD_SET);
        break;
    case 2:
        SetGpuReg(REG_OFFSET_WIN0H, 0);
        SetGpuReg(REG_OFFSET_WIN0V, 0);
        SetGpuReg(REG_OFFSET_WININ, 0);
        SetGpuReg(REG_OFFSET_WINOUT, 0);
        SetGpuReg(REG_OFFSET_BLDCNT, 0);
        SetGpuReg(REG_OFFSET_BLDALPHA, 0);
        SetGpuReg(REG_OFFSET_BLDY, 0);
        break;
    case 3:
        FreeAllWindowBuffers();
        InitWindows(sWindowTemplates);
        DeactivateAllTextPrinters();
        LoadMessageBoxAndBorderGfx();
        LoadPalette(sIntroBg_Pal, BG_PLTT_ID(0), sizeof(sIntroBg_Pal));
        LoadPalette(GetTextWindowPalette(2) + 15, BG_PLTT_ID(0), PLTT_SIZEOF(1));
        break;
    case 4:
        LZ77UnCompVram(sOakSpeechBg_Tiles, (void *)BG_CHAR_ADDR(0));
        break;
    case 5:
        FillBgTilemapBufferRect_Palette0(1, 0, 0, 0, 30, 20);
        CopyToBgTilemapBuffer(1, sOakSpeechBg_Tilemap, 0, 0);
        FillBgTilemapBufferRect_Palette0(2, 0, 0, 0, 30, 20);
        CopyBgTilemapBufferToVram(1);
        CopyBgTilemapBufferToVram(2);
        break;
    case 6:
        taskId = CreateTask(Task_OakSpeech_ConfirmName, 0);
        gTasks[taskId].tTrainerPicPosX = -60;
        gSpriteCoordOffsetX = 60;
        ChangeBgX(2, 0xFFFFC400, BG_COORD_SET); // the picture sits 60 px right of its home position, as it did before the naming screen
        if (sOakSpeechResources->hasPlayerBeenNamed == FALSE)
        {
            if (gSaveBlock2Ptr->playerGender == MALE)
                LoadTrainerPic(taskId, MALE_PLAYER_PIC);
            else
                LoadTrainerPic(taskId, FEMALE_PLAYER_PIC);
        }
        else
        {
            LoadTrainerPic(taskId, RIVAL_PIC);
        }
        CreatePlatformSprites(taskId);
        gTasks[taskId].tNameNotConfirmed = TRUE;
        break;
    case 7:
        BeginNormalPaletteFade(PALETTES_ALL, 0, 16, 0, RGB_BLACK);
        SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_OBJ_1D_MAP | DISPCNT_OBJ_ON);
        ShowBg(0);
        ShowBg(1);
        ShowBg(2);
        IntrEnable(INTR_FLAG_VBLANK);
        SetVBlankCallback(VBlankCB_NewGameScene);
        gTextFlags.canABSpeedUpPrint = TRUE;
        SetMainCallback2(CB2_NewGameScene);
        return;
    }
    gMain.state++;
}

// ---------------------------------------------------------------------------------------------------------------------
// Sprites and pictures
// ---------------------------------------------------------------------------------------------------------------------

// The Nidoran♀ Oak shows. BUG-023: it must be the battle-style mon sprite (the decompressed picture in gMonSpritesGfxPtr's
// buffer, gMultiuseSpriteTemplate for an opponent position: front anims, gAffineAnims_BattleSpriteOpponentSide, the
// battler data layout), which is what pokeball.c's release / return callbacks and DoMonFrontSpriteAnimation are written
// for and what the trade scene gives them (trade.c LoadTradeMonPic); pokefirered's oak_speech builds its Nidoran the same
// way (MonSpritesGfxManager + gMultiuseSpriteTemplate). The first build used CreateMonPicSprite_Affine (Birch's Lotad), a
// pic sprite with heap frame images and its own data layout, and the fly-out's front animation crashed on it.
static void CreateNidoranFSprite(u8 taskId)
{
    u8 spriteId;

    AllocateMonSpritesGfx();
    HandleLoadSpecialPokePic_2(&gMonFrontPicTable[INTRO_SPECIES], gMonSpritesGfxPtr->sprites.ptr[B_POSITION_OPPONENT_LEFT], INTRO_SPECIES, 0);
    LoadCompressedSpritePalette(&gMonPaletteTable[INTRO_SPECIES]);
    SetMultiuseSpriteTemplateToPokemon(INTRO_SPECIES, B_POSITION_OPPONENT_LEFT);
    spriteId = CreateSprite(&gMultiuseSpriteTemplate, 96, 96, 1);
    gSprites[spriteId].callback = SpriteCallbackDummy;
    gSprites[spriteId].oam.priority = 1;
    gSprites[spriteId].invisible = TRUE;
    gTasks[taskId].tNidoranFSpriteId = spriteId;
}

// the Nidoran♀ and its ball are gone: free the sprite buffers of CreateNidoranFSprite
static void DestroyNidoranFSprite(u8 taskId)
{
    s16 *data = gTasks[taskId].data;

    DestroySprite(&gSprites[tNidoranFSpriteId]);
    DestroySprite(&gSprites[tPokeBallSpriteId]);
    FreeSpritePaletteByTag(INTRO_SPECIES);
    FreeMonSpritesGfx();
}

#define sBodySpriteId data[0]

static void SpriteCB_Pikachu(struct Sprite *sprite)
{
    sprite->y2 = gSprites[sprite->sBodySpriteId].animCmdIndex;
}

static void CreatePikachuSprites(u8 taskId)
{
    u8 spriteId;

    LoadCompressedSpriteSheet(&sPikachuIntro_Pikachu_SpriteSheets[PIKACHU_BODY_PLATFORM_LEFT]);
    LoadCompressedSpriteSheet(&sPikachuIntro_Pikachu_SpriteSheets[PIKACHU_EARS_PLATFORM_MIDDLE]);
    LoadCompressedSpriteSheet(&sPikachuIntro_Pikachu_SpriteSheets[PIKACHU_EYES_PLATFORM_RIGHT]);
    LoadSpritePalette(&sPikachuIntro_Pikachu_SpritePalette);
    spriteId = CreateSprite(&sPikachuIntro_Pikachu_SpriteTemplates[PIKACHU_BODY_PLATFORM_LEFT], 16, 17, 2);
    gSprites[spriteId].oam.priority = 0;
    gTasks[taskId].tPikachuPlatformSpriteId(PIKACHU_BODY_PLATFORM_LEFT) = spriteId;
    spriteId = CreateSprite(&sPikachuIntro_Pikachu_SpriteTemplates[PIKACHU_EARS_PLATFORM_MIDDLE], 16, 9, 3);
    gSprites[spriteId].oam.priority = 0;
    gSprites[spriteId].sBodySpriteId = gTasks[taskId].tPikachuPlatformSpriteId(PIKACHU_BODY_PLATFORM_LEFT);
    gSprites[spriteId].callback = SpriteCB_Pikachu;
    gTasks[taskId].tPikachuPlatformSpriteId(PIKACHU_EARS_PLATFORM_MIDDLE) = spriteId;
    spriteId = CreateSprite(&sPikachuIntro_Pikachu_SpriteTemplates[PIKACHU_EYES_PLATFORM_RIGHT], 24, 13, 1);
    gSprites[spriteId].oam.priority = 0;
    gSprites[spriteId].sBodySpriteId = gTasks[taskId].tPikachuPlatformSpriteId(PIKACHU_BODY_PLATFORM_LEFT);
    gSprites[spriteId].callback = SpriteCB_Pikachu;
    gTasks[taskId].tPikachuPlatformSpriteId(PIKACHU_EYES_PLATFORM_RIGHT) = spriteId;
}

#undef sBodySpriteId

static void DestroyPikachuSprites(u8 taskId)
{
    u8 i;

    for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
        DestroySprite(&gSprites[gTasks[taskId].tPikachuPlatformSpriteId(i)]);
    FreeSpriteTilesByTag(GFX_TAG_PIKACHU_EYES);
    FreeSpriteTilesByTag(GFX_TAG_PIKACHU_EARS);
    FreeSpriteTilesByTag(GFX_TAG_PIKACHU);
    FreeSpritePaletteByTag(PAL_TAG_PIKACHU);
}

// the platform under the pictures: three 32x32 sprites that slide with gSpriteCoordOffsetX
static void CreatePlatformSprites(u8 taskId)
{
    u8 spriteId;
    u8 i;

    LoadCompressedSpriteSheet(&sOakSpeech_Platform_SpriteSheet);
    LoadSpritePalette(&sOakSpeech_Platform_SpritePalette);
    sOakSpeechResources->platformPalSlot = IndexOfSpritePaletteTag(PAL_TAG_PLATFORM);
    for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
    {
        spriteId = CreateSprite(&sOakSpeech_Platform_SpriteTemplates[i], i * 32 + 88, 112, 1);
        gSprites[spriteId].oam.priority = 2;
        gSprites[spriteId].animPaused = TRUE;
        gSprites[spriteId].coordOffsetEnabled = TRUE;
        gTasks[taskId].tPikachuPlatformSpriteId(i) = spriteId;
    }
}

static void DestroyPlatformSprites(u8 taskId)
{
    u8 i;

    for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
    {
        if (gTasks[taskId].tPikachuPlatformSpriteId(i) != SPRITE_NONE)
            DestroySprite(&gSprites[gTasks[taskId].tPikachuPlatformSpriteId(i)]);
        gTasks[taskId].tPikachuPlatformSpriteId(i) = SPRITE_NONE;
    }
    FreeSpriteTilesByTag(GFX_TAG_PLATFORM);
    FreeSpritePaletteByTag(PAL_TAG_PLATFORM);
    sOakSpeechResources->platformPalSlot = 0xFF;
}

// Oak and the rival: pokefirered's 64x96 8bpp pictures on BG2 (8x12 tiles from VRAM 0x600 = 8bpp tile 24, drawn at
// tile (11, 2); palette 6-7). The player: Emerald's Brendan / May trainer sprite, centred on the same 64x96 box with
// its feet on the platform, semi-transparent so the alpha fades below apply to it too.
#define TRAINER_PIC_TILE_X 11
#define TRAINER_PIC_TILE_Y 2
#define TRAINER_PIC_TILES_W 8
#define TRAINER_PIC_TILES_H 12
#define TRAINER_PIC_FIRST_TILE 24
#define PLAYER_SPRITE_X 120
#define PLAYER_SPRITE_Y 80

static void LoadTrainerPic(u8 taskId, u8 whichPic)
{
    u16 *tilemap = GetBgTilemapBuffer(2);
    u32 x, y;
    u8 spriteId;

    switch (whichPic)
    {
    case MALE_PLAYER_PIC:
    case FEMALE_PLAYER_PIC:
        if (sOakSpeechResources->playerSpriteId == SPRITE_NONE)
        {
            // PS-116: the start region's player look (FireRed's Red / Leaf; was Emerald's Brendan / May)
            spriteId = CreateTrainerSprite(GetPlayerLookFrontPic(GetPlayerLook(), whichPic == MALE_PLAYER_PIC ? MALE : FEMALE),
                                           PLAYER_SPRITE_X, PLAYER_SPRITE_Y, 0, &gDecompressionBuffer[0]);
            gSprites[spriteId].callback = SpriteCallbackDummy;
            gSprites[spriteId].oam.priority = 1;
            gSprites[spriteId].oam.objMode = ST_OAM_OBJ_BLEND;
            gSprites[spriteId].coordOffsetEnabled = TRUE;
            sOakSpeechResources->playerSpriteId = spriteId;
        }
        gSprites[sOakSpeechResources->playerSpriteId].invisible = FALSE;
        return;
    case RIVAL_PIC:
        LoadPalette(sRival_Pal, BG_PLTT_ID(6), sizeof(sRival_Pal));
        LZ77UnCompVram(sRival_Tiles, (void *)(BG_CHAR_ADDR(0) + TRAINER_PIC_FIRST_TILE * 64));
        break;
    case OAK_PIC:
        LoadPalette(sOak_Pal, BG_PLTT_ID(6), sizeof(sOak_Pal));
        LZ77UnCompVram(sOak_Tiles, (void *)(BG_CHAR_ADDR(0) + TRAINER_PIC_FIRST_TILE * 64));
        break;
    default:
        return;
    }
    FillBgTilemapBufferRect_Palette0(2, 0, 0, 0, 32, 32);
    for (y = 0; y < TRAINER_PIC_TILES_H; y++)
    {
        for (x = 0; x < TRAINER_PIC_TILES_W; x++)
            tilemap[(TRAINER_PIC_TILE_Y + y) * 32 + TRAINER_PIC_TILE_X + x] = TRAINER_PIC_FIRST_TILE + y * TRAINER_PIC_TILES_W + x;
    }
    CopyBgTilemapBufferToVram(2);
}

static void ClearTrainerPic(u8 taskId)
{
    FillBgTilemapBufferRect_Palette0(2, 0, TRAINER_PIC_TILE_X, TRAINER_PIC_TILE_Y, TRAINER_PIC_TILES_W, TRAINER_PIC_TILES_H);
    CopyBgTilemapBufferToVram(2);
    if (sOakSpeechResources->playerSpriteId != SPRITE_NONE)
        gSprites[sOakSpeechResources->playerSpriteId].invisible = TRUE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Picture fades: alpha blend of BG2 (and the semi-transparent player sprite) against BG1; the platform sprites are
// shown or hidden halfway. "In" and "out" are pokefirered's names: CreateFadeInTask fades the picture OUT (its
// coefficient 16 -> 0), CreateFadeOutTask fades it IN.
// ---------------------------------------------------------------------------------------------------------------------

#define tParentTaskId data[0]
#define tBlendTarget1 data[1]
#define tBlendTarget2 data[2]
#define tFadeDelay    data[3]
#define tFadeTimer    data[4]

static void Task_SlowFadeIn(u8 taskId)
{
    u8 i;

    if (gTasks[taskId].tBlendTarget1 == 0)
    {
        gTasks[gTasks[taskId].tParentTaskId].tTrainerPicFadeState = 1;
        for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
            gSprites[gTasks[taskId].tPikachuPlatformSpriteId(i)].invisible = TRUE;
        DestroyTask(taskId);
    }
    else if (gTasks[taskId].tFadeTimer != 0)
    {
        gTasks[taskId].tFadeTimer--;
    }
    else
    {
        gTasks[taskId].tFadeTimer = gTasks[taskId].tFadeDelay;
        gTasks[taskId].tBlendTarget1--;
        gTasks[taskId].tBlendTarget2++;
        if (gTasks[taskId].tBlendTarget1 == 8)
        {
            for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
                gSprites[gTasks[taskId].tPikachuPlatformSpriteId(i)].invisible ^= TRUE;
        }
        SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(gTasks[taskId].tBlendTarget1, gTasks[taskId].tBlendTarget2));
    }
}

static void CreateFadeInTask(u8 taskId, u8 delay)
{
    u8 taskId2;
    u8 i;

    SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG2 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_BG1 | BLDCNT_TGT2_OBJ);
    SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(16, 0));
    SetGpuReg(REG_OFFSET_BLDY, 0);
    gTasks[taskId].tTrainerPicFadeState = 0;
    taskId2 = CreateTask(Task_SlowFadeIn, 0);
    gTasks[taskId2].tParentTaskId = taskId;
    gTasks[taskId2].tBlendTarget1 = 16;
    gTasks[taskId2].tBlendTarget2 = 0;
    gTasks[taskId2].tFadeDelay = delay;
    gTasks[taskId2].tFadeTimer = delay;
    for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
        gTasks[taskId2].tPikachuPlatformSpriteId(i) = gTasks[taskId].tPikachuPlatformSpriteId(i);
}

static void Task_SlowFadeOut(u8 taskId)
{
    u8 i;

    if (gTasks[taskId].tBlendTarget1 == 16)
    {
        if (!gPaletteFade.active)
        {
            gTasks[gTasks[taskId].tParentTaskId].tTrainerPicFadeState = 1;
            DestroyTask(taskId);
        }
    }
    else if (gTasks[taskId].tFadeTimer != 0)
    {
        gTasks[taskId].tFadeTimer--;
    }
    else
    {
        gTasks[taskId].tFadeTimer = gTasks[taskId].tFadeDelay;
        gTasks[taskId].tBlendTarget1 += 2;
        gTasks[taskId].tBlendTarget2 -= 2;
        if (gTasks[taskId].tBlendTarget1 == 8)
        {
            for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
                gSprites[gTasks[taskId].tPikachuPlatformSpriteId(i)].invisible ^= TRUE;
        }
        SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(gTasks[taskId].tBlendTarget1, gTasks[taskId].tBlendTarget2));
    }
}

static void CreateFadeOutTask(u8 taskId, u8 delay)
{
    u8 taskId2;
    u8 i;

    SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT1_BG2 | BLDCNT_EFFECT_BLEND | BLDCNT_TGT2_BG1 | BLDCNT_TGT2_OBJ);
    SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(0, 16));
    SetGpuReg(REG_OFFSET_BLDY, 0);
    gTasks[taskId].tTrainerPicFadeState = 0;
    taskId2 = CreateTask(Task_SlowFadeOut, 0);
    gTasks[taskId2].tParentTaskId = taskId;
    gTasks[taskId2].tBlendTarget1 = 0;
    gTasks[taskId2].tBlendTarget2 = 16;
    gTasks[taskId2].tFadeDelay = delay;
    gTasks[taskId2].tFadeTimer = delay;
    for (i = 0; i < NUM_PIKACHU_PLATFORM_SPRITES; i++)
        gTasks[taskId2].tPikachuPlatformSpriteId(i) = gTasks[taskId].tPikachuPlatformSpriteId(i);
}

#undef tParentTaskId
#undef tBlendTarget1
#undef tBlendTarget2
#undef tFadeDelay
#undef tFadeTimer

// ---------------------------------------------------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------------------------------------------------

static void PrintNameChoiceOptions(u8 taskId, u8 hasPlayerBeenNamed)
{
    s16 *data = gTasks[taskId].data;
    const u8 *const *textPtrs;
    u8 i;

    tMenuWindowId = AddWindow(&sWindowTemplate_Names);
    PutWindowTilemap(tMenuWindowId);
    DrawStdFrameWithCustomTileAndPalette(tMenuWindowId, TRUE, STD_FRAME_BASE_TILE, STD_FRAME_PALETTE);
    FillWindowPixelBuffer(tMenuWindowId, PIXEL_FILL(1));
    AddTextPrinterParameterized(tMenuWindowId, FONT_NORMAL, gKantoOtherText_NewName, 8, 1, TEXT_SKIP_DRAW, NULL);
    if (hasPlayerBeenNamed == FALSE)
        textPtrs = gSaveBlock2Ptr->playerGender == MALE ? sMaleNameChoices : sFemaleNameChoices;
    else
        textPtrs = sRivalNameChoices;
    for (i = 0; i < NUM_NAME_CHOICES_SHOWN; i++)
        AddTextPrinterParameterized(tMenuWindowId, FONT_NORMAL, textPtrs[i], 8, 16 * (i + 1) + 1, TEXT_SKIP_DRAW, NULL);
    InitMenuNormal(tMenuWindowId, FONT_NORMAL, 0, 1, 16, NUM_NAME_CHOICES_SHOWN + 1, 0);
    CopyWindowToVram(tMenuWindowId, COPYWIN_FULL);
}

// the player's default name is a random preset (the naming screen starts from it), the rival's the chosen preset
static void GetDefaultName(u8 hasPlayerBeenNamed, u8 rivalNameChoice)
{
    const u8 *src;
    u8 *dest;
    u8 i;

    if (hasPlayerBeenNamed == FALSE)
    {
        if (gSaveBlock2Ptr->playerGender == MALE)
            src = sMaleNameChoices[Random() % ARRAY_COUNT(sMaleNameChoices)];
        else
            src = sFemaleNameChoices[Random() % ARRAY_COUNT(sFemaleNameChoices)];
        dest = gSaveBlock2Ptr->playerName;
    }
    else
    {
        if (rivalNameChoice >= ARRAY_COUNT(sRivalNameChoices))
            rivalNameChoice = 0;
        src = sRivalNameChoices[rivalNameChoice];
        dest = gSaveBlock2Ptr->rivalName;
    }
    for (i = 0; i < PLAYER_NAME_LENGTH && src[i] != EOS; i++)
        dest[i] = src[i];
    for (; i < PLAYER_NAME_LENGTH + 1; i++)
        dest[i] = EOS;
}

#undef tState
#undef tTrainerPicPosX
#undef tTrainerPicFadeState
#undef tTimer
#undef tNidoranFSpriteId
#undef tBlendTarget
#undef tPokeBallSpriteId
#undef tPikachuPlatformSpriteId
#undef tMenuWindowId
#undef tTextboxWindowId
#undef tNameNotConfirmed
