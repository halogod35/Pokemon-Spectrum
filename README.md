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

On Windows the game uses XInput, which Windows Vista and later have built in. On Windows XP, or on a Windows without the DirectX runtime, installing the [DirectX End-User Runtime (June 2010)](https://www.microsoft.com/en-us/download/details.aspx?id=8109) adds `xinput1_3.dll`. On Linux, and on a Windows without XInput, the game uses SDL's game-controller support instead, which knows most pads (Xbox, PlayStation, 8BitDo, Switch Pro) over USB and Bluetooth. The log file prints `Controllers: … connected` when a pad is found; a pad it reports as having no mapping can be given one through the `SDL_GAMECONTROLLERCONFIG` environment variable.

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
- **Hosting options.** Before hosting, you can pick another port (1024 to 65535) and the network adapter to host on (all adapters, one of this PC's addresses, or this PC only). The game remembers them in `pokemon-spectrum.ini`. Friends then join at `address:port`.
- **See each other.** Other players walk around on your map as avatars, through doors, over ledges, during cutscenes and menus. You get "joined" and "left" notices in the field.
- **Interact.** Walk up to a player and press A: view their trainer card or Pokémon, or ask them to trade, battle, or mix records. Trades and single or double battles run over a simulated link cable, several times faster than the original, and battles send their moves directly for shorter waits between turns. Both saves commit a trade together, and a trade interrupted by a crash or disconnect is recovered. Mixing records is the Record Corner exchange: it brings the other player's secret base, TV shows, and the rest of what Emerald mixes onto your save.
- **Players list.** START → PLAYERS shows everyone's name, location, and badges, and holds LEAVE GAME. Leaving keeps you playing offline on the same save.
- **Dropouts.** A lost connection reconnects by itself for about half a minute; the others see "lost signal" and "reconnected". While your game is reconnecting, "RECONNECTING..." shows in the top-right corner on every screen.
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
- **FireRed's trainers and scenes.** Kanto's trainers have FireRed's own pictures and trainer classes, and battles in Kanto play FireRed's music. The old man in Viridian City shows you how to catch Pokémon and gives you the **Teachy TV**, with the POKé DUDE's programs on battling, status problems, type matchups and catching.
- **Red and Leaf.** A game started in Kanto plays as FireRed's Red or Leaf, in both regions; a game started in Hoenn plays as Brendan or May. Other players in a multiplayer session see you in your own look.
- **The Pokémon Tower, the Fan Club, and the credits.** Without the SILPH SCOPE, the Pokémon Tower's ghosts can't be identified, and the scope unveils the ghost Marowak. The Trainer Fan Club in Saffron City gains and loses fans as in FireRed. After Kanto's Hall of Fame you see FireRed's credits.
- **Not finished yet.** The Teachy TV has no programs on TMs and registering items.

### Save file

The game saves to `pokemon-spectrum.sav` next to its exe file. The same save works with the 32-bit and 64-bit builds, on Windows and Linux. Saving is crash-safe: the new save replaces the old one only once it's completely written.

Saves from versions before 0.5.0 can't be loaded: the game shows a message and closes, leaving the file untouched. Move or rename the old `pokemon-spectrum.sav` and start a new game.

### Log file

The game opens no console window on Windows. Everything it prints goes to `pokemon-spectrum.log` next to the save file (with `--save foo.sav`, to `foo.log`). The two runs before it are kept as `pokemon-spectrum.log.1` and `pokemon-spectrum.log.2`. Please attach the log (plus `pokemon-spectrum_crash.txt` after a crash, and `mp_log.txt` after a multiplayer problem) to bug reports. Errors you need to see, such as an unusable save, a bad command-line option, or a crash, appear in a message box that names the log file. To also see the output in a console window while playing (for debugging), start the game with `--console`; the log file is still written. On Linux the game still prints to the terminal and writes the same log file.

## Ideas under consideration

The open ideas, none of them decided or scheduled, are in [IDEAS.md](IDEAS.md).
