/* SPDX-License-Identifier: GPL-2.0-or-later
 * CTerminal - la terminal de CarlOS. Emulador tipo xterm desde cero: Xlib + Xft y un pty, sin GTK ni VTE.
 *
 *   cterminal [-d CARPETA] [-T TITULO] [-e COMANDO ARGS...]
 *
 * Una Term por pestana. Lo que llega del pty pasa por come() (la maquina de estados de los codigos ESC), que cambia
 * la cuadricula de celdas; pinta() dibuja solo los renglones que cambiaron.  Ajustes: ~/.config/cterminal/config
 */
#define _GNU_SOURCE
#include "cui.h"
#include <X11/keysym.h>
#include <X11/cursorfont.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <pty.h>
#include <pwd.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <wchar.h>
#include "icono.h"

#define VERSION "0.3"
#define MAXTAB 30
#define PES_H 26                        /* alto de las pestanas */
#define TAB_H (men_h + PES_H)           /* menus + pestanas: aqui empieza el texto */
static int men_h = 25;                  /* alto de la barra de menus; 0 = sin menus (menus=no) */
#define BARRA 10                        /* ancho de la barra de desplazamiento */
#define MG 4                            /* margen alrededor del texto */
enum { NEG = 1, TENUE = 2, CURS = 4, SUB = 8, INV = 16, OCULTO = 32, TACHA = 64, ANCHA = 128, RELLENO = 256 };      /* atributos de una celda */
#define PAL 0x01000000u                 /* color de la paleta; PAL|n */
#define RGB 0x02000000u                 /* color directo; 0 = el normal */

typedef struct { uint32_t c, fg, bg; uint16_t a; } Cel;
typedef struct { Cel *c; int n, sigue; } Ren;           /* sigue = el renglon continua en el de abajo (no hubo Enter) */
typedef struct { int x, y; Cel a; int g[2], gl, origen; } Cur;
typedef struct {
    int fd; pid_t pid; char tit[200];
    int cols, rens, x, y, arr, aba, alt, brinca;        /* brinca = se escribio en la ultima columna: el siguiente va abajo */
    Ren *p[2];                                          /* pantalla normal y la alterna (vim, less...) */
    Ren *his; int hn, hini;                             /* historial circular */
    Cel at; Cur gua[2];
    int g[2], gl, origen, wrap, ins, cursor, estilo, appcur, appkp, pegado, raton, sgr, foco;
    unsigned char *tabs; char *sucio;
    int est, np, par[32], sub[32], priv, inter; char osc[4096]; int no; uint32_t u8; int u8n;
    int vista;                                          /* cuantos renglones arriba se esta viendo */
    int sx0, sy0, sx1, sy1, sel;                        /* seleccion; y cuenta desde el inicio del historial que queda */
    char *sale; size_t ns; int novedad;
} Term;

static Term *tab[MAXTAB], *T; static int ntab, W, H, cw, ch, asc, foco = 1, enc_tab = -1, saliendo;
static int hist_max = 5000, px = 14, px0 = 14; static char fuente[120] = "DejaVu Sans Mono";
static XftFont *fm[4], *fu; static Pixmap buf; static Atom A_del, A_prot, A_utf8, A_clip, A_targets, A_name, A_paste;
static XIM xim; static XIC xic; static Cursor cur_txt, cur_flecha;
static char *copiado[2];                /* 0 = PRIMARY, 1 = CLIPBOARD */
static unsigned long c_fondo = 0x141a17, c_letra = 0xe4ece7, c_sel = 0x2f6f4b, c_cur = 0xe4ece7; static uint32_t paleta[256]; static int forma = 1;      /* cursor: 1 bloque, 3 abajo, 5 raya */
static char pregunta[300]; static int preg_que;         /* 1 = cerrar la pestana, 2 = cerrar todo */
static int repinta = 1, arr_barra, aviso;             /* aviso: 1 = atajos, 2 = acerca de */

static void pinta(int todo);
static void pinta_menus(void);
static void titulo(void);

/* ---------------------------------------------------------------- letra */
#define NF 4096
static struct { uint32_t c; int i; FT_UInt g; XftFont *f; } gl_cache[NF];
static struct { XftFont *f; int e; } extra[40]; static int nextra;

static XftFont *abre_f(int e)
{
    char n[200]; snprintf(n, sizeof n, "%s:pixelsize=%d%s%s", fuente, px, e & 1 ? ":bold" : "", e & 2 ? ":italic" : "");
    XftFont *f = XftFontOpenName(dpy, scr, n);
    return f ? f : XftFontOpenName(dpy, scr, "monospace");
}

static void abre_letra(void)
{
    for (int i = 0; i < 4; i++) { if (fm[i]) XftFontClose(dpy, fm[i]); fm[i] = abre_f(i); }
    for (int i = 0; i < nextra; i++) XftFontClose(dpy, extra[i].f);
    nextra = 0; memset(gl_cache, 0, sizeof gl_cache);
    if (!fm[0]) { fprintf(stderr, "cterminal: no hay ninguna letra monoespaciada\n"); exit(1); }
    XGlyphInfo g; XftTextExtentsUtf8(dpy, fm[0], (const FcChar8 *)"MMMMMMMMMM", 10, &g);
    cw = (g.xOff + 9) / 10; asc = fm[0]->ascent; ch = fm[0]->ascent + fm[0]->descent;
    if (cw < 2) cw = 2;
}

/* que letra y que dibujo usa un caracter; si la principal no lo tiene, busca otra que si */
static void glifo(uint32_t c, int e, XftFont **f, FT_UInt *g)
{
    unsigned k = (c * 4u + (unsigned)e) * 2654435761u >> 20;
    if (gl_cache[k].f && gl_cache[k].c == c && gl_cache[k].i == e) { *f = gl_cache[k].f; *g = gl_cache[k].g; return; }
    *f = fm[e]; *g = XftCharIndex(dpy, *f, c);
    for (int i = 0; !*g && i < nextra; i++) if (extra[i].e == e && (*g = XftCharIndex(dpy, extra[i].f, c))) *f = extra[i].f;
    if (!*g && nextra < 40) { XftFont *n = otra_letra(fm[e], c, "monospace"); if (n) { extra[nextra].f = n; extra[nextra++].e = e; if ((*g = XftCharIndex(dpy, n, c))) *f = n; } }
    gl_cache[k].c = c; gl_cache[k].i = e; gl_cache[k].f = *f; gl_cache[k].g = *g;
}

/* ---------------------------------------------------------------- cuadricula */
static Cel vacia(Term *t) { return (Cel){ ' ', 0, t->at.bg, 0 }; }
static Ren *ren(Term *t, int y) { return &t->p[t->alt][y]; }
static void ensucia(Term *t, int a, int b) { for (int y = a < 0 ? 0 : a; y <= b && y < t->rens; y++) t->sucio[y] = 1; }
static void todo(Term *t) { ensucia(t, 0, t->rens - 1); }
static Ren *hist(Term *t, int i) { return &t->his[(t->hini + i) % hist_max]; }

static void limpia(Term *t, int y, int a, int b)
{
    Ren *r = ren(t, y); Cel v = vacia(t);
    if (b >= t->cols) b = t->cols - 1;
    if (a > 0 && a < t->cols && r->c[a].a & RELLENO) r->c[a - 1] = v;                   /* no dejar media letra ancha */
    if (b + 1 < t->cols && r->c[b + 1].a & RELLENO) r->c[b + 1] = v;
    for (int x = a; x <= b; x++) r->c[x] = v;
    if (b == t->cols - 1) r->sigue = 0;
    t->sucio[y] = 1;
}

static void al_historial(Term *t, Ren *r)
{
    int n = t->cols; if (hist_max < 1) return;
    while (n > 0 && r->c[n - 1].c == ' ' && !r->c[n - 1].bg && !r->c[n - 1].a) n--;
    Ren *d;
    if (t->hn < hist_max) d = hist(t, t->hn++);
    else { d = hist(t, 0); free(d->c); t->hini = (t->hini + 1) % hist_max; if (t->sel) { t->sy0--; t->sy1--; if (t->sy0 < 0 || t->sy1 < 0) t->sel = 0; } }
    d->c = malloc(sizeof(Cel) * (size_t)(n ? n : 1)); memcpy(d->c, r->c, sizeof(Cel) * (size_t)n); d->n = n; d->sigue = r->sigue;
    if (t->vista && t->vista < t->hn) t->vista++;                                       /* lo que estas leyendo no se mueve */
}

static void sube(Term *t, int a, int b, int n)         /* el texto sube n renglones entre a y b */
{
    if (n > b - a + 1) n = b - a + 1;
    for (; n > 0; n--) {
        if (!a && !t->alt) al_historial(t, ren(t, 0));
        Ren s = *ren(t, a); memmove(ren(t, a), ren(t, a + 1), sizeof(Ren) * (size_t)(b - a)); *ren(t, b) = s; limpia(t, b, 0, t->cols - 1);
    }
    ensucia(t, a, b);
    if (t->sel && t->alt) t->sel = 0;
}

static void baja(Term *t, int a, int b, int n)
{
    if (n > b - a + 1) n = b - a + 1;
    for (; n > 0; n--) { Ren s = *ren(t, b); memmove(ren(t, a + 1), ren(t, a), sizeof(Ren) * (size_t)(b - a)); *ren(t, a) = s; limpia(t, a, 0, t->cols - 1); }
    ensucia(t, a, b); t->sel = 0;
}

static void renglon(Term *t) { if (t->y == t->aba) sube(t, t->arr, t->aba, 1); else if (t->y < t->rens - 1) t->y++; t->brinca = 0; }

static void ve(Term *t, int x, int y)
{
    int a = t->origen ? t->arr : 0, b = t->origen ? t->aba : t->rens - 1;
    t->sucio[t->y] = 1;
    if (t->origen) y += t->arr;
    t->y = y < a ? a : y > b ? b : y; t->x = x < 0 ? 0 : x >= t->cols ? t->cols - 1 : x; t->brinca = 0; t->sucio[t->y] = 1;
}

static int blanca(const Cel *c) { return c->c == ' ' && !c->bg && !c->a; }

/* vuelve a partir los renglones largos de la pantalla normal y del historial al ancho nuevo, sin perder letras */
static void reacomoda(Term *t, int cols, int rens)
{
    int va = t->cols, ra = t->rens, *cx = t->alt ? &t->gua[0].x : &t->x, *cy = t->alt ? &t->gua[0].y : &t->y, uso = 0;
    Ren *o = t->p[0], *sal = NULL; int ns = 0, cap = 0, nx = 0, ny = 0, arriba = 0, k = 0, cl = 0; Cel *l = NULL;
    for (int y = 0; y < ra; y++) { int x = 0; while (x < va && blanca(&o[y].c[x])) x++; if (x < va || y == *cy) uso = y + 1; }
    int tot = t->hn + uso, lleno = uso == ra; int cur = -1, tope = -1;
    for (int i = 0; i < tot; i++) {
        Ren *r = i < t->hn ? hist(t, i) : &o[i - t->hn]; int n = i < t->hn ? r->n : va, si = r->sigue && i + 1 < tot;
        if (cl < k + va + 2) l = realloc(l, sizeof(Cel) * (size_t)(cl = (k + va) * 2 + 2));
        if (i == t->hn) tope = k;
        if (i == t->hn + *cy) cur = k + *cx + (!t->alt && t->brinca);
        if (n > va) n = va;
        memcpy(l + k, r->c, sizeof(Cel) * (size_t)n);
        if (si) {
            while (n < va) l[k + n++] = (Cel){ ' ', 0, 0, 0 };
            Ren *q = i + 1 < t->hn ? hist(t, i + 1) : &o[i + 1 - t->hn];
            if (blanca(&l[k + n - 1]) && (i + 1 >= t->hn || q->n) && q->c[0].a & ANCHA) n--;         /* hueco de una letra ancha que no cupo */
            k += n; continue;
        }
        k += n;
        int min = cur; while (k > 0 && k > min && blanca(&l[k - 1])) k--;
        while (k > cols && k > min && l[k - 1].c == ' ') k--;                                         /* relleno de color hasta la orilla */
        for (int p = 0, prim = 1; prim || p < k; prim = 0) {
            int m = k - p; if (m > cols) { m = cols; if (l[p + m].a & RELLENO) m--; }
            if (ns == cap) sal = realloc(sal, sizeof(Ren) * (size_t)(cap = cap * 2 + 64));
            Ren *d = &sal[ns]; d->c = malloc(sizeof(Cel) * (size_t)cols); memcpy(d->c, l + p, sizeof(Cel) * (size_t)m); d->n = m; d->sigue = p + m < k;
            for (int x = m; x < cols; x++) d->c[x] = (Cel){ ' ', 0, 0, 0 };
            if (tope >= p && (tope < p + m || p + m >= k)) { arriba = ns; tope = -1; }
            if (cur >= p && (cur < p + m || p + m >= k)) { ny = ns; nx = cur - p; cur = -1; }
            ns++; p += m; if (!m) break;
        }
        k = 0;
    }
    int ini = arriba; if (lleno && ns - rens < ini) ini = ns - rens;
    if (ny - ini >= rens) ini = ny - rens + 1;
    if (ini > ny) ini = ny;
    if (ini < 0) ini = 0;
    for (int i = 0; i < t->hn; i++) { free(hist(t, i)->c); hist(t, i)->c = NULL; }
    for (int y = 0; y < ra; y++) free(o[y].c);
    free(o); t->hn = t->hini = 0;
    for (int i = 0; i < ini; i++) if (ini - i <= hist_max) {
        Ren d = sal[i]; while (d.n > 0 && blanca(&d.c[d.n - 1])) d.n--;
        d.c = realloc(d.c, sizeof(Cel) * (size_t)(d.n ? d.n : 1)); t->his[t->hn++] = d;
    } else free(sal[i].c);
    Ren *n = calloc((size_t)rens, sizeof(Ren));
    for (int y = 0; y < rens; y++) {
        if (ini + y < ns) { n[y] = sal[ini + y]; continue; }
        n[y].c = malloc(sizeof(Cel) * (size_t)cols); for (int x = 0; x < cols; x++) n[y].c[x] = (Cel){ ' ', 0, 0, 0 };
    }
    for (int i = ini + rens; i < ns; i++) free(sal[i].c);
    free(sal); free(l); t->p[0] = n; *cy = ny - ini; *cx = nx >= cols ? cols - 1 : nx;
    if (!t->alt) t->brinca = nx >= cols;
}

static void mide(Term *t, int cols, int rens)
{
    if (cols < 2) cols = 2;
    if (rens < 1) rens = 1;
    if (cols == t->cols && rens == t->rens) return;
    int va = t->cols, ra = t->rens; Ren *o = t->p[1], *n = calloc((size_t)rens, sizeof(Ren));
    if (ra) reacomoda(t, cols, rens);
    for (int s = !!ra; s < 2; s++) {
        if (!n) n = calloc((size_t)rens, sizeof(Ren));
        for (int y = 0; y < rens; y++) {
            int k = y < ra ? va < cols ? va : cols : 0; n[y].c = malloc(sizeof(Cel) * (size_t)cols);
            if (k) memcpy(n[y].c, o[y].c, sizeof(Cel) * (size_t)k);
            for (int x = k; x < cols; x++) n[y].c[x] = (Cel){ ' ', 0, 0, 0 };
            if (k == cols && n[y].c[k - 1].a & ANCHA) n[y].c[k - 1] = (Cel){ ' ', 0, 0, 0 };
        }
        t->p[s] = n; n = NULL;
    }
    for (int y = 0; y < ra; y++) free(o[y].c);
    free(o);
    t->cols = cols; t->rens = rens; t->arr = 0; t->aba = rens - 1; t->vista = 0; t->sel = 0;
    t->tabs = realloc(t->tabs, (size_t)cols); for (int x = va; x < cols; x++) t->tabs[x] = x % 8 == 0;
    t->sucio = realloc(t->sucio, (size_t)rens); todo(t);
    if (t->alt) t->brinca = 0;
    if (t->x >= cols) t->x = cols - 1;
    if (t->y >= rens) t->y = rens - 1;
    struct winsize ws = { (unsigned short)rens, (unsigned short)cols, (unsigned short)(cols * cw), (unsigned short)(rens * ch) };
    if (t->fd >= 0) ioctl(t->fd, TIOCSWINSZ, &ws);
}

/* junta una letra con el acento suelto que viene despues (e + acento = é) */
static uint32_t junta(uint32_t l, uint32_t ac)
{
    static const wchar_t *const T_[] = { L"\x0300" L"aàeèiìoòuùAÀEÈIÌOÒUÙ", L"\x0301" L"aáeéiíoóuúyýcćnńAÁEÉIÍOÓUÚYÝ", L"\x0302" L"aâeêiîoôuûAÂEÊIÎOÔUÛ", L"\x0303" L"nñaãoõNÑAÃOÕ", L"\x0308" L"aäeëiïoöuüыӹеёAÄEËIÏOÖUÜЕЁ", L"\x0327" L"cçCÇ", L"\x0306" L"ийИЙ" };
    for (unsigned i = 0; i < 7; i++) if ((uint32_t)T_[i][0] == ac) for (const wchar_t *p = T_[i] + 1; p[0] && p[1]; p += 2) if ((uint32_t)p[0] == l) return (uint32_t)p[1];
    return 0;
}

/* ---------------------------------------------------------------- hacia el programa */
static void manda(Term *t, const char *s, size_t n)
{
    if (!t->ns) { ssize_t k = write(t->fd, s, n); if (k > 0) { s += k; n -= (size_t)k; } }
    if (!n) return;
    t->sale = realloc(t->sale, t->ns + n); memcpy(t->sale + t->ns, s, n); t->ns += n;   /* no cabe: sigue cuando el pty deje */
}
static void mandas(Term *t, const char *s) { manda(t, s, strlen(s)); }

static void guarda(Term *t) { t->gua[t->alt] = (Cur){ t->x, t->y, t->at, { t->g[0], t->g[1] }, t->gl, t->origen }; }
static void regresa(Term *t)
{
    Cur *c = &t->gua[t->alt];
    t->at = c->a; t->g[0] = c->g[0]; t->g[1] = c->g[1]; t->gl = c->gl; t->origen = 0; ve(t, c->x, c->y); t->origen = c->origen;
}

static void reinicia(Term *t)
{
    t->at = (Cel){ ' ', 0, 0, 0 }; t->g[0] = t->g[1] = t->gl = t->origen = t->ins = t->appcur = t->appkp = t->pegado = t->raton = t->sgr = t->foco = 0;
    t->wrap = t->cursor = 1; t->estilo = 0; t->arr = 0; t->aba = t->rens - 1; t->alt = 0;
    for (int x = 0; x < t->cols; x++) t->tabs[x] = x % 8 == 0;
    for (int y = 0; y < t->rens; y++) limpia(t, y, 0, t->cols - 1);
    ve(t, 0, 0); guarda(t);
}

/* ---------------------------------------------------------------- de lo que manda el programa */
static void pon(Term *t, uint32_t c)
{
    static const uint16_t dec[] = { 0x25c6, 0x2592, 0x2409, 0x240c, 0x240d, 0x240a, 0xb0, 0xb1, 0x2424, 0x240b, 0x2518, 0x2510, 0x250c, 0x2514, 0x253c, 0x23ba,
        0x23bb, 0x2500, 0x23bc, 0x23bd, 0x251c, 0x2524, 0x2534, 0x252c, 0x2502, 0x2264, 0x2265, 0x3c0, 0x2260, 0xa3, 0xb7 };
    if (t->g[t->gl] && c >= 0x60 && c <= 0x7e) c = dec[c - 0x60];
    int w = c < 0x300 ? 1 : wcwidth((wchar_t)c);
    if (w == 0) {                                       /* acento suelto: se junta con la letra anterior si existe esa combinacion */
        int px_ = t->brinca ? t->x : t->x - 1; if (px_ >= 0) { Cel *q = &ren(t, t->y)->c[px_]; uint32_t j = junta(q->c, c); if (j) { q->c = j; t->sucio[t->y] = 1; } }
        return;
    }
    if (w < 0) w = 1;
    if (t->brinca && t->wrap) { ren(t, t->y)->sigue = 1; renglon(t); t->x = 0; }
    if (w == 2 && t->x == t->cols - 1) { if (!t->wrap) return; limpia(t, t->y, t->x, t->x); ren(t, t->y)->sigue = 1; renglon(t); t->x = 0; }
    Ren *r = ren(t, t->y);
    if (t->ins) memmove(&r->c[t->x + w], &r->c[t->x], sizeof(Cel) * (size_t)(t->cols - t->x - w > 0 ? t->cols - t->x - w : 0));
    if (r->c[t->x].a & RELLENO && t->x) r->c[t->x - 1] = vacia(t);
    if (t->x + w < t->cols && r->c[t->x + w].a & RELLENO) r->c[t->x + w] = vacia(t);
    r->c[t->x] = t->at; r->c[t->x].c = c;
    if (w == 2) { r->c[t->x].a |= ANCHA; r->c[t->x + 1] = t->at; r->c[t->x + 1].c = ' '; r->c[t->x + 1].a |= RELLENO; }
    t->sucio[t->y] = 1;
    if (t->x + w >= t->cols) { t->brinca = 1; t->x = t->cols - 1; } else t->x += w;
}

static int color_ext(Term *t, int *i, uint32_t *o)     /* 38;5;n  38;2;r;g;b  y con dos puntos */
{
    int k = *i;
    if (k + 1 >= t->np) return 0;
    if (t->par[k + 1] == 5 && k + 2 < t->np) { *o = PAL | (uint32_t)(t->par[k + 2] & 255); *i = k + 2; return 1; }
    if (t->par[k + 1] == 2) {
        int s = k + 2, dos = t->sub[k + 1], n = 0;
        if (dos) { while (s + n < t->np && t->sub[s + n]) n++; if (n >= 4) s++; }       /* 38:2:espacio:r:g:b */
        if (s + 2 < t->np) { *o = RGB | (uint32_t)((t->par[s] & 255) << 16 | (t->par[s + 1] & 255) << 8 | (t->par[s + 2] & 255)); *i = s + 2; return 1; }
    }
    *i = t->np; return 0;
}

static void sgr(Term *t)
{
    for (int i = 0; i < t->np; i++) {
        int p = t->par[i]; Cel *a = &t->at;
        if (p == 0) { a->a = 0; a->fg = a->bg = 0; }
        else if (p == 1) a->a |= NEG; else if (p == 2) a->a |= TENUE; else if (p == 3) a->a |= CURS;
        else if (p == 4) { if (i + 1 < t->np && t->sub[i + 1]) { if (t->par[++i]) a->a |= SUB; else a->a &= (uint16_t)~SUB; } else a->a |= SUB; }
        else if (p == 7) a->a |= INV; else if (p == 8) a->a |= OCULTO; else if (p == 9) a->a |= TACHA; else if (p == 21) a->a |= SUB;
        else if (p == 22) a->a &= (uint16_t)~(NEG | TENUE); else if (p == 23) a->a &= (uint16_t)~CURS; else if (p == 24) a->a &= (uint16_t)~SUB;
        else if (p == 27) a->a &= (uint16_t)~INV; else if (p == 28) a->a &= (uint16_t)~OCULTO; else if (p == 29) a->a &= (uint16_t)~TACHA;
        else if (p >= 30 && p < 38) a->fg = PAL | (uint32_t)(p - 30); else if (p == 38) color_ext(t, &i, &a->fg); else if (p == 39) a->fg = 0;
        else if (p >= 40 && p < 48) a->bg = PAL | (uint32_t)(p - 40); else if (p == 48) color_ext(t, &i, &a->bg); else if (p == 49) a->bg = 0;
        else if (p == 58) { uint32_t x; color_ext(t, &i, &x); }
        else if (p >= 90 && p < 98) a->fg = PAL | (uint32_t)(p - 82); else if (p >= 100 && p < 108) a->bg = PAL | (uint32_t)(p - 92);
    }
}

static void alterna(Term *t, int si, int cual)
{
    if (cual == 1049 && si && !t->alt) guarda(t);
    if (t->alt != si) {
        Cur viejo = t->gua[0]; t->alt = si; t->sel = 0; t->vista = 0;
        if (si) { for (int y = 0; y < t->rens; y++) limpia(t, y, 0, t->cols - 1); t->gua[1] = viejo; }
        else if (cual == 1049) regresa(t);
        todo(t);
    }
}

static void modo(Term *t, int si)
{
    for (int i = 0; i < t->np; i++) {
        int p = t->par[i];
        if (!t->priv) { if (p == 4) t->ins = si; continue; }
        switch (p) {
        case 1: t->appcur = si; break;
        case 6: t->origen = si; ve(t, 0, 0); break;
        case 7: t->wrap = si; break;
        case 25: t->cursor = si; t->sucio[t->y] = 1; break;
        case 9: case 1000: case 1002: case 1003: t->raton = si ? p : 0; break;
        case 1004: t->foco = si; break;
        case 1006: t->sgr = si; break;
        case 47: case 1047: case 1049: alterna(t, si, p); break;
        case 1048: if (si) guarda(t); else regresa(t); break;
        case 2004: t->pegado = si; break;
        }
    }
}

static void csi(Term *t, int c)
{
    int p = t->np ? t->par[0] : 0, n = p ? p : 1, q = t->np > 1 && t->par[1] ? t->par[1] : 1, y = t->y - (t->origen ? t->arr : 0); char r[64];
    Ren *L = ren(t, t->y);
    if (t->priv && !strchr("hlJKnc", c)) { if (t->priv == '>' || c != 'p') return; }
    if (t->inter) {
        if (t->inter == ' ' && c == 'q') { t->estilo = p; t->sucio[t->y] = 1; }
        if (t->inter == '!' && c == 'p') { int x = t->x, yy = t->y; t->at = (Cel){ ' ', 0, 0, 0 }; t->arr = 0; t->aba = t->rens - 1; t->origen = t->ins = t->appcur = 0; t->wrap = t->cursor = 1; ve(t, x, yy); }
        if (t->inter == '$' && c == 'p') { snprintf(r, sizeof r, "\033[%s%d;0$y", t->priv ? "?" : "", p); mandas(t, r); }
        return;
    }
    switch (c) {
    case '@': if (n > t->cols - t->x) n = t->cols - t->x; memmove(&L->c[t->x + n], &L->c[t->x], sizeof(Cel) * (size_t)(t->cols - t->x - n)); limpia(t, t->y, t->x, t->x + n - 1); break;
    case 'A': { int a = t->y >= t->arr ? t->arr : 0, d = t->y - n < a ? a : t->y - n; t->sucio[t->y] = 1; t->y = d; t->brinca = 0; t->sucio[d] = 1; break; }
    case 'B': case 'e': { int b = t->y <= t->aba ? t->aba : t->rens - 1, d = t->y + n > b ? b : t->y + n; t->sucio[t->y] = 1; t->y = d; t->brinca = 0; t->sucio[d] = 1; break; }
    case 'C': case 'a': ve(t, t->x + n, y); break;
    case 'D': ve(t, t->x - n, y); break;
    case 'E': ve(t, 0, y + n); break;
    case 'F': ve(t, 0, y - n); break;
    case 'G': case '`': ve(t, n - 1, y); break;
    case 'H': case 'f': ve(t, q - 1, n - 1); break;
    case 'I': while (n-- > 0) { int x = t->x + 1; while (x < t->cols - 1 && !t->tabs[x]) x++; ve(t, x, y); } break;
    case 'Z': while (n-- > 0) { int x = t->x - 1; while (x > 0 && !t->tabs[x]) x--; ve(t, x, y); } break;
    case 'J':
        if (p == 3) { for (int i = 0; i < t->hn; i++) { free(hist(t, i)->c); hist(t, i)->c = NULL; } t->hn = t->hini = t->vista = t->sel = 0; break; }
        if (p == 2 && !t->alt) {                        /* clear no borra lo que habia: lo manda al historial */
            int u = t->rens - 1; for (; u >= 0; u--) { int x = 0; while (x < t->cols && ren(t, u)->c[x].c == ' ') x++; if (x < t->cols) break; }
            for (int i = 0; i <= u; i++) al_historial(t, ren(t, i));
        }
        for (int i = 0; i < t->rens; i++) if (p >= 2 || (p == 0 && i > t->y) || (p == 1 && i < t->y)) limpia(t, i, 0, t->cols - 1);
        if (p == 0) limpia(t, t->y, t->x, t->cols - 1);
        if (p == 1) limpia(t, t->y, 0, t->x);
        break;
    case 'K': limpia(t, t->y, p ? 0 : t->x, p == 1 ? t->x : t->cols - 1); break;
    case 'L': if (t->y >= t->arr && t->y <= t->aba) { baja(t, t->y, t->aba, n); t->x = 0; } break;
    case 'M': if (t->y >= t->arr && t->y <= t->aba) { int a = t->alt; if (!t->y) t->alt = a; Ren *k = ren(t, t->y);      /* borrar renglones no es subirlos: no van al historial */
                  if (n > t->aba - t->y + 1) n = t->aba - t->y + 1;
                  while (n-- > 0) { Ren s = *k; memmove(k, k + 1, sizeof(Ren) * (size_t)(t->aba - t->y)); *ren(t, t->aba) = s; limpia(t, t->aba, 0, t->cols - 1); }
                  ensucia(t, t->y, t->aba); t->x = 0; t->sel = 0; } break;
    case 'P': if (n > t->cols - t->x) n = t->cols - t->x; memmove(&L->c[t->x], &L->c[t->x + n], sizeof(Cel) * (size_t)(t->cols - t->x - n)); limpia(t, t->y, t->cols - n, t->cols - 1); break;
    case 'S': sube(t, t->arr, t->aba, n); break;
    case 'T': if (t->np < 2) baja(t, t->arr, t->aba, n); break;
    case 'X': limpia(t, t->y, t->x, t->x + n - 1); break;
    case 'b': { uint32_t u = t->x ? L->c[t->x - 1].c : ' '; if (n > t->cols * t->rens) n = t->cols * t->rens; while (n-- > 0) pon(t, u); break; }
    case 'd': ve(t, t->x, n - 1); break;
    case 'g': if (p == 0) t->tabs[t->x] = 0; else if (p == 3) memset(t->tabs, 0, (size_t)t->cols); break;
    case 'h': modo(t, 1); break;
    case 'l': modo(t, 0); break;
    case 'm': if (!t->np) t->np = 1, t->par[0] = 0; sgr(t); break;
    case 'n': if (p == 5) mandas(t, "\033[0n"); if (p == 6) { snprintf(r, sizeof r, "\033[%s%d;%dR", t->priv ? "?" : "", y + 1, t->x + 1); mandas(t, r); } break;
    case 'c': mandas(t, t->priv == '>' ? "\033[>41;354;0c" : "\033[?62;22c"); break;
    case 'r': { int a = n - 1, b = t->np > 1 && t->par[1] ? t->par[1] - 1 : t->rens - 1; if (b >= t->rens) b = t->rens - 1; if (a < b) { t->arr = a; t->aba = b; ve(t, 0, 0); } break; }
    case 's': guarda(t); break;
    case 'u': regresa(t); break;
    case 't': if (p == 18) { snprintf(r, sizeof r, "\033[8;%d;%dt", t->rens, t->cols); mandas(t, r); } break;
    }
}

static void osc(Term *t)
{
    t->osc[t->no] = 0;
    char *v = strchr(t->osc, ';'), r[64]; int n = atoi(t->osc);
    if (v++ && (n == 0 || n == 2)) { int k = 0; for (; *v && k < 198; v++) if ((unsigned char)*v >= 32) t->tit[k++] = *v; while (k && ((unsigned char)t->tit[k - 1] & 0xC0) == 0x80 && k > 190) k--; t->tit[k] = 0; titulo(); repinta = 1; }
    else if ((n == 10 || n == 11) && v && *v == '?') {
        unsigned long c = n == 10 ? c_letra : c_fondo;
        snprintf(r, sizeof r, "\033]%d;rgb:%02lx%02lx/%02lx%02lx/%02lx%02lx\033\\", n, c >> 16 & 255, c >> 16 & 255, c >> 8 & 255, c >> 8 & 255, c & 255, c & 255); mandas(t, r);
    }
}

enum { E_N, E_ESC, E_CSI, E_OSC, E_OSC2, E_STR, E_STR2, E_G0, E_G1, E_GATO, E_SP };
static void come(Term *t, const unsigned char *b, int n)
{
    for (; n > 0; n--, b++) {
        unsigned c = *b;
        if (t->est == E_OSC || t->est == E_STR) {
            if (c == 7 || c == 0x18) { if (t->est == E_OSC && c == 7) osc(t); t->est = E_N; }
            else if (c == 27) t->est = t->est == E_OSC ? E_OSC2 : E_STR2;
            else if (t->est == E_OSC && t->no < (int)sizeof t->osc - 1) t->osc[t->no++] = (char)c;
            continue;
        }
        if (t->est == E_OSC2 || t->est == E_STR2) { if (t->est == E_OSC2) osc(t); t->est = E_N; if (c == '\\') continue; t->est = E_ESC; }
        if (c < 32 || c == 127) {
            t->u8n = 0;
            switch (c) {
            case 7: t->novedad = 2; repinta = 1; break;
            case 8: if (t->x) { t->x--; t->sucio[t->y] = 1; } t->brinca = 0; break;
            case 9: { int x = t->x + 1; while (x < t->cols - 1 && !t->tabs[x]) x++; if (x > t->cols - 1) x = t->cols - 1; t->x = x; t->sucio[t->y] = 1; break; }
            case 10: case 11: case 12: t->sucio[t->y] = 1; renglon(t); t->sucio[t->y] = 1; break;
            case 13: t->x = 0; t->brinca = 0; t->sucio[t->y] = 1; break;
            case 14: t->gl = 1; break;
            case 15: t->gl = 0; break;
            case 24: case 26: t->est = E_N; break;
            case 27: t->est = E_ESC; break;
            }
            continue;
        }
        switch (t->est) {
        case E_N:
            if (c < 0x80) { t->u8n = 0; pon(t, c); }
            else if (c >= 0xC0) { t->u8n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; t->u8 = c & (0x3Fu >> t->u8n); }
            else if (t->u8n) { t->u8 = t->u8 << 6 | (c & 0x3F); if (!--t->u8n) pon(t, t->u8 >= 0x80 && t->u8 < 0xA0 ? 0xFFFD : t->u8); }
            else pon(t, 0xFFFD);
            break;
        case E_ESC:
            t->est = E_N;
            switch (c) {
            case '[': t->est = E_CSI; t->np = t->priv = t->inter = 0; memset(t->par, 0, sizeof t->par); memset(t->sub, 0, sizeof t->sub); break;
            case ']': t->est = E_OSC; t->no = 0; break;
            case 'P': case 'X': case '^': case '_': t->est = E_STR; break;
            case '(': t->est = E_G0; break;
            case ')': t->est = E_G1; break;
            case '*': case '+': case ' ': case '%': t->est = E_SP; break;
            case '#': t->est = E_GATO; break;
            case '7': guarda(t); break;
            case '8': regresa(t); break;
            case 'D': renglon(t); break;
            case 'E': renglon(t); t->x = 0; break;
            case 'H': t->tabs[t->x] = 1; break;
            case 'M': t->sucio[t->y] = 1; if (t->y == t->arr) baja(t, t->arr, t->aba, 1); else if (t->y) t->y--; t->brinca = 0; t->sucio[t->y] = 1; break;
            case 'Z': mandas(t, "\033[?62;22c"); break;
            case 'c': reinicia(t); break;
            case '=': t->appkp = 1; break;
            case '>': t->appkp = 0; break;
            }
            break;
        case E_CSI:
            if (c >= '0' && c <= '9') { if (!t->np) t->np = 1; int *p = &t->par[t->np - 1]; if (*p < 100000) *p = *p * 10 + (int)c - '0'; }
            else if (c == ';' || c == ':') { if (!t->np) t->np = 1; if (t->np < 32) { t->sub[t->np] = c == ':'; t->par[t->np++] = 0; } }
            else if (c >= '<' && c <= '?') t->priv = (int)c;
            else if (c >= 0x20 && c <= 0x2F) t->inter = (int)c;
            else if (c >= 0x40 && c < 0x7F) { t->est = E_N; csi(t, (int)c); }
            else t->est = E_N;
            break;
        case E_G0: case E_G1: t->g[t->est == E_G1] = c == '0'; t->est = E_N; break;
        case E_GATO: if (c == '8') for (int y = 0; y < t->rens; y++) for (int x = 0; x < t->cols; x++) ren(t, y)->c[x] = (Cel){ 'E', 0, 0, 0 }; todo(t); t->est = E_N; break;
        default: t->est = E_N;
        }
    }
}

/* ---------------------------------------------------------------- pestanas y procesos */
static void cuadricula(int *c, int *r) { *c = (W - 2 * MG - BARRA) / cw; *r = (H - TAB_H - 2 * MG) / ch; if (*c < 2) *c = 2; if (*r < 1) *r = 1; }

static void titulo(void)
{
    if (!win) return;
    char b[260]; const char *s = T && T->tit[0] ? T->tit : "CTerminal";
    snprintf(b, sizeof b, "%s", s);
    XChangeProperty(dpy, win, A_name, A_utf8, 8, PropModeReplace, (unsigned char *)b, (int)strlen(b));
    Xutf8SetWMProperties(dpy, win, b, b, NULL, 0, NULL, NULL, NULL);
}

static void cambia(int i)
{
    if (i < 0 || i >= ntab) return;
    T = tab[i]; T->novedad = 0; int c, r; cuadricula(&c, &r); mide(T, c, r); todo(T); titulo(); repinta = 1;
}

static int num_tab(Term *t) { for (int i = 0; i < ntab; i++) if (tab[i] == t) return i; return 0; }

static void carpeta_de(Term *t, char *o, size_t n)      /* en que carpeta anda el programa de esa pestana */
{
    char p[64]; pid_t g = tcgetpgrp(t->fd); ssize_t k;
    snprintf(p, sizeof p, "/proc/%d/cwd", (int)(g > 0 ? g : t->pid)); k = readlink(p, o, n - 1);
    if (k < 0) { snprintf(p, sizeof p, "/proc/%d/cwd", (int)t->pid); k = readlink(p, o, n - 1); }
    o[k > 0 ? k : 0] = 0;
}

static Term *nueva(const char *dir, char **cmd)
{
    if (ntab >= MAXTAB) return NULL;
    Term *t = calloc(1, sizeof *t); int c, r; cuadricula(&c, &r);
    t->his = calloc((size_t)(hist_max > 0 ? hist_max : 1), sizeof(Ren)); t->fd = -1; mide(t, c, r); reinicia(t);
    struct winsize ws = { (unsigned short)r, (unsigned short)c, (unsigned short)(c * cw), (unsigned short)(r * ch) };
    t->pid = forkpty(&t->fd, NULL, NULL, &ws);
    if (t->pid < 0) { perror("cterminal: forkpty"); exit(1); }
    if (!t->pid) {
        struct passwd *u = getpwuid(getuid()); const char *sh = getenv("SHELL"); char id[40];
        if (!sh || access(sh, X_OK)) sh = u && u->pw_shell[0] ? u->pw_shell : "/bin/sh";
        if (dir && *dir && chdir(dir)) { }
        setenv("TERM", "xterm-256color", 1); setenv("COLORTERM", "truecolor", 1); setenv("TERM_PROGRAM", "CTerminal", 1);
        snprintf(id, sizeof id, "%lu", win); setenv("WINDOWID", id, 1); unsetenv("COLUMNS"); unsetenv("LINES");
        signal(SIGCHLD, SIG_DFL); signal(SIGPIPE, SIG_DFL);
        for (int f = 3; f < 256; f++) close(f);
        if (cmd && cmd[0]) {
            if (!cmd[1] && strpbrk(cmd[0], " \t;|&<>()$'\"")) execl("/bin/sh", "sh", "-c", cmd[0], (char *)NULL);     /* como lxterminal: todo en una palabra */
            else execvp(cmd[0], cmd);
            fprintf(stderr, "cterminal: no pude abrir %s: %s\r\n", cmd[0], strerror(errno)); sleep(3); _exit(127);
        }
        const char *b = strrchr(sh, '/'); execl(sh, b ? b + 1 : sh, (char *)NULL); _exit(127);
    }
    fcntl(t->fd, F_SETFL, fcntl(t->fd, F_GETFL) | O_NONBLOCK); fcntl(t->fd, F_SETFD, FD_CLOEXEC);
    snprintf(t->tit, sizeof t->tit, "%.190s", cmd && cmd[0] ? cmd[0] : "Terminal");
    tab[ntab++] = t; cambia(ntab - 1);
    return t;
}

static void quita(Term *t)
{
    int i = num_tab(t);
    if (t->fd >= 0) close(t->fd);
    kill(t->pid, SIGHUP);
    for (int s = 0; s < 2; s++) { for (int y = 0; y < t->rens; y++) free(t->p[s][y].c); free(t->p[s]); }
    for (int k = 0; k < t->hn; k++) free(hist(t, k)->c);
    free(t->his); free(t->tabs); free(t->sucio); free(t->sale); free(t);
    memmove(&tab[i], &tab[i + 1], sizeof *tab * (size_t)(ntab - i - 1)); ntab--;
    if (!ntab) { saliendo = 1; T = NULL; return; }
    preg_que = 0;
    if (t == T) cambia(i < ntab ? i : ntab - 1);
    repinta = 1;
}

static int ocupada(Term *t, char *nom, size_t n)        /* corre algo ademas del shell? */
{
    pid_t g = tcgetpgrp(t->fd); char p[64];
    if (g <= 0 || g == t->pid) return 0;
    snprintf(p, sizeof p, "/proc/%d/comm", (int)g); FILE *f = fopen(p, "r");
    if (!f) return 0;
    if (!fgets(nom, (int)n, f)) nom[0] = 0;
    nom[strcspn(nom, "\n")] = 0; fclose(f);
    return nom[0] != 0;
}

static void pide_cerrar(int que)                        /* 1 = esta pestana, 2 = todo */
{
    char nom[64]; int n = 0;
    for (int i = 0; i < ntab; i++) if (que == 2 || tab[i] == T) { char x[64]; if (ocupada(tab[i], x, sizeof x)) { if (!n++) memcpy(nom, x, sizeof nom); } }
    if (!n) { if (que == 2) saliendo = 1; else quita(T); return; }
    if (n == 1) snprintf(pregunta, sizeof pregunta, "Todavía está corriendo %s. ¿Cerrar de todos modos?", nom);
    else snprintf(pregunta, sizeof pregunta, "Todavía hay %d programas corriendo. ¿Cerrar de todos modos?", n);
    preg_que = que; repinta = 1;
}

static void otra_ventana(void)
{
    char d[1024]; carpeta_de(T, d, sizeof d);
    if (!fork()) { close(ConnectionNumber(dpy)); setsid(); execlp("/proc/self/exe", "cterminal", "-d", d, (char *)NULL); execlp("cterminal", "cterminal", "-d", d, (char *)NULL); _exit(1); }
}

/* ---------------------------------------------------------------- dibujo */
static unsigned long color(uint32_t c, unsigned long normal) { return c & RGB ? c & 0xffffff : c & PAL ? paleta[c & 255] : normal; }
static Ren *visible(Term *t, int y) { int i = t->hn - t->vista + y; return t->alt || i >= t->hn ? ren(t, t->alt ? y : i - t->hn) : hist(t, i); }
static int abs_y(Term *t, int y) { return t->alt ? y : t->hn - t->vista + y; }

static int elegida(Term *t, int x, int y)               /* y absoluta */
{
    if (!t->sel) return 0;
    int ax = t->sx0, ay = t->sy0, bx = t->sx1, by = t->sy1;
    if (ay > by || (ay == by && ax > bx)) { int k = ax; ax = bx; bx = k; k = ay; ay = by; by = k; }
    return (y > ay || (y == ay && x >= ax)) && (y < by || (y == by && x <= bx));
}

static void pinta_ren(Term *t, int y, XftDraw *xd)
{
    Ren *r = visible(t, y); int ay = abs_y(t, y), n = t->alt || ay >= t->hn ? t->cols : r->n, y0 = TAB_H + MG + y * ch;
    int hay_cur = t->cursor && !t->vista && y == t->y, est = t->estilo ? t->estilo : forma; XftGlyphFontSpec sp[64];
    rellena(buf, c_fondo, 0, y0, W - BARRA, ch);
    for (int x = 0; x < t->cols; ) {
        Cel v = { ' ', 0, 0, 0 }, c = x < n ? r->c[x] : v; int s = elegida(t, x, ay), x2 = x, ns = 0; XftFont *f0 = NULL;
        int cur = hay_cur && x == t->x, e = (c.a & NEG ? 1 : 0) | (c.a & CURS ? 2 : 0);
        unsigned long fg = color(c.a & NEG && c.fg & PAL && (c.fg & 255) < 8 ? c.fg + 8 : c.fg, c_letra), bg = color(c.bg, c_fondo);
        if (c.a & TENUE) fg = hacia(fg, bg, .45);
        if (c.a & INV) { unsigned long k = fg; fg = bg; bg = k; }
        if (s) { bg = c_sel; fg = (c_sel >> 16 & 255) * 3 + (c_sel >> 8 & 255) * 6 + (c_sel & 255) > 1500 ? 0x101010 : 0xffffff; }
        if (cur && foco && est < 3) { bg = c_cur; fg = c_fondo; }
        /* junta celdas iguales para dibujarlas de una vez */
        do {
            Cel d = x2 < n ? r->c[x2] : v;
            if (x2 > x && (d.fg != c.fg || d.bg != c.bg || (d.a & ~(ANCHA | RELLENO)) != (c.a & ~(ANCHA | RELLENO)) || elegida(t, x2, ay) != s || (hay_cur && (x2 == t->x || x == t->x)))) break;
            if (d.c != ' ' && !(d.a & (RELLENO | OCULTO))) {
                XftFont *f; FT_UInt g; glifo(d.c, e, &f, &g);
                if (f0 && f != f0 && 0) break;
                f0 = f; sp[ns].font = f; sp[ns].glyph = g; sp[ns].x = (short)(MG + x2 * cw); sp[ns++].y = (short)(y0 + asc);
            }
            x2++;
        } while (x2 < t->cols && ns < 64);
        if (cur && c.a & ANCHA && x2 == x + 1) x2++;
        if (bg != c_fondo) rellena(buf, bg, MG + x * cw, y0, (x2 - x) * cw, ch);
        if (ns) { XftColor k; xcol(fg, &k); XftDrawGlyphFontSpec(xd, &k, sp, ns); }
        if (c.a & SUB) rellena(buf, fg, MG + x * cw, y0 + asc + 1, (x2 - x) * cw, 1);
        if (c.a & TACHA) rellena(buf, fg, MG + x * cw, y0 + asc * 2 / 3, (x2 - x) * cw, 1);
        if (cur && !foco) { XSetForeground(dpy, gc, c_cur); XDrawRectangle(dpy, buf, gc, MG + x * cw, y0, (unsigned)cw - 1, (unsigned)ch - 1); }
        else if (cur && est >= 5) rellena(buf, c_cur, MG + x * cw, y0, 2, ch);
        else if (cur && est >= 3) rellena(buf, c_cur, MG + x * cw, y0 + ch - 2, cw, 2);
        x = x2;
    }
}

static int ancho_tab(void) { int a = (W - 36) / (ntab ? ntab : 1); return a > 200 ? 200 : a < 24 ? 24 : a; }

/* ---- barra de menus */
static const char *const NMEN[] = { "Archivo", "Editar", "Pestañas", "Ayuda" };
static int men_x[5], men_on;            /* donde empieza cada titulo; men_on = cual esta abierto (1..4) */
static int que_menu(int x) { for (int i = 0; i < 4; i++) if (x >= men_x[i] && x < men_x[i + 1]) return i + 1; return 0; }

static void pinta_menus(void)
{
    degradado(buf, hacia(U.menu, 0xffffff, .5), U.menu, 0, 0, W, men_h); rellena(buf, U.gris, 0, men_h - 1, W, 1);
    men_x[0] = 4;
    for (int i = 0; i < 4; i++) {
        int w = ancho_t(fu, NMEN[i], (int)strlen(NMEN[i])) + 18; men_x[i + 1] = men_x[i] + w;
        if (men_on == i + 1) degradado(buf, U.act1, U.act2, men_x[i], 1, w, men_h - 2);
        texto(buf, fu, men_on == i + 1 ? U.acttxt : U.txt, men_x[i], 0, w, men_h - 1, NMEN[i], 1);
    }
}

static void pinta_tabs(void)
{
    int a = ancho_tab();
    degradado(buf, hacia(U.act2, 0x000000, .28), hacia(U.act2, 0x000000, .45), 0, men_h, W, PES_H);
    if (men_h) pinta_menus();
    for (int i = 0; i < ntab; i++) {
        int x = 4 + i * a, on = tab[i] == T; char s[260];
        if (on) degradado(buf, U.act1, U.act2, x, men_h + 3, a - 3, PES_H - 3); else rellena(buf, hacia(U.act2, 0x000000, i == enc_tab ? .12 : .3), x, men_h + 4, a - 3, PES_H - 5);
        snprintf(s, sizeof s, "%s%s", tab[i]->novedad ? "• " : "", tab[i]->tit[0] ? tab[i]->tit : "Terminal");
        if (a > 60) texto(buf, fu, on ? U.acttxt : hacia(U.acttxt, U.act2, .25), x + 8, men_h + 3, a - 34, PES_H - 4, s, 0);
        if (a > 40) { int cx = x + a - 15, cy = men_h + PES_H / 2 + 1; XSetForeground(dpy, gc, hacia(U.acttxt, U.act2, on ? .1 : .4)); XSetLineAttributes(dpy, gc, 2, LineSolid, CapRound, JoinRound); XDrawLine(dpy, buf, gc, cx - 3, cy - 3, cx + 3, cy + 3); XDrawLine(dpy, buf, gc, cx + 3, cy - 3, cx - 3, cy + 3); XSetLineAttributes(dpy, gc, 0, LineSolid, CapButt, JoinMiter); }
    }
    int x = 4 + ntab * a + 6; rellena(buf, enc_tab == ntab ? U.acttxt : hacia(U.acttxt, U.act2, .25), x, men_h + 13, 12, 2); rellena(buf, enc_tab == ntab ? U.acttxt : hacia(U.acttxt, U.act2, .25), x + 5, men_h + 8, 2, 12);
}

static void barra_v(int *y, int *h)                     /* donde va el agarre de la barra de desplazamiento */
{
    int alto = H - TAB_H - 4, tot = T->hn + T->rens; *h = alto * T->rens / tot; if (*h < 24) *h = 24;
    *y = TAB_H + 2 + (T->hn ? (alto - *h) * (T->hn - T->vista) / T->hn : 0);
}

#define PRE_H 34
static void pinta(int t_)
{
    if (!T || !buf) return;
    XftDraw *xd = XftDrawCreate(dpy, buf, vis, cmap); int y0 = H, y1 = 0;
    if (t_) { rellena(buf, c_fondo, 0, TAB_H, W, H - TAB_H); pinta_tabs(); }
    for (int y = 0; y < T->rens; y++) if (t_ || T->sucio[y]) { pinta_ren(T, y, xd); T->sucio[y] = 0; int a = TAB_H + MG + y * ch; if (a < y0) y0 = a; if (a + ch > y1) y1 = a + ch; }
    XftDrawDestroy(xd);
    rellena(buf, hacia(c_fondo, 0xffffff, .05), W - BARRA, TAB_H, BARRA, H - TAB_H);
    if (T->hn && !T->alt) { int y, h; barra_v(&y, &h); rellena(buf, arr_barra ? U.act1 : hacia(c_fondo, U.act1, T->vista ? .8 : .45), W - BARRA + 2, y, BARRA - 4, h); }
    if (preg_que) {
        degradado(buf, hacia(U.menu, 0xffffff, .5), U.menu, 0, TAB_H, W, PRE_H); rellena(buf, U.borde, 0, TAB_H + PRE_H, W, 1);
        texto(buf, fu, U.txt, 12, TAB_H, W - 230, PRE_H, pregunta, 0);
        degradado(buf, 0xe85048, 0xb8241e, W - 206, TAB_H + 5, 92, PRE_H - 10); texto(buf, fu, 0xffffff, W - 206, TAB_H + 5, 92, PRE_H - 10, preg_que == 3 ? "Aceptar" : "Cerrar", 1);
        rellena(buf, U.gris, W - 106, TAB_H + 5, 92, PRE_H - 10); rellena(buf, U.menu, W - 105, TAB_H + 6, 90, PRE_H - 12); texto(buf, fu, U.txt, W - 106, TAB_H + 5, 92, PRE_H - 10, "Cancelar", 1);
    }
    if (aviso) {
        static const char *const AT[] = { "Copiar\tCtrl+Shift+C", "Pegar\tCtrl+Shift+V", "Pegar lo seleccionado\tShift+Insert o clic de en medio", "Pestaña nueva\tCtrl+Shift+T", "Ventana nueva\tCtrl+Shift+N",
            "Cerrar pestaña\tCtrl+Shift+W", "Cambiar de pestaña\tCtrl+Tab", "Subir y bajar\trueda o Shift+RePág / AvPág", "Letra más grande o chica\tCtrl + y Ctrl -", "Preferencias\tCtrl+Shift+P", "Elegir texto en vim, mc...\tShift y arrastrar" };
        static const char *const AC[] = { "CTerminal " VERSION, "La terminal de CarlOS", "", "Hecha desde cero en C, con Xlib y Xft", "Union de Paz y Linux", "", "Licencia GPL 2 o posterior" };
        int n = aviso == 1 ? 11 : 7, w = aviso == 1 ? 470 : 330, h = n * 22 + 56; if (w > W - 20) w = W - 20;
        int x = (W - w) / 2, y = TAB_H + (H - TAB_H - h) / 2; if (y < TAB_H) y = TAB_H;
        rellena(buf, U.borde, x - 1, y - 1, w + 2, h + 2); rellena(buf, U.menu, x, y, w, h); degradado(buf, U.act1, U.act2, x, y, w, 26);
        texto(buf, fu, U.acttxt, x, y, w, 26, aviso == 1 ? "Atajos de teclado" : "Acerca de CTerminal", 1);
        for (int i = 0; i < n; i++) {
            char l[160]; snprintf(l, sizeof l, "%s", aviso == 1 ? AT[i] : AC[i]); char *q = strchr(l, '\t'); if (q) *q++ = 0;
            texto(buf, fu, U.txt, x + 16, y + 36 + i * 22, w - 32, 22, l, q ? 0 : 1); if (q) texto(buf, fu, hacia(U.act2, 0, .2), x + 16, y + 36 + i * 22, w - 32, 22, q, 2);
        }
    }
    if (t_ || preg_que || aviso) XCopyArea(dpy, buf, win, gc, 0, 0, (unsigned)W, (unsigned)H, 0, 0);
    else { if (y1 > y0) XCopyArea(dpy, buf, win, gc, 0, y0, (unsigned)W, (unsigned)(y1 - y0), 0, y0); XCopyArea(dpy, buf, win, gc, W - BARRA, TAB_H, BARRA, (unsigned)(H - TAB_H), W - BARRA, TAB_H); }
    repinta = 0;
}

static void expone(XEvent *e) { if (e->xexpose.window == win && buf) XCopyArea(dpy, buf, win, gc, e->xexpose.x, e->xexpose.y, (unsigned)e->xexpose.width, (unsigned)e->xexpose.height, e->xexpose.x, e->xexpose.y); }

/* ---------------------------------------------------------------- copiar y pegar */
static int utf8(uint32_t c, char *o)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63)); return 4;
}

static char *texto_sel(Term *t)
{
    if (!t->sel) return NULL;
    int a = t->sy0 < t->sy1 ? t->sy0 : t->sy1, b = t->sy0 < t->sy1 ? t->sy1 : t->sy0; size_t n = 0, cap = 0; char *o = NULL;
    for (int y = a; y <= b; y++) {
        Ren *r = t->alt ? ren(t, y) : y < t->hn ? hist(t, y) : ren(t, y - t->hn); int m = !t->alt && y < t->hn ? r->n : t->cols, fin = m;
        if (cap < n + (size_t)m * 4 + 8) o = realloc(o, cap = n + (size_t)m * 4 + 4096);
        while (fin > 0 && r->c[fin - 1].c == ' ' && !r->sigue) fin--;
        for (int x = 0; x < fin; x++) if (elegida(t, x, y) && !(r->c[x].a & RELLENO)) n += (size_t)utf8(r->c[x].c, o + n);
        if (y < b && !r->sigue) o[n++] = '\n';
    }
    if (!o || !n) { free(o); return NULL; }
    o[n] = 0; return o;
}

static void copia(int cual)
{
    char *s = texto_sel(T);
    if (!s) return;
    free(copiado[cual]); copiado[cual] = s;
    XSetSelectionOwner(dpy, cual ? A_clip : XA_PRIMARY, win, CurrentTime);
}

static void pide_pegar(int cual) { XConvertSelection(dpy, cual ? A_clip : XA_PRIMARY, A_utf8, A_paste, win, CurrentTime); }

static void pega(const char *s, size_t n)
{
    char *o = malloc(n + 16); size_t k = 0;
    if (T->pegado) { memcpy(o, "\033[200~", 6); k = 6; }
    for (size_t i = 0; i < n; i++) { if (s[i] == 27) continue; if (s[i] == '\n') { if (!(i && s[i - 1] == '\r')) o[k++] = '\r'; } else o[k++] = s[i]; }   /* sin ESC: nadie se sale del modo de pegado */
    if (T->pegado) { memcpy(o + k, "\033[201~", 6); k += 6; }
    manda(T, o, k); free(o); T->vista = 0; repinta = 1;
}

static void sirve(XSelectionRequestEvent *r)
{
    XSelectionEvent n = { .type = SelectionNotify, .requestor = r->requestor, .selection = r->selection, .target = r->target, .time = r->time, .property = None };
    const char *s = copiado[r->selection == A_clip]; Atom p = r->property ? r->property : r->target;
    if (r->target == A_targets) { Atom l[3] = { A_targets, A_utf8, XA_STRING }; XChangeProperty(dpy, r->requestor, p, XA_ATOM, 32, PropModeReplace, (unsigned char *)l, 3); n.property = p; }
    else if (s && (r->target == A_utf8 || r->target == XA_STRING)) { XChangeProperty(dpy, r->requestor, p, r->target, 8, PropModeReplace, (const unsigned char *)s, (int)strlen(s)); n.property = p; }
    XSendEvent(dpy, r->requestor, True, 0, (XEvent *)&n);
}

/* ---------------------------------------------------------------- teclado */
static void zoom(int d)
{
    px = d ? px + d : px0; if (px < 6) px = 6; if (px > 60) px = 60;
    abre_letra(); int c, r; cuadricula(&c, &r); for (int i = 0; i < ntab; i++) mide(tab[i], c, r);
    todo(T); repinta = 1;
}

static void corre_vista(int d) { if (T->alt) return; T->vista += d; if (T->vista < 0) T->vista = 0; if (T->vista > T->hn) T->vista = T->hn; todo(T); repinta = 1; }

static void barra_menu(int cual);
static void preferencias(void);
static void tecla(XKeyEvent *e)
{
    char b[128], o[160]; KeySym k = NoSymbol; Status st; int n;
    if (xic) n = Xutf8LookupString(xic, e, b, sizeof b - 1, &k, &st); else n = XLookupString(e, b, sizeof b - 1, &k, NULL);
    if (n < 0) n = 0;
    b[n] = 0;
    int c = !!(e->state & ControlMask), s = !!(e->state & ShiftMask), a = !!(e->state & Mod1Mask); KeySym K = k >= XK_a && k <= XK_z ? k - 32 : k;
    if (preg_que) { if (k == XK_Return || k == XK_KP_Enter) { int q = preg_que; preg_que = 0; if (q == 2) saliendo = 1; else if (q == 1) quita(T); } if (k == XK_Escape) preg_que = 0; repinta = 1; return; }
    if (aviso) { aviso = 0; repinta = 1; return; }
    if (men_h && k == XK_F10 && s) { barra_menu(1); return; }
    if (c && s) switch (K) {
        case XK_C: copia(1); return;
        case XK_V: pide_pegar(1); return;
        case XK_T: { char d[1024]; carpeta_de(T, d, sizeof d); nueva(d, NULL); return; }
        case XK_N: otra_ventana(); return;
        case XK_W: pide_cerrar(1); return;
        case XK_Q: pide_cerrar(2); return;
        case XK_P: preferencias(); return;
    }
    if (c && !a && (k == XK_Tab || k == XK_ISO_Left_Tab)) { cambia((num_tab(T) + (s ? ntab - 1 : 1)) % ntab); return; }
    if (c && (k == XK_Page_Up || k == XK_Page_Down)) { cambia((num_tab(T) + (k == XK_Page_Up ? ntab - 1 : 1)) % ntab); return; }
    if (c && (k == XK_plus || k == XK_KP_Add || k == XK_equal)) { zoom(1); return; }
    if (c && (k == XK_minus || k == XK_KP_Subtract) && !s) { zoom(-1); return; }
    if (c && (k == XK_0 || k == XK_KP_0)) { zoom(0); return; }
    if (s && k == XK_Insert) { pide_pegar(0); return; }
    if (s && k == XK_Page_Up) { corre_vista(T->rens - 1); return; }
    if (s && k == XK_Page_Down) { corre_vista(1 - T->rens); return; }
    int m = 1 + s + 2 * a + 4 * c; o[0] = 0;
    static const struct { KeySym k; char l; } f1[] = { { XK_Up, 'A' }, { XK_Down, 'B' }, { XK_Right, 'C' }, { XK_Left, 'D' }, { XK_Home, 'H' }, { XK_End, 'F' },
        { XK_KP_Up, 'A' }, { XK_KP_Down, 'B' }, { XK_KP_Right, 'C' }, { XK_KP_Left, 'D' }, { XK_KP_Home, 'H' }, { XK_KP_End, 'F' } };
    static const struct { KeySym k; int n; } f2[] = { { XK_Insert, 2 }, { XK_Delete, 3 }, { XK_Page_Up, 5 }, { XK_Page_Down, 6 }, { XK_KP_Insert, 2 }, { XK_KP_Delete, 3 }, { XK_KP_Page_Up, 5 },
        { XK_KP_Page_Down, 6 }, { XK_F5, 15 }, { XK_F6, 17 }, { XK_F7, 18 }, { XK_F8, 19 }, { XK_F9, 20 }, { XK_F10, 21 }, { XK_F11, 23 }, { XK_F12, 24 } };
    for (unsigned i = 0; i < sizeof f1 / sizeof *f1; i++) if (k == f1[i].k) { if (m > 1) snprintf(o, sizeof o, "\033[1;%d%c", m, f1[i].l); else snprintf(o, sizeof o, "\033%c%c", T->appcur ? 'O' : '[', f1[i].l); }
    for (unsigned i = 0; i < sizeof f2 / sizeof *f2; i++) if (k == f2[i].k) { if (m > 1) snprintf(o, sizeof o, "\033[%d;%d~", f2[i].n, m); else snprintf(o, sizeof o, "\033[%d~", f2[i].n); }
    if (k >= XK_F1 && k <= XK_F4) { if (m > 1) snprintf(o, sizeof o, "\033[1;%d%c", m, (char)('P' + (k - XK_F1))); else snprintf(o, sizeof o, "\033O%c", (char)('P' + (k - XK_F1))); }
    if (k == XK_ISO_Left_Tab) snprintf(o, sizeof o, "\033[Z");
    if (k == XK_BackSpace) snprintf(o, sizeof o, "%s%c", a ? "\033" : "", c ? 8 : 127);
    if (o[0]) { mandas(T, o); T->vista = 0; repinta = 1; T->sel = 0; return; }
    if (!n) return;
    if (a && n < 100) { memmove(b + 1, b, (size_t)n); b[0] = 27; n++; }
    manda(T, b, (size_t)n);
    if (T->vista) { T->vista = 0; repinta = 1; }
    if (T->sel) { T->sel = 0; repinta = 1; }
}

/* ---------------------------------------------------------------- mouse */
static void celda(int mx, int my, int *x, int *y) { *x = (mx - MG) / cw; *y = my < TAB_H + MG ? -1 : (my - TAB_H - MG) / ch; if (mx < MG) *x = 0; if (*x >= T->cols) *x = T->cols - 1; }

static void raton(int b, int x, int y, int suelta, unsigned est)        /* se lo cuenta al programa (vim, htop, mc...) */
{
    char s[40];
    b += (est & ShiftMask ? 4 : 0) + (est & Mod1Mask ? 8 : 0) + (est & ControlMask ? 16 : 0);
    if (y < 0) y = 0;
    if (y >= T->rens) y = T->rens - 1;
    if (T->sgr) { snprintf(s, sizeof s, "\033[<%d;%d;%d%c", b, x + 1, y + 1, suelta ? 'm' : 'M'); mandas(T, s); }
    else if (x < 223 && y < 223) { if (suelta) b = (b & ~3) | 3; char q[6] = { 27, '[', 'M', (char)(32 + b), (char)(33 + x), (char)(33 + y) }; manda(T, q, 6); }
}

static int palabra(uint32_t c) { return c > 127 || (c > 32 && !strchr("\"'()[]{}<>|;,`", (int)c)); }

static void extiende(int modo_)                          /* 2 = por palabras, 3 = por renglones */
{
    Term *t = T; Ren *r = t->alt ? ren(t, t->sy1) : t->sy1 < t->hn ? hist(t, t->sy1) : ren(t, t->sy1 - t->hn); int n = !t->alt && t->sy1 < t->hn ? r->n : t->cols;
    if (modo_ == 3) { t->sx0 = 0; t->sx1 = t->cols - 1; return; }
    if (t->sx1 < n && palabra(r->c[t->sx1].c)) { while (t->sx0 > 0 && palabra(r->c[t->sx0 - 1].c)) t->sx0--; while (t->sx1 < n - 1 && palabra(r->c[t->sx1 + 1].c)) t->sx1++; }
}

static void limpia_todo(void)
{
    for (int i = 0; i < T->hn; i++) { free(hist(T, i)->c); hist(T, i)->c = NULL; }
    T->hn = T->hini = T->vista = T->sel = 0; mandas(T, "\f"); todo(T); repinta = 1;
}

static void pestana_nueva(void) { char d[1024]; carpeta_de(T, d, sizeof d); nueva(d, NULL); }
static void mueve_tab(int d) { int i = num_tab(T), j = i + d; if (j < 0 || j >= ntab) return; tab[i] = tab[j]; tab[j] = T; repinta = 1; }
#define COPIAR (T->sel ? "Copiar\tCtrl+Shift+C" : "\1Copiar\tCtrl+Shift+C")

static void menu_term(int x, int y)
{
    const char *it[] = { COPIAR, "Pegar\tCtrl+Shift+V", NULL, "Pestaña nueva\tCtrl+Shift+T", "Ventana nueva\tCtrl+Shift+N", NULL, "Limpiar todo", "Preferencias...\tCtrl+Shift+P", NULL, "Cerrar pestaña\tCtrl+Shift+W" };
    switch (menu(fu, x, y, it, 10)) {
    case 0: copia(1); break;
    case 1: pide_pegar(1); break;
    case 3: pestana_nueva(); break;
    case 4: otra_ventana(); break;
    case 6: limpia_todo(); break;
    case 7: preferencias(); break;
    case 9: pide_cerrar(1); break;
    }
}

static int otro_menu(int x, int y, int flecha)          /* con un menu abierto, pasar el mouse por otro titulo lo abre */
{
    if (flecha) return (men_on - 1 + flecha + 4) % 4 + 1;
    int wx, wy; Window w; XTranslateCoordinates(dpy, DefaultRootWindow(dpy), win, x, y, &wx, &wy, &w);
    int m = wy >= 0 && wy < men_h ? que_menu(wx) : 0; return m == men_on ? 0 : m;
}

static void barra_menu(int cual)
{
    int r = -1;
    do {
        men_on = cual; pinta(1); XFlush(dpy);
        const char *it[8 + MAXTAB]; static char nt[MAXTAB][90]; int n = 0, wx, wy; Window w;
        if (cual == 1) { const char *l[] = { "Pestaña nueva\tCtrl+Shift+T", "Ventana nueva\tCtrl+Shift+N", NULL, "Cerrar pestaña\tCtrl+Shift+W", "Salir\tCtrl+Shift+Q" }; memcpy(it, l, sizeof l); n = 5; }
        if (cual == 2) { const char *l[] = { COPIAR, "Pegar\tCtrl+Shift+V", "Seleccionar todo", NULL, "Letra más grande\tCtrl +", "Letra más chica\tCtrl -", "Letra normal\tCtrl 0", NULL, "Limpiar todo", NULL, "Preferencias...\tCtrl+Shift+P" }; memcpy(it, l, sizeof l); n = 11; }
        if (cual == 3) {
            int i = num_tab(T);
            const char *l[] = { ntab > 1 ? "Siguiente\tCtrl+Tab" : "\1Siguiente\tCtrl+Tab", ntab > 1 ? "Anterior\tCtrl+Shift+Tab" : "\1Anterior\tCtrl+Shift+Tab", i ? "Mover a la izquierda" : "\1Mover a la izquierda", i < ntab - 1 ? "Mover a la derecha" : "\1Mover a la derecha", NULL };
            memcpy(it, l, sizeof l); n = 5;
            for (i = 0; i < ntab; i++) { snprintf(nt[i], sizeof nt[i], "%s%d  %.60s", tab[i] == T ? "• " : "   ", i + 1, tab[i]->tit); for (int k = (int)strlen(nt[i]); k && ((unsigned char)nt[i][k - 1] & 0xC0) == 0x80 && k > 60; ) nt[i][--k] = 0; it[n++] = nt[i]; }
        }
        if (cual == 4) { const char *l[] = { "Atajos de teclado", "Acerca de CTerminal" }; memcpy(it, l, sizeof l); n = 2; }
        XTranslateCoordinates(dpy, win, DefaultRootWindow(dpy), men_x[cual - 1], men_h - 1, &wx, &wy, &w);
        menu_otro = otro_menu; r = menu(fu, wx, wy, it, n); menu_otro = NULL;
        if (r < -100) cual = -100 - r;
    } while (r < -100);
    men_on = 0; repinta = 1;
    if (r < 0) return;
    if (cual == 2 && r == 10) { preferencias(); return; }
    switch (cual * 10 + (r > 9 ? 9 : r)) {
    case 10: pestana_nueva(); return;
    case 11: otra_ventana(); return;
    case 13: pide_cerrar(1); return;
    case 14: pide_cerrar(2); return;
    case 20: copia(1); return;
    case 21: pide_pegar(1); return;
    case 22: T->sx0 = 0; T->sy0 = 0; T->sx1 = T->cols - 1; T->sy1 = T->alt ? T->rens - 1 : T->hn + T->y; T->sel = 1; copia(0); todo(T); return;
    case 24: zoom(1); return;
    case 25: zoom(-1); return;
    case 26: zoom(0); return;
    case 28: limpia_todo(); return;
    case 30: cambia((num_tab(T) + 1) % ntab); return;
    case 31: cambia((num_tab(T) + ntab - 1) % ntab); return;
    case 32: mueve_tab(-1); return;
    case 33: mueve_tab(1); return;
    case 40: case 41: aviso = r + 1; return;
    }
    if (cual == 3 && r >= 5) cambia(r - 5);
}

static int sel_modo, apretado;
static void boton(XButtonEvent *e)
{
    static Time ult; static int veces, ux, uy; int x, y;
    if (preg_que) {
        if (e->button == Button1 && e->y > TAB_H && e->y < TAB_H + PRE_H && e->x > W - 206) { int q = preg_que; preg_que = 0; repinta = 1; if (e->x < W - 110) { if (q == 2) saliendo = 1; else if (q == 1) quita(T); } }
        return;
    }
    if (aviso) { aviso = 0; repinta = 1; return; }
    if (e->y < men_h) { int m = que_menu(e->x); if (m && e->button == Button1) barra_menu(m); return; }
    if (e->y < TAB_H) {
        int a = ancho_tab(), i = (e->x - 4) / a; char d[1024];
        if (e->button == Button4 || e->button == Button5) { cambia((num_tab(T) + (e->button == Button4 ? ntab - 1 : 1)) % ntab); return; }
        if (e->x < 4) return;
        if (i < ntab) { if (e->button == Button2 || (e->button == Button1 && a > 40 && e->x > 4 + i * a + a - 24)) { cambia(i); pide_cerrar(1); } else cambia(i); if (e->button == Button3) menu_term(e->x_root, e->y_root); }
        else if (e->button == Button1 && e->x < 4 + ntab * a + 28) { carpeta_de(T, d, sizeof d); nueva(d, NULL); }
        return;
    }
    if (e->x >= W - BARRA && e->button == Button1 && T->hn && !T->alt) { int by, h; barra_v(&by, &h); arr_barra = e->y >= by && e->y < by + h ? e->y - by + 1 : h / 2 + 1; XEvent k = { .xmotion = { .type = MotionNotify, .window = win, .x = e->x, .y = e->y } }; XPutBackEvent(dpy, &k); return; }
    celda(e->x, e->y, &x, &y);
    if (T->raton && !(e->state & ShiftMask) && !T->vista) {         /* con Shift el mouse es de la terminal, no del programa */
        if (e->button <= 3) { apretado = (int)e->button; raton((int)e->button - 1, x, y, 0, e->state); } else if (e->button <= 5) raton(60 + (int)e->button, x, y, 0, e->state);
        return;
    }
    if (e->button == Button4 || e->button == Button5) {
        if (T->alt) for (int i = 0; i < 3; i++) mandas(T, T->appcur ? e->button == Button4 ? "\033OA" : "\033OB" : e->button == Button4 ? "\033[A" : "\033[B");
        else corre_vista(e->button == Button4 ? 3 : -3);
        return;
    }
    if (e->button == Button2) { pide_pegar(0); return; }
    if (e->button == Button3) { menu_term(e->x_root, e->y_root); return; }
    if (e->button != Button1) return;
    if (y >= T->rens) y = T->rens - 1;
    veces = e->time - ult < 350 && abs(x - ux) < 2 && y == uy ? veces % 3 + 1 : 1; ult = e->time; ux = x; uy = y;
    if (e->state & ShiftMask && T->sel) { T->sx1 = x; T->sy1 = abs_y(T, y); sel_modo = 1; }
    else { T->sx0 = T->sx1 = x; T->sy0 = T->sy1 = abs_y(T, y); T->sel = veces > 1; sel_modo = 1; if (veces > 1) extiende(veces); if (veces > 1) sel_modo = 0, copia(0); }
    repinta = 1;
}

static void mueve(XMotionEvent *e)
{
    int x, y;
    while (XCheckTypedWindowEvent(dpy, win, MotionNotify, (XEvent *)e)) ;
    if (arr_barra) { int by, h, alto = H - TAB_H - 4; barra_v(&by, &h); int p = e->y - arr_barra + 1 - TAB_H - 2; if (alto > h) T->vista = T->hn - T->hn * p / (alto - h); corre_vista(0); return; }
    int i = e->y < TAB_H && e->x >= 4 && e->y >= men_h ? (e->x - 4) / ancho_tab() : -1; if (i > ntab || (i == ntab && e->x > 4 + ntab * ancho_tab() + 28)) i = -1;
    if (i != enc_tab) { enc_tab = i; repinta = 1; }
    XDefineCursor(dpy, win, e->y < TAB_H || e->x >= W - BARRA ? cur_flecha : cur_txt);
    celda(e->x, e->y, &x, &y);
    if (T->raton >= 1002 && !(e->state & ShiftMask)) {
        static int lx, ly;
        if ((x != lx || y != ly) && (apretado || T->raton == 1003) && y >= 0) { raton(32 + (apretado ? apretado - 1 : 3), x, y, 0, e->state); lx = x; ly = y; }
        return;
    }
    if (!sel_modo || !(e->state & Button1Mask)) return;
    if (y < 0) { corre_vista(1); y = 0; }
    if (y >= T->rens) { corre_vista(-1); y = T->rens - 1; }
    int ay = abs_y(T, y);
    if (x != T->sx1 || ay != T->sy1 || T->sel) { T->sx1 = x; T->sy1 = ay; T->sel = 1; repinta = 1; }
}

static void suelta(XButtonEvent *e)
{
    int x, y;
    if (arr_barra) { arr_barra = 0; repinta = 1; return; }
    if (!T) return;
    celda(e->x, e->y, &x, &y);
    if (T->raton && apretado && e->button <= 3) { raton((int)e->button - 1, x, y, 1, e->state); apretado = 0; return; }
    if (e->button == Button1 && sel_modo) { sel_modo = 0; if (T->sel) copia(0); }
}

/* ---------------------------------------------------------------- inicio */
#include "ajustes.h"

static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static void evento(XEvent *e)
{
    if (XFilterEvent(e, None)) return;
    if (pw && e->xany.window == pw) { evento_pref(e); return; }
    switch (e->type) {
    case Expose: expone(e); break;
    case MappingNotify: XRefreshKeyboardMapping(&e->xmapping); break;                      /* cambiaron el teclado (setxkbmap) */
    case ConfigureNotify: {
        while (XCheckTypedWindowEvent(dpy, win, ConfigureNotify, e)) ;
        int w = e->xconfigure.width, h = e->xconfigure.height, c, r;
        if (w == W && h == H) break;
        W = w; H = h; XFreePixmap(dpy, buf); buf = XCreatePixmap(dpy, win, (unsigned)W, (unsigned)H, (unsigned)prof);
        cuadricula(&c, &r); for (int i = 0; i < ntab; i++) mide(tab[i], c, r);
        repinta = 1; break; }
    case KeyPress: if (T) tecla(&e->xkey); break;
    case ButtonPress: if (T) boton(&e->xbutton); break;
    case ButtonRelease: suelta(&e->xbutton); break;
    case MotionNotify: if (T) mueve(&e->xmotion); break;
    case LeaveNotify: if (enc_tab >= 0) { enc_tab = -1; repinta = 1; } break;
    case FocusIn: case FocusOut:
        if (e->xfocus.mode == NotifyGrab || e->xfocus.mode == NotifyUngrab) break;
        foco = e->type == FocusIn; if (xic) { if (foco) XSetICFocus(xic); else XUnsetICFocus(xic); }
        if (T) { T->sucio[T->y] = 1; if (T->foco) mandas(T, foco ? "\033[I" : "\033[O"); } break;
    case SelectionRequest: sirve(&e->xselectionrequest); break;
    case SelectionNotify:
        if (e->xselection.property && T) {
            Atom t; int f; unsigned long n, b; unsigned char *d = NULL;
            if (XGetWindowProperty(dpy, win, A_paste, 0, 1 << 24, True, AnyPropertyType, &t, &f, &n, &b, &d) == Success && d) { if (f == 8 && n) pega((char *)d, n); XFree(d); }
        } break;
    case ClientMessage:
        if (e->xclient.message_type == XInternAtom(dpy, "_CTERMINAL_RECARGA", False)) { if (!pw) ajustes(); }
        else if (e->xclient.message_type == A_prot && (Atom)e->xclient.data.l[0] == A_del && T) pide_cerrar(2);
        break;
    }
}

int main(int argc, char **argv)
{
    char *dir = NULL, **cmd = NULL, *una[2] = { NULL, NULL }; const char *tit = NULL; int c0 = 90, r0 = 26;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-e") || !strcmp(a, "-x") || !strcmp(a, "--")) { if (v) cmd = &argv[i + 1]; break; }
        else if (!strncmp(a, "--command=", 10)) { una[0] = a + 10; cmd = una; }
        else if (!strncmp(a, "--working-directory=", 20)) dir = a + 20;
        else if ((!strcmp(a, "-d") || !strcmp(a, "--working-directory")) && v) { dir = v; i++; }
        else if ((!strcmp(a, "-T") || !strcmp(a, "-t") || !strcmp(a, "--title")) && v) { tit = v; i++; }
        else if (!strncmp(a, "--title=", 8)) tit = a + 8;
        else if (!strcmp(a, "-g") && v) { sscanf(v, "%dx%d", &c0, &r0); i++; }
        else if (!strcmp(a, "--version")) { puts("cterminal " VERSION); return 0; }
        else { printf("CTerminal " VERSION " - la terminal de CarlOS\n\n  cterminal [-d CARPETA] [-T TITULO] [-g 90x26] [-e COMANDO ARGS...]\n\nAjustes: ~/.config/cterminal/config (mira config.ejemplo)\n"); return strcmp(a, "-h") && strcmp(a, "--help"); }
    }
    if (!setlocale(LC_CTYPE, "") || strcmp(setlocale(LC_CTYPE, NULL), "C") == 0) setlocale(LC_CTYPE, "C.UTF-8");
    signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN);
    abre_x(); ajustes(); abre_letra(); cui_expose = expone;
    fu = XftFontOpenName(dpy, scr, "DejaVu Sans:pixelsize=12");
    if (c0 < 10) c0 = 10;
    if (r0 < 3) r0 = 3;
    W = c0 * cw + 2 * MG + BARRA; H = r0 * ch + 2 * MG + TAB_H;
    XSetWindowAttributes sa = { .background_pixel = c_fondo, .bit_gravity = NorthWestGravity, .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask | StructureNotifyMask | FocusChangeMask };
    win = XCreateWindow(dpy, DefaultRootWindow(dpy), 0, 0, (unsigned)W, (unsigned)H, 0, prof, InputOutput, vis, CWBackPixel | CWBitGravity | CWEventMask, &sa);
    A_prot = XInternAtom(dpy, "WM_PROTOCOLS", False); A_del = XInternAtom(dpy, "WM_DELETE_WINDOW", False); A_utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    A_clip = XInternAtom(dpy, "CLIPBOARD", False); A_targets = XInternAtom(dpy, "TARGETS", False); A_name = XInternAtom(dpy, "_NET_WM_NAME", False); A_paste = XInternAtom(dpy, "CTERMINAL_PEGA", False);
    XSetWMProtocols(dpy, win, &A_del, 1);
    XClassHint cl = { "cterminal", "CTerminal" }; XSetClassHint(dpy, win, &cl);
    XSizeHints h = { .flags = PMinSize | PResizeInc | PBaseSize, .min_width = 10 * cw + 2 * MG + BARRA, .min_height = 3 * ch + 2 * MG + TAB_H, .width_inc = 1, .height_inc = 1, .base_width = 0, .base_height = 0 };
    XSetWMNormalHints(dpy, win, &h);
    XWMHints wh = { .flags = InputHint | StateHint, .input = True, .initial_state = NormalState }; XSetWMHints(dpy, win, &wh);
    long *ic = malloc(sizeof(long) * (2 + ICONO_W * ICONO_H)); ic[0] = ICONO_W; ic[1] = ICONO_H; for (int i = 0; i < ICONO_W * ICONO_H; i++) ic[2 + i] = (long)icono_px[i];
    XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_ICON", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)ic, 2 + ICONO_W * ICONO_H); free(ic);
    long pid = getpid(); XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1);
    cur_txt = XCreateFontCursor(dpy, XC_xterm); cur_flecha = XCreateFontCursor(dpy, XC_left_ptr); XDefineCursor(dpy, win, cur_txt);
    XSetLocaleModifiers(""); if (!(xim = XOpenIM(dpy, NULL, NULL, NULL))) { XSetLocaleModifiers("@im=none"); xim = XOpenIM(dpy, NULL, NULL, NULL); }
    if (xim) xic = XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, win, XNFocusWindow, win, NULL);
    buf = XCreatePixmap(dpy, win, (unsigned)W, (unsigned)H, (unsigned)prof);
    nueva(dir, cmd); if (tit) { snprintf(T->tit, sizeof T->tit, "%.190s", tit); titulo(); }
    XMapWindow(dpy, win);

    long pintado = 0; static unsigned char b[65536];
    while (!saliendo) {
        while (!saliendo && XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); evento(&e); }
        if (saliendo) break;
        int falta = repinta; for (int y = 0; !falta && y < T->rens; y++) falta = T->sucio[y] && !T->vista;
        long ya = ms(); int espera = -1;
        if (falta) { if (ya - pintado >= 14) { pinta(repinta); XFlush(dpy); pintado = ya; continue; } espera = (int)(14 - (ya - pintado)); }
        struct pollfd p[MAXTAB + 1] = { { ConnectionNumber(dpy), POLLIN, 0 } }; Term *q[MAXTAB]; int n = ntab;
        for (int i = 0; i < n; i++) { q[i] = tab[i]; p[i + 1] = (struct pollfd){ tab[i]->fd, (short)(POLLIN | (tab[i]->ns ? POLLOUT : 0)), 0 }; }
        XFlush(dpy);
        if (poll(p, (nfds_t)n + 1, espera) <= 0) continue;
        for (int i = 0; i < n && !saliendo; i++) {
            Term *t = q[i];
            if (p[i + 1].revents & POLLOUT && t->ns) { ssize_t k = write(t->fd, t->sale, t->ns); if (k > 0) { t->ns -= (size_t)k; memmove(t->sale, t->sale + k, t->ns); } }
            if (!(p[i + 1].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            ssize_t k = read(t->fd, b, sizeof b);
            if (k > 0) { come(t, b, (int)k); if (t != T && !t->novedad) { t->novedad = 1; repinta = 1; } if (t->vista) repinta = 1; }
            else if (k == 0 || (errno != EAGAIN && errno != EINTR)) quita(t);
        }
    }
    for (int i = 0; i < ntab; i++) kill(tab[i]->pid, SIGHUP);
    XCloseDisplay(dpy);
    return 0;
}
