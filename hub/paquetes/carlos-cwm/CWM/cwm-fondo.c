/* SPDX-License-Identifier: GPL-2.0-or-later
 * cwm-fondo - fondo animado de CWM: listones de lineas que ondulan y, si el tema lo pide, nieve.
 *
 * Es el relleno para cuando no hay fondo de pantalla.  Dibuja en la ventana raiz (por eso los clics
 * del escritorio siguen siendo de CWM), manda solo los cuadritos que cambian y se ven, y descansa si
 * todo esta tapado o si alguien pone un fondo de verdad (feh, nitrogen, pcmanfm --desktop...).
 *
 * Tambien pinta encima los iconos del escritorio: CFileM pone por cada uno una ventana InputOnly con su dibujo en la
 * propiedad _CWM_ICONO (ancho y alto en uint32, y los pixeles ARGB premultiplicados); aqui solo se componen.
 *
 * Que fondo poner lo dice ~/.config/cwm/fondo (lo escribe cwm-fondos):
 *   fondo=auto | olas:carlos | olas:navidad | olas:noche | imagen:/ruta/a/la/foto.jpg
 *   ajuste=llenar | ajustar | estirar | centro | mosaico        nieve=auto | si | no
 *
 *   cwm-fondo [--tema DIR] [--fps N] [--quieto]
 *   cwm-fondo --mini FONDO SALIDA.raw ANCHO ALTO     miniatura (no necesita X); FONDO como arriba
 *   cwm-fondo --olvida      borra el fondo que dejo la pantalla de entrada (LightDM) y termina
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xinerama.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <math.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <time.h>
#include <unistd.h>

#define TW 32                           /* cuadritos de 32x16 */
#define TH 16
#define NSEN 4096
#define LINEAS 13

typedef struct { int x, y, w, h; } Rect;
typedef struct { float x, y, r, v, fase; } Copo;

static Display *dpy;
static Window root;
static int W, H, tw, th, nmon, nrect, ncopos, fallo_shm;
static uint32_t *fb, *bg;               /* lo que se ve / el degradado quieto */
static uint8_t *sucio, *antes, *tapado, *con_icono;
typedef struct { Window w; int x, y, an, al, visto, leer; uint32_t *px; } Icono;          /* los del escritorio (cfilem --escritorio) */
static Icono *ic; static int nic; static Atom a_icono;
static Rect mon[16], tapa[256];
static Copo *copos;
static float sen[NSEN];
static unsigned long c_arriba = 0xffd23c, c_abajo = 0xe08a10, c_linea = 0xfffae1;
static int nieve, olas = 1;
static char imagen[1000], ajuste[20] = "llenar";

static int xerr(Display *d, XErrorEvent *e) { (void)d; (void)e; fallo_shm = 1; return 0; }
static float S(float vueltas)           /* seno de tabla, interpolado para que las curvas no hagan escalones */
{
    float p = (vueltas + 4096.f) * NSEN; int i = (int)p;
    return sen[i & (NSEN - 1)] + (sen[(i + 1) & (NSEN - 1)] - sen[i & (NSEN - 1)]) * (p - i);
}

static void mezcla(int x, int y, unsigned long c, int a)        /* a: 0..256 */
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint32_t *p = &fb[y * W + x], rb = *p & 0xff00ff, g = *p & 0x00ff00;
    rb += (((uint32_t)(c & 0xff00ff) - rb) * (uint32_t)a) >> 8;
    g += (((uint32_t)(c & 0x00ff00) - g) * (uint32_t)a) >> 8;
    *p = (rb & 0xff00ff) | (g & 0x00ff00);
}

static void marca(int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    for (int j = y0 / TH; j <= y1 / TH && y0 <= y1; j++) for (int i = x0 / TW; i <= x1 / TW; i++) sucio[j * tw + i] = 1;
}

static void lee_tema(const char *dir)
{
    char p[1300], l[256];
    snprintf(p, sizeof p, "%s/tema.conf", dir);
    FILE *f = fopen(p, "r");
    while (f && fgets(l, sizeof l, f)) {
        sscanf(l, "fondo_arriba=%lx", &c_arriba); sscanf(l, "fondo_abajo=%lx", &c_abajo);
        sscanf(l, "fondo_linea=%lx", &c_linea); sscanf(l, "nieve=%d", &nieve);
    }
    if (f) fclose(f);
}

static void paleta(const char *n)       /* las mismas de cwm-tema */
{
    static const struct { const char *n; unsigned long a, b, l; int nieve; } p[] = {
        { "carlos", 0xffd640, 0xe8920e, 0xfffbe4, 0 }, { "navidad", 0x070e2c, 0x143470, 0x96c4ff, 100 }, { "noche", 0x080c16, 0x0e302c, 0x5cd68c, 0 },
        { "carlos32", 0x3cc0ff, 0x0082d6, 0xf0ffd2, 0 }, { "navidad32", 0x070e2c, 0x143470, 0x96c4ff, 100 } };
    for (int i = 0; i < 5; i++) if (!strcmp(n, p[i].n)) { c_arriba = p[i].a; c_abajo = p[i].b; c_linea = p[i].l; nieve = p[i].nieve; }
}

static void elige(const char *f)
{
    if (!strncmp(f, "olas:", 5)) paleta(f + 5);
    else if (!strncmp(f, "imagen:", 7)) { snprintf(imagen, sizeof imagen, "%s", f + 7); olas = nieve = 0; }
}

static void lee_eleccion(void)
{
    const char *h = getenv("HOME"), *x = getenv("CWM_CONFIG");
    char p[700], l[1100], fondo[1100] = "", nv[20] = "";
    if (x) snprintf(p, sizeof p, "%.600s/fondo", x); else snprintf(p, sizeof p, "%.600s/.config/cwm/fondo", h ? h : "");
    FILE *f = fopen(p, "r");
    while (f && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "fondo=", 6)) snprintf(fondo, sizeof fondo, "%s", l + 6);
        sscanf(l, "ajuste=%19s", ajuste); sscanf(l, "nieve=%19s", nv);
    }
    if (f) fclose(f);
    elige(fondo);
    if (!strcmp(nv, "si")) nieve = 100;
    if (!strcmp(nv, "no")) nieve = 0;
}

/* copia un pedazo de la imagen sobre bg, con transparencia, recortado al monitor m */
static void pega(GdkPixbuf *g, Rect m, int x0, int y0)
{
    int w = gdk_pixbuf_get_width(g), h = gdk_pixbuf_get_height(g), st = gdk_pixbuf_get_rowstride(g), ch = gdk_pixbuf_get_n_channels(g);
    const guchar *s = gdk_pixbuf_read_pixels(g);
    for (int y = y0 < m.y ? m.y : y0; y < y0 + h && y < m.y + m.h && y < H; y++)
        for (int x = x0 < m.x ? m.x : x0; x < x0 + w && x < m.x + m.w && x < W; x++) {
            const guchar *q = s + (y - y0) * st + (x - x0) * ch;
            int a = ch == 4 ? q[3] : 255; uint32_t *d = &bg[y * W + x], o = 0;
            for (int k = 0; k < 3; k++) { int v = (int)(*d >> (16 - 8 * k) & 255); o = o << 8 | (uint32_t)((q[k] * a + v * (255 - a)) / 255); }
            *d = o;
        }
}

static int pon_imagen(void)
{
    GError *er = NULL;
    GdkPixbuf *a = gdk_pixbuf_new_from_file(imagen, &er), *g = a ? gdk_pixbuf_apply_embedded_orientation(a) : NULL;
    if (a) g_object_unref(a);
    if (!g) { fprintf(stderr, "cwm-fondo: no pude abrir %s: %s\n", imagen, er ? er->message : "?"); if (er) g_error_free(er); return 0; }
    int iw = gdk_pixbuf_get_width(g), ih = gdk_pixbuf_get_height(g);
    for (int i = 0; i < nmon; i++) {
        Rect m = mon[i];
        for (int y = m.y; y < m.y + m.h && y < H; y++) for (int x = m.x; x < m.x + m.w && x < W; x++) bg[y * W + x] = 0x101412;
        if (!strcmp(ajuste, "mosaico")) { for (int y = 0; y < m.h; y += ih) for (int x = 0; x < m.w; x += iw) pega(g, m, m.x + x, m.y + y); continue; }
        double kx = (double)m.w / iw, ky = (double)m.h / ih;
        if (!strcmp(ajuste, "centro")) kx = ky = 1;
        else if (!strcmp(ajuste, "ajustar")) kx = ky = kx < ky ? kx : ky;
        else if (strcmp(ajuste, "estirar")) kx = ky = kx > ky ? kx : ky;
        int w = (int)(iw * kx + .5), h = (int)(ih * ky + .5); if (w < 1) w = 1; if (h < 1) h = 1;
        GdkPixbuf *e = kx == 1 && ky == 1 ? g_object_ref(g) : gdk_pixbuf_scale_simple(g, w, h, GDK_INTERP_BILINEAR);
        if (!e) continue;
        pega(e, m, m.x + (m.w - w) / 2, m.y + (m.h - h) / 2);
        g_object_unref(e);
    }
    g_object_unref(g);
    return 1;
}

static void hace_degradado(void)        /* con una luz suave en diagonal y tramado para que no salgan franjas */
{
    static const int bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    for (int m = 0; m < nmon; m++) for (int y = mon[m].y; y < mon[m].y + mon[m].h && y < H; y++)
        for (int x = mon[m].x; x < mon[m].x + mon[m].w && x < W; x++) {
            float u = (float)(x - mon[m].x) / mon[m].w, v = (float)(y - mon[m].y) / mon[m].h;
            float t = v * .85f + u * .15f, dx = u - .3f, dy = v - .2f, luz = .16f * expf(-(dx * dx + dy * dy) * 5);
            uint32_t o = 0;
            for (int s = 16; s >= 0; s -= 8) {
                float a = (float)(c_arriba >> s & 255), b = (float)(c_abajo >> s & 255), c = a + (b - a) * t;
                c += (255 - c) * luz + (float)bayer[(y & 3) * 4 + (x & 3)] / 16.f;
                o |= (uint32_t)(c > 255 ? 255 : c) << s;
            }
            bg[y * W + x] = o;
        }
}

/* un liston: LINEAS curvas parecidas que se juntan y se separan, con un velo entre la primera y la ultima */
static void liston(Rect m, float t, float centro, float alto, float f1, float f2, float fase, float fuerza)
{
    static float ant[LINEAS], sig[LINEAS];
    int ymin = H, ymax = 0;
    for (int x = m.x; x < m.x + m.w && x < W; x++) {
        int paso = (x - m.x) & 3;
        if (!paso) for (int p = x == m.x ? 0 : 1; p < 2; p++) {         /* la curva se calcula cada 4 columnas */
            float u = (float)(x - m.x + 4 * p) / m.w;
            float a = S(u * f1 + t * .021f + fase), b = S(u * f2 - t * .013f + fase * 2.3f);
            float abre = .25f + .75f * (.5f + .5f * S(u * .8f - t * .017f + fase * 1.7f));
            float giro = S(u * .55f + t * .011f + fase);
            if (p) memcpy(ant, sig, sizeof ant);
            for (int k = 0; k < LINEAS; k++) {
                float s = (float)k / (LINEAS - 1) - .5f;
                sig[k] = m.y + m.h * (centro + alto * (.62f * a + .38f * b + s * abre * (1.1f + .7f * giro) + s * s * b * .5f));
            }
        }
        float y0 = 1e9f, y1 = -1e9f, f = paso * .25f;
        for (int k = 0; k < LINEAS; k++) {
            float y = ant[k] + (sig[k] - ant[k]) * f;
            int yi = (int)y, al = (int)(fuerza * (k == 0 || k == LINEAS - 1 ? 165 : 72)), a1 = (int)((y - yi) * al);
            mezcla(x, yi, c_linea, al - a1); mezcla(x, yi + 1, c_linea, a1);
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        int velo = (int)(fuerza * 26);
        for (int y = (int)y0 + 1; y <= (int)y1; y++) mezcla(x, y, c_linea, velo);
        if ((int)y0 < ymin) ymin = (int)y0;
        if ((int)y1 + 1 > ymax) ymax = (int)y1 + 1;
        if (x % TW == TW - 1 || x == m.x + m.w - 1) { marca(x - x % TW, ymin, x, ymax); ymin = H; ymax = 0; }
    }
}

static float azar(void) { return (float)rand() / (float)RAND_MAX; }

static void cae_nieve(float t, float dt)
{
    for (int i = 0; i < ncopos; i++) {
        Copo *c = &copos[i];
        c->y += c->v * dt;
        if (c->y > H + 6) { c->y = -6; c->x = azar() * W; }
        float x = c->x + S(t * .06f + c->fase) * 14, y = c->y, r = c->r;
        int x0 = (int)(x - r - 1), x1 = (int)(x + r + 1), y0 = (int)(y - r - 1), y1 = (int)(y + r + 1);
        for (int j = y0; j <= y1; j++) for (int k = x0; k <= x1; k++) {
            float d = r + .5f - sqrtf((k - x) * (k - x) + (j - y) * (j - y));
            if (d > 0) mezcla(k, j, 0xffffff, (int)((d > 1 ? 1 : d) * (90 + 45 * r)));
        }
        marca(x0, y0, x1, y1);
    }
}

static void lee_icono(Icono *o)
{
    Atom t; int f; unsigned long n = 0, b; unsigned char *d = NULL;
    o->leer = 0; free(o->px); o->px = NULL;
    if (XGetWindowProperty(dpy, o->w, a_icono, 0, 65536, False, a_icono, &t, &f, &n, &b, &d) == Success && d && f == 8 && n >= 8) {
        uint32_t t2[2]; memcpy(t2, d, 8);
        if (t2[0] && t2[1] && t2[0] <= 256 && t2[1] <= 256 && n == 8 + 4ul * t2[0] * t2[1]) { o->an = (int)t2[0]; o->al = (int)t2[1]; o->px = malloc(n - 8); memcpy(o->px, d + 8, n - 8); }
    }
    if (d) XFree(d);
}

static void un_icono(Window w, int x, int y)
{
    int i = 0; while (i < nic && ic[i].w != w) i++;
    if (i == nic) {
        Atom t; int f; unsigned long n, b; unsigned char *d = NULL;             /* tiene dibujo? */
        XGetWindowProperty(dpy, w, a_icono, 0, 0, False, AnyPropertyType, &t, &f, &n, &b, &d); if (d) XFree(d);
        if (t != a_icono) return;
        ic = realloc(ic, sizeof *ic * (size_t)(nic + 1)); ic[nic++] = (Icono){ .w = w, .leer = 1 }; XSelectInput(dpy, w, PropertyChangeMask);
    }
    ic[i].x = x; ic[i].y = y; ic[i].visto = 1; if (ic[i].leer) lee_icono(&ic[i]);
}

/* los cuadritos con icono se pintan de nuevo desde el fondo en cada cuadro; solo se mandan a la pantalla si algo cambio ahi */
static void pinta_iconos(void)
{
    for (int i = 0; i < nic; i++) for (int y = 0; ic[i].px && y < ic[i].al; y++) {
        int sy = ic[i].y + y; if (sy < 0 || sy >= H) continue;
        for (int x = 0; x < ic[i].an; x++) {
            uint32_t s = ic[i].px[y * ic[i].an + x]; int sx = ic[i].x + x; if (!s || sx < 0 || sx >= W) continue;
            uint32_t *p = &fb[sy * W + sx], a = 255 - (s >> 24), rb = (*p & 0xff00ff) * a, g = (*p >> 8 & 255) * a;
            rb = (rb + 0x800080 + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff; g = (g + 128 + (g >> 8)) >> 8; *p = (s & 0xffffff) + (rb | g << 8);
        }
    }
}

static void mira_ventanas(void)         /* que cuadritos estan tapados por una ventana, y donde hay iconos */
{
    Window r, p, *k = NULL; unsigned n = 0;
    nrect = 0; for (int i = 0; i < nic; i++) ic[i].visto = 0;
    if (XQueryTree(dpy, root, &r, &p, &k, &n)) for (unsigned i = 0; i < n && nrect < 256; i++) {
        XWindowAttributes a;
        if (!XGetWindowAttributes(dpy, k[i], &a) || a.map_state != IsViewable) continue;
        if (a.class == InputOnly) { un_icono(k[i], a.x, a.y); continue; }
        if (a.class == InputOutput && a.width >= TW && a.height >= TH)
            tapa[nrect++] = (Rect){ a.x, a.y, a.width + 2 * a.border_width, a.height + 2 * a.border_width };
    }
    if (k) XFree(k);
    for (int i = 0; i < nic; i++) if (!ic[i].visto) { free(ic[i].px); ic[i--] = ic[--nic]; }
    memset(con_icono, 0, (size_t)tw * th);
    for (int i = 0; i < nic; i++) for (int y = ic[i].y < 0 ? 0 : ic[i].y / TH; ic[i].px && y <= (ic[i].y + ic[i].al - 1) / TH && y < th; y++)
        for (int x = ic[i].x < 0 ? 0 : ic[i].x / TW; x <= (ic[i].x + ic[i].an - 1) / TW && x < tw; x++) con_icono[y * tw + x] = 1;
    memset(tapado, 1, (size_t)tw * th);                         /* lo que no cae en ningun monitor cuenta como tapado */
    for (int m = 0; m < nmon; m++) for (int y = mon[m].y / TH; y <= (mon[m].y + mon[m].h - 1) / TH && y < th; y++)
        for (int x = mon[m].x / TW; x <= (mon[m].x + mon[m].w - 1) / TW && x < tw; x++) tapado[y * tw + x] = 0;
    for (int i = 0; i < nrect; i++) {
        Rect q = tapa[i];
        for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
            int bx = (x + 1) * TW, by = (y + 1) * TH;
            if (x * TW >= q.x && y * TH >= q.y && (bx > W ? W : bx) <= q.x + q.w && (by > H ? H : by) <= q.y + q.h) tapado[y * tw + x] = 1;
        }
    }
}

static int hay_fondo(Atom a)
{
    Atom t; int f; unsigned long n, b; unsigned char *d = NULL;
    XGetWindowProperty(dpy, root, a, 0, 1, False, AnyPropertyType, &t, &f, &n, &b, &d);
    if (d) XFree(d);
    return t != None;
}

static void prepara(void)               /* memoria y dibujo quieto, con W, H y los monitores ya puestos */
{
    tw = (W + TW - 1) / TW; th = (H + TH - 1) / TH;
    bg = calloc((size_t)W * H, 4);
    sucio = calloc((size_t)tw * th, 1); antes = calloc((size_t)tw * th, 1); tapado = calloc((size_t)tw * th, 1); con_icono = calloc((size_t)tw * th, 1);
    for (int i = 0; i < NSEN; i++) sen[i] = sinf((float)i * 6.2831853f / NSEN);
    if (!imagen[0] || !pon_imagen()) { if (imagen[0]) { imagen[0] = 0; olas = 1; } hace_degradado(); }
    ncopos = nieve ? (int)((size_t)W * H / 9000 * (size_t)nieve / 100) : 0;
    copos = calloc((size_t)ncopos + 1, sizeof *copos);
    for (int i = 0; i < ncopos; i++) {
        float r = .7f + 2.4f * azar() * azar();
        copos[i] = (Copo){ azar() * W, azar() * H, r, 18 + 20 * r, azar() };
    }
}

static void dibuja_olas(float t)
{
    for (int m = 0; m < nmon && olas; m++) {
        liston(mon[m], t, .60f, .13f, .9f, 1.7f, .10f, .55f);
        liston(mon[m], t, .66f, .10f, 1.2f, 2.1f, .47f, .85f);
    }
}

/* se dibuja a 4 veces el tamano y se reduce, para que las lineas se vean finas */
static int mini(const char *f, const char *sal, int w, int h)
{
    int k = strncmp(f, "imagen:", 7) ? 4 : 1;
    elige(f);
    if (k == 1 && access(imagen, R_OK)) return 1;
    W = w * k; H = h * k; nmon = 1; mon[0] = (Rect){ 0, 0, W, H };
    int era = imagen[0] != 0;
    prepara();
    if (era && !imagen[0]) return 1;
    fb = malloc((size_t)W * H * 4); memcpy(fb, bg, (size_t)W * H * 4);
    dibuja_olas(40); if (ncopos) { for (int i = 0; i < ncopos; i++) copos[i].r *= 1.6f; cae_nieve(40, 0); }
    FILE *o = fopen(sal, "wb");
    if (!o) return 1;
    unsigned char hd[8] = { 'C', 'I', 'M', 'G', (unsigned char)w, (unsigned char)(w >> 8), (unsigned char)h, (unsigned char)(h >> 8) };
    fwrite(hd, 1, 8, o);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        unsigned s[3] = { 0, 0, 0 };
        for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) { uint32_t p = fb[(y * k + j) * W + x * k + i]; s[0] += p & 255; s[1] += p >> 8 & 255; s[2] += p >> 16 & 255; }
        unsigned char px[4] = { (unsigned char)(s[0] / (unsigned)(k * k)), (unsigned char)(s[1] / (unsigned)(k * k)), (unsigned char)(s[2] / (unsigned)(k * k)), 255 };
        fwrite(px, 1, 4, o);
    }
    return fclose(o) != 0;
}

static double ahora(void) { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return s.tv_sec + s.tv_nsec / 1e9; }

int main(int argc, char **argv)
{
    int olvida = 0, fps = getenv("CWM_FPS") ? atoi(getenv("CWM_FPS")) : 20, quieto = 0;
    if (argc == 6 && !strcmp(argv[1], "--mini")) return mini(argv[2], argv[3], atoi(argv[4]), atoi(argv[5]));
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--tema") && i + 1 < argc) lee_tema(argv[++i]);
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--quieto")) quieto = 1;
        else if (!strcmp(argv[i], "--olvida")) olvida = 1;
        else { fprintf(stderr, "uso: cwm-fondo [--tema DIR] [--fps N] [--quieto] | --olvida\n"); return 2; }
    }
    if (fps < 1 || fps > 60) fps = 20;
    if (!olvida) lee_eleccion();
    if (!(dpy = XOpenDisplay(NULL))) { fprintf(stderr, "cwm-fondo: no puedo abrir el display\n"); return 1; }
    int scr = DefaultScreen(dpy), prof = DefaultDepth(dpy, scr);
    root = RootWindow(dpy, scr); W = DisplayWidth(dpy, scr); H = DisplayHeight(dpy, scr);
    if (olvida) {
        XDeleteProperty(dpy, root, XInternAtom(dpy, "_XROOTPMAP_ID", False));
        XDeleteProperty(dpy, root, XInternAtom(dpy, "ESETROOT_PMAP_ID", False));
        XCloseDisplay(dpy);
        return 0;
    }
    if (prof != 24) { XSetWindowBackground(dpy, root, BlackPixel(dpy, scr)); return 1; }
    XSetErrorHandler(xerr);

    /* solo uno a la vez: el nuevo se queda con la seleccion y el viejo se despide */
    Atom sel = XInternAtom(dpy, "_CWM_FONDO", False), pmap = XInternAtom(dpy, "_XROOTPMAP_ID", False); a_icono = XInternAtom(dpy, "_CWM_ICONO", False);
    Window yo = XCreateSimpleWindow(dpy, root, -5, -5, 1, 1, 0, 0, 0);
    XSetSelectionOwner(dpy, sel, yo, CurrentTime);

    const char *e = getenv("CWM_MONITORES"); Rect q; int nq = 0;
    while (e && nmon < 16 && sscanf(e, "%dx%d+%d+%d%n", &q.w, &q.h, &q.x, &q.y, &nq) == 4) { mon[nmon++] = q; e += nq; if (*e == ',') e++; }
    if (!nmon && XineramaIsActive(dpy)) {
        int n; XineramaScreenInfo *s = XineramaQueryScreens(dpy, &n);
        for (int i = 0; s && i < n && nmon < 16; i++) {
            int rep = s[i].width <= 0;                          /* las pantallas duplicadas se dibujan una vez */
            for (int k = 0; k < nmon; k++) rep |= mon[k].x == s[i].x_org && mon[k].y == s[i].y_org;
            if (!rep) mon[nmon++] = (Rect){ s[i].x_org, s[i].y_org, s[i].width, s[i].height };
        }
    }
    if (!nmon) mon[nmon++] = (Rect){ 0, 0, W, H };

    /* memoria compartida con X si se puede (mucho mas barato que mandar los pixeles por el socket) */
    GC gc = XCreateGC(dpy, root, 0, NULL);
    XShmSegmentInfo si; XImage *im = NULL;
    size_t px = (size_t)W * H;
    if (XShmQueryExtension(dpy) && (im = XShmCreateImage(dpy, DefaultVisual(dpy, scr), 24, ZPixmap, NULL, &si, W, H))) {
        si.shmid = shmget(IPC_PRIVATE, px * 4, IPC_CREAT | 0600);
        si.shmaddr = si.shmid < 0 ? (char *)-1 : shmat(si.shmid, NULL, 0);
        si.readOnly = False;
        XSync(dpy, False); fallo_shm = 0;
        if (si.shmaddr != (char *)-1) { XShmAttach(dpy, &si); XSync(dpy, False); } else fallo_shm = 1;
        if (si.shmid >= 0) shmctl(si.shmid, IPC_RMID, NULL);
        if (fallo_shm) { im->data = NULL; XDestroyImage(im); im = NULL; } else im->data = si.shmaddr;
    }
    int shm = im != NULL;
    if (!shm) im = XCreateImage(dpy, DefaultVisual(dpy, scr), 24, ZPixmap, 0, malloc(px * 4), W, H, 32, 0);
    fb = (uint32_t *)im->data;
    prepara();
    memcpy(fb, bg, px * 4);
    if (!olas && !ncopos) quieto = 1;                           /* una foto sin nieve: no hay nada que animar */

    XSelectInput(dpy, root, SubstructureNotifyMask | StructureNotifyMask | PropertyChangeMask);
    uint8_t *tenia = calloc((size_t)tw * th, 1); int pausa = hay_fondo(pmap), mirar = 1, listo = 0;
    double t0 = ahora() - 40, ult = ahora();
    for (;;) {
        while (XPending(dpy)) {
            XEvent ev; XNextEvent(dpy, &ev);
            if (ev.type == SelectionClear) return 0;
            if (ev.type == PropertyNotify && ev.xproperty.window != root) { if (ev.xproperty.atom == a_icono) for (int i = 0; i < nic; i++) if (ic[i].w == ev.xproperty.window) ic[i].leer = mirar = 1; }
            else if (ev.type == PropertyNotify) { if (ev.xproperty.atom == pmap) { pausa = hay_fondo(pmap); listo = 0; } }
            else if (ev.type == ConfigureNotify && ev.xconfigure.window == root) {
                if (ev.xconfigure.width != W || ev.xconfigure.height != H) { XCloseDisplay(dpy); execvp(argv[0], argv); return 1; }
            } else mirar = 1;
        }
        struct pollfd pf = { ConnectionNumber(dpy), POLLIN, 0 };
        if (pausa) { poll(&pf, 1, -1); continue; }
        if (!listo) {                   /* el degradado queda de fondo de la raiz: al destapar algo nunca sale negro */
            Pixmap pm = XCreatePixmap(dpy, root, W, H, 24);
            memcpy(fb, bg, px * 4);
            if (shm) XShmPutImage(dpy, pm, gc, im, 0, 0, 0, 0, W, H, False); else XPutImage(dpy, pm, gc, im, 0, 0, 0, 0, W, H);
            XSetWindowBackgroundPixmap(dpy, root, pm);
            XClearWindow(dpy, root); XFreePixmap(dpy, pm); XSync(dpy, False);
            listo = 1;
        }
        int movio = mirar;              /* algo se destapo o un icono cambio: esos cuadritos se mandan aunque las olas no los toquen */
        if (mirar) { memcpy(tenia, con_icono, (size_t)tw * th); mira_ventanas(); mirar = 0; }
        int libres = 0;
        for (int i = 0; i < tw * th; i++) libres += !tapado[i];
        if (!libres) { poll(&pf, 1, -1); ult = ahora(); continue; }

        double n = ahora(); float t = (float)fmod(n - t0, 100000), dt = (float)(n - ult); ult = n;
        if (dt > .2f) dt = .2f;
        uint8_t *x = antes; antes = sucio; sucio = x;           /* borra lo del cuadro anterior */
        memset(sucio, 0, (size_t)tw * th);
        for (int i = 0; i < tw * th; i++) if (antes[i] || con_icono[i] || (movio && tenia[i])) {
            int bx = i % tw * TW, by = i / tw * TH, bw = bx + TW > W ? W - bx : TW;
            for (int y = by; y < by + TH && y < H; y++) memcpy(&fb[y * W + bx], &bg[y * W + bx], (size_t)bw * 4);
        }
        dibuja_olas(t);
        cae_nieve(t, dt);
        pinta_iconos();
        if (movio) for (int i = 0; i < tw * th; i++) sucio[i] |= con_icono[i] | tenia[i];
        for (int y = 0; y < th; y++) for (int a = 0; a < tw; a++) {
            int b = a;
            while (b < tw && (sucio[y * tw + b] | antes[y * tw + b]) && !tapado[y * tw + b]) b++;
            if (b == a) continue;
            int sx = a * TW, sy = y * TH, w = (b * TW > W ? W : b * TW) - sx, h = sy + TH > H ? H - sy : TH;
            if (shm) XShmPutImage(dpy, root, gc, im, sx, sy, sx, sy, w, h, False); else XPutImage(dpy, root, gc, im, sx, sy, sx, sy, w, h);
            a = b;
        }
        XSync(dpy, False);
        if (quieto) { poll(&pf, 1, -1); continue; }
        double falta = 1.0 / fps - (ahora() - n);
        if (falta > 0) usleep((useconds_t)(falta * 1e6));
    }
}
