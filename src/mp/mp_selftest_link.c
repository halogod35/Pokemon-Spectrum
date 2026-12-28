// --mp-selftest, PS-046 group: the virtual link cable.
//
//  1. LINK_* parser fuzzing (protocol.md 8.3 rules): round trip, truncated, oversized, bit
//     flips, garbage, targeted cases.
//  2. In-process scenarios with the REAL link stack (src/link.c: OpenLink, the player-data
//     exchange, SendBlock, SetCloseLinkCallback, the link-error path) running as two "GBAs"
//     in one process. MP_LinkSelftestState() (link.c) saves and restores link.c's whole state
//     per game instance; each game instance has its own fixture save blocks and session
//     instance, and talks to the others through the real session + loopback ENet.
//     A: the host only sequences (it is not a link member), two clients link.
//     B: the host is a link member.
//     Covered: grouping, link ids / GetMultiplayerId, the player-data exchange (gLinkPlayers on
//     both sides), SendBlock both ways, a stalled member catching up (the 50-row report cap),
//     close + re-open on the same group (new bus), disconnect -> CB2_LinkError on the
//     survivor, a member leaving the link while open, and the single-player (no group) cable.
//  3. PS-051: the agreed exit of a direct trade.
//  4. PS-052: the fast cable. Whole blocks of every size (1..0x4000; up to MP_LINK_BLOCK_MAX
//     as one LINK_BLOCK, above that as rows) interleaved with plain command rows from both
//     members, under lag and jitter and with a slow consumer: everything arrives intact and in
//     order on both sides. Then the measurements: a battle-like block exchange timed on the
//     GBA row path (the baseline), with row pacing, and with whole blocks.
//  5. PS-121: direct battle messages (LINK_BATTLE). The parser, the delivery bounds (not in the
//     battle, bad sizes, the PS-047 R3 check, a full battle ring), bursts of battle messages
//     from both players under lag and jitter and with a slow consumer (intact, in order, the same
//     order on both sides), and the measurements: a battle-like exchange through the real battle
//     link stack (send task, receive path, copy task) with battle messages as PS-052 whole blocks
//     (before) and as LINK_BATTLE (after).
//  6. PS-122: the host runs the battle. The mode agreement; bad input from the other player
//     (refused at the ring entry or checked against the question); a soak of randomized full
//     battles (singles and doubles, every network, both set-ups, a slow other machine) on a model
//     engine and model controllers over the real battle link stack, with both games' battle state
//     compared with the engine's every turn; the lockstep fallback; a disconnect mid-turn and
//     mid-command; and the measurements (the same battle in lockstep and host-run).

#include "global.h"
#include "battle.h" // gBattleTypeFlags (PS-048 recovery test)
#include "battle_controllers.h" // PS-121: the battle link stack
#include "battle_message.h" // PS-122: struct BattleMsgData (the model's PRINTSTRING)
#include "pokemon.h" // PS-122: the model's parties
#include "util.h" // PS-121: gBitTable
#include "decompress.h" // gDecompressionBuffer (PS-052: blocks above 0x100 bytes land there)
#include "link.h"
#include "main.h"
#include "string_util.h"
#include "task.h"
#include "constants/abilities.h" // PS-122
#include "constants/battle_string_ids.h" // PS-122
#include "constants/characters.h"
#include "constants/moves.h" // PS-122
#include "constants/party_menu.h" // PS-122
#include "constants/species.h" // PS-122
#include "mp/mp.h"
#include "mp/mp_internal.h"
#include "mp/mp_link.h"
#include "mp/mp_protocol.h"
#include "mp/mp_selftest.h"
#include "mp/mp_session_internal.h"
#include "mp/mp_transport.h"

static u32 sFail;

#define L_CHECK(cond, what)                                                         \
    do                                                                              \
    {                                                                               \
        if (!(cond))                                                                \
        {                                                                           \
            MP_LOG("selftest: FAIL: link: %s (%s:%d)\n", what, __FILE__, __LINE__); \
            sFail++;                                                                \
        }                                                                           \
    } while (0)

static void Report(const char *what, u32 failuresBefore)
{
    if (sFail == failuresBefore)
        MP_LOG("selftest: link: %s OK\n", what);
    else
        MP_LOG("selftest: link: %s FAILED (%u)\n", what, (unsigned)(sFail - failuresBefore));
}

static u32 sRng = 0x4C494E4Bu; // "LINK"

static u32 Rand(void)
{
    sRng ^= sRng << 13;
    sRng ^= sRng >> 17;
    sRng ^= sRng << 5;
    return sRng;
}

// ===========================================================================
// 1. Parsers
// ===========================================================================

static const u8 sCtlTypes[] =
{
    MP_MSG_LINK_JOIN, MP_MSG_LINK_LEAVE, MP_MSG_LINK_GROUP, MP_MSG_LINK_END, MP_MSG_LINK_OPEN,
    MP_MSG_LINK_CLOSE, MP_MSG_LINK_START, MP_MSG_LINK_STATUS, MP_MSG_LINK_BUS_START, MP_MSG_LINK_BUS_END,
    MP_MSG_LINK_DONE, // PS-051
};

static void FixtureCtl(u8 type, struct MpMsgLinkCtl *c)
{
    memset(c, 0, sizeof(*c));
    switch (type)
    {
    case MP_MSG_LINK_JOIN:      c->arg1 = 0x06; break;
    case MP_MSG_LINK_LEAVE:     break;
    case MP_MSG_LINK_GROUP:     c->groupId = 3; c->arg1 = 0x0B; c->arg2 = 2; break;
    case MP_MSG_LINK_END:       c->groupId = 3; c->arg1 = MP_LINK_END_LOST; break;
    case MP_MSG_LINK_STATUS:    c->groupId = 3; c->arg1 = 0x05; break;
    case MP_MSG_LINK_BUS_START: c->groupId = 3; c->arg1 = 9; c->arg2 = 4; break;
    case MP_MSG_LINK_BUS_END:   c->groupId = 3; c->arg1 = 9; break;
    default:                    c->groupId = 3; c->arg1 = 7; break; // OPEN / CLOSE / START
    }
}

static u8 ParseCtlBytes(u8 type, u8 b0, u8 b1, u8 b2, u8 b3)
{
    struct MpMsgLinkCtl out;
    u8 p[4];

    p[0] = b0; p[1] = b1; p[2] = b2; p[3] = b3;
    return MpProto_ParseLinkCtl(type, p, sizeof(p), &out);
}

static void FixtureRow(struct MpMsgLinkRow *row, u8 count)
{
    u32 i, j;

    memset(row, 0, sizeof(*row));
    row->groupId = 2;
    row->busEpoch = 5;
    row->count = count;
    row->rowSeq = 0xBEEF;
    for (i = 0; i < count; i++)
    {
        for (j = 0; j < MP_LINK_CMD_WORDS; j++)
            row->cmds[i][j] = (u16)(0x1000 * (i + 1) + j);
    }
}

static bool8 RowEquals(const struct MpMsgLinkRow *a, const struct MpMsgLinkRow *b)
{
    // Field by field: the struct has padding after `count`.
    return a->groupId == b->groupId && a->busEpoch == b->busEpoch && a->count == b->count
        && a->rowSeq == b->rowSeq && memcmp(a->cmds, b->cmds, sizeof(a->cmds)) == 0;
}

static void TestParsers(void)
{
    u8 buf[MP_MAX_PACKET_SIZE + 8];
    u8 copy[MP_MAX_PACKET_SIZE + 8];
    struct MpMsgLinkCtl ctl, ctlOut;
    struct MpMsgLinkCmd cmd, cmdOut;
    struct MpMsgLinkRow row, rowOut;
    struct MpMsgHeader hdr;
    u32 failuresBefore = sFail;
    u32 t, len, cut, bit, n;
    u16 written;
    u8 r1, r2;

    // --- control messages ---
    for (t = 0; t < ARRAY_COUNT(sCtlTypes); t++)
    {
        u8 type = sCtlTypes[t];

        FixtureCtl(type, &ctl);
        written = MpProto_WriteLinkCtl(buf, sizeof(buf), type, &ctl);
        L_CHECK(written == MP_HEADER_SIZE + MP_LINK_CTL_SIZE, "ctl writer size");
        L_CHECK(MpProto_ParseHeader(buf, written, &hdr) && hdr.type == type && hdr.version == MP_PROTOCOL_VERSION, "ctl header");
        L_CHECK(MpProto_ParseLinkCtl(type, buf + 4, hdr.length, &ctlOut) == MP_PARSE_OK
             && memcmp(&ctl, &ctlOut, sizeof(ctl)) == 0, "ctl round trip");
        for (cut = 0; cut < MP_LINK_CTL_SIZE; cut++)
            L_CHECK(MpProto_ParseLinkCtl(type, buf + 4, cut, &ctlOut) == MP_PARSE_ERR_TRUNCATED, "ctl truncated");
        memcpy(copy, buf + 4, MP_LINK_CTL_SIZE);
        copy[MP_LINK_CTL_SIZE] = 0;
        L_CHECK(MpProto_ParseLinkCtl(type, copy, MP_LINK_CTL_SIZE + 1, &ctlOut) == MP_PARSE_ERR_OVERSIZED, "ctl oversized");
        for (bit = 0; bit < MP_LINK_CTL_SIZE * 8; bit++)
        {
            memcpy(copy, buf + 4, MP_LINK_CTL_SIZE);
            copy[bit / 8] ^= (u8)(1 << (bit % 8));
            r1 = MpProto_ParseLinkCtl(type, copy, MP_LINK_CTL_SIZE, &ctlOut);
            r2 = MpProto_ParseLinkCtl(type, copy, MP_LINK_CTL_SIZE, &ctlOut);
            L_CHECK(r1 == r2, "ctl bit flip deterministic");
        }
        L_CHECK(MpProto_IsLinkCtlType(type), "ctl type recognised");
    }
    L_CHECK(MpProto_WriteLinkCtl(buf, sizeof(buf), MP_MSG_LINK_ROW, &ctl) == 0, "ctl writer refuses ROW");
    L_CHECK(MpProto_WriteLinkCtl(buf, 7, MP_MSG_LINK_JOIN, &ctl) == 0, "ctl writer small buffer");
    // targeted
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_JOIN, 0, 0x01, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "JOIN with one member");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_JOIN, 0, 0x00, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "JOIN with no member");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_JOIN, 0, 0x13, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "JOIN with slot 4");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_JOIN, 9, 0x0F, 9, 9) == MP_PARSE_OK, "JOIN with 4 members, reserved ignored");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_GROUP, 0, 0x03, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "GROUP with group id 0");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_GROUP, 1, 0x03, 2, 0) == MP_PARSE_ERR_BAD_FIELD, "GROUP with link id == count");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_GROUP, 1, 0x03, 1, 0) == MP_PARSE_OK, "GROUP link id 1 of 2");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_END, 0, 0, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "END with reason 0");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_END, 0, MP_LINK_END_REFUSED, 0, 0) == MP_PARSE_OK, "END for a refused request (group 0)");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_OPEN, 0, 1, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "OPEN with group id 0");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_STATUS, 1, 0x10, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "STATUS with link id 4 open");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_BUS_START, 1, 0, 1, 0) == MP_PARSE_ERR_BAD_FIELD, "BUS_START with epoch 0");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_BUS_END, 1, 0, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "BUS_END with epoch 0");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_DONE, 0, 0, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "DONE with group id 0 (PS-051)");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_DONE, 2, 0x10, 0, 0) == MP_PARSE_ERR_BAD_FIELD, "DONE with link id 4 done (PS-051)");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_DONE, 2, 0x03, 7, 9) == MP_PARSE_OK, "DONE mask 0x3, arg2 / reserved ignored (PS-051)");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_END, 2, MP_LINK_END_DONE, 0, 0) == MP_PARSE_OK, "END with reason DONE (PS-051)");
    L_CHECK(ParseCtlBytes(MP_MSG_LINK_CMD, 1, 1, 1, 1) == MP_PARSE_ERR_BAD_FIELD, "ctl parser refuses CMD");
    L_CHECK(ParseCtlBytes(0x7F, 1, 1, 1, 1) == MP_PARSE_ERR_BAD_FIELD, "ctl parser refuses an unassigned LINK_* type");

    // --- LINK_CMD ---
    memset(&cmd, 0, sizeof(cmd));
    cmd.groupId = 4;
    cmd.busEpoch = 200;
    for (n = 0; n < MP_LINK_CMD_WORDS; n++)
        cmd.cmd[n] = (u16)(0xBBBB - n);
    written = MpProto_WriteLinkCmd(buf, sizeof(buf), &cmd);
    L_CHECK(written == MP_HEADER_SIZE + MP_LINK_CMD_SIZE, "CMD writer size");
    L_CHECK(MpProto_ParseLinkCmd(buf + 4, MP_LINK_CMD_SIZE, &cmdOut) == MP_PARSE_OK && memcmp(&cmd, &cmdOut, sizeof(cmd)) == 0, "CMD round trip");
    for (cut = 0; cut < MP_LINK_CMD_SIZE; cut++)
        L_CHECK(MpProto_ParseLinkCmd(buf + 4, cut, &cmdOut) == MP_PARSE_ERR_TRUNCATED, "CMD truncated");
    L_CHECK(MpProto_ParseLinkCmd(buf + 4, MP_LINK_CMD_SIZE + 1, &cmdOut) == MP_PARSE_ERR_OVERSIZED, "CMD oversized");
    memset(copy, 0, sizeof(copy));
    copy[0] = 1;
    copy[1] = 1;
    L_CHECK(MpProto_ParseLinkCmd(copy, MP_LINK_CMD_SIZE, &cmdOut) == MP_PARSE_ERR_BAD_FIELD, "CMD with all-zero words");
    memcpy(copy, buf + 4, MP_LINK_CMD_SIZE);
    copy[0] = 0;
    L_CHECK(MpProto_ParseLinkCmd(copy, MP_LINK_CMD_SIZE, &cmdOut) == MP_PARSE_ERR_BAD_FIELD, "CMD with group id 0");
    for (bit = 0; bit < MP_LINK_CMD_SIZE * 8; bit++)
    {
        memcpy(copy, buf + 4, MP_LINK_CMD_SIZE);
        copy[bit / 8] ^= (u8)(1 << (bit % 8));
        r1 = MpProto_ParseLinkCmd(copy, MP_LINK_CMD_SIZE, &cmdOut);
        r2 = MpProto_ParseLinkCmd(copy, MP_LINK_CMD_SIZE, &cmdOut);
        L_CHECK(r1 == r2, "CMD bit flip deterministic");
    }

    // --- LINK_ROW, 2..4 members ---
    for (n = 2; n <= MP_LINK_MAX_MEMBERS; n++)
    {
        FixtureRow(&row, (u8)n);
        written = MpProto_WriteLinkRow(buf, sizeof(buf), &row);
        L_CHECK(written == MP_HEADER_SIZE + MP_LINK_ROW_SIZE(n), "ROW writer size");
        L_CHECK(MpProto_ParseLinkRow(buf + 4, MP_LINK_ROW_SIZE(n), &rowOut) == MP_PARSE_OK
             && RowEquals(&row, &rowOut), "ROW round trip");
        for (cut = 0; cut < MP_LINK_ROW_SIZE(n); cut++)
            L_CHECK(MpProto_ParseLinkRow(buf + 4, cut, &rowOut) != MP_PARSE_OK, "ROW truncated");
        L_CHECK(MpProto_ParseLinkRow(buf + 4, MP_LINK_ROW_SIZE(n) + 1, &rowOut) != MP_PARSE_OK, "ROW oversized");
        for (bit = 0; bit < (u32)MP_LINK_ROW_SIZE(n) * 8; bit++)
        {
            memcpy(copy, buf + 4, MP_LINK_ROW_SIZE(n));
            copy[bit / 8] ^= (u8)(1 << (bit % 8));
            r1 = MpProto_ParseLinkRow(copy, MP_LINK_ROW_SIZE(n), &rowOut);
            r2 = MpProto_ParseLinkRow(copy, MP_LINK_ROW_SIZE(n), &rowOut);
            L_CHECK(r1 == r2, "ROW bit flip deterministic");
            if (r1 == MP_PARSE_OK)
                L_CHECK(rowOut.count == n, "ROW bit flip keeps count consistent with length");
        }
    }
    FixtureRow(&row, 2);
    MpProto_WriteLinkRow(buf, sizeof(buf), &row);
    memcpy(copy, buf + 4, MP_LINK_ROW_SIZE(2));
    copy[2] = 1;
    L_CHECK(MpProto_ParseLinkRow(copy, MP_LINK_ROW_SIZE(2), &rowOut) == MP_PARSE_ERR_BAD_FIELD, "ROW with 1 member");
    copy[2] = 5;
    L_CHECK(MpProto_ParseLinkRow(copy, MP_LINK_ROW_SIZE(2), &rowOut) == MP_PARSE_ERR_BAD_FIELD, "ROW with 5 members");
    row.count = 5;
    L_CHECK(MpProto_WriteLinkRow(buf, sizeof(buf), &row) == 0, "ROW writer refuses 5 members");

    // --- garbage: every LINK parser over random buffers ---
    for (n = 0; n < 30000; n++)
    {
        len = Rand() % (MP_MAX_PACKET_SIZE + 1);
        for (cut = 0; cut < len; cut++)
            copy[cut] = (u8)Rand();
        if (n % 3 == 0 && len >= 3)
            copy[2] = (u8)(2 + Rand() % 3); // plausible ROW counts reach the body checks
        MpProto_ParseLinkCtl(sCtlTypes[n % ARRAY_COUNT(sCtlTypes)], copy, len, &ctlOut);
        MpProto_ParseLinkCmd(copy, len, &cmdOut);
        if (MpProto_ParseLinkRow(copy, len, &rowOut) == MP_PARSE_OK)
            L_CHECK(rowOut.count >= 2 && rowOut.count <= MP_LINK_MAX_MEMBERS && len == (u32)MP_LINK_ROW_SIZE(rowOut.count), "garbage ROW accepted only when consistent");
    }
    Report("LINK_* parsers (round trip, truncated, oversized, bit flips, 30000 garbage, targeted)", failuresBefore);
}

// ===========================================================================
// 2. Two game instances on the real link stack
// ===========================================================================

#define LINK_PORT_FIRST     27550
#define LINK_PORT_LAST      27559
#define LINK_STATE_CAP      16384
#define LINK_BLOCK_SIZE     200
#define LINK_FRAME_LIMIT    2000000     // safety cap; waits are bounded by LINK_TIME_LIMIT_MS
#define LINK_TIME_LIMIT_MS  8000

#define S_HOST  0
#define S_C1    1
#define S_C2    2
#define S_COUNT 3

#define G_A     0
#define G_B     1
#define G_COUNT 2

struct GameInst
{
    u8 session;
    u8 advanceIn;           // emulates Task_TriggerHandshake: set gShouldAdvanceLinkState after N ticks
    u32 trainerId;
    MainCallback callback2;
    u8 mainState;
    struct SaveBlock1 save1;
    struct SaveBlock2 save2;
    u8 link[LINK_STATE_CAP];
};

static struct GameInst sGames[G_COUNT];
static u8 sNeutralLink[LINK_STATE_CAP];
static struct SaveBlock1 *sSavedPtr1;
static struct SaveBlock2 *sSavedPtr2;
static MainCallback sSavedCallback2;
static u8 sSavedMainState;
static u16 sPort;
static s8 sEntered = -1;

static void Sel(u8 session)
{
    MpSession_SelectInstance(session);
}

// Swap game instance `g` in: its link.c state, save blocks and main callback.
static void Enter(u8 g)
{
    struct GameInst *gi = &sGames[g];

    sEntered = (s8)g;
    Sel(gi->session);
    MP_LinkSelftestState(gi->link, sizeof(gi->link), TRUE);
    gSaveBlock1Ptr = &gi->save1;
    gSaveBlock2Ptr = &gi->save2;
    gMain.callback2 = gi->callback2;
    gMain.state = gi->mainState;
}

static void Leave(void)
{
    struct GameInst *gi;

    if (sEntered < 0)
        return;
    gi = &sGames[sEntered];
    MP_LinkSelftestState(gi->link, sizeof(gi->link), FALSE);
    gi->callback2 = gMain.callback2;
    gi->mainState = gMain.state;
    gSaveBlock1Ptr = sSavedPtr1;
    gSaveBlock2Ptr = sSavedPtr2;
    gMain.callback2 = sSavedCallback2;
    gMain.state = sSavedMainState;
    sEntered = -1;
}

static void TickGame(u8 g)
{
    Enter(g);
    if (sGames[g].advanceIn != 0 && --sGames[g].advanceIn == 0)
        gShouldAdvanceLinkState = 1;
    HandleLinkConnection();
    Leave();
}

static void DrainEvents(void)
{
    struct MpEvent ev;

    while (MP_PollEvent(&ev))
        ;
}

static void PumpNet(void)
{
    u8 i;

    for (i = 0; i < S_COUNT; i++)
    {
        Sel(i);
        MP_Update();
        DrainEvents();
    }
}

// One frame: the network, then each game in `mask` (bit = game) ticks once.
static void Frame(u8 mask)
{
    u8 g;

    PumpNet();
    for (g = 0; g < G_COUNT; g++)
    {
        if (mask & (1 << g))
            TickGame(g);
    }
}

typedef bool8 (*GameCond)(u8 g);

// Runs frames until cond holds for every game in `mask`. Returns TRUE if it did.
static bool8 RunUntil(GameCond cond, u8 mask, u8 tickMask)
{
    u32 start = MpTransport_GetTimeMs();
    u32 frames;
    u8 g;

    for (frames = 0; frames < LINK_FRAME_LIMIT && (u32)(MpTransport_GetTimeMs() - start) < LINK_TIME_LIMIT_MS; frames++)
    {
        bool8 all = TRUE;

        for (g = 0; g < G_COUNT; g++)
        {
            if (mask & (1 << g))
            {
                bool8 ok;

                Enter(g);
                ok = cond(g);
                Leave();
                if (!ok)
                    all = FALSE;
            }
        }
        if (all)
            return TRUE;
        Frame(tickMask);
    }
    return FALSE;
}

static void RunFrames(u32 count, u8 tickMask)
{
    while (count-- != 0)
        Frame(tickMask);
}

static bool8 CondGrouped(u8 g)        { return MP_LinkGetState() == MP_LINK_STATE_GROUPED; }
static bool8 CondTwoOnCable(u8 g)     { return GetLinkPlayerCount_2() >= 2; }
static bool8 CondExchanged(u8 g)      { return gReceivedRemoteLinkPlayers == TRUE; }
static bool8 CondTaskFinished(u8 g)   { return IsLinkTaskFinished(); }
static bool8 CondBothBlocks(u8 g)     { return (GetBlockReceivedStatus() & 3) == 3; }
static bool8 CondClosed(u8 g)         { return !gReceivedRemoteLinkPlayers; }
static bool8 CondLinkError(u8 g)      { return gMain.callback2 == CB2_LinkError; }
static bool8 CondSessionIn(u8 g)      { return MP_GetState() == MP_STATE_IN_SESSION; }

static bool8 CondBacklog(u8 g)
{
    struct MpLinkCableInfo info;

    MpLink_CableGetInfo(&info);
    return info.queued >= 60; // 4 blocks of 16 commands from A
}

static bool8 CondQueueEmpty(u8 g)
{
    struct MpLinkCableInfo info;

    MpLink_CableGetInfo(&info);
    return info.queued == 0;
}

static void SetName(u8 *dest, const char *ascii)
{
    u32 i;

    memset(dest, EOS, PLAYER_NAME_LENGTH + 1);
    for (i = 0; ascii[i] != '\0' && i < PLAYER_NAME_LENGTH; i++)
        dest[i] = (u8)(CHAR_A + (ascii[i] - 'A'));
}

static void InitGame(u8 g, u8 session, const char *name, u32 trainerId)
{
    struct GameInst *gi = &sGames[g];

    memset(gi, 0, sizeof(*gi));
    gi->session = session;
    gi->trainerId = trainerId;
    SetName(gi->save2.playerName, name);
    gi->save2.playerGender = (g == G_A) ? MALE : FEMALE;
    gi->save2.playerTrainerId[0] = (u8)trainerId;
    gi->save2.playerTrainerId[1] = (u8)(trainerId >> 8);
    gi->save2.playerTrainerId[2] = (u8)(trainerId >> 16);
    gi->save2.playerTrainerId[3] = (u8)(trainerId >> 24);
    memcpy(gi->link, sNeutralLink, sizeof(gi->link)); // a freshly booted link.c
    gi->callback2 = NULL;
}

static void FillPattern(u8 *dst, u32 trainerId, u8 round)
{
    u32 i;

    for (i = 0; i < LINK_BLOCK_SIZE; i++)
        dst[i] = (u8)(trainerId * 13u + round * 29u + i * 3u + (i >> 4));
}

static bool8 PatternMatches(const u16 *recv, u32 trainerId, u8 round)
{
    u8 expect[LINK_BLOCK_SIZE];

    FillPattern(expect, trainerId, round);
    return memcmp(recv, expect, LINK_BLOCK_SIZE) == 0;
}

static void OpenBoth(void)
{
    u8 g;

    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        gLinkType = LINKTYPE_TRADE_SETUP;
        OpenLink();
        ResetTasks(); // Task_TriggerHandshake is emulated by advanceIn
        Leave();
        sGames[g].advanceIn = 5;
    }
}

// OpenLink on both, the master advances, the player-data exchange completes. Checks gLinkPlayers.
static void DoExchange(const char *what)
{
    u8 g;

    OpenBoth();
    L_CHECK(RunUntil(CondTwoOnCable, 0x3, 0x3), "both see 2 players on the cable (handshake)");
    RunFrames(30, 0x3); // the game's masters wait 30 frames before advancing
    Enter(G_A);
    L_CHECK(IsLinkMaster(), "link id 0 is the master");
    CheckShouldAdvanceLinkState();
    Leave();
    Enter(G_B);
    L_CHECK(!IsLinkMaster(), "link id 1 is not the master");
    Leave();
    L_CHECK(RunUntil(CondExchanged, 0x3, 0x3), what);
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        L_CHECK(GetMultiplayerId() == g, "GetMultiplayerId follows slot order");
        L_CHECK(GetLinkPlayerCount() == 2, "2 link players");
        L_CHECK(gLinkPlayers[0].trainerId == sGames[G_A].trainerId, "gLinkPlayers[0] is A");
        L_CHECK(gLinkPlayers[1].trainerId == sGames[G_B].trainerId, "gLinkPlayers[1] is B");
        L_CHECK(StringCompare(gLinkPlayers[0].name, sGames[G_A].save2.playerName) == 0, "gLinkPlayers[0] name");
        L_CHECK(StringCompare(gLinkPlayers[1].name, sGames[G_B].save2.playerName) == 0, "gLinkPlayers[1] name");
        L_CHECK(gLinkPlayers[1].gender == FEMALE && gLinkPlayers[0].gender == MALE, "gLinkPlayers gender");
        L_CHECK(gLinkPlayers[g].linkType == LINKTYPE_TRADE_SETUP, "gLinkPlayers link type");
        L_CHECK((gLinkStatus & LINK_STAT_CONN_ESTABLISHED) && !(gLinkStatus & LINK_STAT_ERRORS), "connection established, no errors");
        Leave();
    }
}

// Both send a 200-byte block, both receive both. `round` changes the pattern.
static void DoBlockRound(u8 round)
{
    u8 g;

    L_CHECK(RunUntil(CondTaskFinished, 0x3, 0x3), "link task idle before SendBlock");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        FillPattern(gBlockSendBuffer, sGames[g].trainerId, round);
        L_CHECK(SendBlock(0, gBlockSendBuffer, LINK_BLOCK_SIZE), "SendBlock accepted");
        Leave();
    }
    L_CHECK(RunUntil(CondBothBlocks, 0x3, 0x3), "both blocks received on both sides");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        L_CHECK(PatternMatches(gBlockRecvBuffer[0], sGames[G_A].trainerId, round), "block from A intact");
        L_CHECK(PatternMatches(gBlockRecvBuffer[1], sGames[G_B].trainerId, round), "block from B intact");
        ResetBlockReceivedFlags();
        Leave();
    }
}

static void DoClose(void)
{
    u8 g;

    L_CHECK(RunUntil(CondTaskFinished, 0x3, 0x3), "link task idle before closing");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        SetCloseLinkCallback();
        Leave();
    }
    L_CHECK(RunUntil(CondClosed, 0x3, 0x3), "both closed the link (SetCloseLinkCallback)");
    RunFrames(3, 0x3);
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        L_CHECK(gLink.state <= LINK_STATE_START1 && !(gLinkStatus & LINK_STAT_CONN_ESTABLISHED), "cable closed after CloseLink");
        Leave();
    }
}

// A streams 4 blocks while B is frozen (no game ticks); B then catches up. The row path (PS-052:
// whole blocks off), so the rows pile up past the 50-row report cap.
static void DoStall(void)
{
    struct MpLinkCableInfo info;
    struct MpLinkCableStats stats;
    u8 round;

    MP_LinkSetFastBlocks(FALSE);
    for (round = 10; round < 14; round++)
    {
        L_CHECK(RunUntil(CondTaskFinished, 0x1, 0x1), "A idle before the next block");
        Enter(G_A);
        FillPattern(gBlockSendBuffer, sGames[G_A].trainerId, round);
        SendBlock(0, gBlockSendBuffer, LINK_BLOCK_SIZE);
        Leave();
        RunFrames(20, 0x1); // only A ticks
    }
    L_CHECK(RunUntil(CondBacklog, 0x2, 0x1), "rows pile up for the stalled member");
    Enter(G_B);
    MpLink_CableGetInfo(&info);
    L_CHECK(info.queued > QUEUE_CAPACITY, "stalled member has more than 50 rows waiting");
    Leave();
    TickGame(G_B);
    Enter(G_B);
    L_CHECK(gLink.recvQueue.count <= QUEUE_CAPACITY && gLastRecvQueueCount == gLink.recvQueue.count, "reported queue capped at 50");
    L_CHECK(!(gLinkStatus & LINK_STAT_ERRORS), "no link error while catching up");
    Leave();
    L_CHECK(RunUntil(CondQueueEmpty, 0x2, 0x3), "stalled member drains its backlog");
    RunFrames(3, 0x3);
    Enter(G_B);
    L_CHECK(PatternMatches(gBlockRecvBuffer[0], sGames[G_A].trainerId, 13), "after catching up, the last block from A is intact");
    L_CHECK(!(gLinkStatus & LINK_STAT_ERRORS) && gMain.callback2 != CB2_LinkError, "catch-up without a link error");
    MpLink_GetCableStats(&stats);
    L_CHECK(stats.catchUpRows > 0, "PS-052: the stalled member played backlogged block rows several per tick");
    ResetBlockReceivedFlags();
    Leave();
    Enter(G_A);
    ResetBlockReceivedFlags();
    Leave();
    MP_LinkSetFastBlocks(TRUE);
}

// PS-052: the same with whole blocks. B is frozen while A sends 4 blocks, then B ticks again. B's
// game never takes the blocks (its received flags stay set), so each one waits as long as the GBA
// cable would have needed for it, then overwrites the previous one, like the cable; nothing is lost
// and nothing errors.
static void DoStallFast(void)
{
    struct MpLinkCableInfo info;
    struct MpLinkCableStats stats;
    u8 round;

    for (round = 20; round < 24; round++)
    {
        L_CHECK(RunUntil(CondTaskFinished, 0x1, 0x1), "PS-052: A idle before the next whole block");
        Enter(G_A);
        FillPattern(gBlockSendBuffer, sGames[G_A].trainerId, round);
        L_CHECK(SendBlock(0, gBlockSendBuffer, LINK_BLOCK_SIZE), "PS-052: SendBlock accepted");
        L_CHECK(IsLinkTaskFinished(), "PS-052: a whole block leaves at once (the link task is finished)");
        Leave();
        RunFrames(3, 0x1); // only A ticks
    }
    RunFrames(10, 0x0);
    Enter(G_B);
    MpLink_CableGetInfo(&info);
    L_CHECK(info.queued >= 4, "PS-052: the 4 whole blocks wait for the stalled member");
    Leave();
    L_CHECK(RunUntil(CondQueueEmpty, 0x2, 0x3), "PS-052: the stalled member takes its whole blocks");
    RunFrames(3, 0x3);
    Enter(G_B);
    L_CHECK(PatternMatches(gBlockRecvBuffer[0], sGames[G_A].trainerId, 23), "PS-052: the last whole block from A is intact");
    L_CHECK(!(gLinkStatus & LINK_STAT_ERRORS) && gMain.callback2 != CB2_LinkError, "PS-052: no link error");
    MpLink_GetCableStats(&stats);
    L_CHECK(stats.holdTicks > 0, "PS-052: a block waited while the game had not taken the previous one");
    ResetBlockReceivedFlags();
    Leave();
    Enter(G_A);
    ResetBlockReceivedFlags();
    Leave();
}

static bool8 HostOn(u8 session, const char *name)
{
    bool8 ok = FALSE;

    Sel(session);
    MP_SetNameOverride(name);
    for (sPort = LINK_PORT_FIRST; sPort <= LINK_PORT_LAST && !ok; sPort++)
        ok = MP_Host(sPort);
    sPort--;
    return ok;
}

static bool8 JoinOn(u8 session, const char *name)
{
    Sel(session);
    MP_SetNameOverride(name);
    return MP_Join("127.0.0.1", sPort);
}

static bool8 CondSessionOf(u8 session)
{
    Sel(session);
    return MP_GetState() == MP_STATE_IN_SESSION;
}

static bool8 WaitSession(u8 session)
{
    u32 start = MpTransport_GetTimeMs();

    while (!CondSessionOf(session) && (u32)(MpTransport_GetTimeMs() - start) < 5000)
        PumpNet();
    return CondSessionOf(session);
}

static void LeaveAll(void)
{
    u32 start;
    u8 i;
    bool8 open;

    for (i = 0; i < S_COUNT; i++)
    {
        Sel(i);
        MP_Leave();
    }
    start = MpTransport_GetTimeMs();
    do
    {
        PumpNet();
        open = FALSE;
        for (i = 0; i < S_COUNT; i++)
        {
            Sel(i);
            open = open || MpTransport_IsOpen();
        }
    } while (open && (u32)(MpTransport_GetTimeMs() - start) < 3000);
    for (i = 0; i < S_COUNT; i++)
        MpSession_ResetInstance(i);
}

// Scenario A: the host only sequences; clients 1 and 2 link.
static void ScenarioHostNotMember(void)
{
    struct MpLinkStats stats;
    u32 failuresBefore = sFail;
    u8 g;

    InitGame(G_A, S_C1, "ALICE", 0x0001A11Cu);
    InitGame(G_B, S_C2, "BOB", 0x000B0B0Bu);
    L_CHECK(HostOn(S_HOST, "Host"), "host on a port in 27550..27559");
    L_CHECK(JoinOn(S_C1, "Alice") && WaitSession(S_C1), "client 1 joins");
    L_CHECK(JoinOn(S_C2, "Bob") && WaitSession(S_C2), "client 2 joins");
    PumpNet();

    Enter(G_A);
    L_CHECK(!MP_LinkJoin(0x0A), "MP_LinkJoin refuses a mask with an empty slot");
    L_CHECK(!MP_LinkJoin(0x05), "MP_LinkJoin refuses a mask without our slot");
    L_CHECK(MP_LinkJoin(0x06), "client 1 asks for slots 1+2");
    Leave();
    RunFrames(20, 0x3);
    Enter(G_A);
    L_CHECK(MP_LinkGetState() == MP_LINK_STATE_REQUESTED, "one request alone does not form a group");
    Leave();
    Enter(G_B);
    L_CHECK(MP_LinkJoin(0x06), "client 2 asks for slots 1+2");
    Leave();
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "both grouped");
    Enter(G_A); L_CHECK(MP_LinkGetLinkId() == 0, "slot 1 is link id 0"); Leave();
    Enter(G_B); L_CHECK(MP_LinkGetLinkId() == 1, "slot 2 is link id 1"); Leave();
    Report("A: link group of two clients (host not a member)", failuresBefore);

    failuresBefore = sFail;
    DoExchange("player-data exchange completes on both (host relays)");
    Report("A: OpenLink + player-data exchange, gLinkPlayers correct on both", failuresBefore);

    failuresBefore = sFail;
    DoBlockRound(1);
    DoBlockRound(2);
    Report("A: SendBlock exchanges both ways (2 rounds)", failuresBefore);

    failuresBefore = sFail;
    DoStall();
    Report("A: a stalled member catches up (stall, not desync; 50-row cap)", failuresBefore);

    failuresBefore = sFail;
    DoStallFast();
    Report("A: PS-052 a stalled member catches up on whole blocks", failuresBefore);

    failuresBefore = sFail;
    DoClose();
    DoExchange("player-data exchange after re-open (new bus on the same group)");
    DoBlockRound(3);
    Report("A: close + re-open on the same group", failuresBefore);

    // PS-047: a member sends a LINK_CMD no game sends (INIT_BLOCK of 0xFFFF bytes). The host
    // bus refuses it and ends the group: both cables report the error.
    failuresBefore = sFail;
    {
        u16 bad[MP_LINK_CMD_WORDS];

        memset(bad, 0, sizeof(bad));
        bad[0] = LINKCMD_INIT_BLOCK;
        bad[1] = 0xFFFF;
        Enter(G_A);
        MpLink_CableSend(bad);
        Leave();
    }
    L_CHECK(RunUntil(CondLinkError, 0x3, 0x3), "a refused LINK_CMD: both members reach CB2_LinkError");
    Sel(S_HOST);
    MpLink_GetStats(&stats);
    L_CHECK(stats.cmdsRefused == 1, "the host counted one refused command");
    Report("A: host bus pre-filter ends the group on a refused LINK_CMD (PS-047)", failuresBefore);

    // Close both cables and leave the group first, so no fuzzed message can ever reach link.c
    // (the fuzz below targets the session layer; link.c itself is fuzzed by the hardening group). A member that is not open never accepts rows.
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        CloseLink();
        MP_LinkLeave();
        Leave();
    }
    RunFrames(10, 0x3);

    // Wrong-direction / garbage LINK messages at the host and a client: dropped, no crash.
    failuresBefore = sFail;
    {
        u8 junk[MP_LINK_ROW_SIZE(2)];
        u32 i;

        Sel(S_HOST);
        memset(junk, 0x11, sizeof(junk));
        L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_CONTROL, MP_MSG_LINK_ROW, junk, sizeof(junk)), "host refuses a ROW from a client");
        L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_CONTROL, MP_MSG_LINK_GROUP, junk, 4), "host refuses a GROUP from a client");
        L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_PRESENCE, MP_MSG_LINK_OPEN, junk, 4), "host refuses LINK_* on channel 1");
        L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_CONTROL, 0x7E, junk, 4), "host refuses an unassigned LINK_* type");
        for (i = 0; i < 2000; i++)
        {
            u32 len = Rand() % sizeof(junk);
            u32 k;

            for (k = 0; k < len; k++)
                junk[k] = (u8)Rand();
            MpLink_OnHostReceive((u8)(1 + Rand() % 2), MP_CHANNEL_CONTROL, (u8)(MP_MSG_LINK_FIRST + Rand() % 32), junk, len);
            Sel(S_C1);
            MpLink_OnClientReceive(MP_CHANNEL_CONTROL, (u8)(MP_MSG_LINK_FIRST + Rand() % 32), junk, len);
            Sel(S_HOST);
        }
    }
    // The fuzzing above may have ended the group (random LEAVE/OPEN/CLOSE): that is allowed,
    // only crashes and corruption are failures. Rebuild a clean link for the disconnect test.
    Report("A: wrong-direction and random LINK_* messages are dropped safely", failuresBefore);

    failuresBefore = sFail;
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        MP_LinkLeave(); // whatever the fuzzing left behind
        Leave();
    }
    RunFrames(10, 0x3);
    for (g = 0; g < G_COUNT; g++)
    {
        memcpy(sGames[g].link, sNeutralLink, sizeof(sGames[g].link));
        sGames[g].callback2 = NULL;
        sGames[g].advanceIn = 0;
    }
    Enter(G_A); MP_LinkJoin(0x06); Leave();
    Enter(G_B); MP_LinkJoin(0x06); Leave();
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "regrouped after the fuzzing");
    DoExchange("player-data exchange before the disconnect test");
    // Client 2 leaves the session while the cable is open.
    Sel(S_C2);
    MP_Leave();
    L_CHECK(RunUntil(CondLinkError, 0x1, 0x3), "survivor reaches CB2_LinkError");
    Enter(G_A);
    L_CHECK(gLinkErrorOccurred && !gReceivedRemoteLinkPlayers, "survivor: gLinkErrorOccurred, link closed");
    L_CHECK(MP_LinkGetState() == MP_LINK_STATE_NONE && MP_LinkGetEndReason() == MP_LINK_END_LOST, "survivor: group ended with LOST");
    Leave();
    Enter(G_B);
    L_CHECK(gMain.callback2 == CB2_LinkError && MP_LinkGetEndReason() == MP_LINK_END_SESSION, "leaver: its own cable reports the error too");
    Leave();
    Sel(S_HOST);
    MpLink_GetStats(&stats);
    L_CHECK(stats.rowsEmitted > 0 && stats.groupsFormed >= 2, "host sequenced rows for a group it is not in");
    Report("A: a member leaving the session -> the game's link-error path", failuresBefore);

    LeaveAll();
}

// Scenario B: the host is a link member (direct calls, no network on its side).
static void ScenarioHostMember(void)
{
    u32 failuresBefore = sFail;

    InitGame(G_A, S_HOST, "HOST", 0x00C0FFEEu);
    InitGame(G_B, S_C1, "CARL", 0x00012345u);
    L_CHECK(HostOn(S_HOST, "Host"), "host on a port in 27550..27559");
    L_CHECK(JoinOn(S_C1, "Carl") && WaitSession(S_C1), "client joins");
    PumpNet();
    Enter(G_A); L_CHECK(MP_LinkJoin(0x03), "host asks for slots 0+1"); Leave();
    Enter(G_B); L_CHECK(MP_LinkJoin(0x03), "client asks for slots 0+1"); Leave();
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "both grouped");
    DoExchange("player-data exchange with the host as link master");
    DoBlockRound(1);
    Enter(G_A); L_CHECK(MP_LinkTimeControlsLocked(), "PS-048: pause / speed-up locked while grouped (host)"); Leave();
    Enter(G_B); L_CHECK(MP_LinkTimeControlsLocked(), "PS-048: pause / speed-up locked while grouped (client)"); Leave();
    Report("B: host as link member: exchange + SendBlock", failuresBefore);

    failuresBefore = sFail;
    Enter(G_B);
    MP_LinkLeave(); // leaves the link (not the session) with the cable open
    Leave();
    L_CHECK(RunUntil(CondLinkError, 0x1, 0x3), "host member reaches CB2_LinkError");
    Enter(G_A);
    L_CHECK(MP_LinkGetEndReason() == MP_LINK_END_LEFT, "host member: group ended with LEFT");
    L_CHECK(MP_GetState() == MP_STATE_IN_SESSION, "the session itself is unaffected");
    Leave();
    Report("B: a member leaving the link while open -> link-error path", failuresBefore);

    // PS-048: the error screen's A button cleans up, then ReloadSave(). The clean-up must close
    // the cable, leave the link group and keep the session. (ReloadSave itself needs the real
    // game and a save file: manual test, see the PS-048 card.)
    failuresBefore = sFail;
    Enter(G_A);
    gBattleTypeFlags = BATTLE_TYPE_LINK | BATTLE_TYPE_LINK_IN_BATTLE;
    MP_LinkPrepareErrorRecovery();
    L_CHECK(!gReceivedRemoteLinkPlayers && !gLinkErrorOccurred && gBattleTypeFlags == 0, "recovery: link and battle flags cleared");
    L_CHECK(MP_LinkGetState() == MP_LINK_STATE_NONE && !MP_LinkTimeControlsLocked(), "recovery: out of the link group, pause / speed-up allowed again");
    L_CHECK(MP_GetState() == MP_STATE_IN_SESSION, "recovery: still in the MP session");
    Leave();
    // After recovery the same players can link again.
    Enter(G_A); L_CHECK(MP_LinkJoin(0x03), "recovery: host asks for a new group"); Leave();
    Enter(G_B); MP_LinkLeave(); L_CHECK(MP_LinkJoin(0x03), "recovery: client asks for a new group"); Leave();
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "recovery: regrouped after the link error");
    Report("B: link-error recovery clean-up keeps the session (PS-048)", failuresBefore);

    // BUG-004: both cancel in the trade menu (SetCloseLinkCallback on both). A finishes its
    // close first and leaves the link group at once, while B still has the rows with A's
    // READY_CLOSE_LINK queued. B must still finish its close cleanly: no link error, no hang.
    failuresBefore = sFail;
    Enter(G_A); gMain.callback2 = NULL; Leave();            // forget the error screens of the test above
    Enter(G_B); gMain.callback2 = NULL; Leave();
    DoExchange("BUG-004: player-data exchange");
    L_CHECK(RunUntil(CondTaskFinished, 0x3, 0x3), "BUG-004: link task idle");
    Enter(G_A); SetCloseLinkCallback(); Leave();
    Enter(G_B); SetCloseLinkCallback(); Leave();
    RunFrames(3, 0x3);                                      // both send READY_CLOSE_LINK
    L_CHECK(RunUntil(CondClosed, 0x1, 0x1), "BUG-004: A closes (B not ticking)");
    Enter(G_A); MP_LinkLeave(); Leave();                    // A's exit leaves the group right away
    RunFrames(20, 0x0);                                     // LINK_END reaches B, rows still queued
    L_CHECK(RunUntil(CondClosed, 0x2, 0x2), "BUG-004: B finishes its close");
    Enter(G_B);
    L_CHECK(gMain.callback2 != CB2_LinkError && !gLinkErrorOccurred, "BUG-004: B closed cleanly, no link error");
    Leave();
    Report("B: BUG-004 a partner leaves right after its close: the other still closes cleanly", failuresBefore);

    LeaveAll();
}

// ===========================================================================
// 3. PS-051: the agreed exit of a direct trade (and battle) on the real link stack
// ===========================================================================
//
// What trade.c does for a direct trade when both players cancel in the trade menu: the leader
// (link id 0) decides "both cancelled", queues BOTH_CANCEL (a 20-byte block, sent 5 frames
// later) and agrees (MP_TradeOnBothCancel -> MP_LinkActivityAgreed); the follower agrees when
// the block arrives. Each then fades and closes its own cable (MP_LinkActivityTryFinish), with
// no close handshake. Variations: the follower's game stalled 1..60 frames (its rows pile up
// while the leader closes and the bus ends under it), the leader slower than the follower,
// after a completed trade (block exchange, the vanilla close, re-open on the same group), and
// lag / jitter (the follower's network pump withheld at random, so control messages and rows
// arrive late and in bursts; channel 0 is reliable and ordered, so they cannot reorder).
// Required: no link error (not even a suppressed one) and no trace dump on either side, the
// follower gets BOTH_CANCEL intact, both cables close, the group ends with DONE on both.

struct ExitCase
{
    const char *name;
    u8 followerStall;   // follower game ticks start this many frames after the leader's decision
    u8 leaderFade;      // frames from the decision until the leader tries to close
    u8 followerFade;    // frames from BOTH_CANCEL until the follower tries to close
    bool8 afterTrade;   // a completed trade (block round + vanilla close + re-open) first
    u8 jitterPct;       // % of frames the follower's network pump is withheld
};

static const struct ExitCase sExitCases[] =
{
    { "follower slower by 1 frame",                 1, 16, 16, FALSE, 0 },
    { "follower slower by 5 frames",                5, 16, 16, FALSE, 0 },
    { "follower slower by 20 frames",              20,  2, 16, FALSE, 0 },
    { "follower slower by 60 frames, leader quick",60,  0, 16, FALSE, 0 },
    { "leader slower (follower closes first)",      0, 60,  2, FALSE, 0 },
    { "after a completed trade, follower slower",  30, 16, 16, TRUE,  0 },
    { "after a completed trade, leader slower",     0, 40,  0, TRUE,  0 },
    { "lag and jitter",                            10, 16, 16, FALSE, 30 },
    { "after a trade, slow follower, heavy jitter",45,  0,  5, TRUE,  50 },
    { "leader slower, jitter",                      0, 50,  1, FALSE, 40 },
};

struct ExitSim
{
    bool8 agreed;
    bool8 closed;
    bool8 gotCancel;
    u16 fadeLeft;
};

static struct ExitSim sExit[G_COUNT];

// One frame: the network (the follower's pump maybe withheld), then the games in tickMask.
static void ExitFrame(u8 jitterPct, u8 followerSession, u8 tickMask)
{
    u8 i, g;

    for (i = 0; i < S_COUNT; i++)
    {
        if (jitterPct != 0 && i == followerSession && (Rand() % 100) < jitterPct)
            continue;
        Sel(i);
        MP_Update();
        DrainEvents();
    }
    for (g = 0; g < G_COUNT; g++)
    {
        if (tickMask & (1 << g))
            TickGame(g);
    }
}

// The trade menu's side of one game, after its tick: agree on BOTH_CANCEL, fade, close.
static void ExitStep(u8 g)
{
    struct ExitSim *x = &sExit[g];

    Enter(g);
    if (g == G_B && !x->agreed && (GetBlockReceivedStatus() & 1))
    {
        x->gotCancel = (gBlockRecvBuffer[0][0] == LINKCMD_BOTH_CANCEL_TRADE && gBlockRecvBuffer[0][1] == 0);
        ResetBlockReceivedFlags();
        MP_LinkActivityAgreed("selftest follower: BOTH_CANCEL received");
        x->agreed = TRUE;
    }
    if (g == G_A && (GetBlockReceivedStatus() & 1))
        ResetBlockReceivedFlags(); // our own block's echo
    if (x->agreed && !x->closed)
    {
        if (x->fadeLeft > 0)
            x->fadeLeft--;
        else if (MP_LinkActivityTryFinish())
            x->closed = TRUE;
    }
    Leave();
}

// Diagnostics: says at which stage a game first reached CB2_LinkError (once per game per case).
static u8 sDiagSeen;

static void ExitDiag(const char *caseName, const char *stage, u32 frame)
{
    u8 g;

    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        if (gMain.callback2 == CB2_LinkError && !(sDiagSeen & (1 << g)))
        {
            sDiagSeen |= (u8)(1 << g);
            MP_LOG("selftest: link: PS-051 diag: case '%s': %s reached CB2_LinkError %s (frame %u; status 0x%08X, err %u, hw %u, link state %u, remote players %u, suppress %u, mp state %u end %u, finishing %u, rejects %u, dumps %u)\n",
                   caseName, g == G_A ? "the leader" : "the follower", stage, (unsigned)frame, (unsigned)gLinkStatus,
                   (unsigned)gLinkErrorOccurred, (unsigned)gLink.hardwareError, (unsigned)gLink.state, (unsigned)gReceivedRemoteLinkPlayers,
                   (unsigned)gSuppressLinkErrorMessage, (unsigned)MP_LinkGetState(), (unsigned)MP_LinkGetEndReason(),
                   (unsigned)MP_LinkIsFinishing(), (unsigned)MP_LinkGetRejectCount(), (unsigned)MP_LinkTraceGetDumpCount());
        }
        Leave();
    }
}

static void RunExitCase(const struct ExitCase *c, u8 followerSession, u8 mask)
{
    u32 failuresBefore = sFail;
    u32 dumpsBefore;
    u32 start, frame = 0;
    u16 linkData[10];
    u8 sendIn = 5; // QUEUE_DELAY_DATA
    u8 g;

    sDiagSeen = 0;
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        gMain.callback2 = NULL;
        SetSuppressLinkErrorMessage(FALSE);  // the field return does this after every exit
        gLinkErrorOccurred = FALSE;
        L_CHECK(MP_LinkJoin(mask), "PS-051: join for the case");
        Leave();
    }
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "PS-051: grouped");
    ExitDiag(c->name, "while grouping (before the exchange)", 0);
    DoExchange("PS-051: player-data exchange");
    ExitDiag(c->name, "during the player-data exchange", 0);
    if (c->afterTrade)
    {
        DoBlockRound(7);    // the trade's data
        DoClose();          // CB2_SaveAndEndTrade's close (vanilla handshake, both in step)
        DoExchange("PS-051: the trade menu re-opens the link after the trade");
        ExitDiag(c->name, "during the completed trade", 0);
    }
    L_CHECK(RunUntil(CondTaskFinished, 0x3, 0x3), "PS-051: link idle in the trade menu");
    ExitDiag(c->name, "before the exit", 0);

    MpLink_TraceSelftestEndIncident();
    dumpsBefore = MP_LinkTraceGetDumpCount();
    memset(sExit, 0, sizeof(sExit));
    sExit[G_A].agreed = TRUE;
    sExit[G_A].fadeLeft = c->leaderFade;
    sExit[G_B].fadeLeft = c->followerFade;
    Enter(G_A);
    MP_LinkActivityAgreed("selftest leader: both cancelled"); // Leader_HandleCommunication
    Leave();
    memset(linkData, 0, sizeof(linkData));
    linkData[0] = LINKCMD_BOTH_CANCEL_TRADE;

    start = MpTransport_GetTimeMs();
    while ((u32)(MpTransport_GetTimeMs() - start) < LINK_TIME_LIMIT_MS)
    {
        bool8 done = TRUE;

        ExitFrame(c->jitterPct, followerSession, (frame >= c->followerStall) ? 0x3 : 0x1);
        if (sendIn != 0 && --sendIn == 0)
        {
            Enter(G_A);
            L_CHECK(SendBlock(0, linkData, sizeof(linkData)), "PS-051: the leader's BOTH_CANCEL block starts");
            Leave();
        }
        // The leader's fade / exit only starts once the trade menu's queue sent the block
        // (CB_InitExitCanceledTrade checks GetNumQueuedActions() == 0).
        if (sendIn == 0)
            ExitStep(G_A);
        if (frame >= c->followerStall)
            ExitStep(G_B);
        frame++;
        ExitDiag(c->name, sExit[G_A].closed ? "during the exit (leader closed)" : "during the exit (leader open)", frame);
        if (sDiagSeen != 0)
            break; // fail fast; the checks below say why
        for (g = 0; g < G_COUNT; g++)
        {
            Enter(g);
            if (!sExit[g].closed || MP_LinkGetState() != MP_LINK_STATE_NONE)
                done = FALSE;
            Leave();
        }
        if (done)
            break;
    }
    // A few more frames: nothing may go wrong after the exit either.
    RunFrames(10, 0x3);
    ExitDiag(c->name, "after the exit", frame);

    L_CHECK(sExit[G_B].gotCancel, "PS-051: the follower received BOTH_CANCEL intact");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        L_CHECK(sExit[g].closed && !gReceivedRemoteLinkPlayers, g == G_A ? "PS-051: the leader closed its cable" : "PS-051: the follower closed its cable");
        L_CHECK(gMain.callback2 != CB2_LinkError, g == G_A ? "PS-051: no CB2_LinkError on the leader" : "PS-051: no CB2_LinkError on the follower");
        L_CHECK(!gLinkErrorOccurred, g == G_A ? "PS-051: no link error at all on the leader (not even suppressed)" : "PS-051: no link error at all on the follower (not even suppressed)");
        L_CHECK(MP_LinkGetState() == MP_LINK_STATE_NONE && MP_LinkGetEndReason() == MP_LINK_END_DONE,
                g == G_A ? "PS-051: the leader's group ended with DONE" : "PS-051: the follower's group ended with DONE");
        L_CHECK(MP_GetState() == MP_STATE_IN_SESSION, "PS-051: the session is unaffected");
        if (sFail != failuresBefore && g == G_B)
            MP_LOG("selftest: link: PS-051 case '%s': leader closed %u, follower closed %u, follower link state %u end %u, frames %u\n",
                   c->name, (unsigned)sExit[G_A].closed, (unsigned)sExit[G_B].closed, (unsigned)MP_LinkGetState(),
                   (unsigned)MP_LinkGetEndReason(), (unsigned)frame);
        Leave();
    }
    L_CHECK(MP_LinkTraceGetDumpCount() == dumpsBefore, "PS-051: no link trace dump (no incident) during the agreed exit");
    {
        char what[128];

        snprintf(what, sizeof(what), "PS-051 agreed trade exit: %s", c->name);
        Report(what, failuresBefore);
    }
    // Independent cases: whatever happened, nothing of this case's link is left for the next one.
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        CloseLink();
        MP_LinkLeave();
        gMain.callback2 = NULL;
        gLinkErrorOccurred = FALSE;
        SetSuppressLinkErrorMessage(FALSE);
        Leave();
    }
    RunFrames(5, 0x3);
    if (sFail != failuresBefore)
    {
        // A failed case may leave link.c anywhere: the next case starts from a freshly booted
        // link.c. (A passing case keeps its state, so a leftover from a clean exit still shows.)
        for (g = 0; g < G_COUNT; g++)
        {
            memcpy(sGames[g].link, sNeutralLink, sizeof(sGames[g].link));
            sGames[g].callback2 = NULL;
            sGames[g].advanceIn = 0;
        }
    }
    MpLink_TraceSelftestEndIncident();
}

static void ScenarioAgreedExit(bool8 hostIsMember)
{
    u32 failuresBefore = sFail;
    u32 dumpsBefore, i;
    u8 mask, followerSession;
    u8 g;

    if (hostIsMember)
    {
        InitGame(G_A, S_HOST, "HOST", 0x00C0FFEEu);
        InitGame(G_B, S_C1, "CARL", 0x00012345u);
        mask = 0x03;
        followerSession = S_C1;
    }
    else
    {
        InitGame(G_A, S_C1, "ALICE", 0x0001A11Cu);
        InitGame(G_B, S_C2, "BOB", 0x000B0B0Bu);
        mask = 0x06;
        followerSession = S_C2;
    }
    L_CHECK(HostOn(S_HOST, "Host"), "PS-051: host on a port in 27550..27559");
    L_CHECK(JoinOn(S_C1, "Carl") && WaitSession(S_C1), "PS-051: client 1 joins");
    if (!hostIsMember)
        L_CHECK(JoinOn(S_C2, "Bob") && WaitSession(S_C2), "PS-051: client 2 joins");
    PumpNet();
    Report(hostIsMember ? "PS-051 set-up (host is the leader)" : "PS-051 set-up (host only sequences)", failuresBefore);

    if (hostIsMember)
    {
        for (i = 0; i < ARRAY_COUNT(sExitCases); i++)
            RunExitCase(&sExitCases[i], followerSession, mask);
    }
    else
    {
        RunExitCase(&sExitCases[3], followerSession, mask);
        RunExitCase(&sExitCases[4], followerSession, mask);
        RunExitCase(&sExitCases[8], followerSession, mask);
    }

    // Part A: the flight recorder dumps once for a forced error (MP_LinkRejectData on the
    // leader, then the hardware error, the link error and the follower's bus end: one incident).
    failuresBefore = sFail;
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        gMain.callback2 = NULL;
        gLinkErrorOccurred = FALSE;
        L_CHECK(MP_LinkJoin(mask), "PS-051 trace: join");
        Leave();
    }
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "PS-051 trace: grouped");
    DoExchange("PS-051 trace: player-data exchange");
    MpLink_TraceSelftestEndIncident();
    dumpsBefore = MP_LinkTraceGetDumpCount();
    Enter(G_A);
    MP_LinkRejectData("selftest: a forced error (PS-051 flight recorder)");
    Leave();
    L_CHECK(MP_LinkTraceGetDumpCount() == dumpsBefore + 1, "PS-051 trace: a forced error dumps the trace at once");
    L_CHECK(RunUntil(CondLinkError, 0x3, 0x3), "PS-051 trace: both reach the link-error path (no agreement)");
    RunFrames(10, 0x3);
    L_CHECK(MP_LinkTraceGetDumpCount() == dumpsBefore + 1, "PS-051 trace: one dump per incident (the follow-up errors are the same incident)");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        CloseLink();
        MP_LinkLeave();
        gMain.callback2 = NULL;
        gLinkErrorOccurred = FALSE;
        SetSuppressLinkErrorMessage(FALSE);
        Leave();
    }
    RunFrames(10, 0x3);
    MpLink_TraceSelftestEndIncident();
    Report("PS-051 flight recorder: one dump on a forced error", failuresBefore);

    LeaveAll();
}

// ===========================================================================
// 4. PS-052: the fast cable on the real link stack
// ===========================================================================

enum
{
    NET_CLEAN,
    NET_JITTER,     // the laggy session's network pump is withheld 40 % of the frames
    NET_LAG,        // the laggy session's network pump runs every 6th frame (about 100 ms at 60 fps)
};

static const char *const sNetNames[] = { "clean", "jitter", "lag" };

// One frame: the network (one session's pump maybe withheld), then both games tick.
static void NetFrame(u8 net, u8 laggySession, u32 frame)
{
    u8 i, g;

    for (i = 0; i < S_COUNT; i++)
    {
        if (i == laggySession && ((net == NET_JITTER && (Rand() % 100) < 40) || (net == NET_LAG && (frame % 6) != 0)))
            continue;
        Sel(i);
        MP_Update();
        DrainEvents();
    }
    for (g = 0; g < G_COUNT; g++)
        TickGame(g);
}

static bool8 SetUpPair(bool8 hostIsMember, u8 *mask, u8 *laggySession)
{
    bool8 ok = TRUE;

    if (hostIsMember)
    {
        InitGame(G_A, S_HOST, "HOST", 0x00C0FFEEu);
        InitGame(G_B, S_C1, "CARL", 0x00012345u);
        *mask = 0x03;
        *laggySession = S_C1;
    }
    else
    {
        InitGame(G_A, S_C1, "ALICE", 0x0001A11Cu);
        InitGame(G_B, S_C2, "BOB", 0x000B0B0Bu);
        *mask = 0x06;
        *laggySession = S_C2;
    }
    ok = ok && HostOn(S_HOST, "Host");
    ok = ok && JoinOn(S_C1, "Carl") && WaitSession(S_C1);
    if (!hostIsMember)
        ok = ok && JoinOn(S_C2, "Bob") && WaitSession(S_C2);
    PumpNet();
    return ok;
}

// Join the group, open the cable and run the player-data exchange; the link task is then idle.
static bool8 LinkUp(u8 mask, const char *what)
{
    u32 failuresBefore = sFail;
    u8 g;

    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        gMain.callback2 = NULL;
        gLinkErrorOccurred = FALSE;
        SetSuppressLinkErrorMessage(FALSE);
        L_CHECK(MP_LinkJoin(mask), "PS-052: join");
        Leave();
    }
    L_CHECK(RunUntil(CondGrouped, 0x3, 0x3), "PS-052: grouped");
    DoExchange(what);
    L_CHECK(RunUntil(CondTaskFinished, 0x3, 0x3), "PS-052: link task idle after the exchange");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        ResetBlockReceivedFlags();
        Leave();
    }
    return sFail == failuresBefore;
}

// Close both cables and leave the group, whatever happened; a failed case restarts link.c.
static void LinkDown(u32 failuresBefore)
{
    u8 g;

    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        CloseLink();
        MP_LinkLeave();
        gMain.callback2 = NULL;
        gLinkErrorOccurred = FALSE;
        SetSuppressLinkErrorMessage(FALSE);
        Leave();
    }
    RunFrames(5, 0x3);
    if (sFail != failuresBefore)
    {
        for (g = 0; g < G_COUNT; g++)
        {
            memcpy(sGames[g].link, sNeutralLink, sizeof(sGames[g].link));
            sGames[g].callback2 = NULL;
            sGames[g].advanceIn = 0;
        }
    }
    MpLink_TraceSelftestEndIncident();
}

// --- 4a. Blocks of every size interleaved with rows: intact and in order ---------------------

#define STREAM_MARKER           0x3A00  // + sender link id: not a LINKCMD, link.c ignores it
#define STREAM_MAX_EVENTS       48
#define STREAM_TIME_LIMIT_MS    20000

// A sends every size, the big ones included (they arrive in gDecompressionBuffer, which the two
// game instances of this process share; only A sends them, so both sides see A's data there).
static const u16 sStreamSizesA[] =
{
    1, 2, 13, 14, 15, 27, 28, 29, 100, 200, 254, 255, BLOCK_BUFFER_SIZE, BLOCK_BUFFER_SIZE + 1, 300, 499,
    MP_LINK_BLOCK_MAX, MP_LINK_BLOCK_MAX + 1, 0x800, MP_LINK_MAX_BLOCK_SIZE,
};
static const u16 sStreamSizesB[] = { 1, 14, 15, 28, 64, 128, 255, BLOCK_BUFFER_SIZE, 7, 3 };

struct StreamSide
{
    u16 events[STREAM_MAX_EVENTS];  // block size, 0 = a marker command row
    u8 count;
    u8 sent;
    u8 recvIdx[G_COUNT];            // [receiving game] the next event expected from this sender
};

static struct StreamSide sStream[G_COUNT];
static u32 sStreamBad;
static u8 sBigSrc[MP_LINK_MAX_BLOCK_SIZE + 16]; // SendBlock above 0x100 bytes sends from the caller's buffer (LinkCB_BlockSend reads up to 13 bytes past it)
static u8 sSavedDecompression[MP_LINK_MAX_BLOCK_SIZE];

static u8 StreamByte(u8 sender, u8 seq, u32 i)
{
    return (u8)(sender * 0x5Bu + seq * 0x1Du + i * 7u + (i >> 7));
}

static u16 StreamWord(u8 sender, u8 seq, u32 j)
{
    return (u16)(0x1000u * sender + seq * 0x31u + j);
}

static void StreamBad(const char *what, u8 receiver, u8 sender, u32 idx)
{
    if (sStreamBad < 10)
        MP_LOG("selftest: FAIL: link: PS-052 stream: %s (game %u from link id %u, event %u)\n", what, (unsigned)receiver, (unsigned)sender, (unsigned)idx);
    sStreamBad++;
}

static void StreamObserver(bool8 isBlock, u8 who, const u16 (*row)[MP_LINK_CMD_WORDS], u16 size)
{
    u8 r, s;
    u32 i, idx;

    if (sEntered < 0 || sEntered >= G_COUNT)
        return;
    r = (u8)sEntered;
    if (isBlock)
    {
        const u8 *data;

        if (who >= G_COUNT)
        {
            StreamBad("a block from a link id not in the group", r, who, 0);
            return;
        }
        idx = sStream[who].recvIdx[r];
        if (idx >= sStream[who].count || sStream[who].events[idx] != size)
        {
            StreamBad("a block out of order or of the wrong size", r, who, idx);
            return;
        }
        data = (size > BLOCK_BUFFER_SIZE) ? (const u8 *)gDecompressionBuffer : (const u8 *)gBlockRecvBuffer[who];
        for (i = 0; i < size; i++)
        {
            if (data[i] != StreamByte(who, (u8)idx, i))
            {
                StreamBad("a block's data is not intact", r, who, idx);
                break;
            }
        }
        sStream[who].recvIdx[r]++;
        return;
    }
    for (s = 0; s < G_COUNT; s++)
    {
        u16 w0 = row[s][0];

        if (w0 == 0 || w0 == LINKCMD_INIT_BLOCK || w0 == LINKCMD_CONT_BLOCK)
            continue;
        idx = sStream[s].recvIdx[r];
        if (w0 != STREAM_MARKER + s)
        {
            StreamBad("an unexpected command in a row", r, s, idx);
            continue;
        }
        if (idx >= sStream[s].count || sStream[s].events[idx] != 0 || row[s][1] != idx)
        {
            StreamBad("a command row out of order", r, s, idx);
            continue;
        }
        for (i = 2; i < MP_LINK_CMD_WORDS; i++)
        {
            if (row[s][i] != StreamWord(s, (u8)idx, i))
            {
                StreamBad("a command row's words are not intact", r, s, idx);
                break;
            }
        }
        sStream[s].recvIdx[r]++;
    }
}

static void StreamScript(u8 g, const u16 *sizes, u32 count)
{
    struct StreamSide *x = &sStream[g];
    u32 i;

    memset(x, 0, sizeof(*x));
    for (i = 0; i < count && x->count + 2 < STREAM_MAX_EVENTS; i++)
    {
        x->events[x->count++] = 0;          // a command row
        x->events[x->count++] = sizes[i];   // then a block
    }
    x->events[x->count++] = 0;
}

// TRUE once every game has received the sender's events before `upTo`.
static bool8 StreamAllReceived(u8 sender, u32 upTo)
{
    u8 r;

    for (r = 0; r < G_COUNT; r++)
    {
        if (sStream[sender].recvIdx[r] < upTo)
            return FALSE;
    }
    return TRUE;
}

// The game side of one sender, after its tick: the next event once the link task is idle.
static void StreamSend(u8 g)
{
    struct StreamSide *x = &sStream[g];
    u16 size;
    u32 i;

    // A test artefact, not a game rule: the two game instances share gDecompressionBuffer, so a
    // block above 0x100 bytes waits until both have taken the previous one (else one side's next
    // block would overwrite the other side's buffer before it is checked).
    if (x->sent < x->count && x->events[x->sent] > BLOCK_BUFFER_SIZE && !StreamAllReceived(g, x->sent))
        return;
    Enter(g);
    if (x->sent < x->count && IsLinkTaskFinished())
    {
        size = x->events[x->sent];
        if (size == 0)
        {
            gSendCmd[0] = STREAM_MARKER + g;
            gSendCmd[1] = x->sent;
            for (i = 2; i < CMD_LENGTH; i++)
                gSendCmd[i] = StreamWord(g, x->sent, i);
            x->sent++;
        }
        else
        {
            u8 *src = (size > BLOCK_BUFFER_SIZE) ? sBigSrc : gBlockSendBuffer;

            for (i = 0; i < size; i++)
                src[i] = StreamByte(g, x->sent, i);
            if (SendBlock(0, src, size))
                x->sent++;
            else
                StreamBad("SendBlock refused while the link task was idle", g, g, x->sent);
        }
    }
    Leave();
}

static bool8 StreamDone(void)
{
    u8 s, r;

    for (s = 0; s < G_COUNT; s++)
    {
        for (r = 0; r < G_COUNT; r++)
        {
            if (sStream[s].recvIdx[r] < sStream[s].count)
                return FALSE;
        }
    }
    return TRUE;
}

static void RunStreamCase(bool8 hostIsMember, bool8 fast, u8 net, bool8 slowConsumer)
{
    struct MpLinkCableStats before, after;
    u32 failuresBefore = sFail;
    u32 rejectsBefore = MP_LinkGetRejectCount();
    u32 start, frame = 0;
    u32 fastA = 0, rowsA = 0, i;
    u8 mask, laggy, g;
    char what[160];

    snprintf(what, sizeof(what), "PS-052 blocks 1..0x4000 + rows, in order and intact: %s, %s, %s%s",
             hostIsMember ? "host is a member" : "host only sequences", fast ? "whole blocks" : "rows only (fallback)",
             sNetNames[net], slowConsumer ? ", slow consumer" : "");
    L_CHECK(SetUpPair(hostIsMember, &mask, &laggy), "PS-052: session set-up");
    MP_LinkSetFastBlocks(fast);
    LinkUp(mask, "PS-052: player-data exchange before the stream");
    StreamScript(G_A, sStreamSizesA, ARRAY_COUNT(sStreamSizesA));
    StreamScript(G_B, sStreamSizesB, ARRAY_COUNT(sStreamSizesB));
    for (i = 0; i < ARRAY_COUNT(sStreamSizesA); i++)
    {
        if (fast && sStreamSizesA[i] <= MP_LINK_BLOCK_MAX)
            fastA++;
        else
            rowsA++;
    }
    sStreamBad = 0;
    memcpy(sSavedDecompression, gDecompressionBuffer, sizeof(sSavedDecompression));
    Enter(G_A);
    MpLink_GetCableStats(&before);
    Leave();
    MpLink_SetSelftestObserver(StreamObserver);

    start = MpTransport_GetTimeMs();
    while (!StreamDone() && (u32)(MpTransport_GetTimeMs() - start) < STREAM_TIME_LIMIT_MS && sStreamBad == 0)
    {
        bool8 linkError = FALSE;

        NetFrame(net, laggy, frame);
        for (g = 0; g < G_COUNT; g++)
        {
            Enter(g);
            if (gMain.callback2 == CB2_LinkError || (gLinkStatus & LINK_STAT_ERRORS))
                linkError = TRUE;
            // The consumer: like the battle's VBlank copy every frame, or a slow menu every 7th.
            if (!slowConsumer || (frame % 7) == 0)
                ResetBlockReceivedFlags();
            Leave();
        }
        if (linkError)
            break;
        StreamSend(G_A);
        StreamSend(G_B);
        frame++;
    }
    MpLink_SetSelftestObserver(NULL);

    L_CHECK(sStreamBad == 0, "PS-052: every block and command row arrived intact and in order");
    L_CHECK(StreamDone(), "PS-052: both sides received every event of both senders (their own included)");
    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        L_CHECK(gMain.callback2 != CB2_LinkError && !gLinkErrorOccurred && !(gLinkStatus & LINK_STAT_ERRORS), "PS-052: no link error during the stream");
        Leave();
    }
    L_CHECK(MP_LinkGetRejectCount() == rejectsBefore, "PS-052: nothing was rejected");
    Enter(G_A);
    MpLink_GetCableStats(&after);
    Leave();
    L_CHECK(after.blocksSentFast - before.blocksSentFast == fastA, "PS-052: A sent the blocks up to MP_LINK_BLOCK_MAX whole (when on)");
    L_CHECK(after.blocksSentRows - before.blocksSentRows == rowsA, "PS-052: A sent the bigger blocks (or all, when off) as rows");
    if (sFail != failuresBefore)
        MP_LOG("selftest: link: PS-052 stream: frames %u; A received A %u/%u B %u/%u; B received A %u/%u B %u/%u\n", (unsigned)frame,
               (unsigned)sStream[G_A].recvIdx[G_A], (unsigned)sStream[G_A].count, (unsigned)sStream[G_B].recvIdx[G_A], (unsigned)sStream[G_B].count,
               (unsigned)sStream[G_A].recvIdx[G_B], (unsigned)sStream[G_A].count, (unsigned)sStream[G_B].recvIdx[G_B], (unsigned)sStream[G_B].count);
    else
        MP_LOG("selftest: link: PS-052 stream (%s): %u frames; A: rows %u (catch-up %u), held %u ticks\n", what, (unsigned)frame,
               (unsigned)(after.rowsPlayed - before.rowsPlayed), (unsigned)(after.catchUpRows - before.catchUpRows),
               (unsigned)(after.holdTicks - before.holdTicks));
    memcpy(gDecompressionBuffer, sSavedDecompression, sizeof(sSavedDecompression));
    LinkDown(failuresBefore);
    MP_LinkSetFastBlocks(TRUE);
    LeaveAll();
    Report(what, failuresBefore);
}

// LINK_BLOCK parser cases (protocol.md 8.3).
static void TestBlockParser(void)
{
    static struct MpMsgLinkBlock sIn, sOut;
    static u8 sBuf[MP_MAX_PACKET_SIZE + 8];
    u32 failuresBefore = sFail;
    struct MpMsgHeader hdr;
    u16 len, size;
    u32 i, k;

    memset(&sIn, 0, sizeof(sIn));
    sIn.groupId = 3;
    sIn.busEpoch = 9;
    sIn.linkId = 1;
    for (size = 1; size <= MP_LINK_BLOCK_MAX; size = (size < 20) ? size + 1 : size + 37)
    {
        sIn.size = size;
        for (i = 0; i < size; i++)
            sIn.data[i] = (u8)(i * 11 + size);
        len = MpProto_WriteLinkBlock(sBuf, MP_MAX_PACKET_SIZE, &sIn);
        L_CHECK(len == MP_HEADER_SIZE + MP_LINK_BLOCK_SIZE(size) && len <= MP_MAX_PACKET_SIZE, "LINK_BLOCK: written length");
        L_CHECK(MpProto_ParseHeader(sBuf, len, &hdr) && hdr.type == MP_MSG_LINK_BLOCK, "LINK_BLOCK: header");
        L_CHECK(MpProto_ParseLinkBlock(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE, &sOut) == MP_PARSE_OK
             && sOut.size == size && sOut.groupId == 3 && sOut.busEpoch == 9 && sOut.linkId == 1
             && memcmp(sOut.data, sIn.data, size) == 0, "LINK_BLOCK: round trip");
        L_CHECK(MpProto_ParseLinkBlock(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE - 1, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BLOCK: one byte short");
        sBuf[len] = 0;
        L_CHECK(MpProto_ParseLinkBlock(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE + 1, &sOut) == MP_PARSE_ERR_OVERSIZED, "LINK_BLOCK: one byte long");
    }
    sIn.size = MP_LINK_BLOCK_MAX;
    len = MpProto_WriteLinkBlock(sBuf, MP_MAX_PACKET_SIZE, &sIn);
    L_CHECK(len == MP_MAX_PACKET_SIZE, "LINK_BLOCK: the biggest whole block fills a packet exactly");
    sIn.size = 0;
    L_CHECK(MpProto_WriteLinkBlock(sBuf, MP_MAX_PACKET_SIZE, &sIn) == 0, "LINK_BLOCK: size 0 is not written");
    sIn.size = MP_LINK_BLOCK_MAX + 1;
    L_CHECK(MpProto_WriteLinkBlock(sBuf, sizeof(sBuf), &sIn) == 0, "LINK_BLOCK: a block above MP_LINK_BLOCK_MAX is not written");
    // Targeted bad fields on a valid 10-byte block.
    sIn.size = 10;
    len = MpProto_WriteLinkBlock(sBuf, MP_MAX_PACKET_SIZE, &sIn);
    {
        u8 *p = sBuf + MP_HEADER_SIZE;
        u32 n = len - MP_HEADER_SIZE;

        p[0] = 0;  L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: groupId 0"); p[0] = 3;
        p[1] = 0;  L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: busEpoch 0"); p[1] = 9;
        p[2] = 4;  L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: link id 4"); p[2] = 1;
        p[4] = 0; p[5] = 0; L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: size 0");
        p[4] = (u8)(MP_LINK_BLOCK_MAX + 1); p[5] = (u8)((MP_LINK_BLOCK_MAX + 1) >> 8);
        L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: size above MP_LINK_BLOCK_MAX");
        p[4] = 0xFF; p[5] = 0xFF; L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BLOCK: size 0xFFFF");
        p[4] = 11; p[5] = 0; L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BLOCK: size larger than the payload");
        p[4] = 9;  L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_ERR_OVERSIZED, "LINK_BLOCK: size smaller than the payload");
        p[4] = 10; L_CHECK(MpProto_ParseLinkBlock(p, n, &sOut) == MP_PARSE_OK, "LINK_BLOCK: restored");
        for (i = 0; i < MP_LINK_BLOCK_HEADER; i++)
            L_CHECK(MpProto_ParseLinkBlock(p, i, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BLOCK: shorter than the header");
        L_CHECK(MpProto_ParseLinkBlock(NULL, 0, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BLOCK: NULL");
    }
    // Garbage: whatever parses must be self-consistent.
    for (k = 0; k < 30000; k++)
    {
        u32 n = Rand() % (MP_MAX_PAYLOAD_SIZE + 4);

        for (i = 0; i < n; i++)
            sBuf[i] = (u8)Rand();
        if ((k & 1) && n >= MP_LINK_BLOCK_HEADER)
        {
            sBuf[4] = (u8)(n - MP_LINK_BLOCK_HEADER); // often a matching size
            sBuf[5] = (u8)((n - MP_LINK_BLOCK_HEADER) >> 8);
        }
        if (MpProto_ParseLinkBlock(sBuf, n, &sOut) == MP_PARSE_OK)
            L_CHECK(sOut.size >= 1 && sOut.size <= MP_LINK_BLOCK_MAX && n == (u32)MP_LINK_BLOCK_SIZE(sOut.size)
                 && sOut.groupId != 0 && sOut.busEpoch != 0 && sOut.linkId < MP_LINK_MAX_MEMBERS, "LINK_BLOCK: garbage that parses is consistent");
    }
    Report("PS-052 LINK_BLOCK parser (round trip, sizes, bad fields, garbage)", failuresBefore);
}

// A whole block for a link id or of a size the game must not take never reaches link.c's buffers:
// the member drops it (wrong link id), the host never relays it (size), link.c rejects a size above
// gDecompressionBuffer.
static void TestDeliverBounds(void)
{
    static u8 sData[MP_LINK_BLOCK_MAX];
    u32 failuresBefore = sFail;
    u32 rejects = MP_LinkGetRejectCount();
    u16 canary;

    memset(sData, 0x5A, sizeof(sData));
    InitGame(G_A, S_HOST, "SOLO", 1);
    Enter(G_A);
    gLink.state = LINK_STATE_CONN_ESTABLISHED;
    canary = gBlockRecvBuffer[1][0];
    MP_LinkDeliverWholeBlock(MAX_LINK_PLAYERS, sData, 10);
    MP_LinkDeliverWholeBlock(0xFF, sData, 10);
    MP_LinkDeliverWholeBlock(1, NULL, 10);
    L_CHECK(gBlockRecvBuffer[1][0] == canary && !gBlockReceivedStatus[1], "PS-052: a whole block for a bad link id or with no data is ignored");
    MP_LinkDeliverWholeBlock(1, sData, 0);
    L_CHECK(!gBlockReceivedStatus[1] && MP_LinkGetRejectCount() == rejects + 1, "PS-052: a whole block of size 0 is rejected");
    gRemoteLinkPlayersNotReceived[1] = FALSE;
    MP_LinkDeliverWholeBlock(1, sData, 6);
    L_CHECK(gBlockReceivedStatus[1] && ((u8 *)gBlockRecvBuffer[1])[5] == 0x5A, "PS-052: a valid whole block sets the received flag");
    CloseLink();
    Leave();
    memcpy(sGames[G_A].link, sNeutralLink, sizeof(sGames[G_A].link));
    MpLink_TraceSelftestEndIncident(); // the rejection above dumped the trace once
    Report("PS-052 whole-block delivery bounds", failuresBefore);
}

// --- 4b. Measurements: a battle-like exchange ------------------------------------------------
//
// The link master sends a battle controller command (a 0x38-byte block: 8-byte header + 0x30), the
// slave waits for it and answers with a 12-byte block (header + one return value), the master
// waits for the answer: one exchange, as in a battle turn (CHOOSEACTION -> reply, MOVEANIMATION
// -> controller done, ...). MEASURE_EXCHANGES of them, timed in game frames.

#define MEASURE_EXCHANGES   30
#define MEASURE_CMD_SIZE    0x38
#define MEASURE_REPLY_SIZE  12

struct MeasureResult
{
    u32 frames;
    u32 exchanges;
    struct MpLinkCableStats a;
    struct MpLinkCableStats b;
};

static void MeasureFill(u8 *dst, u16 size, u8 seq, u8 who)
{
    u32 i;

    for (i = 0; i < size; i++)
        dst[i] = (u8)(seq * 3u + who * 101u + i);
}

static bool8 MeasureCheck(const u16 *recv, u16 size, u8 seq, u8 who)
{
    const u8 *p = (const u8 *)recv;
    u32 i;

    for (i = 0; i < size; i++)
    {
        if (p[i] != (u8)(seq * 3u + who * 101u + i))
            return FALSE;
    }
    return TRUE;
}

static void RunMeasure(bool8 hostIsMember, bool8 fast, bool8 catchUp, u8 net, const char *name, struct MeasureResult *res)
{
    struct MpLinkCableStats a0, b0;
    u32 failuresBefore = sFail;
    u32 start;
    u8 mask, laggy, phase = 0, seq = 0;
    bool8 dataOk = TRUE, linkError = FALSE;
    char what[160];

    memset(res, 0, sizeof(*res));
    L_CHECK(SetUpPair(hostIsMember, &mask, &laggy), "PS-052 measure: session set-up");
    MP_LinkSetFastBlocks(fast);
    MP_LinkSetRowCatchUp(catchUp);
    LinkUp(mask, "PS-052 measure: player-data exchange");
    Enter(G_A); MpLink_GetCableStats(&a0); Leave();
    Enter(G_B); MpLink_GetCableStats(&b0); Leave();

    start = MpTransport_GetTimeMs();
    while (res->exchanges < MEASURE_EXCHANGES && (u32)(MpTransport_GetTimeMs() - start) < LINK_TIME_LIMIT_MS && !linkError)
    {
        u8 g;

        NetFrame(net, laggy, res->frames);
        res->frames++;
        for (g = 0; g < G_COUNT; g++)
        {
            Enter(g);
            if (gMain.callback2 == CB2_LinkError || (gLinkStatus & LINK_STAT_ERRORS))
                linkError = TRUE;
            Leave();
        }
        // The games, after their tick (their callbacks).
        Enter(G_A);
        if (GetBlockReceivedStatus() & 1)
            ResetBlockReceivedFlag(0); // our own command's echo
        if (phase == 2 && (GetBlockReceivedStatus() & 2))
        {
            dataOk = dataOk && MeasureCheck(gBlockRecvBuffer[1], MEASURE_REPLY_SIZE, seq, 1);
            ResetBlockReceivedFlag(1);
            res->exchanges++;
            seq++;
            phase = 0;
        }
        if (phase == 0 && res->exchanges < MEASURE_EXCHANGES && IsLinkTaskFinished())
        {
            MeasureFill(gBlockSendBuffer, MEASURE_CMD_SIZE, seq, 0);
            if (SendBlock(0, gBlockSendBuffer, MEASURE_CMD_SIZE))
                phase = 1;
        }
        Leave();
        Enter(G_B);
        if (GetBlockReceivedStatus() & 2)
            ResetBlockReceivedFlag(1); // our own reply's echo
        if (phase == 1 && (GetBlockReceivedStatus() & 1) && IsLinkTaskFinished())
        {
            dataOk = dataOk && MeasureCheck(gBlockRecvBuffer[0], MEASURE_CMD_SIZE, seq, 0);
            ResetBlockReceivedFlag(0);
            MeasureFill(gBlockSendBuffer, MEASURE_REPLY_SIZE, seq, 1);
            if (SendBlock(0, gBlockSendBuffer, MEASURE_REPLY_SIZE))
                phase = 2;
        }
        Leave();
    }
    Enter(G_A); MpLink_GetCableStats(&res->a); Leave();
    Enter(G_B); MpLink_GetCableStats(&res->b); Leave();
    // Only this exchange (the player-data exchange ran on the same bus).
    res->a.blocksSentFast -= a0.blocksSentFast;  res->a.blocksSentRows -= a0.blocksSentRows;
    res->a.ownBlocks -= a0.ownBlocks;            res->a.ownBlockTicks -= a0.ownBlockTicks;
    res->a.rowsPlayed -= a0.rowsPlayed;          res->a.catchUpRows -= a0.catchUpRows;
    res->a.idleTicks -= a0.idleTicks;            res->a.waitTicks -= a0.waitTicks;
    res->b.rowsPlayed -= b0.rowsPlayed;          res->b.catchUpRows -= b0.catchUpRows;
    res->b.ownBlocks -= b0.ownBlocks;            res->b.ownBlockTicks -= b0.ownBlockTicks;
    res->b.idleTicks -= b0.idleTicks;            res->b.waitTicks -= b0.waitTicks;

    snprintf(what, sizeof(what), "PS-052 measure: %s", name);
    L_CHECK(res->exchanges == MEASURE_EXCHANGES, "PS-052 measure: every exchange completed in time");
    L_CHECK(dataOk, "PS-052 measure: every command and answer intact");
    L_CHECK(!linkError, "PS-052 measure: no link error");
    {
        u32 per10 = (res->exchanges != 0) ? res->frames * 10 / res->exchanges : 0;
        u32 ownA10 = (res->a.ownBlocks != 0) ? res->a.ownBlockTicks * 10 / res->a.ownBlocks : 0;
        u32 ownB10 = (res->b.ownBlocks != 0) ? res->b.ownBlockTicks * 10 / res->b.ownBlocks : 0;

        MP_LOG("selftest: link: PS-052 measure [%s]: %u exchanges in %u frames = %u.%u frames each; "
               "master: rows %u (catch-up %u), blocks %u whole + %u as rows, own block back after %u.%u ticks, nothing received %u ticks (%u waiting); "
               "slave: rows %u (catch-up %u), own block back after %u.%u ticks, nothing received %u ticks (%u waiting)\n",
               name, (unsigned)res->exchanges, (unsigned)res->frames, (unsigned)(per10 / 10), (unsigned)(per10 % 10),
               (unsigned)res->a.rowsPlayed, (unsigned)res->a.catchUpRows, (unsigned)res->a.blocksSentFast, (unsigned)res->a.blocksSentRows,
               (unsigned)(ownA10 / 10), (unsigned)(ownA10 % 10), (unsigned)res->a.idleTicks, (unsigned)res->a.waitTicks,
               (unsigned)res->b.rowsPlayed, (unsigned)res->b.catchUpRows, (unsigned)(ownB10 / 10), (unsigned)(ownB10 % 10),
               (unsigned)res->b.idleTicks, (unsigned)res->b.waitTicks);
    }
    LinkDown(failuresBefore);
    MP_LinkSetFastBlocks(TRUE);
    MP_LinkSetRowCatchUp(TRUE);
    LeaveAll();
    Report(what, failuresBefore);
}

static void ScenarioFastCable(void)
{
    struct MeasureResult rows, catchUp, fast;
    u32 failuresBefore;
    u8 net;
    char name[96];

    TestBlockParser();
    TestDeliverBounds();

    // 4a. Acceptance: blocks of 1..max size interleaved with rows, with lag and jitter.
    RunStreamCase(TRUE, TRUE, NET_CLEAN, FALSE);
    RunStreamCase(TRUE, TRUE, NET_JITTER, FALSE);
    RunStreamCase(TRUE, TRUE, NET_LAG, TRUE);
    RunStreamCase(FALSE, TRUE, NET_LAG, FALSE);
    RunStreamCase(FALSE, TRUE, NET_JITTER, TRUE);
    RunStreamCase(TRUE, FALSE, NET_JITTER, FALSE);   // the fallback: the GBA row path, with row pacing
    MP_LinkSetRowCatchUp(FALSE);
    RunStreamCase(TRUE, FALSE, NET_CLEAN, FALSE);    // the baseline: exactly the master branch's cable
    MP_LinkSetRowCatchUp(TRUE);

    // 4b. Measurements (host is the link master, as in the play-test set-up).
    for (net = NET_CLEAN; net <= NET_LAG; net++)
    {
        failuresBefore = sFail;
        snprintf(name, sizeof(name), "%s, GBA row path (baseline = master)", sNetNames[net]);
        RunMeasure(TRUE, FALSE, FALSE, net, name, &rows);
        snprintf(name, sizeof(name), "%s, row path + row pacing", sNetNames[net]);
        RunMeasure(TRUE, FALSE, TRUE, net, name, &catchUp);
        snprintf(name, sizeof(name), "%s, whole blocks + row pacing (PS-052 default)", sNetNames[net]);
        RunMeasure(TRUE, TRUE, TRUE, net, name, &fast);
        L_CHECK(fast.frames < rows.frames, "PS-052 measure: whole blocks are faster than the GBA row path");
        if (net != NET_JITTER) // random withholding differs from run to run: logged only
            L_CHECK(catchUp.frames <= rows.frames + rows.frames / 10, "PS-052 measure: row pacing is not slower than the row path");
        if (rows.frames != 0 && fast.frames != 0)
            MP_LOG("selftest: link: PS-052 measure [%s]: speed-up x%u.%u (%u -> %u frames for %u exchanges)\n", sNetNames[net],
                   (unsigned)(rows.frames * 10 / fast.frames / 10), (unsigned)(rows.frames * 10 / fast.frames % 10),
                   (unsigned)rows.frames, (unsigned)fast.frames, (unsigned)MEASURE_EXCHANGES);
        snprintf(name, sizeof(name), "PS-052 measure: %s: whole blocks beat the row path", sNetNames[net]);
        Report(name, failuresBefore);
    }
}

// ===========================================================================
// 5. PS-121: direct battle messages
// ===========================================================================
//
// battle_controllers.c's send ring goes to the bus as LINK_BATTLE (one per message, no SendBlock
// and no link task), and each message goes straight into the receiver's battle receive ring.
// Two battle link stacks run as two "GBAs": MP_BattleLinkSelftestState swaps the send / receive
// task ids, the rings and the battle globals per game, on top of link.c's state (Enter). Each
// game runs the real send task, the real receive path (the direct path in MP_LinkMain1, and
// TryReceiveLinkBattleData in its "VBlank") and the real copy task, over the real sessions.

#define BATTLE_STATE_CAP        8192
#define BATTLE_RING_GUARD       16
#define BATTLE_TIME_LIMIT_MS    20000

static u8 sBattleState[G_COUNT][BATTLE_STATE_CAP];
static u8 sBattleNeutral[BATTLE_STATE_CAP];
static u8 sBattleSendRing[G_COUNT][BATTLE_BUFFER_LINK_SIZE];
static u8 sBattleRecvRing[G_COUNT][BATTLE_BUFFER_LINK_SIZE + BATTLE_RING_GUARD];
static s8 sBattleEntered = -1;

// Game `g` with its battle link stack.
static void BEnter(u8 g)
{
    Enter(g);
    MP_BattleLinkSelftestState(sBattleState[g], BATTLE_STATE_CAP, TRUE);
    sBattleEntered = (s8)g;
}

// Back to the neutral battle globals (no battle: the direct path delivers as blocks there).
static void BLeave(void)
{
    if (sBattleEntered >= 0)
        MP_BattleLinkSelftestState(sBattleState[sBattleEntered], BATTLE_STATE_CAP, FALSE);
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, TRUE);
    sBattleEntered = -1;
    Leave();
}

static bool8 BattleRingGuardOk(u8 g)
{
    u32 i;

    for (i = 0; i < BATTLE_RING_GUARD; i++)
    {
        if (sBattleRecvRing[g][BATTLE_BUFFER_LINK_SIZE + i] != 0xC3)
            return FALSE;
    }
    return TRUE;
}

// A battle in progress on game `g` (after the player-data exchange): link battle flags, empty
// rings, the send and receive tasks (the send task past its start-up wait).
static void BattleInitGame(u8 g, bool8 master)
{
    Enter(g);
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, TRUE);
    memset(sBattleSendRing[g], 0, sizeof(sBattleSendRing[g]));
    memset(sBattleRecvRing[g], 0xC3, sizeof(sBattleRecvRing[g]));
    memset(sBattleRecvRing[g], 0, BATTLE_BUFFER_LINK_SIZE);
    gLinkBattleSendBuffer = sBattleSendRing[g];
    gLinkBattleRecvBuffer = sBattleRecvRing[g];
    gBattleTypeFlags = BATTLE_TYPE_LINK | BATTLE_TYPE_TRAINER | BATTLE_TYPE_LINK_IN_BATTLE | (master ? BATTLE_TYPE_IS_MASTER : 0);
    gBattleControllerExecFlags = 0;
    memset(gBattleBufferA, 0, sizeof(gBattleBufferA));
    memset(gBattleBufferB, 0, sizeof(gBattleBufferB));
    gActiveBattler = gBattlerAttacker = gBattlerTarget = gEffectBattler = 0;
    gAbsentBattlerFlags = 0;
    MP_BattleLinkSelftestCreateTasks();
    MP_BattleLinkSelftestState(sBattleState[g], BATTLE_STATE_CAP, FALSE);
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, TRUE);
    Leave();
}

static void BattleEndGame(u8 g)
{
    BEnter(g);
    MP_BattleLinkSelftestDestroyTasks();
    BLeave();
}

typedef void (*BattleModel)(u8 g);

// One game frame as in a battle: HandleLinkConnection (the cable, the direct path), callback1
// (`model`: the engine and the controllers), callback2 (RunTasks: the send task, then the copy
// task), VBlank (TryReceiveLinkBattleData).
static void BattleTick(u8 g, BattleModel model, bool8 copy)
{
    BEnter(g);
    HandleLinkConnection();
    if (model != NULL)
        model(g);
    MP_BattleLinkSelftestRunTasks(TRUE, copy);
    TryReceiveLinkBattleData();
    BLeave();
}

static void BattleNetFrame(u8 net, u8 laggySession, u32 frame, BattleModel model, u8 copyMask)
{
    u8 i, g;

    for (i = 0; i < S_COUNT; i++)
    {
        if (i == laggySession && ((net == NET_JITTER && (Rand() % 100) < 40) || (net == NET_LAG && (frame % 6) != 0)))
            continue;
        Sel(i);
        MP_Update();
        DrainEvents();
    }
    for (g = 0; g < G_COUNT; g++)
        BattleTick(g, model, (copyMask & (1 << g)) != 0);
}

static bool8 BattleLinkErrorAny(void)
{
    bool8 error = FALSE;
    u8 g;

    for (g = 0; g < G_COUNT; g++)
    {
        Enter(g);
        if (gMain.callback2 == CB2_LinkError || (gLinkStatus & LINK_STAT_ERRORS))
            error = TRUE;
        Leave();
    }
    return error;
}

// --- 5a. LINK_BATTLE parser ---------------------------------------------------------------

static void TestBattleParser(void)
{
    static struct MpMsgLinkBlock sIn, sOut;
    static u8 sBuf[MP_MAX_PACKET_SIZE + 8];
    u32 failuresBefore = sFail;
    struct MpMsgHeader hdr;
    u16 len, size;
    u32 i, k;

    memset(&sIn, 0, sizeof(sIn));
    sIn.groupId = 2;
    sIn.busEpoch = 7;
    sIn.linkId = 1;
    for (size = 1; size <= MP_LINK_BATTLE_MAX; size = (size < 20) ? size + 1 : size + 29)
    {
        sIn.size = size;
        for (i = 0; i < size; i++)
            sIn.data[i] = (u8)(i * 7 + size);
        len = MpProto_WriteLinkBattle(sBuf, MP_MAX_PACKET_SIZE, &sIn);
        L_CHECK(len == MP_HEADER_SIZE + MP_LINK_BLOCK_SIZE(size), "LINK_BATTLE: written length");
        L_CHECK(MpProto_ParseHeader(sBuf, len, &hdr) && hdr.type == MP_MSG_LINK_BATTLE && hdr.version == MP_PROTOCOL_VERSION, "LINK_BATTLE: header");
        L_CHECK(MpProto_ParseLinkBattle(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE, &sOut) == MP_PARSE_OK
             && sOut.size == size && sOut.groupId == 2 && sOut.busEpoch == 7 && sOut.linkId == 1
             && memcmp(sOut.data, sIn.data, size) == 0, "LINK_BATTLE: round trip");
        L_CHECK(MpProto_ParseLinkBattle(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE - 1, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BATTLE: one byte short");
        sBuf[len] = 0;
        L_CHECK(MpProto_ParseLinkBattle(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE + 1, &sOut) == MP_PARSE_ERR_OVERSIZED, "LINK_BATTLE: one byte long");
    }
    sIn.size = MP_LINK_BATTLE_MAX;
    len = MpProto_WriteLinkBattle(sBuf, MP_MAX_PACKET_SIZE, &sIn);
    L_CHECK(len == MP_HEADER_SIZE + MP_LINK_BLOCK_SIZE(MP_LINK_BATTLE_MAX), "LINK_BATTLE: the biggest battle message (0x100 bytes)");
    sIn.size = 0;
    L_CHECK(MpProto_WriteLinkBattle(sBuf, MP_MAX_PACKET_SIZE, &sIn) == 0, "LINK_BATTLE: size 0 is not written");
    sIn.size = MP_LINK_BATTLE_MAX + 1;
    L_CHECK(MpProto_WriteLinkBattle(sBuf, sizeof(sBuf), &sIn) == 0, "LINK_BATTLE: a message above 0x100 bytes is not written");
    // 0x101 bytes: still a valid LINK_BLOCK, never a valid LINK_BATTLE.
    len = MpProto_WriteLinkBlock(sBuf, sizeof(sBuf), &sIn);
    L_CHECK(len != 0 && MpProto_ParseLinkBattle(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE, &sOut) == MP_PARSE_ERR_BAD_FIELD,
            "LINK_BATTLE: 0x101 bytes refused");
    L_CHECK(MpProto_ParseLinkBlock(sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE, &sOut) == MP_PARSE_OK, "LINK_BLOCK: 0x101 bytes still a block");
    // Targeted bad fields on a valid 12-byte message.
    sIn.size = 12;
    len = MpProto_WriteLinkBattle(sBuf, MP_MAX_PACKET_SIZE, &sIn);
    {
        u8 *p = sBuf + MP_HEADER_SIZE;
        u32 n = len - MP_HEADER_SIZE;

        p[0] = 0;  L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: groupId 0"); p[0] = 2;
        p[1] = 0;  L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: busEpoch 0"); p[1] = 7;
        p[2] = 4;  L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: link id 4"); p[2] = 1;
        p[4] = 0; p[5] = 0; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: size 0");
        p[4] = 0x01; p[5] = 0x01; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: size 0x101");
        p[4] = 0xFF; p[5] = 0xFF; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_BAD_FIELD, "LINK_BATTLE: size 0xFFFF");
        p[5] = 0;
        p[4] = 13; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BATTLE: size larger than the payload");
        p[4] = 11; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_ERR_OVERSIZED, "LINK_BATTLE: size smaller than the payload");
        p[4] = 12; L_CHECK(MpProto_ParseLinkBattle(p, n, &sOut) == MP_PARSE_OK, "LINK_BATTLE: restored");
        for (i = 0; i < MP_LINK_BLOCK_HEADER; i++)
            L_CHECK(MpProto_ParseLinkBattle(p, i, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BATTLE: shorter than the header");
        L_CHECK(MpProto_ParseLinkBattle(NULL, 0, &sOut) == MP_PARSE_ERR_TRUNCATED, "LINK_BATTLE: NULL");
    }
    // Garbage: whatever parses must be self-consistent.
    for (k = 0; k < 30000; k++)
    {
        u32 n = Rand() % (MP_MAX_PAYLOAD_SIZE + 4);

        for (i = 0; i < n; i++)
            sBuf[i] = (u8)Rand();
        if ((k & 1) && n >= MP_LINK_BLOCK_HEADER)
        {
            sBuf[4] = (u8)(n - MP_LINK_BLOCK_HEADER);
            sBuf[5] = (u8)((n - MP_LINK_BLOCK_HEADER) >> 8);
        }
        if (MpProto_ParseLinkBattle(sBuf, n, &sOut) == MP_PARSE_OK)
            L_CHECK(sOut.size >= 1 && sOut.size <= MP_LINK_BATTLE_MAX && n == (u32)MP_LINK_BLOCK_SIZE(sOut.size)
                 && sOut.groupId != 0 && sOut.busEpoch != 0 && sOut.linkId < MP_LINK_MAX_MEMBERS, "LINK_BATTLE: garbage that parses is consistent");
    }
    // The receive paths: a malformed LINK_BATTLE is refused on both sides, one for a group we are
    // not in is taken and ignored.
    memset(sBuf, 0, sizeof(sBuf));
    L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_CONTROL, MP_MSG_LINK_BATTLE, sBuf, 4), "host refuses a truncated LINK_BATTLE");
    L_CHECK(!MpLink_OnClientReceive(MP_CHANNEL_CONTROL, MP_MSG_LINK_BATTLE, sBuf, 4), "client refuses a truncated LINK_BATTLE");
    L_CHECK(!MpLink_OnHostReceive(1, MP_CHANNEL_PRESENCE, MP_MSG_LINK_BATTLE, sBuf, 4), "host refuses LINK_BATTLE on channel 1");
    sIn.size = 12;
    len = MpProto_WriteLinkBattle(sBuf, MP_MAX_PACKET_SIZE, &sIn);
    L_CHECK(MpLink_OnClientReceive(MP_CHANNEL_CONTROL, MP_MSG_LINK_BATTLE, sBuf + MP_HEADER_SIZE, len - MP_HEADER_SIZE),
            "client takes a well-formed LINK_BATTLE (and ignores it: not in that group)");
    Report("PS-121 LINK_BATTLE parser (round trip, sizes, bad fields, garbage, receive paths)", failuresBefore);
}

// --- 5b. MP_BattleLinkDeliverDirect bounds ------------------------------------------------

// One battle message as the send task builds it: header + `dataSize` bytes (a multiple of 4).
static u16 BattleMsg(u8 *dst, u8 bufferId, u8 battler, u16 dataSize, u8 tag)
{
    u32 i;

    memset(dst, 0, 8);
    dst[0] = bufferId;
    dst[1] = battler;
    dst[4] = (u8)dataSize;
    dst[5] = (u8)(dataSize >> 8);
    dst[8] = CONTROLLER_TWORETURNVALUES;
    for (i = 1; i < dataSize; i++)
        dst[8 + i] = (u8)(tag + i * 13);
    return (u16)(dataSize + 8);
}

static void TestBattleDeliverBounds(void)
{
    static u8 sMsg[BLOCK_BUFFER_SIZE + 8];
    u32 failuresBefore = sFail;
    u32 rejects = MP_LinkGetRejectCount();
    u16 size, end, n;
    u8 r = MP_BATTLE_DIRECT_TAKEN, held = 0;
    u32 i;

    InitGame(G_A, S_HOST, "SOLO", 1);
    BattleInitGame(G_A, FALSE);
    BEnter(G_A);
    gReceivedRemoteLinkPlayers = TRUE;
    gLinkStatus = LINK_STAT_CONN_ESTABLISHED | (2 << LINK_STAT_PLAYER_COUNT_SHIFT);
    memset(gBlockReceivedStatus, 0, sizeof(gBlockReceivedStatus));
    size = BattleMsg(sMsg, B_COMM_TO_ENGINE, 1, 0x10, 0x40);

    // Not receiving: delivered as a block instead (nothing in the ring).
    gBattleTypeFlags &= ~BATTLE_TYPE_LINK_IN_BATTLE;
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size) == MP_BATTLE_DIRECT_BLOCK, "PS-121: not in the battle: as a block");
    gBattleTypeFlags |= BATTLE_TYPE_LINK_IN_BATTLE;
    gReceivedRemoteLinkPlayers = FALSE;
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size) == MP_BATTLE_DIRECT_BLOCK, "PS-121: no link players: as a block");
    gReceivedRemoteLinkPlayers = TRUE;
    gLinkBattleRecvBuffer = NULL;
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size) == MP_BATTLE_DIRECT_BLOCK, "PS-121: no receive ring (freed): as a block");
    gLinkBattleRecvBuffer = sBattleRecvRing[G_A];
    L_CHECK(MP_BattleLinkDeliverDirect(2, sMsg, size) == MP_BATTLE_DIRECT_BLOCK, "PS-121: a link id above the player count: as a block");
    gBlockReceivedStatus[1] = TRUE;
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size) == MP_BATTLE_DIRECT_BLOCK, "PS-121: a block from that player still waits: behind it, as a block");
    gBlockReceivedStatus[1] = FALSE;
    L_CHECK(MP_BattleLinkSelftestRingEnd() == 0 && MP_LinkGetRejectCount() == rejects, "PS-121: nothing in the ring, nothing rejected");

    // Bad sizes: taken (dropped) and rejected, nothing in the ring.
    L_CHECK(MP_BattleLinkDeliverDirect(1, NULL, size) == MP_BATTLE_DIRECT_TAKEN, "PS-121: no data: dropped");
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, 0) == MP_BATTLE_DIRECT_TAKEN, "PS-121: size 0: dropped");
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, BLOCK_BUFFER_SIZE + 1) == MP_BATTLE_DIRECT_TAKEN, "PS-121: size 0x101: dropped");
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size + 4) == MP_BATTLE_DIRECT_TAKEN, "PS-121: longer than its header says: dropped");
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size - 4) == MP_BATTLE_DIRECT_TAKEN, "PS-121: shorter than its header says: dropped");
    BattleMsg(sMsg, B_COMM_TO_ENGINE, 1, 0xFC, 0x41); // header + 0xFC > 0x100: the PS-047 R3 check
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, BLOCK_BUFFER_SIZE) == MP_BATTLE_DIRECT_TAKEN, "PS-121: dataSize 0xFC (R3): dropped");
    L_CHECK(MP_BattleLinkSelftestRingEnd() == 0 && MP_LinkGetRejectCount() == rejects + 6, "PS-121: six rejections, nothing in the ring");
    gLink.hardwareError = FALSE;

    // A valid message: in the ring byte for byte, then the copy task hands it to the engine buffer.
    size = BattleMsg(sMsg, B_COMM_TO_ENGINE, 1, 0x10, 0x42);
    L_CHECK(MP_BattleLinkDeliverDirect(1, sMsg, size) == MP_BATTLE_DIRECT_TAKEN, "PS-121: a valid message is taken");
    L_CHECK(MP_BattleLinkSelftestRingEnd() == size && memcmp(sBattleRecvRing[G_A], sMsg, size) == 0, "PS-121: the ring holds it byte for byte");
    MP_BattleLinkSelftestRunTasks(FALSE, TRUE);
    L_CHECK(memcmp(gBattleBufferB[1], &sMsg[8], 0x10) == 0, "PS-121: the copy task delivered it to gBattleBufferB");

    // Fill the ring without reading: the next message waits once there is no room, and nothing
    // unread is overwritten.
    size = BattleMsg(sMsg, B_COMM_TO_ENGINE, 0, BLOCK_BUFFER_SIZE - 8, 0);
    for (n = 0; n < 40; n++)
    {
        BattleMsg(sMsg, B_COMM_TO_ENGINE, 0, BLOCK_BUFFER_SIZE - 8, (u8)n);
        r = MP_BattleLinkDeliverDirect(0, sMsg, size);
        if (r != MP_BATTLE_DIRECT_TAKEN)
            break;
    }
    L_CHECK(r == MP_BATTLE_DIRECT_WAIT && n >= 14, "PS-121: a full ring makes the next message wait (after 14+ messages of 0x100 bytes)");
    end = MP_BattleLinkSelftestRingEnd();
    L_CHECK(MP_BattleLinkDeliverDirect(0, sMsg, size) == MP_BATTLE_DIRECT_WAIT && MP_BattleLinkSelftestRingEnd() == end, "PS-121: still waiting, the ring untouched");
    for (i = 0; i < n; i++)
    {
        BattleMsg(sMsg, B_COMM_TO_ENGINE, 0, BLOCK_BUFFER_SIZE - 8, (u8)i);
        MP_BattleLinkSelftestRunTasks(FALSE, TRUE);
        if (memcmp(gBattleBufferB[0], &sMsg[8], BLOCK_BUFFER_SIZE - 8) != 0)
            held++;
        // Room again after the first read: the waiting one goes in now.
        if (i == 0)
        {
            BattleMsg(sMsg, B_COMM_TO_ENGINE, 0, BLOCK_BUFFER_SIZE - 8, (u8)n);
            L_CHECK(MP_BattleLinkDeliverDirect(0, sMsg, size) == MP_BATTLE_DIRECT_TAKEN, "PS-121: taken once the copy task made room");
        }
    }
    BattleMsg(sMsg, B_COMM_TO_ENGINE, 0, BLOCK_BUFFER_SIZE - 8, (u8)n);
    MP_BattleLinkSelftestRunTasks(FALSE, TRUE);
    L_CHECK(held == 0 && memcmp(gBattleBufferB[0], &sMsg[8], BLOCK_BUFFER_SIZE - 8) == 0, "PS-121: every message of the full ring read back intact, in order");
    L_CHECK(BattleRingGuardOk(G_A), "PS-121: nothing written past the ring");
    L_CHECK(MP_LinkGetRejectCount() == rejects + 6, "PS-121: no rejection while the ring was full");
    gLink.hardwareError = FALSE;
    BLeave();
    BattleEndGame(G_A);
    Enter(G_A);
    CloseLink();
    Leave();
    memcpy(sGames[G_A].link, sNeutralLink, sizeof(sGames[G_A].link));
    MpLink_TraceSelftestEndIncident(); // the rejections above dumped the trace once
    Report("PS-121 direct battle message delivery bounds (not receiving, bad sizes, R3, a full ring)", failuresBefore);
}

// --- 5c. Order: bursts from both players, lag, a slow consumer ------------------------------
//
// Both games send battle messages to the engine buffers (B_COMM_TO_ENGINE: the copy task writes
// each one into gBattleBufferB[battler], one per frame) in bursts of several per frame, of every
// size up to the 0x100-byte maximum. After every frame each game notes which message its copy
// task delivered. Both must see every message, intact, each sender's in its own order, and both
// the same order (the bus order).

#define ORDER_A_COUNT       30
#define ORDER_B_COUNT       20
#define ORDER_TOTAL         (ORDER_A_COUNT + ORDER_B_COUNT)

static const u16 sOrderSizes[] = { 3, 4, 7, 0x20, 0x55, BLOCK_BUFFER_SIZE - 9, 0x80, 5, 0xF4, 0x10, 0xC8 }; // >= 3: sender and seq are in bytes 1..2

struct OrderSide
{
    u8 sent;
    u16 got[ORDER_TOTAL];       // sender << 8 | seq, in the order this game's copy task delivered them
    u8 gotCount;
    bool8 bad;
};

static struct OrderSide sOrder[G_COUNT];

static u16 OrderSize(u8 sender, u8 seq)
{
    return sOrderSizes[(seq + sender * 5) % ARRAY_COUNT(sOrderSizes)];
}

static u8 OrderByte(u8 sender, u8 seq, u32 i)
{
    return (u8)(sender * 77 + seq * 5 + i * 3);
}

static void OrderModel(u8 g)
{
    static u8 sData[BLOCK_BUFFER_SIZE];
    u8 limit = (g == G_A) ? ORDER_A_COUNT : ORDER_B_COUNT;
    u8 burst = (g == G_A) ? 6 : 4;
    u32 i;

    while (burst-- != 0 && sOrder[g].sent < limit)
    {
        u8 seq = sOrder[g].sent++;
        u16 size = OrderSize(g, seq);

        memset(sData, 0, sizeof(sData));
        sData[0] = CONTROLLER_TWORETURNVALUES;
        sData[1] = g;
        sData[2] = seq;
        for (i = 3; i < size; i++)
            sData[i] = OrderByte(g, seq, i);
        gActiveBattler = (u8)(g * 2 + (seq & 1));
        PrepareBufferDataTransferLink(B_COMM_TO_ENGINE, size, sData);
    }
}

// After this game's copy task ran: which message (if any) it delivered.
static void OrderNote(u8 g)
{
    u32 b, i;

    for (b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        u8 *p = gBattleBufferB[b];
        u8 sender = p[1], seq = p[2];

        if (p[0] != CONTROLLER_TWORETURNVALUES)
            continue;
        if (sender >= G_COUNT || seq >= ((sender == G_A) ? ORDER_A_COUNT : ORDER_B_COUNT) || sOrder[g].gotCount >= ORDER_TOTAL)
        {
            sOrder[g].bad = TRUE;
        }
        else
        {
            for (i = 3; i < OrderSize(sender, seq); i++)
            {
                if (p[i] != OrderByte(sender, seq, i))
                    sOrder[g].bad = TRUE;
            }
            sOrder[g].got[sOrder[g].gotCount++] = (u16)(sender << 8 | seq);
        }
        p[0] = 0;
    }
}

static void RunBattleOrderCase(bool8 hostIsMember, u8 net, bool8 slowConsumer)
{
    struct MpLinkCableStats a0, b0, a1, b1;
    u32 failuresBefore = sFail;
    u32 rejectsBefore;
    u32 start, frame = 0;
    u8 mask, laggy, g;
    bool8 linkError = FALSE, ordered = TRUE;
    u32 i;
    char what[160];

    snprintf(what, sizeof(what), "PS-121 battle messages from both players in order and intact: %s, %s%s",
             hostIsMember ? "host member" : "host only sequences", sNetNames[net], slowConsumer ? ", slow consumer" : "");
    memset(sOrder, 0, sizeof(sOrder));
    L_CHECK(SetUpPair(hostIsMember, &mask, &laggy), "PS-121: session set-up");
    LinkUp(mask, "PS-121: player-data exchange before the battle");
    BattleInitGame(G_A, TRUE);
    BattleInitGame(G_B, FALSE);
    Enter(G_A); MpLink_GetCableStats(&a0); Leave();
    Enter(G_B); MpLink_GetCableStats(&b0); Leave();
    rejectsBefore = MP_LinkGetRejectCount();

    start = MpTransport_GetTimeMs();
    while ((sOrder[G_A].gotCount < ORDER_TOTAL || sOrder[G_B].gotCount < ORDER_TOTAL)
        && (u32)(MpTransport_GetTimeMs() - start) < BATTLE_TIME_LIMIT_MS && !linkError)
    {
        // The slow consumer: B's copy task stops for a while (a long animation), its ring fills up.
        u8 copyMask = (slowConsumer && frame >= 3 && frame < 90) ? 0x1 : 0x3;

        BattleNetFrame(net, laggy, frame, OrderModel, copyMask);
        for (g = 0; g < G_COUNT; g++)
        {
            BEnter(g);
            OrderNote(g);
            BLeave();
        }
        linkError = BattleLinkErrorAny();
        frame++;
    }
    Enter(G_A); MpLink_GetCableStats(&a1); Leave();
    Enter(G_B); MpLink_GetCableStats(&b1); Leave();

    for (g = 0; g < G_COUNT; g++)
    {
        u8 next[G_COUNT] = { 0, 0 };

        for (i = 0; i < sOrder[g].gotCount; i++)
        {
            u8 sender = (u8)(sOrder[g].got[i] >> 8);

            if (sender >= G_COUNT || (u8)sOrder[g].got[i] != next[sender]++)
                ordered = FALSE;
        }
    }
    L_CHECK(sOrder[G_A].gotCount == ORDER_TOTAL && sOrder[G_B].gotCount == ORDER_TOTAL, "PS-121: both games got every battle message of both players");
    L_CHECK(!sOrder[G_A].bad && !sOrder[G_B].bad, "PS-121: every battle message intact");
    L_CHECK(ordered, "PS-121: each player's messages in the order they were sent");
    L_CHECK(memcmp(sOrder[G_A].got, sOrder[G_B].got, sizeof(sOrder[G_A].got)) == 0, "PS-121: both games saw the same order (the bus order)");
    L_CHECK(!linkError && MP_LinkGetRejectCount() == rejectsBefore, "PS-121: no link error, nothing rejected");
    L_CHECK(BattleRingGuardOk(G_A) && BattleRingGuardOk(G_B), "PS-121: nothing written past either ring");
    L_CHECK(a1.battleSent - a0.battleSent == ORDER_A_COUNT && b1.battleSent - b0.battleSent == ORDER_B_COUNT, "PS-121: every message went as LINK_BATTLE");
    L_CHECK(a1.blocksSentFast + a1.blocksSentRows == a0.blocksSentFast + a0.blocksSentRows
         && b1.blocksSentFast + b1.blocksSentRows == b0.blocksSentFast + b0.blocksSentRows, "PS-121: no SendBlock for battle messages");
    L_CHECK(a1.battleRecvDirect - a0.battleRecvDirect == ORDER_TOTAL && b1.battleRecvDirect - b0.battleRecvDirect == ORDER_TOTAL,
            "PS-121: every message went straight into the battle ring on both sides");
    if (slowConsumer)
        L_CHECK(b1.ringWaitTicks > b0.ringWaitTicks, "PS-121: the slow consumer's full ring made messages wait");
    MP_LOG("selftest: link: PS-121 order (%s): %u frames; ring full on B for %u ticks; A's own message in its ring after %u ticks on average\n",
           what, (unsigned)frame, (unsigned)(b1.ringWaitTicks - b0.ringWaitTicks),
           (unsigned)((a1.ownBattle != a0.ownBattle) ? (a1.ownBattleTicks - a0.ownBattleTicks) / (a1.ownBattle - a0.ownBattle) : 0));
    BattleEndGame(G_A);
    BattleEndGame(G_B);
    LinkDown(failuresBefore);
    LeaveAll();
    Report(what, failuresBefore);
}

// --- 5d. Measurements: a battle-like exchange through the battle link stack -----------------
//
// One exchange, as in a battle turn: the master's engine sends a controller command for the
// slave's battler (0x30 bytes, B_COMM_TO_CONTROLLER) and waits until every controller is done
// (gBattleControllerExecFlags == 0); the slave's player controller answers the engine
// (B_COMM_TO_ENGINE) and says it is done, the master's link-opponent controller says it is done
// (B_COMM_CONTROLLER_IS_DONE from each player): 4 battle messages on the bus, 2 from each side,
// all through the real send task, receive path and copy task. Before PS-121
// (MP_LinkSetDirectBattle(FALSE)) each one is a SendBlock (a PS-052 LINK_BLOCK); with PS-121 each
// one is a LINK_BATTLE.

#define BMEASURE_EXCHANGES  30
#define BMEASURE_CMD_SIZE   0x30

struct BattleMeasure
{
    u8 phase;
    u8 seq;
    u32 exchanges;
    bool8 dataOk;
};

static struct BattleMeasure sBMeasure;

static u8 BMeasureByte(u8 seq, u32 i)
{
    return (u8)(seq * 9 + i * 5 + 1);
}

static void BMeasureModel(u8 g)
{
    static u8 sCmd[BMEASURE_CMD_SIZE];
    struct BattleMeasure *m = &sBMeasure;
    u8 done[4] = { 0, 0, 0, 0 };
    u8 reply[4];
    u32 i;

    // The master's engine (battle_main.c's gBattleMainFunc): one command, then wait for everyone.
    if (g == G_A)
    {
        if (m->phase == 1 && gBattleControllerExecFlags == 0)
        {
            if (gBattleBufferB[1][0] != CONTROLLER_TWORETURNVALUES || gBattleBufferB[1][1] != m->seq || gBattleBufferB[1][2] != (u8)~m->seq)
                m->dataOk = FALSE;
            m->exchanges++;
            m->seq++;
            m->phase = 0;
        }
        if (m->phase == 0 && m->exchanges < BMEASURE_EXCHANGES && gBattleControllerExecFlags == 0)
        {
            sCmd[0] = CONTROLLER_CHOOSEACTION;
            sCmd[1] = m->seq;
            for (i = 2; i < BMEASURE_CMD_SIZE; i++)
                sCmd[i] = BMeasureByte(m->seq, i);
            gActiveBattler = 1;
            PrepareBufferDataTransferLink(B_COMM_TO_CONTROLLER, BMEASURE_CMD_SIZE, sCmd);
            MarkBattlerForControllerExec(1);
            m->phase = 1;
        }
    }
    // The controllers of battler 1 (gBattlerControllerFuncs): the slave's player controller
    // answers, the master's link-opponent controller only completes. Both say they are done.
    if ((gBattleControllerExecFlags & gBitTable[1]) && gBattleBufferA[1][0] == CONTROLLER_CHOOSEACTION)
    {
        for (i = 2; i < BMEASURE_CMD_SIZE; i++)
        {
            if (gBattleBufferA[1][i] != BMeasureByte(gBattleBufferA[1][1], i))
                m->dataOk = FALSE;
        }
        gActiveBattler = 1;
        if (g == G_B)
        {
            reply[0] = CONTROLLER_TWORETURNVALUES;
            reply[1] = gBattleBufferA[1][1];
            reply[2] = (u8)~gBattleBufferA[1][1];
            reply[3] = 0;
            PrepareBufferDataTransferLink(B_COMM_TO_ENGINE, 3, reply);
        }
        done[0] = GetMultiplayerId();
        PrepareBufferDataTransferLink(B_COMM_CONTROLLER_IS_DONE, 4, done);
        gBattleBufferA[1][0] = CONTROLLER_TERMINATOR_NOP;
    }
}

static void RunBattleMeasure(bool8 hostIsMember, bool8 direct, u8 net, const char *name, struct MeasureResult *res)
{
    struct MpLinkCableStats a0, b0;
    u32 failuresBefore = sFail;
    u32 rejectsBefore;
    u32 start;
    u8 mask, laggy;
    bool8 linkError = FALSE;
    char what[200];

    memset(res, 0, sizeof(*res));
    memset(&sBMeasure, 0, sizeof(sBMeasure));
    sBMeasure.dataOk = TRUE;
    L_CHECK(SetUpPair(hostIsMember, &mask, &laggy), "PS-121 measure: session set-up");
    MP_LinkSetDirectBattle(direct);
    LinkUp(mask, "PS-121 measure: player-data exchange");
    BattleInitGame(G_A, TRUE);
    BattleInitGame(G_B, FALSE);
    Enter(G_A); MpLink_GetCableStats(&a0); Leave();
    Enter(G_B); MpLink_GetCableStats(&b0); Leave();
    rejectsBefore = MP_LinkGetRejectCount();

    start = MpTransport_GetTimeMs();
    while (sBMeasure.exchanges < BMEASURE_EXCHANGES && (u32)(MpTransport_GetTimeMs() - start) < LINK_TIME_LIMIT_MS && !linkError)
    {
        BattleNetFrame(net, laggy, res->frames, BMeasureModel, 0x3);
        res->frames++;
        linkError = BattleLinkErrorAny();
    }
    res->exchanges = sBMeasure.exchanges;
    Enter(G_A); MpLink_GetCableStats(&res->a); Leave();
    Enter(G_B); MpLink_GetCableStats(&res->b); Leave();
    res->a.blocksSentFast -= a0.blocksSentFast;     res->b.blocksSentFast -= b0.blocksSentFast;
    res->a.battleSent -= a0.battleSent;             res->b.battleSent -= b0.battleSent;
    res->a.battleRecvDirect -= a0.battleRecvDirect; res->b.battleRecvDirect -= b0.battleRecvDirect;
    res->a.ownBlocks -= a0.ownBlocks;               res->a.ownBlockTicks -= a0.ownBlockTicks;
    res->a.ownBattle -= a0.ownBattle;               res->a.ownBattleTicks -= a0.ownBattleTicks;
    res->a.holdTicks -= a0.holdTicks;               res->b.holdTicks -= b0.holdTicks;

    snprintf(what, sizeof(what), "PS-121 measure: %s", name);
    L_CHECK(res->exchanges == BMEASURE_EXCHANGES, "PS-121 measure: every exchange completed in time");
    L_CHECK(sBMeasure.dataOk, "PS-121 measure: every command and answer intact");
    L_CHECK(!linkError && MP_LinkGetRejectCount() == rejectsBefore, "PS-121 measure: no link error, nothing rejected");
    if (direct)
        L_CHECK(res->a.battleSent == 2 * BMEASURE_EXCHANGES && res->b.battleSent == 2 * BMEASURE_EXCHANGES
             && res->a.blocksSentFast == 0 && res->b.blocksSentFast == 0
             && res->a.battleRecvDirect == 4 * BMEASURE_EXCHANGES && res->b.battleRecvDirect >= 4 * BMEASURE_EXCHANGES - 4,
                "PS-121 measure: every battle message as LINK_BATTLE, straight into the battle rings");
    else
        L_CHECK(res->a.battleSent == 0 && res->b.battleSent == 0 && res->a.blocksSentFast == 2 * BMEASURE_EXCHANGES
             && res->b.blocksSentFast == 2 * BMEASURE_EXCHANGES, "PS-121 measure: the baseline sends every battle message as a whole block (PS-052)");
    {
        u32 per10 = (res->exchanges != 0) ? res->frames * 10 / res->exchanges : 0;
        u32 own10 = direct ? ((res->a.ownBattle != 0) ? res->a.ownBattleTicks * 10 / res->a.ownBattle : 0)
                           : ((res->a.ownBlocks != 0) ? res->a.ownBlockTicks * 10 / res->a.ownBlocks : 0);

        MP_LOG("selftest: link: PS-121 measure [%s]: %u exchanges in %u frames = %u.%u frames each; "
               "master: our battle message back from the bus after %u.%u ticks, blocks held %u ticks; slave: blocks held %u ticks\n",
               name, (unsigned)res->exchanges, (unsigned)res->frames, (unsigned)(per10 / 10), (unsigned)(per10 % 10),
               (unsigned)(own10 / 10), (unsigned)(own10 % 10), (unsigned)res->a.holdTicks, (unsigned)res->b.holdTicks);
    }
    BattleEndGame(G_A);
    BattleEndGame(G_B);
    LinkDown(failuresBefore);
    MP_LinkSetDirectBattle(TRUE);
    LeaveAll();
    Report(what, failuresBefore);
}

static void ScenarioDirectBattle(void)
{
    static const bool8 sHostIsMember[] = { TRUE, FALSE };
    struct MeasureResult before, after;
    u32 failuresBefore;
    u8 net, h;
    char name[160];

    L_CHECK(MP_BattleLinkSelftestState(NULL, 0, FALSE) <= BATTLE_STATE_CAP, "PS-121: the battle link state fits the selftest buffer");
    if (MP_BattleLinkSelftestState(NULL, 0, FALSE) > BATTLE_STATE_CAP)
        return;
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, FALSE);

    TestBattleParser();
    TestBattleDeliverBounds();

    // 5c. Order and integrity.
    RunBattleOrderCase(TRUE, NET_CLEAN, FALSE);
    RunBattleOrderCase(TRUE, NET_LAG, TRUE);
    RunBattleOrderCase(FALSE, NET_JITTER, FALSE);
    RunBattleOrderCase(FALSE, NET_LAG, TRUE);

    // 5d. Measurements: before (battle messages as PS-052 whole blocks) and after (LINK_BATTLE).
    for (h = 0; h < ARRAY_COUNT(sHostIsMember); h++)
    {
        const char *setUp = sHostIsMember[h] ? "host member" : "host only sequences";

        for (net = NET_CLEAN; net <= NET_LAG; net++)
        {
            failuresBefore = sFail;
            snprintf(name, sizeof(name), "%s, %s, battle messages as whole blocks (before = PS-052)", setUp, sNetNames[net]);
            RunBattleMeasure(sHostIsMember[h], FALSE, net, name, &before);
            snprintf(name, sizeof(name), "%s, %s, direct battle messages (PS-121)", setUp, sNetNames[net]);
            RunBattleMeasure(sHostIsMember[h], TRUE, net, name, &after);
            if (net != NET_JITTER) // random withholding differs from run to run: logged only
                L_CHECK(after.frames < before.frames, "PS-121 measure: direct battle messages are faster than whole blocks");
            if (before.frames != 0 && after.frames != 0)
                MP_LOG("selftest: link: PS-121 measure [%s, %s]: %u -> %u frames for %u exchanges (%u.%u -> %u.%u frames each), speed-up x%u.%u\n",
                       setUp, sNetNames[net], (unsigned)before.frames, (unsigned)after.frames, (unsigned)BMEASURE_EXCHANGES,
                       (unsigned)(before.frames * 10 / BMEASURE_EXCHANGES / 10), (unsigned)(before.frames * 10 / BMEASURE_EXCHANGES % 10),
                       (unsigned)(after.frames * 10 / BMEASURE_EXCHANGES / 10), (unsigned)(after.frames * 10 / BMEASURE_EXCHANGES % 10),
                       (unsigned)(before.frames * 10 / after.frames / 10), (unsigned)(before.frames * 10 / after.frames % 10));
            snprintf(name, sizeof(name), "PS-121 measure: %s, %s: direct battle messages beat whole blocks", setUp, sNetNames[net]);
            Report(name, failuresBefore);
        }
    }
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, TRUE);
}

// ===========================================================================
// 6. PS-122: the host runs the battle
// ===========================================================================
//
// Two battle link stacks as in group 5, with step 2 on or off (lockstep), and on top a model
// of the battle: the master's engine (a turn: the questions, then the actions, then the
// replacements, then ENDLINKBATTLE behind the real MP_BattleHostRunCaughtUp) and both games'
// controllers (each command takes some frames, like an animation or the player thinking; the
// questions are answered with random legal choices from that game's own data). Everything
// between them is the real code: the Emit functions, PrepareBufferDataTransferLink (the
// concurrency mask, the stamped dones), the send task, the bus, the receive path (the sender
// checks), the copy task (the gate, the counted acknowledgements, the answer checks, the PS-047
// filter) and MarkBattlerForControllerExec. Each game keeps the battle state the commands carry
// in its real party arrays (HP, status, PP via SETMONDATA), gBattlerPartyIndexes (SWITCHINANIM)
// and the stat stages of REQUEST_ALL_BATTLE; every turn both are compared with the engine's.

#define HR_TURN_CAP         40
#define HR_FRAME_CAP        400000
#define HR_TIME_LIMIT_MS    90000
#define HR_QUEUE            96
#define HR_STRUGGLE         0xFF
#define HR_NO_SLOT          PARTY_SIZE

enum
{
    HK_PRINT, HK_PRINT_SEL, HK_MOVEANIM, HK_HPBAR, HK_SET_HP, HK_SET_STATUS, HK_SET_PP, HK_SET_ALL,
    HK_STATUSICON, HK_FAINT, HK_RETURN, HK_SWITCHIN, HK_STANDBY,
};

enum
{
    HR_PH_INTRO, HR_PH_TURN, HR_PH_ASK, HR_PH_READ, HR_PH_PLAY, HR_PH_REPLACE_ASK, HR_PH_REPLACE_READ,
    HR_PH_END, HR_PH_END_SENT, HR_PH_OVER,
};

struct HrTruth
{
    u8 count[2];                            // party size per owner (link id)
    u16 species[2][PARTY_SIZE];
    u16 moves[2][PARTY_SIZE][MAX_MON_MOVES];
    bool8 egg[2][PARTY_SIZE];
    u16 hp[2][PARTY_SIZE];
    u16 maxHp[2][PARTY_SIZE];
    u32 status[2][PARTY_SIZE];
    u8 pp[2][PARTY_SIZE][MAX_MON_MOVES];
    u8 active[MAX_BATTLERS_COUNT];
    s8 stages[MAX_BATTLERS_COUNT][NUM_BATTLE_STATS];
    u8 absent;
};

struct HrEmitItem
{
    u8 battler, kind;
    bool8 withNext;     // emitted in the same engine frame as the next item (concurrent)
    u16 a;
    u32 b;
};

struct HrCtrl
{
    bool8 running;
    u8 cmd;
    u16 left;
    u8 replyKind;       // 0 none, 1 two values, 2 chosen mon
    u8 r1;
    u16 r2;
};

struct HrBattle
{
    // set-up
    u32 seed;
    bool8 doubles;
    bool8 stalls;       // the slave's controllers sometimes take 1-2 s (a slow machine)
    // engine (master)
    struct HrTruth t;
    struct HrTruth snap[4];     // the truth at the start of turn n (n % 4)
    struct HrTruth finalSnap;
    struct HrEmitItem q[HR_QUEUE];
    u8 qHead, qCount;
    u8 phase;
    u16 turn;
    u8 wantAction, wantMove, wantSwitch, decided;
    u8 kindOf[MAX_BATTLERS_COUNT];      // decided: 0 move, 1 switch
    u8 moveSlot[MAX_BATTLERS_COUNT];
    u8 switchSlot[MAX_BATTLERS_COUNT];
    u8 attempt[MAX_BATTLERS_COUNT];
    u8 asked[3];                        // this round: CHOOSEACTION / CHOOSEMOVE / CHOOSEPOKEMON masks
    u8 order[MAX_BATTLERS_COUNT * 2];
    u8 orderCount, orderPos;
    bool8 endTurnDone;
    u8 fainted;                         // battlers fainted this turn, to replace
    u8 loser;                           // owner that lost (2 = draw)
    bool8 forfeit;
    u32 turnsPlayed;
    // controllers (both games)
    struct HrCtrl ctrl[G_COUNT][MAX_BATTLERS_COUNT];
    u32 cmdCount[G_COUNT];
    s8 stages[G_COUNT][MAX_BATTLERS_COUNT][NUM_BATTLE_STATS];
    bool8 ended[G_COUNT];
    // results
    u32 desyncs, checks, badReads, reasks, ppReasks, cancels, switches, forfeits, struggles, commands;
    u32 maxBehind;
    char firstDesync[160];
};

static struct HrBattle sHr;

static u32 HrHash(u32 a, u32 b, u32 c, u32 d)
{
    u32 h = 0x811C9DC5u ^ a;

    h = (h ^ b) * 0x01000193u;
    h ^= h >> 15;
    h = (h ^ c) * 0x01000193u;
    h ^= h >> 13;
    h = (h ^ d) * 0x01000193u;
    h ^= h >> 16;
    return h;
}

static bool8 HrPresent(u8 b)
{
    return b < gBattlersCount && !(sHr.t.absent & (1 << b));
}

static u8 HrOwner(u8 b)
{
    return b & 1; // master battlers 0, 2; the other player's 1, 3
}

// The party array game `g` keeps battler `b`'s mons in (call inside BEnter(g)).
static struct Pokemon *HrParty(u8 g, u8 b)
{
    return (HrOwner(b) == g) ? gPlayerParty : gEnemyParty;
}

static bool8 HrCanEnter(const struct HrTruth *t, u8 owner, u8 slot)
{
    return slot < t->count[owner] && !t->egg[owner][slot] && t->hp[owner][slot] != 0;
}

static bool8 HrOnField(const struct HrTruth *t, u8 owner, u8 slot)
{
    u8 b;

    for (b = owner; b < gBattlersCount; b += 2)
    {
        if (!(t->absent & (1 << b)) && t->active[b] == slot)
            return TRUE;
    }
    return FALSE;
}

// --- the engine's commands (the real Emit functions; raw layouts where they read engine state)

static void HrEmitNow(const struct HrEmitItem *it)
{
    static u8 sRaw[0x100];
    struct BattlePokemon mon;
    u8 b = it->battler, o = HrOwner(b), s = sHr.t.active[b];
    u32 i;

    gActiveBattler = b;
    gBattlerAttacker = b;
    gBattlerTarget = b ^ 1;
    switch (it->kind)
    {
    case HK_PRINT:
    case HK_PRINT_SEL:
        memset(sRaw, 0, sizeof(sRaw));
        sRaw[0] = (it->kind == HK_PRINT) ? CONTROLLER_PRINTSTRING : CONTROLLER_PRINTSTRINGPLAYERONLY;
        sRaw[2] = (u8)it->a;
        sRaw[3] = (u8)(it->a >> 8);
        PrepareBufferDataTransferLink(B_COMM_TO_CONTROLLER, 4 + sizeof(struct BattleMsgData), sRaw);
        break;
    case HK_MOVEANIM: // BtlController_EmitMoveAnimation reads the weather (engine state): the same bytes by hand
        memset(sRaw, 0, sizeof(sRaw));
        sRaw[0] = CONTROLLER_MOVEANIMATION;
        sRaw[1] = (u8)it->a;
        sRaw[2] = (u8)(it->a >> 8);
        sRaw[6] = (u8)it->b;
        PrepareBufferDataTransferLink(B_COMM_TO_CONTROLLER, 16 + sizeof(struct DisableStruct), sRaw);
        break;
    case HK_HPBAR:
        BtlController_EmitHealthBarUpdate(B_COMM_TO_CONTROLLER, it->a);
        break;
    case HK_SET_HP:
        BtlController_EmitSetMonData(B_COMM_TO_CONTROLLER, REQUEST_HP_BATTLE, 0, 2, (void *)&it->a);
        break;
    case HK_SET_STATUS:
        BtlController_EmitSetMonData(B_COMM_TO_CONTROLLER, REQUEST_STATUS_BATTLE, 0, 4, (void *)&it->b);
        break;
    case HK_SET_PP:
        sRaw[0] = (u8)it->b;
        BtlController_EmitSetMonData(B_COMM_TO_CONTROLLER, REQUEST_PPMOVE1_BATTLE + it->a, 0, 1, sRaw);
        break;
    case HK_SET_ALL:
        memset(&mon, 0, sizeof(mon));
        mon.species = sHr.t.species[o][s];
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            mon.moves[i] = sHr.t.moves[o][s][i];
            mon.pp[i] = sHr.t.pp[o][s][i];
        }
        for (i = 0; i < NUM_BATTLE_STATS; i++)
            mon.statStages[i] = sHr.t.stages[b][i];
        mon.hp = sHr.t.hp[o][s];
        mon.maxHP = sHr.t.maxHp[o][s];
        mon.level = 50;
        mon.status1 = sHr.t.status[o][s];
        mon.nickname[POKEMON_NAME_LENGTH] = EOS;
        mon.otName[PLAYER_NAME_LENGTH] = EOS;
        BtlController_EmitSetMonData(B_COMM_TO_CONTROLLER, REQUEST_ALL_BATTLE, 0, sizeof(mon), &mon);
        break;
    case HK_STATUSICON:
        BtlController_EmitStatusIconUpdate(B_COMM_TO_CONTROLLER, it->b, 0);
        break;
    case HK_FAINT:
        BtlController_EmitFaintAnimation(B_COMM_TO_CONTROLLER);
        break;
    case HK_RETURN:
        BtlController_EmitReturnMonToBall(B_COMM_TO_CONTROLLER, FALSE);
        break;
    case HK_SWITCHIN:
        BtlController_EmitSwitchInAnim(B_COMM_TO_CONTROLLER, (u8)it->a, FALSE);
        break;
    case HK_STANDBY:
        BtlController_EmitLinkStandbyMsg(B_COMM_TO_CONTROLLER, LINK_STANDBY_MSG_STOP_BOUNCE, FALSE);
        break;
    }
    MarkBattlerForControllerExec(b);
    sHr.commands++;
}

static void HrQueue(u8 battler, u8 kind, u16 a, u32 b, bool8 withNext)
{
    struct HrEmitItem *it;

    if (sHr.qCount >= HR_QUEUE)
    {
        sHr.badReads++;
        return;
    }
    it = &sHr.q[(sHr.qHead + sHr.qCount) % HR_QUEUE];
    it->battler = battler;
    it->kind = kind;
    it->a = a;
    it->b = b;
    it->withNext = withNext;
    sHr.qCount++;
}

// Emits the next group of queued commands (one engine frame). FALSE if the queue is empty.
static bool8 HrQueueStep(void)
{
    bool8 more;

    if (sHr.qCount == 0)
        return FALSE;
    do
    {
        struct HrEmitItem *it = &sHr.q[sHr.qHead];

        more = it->withNext && sHr.qCount > 1;
        HrEmitNow(it);
        sHr.qHead = (sHr.qHead + 1) % HR_QUEUE;
        sHr.qCount--;
    } while (more);
    return TRUE;
}

static void HrSwitchIn(u8 b, u8 slot)
{
    u32 i;

    sHr.t.active[b] = slot;
    for (i = 0; i < NUM_BATTLE_STATS; i++)
        sHr.t.stages[b][i] = DEFAULT_STAT_STAGE;
    HrQueue(b, HK_SWITCHIN, slot, 0, FALSE);
    HrQueue(b, HK_SET_ALL, 0, 0, FALSE);
}

static void HrSnapshot(struct HrTruth *dst)
{
    *dst = sHr.t;
}

// One action of the turn into the queue.
static void HrPlayAction(u8 b)
{
    u8 o = HrOwner(b), s, t, slot, k;
    u32 h = HrHash(sHr.seed, sHr.turn, b, 0xAC71);
    u16 dmg;

    if (!HrPresent(b))
        return;
    s = sHr.t.active[b];
    if (sHr.t.hp[o][s] == 0)
        return; // fainted earlier this turn
    if (sHr.kindOf[b] == 1)
    {
        sHr.switches++;
        HrQueue(b, HK_PRINT, STRINGID_RETURNMON, 0, FALSE);
        HrQueue(b, HK_RETURN, 0, 0, FALSE);
        HrSwitchIn(b, sHr.switchSlot[b]);
        HrQueue(b, HK_PRINT, STRINGID_SWITCHINMON, 0, FALSE);
        return;
    }
    // the target: an opposing battler that is still standing
    t = b ^ 1;
    if (sHr.doubles && (h & 1))
        t = b ^ 3;
    if (!HrPresent(t) || sHr.t.hp[HrOwner(t)][sHr.t.active[t]] == 0)
        t = (t == (b ^ 1)) ? (b ^ 3) : (b ^ 1);
    if (!HrPresent(t) || sHr.t.hp[HrOwner(t)][sHr.t.active[t]] == 0)
        return;
    slot = sHr.moveSlot[b];
    HrQueue(b, HK_PRINT, STRINGID_USEDMOVE, 0, FALSE);
    if (slot == HR_STRUGGLE)
    {
        sHr.struggles++;
    }
    else
    {
        sHr.t.pp[o][s][slot]--;
        HrQueue(b, HK_SET_PP, slot, sHr.t.pp[o][s][slot], FALSE);
    }
    dmg = (u16)(h % (sHr.t.maxHp[HrOwner(t)][sHr.t.active[t]] / 2 + 2));
    HrQueue(b, HK_MOVEANIM, (slot == HR_STRUGGLE) ? MOVE_STRUGGLE : sHr.t.moves[o][s][slot], dmg, FALSE);
    {
        u8 to = HrOwner(t), ts = sHr.t.active[t];

        sHr.t.hp[to][ts] = (sHr.t.hp[to][ts] > dmg) ? sHr.t.hp[to][ts] - dmg : 0;
        HrQueue(t, HK_HPBAR, sHr.t.hp[to][ts], 0, FALSE);
        HrQueue(t, HK_SET_HP, sHr.t.hp[to][ts], 0, FALSE);
        if (sHr.t.hp[to][ts] != 0 && sHr.t.status[to][ts] == 0 && (h >> 8) % 5 == 0)
        {
            sHr.t.status[to][ts] = ((h >> 12) & 1) ? STATUS1_POISON : STATUS1_PARALYSIS;
            HrQueue(t, HK_SET_STATUS, 0, sHr.t.status[to][ts], FALSE);
            HrQueue(t, HK_STATUSICON, 0, sHr.t.status[to][ts], FALSE);
        }
        // A stat change on the attacker, told together with a message on the target: two
        // controllers in one engine frame (the master's concurrency, kept by the mask).
        if ((h >> 16) % 4 == 0)
        {
            k = (u8)((h >> 20) % NUM_BATTLE_STATS);
            if (sHr.t.stages[b][k] < MAX_STAT_STAGE)
                sHr.t.stages[b][k]++;
            HrQueue(b, HK_SET_ALL, 0, 0, TRUE);
            HrQueue(t, HK_PRINT, STRINGID_USEDMOVE, 0, FALSE);
        }
        if (sHr.t.hp[to][ts] == 0)
        {
            HrQueue(t, HK_FAINT, 0, 0, FALSE);
            HrQueue(t, HK_PRINT, STRINGID_USEDMOVE, 0, FALSE);
            sHr.fainted |= 1 << t;
        }
    }
}

static void HrEndTurnEffects(void)
{
    u8 b, o, s;
    u16 d;

    for (b = 0; b < gBattlersCount; b++)
    {
        if (!HrPresent(b))
            continue;
        o = HrOwner(b);
        s = sHr.t.active[b];
        if (sHr.t.hp[o][s] == 0 || !(sHr.t.status[o][s] & STATUS1_POISON))
            continue;
        d = sHr.t.maxHp[o][s] / 8 + 1;
        sHr.t.hp[o][s] = (sHr.t.hp[o][s] > d) ? sHr.t.hp[o][s] - d : 0;
        HrQueue(b, HK_HPBAR, sHr.t.hp[o][s], 0, FALSE);
        HrQueue(b, HK_SET_HP, sHr.t.hp[o][s], 0, FALSE);
        if (sHr.t.hp[o][s] == 0)
        {
            HrQueue(b, HK_FAINT, 0, 0, FALSE);
            sHr.fainted |= 1 << b;
        }
    }
}

static bool8 HrOwnerHasMons(u8 owner)
{
    u8 i;

    for (i = 0; i < sHr.t.count[owner]; i++)
    {
        if (HrCanEnter(&sHr.t, owner, i))
            return TRUE;
    }
    return FALSE;
}

static bool8 HrOwnerHasBench(u8 owner)
{
    u8 i;

    for (i = 0; i < sHr.t.count[owner]; i++)
    {
        if (HrCanEnter(&sHr.t, owner, i) && !HrOnField(&sHr.t, owner, i))
            return TRUE;
    }
    return FALSE;
}

static bool8 HrAllMovesEmpty(u8 b)
{
    u8 o = HrOwner(b), s = sHr.t.active[b], i;

    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        if (sHr.t.moves[o][s][i] != MOVE_NONE && sHr.t.pp[o][s][i] != 0)
            return FALSE;
    }
    return TRUE;
}

// The questions of one round, emitted together (one engine frame), like the engine's action
// selection asking every battler at once. Two switch questions to one player wait for each other.
static void HrAsk(void)
{
    struct ChooseMoveStruct info;
    static const u8 sOrder[3] = { 0x01, 0x23, 0x45 };
    u8 b, o, s, i, partner;

    sHr.asked[0] = sHr.asked[1] = sHr.asked[2] = 0;
    for (b = 0; b < gBattlersCount; b++)
    {
        if (!HrPresent(b))
            continue;
        gActiveBattler = b;
        if (sHr.wantAction & (1 << b))
        {
            BtlController_EmitChooseAction(B_COMM_TO_CONTROLLER, 0, sHr.turn);
            sHr.asked[0] |= 1 << b;
        }
        else if (sHr.wantMove & (1 << b))
        {
            o = HrOwner(b);
            s = sHr.t.active[b];
            memset(&info, 0, sizeof(info));
            info.species = sHr.t.species[o][s];
            for (i = 0; i < MAX_MON_MOVES; i++)
            {
                info.moves[i] = sHr.t.moves[o][s][i];
                info.currentPP[i] = sHr.t.pp[o][s][i];
                info.maxPP[i] = 35;
            }
            BtlController_EmitChooseMove(B_COMM_TO_CONTROLLER, sHr.doubles, FALSE, &info);
            sHr.asked[1] |= 1 << b;
        }
        else if (sHr.wantSwitch & (1 << b))
        {
            partner = b ^ 2;
            if (sHr.doubles && (sHr.asked[2] & (1 << partner)))
                continue; // the partner chooses first
            BtlController_EmitChoosePokemon(B_COMM_TO_CONTROLLER, PARTY_ACTION_CHOOSE_MON,
                                            (sHr.doubles && (sHr.decided & (1 << partner)) && sHr.kindOf[partner] == 1) ? sHr.switchSlot[partner] : HR_NO_SLOT,
                                            ABILITY_NONE, (u8 *)sOrder);
            sHr.asked[2] |= 1 << b;
        }
        else
        {
            continue;
        }
        MarkBattlerForControllerExec(b);
        sHr.commands++;
    }
}

static void HrRead(void)
{
    u8 b, act, slot;
    u16 v;

    for (b = 0; b < gBattlersCount; b++)
    {
        const u8 *r = gBattleBufferB[b];

        if (sHr.asked[0] & (1 << b))
        {
            sHr.wantAction &= ~(1 << b);
            if (r[0] != CONTROLLER_TWORETURNVALUES)
            {
                sHr.badReads++;
                sHr.wantAction |= 1 << b;
                continue;
            }
            act = r[1];
            if (act == B_ACTION_USE_MOVE)
            {
                if (HrAllMovesEmpty(b))
                {
                    sHr.decided |= 1 << b;
                    sHr.kindOf[b] = 0;
                    sHr.moveSlot[b] = HR_STRUGGLE;
                }
                else
                {
                    sHr.wantMove |= 1 << b;
                }
            }
            else if (act == B_ACTION_SWITCH)
            {
                sHr.wantSwitch |= 1 << b;
            }
            else if (act == B_ACTION_USE_ITEM) // a link battle: "items can't be used now", ask again
            {
                sHr.reasks++;
                HrQueue(b, HK_PRINT_SEL, STRINGID_USEDMOVE, 0, FALSE);
                sHr.wantAction |= 1 << b;
            }
            else if (act == B_ACTION_RUN)
            {
                sHr.forfeit = TRUE;
                sHr.forfeits++;
                sHr.loser = HrOwner(b);
            }
            else
            {
                sHr.badReads++;
            }
        }
        else if (sHr.asked[1] & (1 << b))
        {
            sHr.wantMove &= ~(1 << b);
            v = r[2] | (r[3] << 8);
            slot = r[2];
            if (r[0] != CONTROLLER_TWORETURNVALUES || r[1] != B_ACTION_EXEC_SCRIPT)
            {
                sHr.badReads++;
                sHr.wantMove |= 1 << b;
            }
            else if (v == 0xFFFF)
            {
                sHr.cancels++;
                sHr.wantAction |= 1 << b;
            }
            else if (slot >= MAX_MON_MOVES || sHr.t.moves[HrOwner(b)][sHr.t.active[b]][slot] == MOVE_NONE)
            {
                sHr.badReads++; // the copy task refuses these first
                sHr.wantMove |= 1 << b;
            }
            else if (sHr.t.pp[HrOwner(b)][sHr.t.active[b]][slot] == 0) // the engine: "no PP left", ask again
            {
                sHr.ppReasks++;
                HrQueue(b, HK_PRINT_SEL, STRINGID_USEDMOVE, 0, FALSE);
                sHr.wantMove |= 1 << b;
            }
            else
            {
                sHr.decided |= 1 << b;
                sHr.kindOf[b] = 0;
                sHr.moveSlot[b] = slot;
            }
        }
        else if (sHr.asked[2] & (1 << b))
        {
            sHr.wantSwitch &= ~(1 << b);
            if (r[0] != CONTROLLER_CHOSENMONRETURNVALUE)
            {
                sHr.badReads++;
                sHr.wantSwitch |= 1 << b;
            }
            else if (r[1] == PARTY_SIZE)
            {
                sHr.cancels++;
                sHr.wantAction |= 1 << b;
            }
            else if (!HrCanEnter(&sHr.t, HrOwner(b), r[1]) || HrOnField(&sHr.t, HrOwner(b), r[1]))
            {
                sHr.badReads++;
                sHr.wantAction |= 1 << b;
            }
            else
            {
                sHr.decided |= 1 << b;
                sHr.kindOf[b] = 1;
                sHr.switchSlot[b] = r[1];
            }
        }
    }
}

static void HrStartEnd(u8 loser)
{
    sHr.loser = loser;
    sHr.phase = HR_PH_END;
}

// The master's engine: one step per frame once every controller it waits for is done.
static void HrEngine(void)
{
    u8 b, i, n, o;
    static const u8 sOrder[3] = { 0x01, 0x23, 0x45 };

    if (gBattleControllerExecFlags != 0)
        return;
    if (HrQueueStep())
        return;
    switch (sHr.phase)
    {
    case HR_PH_INTRO:
        for (b = 0; b < gBattlersCount; b++)
            HrSwitchIn(b, sHr.t.active[b]);
        sHr.turn = 1;
        sHr.phase = HR_PH_TURN;
        break;
    case HR_PH_TURN:
        if (sHr.turn > HR_TURN_CAP)
        {
            HrStartEnd(2);
            break;
        }
        HrSnapshot(&sHr.snap[sHr.turn % 4]);
        sHr.wantAction = sHr.wantMove = sHr.wantSwitch = sHr.decided = 0;
        sHr.fainted = 0;
        sHr.endTurnDone = FALSE;
        for (b = 0; b < gBattlersCount; b++)
        {
            sHr.attempt[b] = 0;
            if (HrPresent(b))
                sHr.wantAction |= 1 << b;
        }
        sHr.phase = HR_PH_ASK;
        break;
    case HR_PH_ASK:
        HrAsk();
        sHr.phase = HR_PH_READ;
        break;
    case HR_PH_READ:
        HrRead();
        if (sHr.forfeit)
        {
            HrStartEnd(sHr.loser);
            break;
        }
        if (sHr.wantAction | sHr.wantMove | sHr.wantSwitch)
        {
            sHr.phase = HR_PH_ASK;
            break;
        }
        for (b = 0; b < gBattlersCount; b++)
        {
            if (HrPresent(b))
                HrQueue(b, HK_STANDBY, 0, 0, TRUE);
        }
        if (sHr.qCount != 0)
            sHr.q[(sHr.qHead + sHr.qCount - 1) % HR_QUEUE].withNext = FALSE;
        // switches first, then the moves in a random order
        sHr.orderCount = 0;
        for (b = 0; b < gBattlersCount; b++)
        {
            if (HrPresent(b) && sHr.kindOf[b] == 1)
                sHr.order[sHr.orderCount++] = b;
        }
        n = sHr.orderCount;
        for (b = 0; b < gBattlersCount; b++)
        {
            if (HrPresent(b) && sHr.kindOf[b] == 0)
                sHr.order[sHr.orderCount++] = b;
        }
        for (i = n; i + 1 < sHr.orderCount; i++)
        {
            u8 j = (u8)(i + HrHash(sHr.seed, sHr.turn, i, 0x0D) % (sHr.orderCount - i)), tmp = sHr.order[i];

            sHr.order[i] = sHr.order[j];
            sHr.order[j] = tmp;
        }
        sHr.orderPos = 0;
        sHr.phase = HR_PH_PLAY;
        break;
    case HR_PH_PLAY:
        if (sHr.orderPos < sHr.orderCount)
        {
            HrPlayAction(sHr.order[sHr.orderPos++]);
            break;
        }
        if (!sHr.endTurnDone)
        {
            sHr.endTurnDone = TRUE;
            HrEndTurnEffects();
            break;
        }
        sHr.phase = HR_PH_REPLACE_ASK;
        break;
    case HR_PH_REPLACE_ASK:
        for (o = 0; o < 2; o++)
        {
            if (!HrOwnerHasMons(o))
            {
                HrStartEnd(o);
                return;
            }
        }
        // one send-out question per player at a time (the partner's pick is in the command)
        sHr.asked[2] = 0;
        for (b = 0; b < gBattlersCount; b++)
        {
            if (!(sHr.fainted & (1 << b)))
                continue;
            o = HrOwner(b);
            if (!HrOwnerHasBench(o))
            {
                sHr.fainted &= ~(1 << b);
                sHr.t.absent |= 1 << b; // nothing left to send out here
                continue;
            }
            if (sHr.asked[2] & (1 << (b ^ 2)))
                continue;
            gActiveBattler = b;
            BtlController_EmitChoosePokemon(B_COMM_TO_CONTROLLER, PARTY_ACTION_SEND_OUT,
                                            HR_NO_SLOT,
                                            ABILITY_NONE, (u8 *)sOrder);
            MarkBattlerForControllerExec(b);
            sHr.commands++;
            sHr.asked[2] |= 1 << b;
        }
        if (sHr.asked[2] == 0)
        {
            sHr.turn++;
            sHr.turnsPlayed++;
            sHr.phase = HR_PH_TURN;
        }
        else
        {
            sHr.phase = HR_PH_REPLACE_READ;
        }
        break;
    case HR_PH_REPLACE_READ:
        for (b = 0; b < gBattlersCount; b++)
        {
            const u8 *r = gBattleBufferB[b];

            if (!(sHr.asked[2] & (1 << b)))
                continue;
            if (r[0] != CONTROLLER_CHOSENMONRETURNVALUE || r[1] >= PARTY_SIZE
             || !HrCanEnter(&sHr.t, HrOwner(b), r[1]) || HrOnField(&sHr.t, HrOwner(b), r[1]))
            {
                sHr.badReads++;
                continue; // asked again
            }
            sHr.fainted &= ~(1 << b);
            HrSwitchIn(b, r[1]);
        }
        sHr.phase = HR_PH_REPLACE_ASK;
        break;
    case HR_PH_END:
        if (!MP_BattleHostRunCaughtUp())
            break; // Cmd_endlinkbattle's hook: the other player plays everything first
        {
            static u8 sEnd[8];

            HrSnapshot(&sHr.finalSnap);
            memset(sEnd, 0, sizeof(sEnd));
            sEnd[0] = CONTROLLER_ENDLINKBATTLE;
            sEnd[1] = (sHr.loser == 2) ? B_OUTCOME_DREW : (sHr.loser == 0) ? B_OUTCOME_LOST : B_OUTCOME_WON;
            gActiveBattler = 0;
            PrepareBufferDataTransferLink(B_COMM_TO_CONTROLLER, 6, sEnd);
            MarkBattlerForControllerExec(0);
            sHr.commands++;
        }
        sHr.phase = HR_PH_END_SENT;
        break;
    case HR_PH_END_SENT:
        sHr.phase = HR_PH_OVER;
        break;
    }
}

// --- both games' controllers ----------------------------------------------------------------

static void HrCheckState(u8 g, const struct HrTruth *t, const char *when)
{
    u8 o, s, b, i;
    struct Pokemon *party;
    bool8 bad = FALSE;
    char why[96];

    why[0] = '\0';
    sHr.checks++;
    for (o = 0; o < 2 && !bad; o++)
    {
        party = (o == g) ? gPlayerParty : gEnemyParty;
        for (s = 0; s < t->count[o] && !bad; s++)
        {
            if (GetMonData(&party[s], MON_DATA_HP) != t->hp[o][s])
                bad = TRUE, snprintf(why, sizeof(why), "HP of player %u slot %u: %u, not %u", o, s, (unsigned)GetMonData(&party[s], MON_DATA_HP), t->hp[o][s]);
            else if (GetMonData(&party[s], MON_DATA_STATUS) != t->status[o][s])
                bad = TRUE, snprintf(why, sizeof(why), "status of player %u slot %u", o, s);
            for (i = 0; i < MAX_MON_MOVES && !bad; i++)
            {
                if (GetMonData(&party[s], MON_DATA_PP1 + i) != t->pp[o][s][i])
                    bad = TRUE, snprintf(why, sizeof(why), "PP %u of player %u slot %u", i, o, s);
            }
        }
    }
    for (b = 0; b < gBattlersCount && !bad; b++)
    {
        if (t->absent & (1 << b))
            continue;
        if (gBattlerPartyIndexes[b] != t->active[b])
            bad = TRUE, snprintf(why, sizeof(why), "battler %u party slot %u, not %u", b, gBattlerPartyIndexes[b], t->active[b]);
        else if (memcmp(sHr.stages[g][b], t->stages[b], NUM_BATTLE_STATS) != 0)
            bad = TRUE, snprintf(why, sizeof(why), "battler %u stat stages", b);
    }
    if (bad)
    {
        if (sHr.desyncs == 0)
            snprintf(sHr.firstDesync, sizeof(sHr.firstDesync), "game %c, %s turn %u: %s", 'A' + g, when, (unsigned)sHr.turn, why);
        sHr.desyncs++;
    }
}

static void HrApply(u8 g, u8 b)
{
    const u8 *c = gBattleBufferA[b];
    struct Pokemon *mon = &HrParty(g, b)[gBattlerPartyIndexes[b] % PARTY_SIZE];
    struct BattlePokemon bm;
    u32 v, i;

    if (c[0] == CONTROLLER_SWITCHINANIM)
    {
        gBattlerPartyIndexes[b] = c[1];
        return;
    }
    if (c[0] != CONTROLLER_SETMONDATA)
        return;
    switch (c[1])
    {
    case REQUEST_ALL_BATTLE:
        memcpy(&bm, &c[3], sizeof(bm));
        v = bm.hp;
        SetMonData(mon, MON_DATA_HP, &v);
        v = bm.status1;
        SetMonData(mon, MON_DATA_STATUS, &v);
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            v = bm.pp[i];
            SetMonData(mon, MON_DATA_PP1 + i, &v);
        }
        memcpy(sHr.stages[g][b], bm.statStages, NUM_BATTLE_STATS);
        break;
    case REQUEST_HP_BATTLE:
        v = c[3] | (c[4] << 8);
        SetMonData(mon, MON_DATA_HP, &v);
        break;
    case REQUEST_STATUS_BATTLE:
        v = c[3] | (c[4] << 8) | (c[5] << 16) | ((u32)c[6] << 24);
        SetMonData(mon, MON_DATA_STATUS, &v);
        break;
    default:
        if (c[1] >= REQUEST_PPMOVE1_BATTLE && c[1] < REQUEST_PPMOVE1_BATTLE + MAX_MON_MOVES)
        {
            v = c[3];
            SetMonData(mon, MON_DATA_PP1 + (c[1] - REQUEST_PPMOVE1_BATTLE), &v);
        }
        break;
    }
}

// The player's choice on game `g` for its battler `b`, from that game's own data (its menus).
static void HrChoose(u8 g, u8 b, struct HrCtrl *c)
{
    const u8 *cmd = gBattleBufferA[b];
    struct ChooseMoveStruct info;
    struct Pokemon *party = gPlayerParty;
    u32 h = HrHash(sHr.seed, sHr.turn * 8 + b, sHr.cmdCount[g], 0xC40C);
    u8 cand[PARTY_SIZE], n = 0, i, slot, avoid;

    switch (cmd[0])
    {
    case CONTROLLER_CHOOSEACTION:
        c->replyKind = 1;
        c->r2 = 0;
        // candidates for a switch: healthy, not on the field
        for (i = 0; i < PARTY_SIZE; i++)
        {
            if (GetMonData(&party[i], MON_DATA_SPECIES_OR_EGG) != SPECIES_NONE && !GetMonData(&party[i], MON_DATA_IS_EGG)
             && GetMonData(&party[i], MON_DATA_HP) != 0 && i != gBattlerPartyIndexes[b] && (!sHr.doubles || i != gBattlerPartyIndexes[b ^ 2]))
                n++;
        }
        if (h % 1000 < 4)
            c->r1 = B_ACTION_RUN;
        else if (h % 100 < 10 && n != 0)
            c->r1 = B_ACTION_SWITCH;
        else if (h % 100 < 13)
            c->r1 = B_ACTION_USE_ITEM;
        else
            c->r1 = B_ACTION_USE_MOVE;
        break;
    case CONTROLLER_CHOOSEMOVE:
        c->replyKind = 1;
        c->r1 = B_ACTION_EXEC_SCRIPT;
        memcpy(&info, &cmd[4], sizeof(info));
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            if (info.moves[i] != MOVE_NONE && info.currentPP[i] != 0)
                cand[n++] = i;
        }
        if (h % 100 < 5)
        {
            c->r2 = 0xFFFF; // B: back to the action menu
            return;
        }
        if (h % 100 < 10)
        {
            for (i = 0; i < MAX_MON_MOVES; i++)
            {
                if (info.moves[i] != MOVE_NONE && info.currentPP[i] == 0)
                {
                    c->r2 = i | ((b ^ 1) << 8); // a move without PP: the engine refuses it politely
                    return;
                }
            }
        }
        slot = (n != 0) ? cand[(h >> 8) % n] : 0;
        c->r2 = slot | ((b ^ 1) << 8);
        break;
    case CONTROLLER_CHOOSEPOKEMON:
        c->replyKind = 2;
        avoid = cmd[2];
        for (i = 0; i < PARTY_SIZE; i++)
        {
            if (GetMonData(&party[i], MON_DATA_SPECIES_OR_EGG) != SPECIES_NONE && !GetMonData(&party[i], MON_DATA_IS_EGG)
             && GetMonData(&party[i], MON_DATA_HP) != 0 && i != gBattlerPartyIndexes[b] && i != avoid
             && (!sHr.doubles || i != gBattlerPartyIndexes[b ^ 2] || (sHr.t.absent & (1 << (b ^ 2)))))
                cand[n++] = i;
        }
        if (n == 0 || ((cmd[1] & 0xF) != PARTY_ACTION_SEND_OUT && h % 100 < 10))
            c->r1 = PARTY_SIZE; // cancel (allowed: not a send-out)
        else
            c->r1 = cand[(h >> 8) % n];
        break;
    }
}

static u16 HrDur(u8 g, u8 cmd, bool8 owner)
{
    u32 h = HrHash(sHr.seed, g, sHr.cmdCount[g], cmd);
    u16 d;

    switch (cmd)
    {
    case CONTROLLER_MOVEANIMATION:      d = 20 + h % 31; break;
    case CONTROLLER_PRINTSTRING:        d = 12 + h % 30; break;
    case CONTROLLER_PRINTSTRINGPLAYERONLY: d = 10 + h % 11; break;
    case CONTROLLER_HEALTHBARUPDATE:    d = 8 + h % 13; break;
    case CONTROLLER_FAINTANIMATION:     d = 10 + h % 16; break;
    case CONTROLLER_SWITCHINANIM:       d = 15 + h % 16; break;
    case CONTROLLER_RETURNMONTOBALL:    d = 8 + h % 8; break;
    case CONTROLLER_STATUSICONUPDATE:   d = 1; break;
    case CONTROLLER_CHOOSEACTION:
    case CONTROLLER_CHOOSEMOVE:
    case CONTROLLER_CHOOSEPOKEMON:      d = owner ? 15 + h % 31 : 0; break;
    default:                            d = 0; break;
    }
    if (sHr.stalls && g == G_B && (h >> 16) % 30 == 0)
        d += 60 + (h >> 8) % 60; // the other machine hiccups
    return d;
}

static void HrCtrlFinish(u8 g, u8 b, struct HrCtrl *c)
{
    u8 done[4];

    gActiveBattler = b;
    if (c->replyKind == 1)
        BtlController_EmitTwoReturnValues(B_COMM_TO_ENGINE, c->r1, c->r2);
    else if (c->replyKind == 2)
        BtlController_EmitChosenMonReturnValue(B_COMM_TO_ENGINE, c->r1, NULL);
    // *BufferExecCompleted in a link battle
    memset(done, 0, sizeof(done));
    done[0] = GetMultiplayerId();
    PrepareBufferDataTransferLink(B_COMM_CONTROLLER_IS_DONE, 4, done);
    gBattleBufferA[b][0] = CONTROLLER_TERMINATOR_NOP;
    c->running = FALSE;
}

static void HrControllers(u8 g)
{
    u8 b;

    for (b = 0; b < gBattlersCount; b++)
    {
        struct HrCtrl *c = &sHr.ctrl[g][b];
        bool8 owner = (HrOwner(b) == g);

        if (!c->running)
        {
            // *BufferRunCommand: our bit of gBattleControllerExecFlags (on the slave: the master's)
            if (!(gBattleControllerExecFlags & gBitTable[b]) || gBattleBufferA[b][0] == CONTROLLER_TERMINATOR_NOP)
                continue;
            c->running = TRUE;
            c->cmd = gBattleBufferA[b][0];
            c->replyKind = 0;
            HrApply(g, b);
            if (c->cmd == CONTROLLER_CHOOSEACTION && owner)
                HrCheckState(g, &sHr.snap[(gBattleBufferA[b][2] | (gBattleBufferA[b][3] << 8)) % 4], "start of");
            if (c->cmd == CONTROLLER_ENDLINKBATTLE)
            {
                sHr.ended[g] = TRUE;
                HrCheckState(g, &sHr.finalSnap, "end of the battle,");
            }
            if (owner)
                HrChoose(g, b, c);
            c->left = HrDur(g, c->cmd, owner);
            sHr.cmdCount[g]++;
        }
        if (c->left != 0)
            c->left--;
        if (c->left == 0)
            HrCtrlFinish(g, b, c);
    }
}

static void HrModel(u8 g)
{
    struct MpHostRunInfo info;

    if (g == G_A)
    {
        if (sHr.phase != HR_PH_OVER)
            HrEngine();
        MP_BattleHostRunSelftestInfo(&info);
        if (info.behind > sHr.maxBehind)
            sHr.maxBehind = info.behind;
    }
    HrControllers(g);
}

// --- set-up ---------------------------------------------------------------------------------

static const u16 sHrSpecies[] = { SPECIES_PIKACHU, SPECIES_MUDKIP, SPECIES_TORCHIC, SPECIES_TREECKO, SPECIES_ZIGZAGOON, SPECIES_WINGULL };
static const u16 sHrMoves[] = { MOVE_TACKLE, MOVE_GROWL, MOVE_EMBER, MOVE_WATER_GUN, MOVE_QUICK_ATTACK, MOVE_THUNDER_SHOCK };

static void HrMakeParty(u8 owner)
{
    u8 n = 3 + HrHash(sHr.seed, owner, 1, 2) % 4, s, i;

    sHr.t.count[owner] = n;
    for (s = 0; s < n; s++)
    {
        u32 h = HrHash(sHr.seed, owner, s, 3);

        sHr.t.species[owner][s] = sHrSpecies[h % ARRAY_COUNT(sHrSpecies)];
        sHr.t.egg[owner][s] = (s == n - 1 && n > 3 && (h >> 8) % 2 == 0); // an egg that can never battle
        sHr.t.maxHp[owner][s] = 40 + (h >> 4) % 60;
        sHr.t.hp[owner][s] = sHr.t.maxHp[owner][s];
        sHr.t.status[owner][s] = 0;
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            if (i >= 2 + (h >> 12) % 3)
            {
                sHr.t.moves[owner][s][i] = MOVE_NONE; // an empty move slot
                sHr.t.pp[owner][s][i] = 0;
            }
            else
            {
                sHr.t.moves[owner][s][i] = sHrMoves[(h >> (16 + i * 3)) % ARRAY_COUNT(sHrMoves)];
                sHr.t.pp[owner][s][i] = 2 + (h >> (20 + i)) % 8; // runs out: 0-PP refusals and Struggle
            }
        }
    }
}

static void HrFillParty(struct Pokemon *party, u8 owner)
{
    u8 s, i;
    u32 v;

    ZeroMonData(&party[0]);
    for (s = 0; s < PARTY_SIZE; s++)
        ZeroMonData(&party[s]);
    for (s = 0; s < sHr.t.count[owner]; s++)
    {
        CreateMon(&party[s], sHr.t.species[owner][s], 50, 0, TRUE, 0x1000u + s, OT_ID_PRESET, 0x5155u + owner);
        for (i = 0; i < MAX_MON_MOVES; i++)
        {
            v = sHr.t.moves[owner][s][i];
            SetMonData(&party[s], MON_DATA_MOVE1 + i, &v);
            v = sHr.t.pp[owner][s][i];
            SetMonData(&party[s], MON_DATA_PP1 + i, &v);
        }
        v = sHr.t.maxHp[owner][s];
        SetMonData(&party[s], MON_DATA_MAX_HP, &v);
        SetMonData(&party[s], MON_DATA_HP, &v);
        v = 0;
        SetMonData(&party[s], MON_DATA_STATUS, &v);
        if (sHr.t.egg[owner][s])
        {
            v = TRUE;
            SetMonData(&party[s], MON_DATA_IS_EGG, &v);
        }
    }
}

// Game `g` (link id g) in a link battle: its parties (its own, and the other's as received at the
// battle start), the battler positions as InitLinkBtlControllers sets them, step 2 on or off.
static void HrSetUpGame(u8 g, bool8 hostRun)
{
    u8 b, i;

    BEnter(g);
    if (sHr.doubles)
        gBattleTypeFlags |= BATTLE_TYPE_DOUBLE;
    gBattlersCount = sHr.doubles ? MAX_BATTLERS_COUNT : 2;
    for (b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        bool8 mine = (HrOwner(b) == g);

        gBattlerPositions[b] = (mine ? B_SIDE_PLAYER : B_SIDE_OPPONENT) | ((b >= 2) ? BIT_FLANK : 0);
        gBattlerPartyIndexes[b] = sHr.t.active[b];
        for (i = 0; i < NUM_BATTLE_STATS; i++)
            sHr.stages[g][b][i] = DEFAULT_STAT_STAGE;
    }
    HrFillParty(gPlayerParty, g);
    HrFillParty(gEnemyParty, g ^ 1);
    MP_BattleHostRunBegin(hostRun);
    BLeave();
}

static void HrInitBattle(u32 seed, bool8 doubles, bool8 stalls)
{
    u8 b, i;

    memset(&sHr, 0, sizeof(sHr));
    sHr.seed = seed;
    sHr.doubles = doubles;
    sHr.stalls = stalls;
    HrMakeParty(0);
    HrMakeParty(1);
    for (b = 0; b < MAX_BATTLERS_COUNT; b++)
    {
        sHr.t.active[b] = (b >= 2) ? 1 : 0;
        sHr.switchSlot[b] = HR_NO_SLOT;
        for (i = 0; i < NUM_BATTLE_STATS; i++)
            sHr.t.stages[b][i] = DEFAULT_STAT_STAGE;
    }
    if (!doubles)
        sHr.t.absent = 0;
    sHr.phase = HR_PH_INTRO;
}

struct HrResult
{
    u32 frames, turns, commands;
    bool8 finished;
    u32 rejects;
    struct MpHostRunInfo a, b;
};

enum
{
    HR_CUT_NONE,
    HR_CUT_SLAVE_LEAVES,    // the other player's session leaves while the master streams a turn
    HR_CUT_MASTER_LEAVES,   // the master's session leaves while the other player plays a command
};

// One battle on the real link stack. `cut`: a disconnect in the middle (the survivor must get
// the link error, nothing is refused, nothing written past the ring).
static void RunHostRunBattle(bool8 hostIsMember, bool8 hostRun, u8 net, u32 seed, bool8 doubles, bool8 stalls, u8 cut,
                             const char *name, struct HrResult *res)
{
    static struct SaveBlock1 save1[G_COUNT];
    static struct SaveBlock2 save2[G_COUNT];
    u32 failuresBefore = sFail;
    u32 rejectsBefore;
    u32 start;
    u8 mask, laggy, g;
    bool8 linkError = FALSE, cutDone = FALSE, survivorError = FALSE;
    u8 survivor = G_A;
    char what[220];

    memset(res, 0, sizeof(*res));
    L_CHECK(SetUpPair(hostIsMember, &mask, &laggy), "PS-122: session set-up");
    LinkUp(mask, "PS-122: player-data exchange");
    BattleInitGame(G_A, TRUE);
    BattleInitGame(G_B, FALSE);
    HrInitBattle(seed, doubles, stalls);
    HrSetUpGame(G_A, hostRun);
    HrSetUpGame(G_B, hostRun);
    for (g = 0; g < G_COUNT; g++)
    {
        save1[g] = sGames[g].save1;
        save2[g] = sGames[g].save2;
    }
    rejectsBefore = MP_LinkGetRejectCount();

    start = MpTransport_GetTimeMs();
    while (res->frames < HR_FRAME_CAP && (u32)(MpTransport_GetTimeMs() - start) < HR_TIME_LIMIT_MS)
    {
        if (sHr.phase == HR_PH_OVER && sHr.ended[G_A] && sHr.ended[G_B]
         && !sHr.ctrl[G_A][0].running && !sHr.ctrl[G_B][0].running)
            break;
        if (cut != HR_CUT_NONE && !cutDone)
        {
            struct MpHostRunInfo info;
            bool8 now;

            BEnter(G_A);
            MP_BattleHostRunSelftestInfo(&info);
            BLeave();
            if (cut == HR_CUT_SLAVE_LEAVES)
                now = (sHr.turn >= 3 && info.behind >= 3); // mid-turn: the master is ahead
            else
                now = (sHr.turn >= 3 && sHr.ctrl[G_B][sHr.doubles ? 3 : 1].running && sHr.ctrl[G_B][sHr.doubles ? 3 : 1].left > 4)
                   || (sHr.turn >= 3 && sHr.ctrl[G_B][0].running && sHr.ctrl[G_B][0].left > 4); // mid-command on the other player
            if (now)
            {
                cutDone = TRUE;
                survivor = (cut == HR_CUT_SLAVE_LEAVES) ? G_A : G_B;
                Sel(sGames[(cut == HR_CUT_SLAVE_LEAVES) ? G_B : G_A].session);
                MP_Leave();
                MP_LOG("selftest: link: PS-122 [%s]: %s left at turn %u (master %u commands ahead)\n", name,
                       (cut == HR_CUT_SLAVE_LEAVES) ? "the other player" : "the master", (unsigned)sHr.turn, (unsigned)info.behind);
            }
        }
        if (cutDone)
        {
            // Only the survivor's game runs on (the other one left); it must reach the link error.
            for (g = 0; g < S_COUNT; g++)
            {
                Sel(g);
                MP_Update();
                DrainEvents();
            }
            BattleTick(survivor, NULL, TRUE);
            Enter(survivor);
            if (gMain.callback2 == CB2_LinkError || (gLinkStatus & LINK_STAT_ERRORS))
                survivorError = TRUE;
            Leave();
            res->frames++;
            if (survivorError)
                break;
            continue;
        }
        BattleNetFrame(net, laggy, res->frames, HrModel, 0x3);
        res->frames++;
        linkError = BattleLinkErrorAny();
        if (linkError)
            break;
    }
    res->turns = sHr.turnsPlayed;
    res->commands = sHr.commands;
    res->finished = (sHr.phase == HR_PH_OVER && sHr.ended[G_A] && sHr.ended[G_B]);
    res->rejects = MP_LinkGetRejectCount() - rejectsBefore;
    BEnter(G_A); MP_BattleHostRunSelftestInfo(&res->a); BLeave();
    BEnter(G_B); MP_BattleHostRunSelftestInfo(&res->b); BLeave();

    snprintf(what, sizeof(what), "PS-122 battle [%s]", name);
    if (cut == HR_CUT_NONE)
    {
        L_CHECK(res->finished, "PS-122: the battle ran to its end on both games in time");
        L_CHECK(!linkError, "PS-122: no link error");
        L_CHECK(sHr.desyncs == 0, "PS-122: both games' battle state matched the engine's at every turn and at the end");
        L_CHECK(sHr.checks >= 2 * (res->turns + 1), "PS-122: the state was checked every turn on both games");
        L_CHECK(sHr.badReads == 0, "PS-122: the engine only read answers to its questions");
        L_CHECK(res->a.behind == 0, "PS-122: every command acknowledged at the end");
        L_CHECK(res->a.on == hostRun && res->b.on == hostRun, "PS-122: the mode stayed as set");
        if (hostRun && res->turns >= 3) // a forfeit in the first turn streams little
            L_CHECK(res->a.streamed > res->a.waited, "PS-122: most commands streamed without waiting for the other player");
        else
            L_CHECK(res->a.streamed == 0 && res->b.gateWaits == 0, "PS-122: lockstep: nothing streamed, no gate");
    }
    else
    {
        L_CHECK(cutDone, "PS-122: the disconnect happened mid-turn");
        L_CHECK(survivorError, "PS-122: the survivor got the link error (PS-054 path)");
        L_CHECK(sHr.desyncs == 0, "PS-122: no state mismatch before the disconnect");
    }
    L_CHECK(res->rejects == 0, "PS-122: nothing refused (honest games)");
    L_CHECK(BattleRingGuardOk(G_A) && BattleRingGuardOk(G_B), "PS-122: nothing written past either battle ring");
    for (g = 0; g < G_COUNT; g++)
        L_CHECK(memcmp(&save1[g], &sGames[g].save1, sizeof(save1[g])) == 0 && memcmp(&save2[g], &sGames[g].save2, sizeof(save2[g])) == 0,
                "PS-122: the save blocks are untouched by the battle link path");
    if (sHr.desyncs != 0)
        MP_LOG("selftest: FAIL: link: PS-122 [%s]: %u state mismatches; first: %s\n", name, (unsigned)sHr.desyncs, sHr.firstDesync);
    MP_LOG("selftest: link: PS-122 [%s]: %s after %u turns, %u frames (%u.%u per turn), %u commands; "
           "streamed %u, waited %u (answers, end), window waits %u, max %u commands ahead; other player's gate waits %u; "
           "state checks %u, mismatches %u; switches %u, forfeits %u, item re-asks %u, 0-PP re-asks %u, cancels %u, Struggle %u\n",
           name, res->finished ? "ended" : (cut != HR_CUT_NONE ? "cut" : "NOT FINISHED"), (unsigned)res->turns, (unsigned)res->frames,
           (unsigned)(res->turns ? res->frames / res->turns : 0), (unsigned)(res->turns ? res->frames * 10 / res->turns % 10 : 0),
           (unsigned)res->commands, (unsigned)res->a.streamed, (unsigned)res->a.waited, (unsigned)res->a.windowWaits, (unsigned)sHr.maxBehind,
           (unsigned)res->b.gateWaits, (unsigned)sHr.checks, (unsigned)sHr.desyncs, (unsigned)sHr.switches, (unsigned)sHr.forfeits,
           (unsigned)sHr.reasks, (unsigned)sHr.ppReasks, (unsigned)sHr.cancels, (unsigned)sHr.struggles);
    BattleEndGame(G_A);
    BattleEndGame(G_B);
    gLink.hardwareError = FALSE;
    LinkDown(failuresBefore);
    LeaveAll();
    Report(what, failuresBefore);
}

// --- bad input: what the other player may send, checked on the master -------------------------

static u16 HrMsg(u8 *dst, u8 bufferIdByte, u8 battler, const u8 *payload, u16 len)
{
    u16 size = (u16)((len + 3) & ~3);

    memset(dst, 0, 8 + size);
    dst[0] = bufferIdByte;
    dst[1] = battler;
    dst[4] = (u8)size;
    dst[5] = (u8)(size >> 8);
    memcpy(&dst[8], payload, len);
    return (u16)(8 + size);
}

static u32 sHrRejects, sHrExpected;

#define HR_REFUSED(call, what) do { sHrExpected++; L_CHECK(!(call), what); } while (0)

// Delivers one message from link id `who` into game A's ring and runs its copy task (in BEnter(G_A)).
static bool8 HrInject(u8 who, u8 bufferIdByte, u8 battler, const u8 *payload, u16 len)
{
    static u8 sMsg[BLOCK_BUFFER_SIZE + 8];
    u32 before = MP_LinkGetRejectCount();
    u16 size = HrMsg(sMsg, bufferIdByte, battler, payload, len);

    L_CHECK(MP_BattleLinkDeliverDirect(who, sMsg, size) == MP_BATTLE_DIRECT_TAKEN, "PS-122 bad input: the message went into the ring path");
    MP_BattleLinkSelftestRunTasks(FALSE, TRUE);
    MP_BattleLinkSelftestRunTasks(FALSE, TRUE);
    gLink.hardwareError = FALSE;
    gBattleControllerExecFlags = 0; // the controllers of this test never run
    if (MP_LinkGetRejectCount() != before)
    {
        sHrRejects++;
        return FALSE;
    }
    return TRUE;
}

// The master hands its own command for `battler` over (as if back from the bus).
static void HrOwnCommand(u8 battler, const u8 *cmd, u16 len)
{
    L_CHECK(HrInject(GetMultiplayerId(), B_COMM_TO_CONTROLLER, battler, cmd, len), "PS-122 bad input: the master's own command is accepted");
}

static bool8 HrAnswer(u8 battler, u8 a, u8 b, u8 c, u8 d)
{
    u8 r[4];

    r[0] = a; r[1] = b; r[2] = c; r[3] = d;
    return HrInject(1, B_COMM_TO_ENGINE, battler, r, 4);
}

static void TestHostRunBadInput(void)
{
    u32 failuresBefore = sFail;
    u8 mask, laggy;
    u8 cmd[64], m[8];
    struct ChooseMoveStruct info;
    struct MpHostRunInfo hi;

    sHrRejects = 0;
    sHrExpected = 0;
    L_CHECK(SetUpPair(TRUE, &mask, &laggy), "PS-122 bad input: session set-up");
    LinkUp(mask, "PS-122 bad input: player-data exchange");
    BattleInitGame(G_A, TRUE);
    BattleInitGame(G_B, FALSE);
    HrInitBattle(0xBAD1u, TRUE, FALSE);
    // the other player's party (gEnemyParty on the master): 0 and 1 on the field, then a fainted
    // mon, a healthy one, another healthy one; an egg in the last slot when the party has 6
    sHr.t.count[1] = 6;
    sHr.t.species[1][2] = SPECIES_MUDKIP; sHr.t.egg[1][2] = FALSE; sHr.t.maxHp[1][2] = 50; sHr.t.hp[1][2] = 0;
    sHr.t.species[1][3] = SPECIES_TORCHIC; sHr.t.egg[1][3] = FALSE; sHr.t.maxHp[1][3] = 50; sHr.t.hp[1][3] = 50;
    sHr.t.species[1][4] = SPECIES_TREECKO; sHr.t.egg[1][4] = FALSE; sHr.t.maxHp[1][4] = 50; sHr.t.hp[1][4] = 50;
    sHr.t.species[1][5] = SPECIES_WINGULL; sHr.t.egg[1][5] = TRUE; sHr.t.maxHp[1][5] = 50; sHr.t.hp[1][5] = 50;
    sHr.t.hp[1][0] = sHr.t.maxHp[1][0];
    sHr.t.hp[1][1] = sHr.t.maxHp[1][1];
    HrSetUpGame(G_A, TRUE);
    BEnter(G_A);
    gReceivedRemoteLinkPlayers = TRUE;
    {
        u32 v = 0;

        SetMonData(&gEnemyParty[2], MON_DATA_HP, &v); // fainted
    }

    // What the other player may not send at all (the ring entry).
    memset(m, 0, sizeof(m));
    m[0] = CONTROLLER_PRINTSTRING;
    HR_REFUSED(HrInject(1, B_COMM_TO_CONTROLLER, 1, m, 4), "PS-122 bad input: a controller command from the other player is refused");
    m[0] = 0; // claims to be player 0
    HR_REFUSED(HrInject(1, B_COMM_CONTROLLER_IS_DONE, 1, m, 4), "PS-122 bad input: a controller-done in the master's name is refused");
    m[0] = CONTROLLER_TWORETURNVALUES; m[1] = B_ACTION_USE_MOVE;
    HR_REFUSED(HrInject(1, B_COMM_TO_ENGINE, 0, m, 4), "PS-122 bad input: an answer for the master's battler is refused");
    HR_REFUSED(HrInject(1, B_COMM_TO_ENGINE | 0x30, 1, m, 4), "PS-122 bad input: flags in a reply's buffer-id byte are refused");
    HR_REFUSED(HrInject(1, 3, 1, m, 4), "PS-122 bad input: an unknown buffer id is refused");
    m[0] = 1; m[1] = 5; // the other player's done, for a 5th command that was never sent
    HR_REFUSED(HrInject(1, B_COMM_CONTROLLER_IS_DONE, 1, m, 4), "PS-122 bad input: an acknowledgement ahead of what was sent is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_USE_MOVE, 0, 0), "PS-122 bad input: an answer nobody asked for is refused");
    m[0] = CONTROLLER_DATATRANSFER; // a party-data answer for the master's battler is legal (the link-opponent controller)
    L_CHECK(HrInject(1, B_COMM_TO_ENGINE, 0, m, 4), "PS-122 bad input: a DATATRANSFER answer is not refused at the ring entry");

    // CHOOSEACTION to the other player's battler 1.
    memset(cmd, 0, sizeof(cmd));
    cmd[0] = CONTROLLER_CHOOSEACTION;
    HrOwnCommand(1, cmd, 4);
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 3, 0, 0), "PS-122 bad input: the wrong kind of answer is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_SAFARI_BALL, 0, 0), "PS-122 bad input: a Safari Ball in a link battle is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 0, 0), "PS-122 bad input: a move answer to the action question is refused");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_USE_MOVE, 0, 0), "PS-122 bad input: FIGHT is legal");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_USE_ITEM, 0, 0), "PS-122 bad input: BAG is legal (the engine says items can't be used)");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_SWITCH, 0, 0), "PS-122 bad input: POKEMON is legal");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_RUN, 0, 0), "PS-122 bad input: RUN (forfeit) is legal");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_CANCEL_PARTNER, 0, 0), "PS-122 bad input: cancel-partner is legal in a double battle");

    // CHOOSEMOVE: Tackle (PP 0), Growl, two empty slots.
    memset(cmd, 0, sizeof(cmd));
    memset(&info, 0, sizeof(info));
    info.moves[0] = MOVE_TACKLE; info.currentPP[0] = 0;
    info.moves[1] = MOVE_GROWL;  info.currentPP[1] = 10;
    info.species = SPECIES_PIKACHU;
    cmd[0] = CONTROLLER_CHOOSEMOVE;
    cmd[1] = TRUE;
    memcpy(&cmd[4], &info, sizeof(info));
    HrOwnCommand(1, cmd, 4 + sizeof(info));
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 2, 0), "PS-122 bad input: an empty move slot is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 4, 0), "PS-122 bad input: move slot 4 is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_USE_MOVE, 1, 0), "PS-122 bad input: a move answer without EXEC_SCRIPT is refused");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 1, 0), "PS-122 bad input: Growl is legal");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 0, 0), "PS-122 bad input: Tackle with 0 PP is legal (the engine says so and asks again)");
    L_CHECK(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_EXEC_SCRIPT, 0xFF, 0xFF), "PS-122 bad input: B (back to the action menu) is legal");

    // CHOOSEPOKEMON, a free switch: slots 0 / 1 on the field, 2 fainted, 5 an egg; the partner picked nothing.
    memset(cmd, 0, sizeof(cmd));
    cmd[0] = CONTROLLER_CHOOSEPOKEMON;
    cmd[1] = PARTY_ACTION_CHOOSE_MON;
    cmd[2] = PARTY_SIZE;
    HrOwnCommand(1, cmd, 8);
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 0, 0, 0), "PS-122 bad input: the battler's own mon is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 1, 0, 0), "PS-122 bad input: the partner's mon on the field is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 2, 0, 0), "PS-122 bad input: a fainted mon is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 5, 0, 0), "PS-122 bad input: an egg is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, 3, 0, 0), "PS-122 bad input: the wrong kind of answer to the party menu is refused");
    L_CHECK(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 3, 0, 0), "PS-122 bad input: a healthy mon on the bench is legal");
    L_CHECK(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, PARTY_SIZE, 0, 0), "PS-122 bad input: cancel is legal for a free switch");
    // a send-out after a faint, the partner already picked slot 3
    cmd[1] = PARTY_ACTION_SEND_OUT;
    cmd[2] = 3;
    HrOwnCommand(1, cmd, 8);
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, PARTY_SIZE, 0, 0), "PS-122 bad input: cancel on a send-out is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 3, 0, 0), "PS-122 bad input: the partner's pick is refused");
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 7, 0, 0), "PS-122 bad input: party slot 7 is refused");
    L_CHECK(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 4, 0, 0), "PS-122 bad input: another healthy mon is legal");
    // "can't switch" (trapped): only cancel
    cmd[1] = PARTY_ACTION_CANT_SWITCH;
    cmd[2] = PARTY_SIZE;
    HrOwnCommand(1, cmd, 8);
    HR_REFUSED(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, 4, 0, 0), "PS-122 bad input: a switch out of a trap is refused");
    L_CHECK(HrAnswer(1, CONTROLLER_CHOSENMONRETURNVALUE, PARTY_SIZE, 0, 0), "PS-122 bad input: cancel out of a trap is legal");

    // A presentation command: no answer allowed.
    memset(cmd, 0, sizeof(cmd));
    cmd[0] = CONTROLLER_HEALTHBARUPDATE;
    HrOwnCommand(1, cmd, 4);
    HR_REFUSED(HrAnswer(1, CONTROLLER_TWORETURNVALUES, B_ACTION_USE_MOVE, 0, 0), "PS-122 bad input: an answer to a health bar is refused");

    // Acknowledgements: 6 commands went to battler 1; the other player's done for 6 is fine,
    // again for 6 (a duplicate) is harmless, for 7 is ahead.
    MP_BattleHostRunSelftestInfo(&hi);
    L_CHECK(hi.behind == 6, "PS-122 bad input: six commands counted as not yet acknowledged");
    m[0] = 1; m[1] = 6;
    L_CHECK(HrInject(1, B_COMM_CONTROLLER_IS_DONE, 1, m, 4), "PS-122 bad input: the other player's done for the 6th command is accepted");
    L_CHECK(HrInject(1, B_COMM_CONTROLLER_IS_DONE, 1, m, 4), "PS-122 bad input: a duplicate done is harmless");
    MP_BattleHostRunSelftestInfo(&hi);
    L_CHECK(hi.behind == 0, "PS-122 bad input: all acknowledged");
    m[1] = 7;
    HR_REFUSED(HrInject(1, B_COMM_CONTROLLER_IS_DONE, 1, m, 4), "PS-122 bad input: a done for the 7th (never sent) is refused");

    // Lockstep (step 2 off): none of these checks; a controller command from the other player
    // goes to the controllers exactly as before PS-122 (the PS-047 filter still applies).
    MP_BattleHostRunBegin(FALSE);
    memset(m, 0, sizeof(m));
    m[0] = CONTROLLER_HEALTHBARUPDATE;
    L_CHECK(HrInject(1, B_COMM_TO_CONTROLLER, 1, m, 4), "PS-122 bad input: lockstep is unchanged (no host-run checks)");
    L_CHECK(sHrRejects == sHrExpected, "PS-122 bad input: exactly the bad messages were refused, nothing else");
    MP_LOG("selftest: link: PS-122 bad input: %u of %u bad messages refused\n", (unsigned)sHrRejects, (unsigned)sHrExpected);
    BLeave();
    BattleEndGame(G_A);
    BattleEndGame(G_B);
    LinkDown(failuresBefore);
    LeaveAll();
    MpLink_TraceSelftestEndIncident(); // the refusals above dumped the trace
    Report("PS-122 bad input from the other player (ring entry, acknowledgements, answers checked against the question)", failuresBefore);
}

static void TestHostRunDecide(void)
{
    u32 failuresBefore = sFail;
    const u32 link = BATTLE_TYPE_LINK | BATTLE_TYPE_TRAINER;
    const u16 on = MP_HOST_RUN_HEADER_BIT, off = 0, vs = 0x0FFF | 0x8000; // all balls + the Frontier Pass bit

    L_CHECK(MP_BattleHostRunDecide(on | vs, on, link, 2), "PS-122 decide: both offer, singles: on");
    L_CHECK(MP_BattleHostRunDecide(on, on, link | BATTLE_TYPE_DOUBLE, 2), "PS-122 decide: both offer, doubles: on");
    L_CHECK(!MP_BattleHostRunDecide(off | vs, on, link, 2), "PS-122 decide: we do not offer (--mp-battle-lockstep): lockstep");
    L_CHECK(!MP_BattleHostRunDecide(on, off, link, 2), "PS-122 decide: the other game does not offer: lockstep");
    L_CHECK(!MP_BattleHostRunDecide(on, on, link | BATTLE_TYPE_MULTI, 4), "PS-122 decide: a multi battle: lockstep");
    L_CHECK(!MP_BattleHostRunDecide(on, on, link, 4), "PS-122 decide: four players: lockstep");
    L_CHECK(!MP_BattleHostRunDecide(on, on, link | BATTLE_TYPE_BATTLE_TOWER, 2), "PS-122 decide: a Battle Tower link battle: lockstep");
    L_CHECK(!MP_BattleHostRunDecide(on, on, BATTLE_TYPE_TRAINER, 2), "PS-122 decide: not a link battle: off");
    L_CHECK(!MP_BattleHostRunDecide(on, on, link | BATTLE_TYPE_RECORDED_LINK, 2), "PS-122 decide: a recorded battle: off");
    L_CHECK((vs & MP_HOST_RUN_HEADER_BIT) == 0, "PS-122 decide: the header bit is none of the VS screen's or the Frontier Pass's");
    Report("PS-122 mode agreement (header bits, battle type, player count)", failuresBefore);
}

static void ScenarioHostRunBattle(void)
{
    static const bool8 sHostIsMember[] = { TRUE, FALSE };
    struct HrResult res, lock, run;
    u32 failuresBefore, soakTurns = 0, soakBattles = 0, soakChecks = 0, soakDesyncs = 0;
    u8 net, h, i;
    char name[180];

    if (MP_BattleLinkSelftestState(NULL, 0, FALSE) > BATTLE_STATE_CAP)
        return; // group 5 reported it
    TestHostRunDecide();
    TestHostRunBadInput();

    // 6c. Soak: randomized full battles, step 2 on, singles and doubles, every network, both
    // set-ups, the other machine hiccuping in half of them. State checked every turn.
    for (h = 0; h < ARRAY_COUNT(sHostIsMember); h++)
    {
        for (net = NET_CLEAN; net <= NET_LAG; net++)
        {
            for (i = 0; i < 6; i++)
            {
                u32 seed = 0x50C0u + h * 1000 + net * 100 + i;

                snprintf(name, sizeof(name), "soak: %s, %s, %s, %s, seed %u", sHostIsMember[h] ? "host member" : "host only sequences",
                         sNetNames[net], (i & 1) ? "doubles" : "singles", (i & 2) ? "a slow other machine" : "even machines", (unsigned)seed);
                RunHostRunBattle(sHostIsMember[h], TRUE, net, seed, (i & 1) != 0, (i & 2) != 0, HR_CUT_NONE, name, &res);
                soakTurns += res.turns;
                soakBattles++;
                soakChecks += sHr.checks;
                soakDesyncs += sHr.desyncs;
            }
        }
    }
    MP_LOG("selftest: link: PS-122 soak: %u battles, %u turns, %u state checks, %u mismatches\n",
           (unsigned)soakBattles, (unsigned)soakTurns, (unsigned)soakChecks, (unsigned)soakDesyncs);
    failuresBefore = sFail;
    L_CHECK(soakTurns >= 300, "PS-122 soak: at least 300 turns");
    L_CHECK(soakDesyncs == 0, "PS-122 soak: no state mismatch");
    Report("PS-122 soak (randomized full battles, per-turn state checks)", failuresBefore);

    // 6d. The same model in lockstep (the fallback): it must hold there too.
    RunHostRunBattle(TRUE, FALSE, NET_JITTER, 0x50C1u, TRUE, TRUE, HR_CUT_NONE, "lockstep fallback, host member, jitter, doubles", &res);

    // 6e. Disconnects in the middle of a turn: the survivor gets the link error.
    RunHostRunBattle(TRUE, TRUE, NET_CLEAN, 0xD15Cu, TRUE, FALSE, HR_CUT_SLAVE_LEAVES, "disconnect: the other player leaves mid-turn, host member", &res);
    RunHostRunBattle(FALSE, TRUE, NET_LAG, 0xD15Du, FALSE, TRUE, HR_CUT_MASTER_LEAVES, "disconnect: the master leaves mid-command, host only sequences", &res);

    // 6f. Measurements: the same battle (same seed: the same turns and commands) in lockstep and
    // with step 2, clean / jitter / lag, both set-ups.
    for (h = 0; h < ARRAY_COUNT(sHostIsMember); h++)
    {
        for (net = NET_CLEAN; net <= NET_LAG; net++)
        {
            const char *setUp = sHostIsMember[h] ? "host member" : "host only sequences";

            failuresBefore = sFail;
            snprintf(name, sizeof(name), "measure: %s, %s, lockstep (PS-121)", setUp, sNetNames[net]);
            RunHostRunBattle(sHostIsMember[h], FALSE, net, 0x3E45u, FALSE, FALSE, HR_CUT_NONE, name, &lock);
            snprintf(name, sizeof(name), "measure: %s, %s, the host runs the battle (PS-122)", setUp, sNetNames[net]);
            RunHostRunBattle(sHostIsMember[h], TRUE, net, 0x3E45u, FALSE, FALSE, HR_CUT_NONE, name, &run);
            L_CHECK(lock.turns == run.turns && lock.commands == run.commands, "PS-122 measure: the same battle both ways");
            if (net != NET_JITTER)
                L_CHECK(run.frames < lock.frames, "PS-122 measure: host-run battles are faster than lockstep");
            if (lock.turns != 0 && run.turns != 0 && run.frames != 0)
                MP_LOG("selftest: link: PS-122 measure [%s, %s]: %u turns, %u commands: lockstep %u frames (%u.%u per turn), "
                       "host-run %u frames (%u.%u per turn), speed-up x%u.%u, %u.%u frames per turn saved\n",
                       setUp, sNetNames[net], (unsigned)run.turns, (unsigned)run.commands,
                       (unsigned)lock.frames, (unsigned)(lock.frames / lock.turns), (unsigned)(lock.frames * 10 / lock.turns % 10),
                       (unsigned)run.frames, (unsigned)(run.frames / run.turns), (unsigned)(run.frames * 10 / run.turns % 10),
                       (unsigned)(lock.frames * 10 / run.frames / 10), (unsigned)(lock.frames * 10 / run.frames % 10),
                       (unsigned)((lock.frames - run.frames) / run.turns), (unsigned)((lock.frames - run.frames) * 10 / run.turns % 10));
            snprintf(name, sizeof(name), "PS-122 measure: %s, %s", setUp, sNetNames[net]);
            Report(name, failuresBefore);
        }
    }
    MP_BattleLinkSelftestState(sBattleNeutral, BATTLE_STATE_CAP, TRUE);
}

// No group: the cable is unplugged, exactly like single-player with the old stub.
static void ScenarioNoGroup(void)
{
    u32 failuresBefore = sFail;
    u32 i;
    bool8 everConnected = FALSE;

    InitGame(G_A, S_HOST, "SOLO", 1);
    Enter(G_A);
    gLinkType = LINKTYPE_TRADE_SETUP;
    OpenLink();
    ResetTasks();
    Leave();
    sGames[G_A].advanceIn = 5;
    for (i = 0; i < 120; i++)
    {
        TickGame(G_A);
        Enter(G_A);
        if ((gLinkStatus & (LINK_STAT_CONN_ESTABLISHED | LINK_STAT_ERRORS)) || GetLinkPlayerCount_2() != 0 || IsLinkMaster())
            everConnected = TRUE;
        Leave();
    }
    L_CHECK(!everConnected, "no group: status stays 0 (no players, never connected)");
    Enter(G_A);
    L_CHECK(!gReceivedRemoteLinkPlayers && gMain.callback2 != CB2_LinkError, "no group: nothing received, no error");
    CloseLink();
    Leave();
    Report("no group: the cable behaves as unplugged (single-player unchanged)", failuresBefore);
}

u32 MpSelftest_Link(void)
{
    u32 need;
    u8 i;

    sFail = 0;
    TestParsers();

    need = MP_LinkSelftestState(NULL, 0, FALSE);
    L_CHECK(need <= LINK_STATE_CAP, "link.c state fits the selftest buffer");
    if (need > LINK_STATE_CAP)
        return sFail;

    sSavedPtr1 = gSaveBlock1Ptr;
    sSavedPtr2 = gSaveBlock2Ptr;
    sSavedCallback2 = gMain.callback2;
    sSavedMainState = gMain.state;
    ResetTasks();
    MP_LinkSelftestState(sNeutralLink, sizeof(sNeutralLink), FALSE);
    for (i = 0; i < S_COUNT; i++)
        MpSession_ResetInstance(i);

    ScenarioNoGroup();
    ScenarioHostNotMember();
    ScenarioHostMember();
    ScenarioAgreedExit(TRUE);   // PS-051: the host is the leader (the usual play-test set-up)
    ScenarioAgreedExit(FALSE);  // PS-051: two clients, the host only sequences
    ScenarioFastCable();        // PS-052: whole blocks, row pacing, measurements
    ScenarioDirectBattle();     // PS-121: direct battle messages, order, measurements
    ScenarioHostRunBattle();    // PS-122: the host runs the battle: bad input, soak, disconnects, measurements

    // Leave the process as it was: the boot state of link.c, no sessions, PS-052 defaults.
    MP_LinkSetFastBlocks(TRUE);
    MP_LinkSetRowCatchUp(TRUE);
    MP_LinkSetDirectBattle(TRUE); // PS-121
    MpLink_SetSelftestObserver(NULL);
    MP_LinkSelftestState(sNeutralLink, sizeof(sNeutralLink), TRUE);
    gSaveBlock1Ptr = sSavedPtr1;
    gSaveBlock2Ptr = sSavedPtr2;
    gMain.callback2 = sSavedCallback2;
    gMain.state = sSavedMainState;
    ResetTasks();
    Sel(0);
    if (sFail == 0)
        MP_LOG("selftest: link: all groups OK\n");
    return sFail;
}
