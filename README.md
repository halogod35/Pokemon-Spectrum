# Pokémon Spectrum

A native PC port of Pokémon Emerald with online multiplayer: everyone plays their own save, and you see each other in the world.

## Controls

**Game buttons**

| Key | GBA button |
|---|---|
| Arrow keys | D-pad |
| Z | A |
| X | B |
| Enter | Start |
| \ (backslash) | Select |
| **A** | **L** |
| **S** | **R** |

**Extra PC keys**

| Key | What it does |
|---|---|
| **Space** (hold) | Fast-forward, 5× speed while held |
| **Ctrl+P** | Pause / unpause |
| **Ctrl+R** | Soft reset (restart the game) |
| **F3** | Network overlay: upload/download, ping, packet loss, audio queue |
| **Alt+Enter** or double-click | Borderless fullscreen on / off |
| Ctrl+V | Paste an IP address on the Join Game screen |
| Backspace | Delete a character on the Join Game screen |

You can resize the window and the picture scales with it. In fullscreen the picture keeps its shape, with black bars at the sides. The mouse pointer hides when the mouse is still over the game for a few seconds.

**Xbox-style controller**

| Controller | GBA button |
|---|---|
| A | A |
| **X** | B (not the controller's B button) |
| Start | Start |
| Back | Select |
| LB / RB | L / R |
| D-pad or left stick | D-pad |

On Windows the game uses XInput, which Windows Vista and later have built in. On Windows XP, or on a Windows without the DirectX runtime, installing the [DirectX End-User Runtime (June 2010)](https://www.microsoft.com/en-us/download/details.aspx?id=8109) adds `xinput1_3.dll`. On Linux, and on a Windows without XInput, the game uses SDL's game-controller support instead, which knows most pads (Xbox, PlayStation, 8BitDo, Switch Pro) over USB and Bluetooth. The console prints `Controllers: … connected` when a pad is found; a pad it reports as having no mapping can be given one through the `SDL_GAMECONTROLLERCONFIG` environment variable.

**Changing the controls**

The first time the game starts, it creates `pokemon-spectrum.ini` next to the game's exe file. Open it in any text editor, change the keys or controller buttons, save, and restart the game:

```ini
[keyboard]
A           = Z, J
B           = X, K
FastForward = Space

[controller]
B           = B
FastForward = RT
```

- A button can have several keys, separated by commas. `None` leaves it unbound.
- Keyboard keys use SDL key names: `Z`, `Return`, `Space`, `Left Shift`, `Keypad 8`, `F1`, and so on. The file lists more.
- Controller inputs: `A B X Y LB RB LT RT Start Back LS RS`, the D-pad (`DPadUp` …), and the left stick (`StickUp` …).
- Delete the file to get the default controls back.
- The hotkeys (Ctrl+R, Ctrl+P, F3, Alt+Enter) can't be changed.

## New features

What this game does that a Gen 3 cartridge or emulator doesn't.

### Multiplayer: play together on single-player saves

Each player runs the whole game on their own save file, like Diablo 2. The network only shares where everyone is and what they're doing, so nothing from another player ever ends up in your save except a trade you agreed to.

- **Host or join** from **MULTIPLAYER** on the title menu, after choosing your save. The host opens UDP port 27500 and the screen shows the address friends should enter. Joining is by IP address, typed or pasted with Ctrl+V. Up to 4 players. To play over the internet, the host forwards UDP port 27500 on their router, or everyone uses a LAN or VPN.
- **See each other.** Other players walk around on your map as avatars, through doors, over ledges, during cutscenes and menus. You get "joined" and "left" notices in the field.
- **Interact.** Walk up to a player and press A: view their trainer card or Pokémon, or ask them to trade, battle, or mix records. Trades and single or double battles run over a simulated link cable, several times faster than the original. Both saves commit a trade together, and a trade interrupted by a crash or disconnect is recovered. Mixing records is the Record Corner exchange: it brings the other player's secret base, TV shows, and the rest of what Emerald mixes onto your save.
- **Players list.** START → PLAYERS shows everyone's name, location, and badges, and holds LEAVE GAME. Leaving keeps you playing offline on the same save.
- **Dropouts.** A lost connection reconnects by itself for about half a minute; the others see "lost signal" and "reconnected".
- Pause and fast-forward are switched off while you're in a trade or battle, because the other player's game runs in step with yours.
- Everyone needs the same version to play together.

### Mystery Gift

The four event tickets can be received in the game, the way the original Wireless Adapter events worked. Nothing is downloaded; the distribution runs inside the game.

1. Get the Pokédex, then answer the questionnaire at a Poké Mart counter with the phrase **LINK TOGETHER WITH ALL** and save. MYSTERY GIFT appears on the title menu.
2. MYSTERY GIFT → Wonder Cards → Wireless Communication. You receive a Wonder Card and the game saves.
3. Go upstairs in any Pokémon Center and talk to the man in green. He hands over the ticket.
4. Come back for the next card: the Eon Ticket (Southern Island, Latias or Latios), then the Aurora Ticket (Birth Island, Deoxys in its Normal forme, see below), the Mystic Ticket (Navel Rock, Lugia and Ho-Oh), and the Old Sea Map (Faraway Island, Mew). One card at a time, as in the original.
5. After the Hall of Fame, the ferry attendant at Lilycove Harbor takes you to the islands.

The card texts are our own; the islands, the ferry, and the man's dialogue are the game's.

### Deoxys formes

Deoxys has all four formes. The Birth Island Deoxys is the Normal forme (Emerald's own Deoxys was locked to the Speed forme). After the Hall of Fame, Prof. Cozmo in Fallarbor Town returns the Meteorite you once gave him; if you never gave it to him, you still have it. Use the METEORITE from the Bag (Key Items) on Deoxys to cycle Normal → Attack → Defense → Speed → Normal. Each forme has its own stats and its own level-up moves, taken from the game it came from (Ruby/Sapphire, FireRed, LeafGreen, Emerald); the Move Reminder in Fallarbor teaches the current forme's list. The Attack and Defense sprites are FireRed's and LeafGreen's; Prof. Cozmo's two new lines are our own.

### Real-time clock, berries and day and night

The game follows your PC's clock, the way the battery clock in a cartridge did. The wall clock you set in your bedroom at the start is the game's time, and it starts at the PC's time, so just confirming it keeps the game in step with the real world. A game started in Kanto has no wall clock: its clock starts at the PC's time on its own.

- **Berries grow while the game is closed.** Plant them, come back tomorrow.
- **Daily events** happen once per real day: the Lilycove lottery, the Berry Master's wife, the shoal cave tides, and the rest.
- **Day and night.** Outdoors the world is tinted by the time of day: a soft morning from 4:00, normal daylight from 10:00, an orange evening from 17:00, and a dark blue night from 20:00, blending smoothly between them. Indoors, caves, battles, and menus are untouched. Switch it off with **DAY/NIGHT** in the Options menu.
- **Fix a save's clock.** On the title screen hold B+Select+Left to open the clock-reset screen and set the save's clock; use it if the game's time drifted from the real one. Setting a time there also starts the clock on a save that never had one.

### Options

The Options menu scrolls: seven rows at a time, with arrows on the frame when there is more above or below. Two rows are new:

- **DAY/NIGHT ON/OFF** turns the day and night tinting off (see above).
- **RANDOM CALLS ON/OFF** stops the random Match Call chatter from registered trainers; calls that are part of the story still come through.

### Summary screen

- **Hidden stats.** A Pokémon's summary has a fifth page, HIDDEN STATS, after CONTEST MOVES: press Right once more to see its effort values (EVs) on top and its individual values (IVs) below.

### Back to the title screen

- **EXIT** in the START menu asks for confirmation and returns to the title screen without closing the game. Anything not saved is lost; CONTINUE picks up from your last save.

### Kanto

- **Start in Kanto.** NEW GAME asks where your story starts: **HOENN** (Professor Birch, Littleroot Town, as always) or **KANTO**. Kanto opens with Professor Oak's speech from FireRed: you name yourself and your rival, then wake up in your bedroom in Pallet Town. A game started in Kanto has FireRed's **KANTO Pokédex** (the 151 Kanto Pokémon) instead of Hoenn's.
- **FireRed's story.** Kanto has FireRed's people, trainers, items, signs and events: Oak's lab and your rival, the eight gyms, Team Rocket, the S.S. Anne, Silph Co., the Safari Zone, the Pokémon League, and the rest. Kanto's eight badges are separate from Hoenn's, and FireRed's wild Pokémon live in its grass, caves and water.
- **By boat.** After the Hall of Fame, a sailor in Slateport's harbour sails to Vermilion City, and one on Vermilion's pier sails back.
- **Not finished yet.** Kanto's trainers borrow Hoenn's trainer classes and pictures for now (Team Rocket appears as Team Magma, the gym leaders wear Hoenn leaders' pictures). A few FireRed scenes are simplified: the old man's catching demo, the S.S. Anne sailing away, the ghost Marowak (a plain Marowak), the museum's fossil pictures, and the Trainer Fan Club. You play as Brendan or May in both regions.

### Save file

The game saves to `pokemon-spectrum.sav` next to its exe file. The same save works with the 32-bit and 64-bit builds, on Windows and Linux. Saving is crash-safe: the new save replaces the old one only once it's completely written.

Saves from versions before 0.5.0 can't be loaded: the game prints a message in its console window and closes, leaving the file untouched. Move or rename the old `pokemon-spectrum.sav` and start a new game.

## Ideas under consideration

Nothing here is decided or scheduled. These are the open ideas, with the options discussed for each.

### More Mystery Gift
The built-in distributor (see "Mystery Gift" above) is the base for these:
- **Daily lottery:** once per real day, Mystery Gift gives a random prize: Master Ball, Rare Candy, vitamins, sometimes a ticket. "Come back tomorrow!" if you try again. Needs a prize list, odds, and a rule against changing the PC clock to get extra draws.
- **Monthly events:** the distributor offers a different ticket each month, like the real events.
- **Wonder News:** use the in-game news screens for release notes or event announcements.
- **Gift folder:** drop gift files next to the game for fan events. Needs our own safe file format.
- **Gifts between friends:** pass a Wonder Card to another player online. The largest and riskiest option.

### Ruby/Sapphire graphics
- **Graphics pack:** an optional folder of your own Ruby/Sapphire images, chosen when the game is built. Players with either look can still play together. No Ruby/Sapphire files would be stored in this project.
- **What it would cover:** Pokémon sprites, trainers, the player, and the title screen. Map tiles, redesigned menus, and the Emerald-only areas (Battle Frontier) would stay as Emerald.
- **Full swap:** about 2–3 months of work, and the result would still be a mix of both looks. Not recommended.
- **In-game toggle:** switch looks from the Options menu, realistic only for the main sprites.
- **First step:** a 1–2 day comparison of the two games' files, to answer the open questions (mainly the map tiles).

### Multiplayer
- **Faster battles:** the faster link cable is enough for now. Two bigger steps if battles ever feel slow:
  - send battle commands directly, without the simulated cable;
  - run the whole battle on the host, with players only sending their choices (like Pokémon Showdown).
- **Lost players:** fade out the avatar of a player who lost their connection. Show a "Reconnecting…" marker that stays on screen, even in menus.
- **Hosting options:** choose the port, and pick which network adapter to host on.
- **More players:** only send each player the positions of players near them, if the player limit ever grows.

### Game and PC polish
- **Graphics polish:** small visual issues spotted in play-tests, still to be listed and looked at.
- **Sound:**
  - a limiter if loud battles with Pokémon cries ever distort;
  - a filter if low "thumps" are heard at the end of notes.
- **Console window:** clicking inside the game's console window freezes the game while text is selected there (a Windows console quirk). Turn that selection mode off at startup, or log to a file instead.

### Developer housekeeping
- A debug build with memory-error checking (sanitizers).
