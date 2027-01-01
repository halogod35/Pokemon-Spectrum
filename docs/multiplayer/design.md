# Pokémon Spectrum — Multiplayer Design

- **Card:** PS-010 · **Status:** draft for Director approval
- **Companion docs:** `protocol.md` (wire contract), `include/mp/mp.h` (public API)
- **Binding inputs:** PROJECT.md AD-1…AD-12 and the Director rulings of 2026-11-06, including the
  user ruling that **overrides AD-6**: the GBA build no longer has to match or even build;
  multiplayer hooks in decomp files are marked with a `// MP:` comment instead of `#ifdef PORTABLE`.

## 1. Model in one paragraph

Every instance runs the full game on its own save (AD-1). One instance hosts: it is player slot 0
and also runs the server role in-process (AD-2). Clients connect only to the host over ENet/UDP
(AD-3, port 27500). The only shared state is the **player table** (who is in the session:
a 16-byte summary per player) and **presence** (map, tile, facing, movement, avatar state, busy).
The host is authoritative for the table and relays presence. All networking runs on the main
thread, pumped once per main-loop iteration (AD-4). Game code sees only `mp.h` (AD-5).

## 2. Module layout

All multiplayer code lives in `src/mp/` and `include/mp/`. Layers only call downward.

| Layer | File | Owner card | Responsibility | May include |
|---|---|---|---|---|
| API | `include/mp/mp.h` | PS-010 | The only header game code includes | `gba/types.h`, `constants/global.h` |
| features | `src/mp/mp_presence.c` | PS-030 | `MP_SetLocalPresence` change detection + 20 Hz limit + keep-alive; per-slot receive FIFO; `MP_IsValidMap` table | session, protocol |
| features | `src/mp/mp_summary.c` + `include/mp/mp_summary.h` | PS-013 | Build the summary from the save (read only), name override, ASCII debug conversion | `global.h`, save headers, wire |
| session | `src/mp/mp_session.c` | PS-011 (skeleton), PS-012 | Public `MP_*` API, state machine, event queue, player table storage, timers, dispatch, CLI auto-start, logging | client, server, transport, protocol |
| session | `src/mp/mp_server.c` | PS-012 | **Host role only**: pending peers, HELLO validation, slot/epoch assignment, relay, kick budget. No game-state access, so a headless dedicated server can reuse it later (AD-2). | protocol, transport |
| session | `src/mp/mp_client.c` | PS-012 | **Client role only**: connect timer, HELLO, WELCOME/REJECT handling, table mirror | protocol, transport |
| protocol | `src/mp/mp_protocol.c` + `include/mp/mp_protocol.h` | PS-012 (PS-011 creates it) | Message ids, sizes, **pure** parsers and writers (`protocol.md` 8.3), `MpSeqIsNewer` | wire |
| protocol | `src/mp/mp_wire.c` + `include/mp/mp_wire.h` | PS-011 | Bounded LE byte writer/reader (`MpWriteU16`, `MpReadU16`, sticky error flag) | `gba/types.h` |
| protocol | `src/mp/mp_build.c` | PS-011 | Build id string, `MP_GetBuildHash()` (FNV-1a), fake overrides. The only file compiled with `-DMP_BUILD_ID` | — |
| transport | `src/mp/mp_transport.c` + `include/mp/mp_transport.h` | PS-011 | ENet wrapper. **The only file that includes `<enet/enet.h>`.** | ENet |
| selftest | `src/mp/mp_selftest.c` | PS-011, extended by PS-012/PS-013 | `--mp-selftest`: loopback transport test + parser fuzzing | everything in `src/mp` |
| vendor | `libs/enet/**` | PS-011 | ENet 1.3.x source + `LICENSE` (MIT) | — |

Internal headers (`mp_protocol.h`, `mp_wire.h`, `mp_transport.h`, `mp_summary.h`, and an
`mp_internal.h` for shared session state and logging macros) are for `src/mp/*.c` only.
Game code including them is a review failure.

**As implemented in PS-012:**
- All session state is in a `struct MpSession` (`include/mp/mp_session_internal.h`). The game uses
  instance 0 only.
- `--mp-selftest` drives up to 7 session instances, each with a matching transport instance, plus one
  raw transport instance for hand-made packets. That lets one process run a host and several clients
  over loopback (`src/mp/mp_selftest_session.c`).
- The `--mp-fake-*` overrides are captured per session at `MP_Host`/`MP_Join`.
- ~~Presence functions are placeholders in `mp_session.c`.~~ Replaced by PS-030 (below).

**As implemented in PS-030:**
- `src/mp/mp_presence.c` (feature layer, no game state): `MP_SetLocalPresence` (sanitises and
  stores per session instance; survives `MP_Host`/`MP_Join`), send-on-change at most 20 Hz plus
  the 1 s keep-alive (`MpPresence_Update`, called by `MP_Update` after the role update), the host
  receive / relay / cache path, the client receive path, the per-slot FIFO,
  `MP_PopRemotePresence`, `MP_ClearPresenceOverflow`, `MP_IsValidMap` and the `--mp-debug`
  10 s bytes/s report. State lives in `struct MpSession.presence` (`mp_session_internal.h`).
- `src/mp/mp_presence_capture.c` (reads game state, never writes it): `MP_CaptureLocalPresence()`.
  Its only hook is one `// MP:` call at the end of the callbacks in `MainLoop()` (`src/main.c`),
  so it runs once per game tick in every callback (field, battle, menus, map loads), which is what
  the `busy` states need. It runs inside the fixed-step loop, not in `MP_Update()`.
- Field semantics: `protocol.md` 6.8.1.
- `--mp-selftest` group `src/mp/mp_selftest_presence.c` (`MpSelftest_Presence`).

**As implemented in PS-031 (remote avatars):**
- `src/mp/mp_avatars.c` (game side): `MP_UpdateRemoteAvatars()`, called by a `// MP:` line in
  `MainLoop()` right after the capture hook. It acts only while `CB2_Overworld` runs. Each tick it
  re-validates its avatars by localId + map (map loads wipe object events, while battle/menu returns
  re-create their sprites), despawns avatars whose player left, got a new epoch, changed map or is
  outside the layout, enforces the object budget, spawns missing avatars that are in view, and
  replays the presence FIFO with held movements (snapping per `MpAvatar_IsTooFarBehind`, a WARP or a
  queue overflow). Surf blobs are owned per avatar and validated before every destroy.
- `src/mp/mp_avatar_logic.c` + `include/mp/mp_avatar.h`: the pure decisions (localId mapping, budget,
  graphics id, movement-action translation, plan, snap rule), tested by
  `src/mp/mp_selftest_avatar.c`.
- Avatars: localId `MP_AVATAR_LOCAL_ID_BASE` (0xE0) + slot, no object template, flagId 0, movement
  type NONE, trainer type NONE. Budget: at most 3, and always 2 object slots plus one per unspawned
  NPC template within 6 tiles of the view are left free, so NPCs are never evicted.
- Hooks: `event_object_movement.c` (avatars skipped by `DoesObjectCollideWithObjectAt` and
  `GetObjectEventIdByPosition`, plus a public `RemoveObjectEventById`), and `load_save.c`
  (`MP_RemoveRemoteAvatars()` at the start of `SaveObjectEvents`, with PS-014's filter kept as a
  backstop on `MP_AVATAR_LOCAL_ID_BASE`).

**As implemented in PS-046 (virtual link cable, seam (b) of `research/PS-040-link-report.md`):**
- The PC `HandleLinkConnection()` is now real (`src/link.c`, the `#else` branch of the original
  `#ifndef PORTABLE` block, marked `// MP:`; the stub in `src/stub.c` is gone). It calls
  `MP_LinkMain1()` where the GBA calls the SIO `LinkMain1()`, then the original `LinkMain2()`.
  Everything above (`ProcessRecvCmds`, `SendBlock`, the player-data exchange, standby,
  close-link, trade, link battle) is unchanged decomp code.
- `src/mp/mp_link_cable.c` (game side): `MP_LinkMain1` drives `gLink.state` like the SIO version,
  fills `gRecvCmds` with one row per tick (own command included), writes the link id into the
  `REG_SIOCNT` id bits (so `GetMultiplayerId()` works), keeps `gLink.recvQueue.count` /
  `gLastRecvQueueCount` (capped at 50) and builds the `gLinkStatus` word. It also holds the
  `--mp-link-test` driver.
- `src/mp/mp_link.c` (session side, no game state) + `include/mp/mp_link.h`: the host's link
  groups and row sequencer ("the bus", protocol.md 6.12) and the member side (request, open
  sequence, receive queue of 256 rows, 10 s echo watchdog). State is per session instance in
  static arrays, outside `struct MpSession`, so a member's "cable open" survives `MpBeginSession`.
  The host's own member uses direct calls.
- Hooks: `mp_server.c` (LINK_* dispatch, `MpLink_HostOnSlotLeft` in `MpServerRemovePlayer`,
  `MpLink_HostUpdate` at the end of `MpServer_Update`), `mp_client.c` (LINK_* dispatch),
  `mp_session.c` (reset / session start / session end). `LinkVSync()` (`src/link.c`) returns at
  once on PC (`// MP:`): there are no serial interrupts, so its lag detection would always fire.
- Public API (`mp.h`): `MP_LinkJoin(slotMask)`, `MP_LinkLeave`, `MP_LinkGetState`,
  `MP_LinkGetLinkId`, `MP_LinkGetEndReason`. Callers (PS-044/045) join first and only call
  `OpenLink()` once the state is GROUPED. Without a group nothing is ever received
  (single-player behaves as with the old stub: `gLinkStatus` stays 0).
- Selftest group `src/mp/mp_selftest_link.c` (`MpSelftest_Link`): LINK_* parser fuzzing, then
  two complete link stacks in one process. `MP_LinkSelftestState()` (`src/link.c`, `// MP:`)
  saves and restores all of link.c's state per game instance, so the real `OpenLink`,
  player-data exchange, `SendBlock` and link-error path run on both "GBAs".

### 2.1 Internal interfaces (contract for PS-011 / PS-013)

**Transport** (`mp_transport.h`, PS-011). No ENet types leak out. Peers are small integer ids.

```c
#define MP_CHANNEL_CONTROL   0
#define MP_CHANNEL_PRESENCE  1
#define MP_PEER_NONE         0xFF

enum { MP_TRANSPORT_EV_CONNECT, MP_TRANSPORT_EV_DISCONNECT, MP_TRANSPORT_EV_RECEIVE };

struct MpTransportEvent
{
    u8 type;            // MP_TRANSPORT_EV_*
    u8 peer;            // 0..peerCount-1
    u8 channel;         // RECEIVE only
    const u8 *data;     // RECEIVE only. Valid only during the callback.
    u32 length;         // RECEIVE only. Raw ENet length; NOT yet validated.
};

bool8 MpTransport_Init(void);                       // enet_initialize; no socket
void  MpTransport_Shutdown(void);                   // destroys any host, enet_deinitialize
bool8 MpTransport_Listen(u16 port, u8 maxPeers);    // server host, sets limits of protocol.md §1
bool8 MpTransport_Connect(const char *ipv4, u16 port); // client host + enet_host_connect; IPv4 dotted quad only (enet_address_set_host_ip, never DNS)
bool8 MpTransport_Send(u8 peer, u8 channel, const u8 *data, u16 len, bool8 reliable);
void  MpTransport_Poll(void (*callback)(const struct MpTransportEvent *ev)); // <= 64 events, timeout 0
void  MpTransport_Disconnect(u8 peer);              // enet_peer_disconnect_later
void  MpTransport_DisconnectNow(u8 peer);           // enet_peer_reset
void  MpTransport_Close(void);                      // destroy the ENet host (end of leave flush)
void  MpTransport_Flush(void);                      // enet_host_flush
u32   MpTransport_GetTimeMs(void);                  // enet_time_get
u16   MpTransport_GetRttMs(u8 peer);                // peer->roundTripTime (diagnostics)
// Added in PS-011:
bool8 MpTransport_IsOpen(void);                     // this instance has an ENet host
bool8 MpTransport_IsValidIPv4(const char *text);    // strict a.b.c.d check used by Connect
void  MpTransport_SelectInstance(u8 instance);      // selftest only: 2nd instance for loopback
```

As implemented in PS-011 (`include/mp/mp_transport.h` is the reference): ENet is initialised
**lazily** by the first `MpTransport_Listen`/`Connect` (or an explicit `MpTransport_Init`), not by
`MP_Init`, so single-player never calls into ENet (on Windows `enet_initialize` also calls
`timeBeginPeriod(1)`). `MP_RunSelftest()` (in `mp.h`) is the `--mp-selftest` entry point;
`gPlatformArgs.mpSelftest` selects it in `main()` before the save is read.

PS-011's card calls these `Transport_*`; they are named `MpTransport_*` here to follow the
`MP_`/`Mp` naming rule (PROJECT.md §5.5). The transport applies the ENet settings from
`protocol.md` §1 (connect magic, `maximumPacketSize`, `enet_peer_timeout`), so session code never
needs ENet.

**Summary** (`mp_summary.h`, PS-013):

```c
void  MP_BuildPlayerSummary(struct MpPlayerSummary *out);   // from gSaveBlock2Ptr + badge flags; read only
u16   MP_WritePlayerSummary(u8 *buf, u16 cap, const struct MpPlayerSummary *in); // 16, or 0 if cap < 16
bool8 MP_ReadPlayerSummary(const u8 *buf, u32 len, struct MpPlayerSummary *out); // pure; protocol.md §5.1
void  MP_NameToAscii(const u8 *gameName, char *out, u32 outSize); // logs only
```

## 3. Public API (`include/mp/mp.h`)

The header is the reference; this is the orientation.

| Group | Functions | Notes |
|---|---|---|
| Lifecycle | `MP_Init`, `MP_Update`, `MP_Shutdown`, `MP_SetDebugLogging` | `sdl2.c` only. `MP_Init` opens no socket. |
| Session | `MP_Host(port)`, `MP_HostOn(port, bindIp)`, `MP_Join(ip, port)`, `MP_Leave`, `MP_RefreshLocalSummary` | `port` 0 = 27500. `MP_Join` takes ASCII IPv4 only. `MP_HostOn` (PS-120) binds one local IPv4 address (NULL / "" / "0.0.0.0" = all adapters). |
| Queries | `MP_GetState`, `MP_GetErrorReason`, `MP_IsActive`, `MP_IsHost`, `MP_GetLocalSlot`, `MP_GetPlayerCount`, `MP_GetPlayer(slot)`, `MP_GetPort`, `MP_GetReasonName` | Cheap, any time. `MP_GetPlayer` returns NULL for an empty slot. |
| Events | `MP_PollEvent(&ev)` | SESSION_STARTED, CONNECT_FAILED, PLAYER_JOINED, PLAYER_LEFT, PLAYER_UPDATED, DISCONNECTED |
| Presence | `MP_SetLocalPresence`, `MP_PopRemotePresence`, `MP_ClearPresenceOverflow` | Capture calls Set every tick; avatars pop per slot. |
| Build/test | `MP_GetBuildId`, `MP_GetBuildHash`, `MP_SetFakeProtocolVersion`, `MP_SetFakeBuildId` | `protocol.md` §9 |
| Harness | `MP_SetAutoStart`, `MP_SetNameOverride`, `MP_OnContinueSavedGame`, `MP_OnNewGame` | §6 |

### 3.1 States

```
             MP_Host ok                         MP_Leave
 OFFLINE ───────────────────────────► IN_SESSION ───────► OFFLINE
   │  ▲                                  ▲   │
   │  │ MP_Leave        WELCOME          │   │ host BYE / lost / kicked (client)
   │  │                                  │   ▼
   │  └──────────── CONNECTING ──────────┘  ERROR ──MP_Leave──► OFFLINE
   │  MP_Join ok        │                     ▲    (or MP_Host / MP_Join again)
   │                    └─ REJECT / timeout ──┘
   └─ MP_Host / MP_Join fails immediately ───►ERROR
```

- `MP_IsActive()` is TRUE only in IN_SESSION. Menus (PS-022, PS-033) show LEAVE GAME / PLAYERS
  only then.
- ERROR is sticky so the UI can show `MP_GetErrorReason()`. The game keeps running single-player
  in every state.
- A host never enters ERROR because a client misbehaves; it just drops that client.

### 3.2 Events: single consumer

`MP_PollEvent` is a 32-entry ring buffer with **one** consumer: the UI layer (PS-022 owns the
polling site, and PS-033 shows the notices from it). World code (PS-031 avatars) must **not**
consume events; it reconciles with `MP_GetPlayer(slot)` every frame (slot empty → despawn;
`epoch` changed → respawn). Events carry a copy of the name, so a "X left" notice works after the
slot is freed.

### 3.3 Presence data flow

```
game tick (MainLoop hook, // MP:) ─► MP_CaptureLocalPresence ─► MP_SetLocalPresence(&p)   stores
MP_Update ─► mp_presence: changed or 1 s keep-alive, >= 50 ms since last ─► PRESENCE (ch 1)
host: validate, cache, forward to other clients
client: validate, newer-seq check ─► MpPlayer.presence + per-slot FIFO(8)
PS-031 each frame: MP_GetPlayer(slot)->presence (where), MP_PopRemotePresence (steps to replay)
```

A `stepId` gap or `presenceOverflow` means steps were missed; PS-031 catches up or snaps
(more than 2 tiles behind, or `MP_MOVE_WARP`). Remote avatars are never saved (AD-10, PS-014).
**BUG-008 (internet jitter / loss):** nothing starts while a step is still animating, not even a
snap (a snap mid-step used to leave the sprite half a tile off for good), and a snap stops any
held movement. A normal walk started 2+ tiles behind is replayed at WALK_FAST (bounded catch-up).
When the queue is empty and the player is idle (NONE / TURN / hop, keep-alives included), the
avatar converges on exactly the reported tile with a turn, a 1-tile walk or a snap; on the tile,
its sprite is re-aligned to the grid if needed (judged while the local camera is at rest).

## 4. Build integration

The GBA build is no longer maintained (user ruling), so the simplest scheme is used: multiplayer
code is always part of the PC build.

### 4.1 `src/mp/*.c`: no Makefile change

`Makefile` line 335 already collects `$(C_SUBDIR)/*/*.c`, so `src/mp/*.c` is compiled with the
normal C pipeline (`cpp | preproc | cc1 | as`, the same as `src/platform/*.c`) and linked into
`pokemon-spectrum64(.exe)` / `pokemon-spectrum32(.exe)`. `#include "mp/mp.h"` resolves through the existing
`-iquote include`. `SUBDIRS` creates `build/pc64/src/mp/` automatically.

### 4.2 `libs/enet`: a separate plain-C rule (PS-011 adds this)

ENet must **not** go through `preproc` and our warning flags, so it gets its own rule. Proposed
addition after the "Collect sources" block (lines 334–355):

```make
# --- ENet (vendored, MIT) ---------------------------------------------------
ENET_DIR      := libs/enet
ENET_SRCS     := $(addprefix $(ENET_DIR)/,callbacks.c compress.c host.c list.c packet.c peer.c protocol.c unix.c win32.c)
ENET_OBJS     := $(patsubst %.c,$(OBJ_DIR)/%.o,$(ENET_SRCS))
ENET_CFLAGS   := -O2 -std=gnu99 -m$(BIT_WIDTH) $(LEADING_UNDERSCORE_FLAG) -I $(ENET_DIR)/include -w
ifeq ($(TARGET_OS),WINDOWS)
  OS_LFLAGS   += -lws2_32            # -lwinmm is already there (ENet uses timeGetTime)
else
  ENET_CFLAGS += -DHAS_SOCKLEN_T=1 -DHAS_POLL=1 -DHAS_FCNTL=1 -DHAS_INET_PTON=1 -DHAS_INET_NTOP=1 \
                 -DHAS_MSGHDR_FLAGS=1 -DHAS_GETADDRINFO=1 -DHAS_GETNAMEINFO=1
endif
OBJS += $(ENET_OBJS)                 # must come before SUBDIRS (line 363) so the dir is created

$(OBJ_DIR)/$(ENET_DIR)/%.o: $(ENET_DIR)/%.c
	$(MODERNCC) $(ENET_CFLAGS) -c -o $@ $<

# Only the transport sees ENet headers.
$(C_BUILDDIR)/mp/mp_transport.o: CPPFLAGS += -I $(ENET_DIR)/include
```

- `unix.c` and `win32.c` guard themselves with `#ifdef _WIN32`, so both are always listed.
- The `HAS_*` defines replace ENet's autoconf step on Linux. Without `HAS_SOCKLEN_T`, `unix.c`
  redefines `socklen_t` and fails against glibc. PS-011 must verify the exact set against the
  vendored version.
- Same compiler, `-m$(BIT_WIDTH)` and leading-underscore flag as the game, so the 32-bit mingw
  build links.
- `$(ROM): $(OBJS)` links with `$^ … $(PLATFORM_LFLAGS) $(OS_LFLAGS)`, so `-lws2_32` comes after
  the objects as it must.
- If someone still builds the GBA target, `src/mp/*.c` will not compile with agbcc. That is
  accepted under the ruling. Optional one-liner if it ever matters again:
  `C_SRCS := $(filter-out $(C_SUBDIR)/mp/%,$(C_SRCS))` under `ifneq ($(PORTABLE),1)`.

### 4.3 Build id injection (PS-011)

```make
MP_GIT_ID    := $(shell git rev-parse HEAD 2>/dev/null | cut -c1-8)
MP_BUILD_ID  ?= $(if $(MP_GIT_ID),$(MP_GIT_ID),nogit)
MP_BUILD_DIRTY := $(if $(shell git status --porcelain --untracked-files=no 2>/dev/null),1,0)
MP_BUILD_STAMP := $(OBJ_DIR)/mp_build_id.txt
# Rewrite the stamp only when the value changes, so mp_build.o rebuilds exactly then.
$(shell mkdir -p $(OBJ_DIR); echo '$(MP_BUILD_ID) $(MP_BUILD_DIRTY)' | cmp -s - $(MP_BUILD_STAMP) || echo '$(MP_BUILD_ID) $(MP_BUILD_DIRTY)' > $(MP_BUILD_STAMP))

$(C_BUILDDIR)/mp/mp_build.o: $(MP_BUILD_STAMP)
$(C_BUILDDIR)/mp/mp_build.o: CPPFLAGS += -DMP_BUILD_ID=\"$(MP_BUILD_ID)\" -DMP_BUILD_DIRTY=$(MP_BUILD_DIRTY)
```

Only `mp_build.c` sees these defines, so changing commits rebuilds one tiny file, not the game.
Hash definition and dirty/no-git policy: `protocol.md` §9.

## 5. Main loop integration (`src/platform/sdl2.c`)

All edits are marked `// MP:`. Line numbers refer to `master` at 58b0783; PS-002's changes move
them slightly.

| Where | Call | Why |
|---|---|---|
| top, includes | `#include "mp/mp.h" // MP:` | |
| `main()`, after argument parsing and before `AgbMain()` (line 131) | `MP_Init();` then the harness calls in §6 | No socket is opened. |
| `while (isRunning)` loop, **right after `ProcessEvents()` (line 144), before the `while (accumulator >= fixedTimestep)` loop** | `MP_Update();` | See below. |
| after the loop, before `CloseSaveFile()` (line 193) | `MP_Shutdown();` | sends BYE |
| `SoftReset()` (line 565, it calls `exit(0)`) | `MP_Shutdown();` before `exit` | Ctrl+R / in-game reset also says BYE |

**Why once per outer iteration, not once per `MainLoop()`.** The inner fixed-step loop runs
`MainLoop()` 0 times (paused, or a fast frame), 1 time, or several times (Space = 5× speed-up).
Pumping in the outer loop keeps networking at about display rate whatever the simulation does:
it keeps running while paused (so peers do not time out), and does not run 5× under speed-up.
This keeps AD-4's intent (main thread, once per frame, immediately before game logic) and states
the exact spot. Presence produced by several ticks in one frame is coalesced, and the latest
value wins. Receivers see a `stepId` gap and catch up.

**`MP_Update()` order** (bounded work, never blocks):

1. Auto-start pending and allowed? → `MP_Host` / `MP_Join` (§6).
2. `MpTransport_Poll` (≤ 64 events) → server or client dispatch → parse → validate → apply →
   queue events.
3. Timers: client connect timeout; host HELLO timeouts; idle timeouts; PING every 1 s.
4. Presence: send local if due; host forwards are sent from step 2.
5. Pending `PLAYER_UPDATE` (rate-limited).
6. Leave flush: after 1 s or when all peers are gone, `MpTransport_Close`.
7. `MpTransport_Flush`. Under `--mp-debug`, every 5 s, log counters (§7).

## 6. Dev harness integration (PS-002 `gPlatformArgs`)

PS-002 stores the flags in `struct PlatformArgs gPlatformArgs` (`include/platform.h`):
`savePath`, `mpRole` (`PLATFORM_MP_ROLE_NONE/HOST/CLIENT`), `port` (the last `--host <port>` /
`--port` / `--join ip:port` wins), `joinAddress`, `name` + `hasName`, `mpDebug`, `windowTitle`,
`scale`. PS-012 wires them in `main()` right after `MP_Init()`:

```c
MP_Init();                                                     // MP:
MP_SetDebugLogging(gPlatformArgs.mpDebug);                     // MP:
if (gPlatformArgs.hasName && !MP_SetNameOverride(gPlatformArgs.name))  // MP:
{
    fprintf(stderr, "--name: 1-7 characters, A-Z a-z 0-9 only\n");
    return 2;                                                  // before the window opens
}
if (gPlatformArgs.mpRole == PLATFORM_MP_ROLE_HOST)             // MP:
    MP_SetAutoStart(MP_AUTOSTART_HOST, NULL, gPlatformArgs.port);
else if (gPlatformArgs.mpRole == PLATFORM_MP_ROLE_CLIENT)      // MP:
    MP_SetAutoStart(MP_AUTOSTART_JOIN, gPlatformArgs.joinAddress, gPlatformArgs.port);
// plus --mp-fake-protocol / --mp-fake-build -> MP_SetFake*() (flags to be added to gPlatformArgs)
```

- **`--name`** (Director ruling): A–Z → `0xBB`–`0xD4`, a–z → `0xD5`–`0xEE`, 0–9 → `0xA1`–`0xAA`,
  1–7 characters, `EOS`-padded. Anything else is rejected at startup (exit status 2). The
  override only changes the network summary, never the save.
- **Auto-start trigger:** `MP_OnContinueSavedGame()` is called (`// MP:`) at the end of
  `CB2_ContinueSavedGame()` in `src/overworld.c` (after both branches, line 1774). The next
  `MP_Update()` hosts or joins. So "connect once in the overworld after Continue" (PS-012) needs
  no polling of game callbacks.
- **No save (AD-11, Director ruling):** without a save the main menu offers only NEW GAME, which
  runs `CB2_NewGame()` (line 1541). The `// MP:` hook `MP_OnNewGame()` there cancels a pending
  auto-start and prints `[MP] --host/--join needs an existing save; playing single-player`.
  The game runs normally. The same happens if a save exists but the player picks New Game
  (open question 4 in PROJECT.md: New Game into a session is not allowed).
- An auto-start that fails (port in use, bad address, rejected) logs the reason and leaves the
  game single-player. The menus (PS-020–022) use the same `MP_Host` / `MP_Join` later.
- `--mp-selftest` (PS-011) runs `mp_selftest.c` instead of the game, then exits 0/1.

## 7. Logging and counters

- Prefix `[MP]`, via `DBGPRINTF` (= `printf` in the PC build). Always logged: state changes,
  join/leave, rejects with reason names, peer drops with their malformed counters, fake overrides.
  Behind `--mp-debug`: every dropped message (type, peer, parse error), presence sent/received
  (seq, map, x, y, stepId), PING RTTs.
- `--mp-debug` counters (Director ruling), logged every 5 s: bytes/s and packets/s in and out,
  presence sent / accepted / dropped-stale / dropped-invalid, malformed per peer, `MP_Update` time
  (max and average µs). PS-031 adds object-slot and task counts in the same line format.
- Names are logged through `MP_NameToAscii`. Raw game-charset bytes are never sent to stdout.

## 8. Safety rules (AD-9, AD-10)

- Every packet goes through the pure parsers (`protocol.md` §8). Nothing touches the player
  table before full validation. Slot indices are range-checked before use.
- `src/mp` never writes a save block. `mp_summary.c` only reads `gSaveBlock2Ptr` and flags.
  Remote avatars (PS-031) are object events that must be removed before any save is written
  (PS-014 audit).
- No threads, no blocking calls: no DNS, `enet_host_service` timeout 0, bounded events per frame.
  `MP_Shutdown` may wait up to 250 ms, only at exit.

## 9. Stubbing for PS-020 / PS-021 (SK-UI)

If the UI cards start before PS-012 lands, add `src/mp/mp_stub.c` implementing every `mp.h`
function as an offline no-op: state OFFLINE, `MP_IsActive()` FALSE, `MP_GetPlayer()` NULL,
`MP_PollEvent()` FALSE, `MP_Host()`/`MP_Join()` set a fake state so screens can be exercised
(for example `MP_Join` → CONNECTING, then CONNECT_FAILED(TIMEOUT) after 5 s). PS-012 deletes the
stub in the same change that adds the real implementation. If both ever exist, the duplicate
symbols fail the link loudly, which is intended.

## 10. Who implements what

| Card | Implements from this spec |
|---|---|
| PS-011 | `libs/enet`, Makefile rules (§4.2, §4.3), `mp_transport.c`, `mp_wire.c`, `mp_build.c`, skeleton `mp_session.c` (`MP_Init/Update/Shutdown`), `sdl2.c` hooks (§5), `--mp-selftest` loopback |
| PS-012 | `mp_session.c`, `mp_server.c`, `mp_client.c`, `mp_protocol.c` (all messages except PRESENCE semantics), harness wiring (§6), parser fuzzing in the selftest, the `overworld.c` hooks |
| PS-013 | `mp_summary.c` (§2.1), summary parser and fuzz cases, `--name` conversion helper |
| PS-020/021/022 | Menus calling `MP_Host` / `MP_Join` / `MP_Leave`. PS-022 owns the `MP_PollEvent` site. |
| PS-030 | `mp_presence.c`, capture hook, PRESENCE parser semantics, `MP_IsValidMap` table |
| PS-031 | Avatars from `MP_GetPlayer` + `MP_PopRemotePresence` (localIds `0xE0 + slot` are free: the highest existing localIds are 236–240 for the Berry Blender, 127 camera and 255 player) |
| PS-033 | Notices from events, PLAYERS list from `MP_GetPlayer`. Badge count = popcount of `summary.badges`. |

## PS-047: link receive-path hardening (as implemented)

The decomp's link code trusted the peer. Every fix sits at the decomp consumer, marked
`// MP: PS-047`, so it holds whatever transport delivered the data. A rejected value is
neutralised (dropped, zeroed or clamped) and reported with `MP_LinkRejectData()`
(`mp_link_cable.c`), which sets the cable's hardware-error bit, so the game's own link-error
path ends the activity. Validators for game structures are in `src/mp/mp_link_validate.c`
(API in `mp.h`): `MP_ValidateMon`, `MP_ValidateParty`, `MP_SanitizeBattleMon`,
`MP_SanitizeLinkPlayer`, `MP_SanitizeTrainerCard`, `MP_SanitizeMail`, `MP_SanitizeLanguage`.

| Where | Check |
|---|---|
| `link.c` ProcessRecvCmds `INIT_BLOCK` / `CONT_BLOCK` | size <= 0x4000; CONT with no block in progress ignored; every write bounded by its buffer |
| `link.c` `SEND_BLOCK_REQ` | type < 5 (was an out-of-bounds read whose target memory was sent to the peer) |
| `link.c` magic strings, `ConvertLinkPlayerName` | memcmp instead of strcmp; name terminated (5 chars for Japanese), language, gender, battler id clamped |
| `battle_controllers.c` TryReceiveLinkBattleData | message size fits the 0x100 block buffer |
| `battle_controllers.c` copy task | battler < 4, size <= 0x200, inside the 0x1000 ring, player id < 4; attacker/target/effect battler kept < 4; then `MpLinkIsBattleMsgSafe` per message type |
| `MpLinkIsBattleMsgSafe` | refuses DMA3TRANSFER / GET-SETRAWMONDATA / PLAYBGM / CMD32 (never emitted); checks party slots, moves, species, items, string / song / animation / environment ids; clamps message-data and party-order indices; CHOSENMONRETURNVALUE slot <= 6 |
| `battle_main.c`, `battle_script_commands.c` | gEnemyParty (and multi parties) validated; action < table size, move slot < 4, targets < 4, item < ITEMS_COUNT, switch slot < 6; function-pointer table indices bounded; BattlePokemon replies sanitized |
| `battle_main.c`, `battle_script_commands.c`, `battle_util.c` (PS-123) | the engine checks reply bytes where it reads them (the filter cannot see the question, and a later reply can overwrite `gBattleBufferB`): move slot < 4 before `TrySetCantSelectMoveBattleScript` (link battles; the function itself also clamps), the chosen party slot in `switchhandleorder` 2/3 (0..5, or 6 = cancel only if the battler's last CHOOSEPOKEMON question was not a send-out, noted by `MP_BattleNoteChoosePokemon`), `getswitchedmondata` never stores a slot >= 6 in `gBattlerPartyIndexes`, link multi party-order nibbles < 6. Helpers `MP_BattleCheckMoveSlot`, `MP_BattleCheckChosenMon`, `MP_BattleClampPartyOrderByte` |
| `battle_message.c` | text buffers terminated; placeholder expansion bounded, indices checked, unknown types stop (used to loop forever) |
| `battle_controller_player.c` | DMA3TRANSFER is a no-op; raw mon data offsets bounded |
| `trade.c` | partner party and mail validated before use |
| `trainer_card.c` ShowTrainerCardInLink | stars 0..4, gender 0..1, name, language, FRLG icon species and stickers |
| host bus (`mp_link.c`) | pre-filter `MpLink_IsCmdAllowed` (protocol.md 6.12) |

Tested by `--mp-selftest` group "hardening" (`mp_selftest_hardening.c`) plus one bus case in
the link group.

## Trade journal (PS-050)

Goal: after any crash or disconnect during a direct trade, both saves end "traded" or "not traded" (no loss, no duplication). The wire format and rules are in protocol.md 6.15/6.16.

- **Durable order per side:** journal READY → READY to the host → (COMMIT) journal COMMIT → save signed and stored → journal deleted once the partner knows. A final ABORT deletes the journal; IN_DOUBT keeps it.
- **Code:**
  - `src/mp/mp_trade_journal.c`: pure (record, file format, trade id, resolve rules, message binding).
  - `src/mp/mp_trade_commit.c`: host decision ring, `TRADE_RECOVER` routing, and the receive queue.
  - `src/mp/mp_trade.c` (game side): file I/O, checks on load, party and box inspection, roll forward in the field, notices.
  - `src/platform/file_atomic.c`: crash-safe small files.
- **Hooks (all `// MP: PS-050`):**
  - `trade.c`: before `TradeMons` (stage), state 41 (write READY), state 43 (COMMIT before the signature; delete on a final ABORT).
  - `overworld.c`: `CB2_ContinueSavedGame` (load the journal).
  - `mp_ui.c`: per-frame recovery, and the field notice / roll forward.
- **Never rolled back:** a signed save always means the outcome was COMMIT, so the only repair is rolling the unsigned side forward from its own journal (the received mon's bytes are stored there). Network messages only choose between "COMMIT" and "neither"; they never carry a mon.
- **Pending journal:** blocks new trades. The player sees "A trade with NAME isn't finished" after loading, and the result when it resolves. A damaged journal is kept and reported, never dropped.

## Direct link battle (PS-045)

`src/mp/mp_battle.c`. Pure parts are in `include/mp/mp_battle.h` (selftest `mp_selftest_battle.c`).

- **Request.** PLAYER menu → BATTLE → SINGLE BATTLE / DOUBLE BATTLE. That sends INTERACT kind `BATTLE` (single) or `BATTLE_DOUBLE` (protocol 8). Both sides check before asking or saying YES (`MpBattle_CheckLocal` / `_CheckPartner`):
  - plain overworld, not a denied map, not linking, no pending trade journal;
  - the Cable Club's party rules: SINGLE needs one POKéMON that isn't an egg; DOUBLE needs two non-eggs with HP left (`GetMonsStateToDoubles`). There's no level rule, as in the colosseum.
- **Start (both sides).** Save, `MP_LinkJoin`, then `MP_BattleFlowStep`: GROUPED → `OpenLinkTimed` with `LINKTYPE_SINGLE/DOUBLE_BATTLE` → the master advances the handshake → the exchange. A single/double mismatch gives `DIFF_SELECTIONS` and fails. Then `SaveLinkPlayers(2)`, `HealPlayerParty` / `SavePlayerParty` / `LoadPlayerBag`, and the steps of `Task_StartWiredCableClubBattle`, then `CB2_InitBattle`.
- **Battle handshake.** `HandleLinkBattleSetup` reopens the link. On the GBA the master's `LinkVSync` starts that handshake by itself; the PC cable starts it only on `gShouldAdvanceLinkState`. `MpBattle_Update` therefore calls `CheckShouldAdvanceLinkState` on link id 0 until the link players arrive.
- **End.** Vanilla up to `CB2_ReturnFromCableClubBattle`: `LoadPlayerParty`, `SavePlayerBag`, fans, `UpdatePlayerLinkBattleRecords` (trainer card W/L), then the post-battle link save. "// MP:" hooks then:
  - go to `CB2_MpReturnToFieldAfterBattle`, which calls `MpTrade_ResetFieldLinkState` (BUG-005), returns to the normal field and leaves the group once both cables are closed;
  - save at the player's position (no dynamic warp);
  - skip the Frontier "record this battle?" step.
- **Disconnects.** The cable's hardware error → `CB2_LinkError` → PS-048 "Continue from last save". The pre-battle save is reloaded, so an interrupted battle records nothing. `MpBattle_Update` has a one-shot watchdog for a group that is gone while the battle's link is still open.
- **Latent GBA-only bugs fixed:**
  - `CB2_LinkError` left `BattleMainCB1` running on the error screen. It now sets `callback1 = NULL`.
  - The battle heap pointers dangled after `ReloadSave`. `MP_BattleOnLinkErrorRecovery` sets them to NULL, as the GBA's EWRAM reset did.
  - `InitLinkBattleVsScreen` now guards against a freed `gBattleStruct`.
  - `WriteSaveBlock1Sector` (the link battle / blender / record mixing save) never reached the disk on PC. It now calls `Platform_StoreSaveFile`.

## Direct record mixing (PS-089)

`src/mp/mp_mix.c`. Pure part: the record sanitizer in `src/mp/mp_mix_validate.c` / `include/mp/mp_mix.h` (selftest `mp_selftest_mix.c`). The exchange itself is Emerald's `record_mixing.c`, unchanged apart from `// MP: PS-089` branches.

- **Request.** PLAYER menu → MIX RECORDS sends INTERACT kind `MIX_RECORDS` (protocol 12), prompted like TRADE ("NAME wants to mix records. Accept?"). Both sides check before asking or saying YES (`MpMix_CheckLocal` / `_CheckPartner`):
  - plain overworld, not a denied map, not linking, no pending trade journal;
  - the Record Corner's own unlock: `FLAG_VISITED_MAUVILLE_CITY` locally, and for the partner `summaryFlags` bit 0 `CAN_MIX_RECORDS` of its player summary (protocol.md 5.1; mp_ui.c rebuilds the local summary once a second so the bit, and new badges, go out as `PLAYER_UPDATE`). Texts "You can't mix records yet." / "NAME can't mix records yet.".
- **Start (both sides).** Save (`SaveMapView` + `TrySavingData(SAVE_NORMAL)`, as the Record Corner script's `Common_EventScript_SaveGame`), `MP_LinkJoin`, then PS-045's `MP_BattleFlowStep`: GROUPED → `OpenLinkTimed` with `LINKTYPE_RECORD_MIX_BEFORE` → the master advances the handshake → the exchange → `SaveLinkPlayers(2)`. Then our "Linking up..." box is hidden, `gSpecialVar_0x8005` = our link id (the seat id `Task_RecordMixing_Main` reads) and `RecordMixing_StartDirect()` creates the vanilla task with the link open, which is what the Record Corner's seat exchange would have left behind.
- **The field stays locked** from the request to the end: PS-041's menu / prompt froze the NPCs and locked controls, `MpMix_Start` keeps the lock, record_mixing.c draws "Mixing records..." and the end text on field window 0 with its own dialogue frame (as in the Record Corner, which runs it inside a script), and `MP_MixOnFinished` unlocks (`ScriptUnfreezeObjectEvents`, `UnlockPlayerFieldControls`) after `MpTrade_ResetFieldLinkState` (BUG-005). The lights sprite of the Record Corner is skipped (it sits at a fixed map position).
- **Exchange.** Vanilla: `PrepareExchangePacket` (0x1444 bytes), 27 `SendBlock`s of 200 bytes each way, each one `LINK_BLOCK` on the bus (PS-052), `Task_CopyReceiveBuffer`. Before `ReceiveExchangePacket`, `MP_MixAcceptReceived` runs `MP_MixValidateRecord` on the partner's record: species / moves / items / levels in range, easy chat word groups, EOS-terminated (or never written, all-zero) strings, every enum or index field in its table's range (TV show kinds and their fields, PokéNews, secret base ids and decorations, the old man, the Battle Tower record's facility class, the Lilycove lady, apprentices), counts clamped (daycare mons, apprentice questions, seminar moves). Any bad field drops the WHOLE record: nothing of it is applied, the end text is "The records couldn't be mixed.", the log says which part. The partner may still apply ours (its own checks decide).
- **Saving.** Two saves per side: the pre-mix normal save (disk, at the player's position), and the vanilla `Task_LinkFullSave` in `Task_DoRecordMixing` state 6 after the records are applied (both sides, in lockstep through its `SetLinkStandbyCallback` handshakes; disk at the last sector's signature, save.c BUG-003). save.c's `// MP: PS-089` skips `SetContinueGameWarpStatusToDynamicWarp` for a direct mix, so the save continues where the player stands, not in a Cable Club. A rejected record still runs this save (the link handshakes need both sides), which then rewrites the unchanged state.
- **End.** `Task_DoRecordMixing` closes the link with the vanilla close handshake (`SetCloseLinkCallback`). `Task_RecordMixing_Main` states 3–5 (`// MP: PS-089`): no `CreateTask_ReestablishCableClubLink`, the end text for 60 frames, `Free`, `ClearDialogWindowAndFrame`, then `MP_MixOnFinished` instead of `SetLinkWaitingForScript` / `ScriptContext_Enable`: `LINK_DONE` to the host, which ends the group once both are done (`MpMix_Update` leaves it itself after ~5 s if that never comes), and the field is unlocked.
- **Disconnects.** The cable's hardware error → `CB2_LinkError` → PS-048 "Continue from last save" = the pre-mix save, so nothing is half-applied. `MpMix_Update` has the one-shot watchdog for a link group that is gone while the mix's link is still open (as the battle). `MP_MixOnLinkErrorRecovery` (from `MP_LinkPrepareErrorRecovery`) forgets the mix. NO on the prompt and B on the waiting requester behave as for a trade (no link is opened before ACCEPTED).

## Dropouts and reconnect (PS-054)

Contract: protocol.md 7.6 (rules), 6.17 `RESUME`, 6.18 `PLAYER_STATUS`, 7.3 (timers).

- **State.** A client that loses the host stays `MP_STATE_IN_SESSION`; `MP_IsReconnecting()` says it
  is retrying. So the game, the avatars (they stand idle: no presence arrives) and the menus carry
  on unchanged, and nothing that checks `MP_IsActive()` sees a gap. While reconnecting, the session
  sends nothing, and `MP_SendInteractRequest` / `MP_LinkJoin` return FALSE.
- **Host.** A lost slot keeps its `struct MpPlayer` (name, epoch, presence) with
  `connectionLost = TRUE` and `slotPeer = MP_PEER_NONE` (mp_server.c `MpServerLosePlayer`). Every
  path that sends to a slot already tolerated `MP_PEER_NONE`. `MpServer_Update` frees it after
  `gMpNetTiming.graceMs`.
- **Client.** `mp_client.c`: `MpClientConnectionLost` → backoff loop in `MpClient_Update` →
  `MpTransport_Reconnect` (same ENet host and socket, peer 0 reset and re-dialled) → `RESUME` on
  CONNECT → `MpClientHandleResumed` merges the WELCOME table.
- **Link activity.** A loss ends it as a leave does: host `MpLink_HostOnSlotLeft` (group END(LOST),
  trade-commit abort, the decision ring kept), client `MpLink_OnSessionEnd` (cable lost → the game's
  CB2_LinkError → PS-048 recovery; commit IN_DOUBT; PS-050 journal kept and resolved by
  `MpTrade_JournalUpdate` once `MP_IsActive()` and the partner is back).
- **Events / UI.** `MP_EVENT_RECONNECTING`, `_RECONNECTED`, `_PLAYER_RECONNECTING`,
  `_PLAYER_RECONNECTED` → toasts "Reconnecting...", "Reconnected!", "NAME lost signal...",
  "NAME reconnected." (mp_ui.c). The PLAYERS list tags a held slot "LOST". The F3 overlay shows
  "NET RECONNECTING".
- **The RECONNECTING marker (PS-120).** While `MP_IsReconnecting()`, the platform layer draws
  "RECONNECTING..." in the top-right corner of every frame (sdl2_net_overlay.c, outside the GBA
  frame buffer), so it shows on every screen: field, menus, and battle. The top-left corner stays
  with the F3 overlay, the map name pop-up, and the toast. Remote avatars are not faded (user
  ruling 2026-12-24): a held slot's avatar stands idle as before. Nothing new crosses the wire.
- **Timers.** All in `gMpNetTiming` (mp_session_internal.h); `MpNetTiming_Set(divisor)` scales them
  for the selftest (`MpNetTiming_Set(10)`: a "40 s" dropout takes 4 s).
- **Token.** 8 random bytes per WELCOME (`MpSession_NewToken`: splitmix64 seeded from the clocks,
  addresses and `/dev/urandom` where it exists). Single use: the answer to a RESUME carries a new
  one. Not cryptographic; it binds a reconnect to the slot holder for friends-over-IP (AD-9), and
  the host also checks the save's identity (trainer id, name, gender).
- **Simulated network conditions (test tool).** `mp_transport.c` drops datagrams per instance in
  both directions: received ones through ENet's `intercept` callback, sent ones through a
  `sendFilter` hook. **The hook is a local patch to the vendored ENet** (`libs/enet`: a field in
  `ENetHost`, its NULL init in `host.c`, and the check before `enet_socket_send` in `protocol.c`,
  all marked "Pokemon Spectrum (PS-054)"); re-apply it if ENet is updated. Used by the selftest and
  the dev flag `--mp-net-loss` and the selftest dropouts (dev-harness.md).

## Regions (PS-071)

Presence keys on `(mapGroup, mapNum)` only (protocol.md 6.8), so a region beyond Hoenn needs no
wire change: two players on the same map of any region see each other, players in different
regions do not, exactly as for two Hoenn maps. What a new region does touch:

- **`MP_IsValidMap`** (`mp_presence.c`): the per-group map count table `sMapGroupSizes` must get one
  entry per new map group (the compile-time checks fail the build otherwise). The Kanto groups
  (PS-094/PS-095: 29 groups, entries 34 to 62) come from the generated `src/mp/kanto_mp_groups.h`
  (`KANTO_MP_GROUP_SIZES` / `KANTO_MP_GROUP_CHECKS`), regenerated by every converter run.
- **Build hash:** every map or region table change changes it; host and client must run the same
  build, as before.
- **Player summary** (PS-013): unchanged. The badge count on the wire is Hoenn's 8 badges
  (`FLAG_BADGE01..08`); region badges 9-24 are not sent.
- **Region transit / Fly** between regions is an ordinary warp: presence reports the new map on the
  next frame, avatars on the old map disappear and the ones on the new map are spawned, as for any
  warp.
