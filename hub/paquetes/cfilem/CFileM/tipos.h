/* SPDX-License-Identifier: GPL-2.0-or-later
 * tipos.h - que tipo de archivo es, que icono le toca y con que programa se abre */
#ifndef TIPOS_H
#define TIPOS_H
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* extension, icono, mime */
static const char *const EXT[][3] = {
    { "txt log nfo", "texto", "text/plain" }, { "md markdown rst", "texto", "text/markdown" }, { "srt sub vtt", "texto", "application/x-subrip" }, { "csv tsv", "hoja", "text/csv" },
    { "c", "codigo", "text/x-csrc" }, { "h", "codigo", "text/x-chdr" }, { "cpp cc cxx hpp hh", "codigo", "text/x-c++src" }, { "s asm", "codigo", "text/x-asm" }, { "rs", "codigo", "text/rust" }, { "go", "codigo", "text/x-go" },
    { "java", "codigo", "text/x-java" }, { "js mjs ts", "codigo", "application/javascript" }, { "css", "codigo", "text/css" }, { "json", "codigo", "application/json" }, { "xml", "codigo", "application/xml" }, { "yaml yml toml", "codigo", "application/yaml" },
    { "py", "codigo", "text/x-python" }, { "rb", "codigo", "application/x-ruby" }, { "lua", "codigo", "text/x-lua" }, { "pl", "codigo", "application/x-perl" }, { "php", "codigo", "application/x-php" }, { "bas trig sl cs vis rbsong patch diff cmake mk glsl", "codigo", "text/plain" },
    { "sh bash zsh", "script", "application/x-shellscript" }, { "conf cfg ini rc service", "ajustes", "text/plain" }, { "desktop", "programa", "application/x-desktop" },
    { "png", "imagen", "image/png" }, { "jpg jpeg jpe", "imagen", "image/jpeg" }, { "gif", "imagen", "image/gif" }, { "bmp", "imagen", "image/bmp" }, { "webp", "imagen", "image/webp" }, { "svg svgz", "imagen", "image/svg+xml" },
    { "tif tiff", "imagen", "image/tiff" }, { "ico", "imagen", "image/vnd.microsoft.icon" }, { "xpm", "imagen", "image/x-xpixmap" }, { "ppm pgm pbm", "imagen", "image/x-portable-pixmap" }, { "xcf", "imagen", "image/x-xcf" }, { "avif", "imagen", "image/avif" }, { "heic", "imagen", "image/heic" },
    { "wav", "audio", "audio/x-wav" }, { "mp3", "audio", "audio/mpeg" }, { "ogg oga", "audio", "audio/ogg" }, { "opus", "audio", "audio/x-opus+ogg" }, { "flac", "audio", "audio/flac" }, { "m4a aac", "audio", "audio/mp4" }, { "mid midi", "audio", "audio/midi" }, { "mod xm it s3m", "audio", "audio/x-mod" },
    { "mp4 m4v", "video", "video/mp4" }, { "mkv", "video", "video/x-matroska" }, { "webm", "video", "video/webm" }, { "avi", "video", "video/x-msvideo" }, { "mov", "video", "video/quicktime" }, { "mpg mpeg vob", "video", "video/mpeg" }, { "flv swf", "video", "video/x-flv" }, { "3gp", "video", "video/3gpp" }, { "ogv", "video", "video/ogg" },
    { "pdf", "pdf", "application/pdf" }, { "ps eps", "pdf", "application/postscript" }, { "epub", "documento", "application/epub+zip" },
    { "doc", "documento", "application/msword" }, { "docx", "documento", "application/vnd.openxmlformats-officedocument.wordprocessingml.document" }, { "odt", "documento", "application/vnd.oasis.opendocument.text" }, { "rtf", "documento", "application/rtf" },
    { "xls", "hoja", "application/vnd.ms-excel" }, { "xlsx", "hoja", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" }, { "ods", "hoja", "application/vnd.oasis.opendocument.spreadsheet" },
    { "ppt", "presentacion", "application/vnd.ms-powerpoint" }, { "pptx", "presentacion", "application/vnd.openxmlformats-officedocument.presentationml.presentation" }, { "odp", "presentacion", "application/vnd.oasis.opendocument.presentation" },
    { "html htm xhtml", "web", "text/html" }, { "url", "web", "application/x-mswinurl" }, { "ttf otf woff woff2 pcf bdf", "letra", "font/ttf" },
    { "zip jar", "comprimido", "application/zip" }, { "tar", "comprimido", "application/x-tar" }, { "tgz", "comprimido", "application/x-compressed-tar" }, { "gz", "comprimido", "application/gzip" }, { "xz txz", "comprimido", "application/x-xz" }, { "bz2 tbz", "comprimido", "application/x-bzip" },
    { "zst", "comprimido", "application/zstd" }, { "7z", "comprimido", "application/x-7z-compressed" }, { "rar", "comprimido", "application/vnd.rar" }, { "cpio lz4", "comprimido", "application/x-cpio" },
    { "cpk", "paquete", "application/x-carlos-cpk" }, { "deb", "paquete", "application/vnd.debian.binary-package" }, { "rpm", "paquete", "application/x-rpm" }, { "xbps apk", "paquete", "application/octet-stream" },
    { "iso", "iso", "application/x-cd-image" }, { "img qcow2 vdi vmdk", "disco", "application/x-raw-disk-image" }, { "exe msi com", "programa", "application/x-ms-dos-executable" }, { "appimage", "programa", "application/x-executable" },
    { "nes sfc smc gb gbc gba md gen sms d64 prg z80 rom wad bin", "archivo", "application/octet-stream" } };
#define N_EXT ((int)(sizeof EXT / sizeof *EXT))

static int en_lista(const char *lista, const char *q, char sep)         /* q esta en "a;b;c"? */
{
    size_t n = strlen(q);
    for (const char *p = lista; n && (p = strcasestr(p, q)); p++) if ((p == lista || p[-1] == sep) && (!p[n] || p[n] == sep)) return 1;
    return 0;
}

/* solo por el nombre; -1 = no se sabe */
static int por_nombre(const char *nom)
{
    const char *e = strrchr(nom, '.');
    if (!strcasecmp(nom, "makefile") || !strcasecmp(nom, "receta")) return 1000;
    if (!e || e == nom || !e[1] || strlen(e) > 12) return -1;
    for (int i = 0; i < N_EXT; i++) if (en_lista(EXT[i][0], e + 1, ' ')) return i;
    return -1;
}

/* icono y mime de un archivo normal. Si el nombre no dice nada, mira como empieza */
static void que_tipo(const char *ruta, const char *nom, mode_t m, const char **ic, const char **mime)
{
    int i = por_nombre(nom);
    if (i == 1000) { *ic = "codigo"; *mime = "text/x-makefile"; return; }
    if (i >= 0) { *ic = EXT[i][1]; *mime = EXT[i][2]; return; }
    unsigned char b[512]; int f = open(ruta, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC); ssize_t n = f >= 0 ? read(f, b, sizeof b) : -1;
    if (f >= 0) close(f);
    *ic = "archivo"; *mime = "application/octet-stream";
    if (n <= 0) { if (!n) { *ic = "texto"; *mime = "text/plain"; } return; }
    static const struct { const char *s; int n; const char *e; } mg[] = { { "\x89PNG", 4, "png" }, { "\xff\xd8\xff", 3, "jpg" }, { "GIF8", 4, "gif" }, { "%PDF", 4, "pdf" }, { "PK\3\4", 4, "zip" }, { "\x1f\x8b", 2, "gz" },
        { "\xfd" "7zXZ", 5, "xz" }, { "BZh", 3, "bz2" }, { "\x28\xb5\x2f\xfd", 4, "zst" }, { "OggS", 4, "ogg" }, { "fLaC", 4, "flac" }, { "ID3", 3, "mp3" }, { "\x1a\x45\xdf\xa3", 4, "mkv" }, { "RIFF", 4, "wav" }, { "7z\xbc\xaf", 4, "7z" } };
    if (n >= 4 && !memcmp(b, "\177ELF", 4)) { *ic = m & 0111 ? "programa" : "archivo"; *mime = m & 0111 ? "application/x-executable" : "application/x-sharedlib"; return; }
    if (n >= 2 && b[0] == '#' && b[1] == '!') { *ic = "script"; *mime = "application/x-shellscript"; return; }
    for (unsigned k = 0; k < sizeof mg / sizeof *mg; k++) if (n >= mg[k].n && !memcmp(b, mg[k].s, (size_t)mg[k].n)) { for (int j = 0; j < N_EXT; j++) if (en_lista(EXT[j][0], mg[k].e, ' ')) { *ic = EXT[j][1]; *mime = EXT[j][2]; return; } }
    for (ssize_t k = 0; k < n; k++) if (!b[k] || (b[k] < 32 && !strchr("\t\n\r\f\033\b", b[k]))) return;
    *ic = "texto"; *mime = "text/plain";
}

/* ---- programas instalados (.desktop) */
typedef struct { char id[120], nom[120], exec[500], icono[300], mime[3000], ruta[600]; int term, oculto; } App;
static App *apps; static int napps, apps_leidas;

/* lee la seccion [Desktop Entry]; el nombre en espanol si lo hay */
static int lee_desktop(const char *ruta, App *a)
{
    static char l[8000]; int en = 0, es = 0, tipo = 0; FILE *f = fopen(ruta, "r"); struct stat st;
    memset(a, 0, sizeof *a);
    if (!f) return 0;
    if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode)) { fclose(f); return 0; }
    snprintf(a->ruta, sizeof a->ruta, "%s", ruta);
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (*l == '[') { en = !strcmp(l, "[Desktop Entry]"); continue; }
        char *v = strchr(l, '='); if (!en || !v || *l == '#') continue;
        *v++ = 0; while (*v == ' ') v++;
        for (char *q = v - 2; q > l && *q == ' '; q--) *q = 0;
        if (!strcmp(l, "Name") && !es) snprintf(a->nom, sizeof a->nom, "%.119s", v);
        if (!strcmp(l, "Name[es]") || (!strcmp(l, "Name[es_MX]"))) { snprintf(a->nom, sizeof a->nom, "%.119s", v); es = 1; }
        if (!strcmp(l, "Exec")) snprintf(a->exec, sizeof a->exec, "%.499s", v);
        if (!strcmp(l, "Icon")) snprintf(a->icono, sizeof a->icono, "%.299s", v);
        if (!strcmp(l, "MimeType")) snprintf(a->mime, sizeof a->mime, "%.2999s", v);
        if (!strcmp(l, "Type")) tipo = !strcmp(v, "Application");
        if (!strcmp(l, "Terminal")) a->term = !strcasecmp(v, "true");
        if (!strcmp(l, "NoDisplay") || !strcmp(l, "Hidden")) a->oculto |= !strcasecmp(v, "true");
    }
    fclose(f);
    return tipo && a->nom[0] && a->exec[0];
}

static int cmp_app(const void *a, const void *b) { return strcasecmp(((const App *)a)->nom, ((const App *)b)->nom); }
static void lee_apps(void)
{
    static App a; char d[2][500], p[800]; const char *h = getenv("HOME");
    if (apps_leidas) return;
    apps_leidas = 1; snprintf(d[0], 500, "%.450s/.local/share/applications", h ? h : ""); snprintf(d[1], 500, "/usr/share/applications");
    for (int i = 0; i < 2; i++) {
        DIR *q = opendir(d[i]); struct dirent *e;
        while (q && (e = readdir(q))) {
            const char *x = strrchr(e->d_name, '.'); int ya = 0;
            if (!x || strcmp(x, ".desktop") || strlen(e->d_name) > 119) continue;
            for (int k = 0; k < napps; k++) ya |= !strcmp(apps[k].id, e->d_name);
            snprintf(p, sizeof p, "%s/%s", d[i], e->d_name);
            if (ya || !lee_desktop(p, &a)) continue;
            snprintf(a.id, sizeof a.id, "%.119s", e->d_name);
            apps = realloc(apps, sizeof(App) * (size_t)(napps + 1)); apps[napps++] = a;
        }
        if (q) closedir(q);
    }
    if (napps) qsort(apps, (size_t)napps, sizeof(App), cmp_app);
}

static int app_id(const char *id, size_t n) { for (int i = 0; i < napps; i++) if (strlen(apps[i].id) == n && !strncmp(apps[i].id, id, n)) return i; return -1; }

/* lo elegido con "Abrir siempre con" (mimeapps.list, el mismo que usa xdg-open) */
static int preferida(const char *mime)
{
    char p[3][600], l[2000]; const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME"); size_t n = strlen(mime);
    if (x && *x) snprintf(p[0], 600, "%.550s/mimeapps.list", x); else snprintf(p[0], 600, "%.550s/.config/mimeapps.list", h ? h : "");
    snprintf(p[1], 600, "/etc/xdg/mimeapps.list"); snprintf(p[2], 600, "/usr/share/applications/mimeapps.list");
    for (int i = 0; i < 3; i++) {
        FILE *f = fopen(p[i], "r"); int en = 0;
        while (f && fgets(l, sizeof l, f)) {
            l[strcspn(l, "\r\n")] = 0;
            if (*l == '[') { en = !strcmp(l, "[Default Applications]"); continue; }
            if (!en || strncmp(l, mime, n) || l[n] != '=') continue;
            for (char *q = l + n + 1; *q; ) { size_t k = strcspn(q, ";"); int a = app_id(q, k); if (a >= 0) { fclose(f); return a; } q += k; if (*q) q++; }
        }
        if (f) fclose(f);
    }
    return -1;
}

static int es_texto(const char *m) { return !strncmp(m, "text/", 5) || strstr(m, "script") || strstr(m, "json") || strstr(m, "xml") || strstr(m, "yaml") || strstr(m, "ruby") || strstr(m, "perl") || strstr(m, "php") || strstr(m, "subrip") || strstr(m, "desktop"); }

/* los programas que saben abrir ese tipo, el preferido primero */
static int abre_con(const char *mime, int *o, int max)
{
    int n = 0, p; lee_apps();
    if ((p = preferida(mime)) >= 0) o[n++] = p;
    for (int v = 0; v < 2; v++) {
        const char *m = v ? "text/plain" : mime; if (v && !es_texto(mime)) break;
        if (v && !n && (p = preferida(m)) >= 0) o[n++] = p;
        for (int i = 0; i < napps && n < max; i++) { int ya = 0; for (int k = 0; k < n; k++) ya |= o[k] == i; if (!ya && !apps[i].oculto && en_lista(apps[i].mime, m, ';')) o[n++] = i; }
    }
    if (es_texto(mime) && preferida(mime) < 0 && preferida("text/plain") < 0)               /* un texto se abre con un editor, no con LibreOffice ni el navegador */
        for (int i = 1; i < n && (strcasestr(apps[o[0]].id, "office") || strcasestr(apps[o[0]].mime, "text/html")); i++) if (!strcasestr(apps[o[i]].id, "office") && !strcasestr(apps[o[i]].mime, "text/html")) { int t = o[0]; o[0] = o[i]; o[i] = t; }
    return n;
}

static void prefiere(const char *mime, const char *id)                  /* cambia solo ese renglon de mimeapps.list */
{
    char p[600], t[640], l[2000]; const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME"); size_t n = strlen(mime); int en = 0, puesto = 0;
    if (x && *x) snprintf(p, sizeof p, "%.550s/mimeapps.list", x); else { snprintf(p, sizeof p, "%.550s/.config", h ? h : ""); mkdir(p, 0755); strcat(p, "/mimeapps.list"); }
    snprintf(t, sizeof t, "%s.nuevo", p); FILE *f = fopen(p, "r"), *o = fopen(t, "w");
    if (!o) { if (f) fclose(f); return; }
    while (f && fgets(l, sizeof l, f)) {
        if (*l == '[') en = !strncmp(l, "[Default Applications]", 22);
        if (en && !strncmp(l, mime, n) && l[n] == '=') continue;
        fputs(l, o); if (l[strlen(l) - 1] != '\n') fputc('\n', o);
        if (en && *l == '[' && !puesto) { fprintf(o, "%s=%s\n", mime, id); puesto = 1; }
    }
    if (!puesto) fprintf(o, "[Default Applications]\n%s=%s\n", mime, id);
    if (f) fclose(f);
    if (fclose(o) == 0) rename(t, p); else unlink(t);
}
#endif
