// Pokemon Spectrum multiplayer (PS-120): the Host Game options in pokemon-spectrum.ini.
//
//   [multiplayer]
//   HostPort    = 27500     ; UDP port to host on, 1024-65535
//   HostAddress = All       ; All = every network adapter, or one of this PC's IPv4 addresses
//
// The file is read once at startup by sdl2_input.c, which hands every line of this section to
// Platform_HostConfigSetValue. Values are untrusted (hand-edited): they go through the MP
// parsers (mp_host_options.c), and a bad one keeps the default with a console warning.
// Platform_SaveHostOptions rewrites only this section: every other line is copied unchanged,
// and the file is replaced atomically (Platform_WriteFileAtomic), so a crash never leaves
// half a file. Main thread only.

#include <stdio.h>
#include <string.h>

#ifdef PLATFORM_SDL2
#include <SDL2/SDL.h> // before global.h, whose macros clash with the C library headers
#endif

#include "global.h"
#include "platform.h"
#include "mp/mp.h"

#ifdef PLATFORM_SDL2
#include "platform/host_config.h"

#define HOST_CONFIG_NAME        "pokemon-spectrum.ini"
#define HOST_CONFIG_MAX_SIZE    (32 * 1024)     // the controls file is ~2 KB; never rewrite a bigger one
#define HOST_CONFIG_SECTION     "[multiplayer]"
#endif

static u16 sHostPort = MP_DEFAULT_PORT;
static char sHostAddress[MP_HOST_ADDRESS_SIZE] = ""; // "" = all adapters

void Platform_GetHostOptions(u16 *port, char *address, u32 addressSize)
{
    if (port != NULL)
        *port = sHostPort;
    if (address != NULL && addressSize != 0)
    {
        u32 len = (u32)strlen(sHostAddress);

        if (len >= addressSize)
            len = 0; // does not fit: all adapters
        memcpy(address, sHostAddress, len);
        address[len] = '\0';
    }
}

// Validated copy into the statics. FALSE (nothing changes) if a value is bad.
static bool8 SetHostOptions(u16 port, const char *address)
{
    char text[8];
    char parsedAddress[MP_HOST_ADDRESS_SIZE];
    u16 parsedPort;

    snprintf(text, sizeof(text), "%u", (unsigned)port);
    if (!MP_ParseHostPort(text, &parsedPort))
        return FALSE;
    if (!MP_ParseHostAddress(address != NULL ? address : "", parsedAddress, sizeof(parsedAddress)))
        return FALSE;
    sHostPort = parsedPort;
    memcpy(sHostAddress, parsedAddress, sizeof(sHostAddress));
    return TRUE;
}

#ifdef PLATFORM_SDL2

void Platform_HostConfigSetValue(const char *key, const char *value, const char *path, const char *where)
{
    if (SDL_strcasecmp(key, "HostPort") == 0)
    {
        u16 port;

        if (MP_ParseHostPort(value, &port))
            sHostPort = port;
        else
            printf("[mp] %s %s: HostPort must be a number from %u to %u (using %u)\n", path, where,
                   (unsigned)MP_HOST_PORT_MIN, (unsigned)MP_HOST_PORT_MAX, (unsigned)sHostPort);
    }
    else if (SDL_strcasecmp(key, "HostAddress") == 0)
    {
        char address[MP_HOST_ADDRESS_SIZE];

        if (MP_ParseHostAddress(value, address, sizeof(address)))
            memcpy(sHostAddress, address, sizeof(sHostAddress));
        else
            printf("[mp] %s %s: HostAddress must be All or an IPv4 address like 192.168.1.20 (using %s)\n", path, where,
                   sHostAddress[0] != '\0' ? sHostAddress : "All");
    }
    else
    {
        printf("[mp] %s %s: unknown multiplayer setting \"%s\" (ignored)\n", path, where, key);
    }
}

// "[multiplayer]" and the current values, each line ending in '\n'. Returns the length (0 if
// it does not fit).
static u32 FormatSection(char *out, u32 outSize)
{
    int len = snprintf(out, outSize,
        HOST_CONFIG_SECTION "\n"
        "; Host Game options, saved by the game when you host. HostPort: the UDP port, 1024-65535.\n"
        "; HostAddress: All (every network adapter) or one of this PC's IPv4 addresses.\n"
        "%-11s = %u\n"
        "%-11s = %s\n",
        "HostPort", (unsigned)sHostPort,
        "HostAddress", sHostAddress[0] != '\0' ? sHostAddress : "All");

    if (len <= 0 || (u32)len >= outSize)
        return 0;
    return (u32)len;
}

void Platform_HostConfigWriteSection(FILE *f)
{
    char section[512];

    if (FormatSection(section, sizeof(section)) != 0)
    {
        fputc('\n', f);
        fputs(section, f);
    }
}

static bool8 GetConfigPath(char *out, u32 outSize)
{
    char *base = SDL_GetBasePath();
    int len = snprintf(out, outSize, "%s%s", base != NULL ? base : "", HOST_CONFIG_NAME);

    SDL_free(base);
    return len > 0 && (u32)len < outSize;
}

// Is `line` (one line, no line break, leading spaces allowed) a section header?
static bool8 IsSectionHeader(const char *line, u32 len, bool8 *isMultiplayer)
{
    u32 i = 0;

    while (i < len && (line[i] == ' ' || line[i] == '\t'))
        i++;
    if (i >= len || line[i] != '[')
        return FALSE;
    *isMultiplayer = (len - i >= sizeof(HOST_CONFIG_SECTION) - 1
                   && SDL_strncasecmp(line + i, HOST_CONFIG_SECTION, sizeof(HOST_CONFIG_SECTION) - 1) == 0);
    return TRUE;
}

bool8 Platform_SaveHostOptions(u16 port, const char *address)
{
    static char sOld[HOST_CONFIG_MAX_SIZE + 1];
    static char sNew[HOST_CONFIG_MAX_SIZE + 1024];
    char path[PLATFORM_ARG_PATH_SIZE];
    char section[512];
    s32 oldSize;
    u32 pos = 0, used = 0, sectionLen;
    bool8 skipping = FALSE;

    if (!SetHostOptions(port, address))
        return FALSE;
    if (!GetConfigPath(path, sizeof(path)))
        return FALSE;
    oldSize = Platform_ReadSmallFile(path, sOld, HOST_CONFIG_MAX_SIZE);
    if (oldSize > HOST_CONFIG_MAX_SIZE)
    {
        printf("[mp] %s is larger than %u bytes; the host options were not saved\n", path, (unsigned)HOST_CONFIG_MAX_SIZE);
        return FALSE;
    }
    if (oldSize < 0)
        oldSize = 0; // no file yet: only our section

    // Copy every line except the [multiplayer] section (header up to the next section).
    while (pos < (u32)oldSize)
    {
        u32 start = pos, len;
        bool8 isMultiplayer = FALSE;

        while (pos < (u32)oldSize && sOld[pos] != '\n')
            pos++;
        len = pos - start;
        if (pos < (u32)oldSize)
            pos++; // the '\n'
        if (IsSectionHeader(&sOld[start], len, &isMultiplayer))
            skipping = isMultiplayer;
        if (skipping)
            continue;
        if (used + (pos - start) + 1 > sizeof(sNew))
            return FALSE;
        memcpy(&sNew[used], &sOld[start], pos - start);
        used += pos - start;
    }
    // Drop trailing blank lines, then one blank line and the fresh section.
    while (used > 0 && (sNew[used - 1] == '\n' || sNew[used - 1] == '\r' || sNew[used - 1] == ' '))
        used--;
    if (used > 0)
    {
        sNew[used++] = '\n';
        sNew[used++] = '\n';
    }
    sectionLen = FormatSection(section, sizeof(section));
    if (sectionLen == 0 || used + sectionLen > sizeof(sNew))
        return FALSE;
    memcpy(&sNew[used], section, sectionLen);
    used += sectionLen;

    if (!Platform_WriteFileAtomic(path, sNew, used))
    {
        printf("[mp] could not write %s; the host options are kept for this run only\n", path);
        return FALSE;
    }
    printf("[mp] host options saved to %s (port %u, %s)\n", path, (unsigned)sHostPort,
           sHostAddress[0] != '\0' ? sHostAddress : "all adapters");
    return TRUE;
}

#else // !PLATFORM_SDL2: other PC platforms keep the options for the run only.

bool8 Platform_SaveHostOptions(u16 port, const char *address)
{
    SetHostOptions(port, address);
    return FALSE;
}

#endif // PLATFORM_SDL2
