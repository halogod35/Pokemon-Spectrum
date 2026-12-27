// PS-119: the game's log file. See include/platform/log.h.
//
// Windows: the exe is linked as a GUI program (-mwindows, Makefile), so Windows opens no console
// window. Platform_LogOpen() reopens stdout and stderr on the log file (unbuffered), so every
// printf / fprintf(stderr) in the game, the multiplayer code, and the crash reporter lands there.
// --console also opens a console window (clicking into it still pauses the game, Windows QuickEdit)
// and shows the same output there. msvcrt has no custom streams and a tee thread is not wanted, so
// the log stays the only target of stdout / stderr and Platform_LogPump() copies what was added to
// the log onto the console: once per main loop iteration, before an error box, from the crash
// reporter, and at exit. The log is therefore complete even when the console lags by a frame.
//
// Linux: stdout and stderr are replaced by glibc cookie streams (fopencookie) that write each
// piece of output both to the original file descriptor (the terminal, or whatever the caller
// redirected it to) and to the log file. No thread is involved: the copy happens inside the
// printf call, on the calling thread.

#ifdef PLATFORM_SDL2
#ifndef _WIN32
#define _GNU_SOURCE // fopencookie
#endif

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <SDL2/SDL.h>

#include "global.h"
#include "platform.h"
#include "platform/log.h"

#define LOG_PATH_SIZE   1100    // a full path; the save path is at most PLATFORM_ARG_PATH_SIZE
#define LOG_KEEP        2       // previous runs kept as .log.1 and .log.2
#define LOG_TITLE       "Pok\xC3\xA9" "mon Spectrum" // UTF-8, for the message boxes

static char sLogPath[LOG_PATH_SIZE];     // full path of the open log, "" if none
static int sLogHidden;                   // Platform_LogIsHidden()
#ifndef _WIN32
static FILE *sLogFile;                   // the log, written by the tee streams below
#else
static HANDLE sConsoleOut = INVALID_HANDLE_VALUE; // --console: the console window (CONOUT$)
static HANDLE sLogReader = INVALID_HANDLE_VALUE;  // --console: reads what was added to the log
#endif

// "<save without .sav>.log". Returns 0 if it does not fit.
static int MakeLogPath(char *out, size_t size, const char *savePath)
{
    size_t len = strlen(savePath);
    int written;

    if (len >= 4 && SDL_strcasecmp(savePath + len - 4, ".sav") == 0)
        len -= 4;
    written = snprintf(out, size, "%.*s.log", (int)len, savePath);
    return written > 0 && (size_t)written < size;
}

// pokemon-spectrum.log -> .log.1 -> .log.2; the oldest is deleted.
static void RotateLogs(const char *path)
{
    char from[LOG_PATH_SIZE + 4];
    char to[LOG_PATH_SIZE + 4];
    int i;

    snprintf(to, sizeof(to), "%s.%d", path, LOG_KEEP);
    remove(to);
    for (i = LOG_KEEP - 1; i >= 0; i--)
    {
        if (i == 0)
            snprintf(from, sizeof(from), "%s", path);
        else
            snprintf(from, sizeof(from), "%s.%d", path, i);
        snprintf(to, sizeof(to), "%s.%d", path, i + 1);
        rename(from, to); // Windows: fails if `to` exists, but it was just moved or deleted
    }
}

static void StoreFullPath(const char *path)
{
#ifdef _WIN32
    if (_fullpath(sLogPath, path, sizeof(sLogPath)) == NULL)
        snprintf(sLogPath, sizeof(sLogPath), "%s", path);
#else
    char full[PATH_MAX];

    if (realpath(path, full) != NULL)
        snprintf(sLogPath, sizeof(sLogPath), "%s", full);
    else
        snprintf(sLogPath, sizeof(sLogPath), "%s", path);
#endif
}

// SDL's own messages (SDL_Log) go to stderr, and so into the log, on every system.
static void LogSdlOutput(void *userdata, int category, SDL_LogPriority priority, const char *message)
{
    (void)userdata;
    (void)category;
    (void)priority;
    fprintf(stderr, "[SDL] %s\n", message);
}

#ifndef _WIN32
// One tee stream per original descriptor (1 = stdout, 2 = stderr).
static ssize_t TeeWrite(void *cookie, const char *buf, size_t size)
{
    int fd = (int)(intptr_t)cookie;
    size_t done = 0;

    while (done < size)
    {
        ssize_t n = write(fd, buf + done, size - done);

        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break; // terminal gone or descriptor closed: the log still gets the text
        done += (size_t)n;
    }
    if (sLogFile != NULL)
        fwrite(buf, 1, size, sLogFile); // unbuffered
    return (ssize_t)size;
}

static FILE *OpenTee(int fd)
{
    cookie_io_functions_t funcs;

    memset(&funcs, 0, sizeof(funcs));
    funcs.write = TeeWrite;
    return fopencookie((void *)(intptr_t)fd, "w", funcs);
}
#endif

void Platform_LogOpen(int argc, char **argv)
{
    const char *savePath = PLATFORM_DEFAULT_SAVE_PATH;
    char path[LOG_PATH_SIZE];
    int console = 0;
    int softReset = getenv(PLATFORM_SOFT_RESET_ENV) != NULL;
    int i;
    FILE *logFile = NULL;

    for (i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--console") == 0)
            console = 1;
        else if (strcmp(argv[i], "--save") == 0 && i + 1 < argc && argv[i + 1][0] != '\0')
            savePath = argv[++i];
    }

    sLogPath[0] = '\0';
    if (!MakeLogPath(path, sizeof(path), savePath))
        path[0] = '\0';

#ifdef _WIN32
    sLogHidden = !console;
    if (console)
    {
        AllocConsole();
        sConsoleOut = CreateFileA("CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                  OPEN_EXISTING, 0, NULL);
    }
    if (path[0] != '\0')
    {
        if (!softReset)
        {
            FILE *truncate;

            RotateLogs(path);
            truncate = fopen(path, "w"); // a new, empty log (a soft reset keeps the running one)
            if (truncate != NULL)
                fclose(truncate);
        }
        // Two streams on one file: BOTH in append mode, so every write of either goes to the
        // current end. (A "w" stream keeps its own offset and would overwrite stderr's lines.)
        logFile = freopen(path, "a", stdout);
        if (logFile != NULL && freopen(path, "a", stderr) != NULL)
        {
            setvbuf(stdout, NULL, _IONBF, 0);
            setvbuf(stderr, NULL, _IONBF, 0);
            StoreFullPath(path);
        }
    }
    if (console && sLogPath[0] != '\0' && sConsoleOut != INVALID_HANDLE_VALUE)
    {
        // Reads from the current end, so after a soft reset the new console shows this run only.
        sLogReader = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 NULL, OPEN_EXISTING, 0, NULL);
        if (sLogReader != INVALID_HANDLE_VALUE)
        {
            SetFilePointer(sLogReader, 0, NULL, FILE_END);
            atexit(Platform_LogPump);
        }
    }
    if (console && sLogReader == INVALID_HANDLE_VALUE)
    {
        // No log file (unwritable folder) or no way to read it back: the console alone, as before PS-119.
        freopen("CON", "w", stdout);
        freopen("CON", "w", stderr);
        sLogPath[0] = '\0';
    }
#else
    (void)console; // the terminal stays; --console changes nothing on Linux
    sLogHidden = !isatty(STDERR_FILENO);
    if (path[0] != '\0')
    {
        if (!softReset)
            RotateLogs(path);
        // "e": close on exec, so a soft reset's execv() does not hand the descriptor on.
        logFile = fopen(path, softReset ? "ae" : "we");
    }
    if (logFile != NULL)
    {
        FILE *teeOut, *teeErr;

        setvbuf(logFile, NULL, _IONBF, 0);
        fflush(stdout);
        fflush(stderr);
        teeOut = OpenTee(STDOUT_FILENO);
        teeErr = OpenTee(STDERR_FILENO);
        if (teeOut != NULL && teeErr != NULL)
        {
            sLogFile = logFile;
            setvbuf(teeOut, NULL, _IOLBF, 0); // whole lines, like a terminal
            setvbuf(teeErr, NULL, _IONBF, 0);
            stdout = teeOut;
            stderr = teeErr;
            StoreFullPath(path);
        }
        else
        {
            if (teeOut != NULL)
                fclose(teeOut);
            if (teeErr != NULL)
                fclose(teeErr);
            fclose(logFile);
        }
    }
#endif

    SDL_LogSetOutputFunction(LogSdlOutput, NULL);

    if (sLogPath[0] != '\0')
    {
        time_t now = time(NULL);
        struct tm *local = localtime(&now);
        char stamp[32] = "?";

        if (local != NULL)
            strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", local);
        printf("=== %s %s, %s ===\n", LOG_TITLE, softReset ? "restarted by a soft reset" : "log", stamp);
        printf("[log] command line:");
        for (i = 0; i < argc; i++)
            printf(" %s", argv[i] != NULL ? argv[i] : "");
        printf("\n[log] writing to %s\n", sLogPath);
    }
}

void Platform_LogPump(void)
{
#ifdef _WIN32
    char buf[4096];
    DWORD got, written;
    int rounds;

    if (sLogReader == INVALID_HANDLE_VALUE || sConsoleOut == INVALID_HANDLE_VALUE)
        return;
    for (rounds = 0; rounds < 256; rounds++) // at most 1 MB per call; the rest follows next time
    {
        if (!ReadFile(sLogReader, buf, sizeof(buf), &got, NULL) || got == 0)
            break;
        WriteFile(sConsoleOut, buf, got, &written, NULL);
    }
#endif
}

const char *Platform_LogPath(void)
{
    return sLogPath;
}

int Platform_LogIsHidden(void)
{
    return sLogHidden;
}

void Platform_ShowError(const char *format, ...)
{
    char message[1024];
    char text[1024 + LOG_PATH_SIZE + 64];
    va_list args;

    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    fprintf(stderr, "%s\n", message);
    Platform_LogPump();
    if (!sLogHidden)
        return;
    if (sLogPath[0] != '\0')
        snprintf(text, sizeof(text), "%s\n\nDetails are in the log:\n%s", message, sLogPath);
    else
        snprintf(text, sizeof(text), "%s\n\n(No log file could be written.)", message);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, LOG_TITLE, text, NULL);
}

void Platform_ShowInfo(const char *text)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, LOG_TITLE, text, NULL);
}

#endif // PLATFORM_SDL2
