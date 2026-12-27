/* SPDX-License-Identifier: GPL-2.0-or-later
 * CFileM - el administrador de archivos de CarlOS. Desde cero: Xlib + Xft, sin GTK (gdk-pixbuf solo para abrir imagenes).
 *
 *   cfilem [CARPETA]               una ventana
 *   cfilem --escritorio            los iconos del escritorio (lo arranca CWM; los dibuja cwm-fondo, ver escritorio.h)
 *   cfilem --nueva-carpeta DIR     pregunta el nombre y la crea         cfilem --pegar DIR     pega ahi lo copiado
 *   DIR puede ser la palabra  escritorio
 *
 * tipos.h = que es cada archivo y con que se abre    obra.h = copiar, mover, borrar    dibujo.h = iconos y dialogos
 */
#define _GNU_SOURCE
#pragma GCC diagnostic ignored "-Wformat-truncation"    /* los textos largos se cortan a proposito */
#include "dibujo.h"
#include "obra.h"
#include "tipos.h"
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <locale.h>
#include <poll.h>
#include <pwd.h>
#include <sys/inotify.h>
#include <sys/statvfs.h>
#include <wchar.h>
#include <wctype.h>
#include "icono.h"
#define VERSION "0.2"

typedef struct {
    char *nom, *ruta, *ver;                             /* nombre, ruta completa, lo que se lee debajo del icono */
    long long tam; time_t fecha; mode_t modo; const char *ic, *mime; int dir, enlace, roto, noleo, sel, mini; Pic p, *ap; char *icapp;
    Window w; int x, y, puesto, vivo;                   /* solo en el escritorio */
} Arch;
static Arch *ar; static int nar;
static int escritorio, H, W, repinta = 1, saliendo; static char aqui[PATH_MAX], hogar[600]; static const char *yo = "/proc/self/exe";
static char esp[8][600];                                /* 0 inicio, 1 escritorio, 2 documentos, 3 descargas, 4 musica, 5 imagenes, 6 videos, 7 papelera */
static const char *const NESP[] = { "Inicio", "Escritorio", "Documentos", "Descargas", "Música", "Imágenes", "Videos", "Papelera" }, *const IESP[] = { "inicio", "escritorio", "documentos", "descargas", "musica", "imagenes", "videos", "papelera" };
static int inot = -1, vigila = -1; static long releer; static Atom A_clip, A_targets, A_gnome, A_uri, A_dato;
static struct { char *s; int mover; } corte;            /* lo copiado: rutas separadas por \n */
static struct Obra { pid_t pid; int fd, que; char lee[3000]; int nl; char ahora[200]; long long h, t; char *err; int nerr; long ini; } ob[8]; static int nob;

static long ms(void) { return o_ms(); }
static char *dup_s(const char *s) { char *r = strdup(s); if (!r) exit(1); return r; }
static void une(char *o, const char *d, const char *n) { snprintf(o, PATH_MAX, "%s/%s", strcmp(d, "/") ? d : "", n); }
static int es_papelera(const char *d) { size_t n = strlen(esp[7]); return !strncmp(d, esp[7], n) && (!d[n] || d[n] == '/'); }
static void padre_de(char *p) { char *q = strrchr(p, '/'); if (q == p) p[1] = 0; else if (q) *q = 0; }

/* ---------------------------------------------------------------- carpetas del usuario */
static void carpetas(void)
{
    static const char *const X[] = { "", "DESKTOP", "DOCUMENTS", "DOWNLOAD", "MUSIC", "PICTURES", "VIDEOS" }; static const char *const N[][2] = { { "", "" }, { "Escritorio", "Desktop" }, { "Documentos", "Documents" }, { "Descargas", "Downloads" }, { "Música", "Music" }, { "Imágenes", "Pictures" }, { "Vídeos", "Videos" } };
    const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME"); struct passwd *u = getpwuid(getuid()); struct stat s; char p[900], l[1000];
    snprintf(hogar, sizeof hogar, "%.500s", h && *h == '/' ? h : u ? u->pw_dir : "/"); snprintf(esp[0], 600, "%s", hogar);
    for (int i = 1; i < 7; i++) { for (int k = 0; k < 2; k++) { snprintf(esp[i], 600, "%.500s/%s", hogar, N[i][k]); if (!stat(esp[i], &s) && S_ISDIR(s.st_mode)) break; if (k) esp[i][0] = 0; } }
    if (!esp[6][0]) { snprintf(esp[6], 600, "%.500s/Videos", hogar); if (stat(esp[6], &s)) esp[6][0] = 0; }
    if (x && *x) snprintf(p, sizeof p, "%.800s/user-dirs.dirs", x); else snprintf(p, sizeof p, "%.500s/.config/user-dirs.dirs", hogar);
    FILE *f = fopen(p, "r");
    while (f && fgets(l, sizeof l, f)) for (int i = 1; i < 7; i++) {
        char k[40]; snprintf(k, sizeof k, "XDG_%s_DIR=\"", X[i]); size_t n = strlen(k); if (strncmp(l, k, n)) continue;
        char *v = l + n, *q = strchr(v, '"'), r[600]; if (!q) continue;
        *q = 0; if (!strncmp(v, "$HOME", 5)) snprintf(r, sizeof r, "%.300s%.290s", hogar, v + 5); else snprintf(r, sizeof r, "%.590s", v);
        size_t m = strlen(r); while (m > 1 && r[m - 1] == '/') r[--m] = 0;
        if (!stat(r, &s) && S_ISDIR(s.st_mode) && strcmp(r, hogar)) snprintf(esp[i], 600, "%s", r);
    }
    if (f) fclose(f);
    char t[1000]; dir_papelera(t, sizeof t); snprintf(esp[7], 600, "%.590s/files", t);
}
static const char *dir_escritorio(void) { if (!esp[1][0]) { snprintf(esp[1], 600, "%.500s/Escritorio", hogar); mkdir(esp[1], 0755); } return esp[1]; }

/* ---------------------------------------------------------------- leer una carpeta */
static struct { int lista, lado, orden, alreves, ocultos, w, h; } cf = { 0, 48, 0, 0, 0, 860, 560 };
static void ruta_cf(char *p, const char *n) { const char *x = getenv("XDG_CONFIG_HOME"); if (x && *x) snprintf(p, 900, "%.800s/cfilem/%s", x, n); else snprintf(p, 900, "%.600s/.config/cfilem/%s", hogar, n); }
static void lee_cf(void)
{
    char p[900], l[200]; ruta_cf(p, "config"); FILE *f = fopen(p, "r"); int n;
    while (f && fgets(l, sizeof l, f)) {
        if (sscanf(l, "lista=%d", &n) == 1) cf.lista = !!n;
        if (sscanf(l, "iconos=%d", &n) == 1 && n >= 32 && n <= 96) cf.lado = n;
        if (sscanf(l, "orden=%d", &n) == 1 && n >= 0 && n < 4) cf.orden = n;
        if (sscanf(l, "alreves=%d", &n) == 1) cf.alreves = !!n;
        if (sscanf(l, "ocultos=%d", &n) == 1) cf.ocultos = !!n;
        if (sscanf(l, "ventana=%dx%d", &cf.w, &cf.h) == 2) { if (cf.w < 420 || cf.w > 8000) cf.w = 860; if (cf.h < 260 || cf.h > 8000) cf.h = 560; }
    }
    if (f) fclose(f);
}
static void guarda_cf(void)
{
    char p[900]; ruta_cf(p, "config"); char d[900]; snprintf(d, sizeof d, "%s", p); padre_de(d); haz_dirs(d, 0755); FILE *f = fopen(p, "w"); if (!f) return;
    fprintf(f, "lista=%d\niconos=%d\norden=%d\nalreves=%d\nocultos=%d\nventana=%dx%d\n", cf.lista, cf.lado, cf.orden, cf.alreves, cf.ocultos, cf.w, cf.h); fclose(f);
}

static wint_t llano(wint_t c)                           /* para ordenar y buscar: sin mayusculas ni acentos */
{
    static const wchar_t A[] = L"áàäâãéèëêíìïîóòöôõúùüûñç", B[] = L"aaaaaeeeeiiiiooooouuuunc"; c = towlower(c); const wchar_t *p = c > 127 ? wcschr(A, (wchar_t)c) : NULL; return p ? (wint_t)B[p - A] : c;
}
static void llana(const char *s, char *o, size_t max) { mbstate_t m = { 0 }; size_t k = 0; while (*s && k + 8 < max) { wchar_t c; size_t n = mbrtowc(&c, s, 8, &m); if (n == 0 || n > 8) { memset(&m, 0, sizeof m); o[k++] = *s++; continue; } s += n; mbstate_t q = { 0 }; size_t z = wcrtomb(o + k, (wchar_t)llano((wint_t)c), &q); if (z < 8) k += z; } o[k] = 0; }

static int cmp(const void *a_, const void *b_)
{
    const Arch *a = a_, *b = b_; int r = 0; char x[600], y[600];
    if (escritorio && !a->icapp != !b->icapp) return a->icapp ? -1 : 1;         /* los programas van primero */
    if (a->dir != b->dir) return b->dir - a->dir;
    if (cf.orden == 1) r = a->fecha < b->fecha ? 1 : a->fecha > b->fecha ? -1 : 0;
    if (cf.orden == 2) r = a->tam < b->tam ? 1 : a->tam > b->tam ? -1 : 0;
    if (cf.orden == 3) r = strcmp(a->ic, b->ic);
    if (!r) { llana(a->ver, x, sizeof x); llana(b->ver, y, sizeof y); r = strverscmp(x, y); if (!r) r = strcmp(a->nom, b->nom); }
    return cf.alreves ? -r : r;
}

static void suelta_a(Arch *a) { free(a->nom); free(a->ruta); free(a->ver); free(a->p.px); free(a->icapp); if (a->ap) { free(a->ap->px); free(a->ap); } }
static void vacia(void) { for (int i = 0; i < nar; i++) suelta_a(&ar[i]); free(ar); ar = NULL; nar = 0; }

static int lanzador_ok(const Arch *a)                   /* un acceso directo de confianza: tiene permiso de ejecutarse, o es del sistema */
{
    struct stat s; if (stat(a->ruta, &s)) return 0;
    return (s.st_mode & 0111) || (!s.st_uid && geteuid() && !(s.st_mode & 022));
}

static void llena(Arch *a, const char *dir, const char *nom)
{
    char p[PATH_MAX]; struct stat s, t; memset(a, 0, sizeof *a); une(p, dir, nom); a->nom = dup_s(nom); a->ruta = dup_s(p); a->ver = dup_s(nom); a->ic = "archivo"; a->mime = "application/octet-stream"; a->vivo = 1;
    if (lstat(p, &s)) { a->roto = 1; a->ic = "roto"; return; }
    a->enlace = S_ISLNK(s.st_mode); if (a->enlace) { if (stat(p, &t)) { a->roto = 1; a->ic = "roto"; } else s = t; }
    a->tam = s.st_size; a->fecha = s.st_mtime; a->modo = s.st_mode; a->noleo = access(p, S_ISDIR(s.st_mode) ? R_OK | X_OK : R_OK) != 0;
    if (a->roto) return;
    if (S_ISDIR(s.st_mode)) { a->dir = 1; a->tam = -1; a->ic = "carpeta"; a->mime = "inode/directory"; for (int i = 0; i < 7; i++) if (esp[i][0] && !strcmp(p, esp[i])) a->ic = IESP[i]; return; }
    if (!S_ISREG(s.st_mode)) { a->ic = S_ISBLK(s.st_mode) ? "disco" : "ajustes"; return; }
    que_tipo(p, nom, s.st_mode, &a->ic, &a->mime);
    if (!strcmp(a->mime, "application/x-desktop")) {
        static App d;                                   /* los accesos directos se ven con su nombre y su icono */
        if (lee_desktop(p, &d) && lanzador_ok(a)) { free(a->ver); a->ver = dup_s(d.nom); if (d.icono[0]) a->icapp = dup_s(d.icono); }
    }
}

static int lee_dir(const char *dir, const char *filtro)
{
    DIR *d = opendir(dir); struct dirent *e; char f[300] = "", n[600]; int cap = nar;
    if (!d) return errno ? errno : EIO;
    if (filtro && *filtro) llana(filtro, f, sizeof f);
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (e->d_name[0] == '.' && !(cf.ocultos && !escritorio)) || !strncmp(e->d_name, ".cfilem-", 8)) continue;
        if (*f) { llana(e->d_name, n, sizeof n); if (!strstr(n, f)) continue; }
        if (nar == cap) ar = realloc(ar, sizeof(Arch) * (size_t)(cap = cap * 2 + 64));
        llena(&ar[nar++], dir, e->d_name);
    }
    closedir(d); return 0;
}

/* ---------------------------------------------------------------- textos */
static const char *tam_s(long long n, char *b) { static const char *u[] = { "bytes", "KB", "MB", "GB", "TB" }; double v = (double)n; int i = 0; while (v >= 1000 && i < 4) v /= 1024, i++; if (n < 0) strcpy(b, "?"); else if (!i) sprintf(b, "%lld %s", n, n == 1 ? "byte" : u[0]); else sprintf(b, v < 10 ? "%.1f %s" : "%.0f %s", v, u[i]); return b; }
static const char *fecha_s(time_t t, char *b) { static const char *m[] = { "ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic" }; struct tm x; localtime_r(&t, &x); sprintf(b, "%d %s %d, %02d:%02d", x.tm_mday, m[x.tm_mon], x.tm_year + 1900, x.tm_hour, x.tm_min); return b; }
static const char *tipo_s(const Arch *a)
{
    static const char *const N[][2] = { { "archivo", "Archivo" }, { "texto", "Texto" }, { "codigo", "Código" }, { "script", "Script" }, { "imagen", "Imagen" }, { "audio", "Audio" }, { "video", "Video" }, { "pdf", "PDF" }, { "comprimido", "Comprimido" }, { "documento", "Documento" }, { "hoja", "Hoja de cálculo" }, { "presentacion", "Presentación" }, { "web", "Página web" }, { "letra", "Tipo de letra" }, { "ajustes", "Configuración" }, { "roto", "Enlace roto" }, { "programa", "Programa" }, { "paquete", "Paquete" }, { "iso", "Imagen de disco" }, { "disco", "Disco" } };
    if (a->dir) return "Carpeta";
    for (unsigned i = 0; i < sizeof N / sizeof *N; i++) if (!strcmp(N[i][0], a->ic)) return N[i][1];
    return "Archivo";
}

/* parte un nombre en dos renglones; b queda vacio si cabe en uno */
static void parte(const char *s, int w, char *a, char *b)
{
    int n = (int)strlen(s), k = 0, corte_ = 0; b[0] = 0;
    if (ancho_t(fu, s, n) <= w) { snprintf(a, 300, "%s", s); return; }
    while (s[k]) { int q = k + 1; while (((unsigned char)s[q] & 0xC0) == 0x80) q++; if (ancho_t(fu, s, q) > w) break; k = q; if (strchr(" _-.", s[k - 1])) corte_ = k; }
    if (corte_ * 2 > k) k = corte_;
    if (k < 1) k = 1;
    if (k > 298) k = 298;
    memcpy(a, s, (size_t)k); a[k] = 0; while (s[k] == ' ') k++;
    snprintf(b, 300, "%.299s", s + k);
}

/* ---------------------------------------------------------------- abrir */
static void hijo(void) { close(ConnectionNumber(dpy)); setsid(); signal(SIGPIPE, SIG_DFL); signal(SIGCHLD, SIG_DFL); }
static void corre(char **v, const char *dir) { if (!fork()) { hijo(); if (dir && chdir(dir)) { } int n = open("/dev/null", O_RDWR); if (n >= 0) dup2(n, 0); execvp(v[0], v); _exit(127); } }
static int instalado(const char *n) { char p[1200]; const char *e = getenv("PATH"); if (strchr(n, '/')) return !access(n, X_OK); while (e && *e) { size_t k = strcspn(e, ":"); snprintf(p, sizeof p, "%.*s/%.200s", (int)(k > 900 ? 900 : k), e, n); if (!access(p, X_OK)) return 1; e += k; if (*e) e++; } return 0; }

static void en_terminal(char **v, const char *dir)
{
    static const char *t[] = { "cterminal", "xterm", "lxterminal", "xfce4-terminal" }; char *x[70], q[8000]; int k = 0, i = 0, n = 0;
    while (i < 4 && !instalado(t[i])) i++;
    if (i == 4) { avisa(win, "CFileM", "No encontré ninguna terminal.", "Instala cterminal o xterm."); return; }
    x[n++] = (char *)t[i];
    if (v && i < 2) { x[n++] = "-e"; for (; *v && n < 68; v++) x[n++] = *v; }
    else if (v) { x[n++] = "-e"; for (; *v; v++) { q[k++] = '\''; for (char *s = *v; *s && k < 7900; s++) if (*s == '\'') { memcpy(q + k, "'\\''", 4); k += 4; } else q[k++] = *s; q[k++] = '\''; q[k++] = ' '; } q[k] = 0; x[n++] = q; }
    x[n] = NULL; corre(x, dir);
}

/* Exec= de un .desktop -> argumentos; los archivos entran como argumentos aparte, nunca por el shell */
static void corre_app(const App *a, char **f, int nf, const char *dir)
{
    static char b[9000]; char *v[600]; int n = 0, k = 0, puso = 0;
    for (const char *s = a->exec; *s && n < 60; ) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (s[0] == '%' && s[1] && (!s[2] || s[2] == ' ')) {
            char c = s[1]; s += 2;
            if (strchr("fFuU", c)) { puso = 1; for (int i = 0; i < nf && n < 590 && (i < 1 || c == 'F' || c == 'U'); i++) v[n++] = f[i]; }
            else if (c == 'c') v[n++] = (char *)a->nom;
            else if (c == 'k') v[n++] = (char *)a->ruta;
            else if (c == 'i' && a->icono[0]) { v[n++] = "--icon"; v[n++] = (char *)a->icono; }
            continue;
        }
        v[n++] = b + k; char q = 0;
        for (; *s && (q || (*s != ' ' && *s != '\t')) && k < 8900; s++) {
            if (q) { if (*s == q) q = 0; else if (q == '"' && *s == '\\' && s[1] && strchr("\"\\$`", s[1])) b[k++] = *++s; else b[k++] = *s; continue; }
            if (*s == '"' || *s == '\'') q = *s;
            else if (*s == '\\' && s[1]) b[k++] = *++s;
            else if (*s == '%' && s[1] == '%') b[k++] = '%', s++;
            else if (*s == '%' && s[1] && strchr("fFuU", s[1])) { s++; puso = 1; if (nf && strlen(f[0]) + (size_t)k < 8900) { strcpy(b + k, f[0]); k += (int)strlen(f[0]); } }
            else b[k++] = *s;
        }
        b[k++] = 0;
    }
    if (nf && !puso) v[n++] = f[0];
    v[n] = NULL; if (!n) return;
    if (!a->term && !instalado(v[0])) { char m[300]; snprintf(m, sizeof m, "No está instalado: %.200s", v[0]); avisa(win, "No se pudo abrir", m, NULL); return; }
    if (a->term) en_terminal(v, dir); else corre(v, dir);
    if ((a->ruta[0] == '/') && nf && (!puso || strstr(a->exec, "%f") || strstr(a->exec, "%u"))) for (int i = 1; i < nf; i++) corre_app(a, f + i, 1, dir);
}

static void ventana(const char *dir) { char *v[] = { (char *)yo, (char *)dir, NULL }; corre(v, NULL); }
static void ve_a(const char *dir, int guarda);
static void dir_de(const Arch *a, char *o) { snprintf(o, PATH_MAX, "%s", a->ruta); padre_de(o); }

static void otro_comando(char **f, int nf, const char *dir)
{
    static Linea l; const char *t[] = { "¿Con qué programa lo abro?", "Escribe su nombre, por ejemplo:  mpv" }, *b[] = { "Abrir", "Cancelar" }; App a;
    if (dialogo(win, "Abrir con", NULL, t, 2, &l, b, 2, 0) || !l.s[0]) return;
    memset(&a, 0, sizeof a); snprintf(a.exec, sizeof a.exec, "%.490s %%F", l.s); corre_app(&a, f, nf, dir);
}

static void abre_arch(Arch *a)
{
    char d[PATH_MAX], *f[2] = { a->ruta, NULL }; dir_de(a, d); static App x; int o[30]; char m[400];
    if (a->roto) { char l[PATH_MAX] = ""; ssize_t n = readlink(a->ruta, l, sizeof l - 1); if (n > 0) l[n] = 0; snprintf(m, sizeof m, "Apunta a algo que ya no existe: %.300s", l); avisa(win, "Enlace roto", m, NULL); return; }
    if (a->dir) { if (escritorio) ventana(a->ruta); else { snprintf(d, sizeof d, "%s", a->ruta); ve_a(d, 1); } return; }
    if (!strcmp(a->mime, "application/x-desktop") && lee_desktop(a->ruta, &x)) {
        if (!lanzador_ok(a)) {
            const char *l[] = { "¿Confías en este acceso directo?", "Al abrirlo va a ejecutar esto en tu computadora:", x.exec }, *b[] = { "Confiar y abrir", "Cancelar" };
            if (dialogo(win, "Acceso directo", ico("programa", 64), l, 3, NULL, b, 2, 1)) return;
            chmod(a->ruta, (a->modo & 07777) | 0100);
        }
        corre_app(&x, NULL, 0, hogar); return;
    }
    if (!strcmp(a->mime, "application/x-carlos-cpk")) {
        snprintf(m, sizeof m, "%.200s", a->nom); const char *l[] = { "Es un paquete de CarlOS", m, "Los paquetes se instalan desde el repo, con:  sudo cpkgs -S NOMBRE" }, *b[] = { "Aceptar" };
        dialogo(win, "Paquete", ico("paquete", 64), l, 3, NULL, b, 1, 0); return;
    }
    if ((a->modo & 0111) && (!strcmp(a->mime, "application/x-executable") || !strcmp(a->mime, "application/x-shellscript") || !strcmp(a->mime, "text/x-python") || !strcmp(a->mime, "application/x-ruby"))) {
        snprintf(m, sizeof m, "%.200s es un programa. ¿Qué hago?", a->nom); const char *l[] = { m }, *b[] = { "Ejecutar", "En la terminal", "Abrir como texto", "Cancelar" }; int elf = !strcmp(a->mime, "application/x-executable");
        int r = dialogo(win, "Programa", ico("programa", 64), l, 1, NULL, b, 4, 0);
        if (r == 0) corre(f, d);
        if (r == 1) { char *v[] = { "sh", "-c", "\"$0\"; printf '\\n[Enter para cerrar] '; read x", a->ruta, NULL }; en_terminal(v, d); }
        if (r != 2 || elf) return;
    }
    int n = abre_con(a->mime, o, 30);
    if (n) { corre_app(&apps[o[0]], f, 1, d); return; }
    if (es_texto(a->mime) || !strcmp(a->mime, "application/x-shellscript")) { static const char *e[] = { "mousepad", "geany", "gedit", "xed", "leafpad" }; for (int i = 0; i < 5; i++) if (instalado(e[i])) { char *v[] = { (char *)e[i], a->ruta, NULL }; corre(v, d); return; } char *v[] = { instalado("nano") ? "nano" : "vi", a->ruta, NULL }; en_terminal(v, d); return; }
    snprintf(m, sizeof m, "%.200s", a->nom); const char *l[] = { "No hay ningún programa para abrir este archivo", m, a->mime }, *b[] = { "Elegir programa...", "Cancelar" };
    if (dialogo(win, "Abrir", ico(a->ic, 64), l, 3, NULL, b, 2, 0) == 0) otro_comando(f, 1, d);
}

/* ---------------------------------------------------------------- lo elegido */
static int cuantos(void) { int n = 0; for (int i = 0; i < nar; i++) n += ar[i].sel; return n; }
static int primero(void) { for (int i = 0; i < nar; i++) if (ar[i].sel) return i; return -1; }
static char **elegidos(int *n) { char **v = calloc((size_t)nar + 1, sizeof *v); *n = 0; for (int i = 0; i < nar; i++) if (ar[i].sel) v[(*n)++] = dup_s(ar[i].ruta); return v; }
static void suelta_v(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }
static void elige_todo(int s) { for (int i = 0; i < nar; i++) ar[i].sel = s; repinta = 1; }

/* ---------------------------------------------------------------- trabajos */
static void empieza(int que, Par *p, int n)
{
    if (!n) return;
    if (nob == 8) { avisa(win, "CFileM", "Ya hay ocho trabajos a la vez. Espera a que acabe alguno.", NULL); return; }
    struct Obra *o = &ob[nob]; memset(o, 0, sizeof *o); o->que = que; o->pid = obra(que, p, n, &o->fd); o->ini = ms();
    if (o->pid < 0) { avisa(win, "CFileM", "No pude empezar el trabajo.", strerror(errno)); return; }
    nob++; repinta = 1;
}
static void suelta_p(Par *p, int n) { for (int i = 0; i < n; i++) { free(p[i].de); free(p[i].a); } free(p); }

/* copia o mueve rutas a dir, preguntando si algo ya existe */
static void lleva(char **v, int n, const char *dir, int mover)
{
    Par *p = calloc((size_t)n + 1, sizeof *p); int k = 0, hay = 0, modo = 0; struct stat s, d, t; char b[PATH_MAX], ult[300] = "", real_[PATH_MAX], rd[PATH_MAX];
    if (stat(dir, &d) || !S_ISDIR(d.st_mode)) { avisa(win, "CFileM", "Esa carpeta ya no existe.", dir); free(p); return; }
    if (access(dir, W_OK)) { avisa(win, "CFileM", "No tienes permiso para escribir en:", dir); free(p); return; }
    if (es_papelera(dir)) { if (mover) { for (int i = 0; i < n; i++) p[k++].de = dup_s(v[i]); empieza(TIRA, p, k); } suelta_p(p, k); return; }
    for (int i = 0; i < n; i++) { une(b, dir, base_n(v[i])); if (!lstat(b, &s) && !lstat(v[i], &t) && (s.st_ino != t.st_ino || s.st_dev != t.st_dev)) { hay++; snprintf(ult, sizeof ult, "%.250s", base_n(v[i])); } }
    if (hay) {
        char m[400]; if (hay == 1) snprintf(m, sizeof m, "Ya hay algo que se llama: %s", ult); else snprintf(m, sizeof m, "Ya hay %d con el mismo nombre", hay);
        const char *l[] = { m, "¿Qué hago con lo repetido? (las carpetas se juntan)" }, *bo[] = { "Guardar los dos", "Reemplazar", "Saltar", "Cancelar" };
        modo = dialogo(win, mover ? "Mover" : "Copiar", ico("archivo", 64), l, 2, NULL, bo, 4, 0); if (modo < 0 || modo == 3) { free(p); return; }
    }
    if (!realpath(dir, rd)) snprintf(rd, sizeof rd, "%s", dir);
    for (int i = 0; i < n; i++) {
        une(b, dir, base_n(v[i])); if (lstat(v[i], &t)) continue;
        int ya = !lstat(b, &s), mismo = ya && s.st_ino == t.st_ino && s.st_dev == t.st_dev;
        if (mismo && mover) continue;
        if (S_ISDIR(t.st_mode) && realpath(v[i], real_)) { size_t q = strlen(real_); if (!strncmp(rd, real_, q) && (!rd[q] || rd[q] == '/')) { if (!mismo || rd[q]) { avisa(win, "CFileM", "No se puede meter una carpeta dentro de sí misma:", base_n(v[i])); continue; } if (!strcmp(rd, real_)) continue; } }
        if (ya && !mismo && modo == 2) continue;
        if (mismo || (ya && modo == 0)) nombre_libre(dir, base_n(v[i]), b, sizeof b);
        p[k].de = dup_s(v[i]); p[k].a = dup_s(b); p[k++].pisa = ya && !mismo && modo == 1;
    }
    empieza(mover ? MUEVE : COPIA, p, k); suelta_p(p, k);
}

static void borra_sel(int de_veras)
{
    int n; char **v = elegidos(&n), m[400]; if (!n) { free(v); return; }
    if (!escritorio && es_papelera(aqui)) de_veras = 1;
    if (de_veras) {
        if (n == 1) snprintf(m, sizeof m, "¿Borrar para siempre %.250s?", base_n(v[0])); else snprintf(m, sizeof m, "¿Borrar para siempre estos %d elementos?", n);
        const char *l[] = { m, "Esto no se puede deshacer." }, *b[] = { "Borrar", "Cancelar" };
        if (dialogo(win, "Borrar", ico("papelera", 64), l, 2, NULL, b, 2, 1)) { suelta_v(v, n); return; }
    }
    Par *p = calloc((size_t)n, sizeof *p); for (int i = 0; i < n; i++) p[i].de = v[i];
    empieza(de_veras ? BORRA : TIRA, p, n);
    if (de_veras && es_papelera(v[0])) for (int i = 0; i < n; i++) { char f[PATH_MAX]; snprintf(f, sizeof f, "%.500s/../info/%.300s.trashinfo", esp[7], base_n(v[i])); char q[PATH_MAX]; snprintf(q, sizeof q, "%s", v[i]); padre_de(q); if (!strcmp(q, esp[7])) unlink(f); }
    free(p); suelta_v(v, n);
}

static void vacia_papelera(void)
{
    const char *l[] = { "¿Vaciar la papelera?", "Todo lo que tiene se borra para siempre." }, *b[] = { "Vaciar", "Cancelar" }; char d[2][PATH_MAX]; Par *p = NULL; int n = 0;
    if (dialogo(win, "Papelera", ico("papelera-llena", 64), l, 2, NULL, b, 2, 1)) return;
    snprintf(d[0], PATH_MAX, "%s", esp[7]); snprintf(d[1], PATH_MAX, "%.500s/../info", esp[7]);
    for (int i = 0; i < 2; i++) { DIR *q = opendir(d[i]); struct dirent *e; char r[PATH_MAX]; while (q && (e = readdir(q))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { une(r, d[i], e->d_name); p = realloc(p, sizeof *p * (size_t)(n + 1)); p[n++] = (Par){ dup_s(r), NULL, 0 }; } if (q) closedir(q); }
    empieza(BORRA, p, n); suelta_p(p, n);
}
static int papelera_llena(void) { DIR *d = opendir(esp[7]); struct dirent *e; int n = 0; while (d && !n && (e = readdir(d))) n = strcmp(e->d_name, ".") && strcmp(e->d_name, ".."); if (d) closedir(d); return n; }

static void restaura(void)                              /* de la papelera a donde estaba */
{
    int n; char **v = elegidos(&n);
    for (int i = 0; i < n; i++) {
        char f[PATH_MAX], l[PATH_MAX * 3], o[PATH_MAX] = "", d[PATH_MAX], b[PATH_MAX]; snprintf(f, sizeof f, "%.500s/../info/%.300s.trashinfo", esp[7], base_n(v[i]));
        FILE *q = fopen(f, "r"); while (q && fgets(l, sizeof l, q)) if (!strncmp(l, "Path=", 5)) { l[strcspn(l, "\r\n")] = 0; decodifica(l + 5); snprintf(o, sizeof o, "%s", l + 5); }
        if (q) fclose(q);
        if (o[0] != '/') { avisa(win, "Restaurar", "No sé de dónde venía:", base_n(v[i])); continue; }
        snprintf(d, sizeof d, "%s", o); padre_de(d); haz_dirs(d, 0755); nombre_libre(d, base_n(o), b, sizeof b); Par p = { v[i], b, 0 }; empieza(MUEVE, &p, 1); unlink(f);
    }
    suelta_v(v, n);
}

static int nombre_malo(const char *s) { return !*s || strchr(s, '/') || !strcmp(s, ".") || !strcmp(s, "..") || strlen(s) > 250; }
static void renombra(void)
{
    int i = primero(); if (i < 0) return;
    Linea l; char *v = dup_s(ar[i].ruta), d[PATH_MAX], b[PATH_MAX]; const char *t[] = { "Nombre nuevo:" }, *bo[] = { "Cambiar", "Cancelar" }; lin_pon(&l, ar[i].nom); struct stat s;
    const char *e = ar[i].dir ? NULL : strrchr(l.s, '.'); if (e && e != l.s) l.c = (int)(e - l.s);             /* se elige sin la extension */
    snprintf(d, sizeof d, "%s", v); padre_de(d);
    while (!dialogo(win, "Cambiar nombre", NULL, t, 1, &l, bo, 2, 0)) {
        if (nombre_malo(l.s)) { avisa(win, "Cambiar nombre", "Ese nombre no se puede usar.", "No puede ir vacío ni llevar /"); continue; }
        une(b, d, l.s); if (!strcmp(b, v)) break;
        if (!lstat(b, &s)) { avisa(win, "Cambiar nombre", "Ya hay algo con ese nombre:", l.s); continue; }
        if (rename(v, b)) avisa(win, "Cambiar nombre", "No se pudo:", err_es(errno));
        break;
    }
    free(v); releer = 1;
}

static void crea(const char *dir, int carpeta)
{
    Linea l; const char *t[] = { carpeta ? "Nombre de la carpeta:" : "Nombre del archivo:" }, *b[] = { "Crear", "Cancelar" }; char p[PATH_MAX]; nombre_libre(dir, carpeta ? "Carpeta nueva" : "Archivo nuevo.txt", p, sizeof p); lin_pon(&l, base_n(p)); if (!carpeta && strrchr(l.s, '.')) l.c = (int)(strrchr(l.s, '.') - l.s);
    while (!dialogo(win, carpeta ? "Carpeta nueva" : "Archivo nuevo", ico(carpeta ? "carpeta" : "texto", 64), t, 1, &l, b, 2, 0)) {
        if (nombre_malo(l.s)) { avisa(win, "CFileM", "Ese nombre no se puede usar.", "No puede ir vacío ni llevar /"); continue; }
        une(p, dir, l.s); int f = carpeta ? mkdir(p, 0777) : open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (f < 0) { avisa(win, "CFileM", "No se pudo crear:", err_es(errno)); if (errno == EEXIST) continue; } else if (!carpeta) close(f);
        break;
    }
    releer = 1;
}

static void suma_t(const char *p, long long *b, int *n, long lim) { struct stat s; if (ms() > lim || lstat(p, &s)) return; (*n)++; if (S_ISREG(s.st_mode)) *b += s.st_size; if (!S_ISDIR(s.st_mode)) return; DIR *d = opendir(p); struct dirent *e; char q[PATH_MAX]; while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && snprintf(q, sizeof q, "%s/%s", p, e->d_name) < (int)sizeof q) suma_t(q, b, n, lim); if (d) closedir(d); }

static void propiedades(void)
{
    int k = cuantos(), i = primero(), n = 0, c = 0; long long t = 0; long lim = ms() + 1500; char l[8][500], a[40], b[60]; const char *v[8]; if (!k) return;
    for (int j = 0; j < nar; j++) if (ar[j].sel) suma_t(ar[j].ruta, &t, &c, lim);
    const char *mas = ms() > lim ? "más de " : "";
    if (k > 1) { snprintf(l[n++], 500, "%d elementos", k); snprintf(l[n++], 500, "Tamaño: %s%s en %d archivos y carpetas", mas, tam_s(t, a), c); }
    else {
        Arch *x = &ar[i]; struct passwd *u; struct stat s; char lk[300] = ""; if (lstat(x->ruta, &s)) return;
        if (x->enlace) { ssize_t q = readlink(x->ruta, lk, sizeof lk - 1); lk[q > 0 ? q : 0] = 0; if (stat(x->ruta, &s)) { } }
        u = getpwuid(s.st_uid); snprintf(l[n++], 500, "%.400s", x->nom); snprintf(l[n++], 500, "Tipo: %s  (%s)", tipo_s(x), x->mime);
        if (x->enlace) snprintf(l[n++], 500, "Enlace a: %s", lk);
        if (x->dir) snprintf(l[n++], 500, "Tamaño: %s%s en %d archivos y carpetas", mas, tam_s(t, a), c - 1); else snprintf(l[n++], 500, "Tamaño: %s  (%lld bytes)", tam_s((long long)s.st_size, a), (long long)s.st_size);
        snprintf(l[n++], 500, "Modificado: %s", fecha_s(s.st_mtime, b)); snprintf(l[n++], 500, "Dueño: %s", u ? u->pw_name : "?");
        char pm[10]; for (int q = 0; q < 9; q++) pm[q] = s.st_mode >> (8 - q) & 1 ? "rwxrwxrwx"[q] : '-'; pm[9] = 0; snprintf(l[n++], 500, "Permisos: %s  (%03o)", pm, (unsigned)s.st_mode & 0777);
        for (int q = 0; q < n; q++) v[q] = l[q];
        if (!x->dir && !x->roto) {
            int ej = !!(s.st_mode & 0100); const char *bo[] = { "Aceptar", ej ? "Quitar permiso de ejecutar" : "Dejar que se ejecute" }; char *r = dup_s(x->ruta);
            if (dialogo(win, "Propiedades", x->p.px && x->p.w <= 64 ? &x->p : ico(x->ic, 64), v, n, NULL, bo, 2, 0) == 1 && chmod(r, (s.st_mode & 07777 & ~(ej ? 0111u : 0u)) | (ej ? 0 : (s.st_mode & 0444) >> 2))) avisa(win, "Propiedades", "No se pudo cambiar:", err_es(errno));
            free(r); releer = 1; return;
        }
    }
    for (int q = 0; q < n; q++) v[q] = l[q];
    const char *bo[] = { "Aceptar" }; dialogo(win, "Propiedades", ico(k > 1 ? "archivo" : ar[i].ic, 64), v, n, NULL, bo, 1, 0);
}

/* ---------------------------------------------------------------- copiar y pegar (tambien con otros programas) */
static void a_corte(int mover)
{
    int n; char **v = elegidos(&n); size_t k = 1; if (!n) { free(v); return; }
    for (int i = 0; i < n; i++) k += strlen(v[i]) + 1;
    free(corte.s); corte.s = malloc(k); corte.s[0] = 0; char *q = corte.s; for (int i = 0; i < n; i++) q += sprintf(q, i ? "\n%s" : "%s", v[i]);
    corte.mover = mover; suelta_v(v, n); XSetSelectionOwner(dpy, A_clip, win, CurrentTime); repinta = 1;
}

static char *uris(const char *l, int gnome, int mover)  /* rutas -> file://... */
{
    size_t cap = strlen(l) * 3 + 64, k = 0; for (const char *q = l; (q = strchr(q, '\n')); q++) cap += 12;
    char *o = malloc(cap + 40), *c = dup_s(l), *g = c, *s; if (gnome) k += (size_t)sprintf(o, mover ? "cut" : "copy");
    while ((s = strsep(&g, "\n"))) { if (!*s) continue; k += (size_t)sprintf(o + k, gnome ? "\nfile://" : "file://"); codifica(s, o + k, cap - k); k += strlen(o + k); if (!gnome) k += (size_t)sprintf(o + k, "\r\n"); }
    o[k] = 0; free(c); return o;
}

/* lo que llega: uri-list, o copy/cut + uris. Devuelve cuantas rutas */
static int de_uris(char *d, char ***v, int *mover)
{
    int n = 0; char *s; *v = NULL;
    while ((s = strsep(&d, "\r\n"))) {
        if (!strcmp(s, "cut")) { *mover = 1; continue; }
        if (!strncmp(s, "file://", 7)) { s += 7; if (*s != '/') { s = strchr(s, '/'); if (!s) continue; } decodifica(s); } else if (*s != '/') continue;
        *v = realloc(*v, sizeof(char *) * (size_t)(n + 1)); (*v)[n++] = dup_s(s);
    }
    return n;
}

static void sirve(XSelectionRequestEvent *r, const char *rutas, int mover)
{
    XSelectionEvent n = { .type = SelectionNotify, .requestor = r->requestor, .selection = r->selection, .target = r->target, .time = r->time, .property = None }; Atom p = r->property ? r->property : r->target;
    if (r->target == A_targets) { Atom l[] = { A_targets, A_uri, A_gnome, A_utf8 }; XChangeProperty(dpy, r->requestor, p, XA_ATOM, 32, PropModeReplace, (unsigned char *)l, 4); n.property = p; }
    else if (rutas && (r->target == A_uri || r->target == A_gnome || r->target == A_utf8 || r->target == XA_STRING)) { char *s = r->target == A_uri ? uris(rutas, 0, 0) : r->target == A_gnome ? uris(rutas, 1, mover) : dup_s(rutas); XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (unsigned char *)s, (int)strlen(s)); free(s); n.property = p; }
    XSendEvent(dpy, r->requestor, False, 0, (XEvent *)&n);
}

static char *toma_dato(Window w, Atom prop) { Atom t; int f; unsigned long n, b; unsigned char *d = NULL; char *r = NULL; if (XGetWindowProperty(dpy, w, prop, 0, 1 << 24, True, AnyPropertyType, &t, &f, &n, &b, &d) == Success && d) { if (f == 8 && n) { r = malloc(n + 1); memcpy(r, d, n); r[n] = 0; } XFree(d); } return r; }
static char pega_en[PATH_MAX]; static int pega_paso;
static void pide_pegar(const char *dir) { snprintf(pega_en, sizeof pega_en, "%s", dir); pega_paso = 1; XConvertSelection(dpy, A_clip, A_gnome, A_dato, win, CurrentTime); }
static int llego_pegar(XSelectionEvent *e)              /* 1 = ya acabo */
{
    char *d = e->property ? toma_dato(win, A_dato) : NULL, **v; int mover = 0, n = d ? de_uris(d, &v, &mover) : 0; free(d);
    if (!n && pega_paso == 1) { pega_paso = 2; XConvertSelection(dpy, A_clip, A_uri, A_dato, win, CurrentTime); return 0; }
    pega_paso = 0; if (!n) return 1;
    if (mover) { XSetSelectionOwner(dpy, A_clip, None, CurrentTime); free(corte.s); corte.s = NULL; }           /* lo cortado se pega una sola vez */
    lleva(v, n, pega_en, mover); suelta_v(v, n); return 1;
}

#include "arrastra.h"
#include "ventana.h"
#include "escritorio.h"

int main(int argc, char **argv)
{
    char d[PATH_MAX] = ""; int que = 0; struct stat s;                  /* 1 = escritorio, 2 = carpeta nueva, 3 = pegar */
    if (!setlocale(LC_ALL, "") || !strcmp(setlocale(LC_CTYPE, NULL), "C")) setlocale(LC_CTYPE, "C.UTF-8");
    setlocale(LC_NUMERIC, "C");
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "--escritorio")) que = 1;
        else if (!strcmp(a, "--nueva-carpeta")) que = 2;
        else if (!strcmp(a, "--pegar")) que = 3;
        else if (!strcmp(a, "--version")) { puts("cfilem " VERSION); return 0; }
        else if (!strncmp(a, "--", 2)) { printf("CFileM " VERSION " - el administrador de archivos de CarlOS\n\n  cfilem [CARPETA]\n  cfilem --escritorio\n  cfilem --nueva-carpeta CARPETA\n  cfilem --pegar CARPETA\n"); return strcmp(a, "--help"); }
        else { if (!strncmp(a, "file://", 7)) { a += 7; decodifica(a); } snprintf(d, sizeof d, "%s", a); }
    }
    signal(SIGPIPE, SIG_IGN); carpetas(); lee_cf();
    const char *e = getenv("CFILEM_ICONOS"); snprintf(dir_iconos, sizeof dir_iconos, "%.590s", e ? e : "/usr/share/cfilem/iconos");
    abre_x(); abre_letras(); prepara_xdnd();
    A_clip = XInternAtom(dpy, "CLIPBOARD", False); A_targets = XInternAtom(dpy, "TARGETS", False); A_gnome = XInternAtom(dpy, "x-special/gnome-copied-files", False); A_uri = XInternAtom(dpy, "text/uri-list", False); A_dato = XInternAtom(dpy, "_CFILEM_DATO", False);
    inot = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (que == 1) return corre_escritorio();
    if (!strcmp(d, "escritorio")) snprintf(d, sizeof d, "%s", dir_escritorio());
    if (!*d) snprintf(d, sizeof d, "%s", hogar);
    char r[PATH_MAX]; if (realpath(d, r) && *d != '/') snprintf(d, sizeof d, "%s", r);
    if (!stat(d, &s) && !S_ISDIR(s.st_mode)) padre_de(d);               /* le dieron un archivo: abre su carpeta */
    if (que) return hace_uno(que, d);
    return corre_ventana(d);
}
