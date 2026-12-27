/* SPDX-License-Identifier: GPL-2.0-or-later
 * obra.h - copiar, mover, borrar y papelera.  Cada trabajo corre en un proceso aparte que va contando por un tubo como va:
 *   "P hechos total nombre\n"  avance     "E mensaje\n"  algo fallo (y sigue con lo demas) */
#ifndef OBRA_H
#define OBRA_H
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { COPIA, MUEVE, BORRA, TIRA };             /* TIRA = a la papelera */
typedef struct { char *de, *a; int pisa; } Par; /* a = ruta final completa; pisa = se puede reemplazar lo que haya */

static int tubo = -1; static long long o_hechos, o_total; static long o_ult; static char o_a_medias[PATH_MAX];
static long o_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static const char *base_n(const char *p) { const char *b = strrchr(p, '/'); return b && b[1] ? b + 1 : p; }

static void dice(const char *f, ...)
{
    char b[1400]; va_list v; va_start(v, f); int n = vsnprintf(b, sizeof b - 1, f, v); va_end(v);
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    for (int i = 0; i < n; i++) if (b[i] == '\n') b[i] = ' ';
    b[n++] = '\n'; if (tubo >= 0 && write(tubo, b, (size_t)n) < 0) { }
}
static void avance(const char *p, int ya) { long t = o_ms(); if (!ya && t - o_ult < 80) return; o_ult = t; dice("P %lld %lld %.900s", o_hechos, o_total, base_n(p)); }
static const char *err_es(int e)
{
    switch (e) {
    case EEXIST: return "ya existe"; case ENOENT: return "no existe"; case EACCES: case EPERM: return "no tienes permiso"; case ENOSPC: return "ya no hay espacio"; case EDQUOT: return "se acabó tu cuota de espacio";
    case EROFS: return "es de solo lectura"; case ENAMETOOLONG: return "el nombre es demasiado largo"; case ENOTEMPTY: return "la carpeta no está vacía"; case EBUSY: return "está en uso"; case EIO: return "error del disco";
    case EISDIR: return "ahí hay una carpeta con ese nombre"; case ENOTDIR: return "ahí hay un archivo con ese nombre"; case EFBIG: return "es demasiado grande para esa memoria"; case EINVAL: return "ese nombre no se puede usar ahí"; case ELOOP: return "es un enlace"; }
    return strerror(e);
}
static int falla(const char *que, const char *p) { int e = errno; dice("E %s %.900s: %s", que, base_n(p), err_es(e)); errno = e; return -1; }

static void suma(const char *p)                 /* cuantos bytes son en total */
{
    struct stat s; if (lstat(p, &s)) return;
    o_total += 4096 + (S_ISREG(s.st_mode) ? s.st_size : 0);
    if (!S_ISDIR(s.st_mode)) return;
    DIR *d = opendir(p); struct dirent *e; char q[PATH_MAX];
    while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && snprintf(q, sizeof q, "%s/%s", p, e->d_name) < (int)sizeof q) suma(q);
    if (d) closedir(d);
}

static int borra(const char *p)                 /* nunca sigue enlaces: borra el enlace, no a donde apunta */
{
    struct stat s; if (lstat(p, &s)) return falla("No encontré", p);
    if (S_ISDIR(s.st_mode)) {
        DIR *d = opendir(p); struct dirent *e; char q[PATH_MAX]; int mal = 0;
        if (!d) return falla("No pude abrir", p);
        while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { if (snprintf(q, sizeof q, "%s/%s", p, e->d_name) >= (int)sizeof q) { mal = 1; continue; } mal |= borra(q) != 0; }
        closedir(d); if (mal) return -1;
        if (rmdir(p)) return falla("No pude borrar", p);
    } else if (unlink(p)) return falla("No pude borrar", p);
    avance(p, 0); return 0;
}

static void corta(int s) { (void)s; if (o_a_medias[0]) unlink(o_a_medias); _exit(3); }

static int copia_archivo(const char *a, const char *b, struct stat *s)
{
    static char m[1 << 18]; char t[PATH_MAX]; int in = open(a, O_RDONLY | O_NOFOLLOW | O_CLOEXEC), out, mal = 0; ssize_t n = 0;
    if (in < 0) return falla("No pude leer", a);
    const char *q = strrchr(b, '/'); if (snprintf(t, sizeof t, "%.*s/.cfilem-%d.parte", (int)(q - b), b, (int)getpid()) >= (int)sizeof t) { close(in); errno = ENAMETOOLONG; return falla("No pude copiar", a); }
    unlink(t); out = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (out < 0) { falla("No pude escribir", b); close(in); return -1; }
    strcpy(o_a_medias, t);                      /* si cancelan, este pedazo se borra; lo que habia queda intacto hasta el final */
    while ((n = read(in, m, sizeof m)) > 0) {
        for (ssize_t k = 0; k < n && !mal; ) { ssize_t w = write(out, m + k, (size_t)(n - k)); if (w < 0 && errno == EINTR) continue; if (w <= 0) mal = 1; else k += w; }
        if (mal) break;
        o_hechos += n; avance(a, 0);
    }
    if (n < 0) mal = 2;
    if (!mal) { struct timespec ts[2] = { s->st_atim, s->st_mtim }; if (!geteuid() && fchown(out, s->st_uid, s->st_gid)) { } if (fchmod(out, s->st_mode & 07777)) { } futimens(out, ts); }
    int e = errno; close(in); if (close(out) && !mal) { mal = 1; e = errno; }
    if (!mal && rename(t, b)) { mal = 1; e = errno; }
    o_a_medias[0] = 0;
    if (mal) { unlink(t); errno = e; return falla(mal == 2 ? "No pude leer" : "No pude escribir", mal == 2 ? a : b); }
    return 0;
}

static int copia_a(const char *a, const char *b, int pisa)
{
    struct stat s, d; int hay; char l[PATH_MAX];
    if (lstat(a, &s)) return falla("No encontré", a);
    hay = !lstat(b, &d);
    if (hay && d.st_dev == s.st_dev && d.st_ino == s.st_ino) { errno = EEXIST; return falla("Es el mismo archivo:", a); }
    if (hay && !pisa) { errno = EEXIST; return falla("No copié", a); }
    if (hay && S_ISDIR(s.st_mode) != S_ISDIR(d.st_mode)) { errno = S_ISDIR(d.st_mode) ? EISDIR : ENOTDIR; return falla("No pude reemplazar", b); }
    o_hechos += 4096;
    if (S_ISREG(s.st_mode)) return copia_archivo(a, b, &s);
    if (S_ISDIR(s.st_mode)) {                   /* si ya existe, se juntan */
        if (!hay && mkdir(b, 0700)) return falla("No pude crear", b);
        DIR *q = opendir(a); struct dirent *e; char x[PATH_MAX], y[PATH_MAX]; int mal = 0;
        if (!q) return falla("No pude abrir", a);
        while ((e = readdir(q))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (snprintf(x, sizeof x, "%s/%s", a, e->d_name) >= (int)sizeof x || snprintf(y, sizeof y, "%s/%s", b, e->d_name) >= (int)sizeof y) { mal = 1; errno = ENAMETOOLONG; falla("No pude copiar", e->d_name); continue; }
            mal |= copia_a(x, y, pisa) != 0;
        }
        closedir(q);
        if (!hay) { struct timespec ts[2] = { s.st_atim, s.st_mtim }; if (!geteuid() && lchown(b, s.st_uid, s.st_gid)) { } if (chmod(b, s.st_mode & 07777)) { } utimensat(AT_FDCWD, b, ts, 0); }
        return mal ? -1 : 0;
    }
    if (hay && unlink(b)) return falla("No pude reemplazar", b);
    if (S_ISLNK(s.st_mode)) { ssize_t n = readlink(a, l, sizeof l - 1); if (n < 0) return falla("No pude leer", a); l[n] = 0; return symlink(l, b) ? falla("No pude crear", b) : 0; }
    if (S_ISFIFO(s.st_mode)) return mkfifo(b, s.st_mode & 07777) ? falla("No pude crear", b) : 0;
    errno = ENOTSUP; return falla("No copié (es un dispositivo)", a);
}

static int mueve_a(const char *a, const char *b, int pisa)
{
    struct stat s, d; int hay = !lstat(b, &d);
    if (lstat(a, &s)) return falla("No encontré", a);
    if (hay && d.st_dev == s.st_dev && d.st_ino == s.st_ino) return 0;
    if (hay && !pisa) { errno = EEXIST; return falla("No moví", a); }
    if (hay && S_ISDIR(s.st_mode) != S_ISDIR(d.st_mode)) { errno = S_ISDIR(d.st_mode) ? EISDIR : ENOTDIR; return falla("No pude reemplazar", b); }
    if (!(hay && S_ISDIR(s.st_mode)) && !rename(a, b)) { o_hechos += 4096 + s.st_size; avance(a, 0); return 0; }
    if (!(hay && S_ISDIR(s.st_mode)) && errno != EXDEV) return falla("No pude mover", a);
    if (copia_a(a, b, pisa)) return -1;         /* algo no se copio: el original se queda */
    return borra(a);
}

/* ---- papelera, como la de los demas escritorios (freedesktop) */
static void dir_papelera(char *o, size_t n) { const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME"); if (x && *x) snprintf(o, n, "%.900s/Trash", x); else snprintf(o, n, "%.900s/.local/share/Trash", h ? h : ""); }
static void haz_dirs(const char *p, mode_t m) { char b[PATH_MAX]; snprintf(b, sizeof b, "%s", p); for (char *q = b + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(b, 0755); *q = '/'; } mkdir(b, m); }
static void codifica(const char *s, char *o, size_t max)                /* para URLs: deja letras, numeros y /-_.~ */
{
    size_t k = 0; for (; *s && k + 4 < max; s++) { unsigned char c = (unsigned char)*s; if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("/-_.~", c)) o[k++] = (char)c; else k += (size_t)sprintf(o + k, "%%%02X", c); } o[k] = 0;
}
static void decodifica(char *s) { char *o = s; int v; for (; *s; s++) if (*s == '%' && sscanf(s + 1, "%2x", &v) == 1 && s[1] && s[2]) { *o++ = (char)v; s += 2; } else *o++ = *s; *o = 0; }

static int tira(const char *p)
{
    char t[1000], f[PATH_MAX], i[PATH_MAX], c[PATH_MAX * 3]; const char *b = base_n(p); dir_papelera(t, sizeof t);
    snprintf(f, sizeof f, "%s/files", t); haz_dirs(f, 0700); snprintf(i, sizeof i, "%s/info", t); mkdir(i, 0700);
    for (int k = 1; k < 10000; k++) {
        char x[24] = ""; if (k > 1) snprintf(x, sizeof x, ".%d", k);
        if (snprintf(i, sizeof i, "%s/info/%s%s.trashinfo", t, b, x) >= (int)sizeof i || snprintf(f, sizeof f, "%s/files/%s%s", t, b, x) >= (int)sizeof f) { errno = ENAMETOOLONG; return falla("No pude tirar", p); }
        struct stat s; int d = open(i, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (d < 0 && errno == EEXIST) continue;
        if (d < 0) return falla("No pude tirar", p);
        if (!lstat(f, &s)) { close(d); unlink(i); continue; }
        time_t h = time(NULL); char fe[40]; strftime(fe, sizeof fe, "%Y-%m-%dT%H:%M:%S", localtime(&h)); codifica(p, c, sizeof c);
        dprintf(d, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", c, fe); close(d);
        if (!rename(p, f)) { o_hechos += 4096; avance(p, 0); return 0; }
        int e = errno;
        if (e == EXDEV && !copia_a(p, f, 0)) return borra(p);           /* venia de otra memoria o particion; ya esta completo en la papelera */
        if (e == EXDEV) { borra(f); unlink(i); return -1; }
        unlink(i); errno = e; return falla("No pude tirar", p);
    }
    return -1;
}

/* arranca el trabajo; devuelve el pid y en *fd de donde leer */
static pid_t obra(int que, Par *p, int n, int *fd)
{
    int t[2]; if (pipe2(t, O_CLOEXEC)) return -1;
    pid_t h = fork();
    if (h) { close(t[1]); if (h < 0) close(t[0]); else { setpgid(h, h); *fd = t[0]; fcntl(*fd, F_SETFL, O_NONBLOCK); } return h; }
    setpgid(0, 0); tubo = t[1]; signal(SIGTERM, corta); signal(SIGPIPE, SIG_IGN); int mal = 0;
    if (que != TIRA) for (int i = 0; i < n; i++) suma(p[i].de); else o_total = 4096LL * n;
    for (int i = 0; i < n; i++) {
        avance(p[i].de, 1);
        mal |= que == COPIA ? copia_a(p[i].de, p[i].a, p[i].pisa) : que == MUEVE ? mueve_a(p[i].de, p[i].a, p[i].pisa) : que == BORRA ? borra(p[i].de) : tira(p[i].de);
    }
    _exit(mal ? 1 : 0);
}

/* "foto.png" -> "foto (2).png", hasta que no exista */
static void nombre_libre(const char *dir, const char *nom, char *o, size_t max)
{
    struct stat s; const char *e = strrchr(nom, '.'); int b = (int)strlen(nom);
    if (e && e != nom) { if (e - nom > 4 && !strncmp(e - 4, ".tar", 4)) e -= 4; b = (int)(e - nom); } else e = "";
    snprintf(o, max, "%s/%s", strcmp(dir, "/") ? dir : "", nom);
    for (int k = 2; k < 100000 && !lstat(o, &s); k++) snprintf(o, max, "%s/%.*s (%d)%s", strcmp(dir, "/") ? dir : "", b, nom, k, e);
}
#endif
