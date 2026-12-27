#ifndef GUARD_PLATFORM_HOST_CONFIG_H
#define GUARD_PLATFORM_HOST_CONFIG_H

// Pokemon Spectrum multiplayer (PS-120): the [multiplayer] section of pokemon-spectrum.ini, for
// src/platform/*.c only (src/platform/sdl2_host_config.c). The game side uses
// Platform_GetHostOptions / Platform_SaveHostOptions (include/platform.h).

#include <stdio.h>

// From the ini reader (sdl2_input.c) for each "key = value" line of the [multiplayer] section.
// Unknown keys and bad values are reported on the console and ignored (the default stays).
void Platform_HostConfigSetValue(const char *key, const char *value, const char *path, const char *where);
// Writes "[multiplayer]" and the current values to `f` (the default file, and the rewrite).
void Platform_HostConfigWriteSection(FILE *f);

#endif // GUARD_PLATFORM_HOST_CONFIG_H
