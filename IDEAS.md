# Ideas under consideration

Nothing here is decided or scheduled. These are the open ideas, with the options discussed for each.

## More Mystery Gift
The built-in distributor (see "Mystery Gift" in the README) is the base for these:
- **Daily lottery:** once per real day, Mystery Gift gives a random prize: Master Ball, Rare Candy, vitamins, sometimes a ticket. "Come back tomorrow!" if you try again. Needs a prize list, odds, and a rule against changing the PC clock to get extra draws.
- **Monthly events:** the distributor offers a different ticket each month, like the real events.
- **Wonder News:** use the in-game news screens for release notes or event announcements.
- **Gift folder:** drop gift files next to the game for fan events. Needs our own safe file format.
- **Gifts between friends:** pass a Wonder Card to another player online. The largest and riskiest option.

## Ruby/Sapphire graphics
- **Graphics pack:** an optional folder of your own Ruby/Sapphire images, chosen when the game is built. Players with either look can still play together. No Ruby/Sapphire files would be stored in this project.
- **What it would cover:** Pokémon sprites, trainers, the player, and the title screen. Map tiles, redesigned menus, and the Emerald-only areas (Battle Frontier) would stay as Emerald.
- **Full swap:** about 2–3 months of work, and the result would still be a mix of both looks. Not recommended.
- **In-game toggle:** switch looks from the Options menu, realistic only for the main sprites.
- **First step:** a 1–2 day comparison of the two games' files, to answer the open questions (mainly the map tiles).

## Multiplayer
- **Faster battles:** the faster link cable is enough for now. Two bigger steps if battles ever feel slow:
  - send battle commands directly, without the simulated cable;
  - run the whole battle on the host, with players only sending their choices (like Pokémon Showdown).
- **Lost players:** fade out the avatar of a player who lost their connection. Show a "Reconnecting…" marker that stays on screen, even in menus.
- **Hosting options:** choose the port, and pick which network adapter to host on.
- **More players:** only send each player the positions of players near them, if the player limit ever grows.

## Game and PC polish
- **Graphics polish:** small visual issues spotted in play-tests, still to be listed and looked at.
- **Sound:**
  - a limiter if loud battles with Pokémon cries ever distort;
  - a filter if low "thumps" are heard at the end of notes.
- **Console window:** clicking inside the game's console window freezes the game while text is selected there (a Windows console quirk). Turn that selection mode off at startup, or log to a file instead.

## Developer housekeeping
- A debug build with memory-error checking (sanitizers).
