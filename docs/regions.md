| NPC sprites, rival, bedroom PC (PS-100) | `RegionInfo.objectPaletteSet`, `getRivalName`, `bedroomPcOffScript` | The NPC palette set the region's sprites were drawn for; the name `{RIVAL}` expands to (NULL: May / Brendan by gender; Kanto: `Kanto_GetRivalName`, the name entered in Oak's speech, `gSaveBlock2Ptr->rivalName`); the script the bedroom PC runs when turned off. |
| New game (PS-104) | `RegionInfo.newGameDescription`, `startNewGameIntro`, `newGameScript`, `newGameFieldCallback`, `newGameMap/X/Y` | NEW GAME opens a region chooser (`src/main_menu.c`): one entry per region with a `startNewGameIntro` (Hoenn: `MainMenu_StartBirchSpeech`, Kanto: `Kanto_StartNewGameOakSpeech` in `src/kanto_oak_speech.c`), with the description as second line. The choice is saved as `gSaveBlock2Ptr->startRegion` (save format 5). `NewGameInitData()` warps to the start region's `newGameMap` and runs **every** region's `newGameScript` (Hoenn's `EventScript_ResetAllMapFlags`, Kanto's generated `KantoEventScript_ResetAllMapFlags`), so a player who sails to another region later finds its hide flags and scene vars at new-game defaults; `CB2_NewGame` uses the start region's field callback (Hoenn: the truck; NULL: a plain fade from black). |
# Regions (PS-071)

Pokémon Spectrum can hold several regions next to Hoenn. Hoenn is region 0 and keeps every
value it had in Emerald (map sections, flags, scripts, Fly table). Every other region is an
entry in the **region table** (`src/region.c`, `sRegions[]`, types in `include/region.h`,
ids in `include/constants/regions.h`) plus ordinary map data.

This file is the checklist for adding one. Regions are either the user's own designs, built in
Porymap, or map data imported mechanically from a pret GBA decomp (user decision 2026-11-21, epic
PS-093: Kanto from `pokefirered`, see "Kanto" below). Story content (NPCs, trainers, items,
dialogue) is never imported.

## What the engine does per region

| Feature | Where | Notes |
|---|---|---|
| Map sections (`MAPSEC_*`) | `src/data/region_map/region_map_sections.json` | 16-bit ids. Hoenn: 0x00-0xD5 (unchanged). Other regions start at `MAPSEC_REGIONS_START` (0x100). |
| Region map (Fly, PokéNav, Pokémon Center wall map) | `RegionInfo.mapLayout`, `mapTilesLZ`, `mapTilemapLZ`, `mapPalette` | The layout says which section each of the 28x15 cursor cells belongs to; the tilemap is the picture behind it. |
| Fly spots | `RegionInfo.flySpots[]` | `{ mapSecId, healLocation, visitedFlag }`. The flag unlocks the spot and marks the region as visited. Hoenn keeps Emerald's tables in `region_map.c` (`flySpots = NULL`). |
| Region switching | `region_map.c` (`SwitchRegionMapRegion`) | With more than one region visited, L/R on the full (zoomed-out) map shows the previous/next visited region. Fly map: line 2 of the name window shows `{L}{R} <region>`. PokéNav: the help bar says `{L}{R}REGION`. Wall map: the title names the region. |
| PokéNav map | `RegionInfo.hasPokenavMap` | FALSE: the PokéNav opens on the nearest visited region that has a map. City zoom pictures exist for Hoenn only; other regions show the section name. |
| Map name popups | `RegionInfo.popupTheme` | One `MAPPOPUP_THEME_*` per region (Hoenn keeps its per-section table). |
| Badges | `RegionInfo.firstBadgeFlag` | 8 consecutive flags. Hoenn: `FLAG_BADGE01..08`. Regions 2 and 3: `FLAG_BADGE09..16` and `FLAG_BADGE17..24` (`REGION_FLAGS_START` block in `constants/flags.h`). The trainer card's badge page (PS-110, page 2) has one row per region in generation order (KANTO, JOHTO, HOENN: `sBadgePageRows` in `src/trainer_card.c`, with each row's badge sheet, palette slot and BG3 tiles; JOHTO is a placeholder row with no badges until the region exists); its heading names the start region (HOME; no front page shows it, PS-111). Another player's card carries HOME and every region's badges on every path: the PS-042 multiplayer message and the cable card (Cable Club, START menu while linked, and Union Room: the link card's `filler`, PS-111; self-test `trainer card over the virtual cable`, PS-117). A new region needs a row there, and `MP_CARD_REGION_COUNT` in `include/mp/mp.h` (a protocol bump: partners' cards carry one badge mask per region). |
| Met locations | `RegionInfo.metLocation` | See below. |
| Region transit | `sRegionTransitDestinations[]` in `src/region.c`, `data/scripts/region_transit.inc` | Ferry/train helper for scripts. |
| Multiplayer | `src/mp/mp_presence.c` `sMapGroupSizes` | Presence keys on map group/num; one table entry per new map group. See `docs/multiplayer/design.md`, "Regions". |
| Pokédex (PS-109) | `RegionInfo.regionalDex` (`struct RegionalDexInfo`, `include/pokedex.h`) | The regional Pokédex of a game **started** in the region (`gSaveBlock2Ptr->startRegion`, not the region the player is in): Hoenn `gRegionalDex_Hoenn` (Emerald's HOENN dex), Kanto `gRegionalDex_Kanto` (FRLG's KANTO dex, national numbers 1..151, `DEX_MODE_KANTO`); NULL: Hoenn's. Until the National Pokédex is enabled it is the dex the Pokédex lists and counts, the number on the summary screen, the trade gate (`IsSpeciesInRegionalDex`), the trainer card count and star and the CONTINUE / save boxes; after that it is the MODE screen's regional row and the label next to the first SEEN / OWN counts (`seenOwnLabelAnim`, a sprite in `graphics/pokedex/interface.png`). Birch's rating (PC, PokéNav) always rates the Hoenn dex. A new regional dex: a `RegionalDexInfo` in `src/pokedex.c`, a `DEX_MODE_*` value, mode texts in `src/strings.c`, a label sprite. |
| Ghosts (PS-114) | `RegionInfo.ghostMaps` (`struct RegionGhostMaps`, `include/region.h`) | Haunted maps and the item that unveils their ghosts (pokefirered's Pokémon Tower and SILPH SCOPE): without the item in the bag every wild battle there is a ghost battle (an unidentified GHOST that cannot be fought or caught; the player can only flee), and the Tower Marowak (`KantoStartMarowakBattle`) is unveiled only with it (`IsHauntedMapWithoutUnveilItem`, `PlayerHasGhostUnveilItem`). NULL: no ghosts (Hoenn). |
| Credits (PS-115) | `RegionInfo.startCredits` (`include/region.h`) | What follows the Hall of Fame screen when the Hall of Fame happened in the region (`StartCredits`, `src/hall_of_fame.c`, called after the screen saved the game). Kanto: `KantoCredits_SetWarpsToRollCredits` (`src/kanto_credits.c`), FireRed's post-Hall-of-Fame scene at Indigo Plateau (the imported map script) and FireRed's credits over the Kanto maps (`KantoDoCredits`, ending in a soft reset like Emerald's); NULL: Emerald's credits (`CB2_StartCreditsSequence`). |
| Player look (PS-116) | `RegionInfo.playerLook` (`struct RegionPlayerLook`, `include/region.h`) | How the player of a game **started** in the region looks, in every region, for the whole game (`GetPlayerLook()`, `gSaveBlock2Ptr->startRegion`): the overworld sprite of every avatar state (on foot / running, both bikes, surfing, underwater, field move, fishing, watering), the NPC-palette sprite (cable car, naming screen, interview screen), the decorating and contest sprites, the battle back picture (ball throw included), the front picture's facility class (trainer card, Hall of Fame, the professor's speech, Pokédex size screen, Battle Dome, Elite Four mugshots, in-game partner battles), the Fly / PokéNav map head and the multiplayer avatar style (`MP_AVATAR_STYLE_*`: remote avatars, link battle pictures through `LinkPlayer.lp_field_2`, trainer cards through their start region). Kanto: FireRed's Red / Leaf (pokefirered's sprites copied by `tools/kanto_import`, `OBJ_EVENT_GFX_KANTO_RED_*` / `_GREEN_*`; PS-118: the diving and watering sprites FireRed lacks are hand-made from Emerald's Brendan / May poses, `graphics/object_events/pics/people/kanto_player/`, at fixed ids from `OBJ_EVENT_GFX_KANTO_PLAYER_FIRST`); NULL: Emerald's Brendan / May (Hoenn). A new look needs a new `MP_AVATAR_STYLE_*` (a protocol bump). |
| Battle music (PS-106) | `RegionInfo.battleMusic` (`struct RegionBattleMusic`, `include/region.h`) | The region's wild / trainer battle and victory themes, per-class overrides (gym leader, Elite Four, Champion) and the "trainer spotted you" theme per `TRAINER_ENCOUNTER_MUSIC_*`, for every battle in the region that is not a link / recorded, Frontier, Trainer Hill, e-Reader, secret base or Kyogre / Groudon / Regi battle (`GetRegionBattleMusic`, `GetRegionTrainerEncounterMusic`). Kanto: FireRed's (`MUS_RG_*`, as pokefirered chooses them); NULL: Emerald's (Hoenn). |

### Met locations (u8 in the save)

A Pokémon's met location and the TV show locations are one byte in the save, so they cannot
hold a section id above 0xFF. Rule (`GetMetLocationForMapSec`, `region.c`):

- Hoenn maps store the map section itself (all below 0xD6), as before.
- A map of any other region stores the region's **alias**: `RegionInfo.metLocation`, a value
  in `METLOC_REGION_START..METLOC_REGION_END` (0xD6-0xFC, one per region). `GetMapName()`
  shows the region's name for it, so the summary screen reads "met in KANTO" rather than
  the exact town. 0xFD-0xFF stay the `METLOC_*` specials.
- Writers must go through `GetCurrentMetLocation()` / `GetMetLocationForMapSec()`, never store
  `gMapHeader.regionMapSectionId` in a u8 (pokemon.c, egg_hatch.c, tv.c do).

## Add a region: checklist

1. **Id.** `include/constants/regions.h`: add `REGION_<NAME>` before `REGIONS_COUNT`, bump the count.
2. **Map sections.** `src/data/region_map/region_map_sections.json`: append the region's sections
   after the existing ones (after `MAPSEC_NONE`; Kanto's generated ones come last). The first section of the
   first non-Hoenn region carries `"value": "0x100"`; later ones just follow. `x`, `y`, `width`,
   `height` are the section's cell(s) on **that region's** map. The build regenerates
   `include/constants/region_map_sections.h` and `gRegionMapEntries`.
3. **Maps.** Porymap: new maps with `"region_map_section": "MAPSEC_<...>"`, in a new map group
   (`data/maps/map_groups.json`, e.g. `gMapGroup_<Name>`), layouts in `data/layouts/layouts.json`.
   Add `.include "data/maps/<Map>/scripts.inc"` lines to `data/event_scripts.s`.
4. **Flags.** Each town that can be flown to needs a visited flag (`setflag` in the map's
   `ON_TRANSITION` script, like Hoenn's towns). Append new flags to the `REGION_FLAGS_START`
   block in `include/constants/flags.h`; never renumber Hoenn's.
5. **Heal locations.** `src/data/heal_locations.json`: one `HEAL_LOCATION_*` per Fly spot
   (and per Pokémon Center).
6. **Region map picture.** A 64x64 byte tilemap (`graphics/pokenav/region_map/<name>_map.bin`,
   8-bit tile indices into `map.png`'s 233 tiles; the Hoenn picture is `map.bin`). Own tiles and
   palette are possible: point `mapTilesLZ`/`mapPalette` at them (8bpp tiles, 3 palettes from
   `BG_PLTT_ID(7)`). Tile 0x0D is Hoenn's inland town marker, 0x00 is open sea.
7. **Layout.** A `[REGION_MAP_HEIGHT][REGION_MAP_WIDTH]` array of `MAPSEC_*` (`MAPSEC_NONE`
   for empty cells), like the generated `src/data/region_map/kanto_region.h`. It must agree
   with the `x`/`y` in step 2: cell `(x, y)` of the layout is drawn on tile `(x + 1, y + 2)` of the
   picture's tilemap (`MAPCURSOR_X_MIN` / `Y_MIN` in `src/region_map.c`).
8. **Table entry.** `src/region.c` `sRegions[REGION_<NAME>]`: name (up to 10 characters fit
   the Fly window line), `mapSecStart`/`mapSecEnd`, `metLocation` (next free alias:
   `METLOC_REGION_START + n`), layout, graphics, Fly spots, `hasPokenavMap`, `popupTheme`,
   `firstBadgeFlag`, `objectPaletteSet`, `getRivalName`, `bedroomPcOffScript`; to start a game there (PS-104):
   `newGameDescription`, `startNewGameIntro` (the professor's speech, ending in `CB2_NewGame`), `newGameScript`
   (its new-game flags / vars, run for every region on every new game), `newGameFieldCallback`, `newGameMap/X/Y`, `regionalDex` (PS-109: the Pokédex a game started there has); `battleMusic` (PS-106: its battle, victory and encounter music, NULL = Emerald's); `ghostMaps` (PS-114: haunted maps and their unveiling item, NULL = none); `startCredits` (PS-115: what follows its Hall of Fame screen, NULL = Emerald's credits); `playerLook` (PS-116: how a player who started there looks, NULL = Brendan / May);
   a third startable region also needs a third window in `src/main_menu.c` (`REGION_MENU_MAX_ENTRIES`).
9. **Transit.** Add the region's hub(s) to `sRegionTransitDestinations[]` and give a ferry/train
   NPC the script from `data/scripts/region_transit.inc` (example in the file).
10. **Multiplayer.** `src/mp/mp_presence.c`: append `MP_GROUP_SIZE(<last map of the group>)` and
    `MP_CHECK_GROUP(<index>, ...)` for the new map group (the build fails until you do).
11. **Badges.** Gym scripts `setflag FLAG_BADGE<nn>_GET` from the region's block. Field moves
    (Surf, Fly, ...) still check Hoenn's badges; a per-region rule is future work.
12. Build through CI, then check: map popups, the wall map, Fly to and from the region (L/R),
    PokéNav map, trainer card, and two players seeing each other there.

## Kanto (PS-093, imported from pret/pokefirered)

`REGION_KANTO` is region 1: every Kanto map of FireRed/LeafGreen (PS-095: 256 maps in 29 groups,
180 layouts, 51 tilesets, 53 map sections, 11 Fly spots, 13 heal locations; the Sevii Islands,
FRLG's link rooms, Navel Rock / Birth Island and the Trainer Tower are left out, see
`tools/kanto_import/maps_ps095.txt`). The maps are **map data** (epic PS-093); the story (epic PS-099:
pokefirered's NPCs, signs, items, triggers, map scripts and text, translated mechanically by
`kanto_import.pl --events`) is imported too: PS-100 proved it on Pallet Town, Route 1, Viridian City and
their interiors (`tools/kanto_import/maps_ps094.txt`), PS-105 imported every map (`--events maps_ps095.txt`):
every NPC, trainer, sign, hidden item and trigger of Kanto, with pokefirered's Rock Smash rocks, cut trees
and Strength boulders as Emerald's field-move objects (PS-096) and the two sailors of the boat as extras.
FRLG-only systems are stubs and the real ports (Marowak ghost, S.S. Anne departure, credits, ...) are PS-107 (the Route 5 Day Care
is ported: its own save slot, PS-105 round 2); Kanto trainers show FireRed's own front pictures and classes (TEAM ROCKET, BOSS, RIVAL, ...; PS-106, `tools/kanto_import/README.md`).
The imported story lives in its own namespace (`FLAG_KANTO_*`, `VAR_KANTO_*`, `TRAINER_KANTO_*`,
`OBJ_EVENT_GFX_KANTO_*`, `Kanto*` labels and specials; the Kanto badges are `FLAG_BADGE09..16_GET`),
with pokefirered's sprites and NPC palettes (u16 graphics ids, `RegionInfo.objectPaletteSet`), its
rival name `{RIVAL}` = the name chosen in Oak's speech, GREEN until then (`RegionInfo.getRivalName`, PS-104) and FRLG-only systems stubbed
(`tools/kanto_import/specials.tsv`, `src/kanto_specials.c`). Wild Pokémon are FireRed's (PS-097:
`tools/kanto_import/kanto_encounters.pl` writes FireRed's 66 Kanto tables, grass, caves, water,
fishing and rock smash, into `src/data/wild_encounters.json`; LeafGreen's tables are not used). The
FRLG tilesets animate (PS-096: pokefirered's frames and callbacks), its doors animate (PS-098) and
its FRLG-only metatile mechanics are in the engine under their FRLG behaviour names: directional
stair warps (PS-098), spinner tiles, the cycling road's pull and the rock stairs (PS-096). Seafoam's
current and the Strength switches are scripts in pokefirered and are not imported (the water is
plain, the switch plain floor; `tools/kanto_import/behaviors.tsv` says why).

**Generated** by `tools/kanto_import/kanto_import.pl` from a pokefirered checkout (README in that
directory): maps `data/maps/Kanto*`, layouts `data/layouts/Kanto*`, tilesets
`data/tilesets/*/kanto_*` (re-packed to Emerald's 512-tile / 512-metatile / 6-palette primary
split, see the card PS-094) with their entries between the `KANTO_IMPORT` markers of
`src/data/tilesets/{graphics,metatiles,headers}.h` (so Porymap lists `gTileset_Kanto*`), the
`MAPSEC_KANTO_*` sections, `HEAL_LOCATION_KANTO_*`, the `FLAG_VISITED_KANTO_*` block in
`constants/flags.h`, the `gMapGroup_Kanto*` groups, `src/data/region_map/kanto_region.h` (layout,
Fly spots, section range) and `src/mp/kanto_mp_groups.h`. The Kanto picture
(`graphics/pokenav/region_map/kanto_map.{png,pal,bin}`) is converted from pokefirered's region map
by `tools/kanto_import/kanto_region_map.pl`. Edit the converter, its tables or its `extras/`, never
the output; re-run both scripts after a change.

**Hand-written**: the table entry in `src/region.c` (picture, `hasPokenavMap = TRUE`, popup theme,
badges 9-16), `REGION_KANTO` in `constants/regions.h`, the marker hooks listed in the converter's
README, and the boat: `sRegionTransitDestinations[]` holds one harbour per region, Slateport City's
ferry terminal and Vermilion City's S.S. ANNE pier. The sailor in Slateport's harbour
(`data/maps/SlateportCity_Harbor/scripts.inc`) sails to Vermilion once `FLAG_SYS_GAME_CLEAR` is
set (Hoenn's Hall of Fame); the sailor on Vermilion's pier (`tools/kanto_import/extras/`) always
sails back to Slateport. Both use `data/scripts/region_transit.inc`.

**Region map.** The sections keep pokefirered's cell coordinates: towns and routes sit on the 22x15
cursor grid as in FRLG; dungeons and indoor-only sections are off the grid but carry the cell of
FRLG's dungeon icon or of the map that leads into them, so the cursor opens where the player is
(the name shown is the dungeon's, moving the cursor shows the route's). Fly spots: the eleven towns
with a heal location (every Pokémon Center town, Pallet Town and the Indigo Plateau), each with a
visited flag set by its `ON_TRANSITION`. `kanto_region_map.pl` places FRLG's picture so that each
cursor cell covers the same piece of the picture as in FRLG (FRLG tile `(gx + 4, gy + 4)` lands on
Emerald's `(gx + 1, gy + 2)`), without FRLG's frame and buttons; 172 8bpp tiles and 25 colours.

## Flag space note

The `REGION_FLAGS_START` block lives in the system-flag extension that PS-070 (save expansion) added
(`SYSTEM_FLAGS_EXT_START`, 0xE00..0xFFF), inside the saved flag space, so region badges and the
Kanto visited flags are saved like any other flag. A compile-time check in `constants/flags.h` keeps the
block inside that range.
