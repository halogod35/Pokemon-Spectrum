// --mp-selftest, PS-120 group: hosting options and the fade of a player who is away.
//
//   - MP_ParseHostPort / MP_ParseHostAddress (the PC config file is untrusted: targeted cases and a
//     random fuzz), MP_StepHostPort and MP_TypeHostPortDigit (the Host Game screen's port entry).
//   - MpAvatar_FadeMode: semi-transparent with the field's blend registers, a blink without them,
//     nothing when the player is not away.
//   - In process: MP_HostOn on 127.0.0.1 (one adapter) and a client joining it; MP_HostOn on an
//     address that is not this PC's (BIND_FAILED) or not an address (BAD_ADDRESS); "0.0.0.0" = all.
//   - MP_IsRemotePlayerAway follows connectionLost / our own reconnect (the reconnect group runs
//     the dropouts; mp_selftest_reconnect.c checks it there).

#include <string.h>
#include "global.h"
#include "mp/mp.h"
#include "mp/mp_avatar.h"
#include "mp/mp_internal.h"
#include "mp/mp_selftest.h"
#include "mp/mp_session_internal.h"
#include "mp/mp_transport.h"

static u32 sFail;

#define H_CHECK(cond, what)                                                         \
    do                                                                              \
    {                                                                               \
        if (!(cond))                                                                \
        {                                                                           \
            MP_LOG("selftest: FAIL: host options: %s (%s:%d)\n", what, __FILE__, __LINE__); \
            sFail++;                                                                \
        }                                                                           \
    } while (0)

#define H_HOST              0
#define H_CLIENT            1
#define HOST_PORT_FIRST     27640
#define HOST_PORT_LAST      27649
#define HOST_FUZZ_ROUNDS    50000

static void Report(const char *what, u32 failuresBefore)
{
    if (sFail == failuresBefore)
        MP_LOG("selftest: host options: %s OK\n", what);
}

static u32 sRandState = 0x120C0DE5u;

static u32 Rand(void)
{
    sRandState = sRandState * 1103515245u + 12345u;
    return sRandState >> 8;
}

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

static bool8 PortIs(const char *text, u16 expected)
{
    u16 port = 1;

    return MP_ParseHostPort(text, &port) && port == expected;
}

static bool8 PortRefused(const char *text)
{
    u16 port = 4242;

    return !MP_ParseHostPort(text, &port) && port == 4242;
}

static bool8 AddressIs(const char *text, const char *expected)
{
    char out[MP_HOST_ADDRESS_SIZE];

    memset(out, 'X', sizeof(out));
    return MP_ParseHostAddress(text, out, sizeof(out)) && strcmp(out, expected) == 0;
}

static bool8 AddressRefused(const char *text)
{
    char out[MP_HOST_ADDRESS_SIZE];

    memset(out, 'X', sizeof(out));
    return !MP_ParseHostAddress(text, out, sizeof(out)) && out[0] == '\0';
}

static void TestParsers(void)
{
    u32 failuresBefore = sFail;
    char longText[300];
    char small[8];
    u32 i;

    H_CHECK(PortIs("27500", 27500) && PortIs(" 1024 ", 1024) && PortIs("65535\r\n", 65535) && PortIs("\t30000", 30000), "valid ports");
    H_CHECK(PortIs("01024", 1024), "a leading zero within 5 digits");
    H_CHECK(PortRefused("1023") && PortRefused("0") && PortRefused("65536") && PortRefused("99999"), "ports out of range");
    H_CHECK(PortRefused("") && PortRefused("   ") && PortRefused("27 500") && PortRefused("+2750") && PortRefused("-1")
         && PortRefused("27500x") && PortRefused("0x6B6C") && PortRefused("123456") && PortRefused("000027500"), "not ports");
    H_CHECK(!MP_ParseHostPort(NULL, NULL) && PortRefused(NULL), "NULL port text");

    H_CHECK(AddressIs("All", "") && AddressIs("ALL", "") && AddressIs(" all ", "") && AddressIs("", "") && AddressIs("0.0.0.0", ""), "all adapters");
    H_CHECK(AddressIs("192.168.1.20", "192.168.1.20") && AddressIs(" 10.0.0.5\r\n", "10.0.0.5") && AddressIs("255.255.255.255", "255.255.255.255"), "addresses");
    H_CHECK(AddressRefused("256.1.1.1") && AddressRefused("1.2.3") && AddressRefused("1.2.3.4.5") && AddressRefused("localhost")
         && AddressRefused("1.2.3.4 5") && AddressRefused("1..2.3") && AddressRefused("Alll") && AddressRefused("-1.2.3.4"), "not addresses");
    H_CHECK(AddressRefused(NULL) && !MP_ParseHostAddress("1.2.3.4", NULL, 16), "NULL address text / buffer");
    memset(small, 'X', sizeof(small));
    H_CHECK(!MP_ParseHostAddress("192.168.100.200", small, sizeof(small)) && small[0] == '\0', "an address that does not fit the buffer");
    memset(longText, '1', sizeof(longText) - 1);
    longText[sizeof(longText) - 1] = '\0';
    H_CHECK(AddressRefused(longText) && PortRefused(longText), "300 digits");

    // Fuzz: random strings from the characters that matter never crash, and whatever passes is valid.
    for (i = 0; i < HOST_FUZZ_ROUNDS; i++)
    {
        static const char sChars[] = "0123456789.. aAlL\t-+x";
        char text[24];
        char out[MP_HOST_ADDRESS_SIZE];
        u32 len = Rand() % (sizeof(text) - 1), j;
        u16 port = 0;

        for (j = 0; j < len; j++)
            text[j] = sChars[Rand() % (sizeof(sChars) - 1)];
        text[len] = '\0';
        if (MP_ParseHostPort(text, &port) && (port < MP_HOST_PORT_MIN || port > MP_HOST_PORT_MAX))
        {
            H_CHECK(FALSE, "fuzz: a port out of range passed");
            break;
        }
        memset(out, 'X', sizeof(out));
        if (MP_ParseHostAddress(text, out, sizeof(out)))
        {
            if (memchr(out, '\0', sizeof(out)) == NULL || (out[0] != '\0' && !MpTransport_IsValidIPv4(out)))
            {
                H_CHECK(FALSE, "fuzz: an invalid address passed");
                break;
            }
        }
        else if (out[0] != '\0')
        {
            H_CHECK(FALSE, "fuzz: a refused address left text behind");
            break;
        }
    }
    Report("config values: ports and addresses (targeted, 50000 random)", failuresBefore);
}

static void TestPortEntry(void)
{
    u32 failuresBefore = sFail;
    u32 value = 1234;
    u8 digits = 0;
    const char *c;

    H_CHECK(MP_StepHostPort(27500, 1) == 27501 && MP_StepHostPort(27500, -100) == 27400, "step");
    H_CHECK(MP_StepHostPort(65535, 1) == 65535 && MP_StepHostPort(65500, 100) == 65535, "step clamps at the top");
    H_CHECK(MP_StepHostPort(1024, -1) == 1024 && MP_StepHostPort(0, 0) == 1024 && MP_StepHostPort(27500, -100000) == 1024, "step clamps at the bottom");

    for (c = "27500"; *c != '\0'; c++)
        H_CHECK(MP_TypeHostPortDigit(&value, &digits, *c), "typing 27500");
    H_CHECK(value == 27500 && digits == 5, "typed 27500 (the old value is replaced)");
    H_CHECK(!MP_TypeHostPortDigit(&value, &digits, '1') && value == 27500, "a 6th digit is refused");
    digits = 0;
    for (c = "7000"; *c != '\0'; c++)
        MP_TypeHostPortDigit(&value, &digits, *c);
    H_CHECK(value == 7000 && !MP_TypeHostPortDigit(&value, &digits, '0') && value == 7000, "70000 is refused (above 65535)");
    H_CHECK(!MP_TypeHostPortDigit(&value, &digits, 'a') && !MP_TypeHostPortDigit(&value, &digits, '.') && value == 7000, "non-digits are refused");
    H_CHECK(MP_TypeHostPortDigit(&value, &digits, '5') == FALSE || value <= MP_HOST_PORT_MAX, "never above the maximum");
    H_CHECK(!MP_TypeHostPortDigit(NULL, &digits, '1') && !MP_TypeHostPortDigit(&value, NULL, '1'), "NULL");
    Report("port entry (step, clamp, typing)", failuresBefore);
}

static void TestFadeMode(void)
{
    u32 failuresBefore = sFail;
    const u16 fieldBldcnt = BLDCNT_TGT2_BG1 | BLDCNT_TGT2_BG2 | BLDCNT_TGT2_BG3 | BLDCNT_TGT2_OBJ | BLDCNT_EFFECT_BLEND;
    const u16 fieldAlpha = BLDALPHA_BLEND(13, 7);
    u32 frame, shown = 0, hidden = 0;

    H_CHECK(MpAvatar_FadeMode(FALSE, fieldBldcnt, fieldAlpha, 0) == MP_AVATAR_FADE_NONE, "not away: normal");
    H_CHECK(MpAvatar_FadeMode(FALSE, 0, 0, 7) == MP_AVATAR_FADE_NONE, "not away, no blending: normal");
    H_CHECK(MpAvatar_FadeMode(TRUE, fieldBldcnt, fieldAlpha, 0) == MP_AVATAR_FADE_BLEND, "away in the field: semi-transparent");
    H_CHECK(MpAvatar_FadeMode(TRUE, BLDCNT_TGT2_BG1 | BLDCNT_TGT2_BG2 | BLDCNT_TGT2_BG3, BLDALPHA_BLEND(8, 8), 99) == MP_AVATAR_FADE_BLEND, "away, other blend values (fog)");
    H_CHECK(MpAvatar_FadeMode(TRUE, BLDCNT_TGT2_BG1 | BLDCNT_TGT2_BG2, fieldAlpha, 0) == MP_AVATAR_FADE_BLINK_SHOWN, "a BG not a 2nd target: blink");
    H_CHECK(MpAvatar_FadeMode(TRUE, fieldBldcnt, BLDALPHA_BLEND(16, 0), 0) != MP_AVATAR_FADE_BLEND, "opaque blend values: blink");
    H_CHECK(MpAvatar_FadeMode(TRUE, fieldBldcnt, BLDALPHA_BLEND(12, 0), 0) != MP_AVATAR_FADE_BLEND, "EVB 0: blink");
    for (frame = 0; frame < MP_AVATAR_BLINK_PERIOD * 4; frame++)
    {
        u8 mode = MpAvatar_FadeMode(TRUE, 0, 0, frame);

        if (mode == MP_AVATAR_FADE_BLINK_SHOWN)
            shown++;
        else if (mode == MP_AVATAR_FADE_BLINK_HIDDEN)
            hidden++;
    }
    H_CHECK(shown == MP_AVATAR_BLINK_SHOWN_FRAMES * 4 && hidden == (MP_AVATAR_BLINK_PERIOD - MP_AVATAR_BLINK_SHOWN_FRAMES) * 4,
            "blink: shown / hidden share of every period");
    H_CHECK(MpAvatar_FadeMode(TRUE, 0, 0, 0) == MP_AVATAR_FADE_BLINK_SHOWN
         && MpAvatar_FadeMode(TRUE, 0, 0, MP_AVATAR_BLINK_SHOWN_FRAMES) == MP_AVATAR_FADE_BLINK_HIDDEN, "blink starts shown");
    Report("fade of a player who is away (blend or blink)", failuresBefore);
}

// ---------------------------------------------------------------------------
// In process: hosting on one adapter
// ---------------------------------------------------------------------------

static void Sel(u8 instance)
{
    MpSession_SelectInstance(instance);
}

static void PumpOnce(void)
{
    struct MpEvent ev;
    u8 i;

    for (i = H_HOST; i <= H_CLIENT; i++)
    {
        Sel(i);
        MP_Update();
        while (MP_PollEvent(&ev))
            ;
    }
}

static bool8 ClientInSession(void)
{
    Sel(H_CLIENT);
    return MP_GetState() == MP_STATE_IN_SESSION;
}

static bool8 ClientDone(void)
{
    Sel(H_CLIENT);
    return MP_GetState() != MP_STATE_CONNECTING;
}

static bool8 PumpUntil(bool8 (*cond)(void), u32 timeoutMs)
{
    u32 start = MpTransport_GetTimeMs();

    while (!cond() && (u32)(MpTransport_GetTimeMs() - start) < timeoutMs)
        PumpOnce();
    return cond();
}

static void CloseBoth(void)
{
    u32 start = MpTransport_GetTimeMs();
    u8 i;

    for (i = H_HOST; i <= H_CLIENT; i++)
    {
        Sel(i);
        MP_Leave();
    }
    while ((u32)(MpTransport_GetTimeMs() - start) < 1500)
    {
        bool8 open = FALSE;

        PumpOnce();
        for (i = H_HOST; i <= H_CLIENT; i++)
        {
            Sel(i);
            open = open || MpTransport_IsOpen();
        }
        if (!open)
            break;
    }
    for (i = H_HOST; i <= H_CLIENT; i++)
    {
        Sel(i);
        MpTransport_Close();
        MpSession_ResetInstance(i);
    }
}

// Hosts with `bindIp` on the first free port of HOST_PORT_FIRST..LAST; 0 if none could be opened.
static u16 HostOnFreePort(const char *bindIp)
{
    u16 port;

    Sel(H_HOST);
    for (port = HOST_PORT_FIRST; port <= HOST_PORT_LAST; port++)
    {
        if (MP_HostOn(port, bindIp))
            return port;
    }
    return 0;
}

static void TestHostOnAdapter(void)
{
    u32 failuresBefore = sFail;
    const struct MpPlayer *p;
    u16 port;

    Sel(H_HOST);
    MpSession_ResetInstance(H_HOST);
    Sel(H_CLIENT);
    MpSession_ResetInstance(H_CLIENT);

    // Not an address: refused before any socket is opened.
    Sel(H_HOST);
    H_CHECK(!MP_HostOn(HOST_PORT_FIRST, "1.2.3") && MP_GetState() == MP_STATE_ERROR
         && MP_GetErrorReason() == MP_REASON_BAD_ADDRESS && !MpTransport_IsOpen(), "MP_HostOn(\"1.2.3\"): BAD_ADDRESS");
    MP_Leave();
    H_CHECK(!MP_HostOn(HOST_PORT_FIRST, "All") && MP_GetErrorReason() == MP_REASON_BAD_ADDRESS, "MP_HostOn takes addresses only (\"All\" is the config's word)");
    MP_Leave();
    // An address that is not this PC's (TEST-NET-3, RFC 5737): the bind fails.
    H_CHECK(!MP_HostOn(HOST_PORT_FIRST, "203.0.113.7") && MP_GetState() == MP_STATE_ERROR
         && MP_GetErrorReason() == MP_REASON_BIND_FAILED && !MpTransport_IsOpen(), "MP_HostOn(203.0.113.7): BIND_FAILED");
    MP_Leave();

    // One adapter: 127.0.0.1. A client reaches it there.
    MP_SetNameOverride("Host");
    port = HostOnFreePort("127.0.0.1");
    H_CHECK(port != 0, "MP_HostOn(127.0.0.1) on a port in 27640..27649");
    if (port != 0)
    {
        Sel(H_HOST);
        H_CHECK(MP_IsHost() && MP_GetPort() == port, "hosting on 127.0.0.1 only");
        Sel(H_CLIENT);
        MP_SetNameOverride("Cli");
        H_CHECK(MP_Join("127.0.0.1", port), "client joins 127.0.0.1");
        H_CHECK(PumpUntil(ClientInSession, 5000), "client in session with the 127.0.0.1 host");
        Sel(H_CLIENT);
        p = MP_GetPlayer(MP_HOST_SLOT);
        H_CHECK(MP_GetPlayerCount() == 2 && p != NULL, "client sees the host");
        H_CHECK(!MP_IsRemotePlayerAway(MP_HOST_SLOT) && !MP_IsRemotePlayerAway(MP_GetLocalSlot())
             && !MP_IsRemotePlayerAway(3) && !MP_IsRemotePlayerAway(0xFF), "nobody is away in a healthy session (and not us, an empty slot, a bad slot)");
        Sel(H_HOST);
        H_CHECK(!MP_IsRemotePlayerAway(1) && !MP_IsReconnecting(), "host: the client is not away");
    }
    CloseBoth();

    // All adapters, spelled "0.0.0.0": the old behaviour; the client reaches it on loopback too.
    port = HostOnFreePort("0.0.0.0");
    H_CHECK(port != 0, "MP_HostOn(0.0.0.0) = all adapters");
    if (port != 0)
    {
        Sel(H_CLIENT);
        H_CHECK(MP_Join("127.0.0.1", port) && PumpUntil(ClientInSession, 5000), "client joins the all-adapters host");
    }
    CloseBoth();

    // A client joining a port nobody hosts on: nothing answers (no crash, no session).
    port = HostOnFreePort("127.0.0.1");
    if (port != 0)
    {
        u16 other = (port == HOST_PORT_LAST) ? HOST_PORT_FIRST : (u16)(port + 1);

        Sel(H_CLIENT);
        MpNetTiming_Set(10);
        H_CHECK(MP_Join("127.0.0.1", other), "join a port nobody hosts on");
        PumpUntil(ClientDone, 6000);
        Sel(H_CLIENT);
        H_CHECK(MP_GetState() != MP_STATE_IN_SESSION, "no session on the wrong port");
        MpNetTiming_Set(1);
    }
    CloseBoth();
    Sel(0);
    Report("MP_HostOn: one adapter (127.0.0.1), all adapters, not this PC's, not an address", failuresBefore);
}

u32 MpSelftest_HostOptions(void)
{
    sFail = 0;
    TestParsers();
    TestPortEntry();
    TestFadeMode();
    TestHostOnAdapter();
    MpNetTiming_Set(1);
    Sel(0);
    return sFail;
}
