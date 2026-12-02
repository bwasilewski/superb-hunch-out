/* Small file and text helpers shared by the settings / cheats / turbo / audio / colours / input modules.
 *
 * Files are written atomically: fio_create() opens PATH.tmp (making missing folders), fio_commit() closes it and renames it
 * over PATH. A crash or kill half way through a write therefore leaves the old file intact instead of a truncated one. */
#ifndef SPO_FIO_H
#define SPO_FIO_H
#include <stdio.h>

void fio_trim(char *s);                         /* strip leading and trailing white space, in place */
int fio_parse_bool(const char *v, int *out);    /* on/off, yes/no, true/false, 1/0 (any case): 1 if recognised */
void fio_mkdirs(const char *dir);               /* mkdir -p */
FILE *fio_create(const char *path);             /* NULL if the file cannot be created */
int fio_commit(FILE *f, const char *path);      /* 1 on success; on failure the temporary file is removed */

/* Read a whole file into a malloc'd buffer (NUL-terminated, *n = its length). NULL if it cannot be read. */
unsigned char *fio_read_all(const char *path, size_t *n);

/* The directory part of PATH, created if missing (does nothing for a bare file name). */
void fio_make_parent(const char *path);

#endif
