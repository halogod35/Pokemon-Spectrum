#ifndef GUARD_PLATFORM_LOG_H
#define GUARD_PLATFORM_LOG_H

// PS-119: the game's log file (src/platform/sdl2_log.c). Main thread only.
//
// Everything the game prints to stdout / stderr goes to "<save name>.log" next to the save file
// (pokemon-spectrum.log by default; "--save foo.sav" logs to foo.log, so two instances on one
// machine keep separate logs). Each start moves the previous logs to .log.1 and .log.2; a soft
// reset (PS-060) appends to the running log instead. The log is unbuffered, so it survives a crash.
//
// Windows: the exe is a GUI program (no console window). stdout and stderr are the log file.
//          --console also opens a console window (for debugging) that shows the same output:
//          Platform_LogPump() copies new log text onto it (no thread).
// Linux:   stdout and stderr still print to the terminal, and every line also goes to the log.

// The environment variable a soft reset sets for the restarted process (PS-060, sdl2.c).
#define PLATFORM_SOFT_RESET_ENV "POKEMON_SPECTRUM_SOFT_RESET"

// First thing in main(), before anything prints. Reads only --save <path> and --console from the
// command line (ParsePlatformArgs checks them properly afterwards).
void Platform_LogOpen(int argc, char **argv);

// --console on Windows: copies the text added to the log since the last call onto the console
// window. Called once per main loop iteration, by Platform_ShowError(), by the crash reporter, and
// at exit. Does nothing on Linux and without --console.
void Platform_LogPump(void);

// The log file's full path ("" if it could not be opened).
const char *Platform_LogPath(void);

// TRUE when nobody sees stdout / stderr: Windows without --console, or Linux when stderr is not a
// terminal (started from a file manager). Errors are then also shown in a message box.
int Platform_LogIsHidden(void);

// Prints an error the player must see (printf format, no trailing newline needed) to stderr and,
// when the output is hidden, also shows it in a message box that names the log file.
void Platform_ShowError(const char *format, ...) __attribute__((format(printf, 1, 2)));

// Shows `text` in an information message box (no log line). Used for --help on Windows.
void Platform_ShowInfo(const char *text);

#endif // GUARD_PLATFORM_LOG_H
