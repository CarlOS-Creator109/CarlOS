/* SPDX-License-Identifier: GPL-2.0-or-later
 * CWM - CarlOS Window Manager.  Gestor de ventanas desde cero, en C + Xlib.
 *
 * El nucleo maneja ventanas, la barra de arriba y el dock; el ESTILO son imagenes que dibuja
 * cwm-tema (Python + pygame).  Sin tema usa colores planos y sigue funcionando.
 * El fondo animado es otro programa (cwm-fondo) que CWM arranca y apaga solo.
 *
 * Controles y archivos de configuracion: README.md
 * Compilar: make
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <X11/Xft/Xft.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <ctype.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "apps.h"

#define VERSION "0.9"
#define MAXMENU 40
#define MAXDOCK 48
#define MAXPZ 12                        /* barras y docks en total */
#define MAXTAR 60                       /* ventanas que caben en una barra */
#define BARRA_V 48                      /* ancho de una barra parada */
#define ICONO 40                        /* lado de los iconos del dock */
#define ROLLO 11                        /* ancho de los rollitos de las orillas del dock */
#define PEST_W 64                       /* la pestana que queda cuando esta enrollado */
#define PEST_H 14

/* ---------------------------------------------------------------- tema */
typedef struct { Pixmap pm; int w, h; } Img;            /* mosaico opaco */
typedef struct { Picture p; int w, h; } Pic;            /* imagen con transparencia */

enum { B_CLOSE, B_MIN, B_MAX, NBTN };

static struct {
    int th, bs, lado, bw, btn, margin, menu_h, pad, barra_h, dock_h;
    unsigned long act_bg, ina_bg, act_text, ina_text, act_border, ina_border;
    unsigned long menu_bg, menu_sel, menu_text, menu_seltext, menu_border;
    unsigned long barra_bg, barra_text, barra_fg, dock_bg, dock_borde;       /* barra_fg: la letra de la barra; barra_text: la del dock y el panel */
    char fuente[100];
    Img tb_m[2], bs_m[2], bs_r[2], b[NBTN][2], triste[2], menu_bg_i, menu_sel_i, barra_i, dock_i, barra_v, dock_v;
    Pic logo, app, app_m, cara[3], en[5], poder;
} T = {
    .th = 22, .bs = 6, .lado = 4, .bw = 1, .btn = 14, .margin = 5, .menu_h = 22, .pad = 10, .barra_h = 24, .dock_h = 60,
    .act_bg = 0x2f9e5a, .ina_bg = 0x7d8c83, .act_text = 0xffffff, .ina_text = 0xdde6e0,
    .act_border = 0x1f6e3c, .ina_border = 0x5f6c64,
    .menu_bg = 0xf4f7f2, .menu_sel = 0x2f9e5a, .menu_text = 0x1c2a22, .menu_seltext = 0xffffff,
    .menu_border = 0x1f6e3c, .barra_bg = 0xe8efea, .barra_text = 0x1c2a22, .barra_fg = 1ul << 24, .dock_bg = 0xe8efea,
    .dock_borde = 0x8aa095, .fuente = "DejaVu Sans",
};

/* ---------------------------------------------------------------- estado */
typedef struct Client {
    Window win, frame;
    int x, y, cw, ch;                   /* x,y = marco; cw,ch = tamano del cliente */
    int ox, oy, ow, oh;                 /* posicion y tamano antes de maximizar */
    int iconic, max, full, nodeco;
    int minw, minh, maxw, maxh, basew, baseh, incw, inch, zona;
    char name[256], cls[128];
    Pic icon, mini;
    struct Client *next;
} Client;

typedef struct { int x, y, w, h; } Rect;
typedef struct { int x, y, w, h; char nombre[40]; } Mon;
typedef struct { char label[64], cmd[256], bin[64]; Pic icon; } Lanzador;
typedef struct { int x; Lanzador *l; Client *c; } DockItem;       /* sin l ni c = separador */

enum { P_BARRA, P_DOCK };
typedef struct {                        /* una barra o un dock; puede haber varios */
    int tipo, lado, m;                  /* lado = ARR, ABA, IZQ o DER; m = pantalla, -1 si no esta conectada */
    char nom[40];                       /* nombre de esa pantalla, o "principal" */
    Window w, sensor;
    Rect r;                             /* la franja que ocupa en su orilla */
    int hover, z_menu, z_fin, z_poder, nt, paso;        /* barra: zonas a lo largo, y un rectangulo por ventana */
    Client *t[MAXTAR];
    int n, largo, vis, alto, rollo, pest, orilla, era;  /* dock */
    long pest_hasta;                    /* cuando esconder la pestana (0 = nunca) */
    DockItem it[MAXDOCK];
} Pieza;

static Display *dpy;
static int scr, depth, sw, sh, wm_error, ncascade, nmon, n_menu_items, n_lanz, n_pz, editando, menu_ancla;
static Pieza pz[MAXPZ], *ed_enc;
static char tip_txt[300];
static Window root, tip;
static Visual *vis;
static GC gc;
static XftFont *font, *fontb, *fontg;
static Client *clients, *focused, *triste;          /* triste = el que tiene el mouse sobre cerrar */
static Cursor cur_norm, cur_move, cur_borde[16], cur_rollo[2], cur_pest[4];
enum { IZQ = 1, DER = 2, ARR = 4, ABA = 8 };             /* bordes; dos juntos = esquina */
static Mon mon[16];
static Rect libre[16];                  /* lo que dejan las barras y los docks en cada pantalla */
static int mprim, rr_base = -1, rr_cambio;
static unsigned long conectadas;
static struct { char barra[40], dock[40], nuevas[40], maximizar[40]; } cfg;    /* ~/.config/cwm/config */
static char **g_argv, tema_dir[1200];
static pid_t fondo_pid;
static struct { char label[64], cmd[256]; int sep; } menu_items[MAXMENU];
static Lanzador lanz[24];

enum { WM_PROTOCOLS, WM_DELETE_WINDOW, WM_TAKE_FOCUS, WM_STATE, UTF8_STRING, _MOTIF_WM_HINTS, NET_CHECK, NET_SUPPORTED,
       NET_NAME, NET_ICON, NET_TYPE, NET_DOCK, NET_DESKTOP, NET_SPLASH, NET_STATE, NET_FULL, NET_MAXV, NET_MAXH, NET_HIDDEN,
       NET_ACTIVE, NET_CLIENTS, NET_WORKAREA, NET_CLOSE, NET_MOVERESIZE, NET_NDESK, NET_CDESK, NET_EXTENTS, NATOMS };
static char *atom_names[NATOMS] = {
    "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "WM_STATE", "UTF8_STRING", "_MOTIF_WM_HINTS", "_NET_SUPPORTING_WM_CHECK",
    "_NET_SUPPORTED", "_NET_WM_NAME", "_NET_WM_ICON", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_DOCK",
    "_NET_WM_WINDOW_TYPE_DESKTOP", "_NET_WM_WINDOW_TYPE_SPLASH", "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN",
    "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ", "_NET_WM_STATE_HIDDEN", "_NET_ACTIVE_WINDOW",
    "_NET_CLIENT_LIST", "_NET_WORKAREA", "_NET_CLOSE_WINDOW", "_NET_WM_MOVERESIZE", "_NET_NUMBER_OF_DESKTOPS",
    "_NET_CURRENT_DESKTOP", "_NET_FRAME_EXTENTS" };
static Atom A[NATOMS];

static int xerr(Display *d, XErrorEvent *e) { (void)d; if (wm_error == 1 && e->error_code == BadAccess) wm_error = 2; return 0; }
static void die(const char *m) { fprintf(stderr, "cwm: %s\n", m); exit(1); }
static void draw_barra(void);
static Client *ventana_de(Lanzador *l);
static void arma_limpia(void);
static long ahora_ms(void);
static void draw_dock(void);
static void build_dock(void);

/* ---------------------------------------------------------------- utilidades */
static Client *by_win(Window w) { for (Client *c = clients; c; c = c->next) if (c->win == w) return c; return NULL; }
static Client *by_frame(Window w) { for (Client *c = clients; c; c = c->next) if (c->frame == w) return c; return NULL; }

static pid_t lanza(char *const argv[])
{
    pid_t p = fork();
    if (p == 0) {
        if (dpy) close(ConnectionNumber(dpy));
        signal(SIGCHLD, SIG_DFL);
        setsid();
        execvp(argv[0], argv);
        _exit(1);
    }
    return p;
}
static void spawn(const char *cmd) { char *a[] = { "sh", "-c", (char *)cmd, NULL }; lanza(a); }

static int en_path(const char *prog)
{
    const char *p = getenv("PATH");
    char f[600];
    while (p && *p) {
        size_t n = strcspn(p, ":");
        snprintf(f, sizeof f, "%.*s/%s", (int)n, p, prog);
        if (access(f, X_OK) == 0) return 1;
        p += n; if (*p) p++;
    }
    return 0;
}

/* el primero de la lista (separada por espacios) que este instalado */
static int primero_instalado(const char *lista, char *out, size_t n)
{
    char l[256]; snprintf(l, sizeof l, "%s", lista);
    for (char *s = strtok(l, " "); s; s = strtok(NULL, " ")) if (en_path(s)) { snprintf(out, n, "%s", s); return 1; }
    return 0;
}

static FILE *abre_config(const char *nombre)
{
    const char *h = getenv("HOME"), *x = getenv("CWM_CONFIG");
    char p[600];
    if (x) snprintf(p, sizeof p, "%s/%s", x, nombre);
    else snprintf(p, sizeof p, "%s/.config/cwm/%s", h ? h : "", nombre);
    return fopen(p, "r");
}

static unsigned long parse_color(const char *s) { return strtoul(s[0] == '#' ? s + 1 : s, NULL, 16) & 0xffffff; }

static void prop32(Window w, int prop, Atom tipo, const long *v, int n)
{
    XChangeProperty(dpy, w, A[prop], tipo, 32, PropModeReplace, (const unsigned char *)v, n);
}

static int tiene_atomo(Window w, int prop, Atom tipo, int cual)
{
    Atom t; int f, r = 0; unsigned long n, b; unsigned char *d = NULL;
    if (XGetWindowProperty(dpy, w, A[prop], 0, 32, False, tipo, &t, &f, &n, &b, &d) == Success && d) {
        if (f == 32) for (unsigned long i = 0; i < n; i++) if (((Atom *)d)[i] == A[cual]) r = 1;
        XFree(d);
    }
    return r;
}

/* ---------------------------------------------------------------- monitores */
static int mon_llamado(const char *n, int si_no)
{
    for (int i = 0; i < nmon; i++) if (n[0] && !strcmp(mon[i].nombre, n)) return i;
    return si_no;
}

static void lee_config(void)
{
    char l[200];
    memset(&cfg, 0, sizeof cfg);
    FILE *f = abre_config("config");
    while (f && fgets(l, sizeof l, f)) {
        sscanf(l, "barra=%39s", cfg.barra); sscanf(l, "dock=%39s", cfg.dock);
        sscanf(l, "nuevas=%39s", cfg.nuevas); sscanf(l, "maximizar=%39s", cfg.maximizar);
    }
    if (f) fclose(f);
}

static void lee_monitores(void)
{
    const char *e = getenv("CWM_MONITORES");            /* para pruebas: 800x600+0+0,640x480+800+0 */
    int ev, er, n = 0, k;
    nmon = mprim = 0;
    if (e) {
        Mon r;
        while (nmon < 16 && sscanf(e, "%dx%d+%d+%d%n", &r.w, &r.h, &r.x, &r.y, &k) == 4) {
            snprintf(r.nombre, sizeof r.nombre, "M%d", nmon + 1);
            mon[nmon++] = r; e += k; if (*e == ',') e++;
        }
    } else if (XRRQueryExtension(dpy, &ev, &er)) {
        XRRMonitorInfo *m = XRRGetMonitors(dpy, root, True, &n);
        for (int i = 0; m && i < n && nmon < 16; i++) {
            Mon r = { m[i].x, m[i].y, m[i].width, m[i].height, "" };
            if (r.w <= 0 || r.h <= 0) continue;
            char *a = m[i].name ? XGetAtomName(dpy, m[i].name) : NULL;
            if (a) { snprintf(r.nombre, sizeof r.nombre, "%s", a); XFree(a); }
            for (k = 0; k < nmon; k++) if (mon[k].x == r.x && mon[k].y == r.y) break;   /* duplicadas: cuentan como una */
            if (k < nmon) { if (m[i].primary) { mon[k] = r; mprim = k; } continue; }
            if (m[i].primary) mprim = nmon;
            mon[nmon++] = r;
        }
        if (m) XRRFreeMonitors(m);
    }
    if (!nmon) mon[nmon++] = (Mon){ 0, 0, sw, sh, "" };
}

static int mon_en(int x, int y)
{
    for (int i = 0; i < nmon; i++)
        if (x >= mon[i].x && x < mon[i].x + mon[i].w && y >= mon[i].y && y < mon[i].y + mon[i].h) return i;
    return mprim;
}

static Rect area(int m) { return libre[m]; }

/* donde cae una ventana maximizada: su pantalla, o todas si asi esta en la configuracion */
static Rect area_max(int m)
{
    Rect r = area(m);
    if (strcmp(cfg.maximizar, "todas")) return r;
    int x0 = r.x, x1 = r.x + r.w, y0 = r.y, y1 = r.y + r.h;
    for (int i = 0; i < nmon; i++) {
        Rect a = area(i);
        if (a.x < x0) x0 = a.x;
        if (a.x + a.w > x1) x1 = a.x + a.w;
        if (a.y > y0) y0 = a.y;
        if (a.y + a.h < y1) y1 = a.y + a.h;
    }
    return y1 - y0 < 200 ? r : (Rect){ x0, y0, x1 - x0, y1 - y0 };     /* una arriba de otra: no hay franja en comun */
}

/* ---------------------------------------------------------------- imagenes del tema */
static int en_navidad(void)             /* 24 nov - 2 ene, igual que el resto de CarlOS */
{
    const char *e = getenv("CWM_NAVIDAD");
    if (e) return *e == '1';
    time_t t = time(NULL); struct tm *m = localtime(&t);
    return (m->tm_mon == 10 && m->tm_mday >= 24) || m->tm_mon == 11 || (m->tm_mon == 0 && m->tm_mday <= 2);
}

static int prueba_tema(const char *d)
{
    char p[1400]; snprintf(p, sizeof p, "%s/tema.conf", d);
    if (access(p, R_OK)) return 0;
    snprintf(tema_dir, sizeof tema_dir, "%.1190s", d);
    return 1;
}

static void find_tema(void)
{
    const char *e = getenv("CWM_TEMA"), *h = getenv("HOME");
    char c[3][400], nav[1300]; int n = 0;
    if (e) snprintf(c[n++], 400, "%s", e);
    if (h) snprintf(c[n++], 400, "%s/.config/cwm/tema", h);
    snprintf(c[n++], 400, "/usr/share/cwm/tema");
    for (int i = 0; i < n; i++) {
        snprintf(nav, sizeof nav, "%s-navidad", c[i]);
        if ((en_navidad() && prueba_tema(nav)) || prueba_tema(c[i])) return;
    }
}

/* formato: "CIMG" w(u16 LE) h(u16 LE) y despues w*h*4 bytes B,G,R,A (alfa sin premultiplicar) */
static uint32_t *lee_raw(const char *name, int *w, int *h)
{
    char p[1300]; snprintf(p, sizeof p, "%s/%s.raw", tema_dir, name);
    FILE *f = tema_dir[0] ? fopen(p, "rb") : NULL;
    if (!f) return NULL;
    unsigned char hd[8]; uint32_t *buf = NULL;
    if (fread(hd, 1, 8, f) == 8 && !memcmp(hd, "CIMG", 4)) {
        *w = hd[4] | hd[5] << 8; *h = hd[6] | hd[7] << 8;
        size_t n = (size_t)*w * *h;
        if (n && *w <= 4096 && *h <= 4096 && (buf = malloc(n * 4)) && fread(buf, 4, n, f) != n) { free(buf); buf = NULL; }
    }
    fclose(f);
    return buf;
}

static Pixmap sube(uint32_t *buf, int w, int h, int prof)       /* se queda con buf */
{
    Pixmap pm = XCreatePixmap(dpy, root, w, h, prof);
    GC g = XCreateGC(dpy, pm, 0, NULL);
    XImage *xi = XCreateImage(dpy, vis, prof, ZPixmap, 0, (char *)buf, w, h, 32, 0);
    XPutImage(dpy, pm, g, xi, 0, 0, 0, 0, w, h);
    XDestroyImage(xi);                                          /* tambien libera buf */
    XFreeGC(dpy, g);
    return pm;
}

/* la misma imagen acostada: para barras y docks parados */
static Img load_girada(const char *name, int ancho)
{
    Img im = { 0, ancho, 8 }; int w, h;
    uint32_t *b = depth == 24 ? lee_raw(name, &w, &h) : NULL, *d;
    if (!b) return im;
    d = malloc((size_t)ancho * 8 * 4);
    for (int y = 0; y < 8; y++) for (int x = 0; x < ancho; x++) d[y * ancho + x] = b[(x * h / ancho) * w];
    free(b);
    im.pm = sube(d, ancho, 8, depth);
    return im;
}

static Img load_img(const char *name)
{
    Img im = { 0, 0, 0 };
    uint32_t *b = depth == 24 ? lee_raw(name, &im.w, &im.h) : NULL;
    if (b) im.pm = sube(b, im.w, im.h, depth);
    return im;
}

/* reduce (promediando) para que quepa en lado x lado, y premultiplica el alfa como pide XRender */
static Pic hace_pic(const uint32_t *s, int w, int h, int lado)
{
    int g = w > h ? w : h, dw = w, dh = h;
    if (g > lado) { dw = w * lado / g; dh = h * lado / g; if (dw < 1) dw = 1; if (dh < 1) dh = 1; }
    uint32_t *d = malloc((size_t)dw * dh * 4);
    for (int y = 0; y < dh; y++) for (int x = 0; x < dw; x++) {
        int x0 = x * w / dw, x1 = (x + 1) * w / dw, y0 = y * h / dh, y1 = (y + 1) * h / dh;
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        uint64_t a = 0, r = 0, gr = 0, b = 0, n = (uint64_t)(x1 - x0) * (y1 - y0);
        for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
            uint32_t p = s[j * w + i], al = p >> 24;
            a += al; r += (p >> 16 & 255) * al; gr += (p >> 8 & 255) * al; b += (p & 255) * al;
        }
        n *= 255;
        d[y * dw + x] = (uint32_t)(a * 255 / n) << 24 | (uint32_t)(r / n) << 16 | (uint32_t)(gr / n) << 8 | (uint32_t)(b / n);
    }
    Pixmap pm = sube(d, dw, dh, 32);
    Pic p = { XRenderCreatePicture(dpy, pm, XRenderFindStandardFormat(dpy, PictStandardARGB32), 0, NULL), dw, dh };
    XFreePixmap(dpy, pm);
    return p;
}

static Pic load_pic(const char *name, int lado)
{
    Pic p = { 0, 0, 0 }; int w, h;
    uint32_t *b = lee_raw(name, &w, &h);
    if (b) { p = hace_pic(b, w, h, lado); free(b); }
    return p;
}

/* iconos de los programas: PNG, SVG, XPM... segun los cargadores de gdk-pixbuf */
static int busca_icono(const char *n, char *out, size_t max)
{
    static const char *tema[] = { "hicolor", "Adwaita", "Papirus", "nuoveXT2", "gnome", "AdwaitaLegacy" };
    static const char *tam[] = { "48x48", "64x64", "32x32", "128x128", "256x256", "scalable", "24x24" };
    static const char *ext[] = { "png", "svg", "xpm" };
    char b[2][400]; const char *h = getenv("HOME");
    if (!n[0]) return 0;
    if (n[0] == '/') { snprintf(out, max, "%s", n); return access(out, R_OK) == 0; }
    snprintf(b[0], 400, "%.350s/.local/share/icons", h ? h : ""); snprintf(b[1], 400, "/usr/share/icons");
    for (int t = 0; t < 6; t++) for (int d = 0; d < 2; d++) {
        snprintf(out, max, "%s/%s", b[d], tema[t]);
        if (access(out, X_OK)) continue;
        for (int k = 0; k < 7; k++) for (int e = 0; e < 2; e++) {
            snprintf(out, max, "%s/%s/%s/apps/%.200s.%s", b[d], tema[t], tam[k], n, ext[e]);
            if (access(out, R_OK) == 0) return 1;
        }
    }
    snprintf(out, max, "/usr/share/pixmaps/%.200s", n);
    if (strchr(n, '.') && access(out, R_OK) == 0) return 1;
    for (int e = 0; e < 3; e++) {
        snprintf(out, max, "/usr/share/pixmaps/%.200s.%s", n, ext[e]);
        if (access(out, R_OK) == 0) return 1;
    }
    return 0;
}

static Pic pic_archivo(const char *nombre, int lado)
{
    char p[1200]; Pic r = { 0, 0, 0 };
    GdkPixbuf *g = busca_icono(nombre, p, sizeof p) ? gdk_pixbuf_new_from_file_at_size(p, lado, lado, NULL) : NULL;
    if (!g) return r;
    int w = gdk_pixbuf_get_width(g), h = gdk_pixbuf_get_height(g), st = gdk_pixbuf_get_rowstride(g), ch = gdk_pixbuf_get_n_channels(g);
    const guchar *s = gdk_pixbuf_read_pixels(g);
    uint32_t *d = malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const guchar *q = s + y * st + x * ch;
        d[y * w + x] = (uint32_t)(ch == 4 ? q[3] : 255) << 24 | (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
    }
    r = hace_pic(d, w, h, lado);
    free(d); g_object_unref(g);
    return r;
}

static double luz(unsigned long c)      /* que tan claro se ve un color, de 0 a 1 */
{
    double v = 0, k[3] = { .2126, .7152, .0722 };
    for (int i = 0; i < 3; i++) { double x = (double)(c >> (16 - 8 * i) & 255) / 255; v += k[i] * x * x; }
    return v;
}

static unsigned long hacia(unsigned long a, unsigned long b, double t)
{
    unsigned long o = 0;
    for (int s = 16; s >= 0; s -= 8) { double x = (double)(a >> s & 255), y = (double)(b >> s & 255); o |= (unsigned long)(x + (y - x) * t + .5) << s; }
    return o;
}

/* el color que eligio el usuario (cwm-color) tapa al del tema: mismo degradado, y letra clara u oscura segun convenga */
static struct { Img i, v; unsigned long bg, fg; } BU;
static void color_barra(void)
{
    char l[100]; unsigned long c = 1ul << 24;
    FILE *f = abre_config("color");
    while (f && fgets(l, sizeof l, f)) if (!strncmp(l, "barra=", 6)) c = strspn(l + 6, "0123456789abcdefABCDEF") == 6 ? parse_color(l + 6) : 1ul << 24;
    if (f) fclose(f);
    if (BU.i.pm) XFreePixmap(dpy, BU.i.pm);
    if (BU.v.pm) XFreePixmap(dpy, BU.v.pm);
    BU.i.pm = BU.v.pm = 0; BU.bg = T.barra_bg; BU.fg = T.barra_fg;
    if (c >> 24) return;                                        /* auto */
    BU.bg = c; BU.fg = luz(c) > .22 ? hacia(c, 0x000000, .82) : 0xffffff;
    if (depth != 24) return;
    unsigned long arr = hacia(c, 0xffffff, .28), aba = hacia(c, 0x000000, .12);
    for (int v = 0; v < 2; v++) {
        int h = v ? BARRA_V : T.barra_h; uint32_t *b = malloc((size_t)h * 8 * 4);
        for (int y = 0; y < h; y++) {
            unsigned long p = y == 0 ? hacia(arr, 0xffffff, .4) : y == h - 1 ? hacia(aba, 0x000000, .35) : hacia(arr, aba, (double)y / (h - 1));
            for (int x = 0; x < 8; x++) b[v ? x * h + y : y * 8 + x] = (uint32_t)p;
        }
        if (v) BU.v = (Img){ sube(b, h, 8, depth), h, 8 }; else BU.i = (Img){ sube(b, 8, h, depth), 8, h };
    }
}

static void load_tema(void)
{
    find_tema();
    char p[1300], line[256];
    snprintf(p, sizeof p, "%s/tema.conf", tema_dir);
    FILE *f = tema_dir[0] ? fopen(p, "r") : NULL;
    if (f) {
        while (fgets(line, sizeof line, f)) {
            char *k = line, *v = strchr(line, '=');
            if (!v || line[0] == '#') continue;
            *v++ = 0; v[strcspn(v, "\r\n")] = 0;
#define NUM(c) if (!strcmp(k, #c)) T.c = atoi(v)
#define COL(c) if (!strcmp(k, #c)) T.c = parse_color(v)
            NUM(th); NUM(bs); NUM(lado); NUM(bw); NUM(btn); NUM(margin); NUM(menu_h); NUM(pad); NUM(barra_h); NUM(dock_h);
            COL(act_bg); COL(ina_bg); COL(act_text); COL(ina_text); COL(act_border); COL(ina_border);
            COL(menu_bg); COL(menu_sel); COL(menu_text); COL(menu_seltext); COL(menu_border);
            COL(barra_bg); COL(barra_text); COL(barra_fg); COL(dock_bg); COL(dock_borde);
            if (!strcmp(k, "fuente")) snprintf(T.fuente, sizeof T.fuente, "%.99s", v);
        }
        fclose(f);
    }
    static const char *s[2] = { "act", "ina" }, *bn[NBTN] = { "close", "min", "max" };
    char n[64];
    for (int i = 0; i < 2; i++) {
        snprintf(n, sizeof n, "tb_%s_m", s[i]); T.tb_m[i] = load_img(n);
        snprintf(n, sizeof n, "bs_%s_m", s[i]); T.bs_m[i] = load_img(n);
        snprintf(n, sizeof n, "bs_%s_r", s[i]); T.bs_r[i] = load_img(n);
        snprintf(n, sizeof n, "btn_close_%s_triste", s[i]); T.triste[i] = load_img(n);
        for (int b = 0; b < NBTN; b++) { snprintf(n, sizeof n, "btn_%s_%s", bn[b], s[i]); T.b[b][i] = load_img(n); }
    }
    T.menu_bg_i = load_img("menu_bg"); T.menu_sel_i = load_img("menu_sel");
    T.barra_i = load_img("barra"); T.dock_i = load_img("dock");
    T.barra_v = load_girada("barra", BARRA_V); T.dock_v = load_girada("dock", T.dock_h);
    static const char *en[5] = { "en_sesion", "en_suspender", "en_hibernar", "en_reiniciar", "en_apagar" }, *cr[3] = { "cara_normal", "cara_triste", "cara_dormido" };
    for (int i = 0; i < 5; i++) T.en[i] = load_pic(en[i], ICONO);
    for (int i = 0; i < 3; i++) T.cara[i] = load_pic(cr[i], 76);
    T.poder = load_pic("en_apagar", 18);
    T.logo = load_pic("logo", T.barra_h - 2); T.app = load_pic("icono_app", ICONO); T.app_m = load_pic("icono_app", 16);
    if (T.barra_fg >> 24) T.barra_fg = T.barra_text;
    color_barra();
}

/* ---------------------------------------------------------------- dibujo */
static void rellena(Drawable d, unsigned long col, int x, int y, int w, int h)
{
    XSetForeground(dpy, gc, col);
    XFillRectangle(dpy, d, gc, x, y, w, h);
}

static void fill_tile(Drawable d, Img *im, unsigned long flat, int x, int y, int w, int h)
{
    if (!im->pm) { rellena(d, flat, x, y, w, h); return; }
    XSetFillStyle(dpy, gc, FillTiled);
    XSetTile(dpy, gc, im->pm);
    XSetTSOrigin(dpy, gc, x, y);
    XFillRectangle(dpy, d, gc, x, y, w, h);
    XSetFillStyle(dpy, gc, FillSolid);
}

static void put_img(Drawable d, Img *im, int x, int y) { if (im->pm) XCopyArea(dpy, im->pm, d, gc, 0, 0, im->w, im->h, x, y); }

static Picture pic_de(Drawable d) { return XRenderCreatePicture(dpy, d, XRenderFindVisualFormat(dpy, vis), 0, NULL); }

static void put_pic(Drawable d, Pic *p, int x, int y)
{
    if (!p->p) return;
    Picture dst = pic_de(d);
    XRenderComposite(dpy, PictOpOver, p->p, None, dst, 0, 0, 0, 0, x, y, p->w, p->h);
    XRenderFreePicture(dpy, dst);
}

#include "letras.h"
static int ancho(XftFont *f, const char *s, int n) { return letras(NULL, NULL, f, 0, 0, s, n); }

/* texto UTF-8 centrado en vertical dentro de y..y+h; si no cabe en maxw lo corta con "..." */
static int texto(Drawable d, XftFont *f, unsigned long col, int x, int y, int h, const char *s, int maxw, int centrado)
{
    char t[300]; int n = snprintf(t, sizeof t - 4, "%s", s);
    if (n > (int)sizeof t - 5) n = (int)strlen(t);
    if (maxw > 0 && ancho(f, t, n) > maxw) {
        do { do n--; while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80); strcpy(t + (n > 0 ? n : 0), "…"); }
        while (n > 0 && ancho(f, t, n + 3) > maxw);
        if (n <= 0) return 0;
        n += 3;
    }
    int w = ancho(f, t, n);
    if (centrado) x += (maxw - w) / 2;
    XRenderColor rc = { (col >> 16 & 255) * 257, (col >> 8 & 255) * 257, (col & 255) * 257, 0xffff };
    XftColor c; XftDraw *xd = XftDrawCreate(dpy, d, vis, DefaultColormap(dpy, scr));
    XftColorAllocValue(dpy, vis, DefaultColormap(dpy, scr), &rc, &c);
    letras(xd, &c, f, x, y + (h + f->ascent - f->descent) / 2, t, n);
    XftDrawDestroy(xd);
    return w;
}

/* ---------------------------------------------------------------- marco de la ventana */
static int d_top(Client *c) { return c->full || c->nodeco ? 0 : T.th; }
static int d_bot(Client *c) { return c->full || c->nodeco || c->max ? 0 : T.bs; }
static int d_bw(Client *c) { return c->full || c->nodeco || c->max ? 0 : T.bw; }
static int d_lado(Client *c) { return c->full || c->nodeco || c->max ? 0 : T.lado; }
static int fw(Client *c) { return c->cw + 2 * d_lado(c); }
static int fh(Client *c) { return d_top(c) + c->ch + d_bot(c); }
static int btn_x(int i) { return T.margin + i * (T.btn + T.margin); }

static void draw_frame(Client *c)
{
    int a = c != focused, w = fw(c), by = (T.th - T.btn) / 2, k = T.btn - 4;
    unsigned long bg = a ? T.ina_bg : T.act_bg, tc = a ? T.ina_text : T.act_text;
    XSetWindowBorder(dpy, c->frame, a ? T.ina_border : T.act_border);
    if (!d_top(c)) return;
    Pixmap pm = XCreatePixmap(dpy, c->frame, w, T.th, depth);
    fill_tile(pm, &T.tb_m[a], bg, 0, 0, w, T.th);
    for (int i = 0; i < NBTN; i++) {
        int x = btn_x(i);
        Img *im = i == B_CLOSE && c == triste && T.triste[a].pm ? &T.triste[a] : &T.b[i][a];
        if (im->pm) { put_img(pm, im, x, by); continue; }
        XSetForeground(dpy, gc, tc);
        XDrawRectangle(dpy, pm, gc, x, by, T.btn - 1, T.btn - 1);
        if (i == B_CLOSE) { XDrawLine(dpy, pm, gc, x + 3, by + 3, x + k, by + k); XDrawLine(dpy, pm, gc, x + k, by + 3, x + 3, by + k); }
        else if (i == B_MIN) XDrawLine(dpy, pm, gc, x + 3, by + k, x + k, by + k);
        else XDrawRectangle(dpy, pm, gc, x + 3, by + 3, T.btn - 7, T.btn - 7);
    }
    /* centrado en la ventana si cabe; si no, en lo que dejan los botones */
    int x0 = btn_x(NBTN) + T.pad, libre = w - T.pad - x0, tw = ancho(fontb, c->name, (int)strlen(c->name));
    if ((w - tw) / 2 >= x0) texto(pm, fontb, tc, 0, 0, T.th, c->name, w, 1);
    else if (libre > 20) texto(pm, fontb, tc, x0, 0, T.th, c->name, libre, 0);
    XCopyArea(dpy, pm, c->frame, gc, 0, 0, w, T.th, 0, 0);
    XFreePixmap(dpy, pm);
    if (d_bot(c)) {
        fill_tile(c->frame, &T.bs_m[a], bg, 0, T.th + c->ch, w, T.bs);
        put_img(c->frame, &T.bs_r[a], w - T.bs_r[a].w, T.th + c->ch);
        rellena(c->frame, bg, 0, T.th, d_lado(c), c->ch);
        rellena(c->frame, bg, w - d_lado(c), T.th, d_lado(c), c->ch);
    }
}

static void send_configure(Client *c)
{
    XConfigureEvent ce = { .type = ConfigureNotify, .display = dpy, .event = c->win, .window = c->win,
        .x = c->x + d_bw(c) + d_lado(c), .y = c->y + d_bw(c) + d_top(c), .width = c->cw, .height = c->ch };
    XSendEvent(dpy, c->win, False, StructureNotifyMask, (XEvent *)&ce);
}

static void apply_hints(Client *c, int *w, int *h)
{
    if (*w < c->minw) *w = c->minw;
    if (*h < c->minh) *h = c->minh;
    if (c->maxw && *w > c->maxw) *w = c->maxw;
    if (c->maxh && *h > c->maxh) *h = c->maxh;
    if (*w < 90) *w = 90;
    if (*h < 20) *h = 20;
    if (c->incw > 1) *w = c->basew + (*w - c->basew) / c->incw * c->incw;
    if (c->inch > 1) *h = c->baseh + (*h - c->baseh) / c->inch * c->inch;
}

static int fijo(Client *c) { return c->maxw && c->maxw <= c->minw && c->maxh <= c->minh; }        /* no se deja cambiar de tamano */

static void relayout(Client *c)
{
    XSetWindowBorderWidth(dpy, c->frame, d_bw(c));
    XMoveResizeWindow(dpy, c->frame, c->x, c->y, fw(c), fh(c));
    XMoveResizeWindow(dpy, c->win, d_lado(c), d_top(c), c->cw, c->ch);
    long ext[4] = { d_bw(c) + d_lado(c), d_bw(c) + d_lado(c), d_bw(c) + d_top(c), d_bw(c) + d_bot(c) };
    prop32(c->win, NET_EXTENTS, XA_CARDINAL, ext, 4);
    send_configure(c);
    draw_frame(c);
}

/* ---------------------------------------------------------------- foco, apilado y estados */
static void avisa(Client *c, int proto)
{
    XEvent e = { .xclient = { .type = ClientMessage, .window = c->win, .message_type = A[WM_PROTOCOLS], .format = 32 } };
    e.xclient.data.l[0] = (long)A[proto]; e.xclient.data.l[1] = CurrentTime;
    XSendEvent(dpy, c->win, False, NoEventMask, &e);
}

static int habla(Client *c, int proto)
{
    Atom *p; int n, ok = 0;
    if (XGetWMProtocols(dpy, c->win, &p, &n)) { for (int i = 0; i < n; i++) ok |= p[i] == A[proto]; XFree(p); }
    return ok;
}

static void set_focus(Client *c)
{
    Client *old = focused;
    focused = c;
    XSetInputFocus(dpy, c ? c->win : PointerRoot, RevertToPointerRoot, CurrentTime);
    if (c && habla(c, WM_TAKE_FOCUS)) avisa(c, WM_TAKE_FOCUS);
    long w = c ? (long)c->win : 0;
    prop32(root, NET_ACTIVE, XA_WINDOW, &w, 1);
    if (old && old != c) draw_frame(old);
    if (c) draw_frame(c);
    draw_barra();
}

/* las barras y los docks van encima de todo, menos en una pantalla que tenga algo a pantalla completa */
static void raise_focus(Client *c)
{
    XRaiseWindow(dpy, c->frame);
    for (int i = 0; i < n_pz; i++) if (pz[i].m >= 0 && pz[i].w) {
        int tapa = 0;
        for (Client *k = clients; k; k = k->next) if (k->full && !k->iconic && mon_en(k->x + k->cw / 2, k->y + k->ch / 2) == pz[i].m) tapa = 1;
        if (tapa) continue;
        if (pz[i].sensor) XRaiseWindow(dpy, pz[i].sensor);
        XRaiseWindow(dpy, pz[i].w);
    }
    set_focus(c);
}

static void foco_al_siguiente(Client *menos)
{
    for (Client *k = clients; k; k = k->next) if (!k->iconic && k != menos) { raise_focus(k); return; }
    set_focus(NULL);
}

static void escribe_estado(Client *c)
{
    long wm[2] = { c->iconic ? IconicState : NormalState, None }, v[4]; int n = 0;
    XChangeProperty(dpy, c->win, A[WM_STATE], A[WM_STATE], 32, PropModeReplace, (unsigned char *)wm, 2);
    if (c->full) v[n++] = (long)A[NET_FULL];
    if (c->max) { v[n++] = (long)A[NET_MAXV]; v[n++] = (long)A[NET_MAXH]; }
    if (c->iconic) v[n++] = (long)A[NET_HIDDEN];
    prop32(c->win, NET_STATE, XA_ATOM, v, n);
}

static void iconify(Client *c)
{
    if (c->iconic) return;
    c->iconic = 1;
    escribe_estado(c);
    XUnmapWindow(dpy, c->frame);
    if (focused == c) { focused = NULL; foco_al_siguiente(c); }
    build_dock();
}

static void muestra(Client *c)
{
    if (c->iconic) { c->iconic = 0; escribe_estado(c); XMapWindow(dpy, c->frame); build_dock(); }
    raise_focus(c);
}

static void set_modo(Client *c, int max, int full)
{
    if (fijo(c)) max = 0;
    if (max == c->max && full == c->full) return;
    if (!c->max && !c->full) { c->ox = c->x; c->oy = c->y; c->ow = c->cw; c->oh = c->ch; }
    int m = mon_en(c->x + c->cw / 2, c->y + fh(c) / 2);
    c->max = max; c->full = full;
    if (full) { c->x = mon[m].x; c->y = mon[m].y; c->cw = mon[m].w; c->ch = mon[m].h; }
    else if (max) { Rect a = area_max(m); c->x = a.x; c->y = a.y; c->cw = a.w; c->ch = a.h - d_top(c); }
    else { c->x = c->ox; c->y = c->oy; c->cw = c->ow; c->ch = c->oh; }
    escribe_estado(c);
    relayout(c);
    raise_focus(c);
}

static void close_client(Client *c)
{
    if (habla(c, WM_DELETE_WINDOW)) avisa(c, WM_DELETE_WINDOW);
    else XKillClient(dpy, c->win);
}

/* ---------------------------------------------------------------- datos del cliente */
static int es_utf8(const unsigned char *s)
{
    while (*s) {
        int n = *s < 0x80 ? 0 : *s >= 0xF0 ? 3 : *s >= 0xE0 ? 2 : *s >= 0xC2 ? 1 : -1;
        if (n < 0) return 0;
        for (s++; n > 0; n--, s++) if ((*s & 0xC0) != 0x80) return 0;
    }
    return 1;
}

static void read_title(Client *c)
{
    Atom t; int f; unsigned long n, b; unsigned char *d = NULL;
    c->name[0] = 0;
    if (XGetWindowProperty(dpy, c->win, A[NET_NAME], 0, 63, False, A[UTF8_STRING], &t, &f, &n, &b, &d) == Success && d) {
        snprintf(c->name, sizeof c->name, "%s", (char *)d);
        XFree(d);
    }
    if (!c->name[0]) {
        XTextProperty tp; char **l = NULL; int k = 0;
        if (XGetWMName(dpy, c->win, &tp) && tp.value) {
            if (tp.format == 8 && es_utf8(tp.value) && !strchr((char *)tp.value, 27)) snprintf(c->name, sizeof c->name, "%s", (char *)tp.value);
            else if (Xutf8TextPropertyToTextList(dpy, &tp, &l, &k) >= Success && k > 0 && *l) snprintf(c->name, sizeof c->name, "%s", *l);
            if (l) XFreeStringList(l);
            XFree(tp.value);
        }
    }
    if (!c->name[0]) snprintf(c->name, sizeof c->name, "(sin título)");
}

static void read_hints(Client *c)
{
    XSizeHints h; long sup;
    c->minw = c->minh = c->maxw = c->maxh = c->basew = c->baseh = 0; c->incw = c->inch = 1;
    if (!XGetWMNormalHints(dpy, c->win, &h, &sup)) return;
    if (h.flags & PMinSize) { c->minw = c->basew = h.min_width; c->minh = c->baseh = h.min_height; }
    if (h.flags & PBaseSize) { c->basew = h.base_width; c->baseh = h.base_height; }
    if (h.flags & PMaxSize) { c->maxw = h.max_width; c->maxh = h.max_height; }
    if (h.flags & PResizeInc) { c->incw = h.width_inc > 0 ? h.width_inc : 1; c->inch = h.height_inc > 0 ? h.height_inc : 1; }
}

static void read_icon(Client *c)
{
    Atom t; int f; unsigned long n, b; unsigned char *d = NULL;
    if (XGetWindowProperty(dpy, c->win, A[NET_ICON], 0, 1 << 20, False, XA_CARDINAL, &t, &f, &n, &b, &d) != Success || !d) return;
    unsigned long *v = (unsigned long *)d, mejor = 0; int mw = 0;
    for (unsigned long i = 0; f == 32 && i + 2 < n; ) {         /* el mas chico que alcance; si no, el mas grande */
        unsigned long w = v[i], h = v[i + 1];
        if (!w || !h || w > 1024 || h > 1024 || i + 2 + w * h > n) break;
        if (!mw || (mw < ICONO && (int)w > mw) || ((int)w >= ICONO && (int)w < mw)) { mejor = i; mw = (int)w; }
        i += 2 + w * h;
    }
    if (mw) {
        int w = mw, h = (int)v[mejor + 1];
        uint32_t *px = malloc((size_t)w * h * 4);
        for (int i = 0; i < w * h; i++) px[i] = (uint32_t)v[mejor + 2 + i];
        c->icon = hace_pic(px, w, h, ICONO); c->mini = hace_pic(px, w, h, 16);
        free(px);
    }
    XFree(d);
}

static int sin_decoracion(Window w)     /* programas que dibujan su propia barra (GTK3, Firefox...) */
{
    Atom t; int f, r = 0; unsigned long n, b; unsigned char *d = NULL;
    if (XGetWindowProperty(dpy, w, A[_MOTIF_WM_HINTS], 0, 5, False, AnyPropertyType, &t, &f, &n, &b, &d) == Success && d) {
        long *m = (long *)d;
        r = f == 32 && n >= 3 && (m[0] & 2) && m[2] == 0;
        XFree(d);
    }
    return r || tiene_atomo(w, NET_TYPE, XA_ATOM, NET_SPLASH);
}

static void lista_clientes(void)
{
    long v[256]; int n = 0;
    for (Client *c = clients; c && n < 256; c = c->next) v[n++] = (long)c->win;
    prop32(root, NET_CLIENTS, XA_WINDOW, v, n);
}

/* ---------------------------------------------------------------- adoptar y soltar ventanas */
static void manage(Window w, int ya_estaba)
{
    XWindowAttributes a;
    if (by_win(w) || !XGetWindowAttributes(dpy, w, &a) || a.override_redirect) return;
    if (tiene_atomo(w, NET_TYPE, XA_ATOM, NET_DOCK) || tiene_atomo(w, NET_TYPE, XA_ATOM, NET_DESKTOP)) {
        XMapWindow(dpy, w);                             /* paneles ajenos y escritorios (pcmanfm --desktop) */
        if (tiene_atomo(w, NET_TYPE, XA_ATOM, NET_DESKTOP)) XLowerWindow(dpy, w);
        return;
    }
    Client *c = calloc(1, sizeof *c);
    XClassHint ch = { NULL, NULL };
    c->win = w; c->cw = a.width; c->ch = a.height; c->nodeco = sin_decoracion(w);
    if (XGetClassHint(dpy, w, &ch)) {
        snprintf(c->cls, sizeof c->cls, "%s %s", ch.res_name ? ch.res_name : "", ch.res_class ? ch.res_class : "");
        for (char *s = c->cls; *s; s++) *s = (char)tolower((unsigned char)*s);
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
    }
    read_title(c); read_hints(c); read_icon(c);

    XSizeHints h; long sup; Window padre = None; int user = ya_estaba, px, py, i; unsigned mk; Window r, q;
    if (XGetWMNormalHints(dpy, w, &h, &sup) && (h.flags & (USPosition | PPosition)) && (a.x || a.y)) user = 1;
    XQueryPointer(dpy, root, &r, &q, &px, &py, &i, &i, &mk);
    int m = user ? mon_en(a.x + a.width / 2, a.y + a.height / 2) :
            !strcmp(cfg.nuevas, "principal") ? mprim : mon_llamado(cfg.nuevas, mon_en(px, py));
    Rect ar = area(m);
    int extra = d_top(c) + d_bot(c) + 2 * d_bw(c);
    int ex = 2 * (d_bw(c) + d_lado(c));
    if (c->cw > ar.w - ex) c->cw = ar.w - ex;
    if (c->ch > ar.h - extra) c->ch = ar.h - extra;
    apply_hints(c, &c->cw, &c->ch);
    XGetTransientForHint(dpy, w, &padre);
    if (user) { c->x = a.x - d_bw(c) - d_lado(c); c->y = a.y - d_top(c) - d_bw(c); }
    else if (padre) { c->x = ar.x + (ar.w - c->cw) / 2; c->y = ar.y + (ar.h - c->ch - extra) / 3; }
    else { c->x = ar.x + 40 + ncascade * 28 % 280; c->y = ar.y + 20 + ncascade * 28 % 196; ncascade++; }
    if (!user && c->x + c->cw + ex > ar.x + ar.w) c->x = ar.x + (ar.w - c->cw) / 2;
    if (!user && c->y + c->ch + extra > ar.y + ar.h) c->y = ar.y + (ar.h - c->ch - extra) / 2;
    if (c->y < ar.y) c->y = ar.y;

    c->frame = XCreateSimpleWindow(dpy, root, c->x, c->y, fw(c), fh(c), d_bw(c), T.act_border, T.act_bg);
    XSelectInput(dpy, c->frame, SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask | LeaveWindowMask | ExposureMask);
    XDefineCursor(dpy, c->frame, cur_norm);
    XSetWindowBorderWidth(dpy, w, 0);
    XSelectInput(dpy, w, PropertyChangeMask);
    XChangeSaveSet(dpy, w, SetModeInsert);
    XReparentWindow(dpy, w, c->frame, d_lado(c), d_top(c));
    XGrabButton(dpy, Button1, AnyModifier, w, False, ButtonPressMask, GrabModeSync, GrabModeAsync, None, None);
    for (unsigned k = 0; k < 4; k++)
        XGrabButton(dpy, Button3, Mod1Mask | (k & 1 ? LockMask : 0) | (k & 2 ? Mod2Mask : 0), w, False, ButtonPressMask,
                    GrabModeAsync, GrabModeAsync, None, None);
    c->next = clients; clients = c;
    int max = tiene_atomo(w, NET_STATE, XA_ATOM, NET_MAXV) && tiene_atomo(w, NET_STATE, XA_ATOM, NET_MAXH);
    int full = tiene_atomo(w, NET_STATE, XA_ATOM, NET_FULL);
    relayout(c);
    escribe_estado(c);
    XMapWindow(dpy, w);
    XMapWindow(dpy, c->frame);
    lista_clientes();
    if ((max || full) && ya_estaba) { c->cw = c->cw * 2 / 3; c->ch = c->ch * 2 / 3; }
    if (max || full) set_modo(c, max, full); else raise_focus(c);
    build_dock();
}

static void unmanage(Client *c, int destroyed)
{
    if (!destroyed) {
        XUngrabButton(dpy, AnyButton, AnyModifier, c->win);
        XReparentWindow(dpy, c->win, root, c->x + d_bw(c) + d_lado(c), c->y + d_bw(c) + d_top(c));
        XRemoveFromSaveSet(dpy, c->win);
    }
    XDestroyWindow(dpy, c->frame);
    if (c->icon.p) { XRenderFreePicture(dpy, c->icon.p); XRenderFreePicture(dpy, c->mini.p); }
    for (Client **p = &clients; *p; p = &(*p)->next) if (*p == c) { *p = c->next; break; }
    int era = focused == c;
    if (era) focused = NULL;
    if (triste == c) triste = NULL;
    free(c);
    lista_clientes();
    build_dock();
    if (era) foco_al_siguiente(NULL);
}

static void salir(int reiniciar)
{
    while (clients) unmanage(clients, 0);
    if (fondo_pid > 0) kill(fondo_pid, SIGTERM);
    XSync(dpy, False);
    XCloseDisplay(dpy);
    if (reiniciar) { execvp(g_argv[0], g_argv); exit(1); }
    exit(0);
}

/* ---------------------------------------------------------------- piezas: barras y docks, los que sean y en la orilla que sea */
static int parada(const Pieza *p) { return (p->lado & (IZQ | DER)) != 0; }

static Pieza *pieza_de(Window w, int *sensor)
{
    if (sensor) *sensor = 0;
    for (int i = 0; i < n_pz; i++) {
        if (pz[i].w == w) return &pz[i];
        if (pz[i].sensor == w) { if (sensor) *sensor = 1; return &pz[i]; }
    }
    return NULL;
}

/* reparte las orillas de cada pantalla: primero las barras, luego los docks; arriba y abajo van de lado a lado */
static void coloca(void)
{
    for (int m = 0; m < nmon; m++) libre[m] = (Rect){ mon[m].x, mon[m].y, mon[m].w, mon[m].h };
    for (int t = P_BARRA; t <= P_DOCK; t++) for (int v = 0; v < 2; v++) for (int i = 0; i < n_pz; i++) {
        Pieza *p = &pz[i];
        if (p->tipo != t || p->m < 0 || parada(p) != v) continue;
        Rect *L = &libre[p->m], r = *L; int g = t == P_DOCK ? T.dock_h : v ? BARRA_V : T.barra_h;
        if (v) r.w = g; else r.h = g;
        if (p->lado == ABA) r.y = L->y + L->h - g;
        if (p->lado == DER) r.x = L->x + L->w - g;
        p->r = r;
        if (t == P_DOCK && p->rollo) continue;                  /* escondido no ocupa lugar */
        if (v) L->w -= g; else L->h -= g;
        if (p->lado == ARR) L->y += g;
        if (p->lado == IZQ) L->x += g;
    }
}

/* a que pantalla va cada una. Las de una pantalla desconectada se guardan hasta que vuelva */
static void ubica_piezas(void)
{
    for (int t = P_BARRA; t <= P_DOCK; t++) {
        int hay = 0; Pieza *una = NULL;
        for (int i = 0; i < n_pz; i++) {
            Pieza *p = &pz[i];
            if (p->tipo != t) continue;
            p->m = strcmp(p->nom, "principal") ? mon_llamado(p->nom, -1) : mon_llamado(t == P_BARRA ? cfg.barra : cfg.dock, mprim);
            for (int j = 0; j < i; j++) if (pz[j].tipo == t && pz[j].m == p->m && pz[j].lado == p->lado) p->m = -1;      /* ya hay una igual ahi */
            if (p->m >= 0) hay = 1;
            if (!una) una = p;
        }
        if (una && !hay) una->m = mprim;
    }
}

static Pieza *nueva_pieza(int tipo, int lado, const char *nom)
{
    if (n_pz >= MAXPZ) return NULL;
    Pieza *p = &pz[n_pz++];
    memset(p, 0, sizeof *p);
    p->tipo = tipo; p->lado = lado; p->hover = p->orilla = -1; p->m = -1;
    snprintf(p->nom, sizeof p->nom, "%.39s", nom);
    return p;
}

static void piezas_de_fabrica(void) { n_pz = 0; nueva_pieza(P_BARRA, ARR, "principal"); nueva_pieza(P_DOCK, ABA, "principal"); }

static const struct { const char *n; int l; } LADOS[4] = { { "arriba", ARR }, { "abajo", ABA }, { "izquierda", IZQ }, { "derecha", DER } };

static void lee_piezas(void)
{
    char l[200], t[20], m[40], s[20], x[20];
    n_pz = 0;
    FILE *f = abre_config("piezas");
    while (f && fgets(l, sizeof l, f)) {
        x[0] = 0;
        if (l[0] == '#' || sscanf(l, "%19s %39s %19s %19s", t, m, s, x) < 3) continue;
        for (int k = 0; k < 4; k++) if (!strcmp(s, LADOS[k].n)) {
            Pieza *p = nueva_pieza(!strcmp(t, "dock") ? P_DOCK : P_BARRA, LADOS[k].l, m);
            if (p) p->rollo = p->tipo == P_DOCK && !strcmp(x, "enrollado");
        }
    }
    if (f) fclose(f);
    if (n_pz) return;
    piezas_de_fabrica();
    if ((f = abre_config("dock-enrollado"))) { pz[1].rollo = 1; fclose(f); }        /* asi se guardaba hasta la 0.6 */
}

static void guarda_piezas(void)
{
    const char *h = getenv("HOME"), *x = getenv("CWM_CONFIG"); char p[600], d[560];
    if (x) snprintf(d, sizeof d, "%.500s", x); else snprintf(d, sizeof d, "%.500s/.config/cwm", h ? h : "");
    char m[620]; snprintf(m, sizeof m, "mkdir -p '%s'", d);
    if (access(d, X_OK) && strchr(d, '\'') == NULL && system(m)) { /* si no se pudo, no pasa nada: solo no se recuerda */ }
    snprintf(p, sizeof p, "%s/piezas", d);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fputs("# lo escribe el modo editor de CWM: que, en que pantalla y en que orilla\n", f);
    for (int i = 0; i < n_pz; i++) for (int k = 0; k < 4; k++) if (LADOS[k].l == pz[i].lado)
        fprintf(f, "%s %s %s%s\n", pz[i].tipo == P_DOCK ? "dock" : "barra", pz[i].nom, LADOS[k].n, pz[i].rollo ? " enrollado" : "");
    fclose(f);
}

/* ---------------------------------------------------------------- barra */
static void caja(Drawable d, int x, int y, int w, int h, int fuerza)          /* rectangulo translucido del color de la letra */
{
    unsigned a = (unsigned)fuerza * 0x101; Picture p = pic_de(d);
    #define CAN(s) (unsigned short)((BU.fg >> s & 255) * a / 255)
    XRenderColor c = { CAN(16), CAN(8), CAN(0), (unsigned short)a };
    #undef CAN
    XRenderFillRectangle(dpy, PictOpOver, p, &c, x + 1, y, (unsigned)(w - 2), 1); XRenderFillRectangle(dpy, PictOpOver, p, &c, x + 1, y + h - 1, (unsigned)(w - 2), 1);
    XRenderFillRectangle(dpy, PictOpOver, p, &c, x, y + 1, (unsigned)w, (unsigned)(h - 2));
    XRenderFreePicture(dpy, p);
}

static void marcas(Pieza *p, Drawable d, int w, int h);

static void draw_barra_1(Pieza *p)
{
    static const char *dia[] = { "dom", "lun", "mar", "mié", "jue", "vie", "sáb" };
    static const char *mes[] = { "ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic" };
    int v = parada(p), w = p->r.w, h = p->r.h, x = 8, largo = v ? h : w;
    char r[64], hora[16]; time_t t = time(NULL); struct tm *m = localtime(&t);
    snprintf(hora, sizeof hora, "%02d:%02d", m->tm_hour, m->tm_min);
    Pixmap pm = XCreatePixmap(dpy, p->w, (unsigned)w, (unsigned)h, depth);
    int suyo = BU.bg != T.barra_bg || BU.i.pm;
    if (v) fill_tile(pm, suyo ? &BU.v : &T.barra_v, BU.bg, 0, 0, w, h); else fill_tile(pm, suyo ? &BU.i : &T.barra_i, BU.bg, 0, 0, w, h);
    if (v) {
        put_pic(pm, &T.logo, (w - T.logo.w) / 2, 6);
        p->z_menu = 6 + T.logo.h + 8; p->z_poder = h - 30; p->z_fin = h - 72;
        if (T.poder.p) put_pic(pm, &T.poder, (w - T.poder.w) / 2, h - 25); else texto(pm, fontb, BU.fg, 0, h - 28, 22, "X", w, 1);
        snprintf(r, sizeof r, "%d %s", m->tm_mday, mes[m->tm_mon]);
        texto(pm, fontb, BU.fg, 0, h - 68, 18, hora, w, 1); texto(pm, font, BU.fg, 0, h - 51, 16, r, w, 1);
    } else {
        put_pic(pm, &T.logo, x, (h - T.logo.h) / 2);
        x += T.logo.w + 6;
        x += texto(pm, fontb, BU.fg, x, 0, h, "CarlOS", 0, 0) + 12;
        p->z_menu = x; p->z_poder = w - 34;
        snprintf(r, sizeof r, "%s %d %s  %s", dia[m->tm_wday], m->tm_mday, mes[m->tm_mon], hora);
        if (w < 700) snprintf(r, sizeof r, "%s", hora);
        p->z_fin = w - 40 - ancho(font, r, (int)strlen(r));
        if (T.poder.p) put_pic(pm, &T.poder, w - 27, (h - T.poder.h) / 2); else texto(pm, fontb, BU.fg, w - 27, 0, h, "X", 0, 0);
        texto(pm, font, BU.fg, p->z_fin, 0, h, r, 0, 0);
    }
    /* un rectangulo por ventana, en el orden en que se abrieron */
    Client *l[MAXTAR]; int n = 0, hay = 0, esp = p->z_fin - 10 - p->z_menu, paso;
    for (Client *c = clients; c; c = c->next) hay++;
    paso = v ? 34 : hay ? esp / hay : 0;
    if (!v) paso = paso > 190 ? 190 : paso < 30 ? 30 : paso;
    int caben = esp / paso; if (caben > MAXTAR) caben = MAXTAR; if (caben < 0) caben = 0;
    int k = hay;
    for (Client *c = clients; c; c = c->next) if (--k < caben) { l[k] = c; if (!n) n = k + 1; }
    p->nt = n; p->paso = paso;
    for (int i = 0; i < n; i++) {
        Client *c = l[i]; int a = p->z_menu + i * paso, on = c == focused && !c->iconic;
        p->t[i] = c;
        int bx = v ? 5 : a, by = v ? a : 3, bw = v ? w - 10 : paso - 4, bh = v ? paso - 4 : h - 6;
        caja(pm, bx, by, bw, bh, on ? 84 : i == p->hover ? 58 : c->iconic ? 14 : 34);
        if (on) { if (v) rellena(pm, BU.fg, p->lado == IZQ ? 1 : w - 3, by + 3, 2, bh - 6); else rellena(pm, BU.fg, bx + 3, p->lado == ARR ? h - 2 : 0, bw - 6, 2); }
        Pic *ic = c->mini.p ? &c->mini : &T.app_m;
        if (v || bw < 50) put_pic(pm, ic, bx + (bw - ic->w) / 2, by + (bh - ic->h) / 2);
        else {
            put_pic(pm, ic, bx + 6 + (16 - ic->w) / 2, by + (bh - ic->h) / 2);
            texto(pm, on ? fontb : font, c->iconic ? hacia(BU.fg, BU.bg, .4) : BU.fg, bx + 27, 0, h, c->name, bw - 33, 0);
        }
    }
    (void)largo;
    if (editando) marcas(p, pm, w, h);
    XCopyArea(dpy, pm, p->w, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0);
    XFreePixmap(dpy, pm);
}

static void draw_barra(void) { for (int i = 0; i < n_pz; i++) if (pz[i].tipo == P_BARRA && pz[i].m >= 0 && pz[i].w) draw_barra_1(&pz[i]); }

/* ---------------------------------------------------------------- dock */
static void pon_lanzador(const char *label, const char *icono, const char *cmd)
{
    if (n_lanz >= 24) return;
    Lanzador *l = &lanz[n_lanz++];
    snprintf(l->label, sizeof l->label, "%.63s", label);
    snprintf(l->cmd, sizeof l->cmd, "%.255s", cmd);
    size_t n = strcspn(cmd, " ");
    while (n && memchr(cmd, '/', n)) { const char *s = strchr(cmd, '/'); n -= (size_t)(s + 1 - cmd); cmd = s + 1; }
    snprintf(l->bin, sizeof l->bin, "%.*s", (int)(n < 63 ? n : 63), cmd);
    for (char *s = l->bin; *s; s++) *s = (char)tolower((unsigned char)*s);
    const char *b = strrchr(icono, '/'); char f[80];            /* /ruta/firefox.png -> icono_firefox */
    snprintf(f, sizeof f, "icono_%.60s", b ? b + 1 : icono);
    char *pt = strrchr(f, '.'); if (pt && !strcmp(pt, ".png")) *pt = 0;
    l->icon = load_pic(f, ICONO);
    if (!l->icon.p) l->icon = pic_archivo(icono, ICONO);
}

static void load_dock(void)
{
    static const char *def[][3] = {
        { "Terminal", "terminal", "cterminal lxterminal xterm urxvt st" },
        { "Archivos", "archivos", "cfilem pcmanfm pcmanfm-qt thunar nautilus" },
        { "Internet", "web", "firefox firefox-esr chromium midori falkon netsurf-gtk3" },
        { "Editor", "editor", "mousepad xed leafpad l3afpad geany" } };
    char line[400], cmd[256];
    FILE *f = abre_config("dock");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *i = strchr(line, '|'), *c = i ? strchr(i + 1, '|') : NULL;
            if (line[0] == '#' || !c) continue;
            *i++ = 0; *c++ = 0;
            pon_lanzador(line, i, c);
        }
        fclose(f);
    } else for (int i = 0; i < 4; i++) if (primero_instalado(def[i][2], cmd, sizeof cmd)) pon_lanzador(def[i][0], def[i][1], cmd);
}

static Client *ventana_de(Lanzador *l)
{
    if (l->bin[0]) for (Client *c = clients; c; c = c->next) if (strstr(c->cls, l->bin)) return c;
    return NULL;
}

/* cilindro de papel enrollado: claro en medio, oscuro en las orillas */
static void rollito(Drawable d, int x, int y, int w, int h, int parado)
{
    int n = parado ? w : h;
    for (int i = 0; i < n; i++) {
        int t = 100 - abs(2 * i + 1 - n) * 55 / n;              /* 45..100 */
        unsigned long c = 0;
        for (int s = 16; s >= 0; s -= 8) c |= ((T.dock_borde >> s & 255) * (unsigned)(100 - t) + (T.dock_bg >> s & 255) * (unsigned)t) / 100 << s;
        if (parado) rellena(d, c, x + i, y, 1, h); else rellena(d, c, x, y + i, w, 1);
    }
}

/* En un dock, "x" siempre es a lo largo de la orilla y "alto" lo que asoma de ella, este parado o acostado */
static Rect dock_rect(const Pieza *p)
{
    Rect r = p->r; int v = p->vis, a = p->alto;
    if (parada(p)) return (Rect){ p->lado == IZQ ? r.x : r.x + r.w - a, r.y + (r.h - v) / 2, a, v };
    return (Rect){ r.x + (r.w - v) / 2, p->lado == ARR ? r.y : r.y + r.h - a, v, a };
}

static void draw_dock_1(Pieza *p)
{
    if (!p->n) return;
    Window dock = p->w; int v = parada(p), g = T.dock_h;
    if (p->rollo) {
        if (!p->pest) return;
        if (v) rollito(dock, p->lado == IZQ ? -6 : 0, 0, PEST_H + 6, PEST_W, 1); else rollito(dock, 0, p->lado == ARR ? -6 : 0, PEST_W, PEST_H + 6, 0);
        for (int i = 0; i < 5; i++) for (int s = -1; s <= 1; s += 2) {              /* flechita hacia adentro */
            int a = PEST_W / 2 - 1 + s * i, q = p->lado & (ABA | DER) ? 4 + i : PEST_H - 6 - i;
            if (v) rellena(dock, T.barra_text, q, a, 2, 2); else rellena(dock, T.barra_text, a, q, 2, 2);
        }
        return;
    }
    int W = v ? g : p->largo, H = v ? p->largo : g, q = (g - ICONO) / 2 + (p->lado & (ABA | DER) ? -2 : 2);
    Pixmap pm = XCreatePixmap(dpy, dock, (unsigned)W, (unsigned)H, depth);
    fill_tile(pm, v ? &T.dock_v : &T.dock_i, T.dock_bg, 0, 0, W, H);
    for (int i = 0; i < p->n; i++) {
        DockItem *d = &p->it[i]; int ix = v ? q : d->x, iy = v ? d->x : q;
        if (!d->l && !d->c) { if (v) rellena(pm, T.dock_borde, 12, d->x + 5, g - 24, 1); else rellena(pm, T.dock_borde, d->x + 5, 12, 1, g - 24); continue; }
        if (i == p->hover) {
            Picture pc = pic_de(pm); XRenderColor bl = { 0x7000, 0x7000, 0x7000, 0x7000 };
            XRenderFillRectangle(dpy, PictOpOver, pc, &bl, ix - 3, iy - 3, ICONO + 6, ICONO + 6);
            XRenderFreePicture(dpy, pc);
        }
        Pic *ic = d->l ? &d->l->icon : &d->c->icon;
        if (!ic->p) ic = &T.app;
        if (ic->p) put_pic(pm, ic, ix + (ICONO - ic->w) / 2, iy + (ICONO - ic->h) / 2);
        else {                                                  /* sin tema: la inicial */
            char s[8] = ""; const char *t = d->l ? d->l->label : d->c->name;
            s[0] = (unsigned char)t[0] < 128 ? t[0] : '?';
            rellena(pm, T.menu_sel, ix, iy, ICONO, ICONO);
            texto(pm, fontb, T.menu_seltext, ix, iy, ICONO, s, ICONO, 1);
        }
        if (d->l && ventana_de(d->l)) {                         /* bolita del lado de la orilla: esta abierto */
            int c = d->x + ICONO / 2 - 3, o = p->lado & (ABA | DER) ? g - 9 : 3;
            XSetForeground(dpy, gc, T.act_bg);
            XFillArc(dpy, pm, gc, v ? o : c, v ? c : o, 6, 6, 0, 360 * 64);
        }
    }
    int vi = p->vis, x0 = (p->largo - vi) / 2, saca = p->lado & (ARR | IZQ) ? g - p->alto : 0;          /* se ve solo el pedazo desenrollado */
    if (v) {
        XCopyArea(dpy, pm, dock, gc, 0, x0, (unsigned)g, (unsigned)vi, -saca, 0);
        rellena(dock, T.dock_borde, p->lado == IZQ ? g - 1 - saca : 0, 0, 1, vi);
        rollito(dock, -saca, 0, g, ROLLO, 0); rollito(dock, -saca, vi - ROLLO, g, ROLLO, 0);
    } else {
        XCopyArea(dpy, pm, dock, gc, x0, 0, (unsigned)vi, (unsigned)g, 0, -saca);
        rellena(dock, T.dock_borde, 0, p->lado == ARR ? g - 1 - saca : 0, vi, 1);
        rollito(dock, 0, -saca, ROLLO, g, 1); rollito(dock, vi - ROLLO, -saca, ROLLO, g, 1);
    }
    XFreePixmap(dpy, pm);
    if (editando) marcas(p, dock, W, H);
}

static void draw_dock(void) { for (int i = 0; i < n_pz; i++) if (pz[i].tipo == P_DOCK && pz[i].m >= 0 && pz[i].w) draw_dock_1(&pz[i]); }

/* le da a la ventana del dock el largo v y lo que asoma de la orilla, con las esquinas de adentro redondeadas */
static void dock_mide(Pieza *p, int v, int alto)
{
    int r = 5;
    if (alto < 1) alto = 1;
    p->vis = v; p->alto = alto;
    Rect q = dock_rect(p);
    XMoveResizeWindow(dpy, p->w, q.x, q.y, (unsigned)q.w, (unsigned)q.h);
    Pixmap m = XCreatePixmap(dpy, p->w, (unsigned)q.w, (unsigned)q.h, 1);
    GC g = XCreateGC(dpy, m, 0, NULL);
    XSetForeground(dpy, g, 0); XFillRectangle(dpy, m, g, 0, 0, (unsigned)q.w, (unsigned)q.h);
    XSetForeground(dpy, g, 1);
    int x = p->lado == IZQ ? -9 : 0, y = p->lado == ARR ? -9 : 0, w = q.w + (p->lado & (IZQ | DER) ? 9 : 0), h = q.h + (p->lado & (ARR | ABA) ? 9 : 0);
    XFillRectangle(dpy, m, g, x + r, y, (unsigned)(w - 2 * r), (unsigned)h);
    if (h > 2 * r) XFillRectangle(dpy, m, g, x, y + r, (unsigned)w, (unsigned)(h - 2 * r));
    for (int k = 0; k < 4; k++) XFillArc(dpy, m, g, k & 1 ? x + w - 2 * r - 1 : x, k & 2 ? y + h - 2 * r - 1 : y, 2 * r, 2 * r, 0, 360 * 64);
    XShapeCombineMask(dpy, p->w, ShapeBounding, 0, 0, m, ShapeSet);
    XFreeGC(dpy, g); XFreePixmap(dpy, m);
}

static void build_dock_1(Pieza *p)
{
    int x = 18, min = 0, v = parada(p), tope = (v ? p->r.h : p->r.w) - 80;
    p->n = 0;
    for (int i = 0; i < n_lanz && x < tope; i++) { p->it[p->n++] = (DockItem){ x, &lanz[i], NULL }; x += ICONO + 12; }
    for (Client *c = clients; c && p->n < MAXDOCK - 1 && x < tope; c = c->next) if (c->iconic) {
        if (!min++ && p->n) { p->it[p->n++] = (DockItem){ x, NULL, NULL }; x += 16; }
        p->it[p->n++] = (DockItem){ x, NULL, c }; x += ICONO + 12;
    }
    p->largo = x + 6; p->hover = -1;
    if (!p->n) { XUnmapWindow(dpy, p->w); XUnmapWindow(dpy, p->sensor); return; }
    int era = p->vis, a = p->alto; p->vis = p->largo; p->alto = 3;
    Rect s = dock_rect(p); p->vis = era; p->alto = a;
    XMoveResizeWindow(dpy, p->sensor, s.x, s.y, (unsigned)s.w, (unsigned)s.h);
    if (p->rollo) {
        if (!p->pest) XUnmapWindow(dpy, p->w); else dock_mide(p, PEST_W, PEST_H);
        XMapRaised(dpy, p->sensor);
        return;
    }
    XUnmapWindow(dpy, p->sensor);
    dock_mide(p, p->largo, T.dock_h);
    XMapWindow(dpy, p->w);
    draw_dock_1(p);
}

static void build_dock(void)
{
    XUnmapWindow(dpy, tip); tip_txt[0] = 0;
    for (int i = 0; i < n_pz; i++) if (pz[i].tipo == P_DOCK && pz[i].m >= 0 && pz[i].w) build_dock_1(&pz[i]);
    draw_barra();
}

static void draw_tip(void)
{
    int w = ancho(font, tip_txt, (int)strlen(tip_txt)); if (w > 300) w = 300;
    if (!tip_txt[0]) return;
    rellena(tip, T.menu_bg, 0, 0, w + 20, 22);
    texto(tip, font, T.menu_text, 10, 0, 22, tip_txt, 300, 0);
}

/* letrero junto a una pieza, a la altura "a" de su orilla */
static void pon_tip(Pieza *p, int a, const char *t)
{
    snprintf(tip_txt, sizeof tip_txt, "%s", t ? t : "");
    if (!tip_txt[0]) { XUnmapWindow(dpy, tip); return; }
    int w = ancho(font, tip_txt, (int)strlen(tip_txt)); if (w > 300) w = 300;
    w += 20;
    int x = parada(p) ? p->lado == IZQ ? p->r.x + p->r.w + 6 : p->r.x - w - 8 : a - w / 2;
    int y = parada(p) ? a - 11 : p->lado == ARR ? p->r.y + p->r.h + 6 : p->r.y - 30;
    Mon m = mon[p->m];
    if (x + w + 2 > m.x + m.w) x = m.x + m.w - w - 2;
    if (x < m.x) x = m.x;
    XMoveResizeWindow(dpy, tip, x, y, (unsigned)w, 22);
    XMapRaised(dpy, tip);
    draw_tip();
}

static void hover(Pieza *p, int x)
{
    int n = -1;
    if (p->tipo == P_BARRA) {
        if (x >= p->z_menu && p->paso > 0 && (x - p->z_menu) / p->paso < p->nt) n = (x - p->z_menu) / p->paso;
        if (n == p->hover) return;
        p->hover = n;
        draw_barra_1(p);
        if (parada(p) || p->paso < 110) pon_tip(p, (parada(p) ? p->r.y : p->r.x) + p->z_menu + n * p->paso + p->paso / 2, n < 0 ? NULL : p->t[n]->name);
        return;
    }
    if (p->rollo) { p->orilla = -1; return; }
    int o = x >= 0 && (x < ROLLO || x >= p->vis - ROLLO);
    if (o != p->orilla) { p->orilla = o; XDefineCursor(dpy, p->w, o ? cur_rollo[parada(p)] : cur_norm); }
    for (int i = 0; i < p->n; i++) if ((p->it[i].l || p->it[i].c) && x >= p->it[i].x - 4 && x < p->it[i].x + ICONO + 4) n = i;
    if (n == p->hover) return;
    p->hover = n;
    draw_dock_1(p);
    Rect r = dock_rect(p);
    pon_tip(p, n < 0 ? 0 : (parada(p) ? r.y : r.x) + p->it[n].x + ICONO / 2, n < 0 ? NULL : p->it[n].l ? p->it[n].l->label : p->it[n].c->name);
}

static int dock_arrastra(Pieza *p, XButtonEvent *b, int en_icono);
static void menu_pieza(Pieza *p, int x, int y);
static void clic_dock(Pieza *p, XButtonEvent *b)
{
    int x = parada(p) ? b->y : b->x;
    if (p->rollo || x < ROLLO || x >= p->vis - ROLLO) { if (b->button == Button1) dock_arrastra(p, b, 0); else if (b->button == Button3) menu_pieza(p, b->x_root, b->y_root); return; }
    hover(p, x);
    if (p->hover < 0) { if (b->button == Button1) dock_arrastra(p, b, 0); else if (b->button == Button3) menu_pieza(p, b->x_root, b->y_root); return; }
    DockItem d = p->it[p->hover];
    if (b->button == Button1 && dock_arrastra(p, b, 1)) return;  /* desde un icono tambien se puede jalar */
    Client *c = d.l ? ventana_de(d.l) : d.c;
    if (c && b->button == Button1) muestra(c);
    else if (d.l) spawn(d.l->cmd);                              /* clic de en medio o derecho = otra ventana */
}

/* ---------------------------------------------------------------- arrastres */
static void expose(XEvent *e)
{
    Window w = e->xexpose.window; Client *c;
    if (e->xexpose.count) return;
    Pieza *p = pieza_de(w, NULL);
    if (p) { if (p->tipo == P_BARRA) draw_barra_1(p); else draw_dock_1(p); }
    else if (w == tip) draw_tip();
    else if ((c = by_frame(w))) draw_frame(c);
}

/* siguiente movimiento del mouse; 0 = solto el boton */
static int arrastra(XEvent *e)
{
    for (;;) {
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ExposureMask, e);
        if (e->type == Expose) { expose(e); continue; }
        if (e->type == ButtonRelease) return 0;
        if (e->type != MotionNotify) continue;
        while (XCheckTypedEvent(dpy, MotionNotify, e)) ;
        return 1;
    }
}

static int grab_ptr(Cursor cur)
{
    return XGrabPointer(dpy, root, False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, cur, CurrentTime) == GrabSuccess;
}

static void drag_move(Client *c, int rx, int ry)
{
    if (c->full || !grab_ptr(cur_move)) return;
    int ox = c->x, oy = c->y;
    XEvent e;
    while (arrastra(&e)) {
        int mx = e.xmotion.x_root, my = e.xmotion.y_root;
        if (c->max) {                                           /* jalarla la regresa a su tamano */
            if (abs(mx - rx) + abs(my - ry) < 8) continue;
            int rel = (rx - c->x) * c->ow / c->cw;
            set_modo(c, 0, 0);
            ox = rx - rel; oy = ry - T.th / 2;
        }
        c->x = ox + mx - rx; c->y = oy + my - ry;
        int tope = area(mon_en(mx, my)).y;
        if (c->y < tope) c->y = tope;
        XMoveWindow(dpy, c->frame, c->x, c->y);
    }
    XUngrabPointer(dpy, CurrentTime);
    send_configure(c);
}

static void drag_resize(Client *c, int rx, int ry, int borde)
{
    if (c->full || fijo(c) || !grab_ptr(cur_borde[borde])) return;
    if (c->max) { c->max = 0; escribe_estado(c); draw_barra(); relayout(c); }
    int ox = c->x, oy = c->y, ow = c->cw, oh = c->ch, tope = area(mon_en(rx, ry)).y;
    XEvent e;
    while (arrastra(&e)) {
        int dx = e.xmotion.x_root - rx, dy = e.xmotion.y_root - ry;
        if (borde & ARR && oy + dy < tope) dy = tope - oy;
        int w = borde & DER ? ow + dx : borde & IZQ ? ow - dx : ow, h = borde & ABA ? oh + dy : borde & ARR ? oh - dy : oh;
        apply_hints(c, &w, &h);
        if (!(borde & (IZQ | DER))) w = ow;
        if (!(borde & (ARR | ABA))) h = oh;
        if (w == c->cw && h == c->ch) continue;
        c->cw = w; c->ch = h;
        if (borde & IZQ) c->x = ox + ow - w;                    /* la orilla contraria no se mueve */
        if (borde & ARR) c->y = oy + oh - h;
        relayout(c);
    }
    XUngrabPointer(dpy, CurrentTime);
}

/* que borde o esquina del marco esta debajo del mouse (0 = ninguno) */
static int zona(Client *c, int x, int y)
{
    int w = fw(c), h = fh(c), z = 0, esq = 22;
    if (!d_lado(c) || fijo(c)) return 0;
    if (y >= h - d_bot(c)) z = ABA; else if (y < 4) z = ARR;
    if (x < d_lado(c)) z |= IZQ; else if (x >= w - d_lado(c)) z |= DER;
    if (z == ABA || z == ARR) z |= x < esq ? IZQ : x >= w - esq ? DER : 0;
    if (z == IZQ || z == DER) z |= y < esq ? ARR : y >= h - esq ? ABA : 0;
    return z;
}

static void pon_cursor(Client *c, int z)
{
    if (z == c->zona) return;
    c->zona = z;
    XDefineCursor(dpy, c->frame, z ? cur_borde[z] : cur_norm);
}

/* ---------------------------------------------------------------- dock que se enrolla y se esconde */
static void reacomoda_ventanas(void);
static void pon_area(void);

static void dock_anima(Pieza *p, int v, int alto)
{
    int v0 = p->vis, a0 = p->alto, n = 8;
    for (int i = 1; i <= n; i++) {
        int k = n - i;
        dock_mide(p, v + (v0 - v) * k * k / (n * n), alto + (a0 - alto) * k * k / (n * n));
        draw_dock_1(p); XSync(dpy, False);
        usleep(14000);
    }
}

static Cursor cur_adentro(Pieza *p) { return cur_pest[p->lado == ABA ? 0 : p->lado == ARR ? 1 : p->lado == IZQ ? 2 : 3]; }

/* escondido: queda un sensor invisible en la orilla; al tocarlo sale la pestana */
static void pestana(Pieza *p, int si)
{
    p->pest_hasta = 0;
    if (!p->rollo || si == p->pest) return;
    p->pest = si;
    if (si) {
        dock_mide(p, PEST_W, 3); XMapRaised(dpy, p->w);
        XDefineCursor(dpy, p->w, cur_adentro(p));
        for (int a = 3; a <= PEST_H; a += 3) { dock_mide(p, PEST_W, a > PEST_H - 3 ? PEST_H : a); draw_dock_1(p); XSync(dpy, False); usleep(12000); }
    } else XUnmapWindow(dpy, p->w);
}

static void dock_pon(Pieza *p, int esconde)
{
    int cambia = p->rollo != esconde;
    pon_tip(p, 0, NULL); p->hover = -1;
    p->rollo = p->pest = 0;                                     /* mientras se mueve se dibuja completo */
    if (esconde) {
        if (p->alto > T.dock_h - 4 && p->vis < p->largo) dock_anima(p, PEST_W + 1, T.dock_h);     /* lo enrollaron de lado */
        dock_anima(p, p->vis, 1);
        p->rollo = 1;
        XUnmapWindow(dpy, p->w);
        XMapRaised(dpy, p->sensor);
    } else {
        XUnmapWindow(dpy, p->sensor);
        dock_anima(p, p->largo, T.dock_h);
        XDefineCursor(dpy, p->w, cur_norm);
    }
    if (cambia) { guarda_piezas(); coloca(); pon_area(); build_dock(); reacomoda_ventanas(); }
}

/* abierto: jalar una punta hacia el centro lo enrolla, y jalarlo hacia su orilla lo esconde.
 * escondido: la pestana se jala hacia adentro (o un clic) */
static int dock_arrastra(Pieza *p, XButtonEvent *b, int en_icono)          /* 1 = lo movieron, 0 = fue un clic */
{
    int vt = parada(p), era = p->rollo, eje = 0, dh = T.dock_h, bx = vt ? b->y : b->x;
    int cx = vt ? p->r.y + p->r.h / 2 : p->r.x + p->r.w / 2, lado = (vt ? b->y_root : b->x_root) < cx ? -1 : 1, rx = b->x_root, ry = b->y_root;
    int orilla = bx < ROLLO || bx >= p->vis - ROLLO, fuera = p->lado & (ABA | DER) ? 1 : -1;
    if (!grab_ptr(en_icono ? cur_norm : orilla && !era ? cur_rollo[vt] : cur_adentro(p))) return 0;
    if (!en_icono) { pon_tip(p, 0, NULL); p->hover = -1; }
    XEvent e;
    while (arrastra(&e)) {
        int mx = e.xmotion.x_root - rx, my = e.xmotion.y_root - ry;
        int dx = (vt ? my : mx) * lado, dy = (vt ? mx : my) * fuera;        /* dy > 0 = hacia la orilla de la pantalla */
        if (!eje) {
            if (en_icono ? dy < 12 : abs(dx) < 4 && abs(dy) < 4) continue;
            eje = era || !orilla || abs(dy) > abs(dx) ? 2 : 1;
        }
        p->rollo = 0;
        pon_tip(p, 0, NULL);
        int v = p->largo, a = dh;
        if (eje == 1) { v = p->largo + 2 * dx; v = v > p->largo ? p->largo : v < PEST_W + 1 ? PEST_W + 1 : v; }
        else if (era) {
            a = PEST_H - dy; a = a > dh ? dh : a < 6 ? 6 : a;
            v = PEST_W + (p->largo - PEST_W) * (a - 6) / (dh * 6 / 10); if (v > p->largo) v = p->largo;
            if (v <= PEST_W) v = PEST_W + 1;
        } else { a = dh - dy; a = a > dh ? dh : a < 6 ? 6 : a; }
        dock_mide(p, v, a); draw_dock_1(p);
    }
    XUngrabPointer(dpy, CurrentTime);
    int v = p->vis, a = p->alto;
    p->rollo = era;
    if (!eje) { if (era) dock_pon(p, 0); return 0; }
    if (eje == 1) dock_pon(p, v < p->largo * 2 / 3);
    else dock_pon(p, era ? a < dh * 45 / 100 : a < dh * 7 / 10); /* se decide segun hacia donde ibas */
    return 1;
}

/* ---------------------------------------------------------------- menus */
typedef struct { const char *label; int sep; } Item;

/* sirve de las dos formas: mantener y soltar (twm) o clic y clic */
static int menu_run(int x, int y, Item *it, int n)
{
    int w = 90, mh = T.menu_h, sep = 9, h = 2, iy[MAXMENU + 70];
    for (int i = 0; i < n; i++) {
        int tw = ancho(font, it[i].label, (int)strlen(it[i].label)); if (tw > w) w = tw;
        iy[i] = h - 1; h += it[i].sep ? sep : mh;
    }
    iy[n] = h - 1;
    if (w > 420) w = 420;
    w += T.pad * 2 + 8;
    int an = menu_ancla; menu_ancla = 0;                        /* sale de una barra que no esta arriba: crece hacia el otro lado */
    Mon m = mon[mon_en(an & DER ? x - 1 : x, an & ABA ? y - 1 : y)];
    if (an & ABA) y -= h + 2;
    if (an & DER) x -= w + 2;
    if (x + w + 2 > m.x + m.w) x = m.x + m.w - w - 2;
    if (y + h + 2 > m.y + m.h) y = m.y + m.h - h - 2;
    if (x < m.x) x = m.x;
    if (y < m.y) y = m.y;
    XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = T.menu_bg, .border_pixel = T.menu_border, .event_mask = ExposureMask };
    Window win = XCreateWindow(dpy, root, x, y, w, h, 1, depth, InputOutput, vis, CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask, &sa);
    XMapRaised(dpy, win);
    if (XGrabPointer(dpy, root, False, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, GrabModeAsync,
                     GrabModeAsync, None, cur_norm, CurrentTime) != GrabSuccess) { XDestroyWindow(dpy, win); return -1; }
    int sel = -1, last = -2, res = -1, primero = 1;
    XEvent e;
    for (;;) {
        if (sel != last) {
            last = sel;
            Pixmap pm = XCreatePixmap(dpy, win, w, h, depth);
            fill_tile(pm, &T.menu_bg_i, T.menu_bg, 0, 0, w, h);
            for (int i = 0; i < n; i++) {
                if (it[i].sep) { rellena(pm, T.dock_borde, 8, iy[i] + sep / 2, w - 16, 1); continue; }
                if (i == sel) fill_tile(pm, &T.menu_sel_i, T.menu_sel, 1, iy[i], w - 2, mh);
                texto(pm, font, i == sel ? T.menu_seltext : T.menu_text, T.pad + 2, iy[i], mh, it[i].label, w - T.pad * 2, 0);
            }
            XCopyArea(dpy, pm, win, gc, 0, 0, w, h, 0, 0);
            XFreePixmap(dpy, pm);
        }
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask | ExposureMask, &e);
        if (e.type == Expose) { if (e.xexpose.window == win) last = -2; else expose(&e); continue; }
        int ex = (e.type == MotionNotify ? e.xmotion.x_root : e.xbutton.x_root) - x - 1;
        int ey = (e.type == MotionNotify ? e.xmotion.y_root : e.xbutton.y_root) - y - 1;
        sel = -1;
        if (ex >= 0 && ex < w) for (int i = 0; i < n; i++) if (!it[i].sep && ey >= iy[i] && ey < iy[i + 1]) sel = i;
        if (e.type == ButtonRelease) {
            if (sel < 0 && primero) { primero = 0; continue; }
            res = sel; break;
        }
        if (e.type == ButtonPress && sel < 0) break;
    }
    XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, win);
    return res;
}

static int menu_propio;                 /* 1 = hay ~/.config/cwm/menu */
static void load_menu(void)
{
    char line[400];
    FILE *f = abre_config("menu");
    if (f) {
        while (fgets(line, sizeof line, f) && n_menu_items < MAXMENU) {
            line[strcspn(line, "\r\n")] = 0;
            char *bar = strchr(line, '|');
            if (!strcmp(line, "-")) { menu_items[n_menu_items++].sep = 1; continue; }
            if (line[0] == '#' || !bar) continue;
            *bar++ = 0;
            snprintf(menu_items[n_menu_items].label, 64, "%.63s", line);
            snprintf(menu_items[n_menu_items++].cmd, 256, "%.255s", bar);
        }
        fclose(f);
    }
    if (n_menu_items) { menu_propio = 1; return; }
    for (int i = 0; i < n_lanz && n_menu_items < MAXMENU; i++) {        /* sin archivo: lo mismo que el dock */
        memcpy(menu_items[n_menu_items].label, lanz[i].label, 64);
        memcpy(menu_items[n_menu_items++].cmd, lanz[i].cmd, 256);
    }
}

/* ---------------------------------------------------------------- salir, apagar y compania */
enum { S_NADA, S_SESION, S_SUSPENDER, S_HIBERNAR, S_REINICIAR, S_APAGAR };
static int saliendo;                    /* que se va a hacer cuando se cierren las ventanas */
static long sale_pregunta;              /* a que hora preguntar si alguna no se cierra */

static long ahora_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }

typedef struct { const char *txt, *sub; int gris, cara; Pic *ic; } Boton;       /* gris 1 = apagado, 2 = gris pero sirve; cara: 0 normal, 1 triste, 2 dormido */

/* cuadro en medio de la pantalla con Cain, un titulo y botones; devuelve el boton o -1 */
static int dialogo(const char *tit, const char *txt, Boton *b, int n, int grandes)
{
    int bw = grandes ? 116 : 176, bh = grandes ? 104 : 34, w = n * (bw + 10) + 30, ph = 104, h = ph + bh + 20, sel = -1, pinta = 1, res = -2;
    if (w < 520) w = 520;
    Window r, q; int px, py, i; unsigned mk;
    XQueryPointer(dpy, root, &r, &q, &px, &py, &i, &i, &mk);
    Mon m = mon[mon_en(px, py)];
    int x = m.x + (m.w - w) / 2, y = m.y + (m.h - h) / 2, x0 = (w - n * (bw + 10) + 10) / 2;
    XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = T.menu_bg, .border_pixel = T.menu_border, .event_mask = ExposureMask };
    Window win = XCreateWindow(dpy, root, x, y, (unsigned)w, (unsigned)h, 2, depth, InputOutput, vis, CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask, &sa);
    XMapRaised(dpy, win);
    if (XGrabPointer(dpy, root, False, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, GrabModeAsync, GrabModeAsync, None, cur_norm, CurrentTime) != GrabSuccess
        || XGrabKeyboard(dpy, root, False, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) {
        XUngrabPointer(dpy, CurrentTime); XDestroyWindow(dpy, win); return -1;
    }
    int bajo = -1;
    while (res == -2) {
        if (pinta) {
            pinta = 0;
            Pixmap pm = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h, depth);
            rellena(pm, T.menu_bg, 0, 0, w, h);
            rellena(pm, T.dock_bg, 0, h - bh - 30, w, bh + 30); rellena(pm, T.dock_borde, 0, h - bh - 30, w, 1);
            put_pic(pm, &T.cara[sel >= 0 ? b[sel].cara : 0], 22, 6);
            texto(pm, fontg, T.menu_text, 108, 12, 30, tit, w - 124, 0);
            const char *l2 = strchr(txt, '\n'); char l1[300];
            snprintf(l1, sizeof l1, "%.*s", l2 ? (int)(l2 - txt) : 299, txt);
            texto(pm, font, T.menu_text, 108, 40, 18, l1, w - 124, 0);
            if (l2) texto(pm, font, T.menu_text, 108, 58, 18, l2 + 1, w - 124, 0);
            for (int k = 0; k < n; k++) {
                int bx = x0 + k * (bw + 10), by = h - bh - 15, on = k == sel && b[k].gris != 1;
                unsigned long tc = on ? T.menu_seltext : b[k].gris ? T.dock_borde : T.menu_text;
                rellena(pm, on ? T.menu_border : T.dock_borde, bx, by, bw, bh);
                if (on) fill_tile(pm, &T.menu_sel_i, T.menu_sel, bx + 1, by + 1, bw - 2, bh - 2); else rellena(pm, T.menu_bg, bx + 1, by + 1, bw - 2, bh - 2);
                if (on) rellena(pm, T.menu_sel, bx + 1, by + T.menu_h, bw - 2, bh - 1 - T.menu_h);
                if (grandes) {
                    if (b[k].ic) put_pic(pm, b[k].ic, bx + (bw - b[k].ic->w) / 2, by + 10);
                    texto(pm, fontb, tc, bx + 2, by + 54, 20, b[k].txt, bw - 4, 1);
                    texto(pm, font, tc, bx + 2, by + 74, 18, b[k].sub, bw - 4, 1);
                } else texto(pm, fontb, tc, bx + 2, by, bh, b[k].txt, bw - 4, 1);
            }
            XCopyArea(dpy, pm, win, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0);
            XFreePixmap(dpy, pm);
        }
        XEvent e;
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask | KeyPressMask | ExposureMask, &e);
        if (e.type == Expose) { if (e.xexpose.window == win) pinta = 1; else expose(&e); continue; }
        if (e.type == KeyPress) {
            KeySym k = XLookupKeysym(&e.xkey, 0);
            pinta = 1;
            if (k == XK_Escape) res = -1;
            else if (k == XK_Left) sel = sel <= 0 ? n - 1 : sel - 1;
            else if (k == XK_Right || k == XK_Tab) sel = (sel + 1) % n;
            else if ((k == XK_Return || k == XK_KP_Enter) && sel >= 0) res = sel;
            continue;
        }
        int mx = (e.type == MotionNotify ? e.xmotion.x_root : e.xbutton.x_root) - x - 2, my = (e.type == MotionNotify ? e.xmotion.y_root : e.xbutton.y_root) - y - 2, s = -1;
        for (int k = 0; k < n; k++) if (mx >= x0 + k * (bw + 10) && mx < x0 + k * (bw + 10) + bw && my >= h - bh - 15 && my < h - 15) s = k;
        if (s != sel) { sel = s; pinta = 1; }
        if (e.type == ButtonPress && e.xbutton.button == Button1) {
            bajo = s;
            if (mx < 0 || my < 0 || mx >= w || my >= h) res = -1;
        } else if (e.type == ButtonRelease && e.xbutton.button == Button1) { if (s >= 0 && s == bajo) res = s; bajo = -1; }
    }
    XUngrabKeyboard(dpy, CurrentTime);
    XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, win);
    XSync(dpy, False);
    return res;
}

static void termina(void)               /* ya no queda nada abierto (o ya no importa) */
{
    int q = saliendo;
    saliendo = S_NADA;
    if (q == S_SESION) salir(0);
    if (q == S_REINICIAR) spawn("cwm-energia reiniciar");
    if (q == S_APAGAR) spawn("cwm-energia apagar");
}

/* primero les pide a las ventanas que se cierren, para que cada programa pregunte si falta guardar algo */
static void pide_salir(int que)
{
    saliendo = que;
    sale_pregunta = ahora_ms() + 5000;
    for (Client *c = clients, *s; c; c = s) { s = c->next; close_client(c); }
}

static void revisa_salida(void)
{
    if (!saliendo) return;
    static int antes; int hay = 0;
    for (Client *c = clients; c; c = c->next) hay++;
    if (!hay) { antes = 0; termina(); return; }
    if (hay != antes) sale_pregunta = ahora_ms() + (antes && hay > antes ? 25000 : 5000);    /* salio otra: el programa esta preguntando algo */
    antes = hay;
    if (ahora_ms() < sale_pregunta) return;
    char t[700]; int n = 0; size_t k = 0;
    for (Client *c = clients; c; c = c->next) {
        if (n < 3) k += (size_t)snprintf(t + k, sizeof t - k, "%s%.60s", n ? ", " : "", c->name);
        n++;
    }
    char txt[1200];
    snprintf(txt, sizeof txt, "%s%s\nSi hay algo sin guardar, se pierde al cerrar de todos modos.", t, n > 3 ? "..." : "");
    Boton b[3] = { { "Esperar", "", 0, 0, NULL }, { "Cancelar", "", 0, 0, NULL }, { "Cerrar de todos modos", "", 0, 1, NULL } };
    int r = dialogo(n == 1 ? "Todavía hay una ventana abierta" : "Todavía hay ventanas abiertas", txt, b, 3, 0);
    if (r == 2) termina();
    else if (r == 0) { sale_pregunta = ahora_ms() + 15000; if (clients) muestra(clients); }
    else saliendo = S_NADA;
}

static void menu_salida(void)
{
    char l[64]; int puede[6] = { 0 };
    FILE *p = popen("cwm-energia puede", "r");
    while (p && fgets(l, sizeof l, p)) {
        if (!strncmp(l, "apagar", 6)) puede[S_APAGAR] = 1;
        if (!strncmp(l, "reiniciar", 9)) puede[S_REINICIAR] = 1;
        if (!strncmp(l, "suspender", 9)) puede[S_SUSPENDER] = 1;
        if (!strncmp(l, "hibernar", 8)) puede[S_HIBERNAR] = 1;
    }
    if (p) pclose(p);
    const char *s = getenv("XDG_SEAT_PATH"), *g = getenv("XDG_GREETER_DATA_DIR");
    int entrada = (s && *s) || (g && *g) || getenv("DESKTOP_SESSION");
    Boton b[5] = {
        { "Cerrar sesión", entrada ? "a la entrada" : "a la terminal", 0, 1, &T.en[0] },
        { "Suspender", puede[S_SUSPENDER] ? "sigue encendida" : "no disponible", !puede[S_SUSPENDER], 2, &T.en[1] },
        { "Hibernar", puede[S_HIBERNAR] ? "guarda y apaga" : "falta configurar", puede[S_HIBERNAR] ? 0 : 2, 2, &T.en[2] },
        { "Reiniciar", puede[S_REINICIAR] ? "" : "no disponible", !puede[S_REINICIAR], 1, &T.en[3] },
        { "Apagar", puede[S_APAGAR] ? "" : "no disponible", !puede[S_APAGAR], 1, &T.en[4] } };
    int r = dialogo("¿Ya te vas?", "Al cerrar sesión, reiniciar o apagar se cierran primero tus ventanas.\nEsc o un clic afuera para quedarte.", b, 5, 1);
    if (r < 0) return;
    if (r == 2 && !puede[S_HIBERNAR]) { char c[300]; apps_en_terminal(c, sizeof c, "cwm-energia diagnostico", 1); spawn(c); return; }
    if (b[r].gris) return;
    if (r == 1) spawn("cwm-energia suspender");
    else if (r == 2) spawn("cwm-energia hibernar");
    else pide_salir(r == 0 ? S_SESION : r == 3 ? S_REINICIAR : S_APAGAR);
}

/* ---------------------------------------------------------------- panel de programas (boton de Cain) */
#define P_W 600
#define P_H 470
#define P_IZQ 176                       /* ancho de la columna de categorias */
#define P_ARR 46                        /* alto del buscador */
#define P_ABJ 40                        /* alto de los botones de abajo */
#define P_FIL 28
enum { F_APP, F_CMD, F_CORRE, F_MENU };
enum { CAT_TODOS = -1, CAT_CMD = 100, CAT_MENU = 101 };

typedef struct { int tipo, i; } Fila;
static Pic *app_ic;                     /* iconos ya cargados, uno por programa */
static char *app_ok;
static int n_app_ic;
static Fila *filas;
static int n_filas, cap_filas;

static void mete(int tipo, int i)
{
    if (n_filas == cap_filas && !(filas = realloc(filas, (size_t)(cap_filas += 512) * sizeof *filas))) die("sin memoria");
    filas[n_filas++] = (Fila){ tipo, i };
}

static void llena_filas(int cat, const char *q)
{
    char b[200], prim[200], t[300];
    n_filas = 0;
    apps_norm(b, q, sizeof b);
    char *z = b; while (*z == ' ') z++;
    if (*z) {                                                   /* buscando: primero los que empiezan asi */
        snprintf(prim, sizeof prim, "%.*s", (int)strcspn(z, " "), z);
        size_t k = strlen(z);
        for (int i = 0; i < n_apps; i++) if (!strncmp(apps[i].busca, z, k)) mete(F_APP, i);
        for (int i = 0; i < n_apps; i++) if (strncmp(apps[i].busca, z, k) && strstr(apps[i].busca, z)) mete(F_APP, i);
        int c = 0;
        mete(F_CORRE, 0);
        for (int i = 0; i < n_comandos && c < 200; i++) { apps_norm(t, comandos[i], sizeof t); if (!strncmp(t, prim, strlen(prim))) { mete(F_CMD, i); c++; } }
        return;
    }
    if (cat == CAT_CMD) for (int i = 0; i < n_comandos; i++) mete(F_CMD, i);
    else if (cat == CAT_MENU) { for (int i = 0; i < n_menu_items; i++) if (!menu_items[i].sep) mete(F_MENU, i); }
    else for (int i = 0; i < n_apps; i++) if (cat == CAT_TODOS || apps[i].cat == cat) mete(F_APP, i);
}

static void ejecuta_fila(Fila f, const char *q, int en_term)
{
    char c[3200];
    while (*q == ' ') q++;
    const char *cmd = f.tipo == F_APP ? apps[f.i].cmd : f.tipo == F_CMD ? comandos[f.i] : f.tipo == F_MENU ? menu_items[f.i].cmd : q;
    if (en_term || (f.tipo == F_APP && apps[f.i].terminal)) { apps_en_terminal(c, sizeof c, cmd, f.tipo != F_APP); spawn(c); }
    else spawn(cmd);
}

static void sale_de(Pieza *p, int a, int *x, int *y);
static void editor(void);
static void panel(Pieza *p)
{
    static int cat = CAT_TODOS;
    static const char *bot[6] = { "Fondo", "Color", "Acomodar", "Pantallas", "Reiniciar", "Salir..." };
    static Pic ic_gen, ic_cmd;
    if (apps_actualiza() || !app_ok) {
        for (int i = 0; i < n_app_ic; i++) if (app_ic[i].p) XRenderFreePicture(dpy, app_ic[i].p);
        free(app_ic); free(app_ok);
        app_ic = calloc((size_t)n_apps + 1, sizeof *app_ic); app_ok = calloc((size_t)n_apps + 1, 1); n_app_ic = n_apps;
    }
    if (!ic_gen.p) { ic_gen = load_pic("icono_app", 22); ic_cmd = load_pic("icono_terminal", 22); }

    struct { const char *n; int id, cuantos; } cats[N_CAT + 3]; int nc = 0, cuenta[N_CAT] = { 0 }, nm = 0;
    for (int i = 0; i < n_apps; i++) cuenta[apps[i].cat]++;
    for (int i = 0; i < n_menu_items; i++) nm += !menu_items[i].sep;
    if (menu_propio) { cats[nc].n = "Mi menú"; cats[nc].id = CAT_MENU; cats[nc++].cuantos = nm; }
    cats[nc].n = "Todos"; cats[nc].id = CAT_TODOS; cats[nc++].cuantos = n_apps;
    for (int i = 0; i < N_CAT; i++) if (cuenta[i]) { cats[nc].n = cat_nombre[i]; cats[nc].id = i; cats[nc++].cuantos = cuenta[i]; }
    cats[nc].n = "Comandos"; cats[nc].id = CAT_CMD; cats[nc++].cuantos = n_comandos;
    int hay = 0; for (int i = 0; i < nc; i++) hay |= cats[i].id == cat;
    if (!hay) cat = CAT_TODOS;

    if (!p) {                                                   /* con el teclado: la barra de la pantalla donde esta el mouse, o cualquiera */
        Window r, q; int mx, my, i; unsigned mk;
        XQueryPointer(dpy, root, &r, &q, &mx, &my, &i, &i, &mk);
        for (int k = 0; k < n_pz; k++) if (pz[k].tipo == P_BARRA && pz[k].m >= 0 && (!p || pz[k].m == mon_en(mx, my))) p = &pz[k];
    }
    int x, y, w = P_W, h = P_H, ch = 26, m = p ? p->m : mprim; Rect L = libre[m];
    if (h > L.h - 10) h = L.h - 10;
    if (w > L.w - 2) w = L.w - 2;
    if (p) sale_de(p, 0, &x, &y); else { x = L.x + (L.w - w) / 2; y = L.y + (L.h - h) / 2; }
    if (menu_ancla & ABA) y -= h + 2;
    if (menu_ancla & DER) x -= w + 2;
    if (y + h + 2 > L.y + L.h) y = L.y + L.h - h - 2;
    if (y < L.y) y = L.y;
    menu_ancla = 0;
    int vis_f = (h - P_ARR - P_ABJ) / P_FIL, ly = P_ARR, lw = w - P_IZQ;
    XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = T.menu_bg, .border_pixel = T.menu_border, .event_mask = ExposureMask };
    Window win = XCreateWindow(dpy, root, x, y, (unsigned)w, (unsigned)h, 1, depth, InputOutput, vis, CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask, &sa);
    XMapRaised(dpy, win);
    int ok = XGrabPointer(dpy, root, False, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, GrabModeAsync, GrabModeAsync, None, cur_norm, CurrentTime) == GrabSuccess;
    if (!ok || XGrabKeyboard(dpy, root, False, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) {
        XUngrabPointer(dpy, CurrentTime); XDestroyWindow(dpy, win); return;
    }
    char q[160] = ""; int sel = 0, sc = 0, enc_c = -1, enc_b = -1, pinta = 1, barra_sc = 0, accion = -1, hecho = 0, apretado = 0, corre = -1, term = 0;
    llena_filas(cat, q);
    XEvent e;
    while (!hecho) {
        if (pinta) {
            pinta = 0;
            if (sel >= n_filas) sel = n_filas - 1;
            if (sel < 0) sel = 0;
            if (sc > n_filas - vis_f) sc = n_filas - vis_f;
            if (sc < 0) sc = 0;
            Pixmap pm = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h, depth);
            rellena(pm, T.menu_bg, 0, 0, w, h);
            fill_tile(pm, &T.dock_i, T.dock_bg, 0, 0, w, P_ARR - 1); rellena(pm, T.dock_borde, 0, P_ARR - 1, w, 1);
            rellena(pm, T.menu_border, 12, 9, w - 24, 28); rellena(pm, T.menu_bg, 13, 10, w - 26, 26);
            int tx = q[0] ? texto(pm, font, T.menu_text, 22, 9, 28, q, w - 60, 0) : (texto(pm, font, T.dock_borde, 26, 9, 28, "Escribe para buscar un programa o ejecutar un comando", w - 60, 0), 0);
            rellena(pm, T.menu_sel, 22 + tx, 15, 2, 16);
            for (int i = 0; i < nc; i++) {
                int cy = P_ARR + 6 + i * ch, on = !q[0] && cats[i].id == cat; char n[16];
                if (cy + ch > h - P_ABJ) break;
                if (on) fill_tile(pm, &T.menu_sel_i, T.menu_sel, 6, cy, P_IZQ - 12, ch - 2);
                else if (i == enc_c) rellena(pm, T.dock_bg, 6, cy, P_IZQ - 12, ch - 2);
                snprintf(n, sizeof n, "%d", cats[i].cuantos);
                texto(pm, on ? fontb : font, on ? T.menu_seltext : T.menu_text, 16, cy, ch - 2, cats[i].n, P_IZQ - 66, 0);
                texto(pm, font, on ? T.menu_seltext : T.dock_borde, P_IZQ - 16 - ancho(font, n, (int)strlen(n)), cy, ch - 2, n, 0, 0);
            }
            rellena(pm, T.dock_borde, P_IZQ, P_ARR, 1, h - P_ARR - P_ABJ);
            if (!n_filas) texto(pm, font, T.dock_borde, P_IZQ, P_ARR, 60, "(nada por aquí)", lw, 1);
            for (int i = 0; i < vis_f && sc + i < n_filas; i++) {
                Fila f = filas[sc + i]; int fy = ly + 2 + i * P_FIL, on = sc + i == sel; char t[400]; Pic *ic = &ic_gen;
                if (on) fill_tile(pm, &T.menu_sel_i, T.menu_sel, P_IZQ + 6, fy, lw - 20, P_FIL - 1);
                if (f.tipo == F_APP) {
                    if (!app_ok[f.i]) { app_ok[f.i] = 1; app_ic[f.i] = pic_archivo(apps[f.i].icono, 22); }
                    if (app_ic[f.i].p) ic = &app_ic[f.i];
                    snprintf(t, sizeof t, "%s", apps[f.i].nombre);
                } else if (f.tipo == F_MENU) snprintf(t, sizeof t, "%s", menu_items[f.i].label);
                else { ic = &ic_cmd; if (f.tipo == F_CMD) snprintf(t, sizeof t, "%s", comandos[f.i]); else snprintf(t, sizeof t, "Ejecutar: %s", q); }
                put_pic(pm, ic, P_IZQ + 14 + (22 - ic->w) / 2, fy + (P_FIL - ic->h) / 2);
                texto(pm, f.tipo == F_CORRE ? fontb : font, on ? T.menu_seltext : T.menu_text, P_IZQ + 46, fy, P_FIL - 1, t, lw - 70, 0);
            }
            if (n_filas > vis_f) {
                int al = vis_f * P_FIL, hb = al * vis_f / n_filas; if (hb < 24) hb = 24;
                rellena(pm, T.dock_bg, w - 11, ly + 2, 8, al);
                rellena(pm, barra_sc ? T.menu_sel : T.dock_borde, w - 11, ly + 2 + (al - hb) * sc / (n_filas - vis_f), 8, hb);
            }
            fill_tile(pm, &T.dock_i, T.dock_bg, 0, h - P_ABJ, w, P_ABJ); rellena(pm, T.dock_borde, 0, h - P_ABJ, w, 1);
            for (int i = 0; i < 6; i++) {
                int bw = (w - 20) / 6, bx = 10 + i * bw;
                if (i == enc_b) fill_tile(pm, &T.menu_sel_i, T.menu_sel, bx + 3, h - P_ABJ + 7, bw - 6, 26);
                texto(pm, font, i == enc_b ? T.menu_seltext : T.barra_text, bx, h - P_ABJ + 7, 26, bot[i], bw, 1);
            }
            XCopyArea(dpy, pm, win, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0);
            XFreePixmap(dpy, pm);
        }
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask | KeyPressMask | ExposureMask, &e);
        if (e.type == Expose) { if (e.xexpose.window == win) pinta = 1; else expose(&e); continue; }
        if (e.type == KeyPress) {
            KeySym k; char t[16]; int n = XLookupString(&e.xkey, t, sizeof t - 1, &k, NULL); size_t lq = strlen(q); int antes = sel;
            pinta = 1; t[n > 0 ? n : 0] = 0;
            if (k == XK_Escape && q[0]) { q[0] = 0; llena_filas(cat, q); sel = sc = 0; }
            else if (k == XK_Escape || k == XK_Super_L || k == XK_Super_R) hecho = 1;
            else if (k == XK_Return || k == XK_KP_Enter) { if (n_filas) { corre = sel; term = (e.xkey.state & ShiftMask) != 0; hecho = 1; } }
            else if (k == XK_Up) sel--;
            else if (k == XK_Down) sel++;
            else if (k == XK_Prior) sel -= vis_f - 1;
            else if (k == XK_Next) sel += vis_f - 1;
            else if (k == XK_BackSpace) {
                while (lq && ((unsigned char)q[lq - 1] & 0xC0) == 0x80) lq--;
                if (lq) lq--;
                q[lq] = 0; llena_filas(cat, q); sel = sc = 0;
            } else if (n > 0 && (unsigned char)t[0] >= 32 && t[0] != 127 && lq < sizeof q - 4 && !(e.xkey.state & (ControlMask | Mod1Mask))) {
                unsigned char c = (unsigned char)t[0];                          /* latin1 -> UTF-8 */
                if (c < 128) { q[lq++] = (char)c; } else { q[lq++] = (char)(0xC0 | c >> 6); q[lq++] = (char)(0x80 | (c & 63)); }
                q[lq] = 0; llena_filas(cat, q); sel = sc = 0;
            }
            if (sel != antes && !hecho) {
                if (sel >= n_filas) sel = n_filas - 1;
                if (sel < 0) sel = 0;
                if (sel < sc) sc = sel;
                if (sel >= sc + vis_f) sc = sel - vis_f + 1;
            }
            continue;
        }
        int mx = (e.type == MotionNotify ? e.xmotion.x_root : e.xbutton.x_root) - x - 1, my = (e.type == MotionNotify ? e.xmotion.y_root : e.xbutton.y_root) - y - 1;
        int dentro = mx >= 0 && my >= 0 && mx < w && my < h, al = vis_f * P_FIL;
        int f = dentro && mx > P_IZQ && mx < w - 14 && my >= ly + 2 && my < ly + 2 + al ? sc + (my - ly - 2) / P_FIL : -1;
        int c = dentro && mx < P_IZQ && my >= P_ARR + 6 && my < h - P_ABJ ? (my - P_ARR - 6) / ch : -1;
        int b = dentro && my >= h - P_ABJ + 4 && mx >= 10 && mx < w - 10 ? (mx - 10) * 6 / (w - 20) : -1;
        if (f >= n_filas) f = -1;
        if (c >= nc) c = -1;
        if (barra_sc && e.type == MotionNotify && n_filas > vis_f) { sc = (my - ly - 2) * n_filas / al - vis_f / 2; pinta = 1; }
        else if (c != enc_c || b != enc_b || (f >= 0 && f != sel)) { enc_c = c; enc_b = b; if (f >= 0) sel = f; pinta = 1; }
        if (e.type == ButtonPress) {
            unsigned bt = e.xbutton.button;
            if (bt == Button4 || bt == Button5) { sc += bt == Button4 ? -3 : 3; pinta = 1; continue; }
            if (!dentro) { hecho = 1; continue; }
            apretado = 1;
            if (mx >= w - 14 && my >= ly && my < ly + al && n_filas > vis_f) { barra_sc = 1; sc = (my - ly - 2) * n_filas / al - vis_f / 2; pinta = 1; }
            else if (c >= 0) { cat = cats[c].id; q[0] = 0; llena_filas(cat, q); sel = sc = 0; pinta = 1; }
        } else if (e.type == ButtonRelease && e.xbutton.button <= Button3) {
            if (barra_sc) { barra_sc = 0; pinta = 1; }
            else if (apretado && f >= 0) { corre = f; term = e.xbutton.button == Button3; hecho = 1; }
            else if (apretado && b >= 0) { accion = b; hecho = 1; }
            apretado = 0;
        }
    }
    XUngrabKeyboard(dpy, CurrentTime);
    XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, win);
    if (corre >= 0 && corre < n_filas) ejecuta_fila(filas[corre], q, term);
    if (accion == 0) spawn("cwm-fondos");
    if (accion == 1) spawn("cwm-color");
    if (accion == 2) editor();
    if (accion == 3) spawn("cwm-pantallas");
    if (accion == 4) salir(1);
    if (accion == 5) menu_salida();
}

/* clic en el escritorio */
static int hay_escritorio(void) { return XGetSelectionOwner(dpy, XInternAtom(dpy, "_CFILEM_ESCRITORIO", False)) != None; }
static void main_menu(int x, int y)
{
    Item it[MAXMENU + 14]; int n = 0, k;
    it[n++] = (Item){ "Todos los programas...", 0 };
    it[n++] = (Item){ "", 1 };
    int esc = hay_escritorio() ? 3 : 0;
    if (esc) { it[n++] = (Item){ "Nueva carpeta...", 0 }; it[n++] = (Item){ "Pegar aquí", 0 }; it[n++] = (Item){ "", 1 }; }
    for (int i = 0; i < n_menu_items; i++) it[n++] = (Item){ menu_items[i].label, menu_items[i].sep };
    if (n_menu_items) it[n++] = (Item){ "", 1 };
    k = n;
    it[n++] = (Item){ "Cambiar el fondo...", 0 };
    it[n++] = (Item){ "Color de la barra...", 0 };
    it[n++] = (Item){ "Acomodar barra y dock...", 0 };
    it[n++] = (Item){ "Pantallas...", 0 };
    it[n++] = (Item){ "Reiniciar CWM", 0 };
    it[n++] = (Item){ "Salir...", 0 };
    int r = menu_run(x, y, it, n);
    if (r < 0) return;
    if (r == 0) panel(NULL);
    else if (esc && r == 2) spawn("cfilem --nueva-carpeta escritorio");
    else if (esc && r == 3) spawn("cfilem --pegar escritorio");
    else if (r < k) spawn(menu_items[r - 2 - esc].cmd);
    else if (r == k) spawn("cwm-fondos");
    else if (r == k + 1) spawn("cwm-color");
    else if (r == k + 2) editor();
    else if (r == k + 3) spawn("cwm-pantallas");
    else if (r == k + 4) salir(1);
    else menu_salida();
}

static void window_list(int x, int y)
{
    Item it[64]; Client *cl[64]; char lab[64][300]; int n = 0;
    for (Client *c = clients; c && n < 64; c = c->next) {
        snprintf(lab[n], 300, "%s%s", c->iconic ? "[min] " : "", c->name);
        it[n] = (Item){ lab[n], 0 }; cl[n++] = c;
    }
    if (!n) { it[0] = (Item){ "(sin ventanas)", 0 }; cl[0] = NULL; n = 1; }
    int r = menu_run(x, y, it, n);
    if (r >= 0 && cl[r]) muestra(cl[r]);
}

/* la pasa a otra pantalla en el mismo lugar relativo, y sigue maximizada si lo estaba */
static void manda_a(Client *c, int m)
{
    int mx = c->max, fl = c->full, de = mon_en(c->x + c->cw / 2, c->y + fh(c) / 2);
    set_modo(c, 0, 0);
    Rect a = area(de), b = area(m);
    int dx = c->x - a.x, dy = c->y - a.y, lx = b.w - fw(c) - 2, ly = b.h - fh(c) - 2;
    c->x = b.x + (dx > lx ? lx : dx); c->y = b.y + (dy > ly ? ly : dy);
    if (c->x < b.x) c->x = b.x;
    if (c->y < b.y) c->y = b.y;
    relayout(c);
    set_modo(c, mx, fl);
    raise_focus(c);
}

static void window_menu(Client *c, int x, int y)
{
    Item it[24] = { { "Minimizar", 0 }, { c->max ? "Restaurar" : "Maximizar", 0 }, { c->full ? "Quitar pantalla completa" : "Pantalla completa", 0 },
                    { "Mandar al fondo", 0 }, { "", 1 }, { "Cerrar", 0 }, { "Matar", 0 }, { "", 1 } };
    char lab[16][64]; int a[16], n = 0, yo = mon_en(c->x + c->cw / 2, c->y + fh(c) / 2);
    for (int i = 0; i < nmon && nmon > 1; i++) if (i != yo) {
        snprintf(lab[n], 64, "Pasar a la pantalla %s", mon[i].nombre);
        it[8 + n] = (Item){ lab[n], 0 }; a[n++] = i;
    }
    int r = menu_run(x, y, it, n ? 8 + n : 7);
    switch (r) {
    case 0: iconify(c); break;
    case 1: set_modo(c, !c->max, 0); break;
    case 2: set_modo(c, c->max, !c->full); break;
    case 3: XLowerWindow(dpy, c->frame); break;
    case 5: close_client(c); break;
    case 6: XKillClient(dpy, c->win); break;
    default: if (r >= 8) manda_a(c, a[r - 8]);
    }
}

/* ---------------------------------------------------------------- modo editor: poner barras y docks donde sea */
static void pon_barras(void);
static void arma_piezas(void);

static Rect marca_rect(Pieza *p, int k)         /* k: 0 = duplicar, 1 = quitar; dentro de la ventana de la pieza */
{
    int w = p->tipo == P_BARRA ? p->r.w : parada(p) ? T.dock_h : p->vis, h = p->tipo == P_BARRA ? p->r.h : parada(p) ? p->vis : T.dock_h;
    if (parada(p)) return (Rect){ (w - 26) / 2, h / 2 - 24 + k * 28, 26, 20 };
    return (Rect){ w / 2 - 30 + k * 34, (h - 20) / 2, 26, 20 };
}

static void marcas(Pieza *p, Drawable d, int w, int h)
{
    unsigned long c = p == ed_enc ? 0xff8800 : T.menu_sel;
    rellena(d, c, 0, 0, w, 2); rellena(d, c, 0, h - 2, w, 2); rellena(d, c, 0, 0, 2, h); rellena(d, c, w - 2, 0, 2, h);
    for (int k = 0; k < 2; k++) {
        Rect r = marca_rect(p, k);
        rellena(d, 0xffffff, r.x - 1, r.y - 1, r.w + 2, r.h + 2);
        rellena(d, k ? 0xc82c2c : 0x2f9e5a, r.x, r.y, r.w, r.h);
        rellena(d, 0xffffff, r.x + 7, r.y + 9, 12, 2);
        if (!k) rellena(d, 0xffffff, r.x + 12, r.y + 4, 2, 12);
    }
}

static int ocupado(int tipo, int m, int lado, const Pieza *menos)
{
    for (int i = 0; i < n_pz; i++) if (&pz[i] != menos && pz[i].tipo == tipo && pz[i].m == m && pz[i].lado == lado) return i + 1;
    return 0;
}

static void pieza_a(Pieza *p, int m, int lado)
{
    p->m = m; p->lado = lado;
    int casa = mon_llamado(p->tipo == P_BARRA ? cfg.barra : cfg.dock, mprim);
    snprintf(p->nom, sizeof p->nom, "%s", m == casa || !mon[m].nombre[0] ? "principal" : mon[m].nombre);
}

/* una copia: en otra pantalla en la misma orilla, o si no en otra orilla de esta */
static void agrega(int tipo, int m0, int lado)
{
    static const int orden[4] = { ARR, ABA, IZQ, DER };
    if (n_pz >= MAXPZ) return;
    for (int v = 0; v < 2; v++) for (int k = 0; k < (v ? 4 : 1); k++) for (int j = 0; j < nmon; j++) {
        int m = (m0 + j) % nmon, l = v ? orden[k] : lado;
        if (ocupado(tipo, m, l, NULL)) continue;
        Pieza *p = nueva_pieza(tipo, l, "principal");
        pieza_a(p, m, l);
        return;
    }
}

static void editor(void)
{
    static const char *bot[5] = { "+ Otra barra", "+ Otro dock", "De fábrica", "Cancelar", "Guardar" };
    Pieza antes[MAXPZ]; int n_antes = n_pz, w = 620, h = 128, m0 = mprim, res = -1, enc = -1, pinta = 1;
    if (editando) return;
    memcpy(antes, pz, sizeof antes);
    pon_tip(&pz[0], 0, NULL);
    editando = 1; ed_enc = NULL;
    for (int i = 0; i < n_pz; i++) { pz[i].era = pz[i].rollo; pz[i].rollo = pz[i].pest = 0; }
    pon_barras();
    int x = mon[m0].x + (mon[m0].w - w) / 2, y = mon[m0].y + (mon[m0].h - h) / 2, bw = (w - 20) / 5;
    XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = T.menu_bg, .border_pixel = T.menu_border, .event_mask = ExposureMask };
    unsigned long mk = CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask;
    Window win = XCreateWindow(dpy, root, x, y, (unsigned)w, (unsigned)h, 2, depth, InputOutput, vis, mk, &sa);
    sa.background_pixel = 0xff8800; sa.border_pixel = 0xffffff;
    Window sombra = XCreateWindow(dpy, root, 0, 0, 10, 10, 0, depth, InputOutput, vis, mk, &sa);
    XMapRaised(dpy, win);
    if (XGrabPointer(dpy, root, False, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, GrabModeAsync, GrabModeAsync, None, cur_norm, CurrentTime) != GrabSuccess
        || XGrabKeyboard(dpy, root, False, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) res = 3;
    Pieza *lleva = NULL; int dm = -1, dl = 0;                   /* la que se arrastra y donde caeria */
    while (res < 0) {
        if (pinta) {
            pinta = 0;
            Pixmap pm = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h, depth);
            fill_tile(pm, &T.menu_bg_i, T.menu_bg, 0, 0, w, h);
            texto(pm, fontg, T.menu_text, 18, 8, 28, "Modo editor", 0, 0);
            texto(pm, font, T.menu_text, 18, 38, 18, "Arrastra la barra o el dock a cualquier orilla, de cualquier pantalla.", w - 30, 0);
            texto(pm, font, T.menu_text, 18, 56, 18, "En cada uno: el botón verde lo duplica y el rojo lo quita.", w - 30, 0);
            for (int i = 0; i < 5; i++) {
                int bx = 10 + i * bw, by = h - 38;
                rellena(pm, T.dock_borde, bx + 3, by, bw - 6, 27);
                if (i == enc) fill_tile(pm, &T.menu_sel_i, T.menu_sel, bx + 4, by + 1, bw - 8, 25); else rellena(pm, T.menu_bg, bx + 4, by + 1, bw - 8, 25);
                texto(pm, i == 4 ? fontb : font, i == enc ? T.menu_seltext : T.menu_text, bx + 3, by, 27, bot[i], bw - 6, 1);
            }
            XCopyArea(dpy, pm, win, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0);
            XFreePixmap(dpy, pm);
        }
        XEvent e;
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask | KeyPressMask | ExposureMask, &e);
        if (e.type == Expose) { if (e.xexpose.window == win) pinta = 1; else expose(&e); continue; }
        if (e.type == KeyPress) {
            KeySym k = XLookupKeysym(&e.xkey, 0);
            if (k == XK_Escape) res = 3;
            if (k == XK_Return || k == XK_KP_Enter) res = 4;
            continue;
        }
        while (e.type == MotionNotify && XCheckTypedEvent(dpy, MotionNotify, &e)) ;
        int mx = e.type == MotionNotify ? e.xmotion.x_root : e.xbutton.x_root, my = e.type == MotionNotify ? e.xmotion.y_root : e.xbutton.y_root;
        int en = mx >= x + 10 && mx < x + w - 10 && my >= y + h - 38 && my < y + h - 9 ? (mx - x - 10) / bw : -1;
        if (en > 4) en = 4;
        if (en != enc) { enc = en; pinta = 1; }
        Pieza *q = NULL; int marca = -1, cambio = 0;
        if (!(mx >= x && mx < x + w && my >= y && my < y + h)) for (int i = 0; i < n_pz; i++) if (pz[i].m >= 0) {
            Rect r = pz[i].tipo == P_BARRA ? pz[i].r : dock_rect(&pz[i]);
            if (mx < r.x || my < r.y || mx >= r.x + r.w || my >= r.y + r.h) continue;
            q = &pz[i]; marca = -1;
            for (int k = 0; k < 2; k++) { Rect b = marca_rect(q, k); if (mx - r.x >= b.x && mx - r.x < b.x + b.w && my - r.y >= b.y && my - r.y < b.y + b.h) marca = k; }
        }
        if (!lleva && q != ed_enc) { ed_enc = q; draw_dock(); draw_barra(); }
        if (e.type == ButtonPress && e.xbutton.button == Button1) {
            if (en >= 0) {
                if (en >= 3) res = en;
                else if (en == 2) { arma_limpia(); piezas_de_fabrica(); cambio = 1; }
                else { agrega(en, mon_en(x + w / 2, y), en ? ABA : ARR); cambio = 1; }
            } else if (q && marca == 0) { agrega(q->tipo, q->m, q->lado); cambio = 1; }
            else if (q && marca == 1) {
                int vis = 0; for (int i = 0; i < n_pz; i++) vis += pz[i].m >= 0;
                if (vis > 1) {                                  /* la ultima no: te quedarias sin nada de que agarrarte */
                    XDestroyWindow(dpy, q->w); if (q->sensor) XDestroyWindow(dpy, q->sensor);
                    memmove(q, q + 1, (size_t)(&pz[n_pz] - (q + 1)) * sizeof *q); n_pz--; cambio = 1;
                }
            } else if (q) { lleva = q; dm = -1; XChangeActivePointerGrab(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, cur_move, CurrentTime); }
        }
        if (lleva && e.type == MotionNotify) {                  /* la orilla mas cercana de la pantalla donde anda el mouse */
            int m = mon_en(mx, my), l; Mon M = mon[m];
            double d[4] = { (double)(my - M.y) / M.h, (double)(M.y + M.h - my) / M.h, (double)(mx - M.x) / M.w, (double)(M.x + M.w - mx) / M.w };
            int k = 0; for (int i = 1; i < 4; i++) if (d[i] < d[k]) k = i;
            l = LADOS[k].l;
            if (m != dm || l != dl) {
                dm = m; dl = l;
                int g = lleva->tipo == P_DOCK ? T.dock_h : k > 1 ? BARRA_V : T.barra_h, L = lleva->tipo == P_DOCK ? lleva->largo : k > 1 ? M.h : M.w;
                int sx = k == 2 ? M.x : k == 3 ? M.x + M.w - g : M.x + (M.w - L) / 2, sy = k == 0 ? M.y : k == 1 ? M.y + M.h - g : M.y + (M.h - L) / 2;
                XMoveResizeWindow(dpy, sombra, sx, sy, (unsigned)(k > 1 ? g : L), (unsigned)(k > 1 ? L : g));
                XMapRaised(dpy, sombra); XRaiseWindow(dpy, win);
            }
        }
        if (lleva && e.type == ButtonRelease) {
            XUnmapWindow(dpy, sombra);
            XChangeActivePointerGrab(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, cur_norm, CurrentTime);
            if (dm >= 0 && (dm != lleva->m || dl != lleva->lado)) {
                int o = ocupado(lleva->tipo, dm, dl, lleva), m = lleva->m, l = lleva->lado;
                pieza_a(lleva, dm, dl);
                if (o) pieza_a(&pz[o - 1], m, l);               /* si ahi ya habia otra igual, cambian de lugar */
                cambio = 1;
            }
            lleva = NULL;
        }
        if (cambio) { ed_enc = NULL; ubica_piezas(); arma_piezas(); pon_barras(); XRaiseWindow(dpy, win); }
    }
    XUngrabKeyboard(dpy, CurrentTime); XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, win); XDestroyWindow(dpy, sombra);
    editando = 0; ed_enc = NULL;
    if (res == 4) { for (int i = 0; i < n_pz; i++) pz[i].rollo = pz[i].era; guarda_piezas(); }
    else {
        arma_limpia();
        n_pz = n_antes; memcpy(pz, antes, sizeof antes);
        for (int i = 0; i < n_pz; i++) { pz[i].w = pz[i].sensor = 0; pz[i].pest = 0; }
        ubica_piezas(); arma_piezas();
    }
    pon_barras();
    reacomoda_ventanas();
}

static void menu_pieza(Pieza *p, int x, int y)
{
    Item it[5] = { { "Acomodar barra y dock...", 0 }, { "Color de la barra...", 0 }, { "Pantallas...", 0 }, { p->rollo ? "Sacar el dock" : "Esconder el dock", 0 } };
    menu_ancla = p->lado;
    int r = menu_run(x, y, it, p->tipo == P_DOCK ? 4 : 3);
    if (r == 0) editor();
    if (r == 1) spawn("cwm-color");
    if (r == 2) spawn("cwm-pantallas");
    if (r == 3) dock_pon(p, !p->rollo);
}

/* donde poner un menu que sale de la pieza, a la altura "a" */
static void sale_de(Pieza *p, int a, int *x, int *y)
{
    menu_ancla = p->lado;
    *x = p->lado == IZQ ? p->r.x + p->r.w : p->lado == DER ? p->r.x : p->r.x + a;
    *y = p->lado == ARR ? p->r.y + p->r.h : p->lado == ABA ? p->r.y : p->r.y + a;
}

static void clic_barra(Pieza *p, XButtonEvent *b)
{
    int a = parada(p) ? b->y : b->x, x, y, i = a >= p->z_menu && p->paso > 0 ? (a - p->z_menu) / p->paso : -1;
    pon_tip(p, 0, NULL);
    if (i >= 0 && i < p->nt) {
        Client *c = p->t[i];
        sale_de(p, p->z_menu + i * p->paso, &x, &y);
        if (b->button == Button1) { menu_ancla = 0; if (c == focused && !c->iconic) iconify(c); else muestra(c); }
        else if (b->button == Button2) { menu_ancla = 0; close_client(c); }
        else if (b->button == Button3) window_menu(c, x, y);
        return;
    }
    if (b->button == Button3) { menu_pieza(p, b->x_root, b->y_root); return; }
    if (b->button != Button1 && b->button != Button2) return;
    if (a < p->z_menu) panel(p);
    else if (a >= p->z_poder) menu_salida();
    else { sale_de(p, a, &x, &y); window_list(x, y); }
}

/* ---------------------------------------------------------------- eventos */
static void cycle(void)
{
    Client *c = focused ? focused->next : clients;
    for (int v = 0; v < 2; v++) {
        for (; c; c = c->next) if (!c->iconic && c != focused) { raise_focus(c); return; }
        c = clients;
    }
}

static int btn_hit(int x, int y)
{
    int y0 = (T.th - T.btn) / 2;
    if (y >= y0 && y < y0 + T.btn) for (int i = 0; i < NBTN; i++) if (x >= btn_x(i) && x < btn_x(i) + T.btn) return i;
    return -1;
}

/* Cain pone ojitos tristes cuando el mouse se le acerca al boton de cerrar */
static void pon_triste(Client *c)
{
    Client *antes = triste;
    if (c == antes) return;
    triste = c;
    if (antes) draw_frame(antes);
    if (c) draw_frame(c);
}

static void on_press_frame(XButtonEvent *b, Client *c)
{
    static Time ult; static Window ult_w;
    int z = zona(c, b->x, b->y);
    if (z || b->y >= d_top(c)) {
        if (b->button == Button1) { raise_focus(c); if (z) drag_resize(c, b->x_root, b->y_root, z); }
        return;
    }
    if (b->button == Button3) { raise_focus(c); window_menu(c, b->x_root, b->y_root); return; }
    if (b->button != Button1) return;
    int hit = btn_hit(b->x, b->y);
    if (hit >= 0) {                                     /* actua al soltar, si sigues sobre el boton */
        XEvent e;
        XMaskEvent(dpy, ButtonReleaseMask, &e);
        if (btn_hit(e.xbutton.x_root - c->x - d_bw(c), e.xbutton.y_root - c->y - d_bw(c)) != hit) return;
        if (hit == B_CLOSE) close_client(c);
        else if (hit == B_MIN) iconify(c);
        else set_modo(c, !c->max, 0);
        return;
    }
    raise_focus(c);
    if (ult_w == c->win && b->time - ult < 350) { ult_w = 0; set_modo(c, !c->max, 0); return; }     /* doble clic */
    ult = b->time; ult_w = c->win;
    drag_move(c, b->x_root, b->y_root);
}

static void on_press_client(XButtonEvent *b, Client *c)
{
    if (b->state & Mod1Mask) {
        XAllowEvents(dpy, AsyncPointer, CurrentTime);
        raise_focus(c);
        if (b->button == Button1) drag_move(c, b->x_root, b->y_root);
        else if (b->button == Button3) {                /* la orilla o esquina mas cercana */
            int tx = 3 * (b->x_root - c->x) / fw(c), ty = 3 * (b->y_root - c->y) / fh(c);
            int z = (tx < 1 ? IZQ : tx > 1 ? DER : 0) | (ty < 1 ? ARR : ty > 1 ? ABA : 0);
            drag_resize(c, b->x_root, b->y_root, z ? z : DER | ABA);
        }
        return;
    }
    if (c != focused || b->button == Button1) raise_focus(c);
    XAllowEvents(dpy, ReplayPointer, CurrentTime);
}

static void mensaje(XClientMessageEvent *m)
{
    Client *c = by_win(m->window);
    if (m->window == root && m->message_type == XInternAtom(dpy, "_CWM_RECARGA", False)) {
        if (m->data.l[0] == 1) { color_barra(); draw_barra(); }
        else if (m->data.l[0] == 2) editor();
        else { lee_config(); rr_cambio = 1; }
    }
    if (!c) return;
    long *l = m->data.l;
    if (m->message_type == A[NET_ACTIVE]) muestra(c);
    else if (m->message_type == A[NET_CLOSE]) close_client(c);
    else if (m->message_type == A[NET_STATE]) {
        int mx = c->max, fl = c->full;
        for (int i = 1; i <= 2; i++) {
            if (!l[i]) continue;
            if ((Atom)l[i] == A[NET_FULL]) fl = l[0] == 2 ? !c->full : (int)l[0];
            if ((Atom)l[i] == A[NET_MAXV] || (Atom)l[i] == A[NET_MAXH]) mx = l[0] == 2 ? !c->max : (int)l[0];
        }
        set_modo(c, mx, fl);
    } else if (m->message_type == A[NET_MOVERESIZE]) {
        if (l[2] == 8) drag_move(c, (int)l[0], (int)l[1]);
        else if (l[2] >= 0 && l[2] < 8) {
            static const int d[8] = { ARR | IZQ, ARR, ARR | DER, DER, ABA | DER, ABA, ABA | IZQ, IZQ };
            drag_resize(c, (int)l[0], (int)l[1], d[l[2]]);
        }
    } else if (m->message_type == XInternAtom(dpy, "WM_CHANGE_STATE", False) && l[0] == IconicState) iconify(c);
}

static void pon_area(void)              /* EWMH solo tiene un area para todo el escritorio: cuentan las orillas de afuera */
{
    int a = 0, b = sh, i = 0, d = sw;
    for (int m = 0; m < nmon; m++) {
        Rect l = libre[m]; Mon o = mon[m];
        if (o.y == 0 && l.y > a) a = l.y;
        if (o.y + o.h == sh && l.y + l.h < b) b = l.y + l.h;
        if (o.x == 0 && l.x > i) i = l.x;
        if (o.x + o.w == sw && l.x + l.w < d) d = l.x + l.w;
    }
    long wa[4] = { i, a, d - i, b - a };
    prop32(root, NET_WORKAREA, XA_CARDINAL, wa, 4);
}

static void arma_limpia(void)
{
    for (int i = 0; i < n_pz; i++) {
        if (pz[i].w) XDestroyWindow(dpy, pz[i].w);
        if (pz[i].sensor) XDestroyWindow(dpy, pz[i].sensor);
        pz[i].w = pz[i].sensor = 0;
    }
}

static void arma_piezas(void)           /* les hace ventana a las que no tienen, y se la quita a las que no se ven */
{
    XSetWindowAttributes sa = { .override_redirect = True, .event_mask = ExposureMask | ButtonPressMask | PointerMotionMask | LeaveWindowMask | EnterWindowMask };
    XSetWindowAttributes ss = { .override_redirect = True, .event_mask = EnterWindowMask };
    for (int i = 0; i < n_pz; i++) {
        Pieza *p = &pz[i];
        if (p->m < 0 && p->w) { XDestroyWindow(dpy, p->w); if (p->sensor) XDestroyWindow(dpy, p->sensor); p->w = p->sensor = 0; }
        if (p->m < 0 || p->w) continue;
        p->w = XCreateWindow(dpy, root, -200, -200, 10, 10, 0, depth, InputOutput, vis, CWOverrideRedirect | CWEventMask, &sa);
        if (p->tipo == P_DOCK) p->sensor = XCreateWindow(dpy, root, -200, -200, 10, 3, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect | CWEventMask, &ss);
    }
}

static void pon_barras(void)
{
    coloca();
    for (int i = 0; i < n_pz; i++) if (pz[i].tipo == P_BARRA && pz[i].m >= 0 && pz[i].w) {
        Rect r = pz[i].r;
        XMoveResizeWindow(dpy, pz[i].w, r.x, r.y, (unsigned)r.w, (unsigned)r.h);
        XMapWindow(dpy, pz[i].w);
    }
    pon_area();
    build_dock();
}

static void arranca_fondo(void)
{
    char *fa[] = { "cwm-fondo", "--tema", tema_dir, NULL };
    if (fondo_pid > 0) kill(fondo_pid, SIGTERM);
    fondo_pid = getenv("CWM_SIN_FONDO") ? 0 : lanza(fa);
}

/* los iconos del escritorio los pone CFileM.  ~/.config/cwm/escritorio con la palabra "no" los quita */
static void arranca_escritorio(void)
{
    char p[700], l[20] = ""; const char *h = getenv("HOME"), *x = getenv("CWM_CONFIG"); char t[80], *v[] = { "cfilem", "--escritorio", NULL };
    if (x) snprintf(p, sizeof p, "%.600s/escritorio", x); else snprintf(p, sizeof p, "%.600s/.config/cwm/escritorio", h ? h : "");
    FILE *f = fopen(p, "r"); if (f) { if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); }
    if (strncmp(l, "no", 2) && !getenv("CWM_SIN_FONDO") && primero_instalado("cfilem", t, sizeof t)) lanza(v);
}

static unsigned long firma_salidas(void)                /* cambia cuando conectan o desconectan un monitor */
{
    unsigned long f = 0;
    XRRScreenResources *r = XRRGetScreenResourcesCurrent(dpy, root);
    for (int i = 0; r && i < r->noutput; i++) {
        XRROutputInfo *o = XRRGetOutputInfo(dpy, r, r->outputs[i]);
        if (o && o->connection == RR_Connected) f = f * 31 + r->outputs[i];
        if (o) XRRFreeOutputInfo(o);
    }
    if (r) XRRFreeScreenResources(r);
    return f;
}

static void reacomoda_ventanas(void)
{
    for (Client *c = clients; c; c = c->next) {         /* que ninguna ventana se quede en una pantalla que ya no esta */
        int mx = c->max, fl = c->full, cx = c->x + c->cw / 2, cy = c->y + 10, m = mon_en(cx, cy);
        Client *f = focused;
        if (mx || fl) set_modo(c, 0, 0);
        Rect a = area(m); int alto = fh(c) + 2;
        if (c->x > a.x + a.w - 60 || c->x + c->cw < a.x + 60) c->x = a.x + (a.w > c->cw ? (a.w - c->cw) / 2 : 0);
        if (c->y > a.y + a.h - 30) c->y = a.y + (a.h > alto ? (a.h - alto) / 2 : 0);
        if (c->x < a.x && c->x + 40 > a.x) c->x = a.x;
        if (c->y < a.y) c->y = a.y;
        relayout(c);
        if (mx || fl) set_modo(c, mx, fl);
        if (c->iconic) XUnmapWindow(dpy, c->frame);
        if (f != focused && f) set_focus(f);
    }
    if (focused) raise_focus(focused);
}

static void cambian_pantallas(void)
{
    Window r; int x, y; unsigned w, h, b, d;
    if (XGetGeometry(dpy, root, &r, &x, &y, &w, &h, &b, &d)) { sw = (int)w; sh = (int)h; }
    lee_monitores();
    ubica_piezas(); arma_piezas();
    pon_barras();
    reacomoda_ventanas();
    arranca_fondo();
    unsigned long f = rr_base >= 0 ? firma_salidas() : 0;
    if (f != conectadas) { conectadas = f; if (en_path("cwm-pantallas")) spawn("cwm-pantallas --auto"); }
}

static void handle(XEvent *e)
{
    Client *c; Pieza *p; int sen;
    switch (e->type) {
    case MapRequest:
        if ((c = by_win(e->xmaprequest.window))) muestra(c); else manage(e->xmaprequest.window, 0);
        break;
    case ConfigureRequest: {
        XConfigureRequestEvent *r = &e->xconfigurerequest;
        if ((c = by_win(r->window))) {
            if (c->max || c->full) { send_configure(c); break; }
            if (r->value_mask & CWWidth) c->cw = r->width;
            if (r->value_mask & CWHeight) c->ch = r->height;
            if (r->value_mask & CWX) c->x = r->x - d_bw(c) - d_lado(c);
            if (r->value_mask & CWY) c->y = r->y - d_bw(c) - d_top(c);
            int tope = area(mon_en(c->x + c->cw / 2, c->y + 1)).y;
            if (c->y < tope) c->y = tope;
            relayout(c);
        } else {
            XWindowChanges wc = { .x = r->x, .y = r->y, .width = r->width, .height = r->height,
                                  .border_width = r->border_width, .sibling = r->above, .stack_mode = r->detail };
            XConfigureWindow(dpy, r->window, (unsigned)r->value_mask, &wc);
        }
        break; }
    case ConfigureNotify:                                       /* cambio la resolucion o los monitores */
        if (e->xconfigure.window == root && (e->xconfigure.width != sw || e->xconfigure.height != sh)) {
            rr_cambio = 1;
        }
        break;
    case UnmapNotify:           /* al reparentar tambien llega uno por la raiz: ese no cuenta */
        if ((c = by_win(e->xunmap.window)) && e->xunmap.event == c->frame) unmanage(c, 0);
        break;
    case DestroyNotify: if ((c = by_win(e->xdestroywindow.window))) unmanage(c, 1); break;
    case ClientMessage: mensaje(&e->xclient); break;
    case PropertyNotify:
        if ((c = by_win(e->xproperty.window))) {
            Atom a = e->xproperty.atom;
            if (a == XA_WM_NAME || a == A[NET_NAME]) { read_title(c); draw_frame(c); draw_barra(); }
            else if (a == XA_WM_NORMAL_HINTS) read_hints(c);
            else if (a == A[NET_ICON]) { if (c->icon.p) { XRenderFreePicture(dpy, c->icon.p); XRenderFreePicture(dpy, c->mini.p); } c->icon = c->mini = (Pic){ 0, 0, 0 }; read_icon(c); draw_dock(); draw_barra(); }
        }
        break;
    case Expose: expose(e); break;
    case MotionNotify:
        if ((p = pieza_de(e->xmotion.window, NULL))) hover(p, parada(p) ? e->xmotion.y : e->xmotion.x);
        else if ((c = by_frame(e->xmotion.window))) {
            int suyo = e->xmotion.subwindow == None;
            pon_cursor(c, suyo ? zona(c, e->xmotion.x, e->xmotion.y) : 0);
            pon_triste(suyo && d_top(c) && btn_hit(e->xmotion.x, e->xmotion.y) == B_CLOSE ? c : NULL);
        }
        break;
    case LeaveNotify:
        if ((p = pieza_de(e->xcrossing.window, NULL))) { hover(p, -99); if (p->pest) p->pest_hasta = ahora_ms() + 700; }
        else if ((c = by_frame(e->xcrossing.window))) { pon_cursor(c, 0); if (triste == c) pon_triste(NULL); }
        break;
    case EnterNotify:
        if ((p = pieza_de(e->xcrossing.window, &sen))) { if (sen) pestana(p, 1); else p->pest_hasta = 0; }
        break;
    case ButtonPress: {
        XButtonEvent *b = &e->xbutton;
        if ((p = pieza_de(b->window, NULL))) { if (p->tipo == P_BARRA) clic_barra(p, b); else clic_dock(p, b); }
        else if ((c = by_frame(b->window))) on_press_frame(b, c);
        else if ((c = by_win(b->window))) on_press_client(b, c);
        else if (b->window == root) { if (b->button == Button2) window_list(b->x_root, b->y_root); else if (b->button <= Button3) main_menu(b->x_root, b->y_root); }
        break; }
    case KeyPress: {
        KeySym k = XLookupKeysym(&e->xkey, 0);
        char t[64];
        if (k == XK_Delete) menu_salida();
        else if (k == XK_Tab) cycle();
        else if (k == XK_F4 && focused) close_client(focused);
        else if (k == XK_F10 && focused) set_modo(focused, !focused->max, 0);
        else if (k == XK_F11 && focused) set_modo(focused, focused->max, !focused->full);
        else if (k == XK_Return && primero_instalado("cterminal lxterminal xterm urxvt st x-terminal-emulator", t, sizeof t)) spawn(t);
        else if (k == XK_Super_L || k == XK_Super_R || k == XK_F2) panel(NULL);
        else if (k == XK_F12 && focused && nmon > 1) manda_a(focused, (mon_en(focused->x + focused->cw / 2, focused->y + 10) + 1) % nmon);
        break; }
    default:
        if (rr_base >= 0 && (e->type == rr_base + RRScreenChangeNotify || e->type == rr_base + RRNotify)) { XRRUpdateConfiguration(e); rr_cambio = 1; }
    }
}

/* cwm --identificar NOMBRE:1,NOMBRE:2   un numero grande en cada pantalla durante 3 segundos */
static int identifica(const char *arg)
{
    char p[200], n[16];
    snprintf(p, sizeof p, "%s:bold:pixelsize=170", T.fuente);
    XftFont *g = XftFontOpenName(dpy, scr, p);
    Window w[16];
    XSetWindowAttributes sa = { .override_redirect = True, .border_pixel = T.menu_bg, .background_pixel = T.act_bg };
    for (int i = 0; i < nmon; i++) {
        w[i] = XCreateWindow(dpy, root, mon[i].x + mon[i].w / 2 - 170, mon[i].y + mon[i].h / 2 - 140, 340, 280, 6, depth, InputOutput,
                             vis, CWOverrideRedirect | CWBorderPixel | CWBackPixel, &sa);
        XMapRaised(dpy, w[i]);
    }
    for (int k = 0; k < 30; k++) {
        XSync(dpy, False);
        for (int i = 0; i < nmon && k % 10 == 0; i++) {
            XClearWindow(dpy, w[i]);
            snprintf(n, sizeof n, "%d", i + 1);
            snprintf(p, sizeof p, "%s:", mon[i].nombre);
            for (const char *q = arg; q && *q; q = strchr(q, ',') ? strchr(q, ',') + 1 : "")
                if (!strncmp(q, p, strlen(p))) snprintf(n, sizeof n, "%d", atoi(q + strlen(p)));
            XRaiseWindow(dpy, w[i]);
            if (g) texto(w[i], g, T.act_text, 0, 10, 200, n, 340, 1);
            snprintf(p, sizeof p, "%s  %dx%d", mon[i].nombre, mon[i].w, mon[i].h);
            texto(w[i], fontb, T.act_text, 0, 225, 30, p, 340, 1);
        }
        XSync(dpy, False);
        usleep(100000);
    }
    return 0;
}

static XftFont *abre_fuente(int px, const char *extra)
{
    char n[200]; snprintf(n, sizeof n, "%s:pixelsize=%d%s", T.fuente, px, extra);
    XftFont *f = XftFontOpenName(dpy, scr, n);
    if (!f) die("no encuentro ninguna fuente (instala dejavu-fonts-ttf)");
    return f;
}

int main(int argc, char **argv)
{
    g_argv = argv;
    const char *ident = NULL, *aviso = NULL; int recarga = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { puts("cwm " VERSION); return 0; }
        if (!strcmp(argv[i], "-display") && i + 1 < argc) setenv("DISPLAY", argv[++i], 1);
        if (!strcmp(argv[i], "--recargar")) recarga = 1;
        if (!strcmp(argv[i], "--recolorear")) recarga = 2;      /* solo la barra: cwm-color */
        if (!strcmp(argv[i], "--editar")) recarga = 3;          /* abre el modo editor */
        if (!strcmp(argv[i], "--aviso") && i + 1 < argc) aviso = argv[++i];
        if (!strcmp(argv[i], "--identificar")) ident = i + 1 < argc ? argv[++i] : "";
    }
    if (!(dpy = XOpenDisplay(NULL))) die("no puedo abrir el display");
    scr = DefaultScreen(dpy); root = RootWindow(dpy, scr); depth = DefaultDepth(dpy, scr); vis = DefaultVisual(dpy, scr);
    sw = DisplayWidth(dpy, scr); sh = DisplayHeight(dpy, scr);
    if (recarga) {                                      /* le avisa al CWM que ya esta corriendo */
        XEvent e = { .xclient = { .type = ClientMessage, .window = root, .message_type = XInternAtom(dpy, "_CWM_RECARGA", False), .format = 32 } };
        e.xclient.data.l[0] = recarga - 1;
        XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
        XCloseDisplay(dpy);
        return 0;
    }
    if (aviso) {
        gc = XCreateGC(dpy, root, 0, NULL); cur_norm = XCreateFontCursor(dpy, XC_left_ptr);
        load_tema(); font = abre_fuente(12, ""); fontb = abre_fuente(12, ":bold"); fontg = abre_fuente(18, ":bold");
        lee_monitores();
        Boton b = { "Ni modo", "", 0, 0, NULL };
        return dialogo("No se pudo", aviso, &b, 1, 0) < 0;
    }
    if (ident) {
        gc = XCreateGC(dpy, root, 0, NULL);
        load_tema(); font = abre_fuente(12, ""); fontb = abre_fuente(12, ":bold"); fontg = abre_fuente(18, ":bold");
        lee_monitores();
        return identifica(ident);
    }
    struct sigaction si = { .sa_handler = SIG_IGN, .sa_flags = SA_NOCLDWAIT };
    sigaction(SIGCHLD, &si, NULL);

    wm_error = 1;
    XSetErrorHandler(xerr);
    XSelectInput(dpy, root, SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask | ButtonPressMask);
    XSync(dpy, False);
    if (wm_error == 2) die("ya hay otro gestor de ventanas corriendo");
    wm_error = 0;

    XInternAtoms(dpy, atom_names, NATOMS, False, A);
    gc = XCreateGC(dpy, root, 0, NULL);
    XSetGraphicsExposures(dpy, gc, False);
    cur_norm = XCreateFontCursor(dpy, XC_left_ptr);
    cur_move = XCreateFontCursor(dpy, XC_fleur);
    static const struct { int z; unsigned f; } cz[] = {
        { IZQ, XC_left_side }, { DER, XC_right_side }, { ARR, XC_top_side }, { ABA, XC_bottom_side }, { ARR | IZQ, XC_top_left_corner },
        { ARR | DER, XC_top_right_corner }, { ABA | IZQ, XC_bottom_left_corner }, { ABA | DER, XC_bottom_right_corner } };
    for (int i = 0; i < 8; i++) cur_borde[cz[i].z] = XCreateFontCursor(dpy, cz[i].f);
    cur_rollo[0] = XCreateFontCursor(dpy, XC_sb_h_double_arrow); cur_rollo[1] = XCreateFontCursor(dpy, XC_sb_v_double_arrow);
    static const unsigned fl[4] = { XC_sb_up_arrow, XC_sb_down_arrow, XC_sb_right_arrow, XC_sb_left_arrow };
    for (int i = 0; i < 4; i++) cur_pest[i] = XCreateFontCursor(dpy, fl[i]);
    XDefineCursor(dpy, root, cur_norm);
    load_tema();
    font = abre_fuente(12, ""); fontb = abre_fuente(12, ":bold"); fontg = abre_fuente(18, ":bold");
    lee_config();
    lee_monitores();
    lee_piezas(); ubica_piezas(); coloca();
    load_dock();
    load_menu();

    Window chk = XCreateSimpleWindow(dpy, root, -5, -5, 1, 1, 0, 0, 0);         /* como se llama el gestor */
    long v = (long)chk, uno = 1, cero = 0;
    prop32(chk, NET_CHECK, XA_WINDOW, &v, 1);
    prop32(root, NET_CHECK, XA_WINDOW, &v, 1);
    XChangeProperty(dpy, chk, A[NET_NAME], A[UTF8_STRING], 8, PropModeReplace, (unsigned char *)"CWM", 3);
    XChangeProperty(dpy, root, A[NET_SUPPORTED], XA_ATOM, 32, PropModeReplace, (unsigned char *)&A[NET_CHECK], NATOMS - NET_CHECK);
    prop32(root, NET_NDESK, XA_CARDINAL, &uno, 1);
    prop32(root, NET_CDESK, XA_CARDINAL, &cero, 1);

    static const unsigned long teclas[] = { XK_Tab, XK_F4, XK_F10, XK_F11, XK_F12, XK_F2, XK_Return };
    for (unsigned i = 0; i < 7; i++) for (unsigned m = 0; m < 4; m++)
        XGrabKey(dpy, XKeysymToKeycode(dpy, teclas[i]), Mod1Mask | (m & 1 ? LockMask : 0) | (m & 2 ? Mod2Mask : 0), root, True, GrabModeAsync, GrabModeAsync);

    for (unsigned m = 0; m < 4; m++)
        XGrabKey(dpy, XKeysymToKeycode(dpy, XK_Delete), ControlMask | Mod1Mask | (m & 1 ? LockMask : 0) | (m & 2 ? Mod2Mask : 0), root, True, GrabModeAsync, GrabModeAsync);
    XGrabKey(dpy, XKeysymToKeycode(dpy, XK_Super_L), AnyModifier, root, True, GrabModeAsync, GrabModeAsync);     /* tecla Windows = programas */

    Window r, p, *kids; unsigned n;
    if (!XQueryTree(dpy, root, &r, &p, &kids, &n)) n = 0, kids = NULL;
    XSetWindowAttributes sa = { .override_redirect = True, .border_pixel = T.menu_border, .event_mask = ExposureMask | ButtonPressMask | PointerMotionMask | LeaveWindowMask | EnterWindowMask };
    unsigned long mk = CWOverrideRedirect | CWEventMask | CWBorderPixel;
    tip = XCreateWindow(dpy, root, 0, 0, 100, 22, 1, depth, InputOutput, vis, mk, &sa);
    arma_piezas();
    pon_barras();
    for (unsigned i = 0; i < n; i++) {
        XWindowAttributes a;
        if (XGetWindowAttributes(dpy, kids[i], &a) && !a.override_redirect && a.map_state == IsViewable) manage(kids[i], 1);
    }
    if (kids) XFree(kids);

    arranca_fondo();
    arranca_escritorio();
    int rerr;
    if (XRRQueryExtension(dpy, &rr_base, &rerr)) {
        XRRSelectInput(dpy, root, RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
        conectadas = firma_salidas();
    } else rr_base = -1;
    fprintf(stderr, "cwm %s: tema %s, %d monitor(es)\n", VERSION, tema_dir[0] ? tema_dir : "(plano, sin cwm-tema)", nmon);

    time_t minuto = time(NULL) / 60;
    for (;;) {
        while (XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); handle(&e); }
        if (rr_cambio) {                                /* los cambios de pantalla llegan en rafaga: espera a que terminen */
            struct pollfd q = { ConnectionNumber(dpy), POLLIN, 0 };
            if (poll(&q, 1, 250) > 0) continue;
            rr_cambio = 0;
            cambian_pantallas();
            continue;
        }
        time_t t = time(NULL);
        if (t / 60 != minuto) { minuto = t / 60; draw_barra(); continue; }
        long espera = (60 - t % 60) * 1000, ms = ahora_ms();
        for (int i = 0; i < n_pz; i++) {
            if (pz[i].pest_hasta && ms >= pz[i].pest_hasta) pestana(&pz[i], 0);
            if (pz[i].pest_hasta && pz[i].pest_hasta - ms < espera) espera = pz[i].pest_hasta - ms;
        }
        if (saliendo) {
            revisa_salida();
            if (XPending(dpy)) continue;
            if (saliendo && espera > 200) espera = 200;
        }
        struct pollfd pf = { ConnectionNumber(dpy), POLLIN, 0 };
        poll(&pf, 1, (int)espera);
    }
}
