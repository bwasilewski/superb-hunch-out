/* The few POSIX calls the front end uses, for Windows (MinGW-w64). Does nothing elsewhere. Include after <sys/stat.h>. */
#ifndef COMPAT_H
#define COMPAT_H
#ifdef _WIN32
#include <direct.h>
#include <string.h>
#include <windows.h>

#define strcasecmp _stricmp
#define strtok_r strtok_s
#define mkdir(path, mode) _mkdir(path)
/* rename() fails on Windows when the destination exists; the atomic save needs it to replace. */
static inline int spo_rename(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}
#else
#include <stdio.h>
#include <strings.h>
#define spo_rename rename
#endif
#endif
