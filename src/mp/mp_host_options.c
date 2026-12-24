// Pokemon Spectrum multiplayer (PS-120): hosting options, the pure part. The Host Game screen
// (mp_menu_host.c) and the PC config reader (sdl2_host_config.c, pokemon-spectrum.ini
// [multiplayer]) use these, so a hand-edited or damaged config file can never give a port
// outside MP_HOST_PORT_MIN..MAX or an address that is not a strict dotted quad. No game state
// is read here; --mp-selftest tests it directly (mp_selftest_host.c).

#include <string.h>
#include "global.h"
#include "mp/mp.h"
#include "mp/mp_transport.h"

static const char *MpSkipSpaces(const char *c)
{
    while (*c == ' ' || *c == '\t')
        c++;
    return c;
}

// Length of `text` without trailing spaces / tabs / line breaks.
static u32 MpTrimmedLength(const char *text)
{
    u32 len = (u32)strlen(text);

    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\t' || text[len - 1] == '\r' || text[len - 1] == '\n'))
        len--;
    return len;
}

bool8 MP_ParseHostPort(const char *text, u16 *out)
{
    u32 value = 0;
    u32 len, i;

    if (text == NULL || out == NULL)
        return FALSE;
    text = MpSkipSpaces(text);
    len = MpTrimmedLength(text);
    if (len == 0 || len > 5)
        return FALSE;
    for (i = 0; i < len; i++)
    {
        if (text[i] < '0' || text[i] > '9')
            return FALSE;
        value = value * 10 + (u32)(text[i] - '0');
    }
    if (value < MP_HOST_PORT_MIN || value > MP_HOST_PORT_MAX)
        return FALSE;
    *out = (u16)value;
    return TRUE;
}

static bool8 MpIsAllText(const char *text, u32 len)
{
    static const char sAll[] = "all";
    u32 i;

    if (len != sizeof(sAll) - 1)
        return FALSE;
    for (i = 0; i < len; i++)
    {
        char c = text[i];

        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != sAll[i])
            return FALSE;
    }
    return TRUE;
}

bool8 MP_ParseHostAddress(const char *text, char *out, u32 outSize)
{
    char tmp[MP_HOST_ADDRESS_SIZE];
    u32 len;

    if (out == NULL || outSize == 0)
        return FALSE;
    out[0] = '\0';
    if (text == NULL)
        return FALSE;
    text = MpSkipSpaces(text);
    len = MpTrimmedLength(text);
    if (len == 0 || MpIsAllText(text, len))
        return TRUE;
    if (len >= sizeof(tmp))
        return FALSE;
    memcpy(tmp, text, len);
    tmp[len] = '\0';
    if (!MpTransport_IsValidIPv4(tmp))
        return FALSE;
    if (strcmp(tmp, "0.0.0.0") == 0)
        return TRUE;
    if (len + 1 > outSize)
        return FALSE;
    memcpy(out, tmp, len + 1);
    return TRUE;
}

u16 MP_StepHostPort(u16 port, s32 delta)
{
    s32 value = (s32)port + delta;

    if (value < MP_HOST_PORT_MIN)
        value = MP_HOST_PORT_MIN;
    if (value > MP_HOST_PORT_MAX)
        value = MP_HOST_PORT_MAX;
    return (u16)value;
}

bool8 MP_TypeHostPortDigit(u32 *value, u8 *digits, char c)
{
    u32 next;

    if (value == NULL || digits == NULL || c < '0' || c > '9')
        return FALSE;
    if (*digits == 0)
        *value = 0;
    if (*digits >= 5)
        return FALSE;
    next = *value * 10 + (u32)(c - '0');
    if (next > MP_HOST_PORT_MAX)
        return FALSE;
    *value = next;
    (*digits)++;
    return TRUE;
}
