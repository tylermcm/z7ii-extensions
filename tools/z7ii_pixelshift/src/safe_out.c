/* SPDX-License-Identifier: MIT */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#if !defined(__APPLE__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif
#include "safe_out.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* ------------------------------------------------- files to delete on an abort */

enum { ABORT_SLOTS = 64 };
static char *volatile abort_path[ABORT_SLOTS];

static void abort_add(char *path)
{
    for (int i = 0; i < ABORT_SLOTS; ++i)
        if (!abort_path[i]) { abort_path[i] = path; return; }
}

static void abort_drop(const char *path)
{
    for (int i = 0; i < ABORT_SLOTS; ++i)
        if (abort_path[i] == path) abort_path[i] = 0;
}

void safe_out_on_abort(const char *path)
{
    char *copy = strdup(path);
    if (copy) abort_add(copy);
}

void safe_out_abort(void)
{
    for (int i = 0; i < ABORT_SLOTS; ++i)
        if (abort_path[i]) unlink(abort_path[i]);
}

/* ----------------------------------------------------------------------- paths */

/* Length of the directory part, its slash included (0 = current directory). */
static size_t dir_length(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? (size_t)(slash - path) + 1 : 0;
}

/* Follow the links of the last component, also to a file that does not exist yet.
 * Returns malloc'd memory, or 0 with errno set. */
static char *resolve_links(const char *path)
{
    char *p = strdup(path);
    for (int hops = 0; p; ++hops) {
        char target[PATH_MAX];
        ssize_t n = readlink(p, target, sizeof target - 1);
        if (n < 0) return p;                /* not a link, or nothing there */
        if (hops == 32) { free(p); errno = ELOOP; return 0; }
        target[n] = 0;
        size_t dir = target[0] == '/' ? 0 : dir_length(p);
        char *next = malloc(dir + sizeof target);
        if (next) {
            memcpy(next, p, dir);
            memcpy(next + dir, target, (size_t)n + 1);
        }
        free(p);
        p = next;
    }
    return 0;
}

static int same_id(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

/* Neither file exists: same directory and same name. */
static int same_new_file(const char *a, const char *b)
{
    size_t da = dir_length(a), db = dir_length(b);
    char dir[2][PATH_MAX];
    struct stat sa, sb;
    if (da >= sizeof dir[0] || db >= sizeof dir[0]) return 0;
    snprintf(dir[0], sizeof dir[0], "%.*s", da ? (int)da : 1, da ? a : ".");
    snprintf(dir[1], sizeof dir[1], "%.*s", db ? (int)db : 1, db ? b : ".");
    if (stat(dir[0], &sa) || stat(dir[1], &sb) || !same_id(&sa, &sb)) return 0;
#ifdef _PC_CASE_SENSITIVE
    if (pathconf(dir[0], _PC_CASE_SENSITIVE) == 0) return !strcasecmp(a + da, b + db);
#endif
    return !strcmp(a + da, b + db);
}

int same_file(const char *a, const char *b)
{
    struct stat sa, sb;
    if (!a || !b) return 0;
    if (!strcmp(a, b)) return 1;
    int ea = !stat(a, &sa), eb = !stat(b, &sb);
    if (ea != eb) return 0;
    if (ea) return same_id(&sa, &sb);
    char *ra = resolve_links(a), *rb = resolve_links(b);
    int same = ra && rb && same_new_file(ra, rb);
    free(ra);
    free(rb);
    return same;
}

/* ---------------------------------------------------------------------- output */

static void safe_out_free(safe_out *o)
{
    if (o->tmp) abort_drop(o->tmp);
    free(o->path);
    free(o->tmp);
    memset(o, 0, sizeof *o);
}

static int open_direct(safe_out *o, const char *path, const char *mode)
{
    safe_out_free(o);
    o->f = fopen(path, mode);
    return o->f ? 0 : -1;
}

int safe_out_open(safe_out *o, const char *path, const char *mode)
{
    memset(o, 0, sizeof *o);
    struct stat st;
    int exists = !stat(path, &st);
    /* /dev/stdout and /dev/fd/N can name a regular file that the shell holds open */
    if (!strncmp(path, "/dev/", 5) || (exists && !S_ISREG(st.st_mode))) return open_direct(o, path, mode);
    /* Overwriting needs permission on the file itself, not only on its directory. */
    if (exists && access(path, W_OK)) return -1;
    o->path = resolve_links(path);
    if (!o->path) return -1;
    size_t dir = dir_length(o->path), len = dir + 48;
    int fd = -1, e;
    o->tmp = malloc(len);
    if (!o->tmp) goto fail;
    memcpy(o->tmp, o->path, dir);
    /* No signal between creating the file and listing it for safe_out_abort. */
    sigset_t ends, before;
    sigemptyset(&ends);
    sigaddset(&ends, SIGINT);
    sigaddset(&ends, SIGTERM);
    sigaddset(&ends, SIGHUP);
    pthread_sigmask(SIG_BLOCK, &ends, &before);
    for (unsigned i = 0; i < 100 && fd < 0; ++i) {
        snprintf(o->tmp + dir, len - dir, "z7ps-%ld-%u.tmp", (long)getpid(), i);
        fd = open(o->tmp, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (fd < 0 && errno != EEXIST) break;
    }
    e = errno;
    if (fd >= 0) abort_add(o->tmp);
    pthread_sigmask(SIG_SETMASK, &before, 0);
    errno = e;
    if (fd < 0) {
        if (exists && (errno == EACCES || errno == EPERM)) return open_direct(o, path, mode);
        goto fail;
    }
    if (exists) (void)fchmod(fd, st.st_mode & 0777);
    o->f = fdopen(fd, mode);
    if (o->f) return 0;
    e = errno;
    close(fd);
    unlink(o->tmp);
    errno = e;
fail:
    e = errno;
    safe_out_free(o);
    errno = e;
    return -1;
}

int safe_out_close(safe_out *o, int ok)
{
    if (!o->f) return -1;
    int e = 0;
    if (ferror(o->f)) { e = EIO; ok = 0; }
    if (fclose(o->f)) { e = errno; ok = 0; }
    o->f = 0;
    if (o->tmp) {
        if (ok && rename(o->tmp, o->path)) { e = errno; ok = 0; }
        if (!ok) unlink(o->tmp);
    }
    safe_out_free(o);
    if (e) errno = e;
    return ok ? 0 : -1;
}
