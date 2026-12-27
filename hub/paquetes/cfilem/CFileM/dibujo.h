/* SPDX-License-Identifier: GPL-2.0-or-later
 * dibujo.h - iconos (gdk-pixbuf), renglones para escribir y cuadros de dialogo */
#ifndef DIBUJO_H
#define DIBUJO_H
#include "cui.h"
#include <X11/keysym.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>

typedef struct { uint32_t *px; int w, h; } Pic;         /* colores ya multiplicados por su transparencia */
static XftFont *fu, *fn; static Atom A_del, A_prot, A_utf8, A_name; static XIM xim; static char dir_iconos[600];

static Pic de_pixbuf(GdkPixbuf *g)
{
    Pic r = { NULL, 0, 0 }; if (!g) return r;
    int st = gdk_pixbuf_get_rowstride(g), ch = gdk_pixbuf_get_n_channels(g); const guchar *s = gdk_pixbuf_read_pixels(g);
    r.w = gdk_pixbuf_get_width(g); r.h = gdk_pixbuf_get_height(g); r.px = malloc((size_t)r.w * (size_t)r.h * 4 + 4);
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) { const guchar *q = s + y * st + x * ch; uint32_t a = ch == 4 ? q[3] : 255; r.px[y * r.w + x] = a << 24 | q[0] * a / 255 << 16 | q[1] * a / 255 << 8 | q[2] * a / 255; }
    return r;
}

static Pic lee_pic(const char *p, int lado)             /* sin agrandar lo que es mas chico */
{
    Pic r = { NULL, 0, 0 }; int w = 0, h = 0; if (!gdk_pixbuf_get_file_info(p, &w, &h) || w < 1 || h < 1 || (double)w * h > 1.2e8) return r;
    GdkPixbuf *g = w > lado || h > lado || strstr(p, ".svg") ? gdk_pixbuf_new_from_file_at_size(p, lado, lado, NULL) : gdk_pixbuf_new_from_file(p, NULL), *o = g ? gdk_pixbuf_apply_embedded_orientation(g) : NULL;
    r = de_pixbuf(o); if (g) g_object_unref(g);
    if (o) g_object_unref(o);
    return r;
}

static Pic *ico(const char *nom, int lado)              /* de iconos/, y se guarda para la proxima */
{
    typedef struct { char n[24]; int l; Pic p; } Ico; static Ico **c; static int nc; char p[700];
    for (int i = 0; i < nc; i++) if (c[i]->l == lado && !strcmp(c[i]->n, nom)) return &c[i]->p;
    c = realloc(c, sizeof *c * (size_t)(nc + 1)); Ico *x = c[nc++] = calloc(1, sizeof(Ico));
    snprintf(p, sizeof p, "%s/%s.png", dir_iconos, nom); snprintf(x->n, sizeof x->n, "%.23s", nom); x->l = lado; x->p = lee_pic(p, lado); return &x->p;
}

/* icono de un programa: "firefox" o una ruta */
static Pic pic_app(const char *n, int lado)
{
    static const char *tema[] = { "hicolor", "Adwaita", "Papirus", "nuoveXT2", "gnome", "AdwaitaLegacy" }, *tam[] = { "128x128", "96x96", "64x64", "48x48", "256x256", "scalable", "32x32" }, *cl[] = { "apps", "categories", "actions", "devices", "places" }, *ext[] = { "png", "svg", "xpm" };
    Pic r = { NULL, 0, 0 }; char b[2][500], p[1400]; const char *h = getenv("HOME"); if (!n || !*n) return r;
    if (*n == '/') return lee_pic(n, lado);
    snprintf(b[0], 500, "%.450s/.local/share/icons", h ? h : ""); snprintf(b[1], 500, "/usr/share/icons");
    char lim[200]; snprintf(lim, sizeof lim, "%.199s", n); char *e = strrchr(lim, '.'); if (e && (!strcmp(e, ".png") || !strcmp(e, ".svg") || !strcmp(e, ".xpm"))) *e = 0;
    for (int t = 0; t < 6; t++) for (int d = 0; d < 2; d++) {
        snprintf(p, sizeof p, "%s/%s", b[d], tema[t]); if (access(p, X_OK)) continue;
        for (int k = 0; k < 7; k++) for (int a = 0; a < 5; a++) for (int x = 0; x < 2; x++) { snprintf(p, sizeof p, "%s/%s/%s/%s/%s.%s", b[d], tema[t], tam[k], cl[a], lim, ext[x]); if (!access(p, R_OK) && (r = lee_pic(p, lado)).px) return r; }
    }
    for (int x = 0; x < 3; x++) { snprintf(p, sizeof p, "/usr/share/pixmaps/%s.%s", lim, ext[x]); if (!access(p, R_OK) && (r = lee_pic(p, lado)).px) return r; }
    return r;
}

static void encima(uint32_t *d, uint32_t s) { uint32_t a = 255 - (s >> 24), rb = (*d & 0xff00ff) * a, ag = (*d >> 8 & 0xff00ff) * a; rb = (rb + 0x800080 + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff; ag = (ag + 0x800080 + (ag >> 8 & 0xff00ff)) & 0xff00ff00; *d = s + (rb | ag); }

/* dibuja p sobre un fondo liso (o degradado de c1 a c2 entre y0 e y0+h0) */
static void pon_pic2(Drawable d, const Pic *p, int x, int y, unsigned long c1, unsigned long c2, int y0, int h0)
{
    if (!p || !p->px) return;
    uint32_t *b = malloc((size_t)p->w * (size_t)p->h * 4);
    for (int j = 0; j < p->h; j++) { double t = h0 > 1 ? (double)(y + j - y0) / (h0 - 1) : 0; uint32_t f = (uint32_t)(0xff000000u | hacia(c1, c2, t < 0 ? 0 : t > 1 ? 1 : t)); for (int i = 0; i < p->w; i++) { uint32_t v = f; encima(&v, p->px[j * p->w + i]); b[j * p->w + i] = v; } }
    XImage *im = XCreateImage(dpy, vis, (unsigned)prof, ZPixmap, 0, (char *)b, (unsigned)p->w, (unsigned)p->h, 32, 0);
    if (im) { im->byte_order = LSBFirst; XPutImage(dpy, d, gc, im, 0, 0, x, y, (unsigned)p->w, (unsigned)p->h); XDestroyImage(im); } else free(b);
}
static void pon_pic(Drawable d, const Pic *p, int x, int y, unsigned long fondo) { pon_pic2(d, p, x, y, fondo, fondo, 0, 0); }

/* ---- un renglon donde se escribe */
typedef struct { char s[1024]; int c, m; } Linea;       /* c = cursor, m = marca (lo elegido va de m a c) */
static void lin_pon(Linea *l, const char *s) { snprintf(l->s, sizeof l->s, "%s", s); l->c = (int)strlen(l->s); l->m = 0; }
static void lin_quita(Linea *l) { int a = l->m < l->c ? l->m : l->c, b = l->m < l->c ? l->c : l->m; memmove(l->s + a, l->s + b, strlen(l->s + b) + 1); l->c = l->m = a; }
static void lin_mete(Linea *l, const char *t, int n) { lin_quita(l); int k = (int)strlen(l->s); if (k + n >= (int)sizeof l->s) return; memmove(l->s + l->c + n, l->s + l->c, (size_t)(k - l->c + 1)); memcpy(l->s + l->c, t, (size_t)n); l->c += n; l->m = l->c; }
static int lin_ant(Linea *l, int i) { if (i > 0) do i--; while (i > 0 && ((unsigned char)l->s[i] & 0xC0) == 0x80); return i; }
static int lin_sig(Linea *l, int i) { if (l->s[i]) do i++; while (((unsigned char)l->s[i] & 0xC0) == 0x80); return i; }

static int lin_tecla(Linea *l, KeySym k, const char *b, int n, unsigned est)            /* 1 = cambio algo */
{
    int s = !!(est & ShiftMask), c = !!(est & ControlMask), v = l->c;
    if (c && (k == XK_a || k == XK_A)) { l->m = 0; l->c = (int)strlen(l->s); return 1; }
    if (k == XK_Left) v = !s && l->m != l->c ? (l->m < l->c ? l->m : l->c) : lin_ant(l, l->c);
    else if (k == XK_Right) v = !s && l->m != l->c ? (l->m > l->c ? l->m : l->c) : lin_sig(l, l->c);
    else if (k == XK_Home) v = 0;
    else if (k == XK_End) v = (int)strlen(l->s);
    else if (k == XK_BackSpace) { if (l->m == l->c) l->m = lin_ant(l, l->c); lin_quita(l); return 1; }
    else if (k == XK_Delete) { if (l->m == l->c) l->m = lin_sig(l, l->c); lin_quita(l); return 1; }
    else { if (n > 0 && (unsigned char)b[0] >= 32 && b[0] != 127 && !c) { lin_mete(l, b, n); return 1; } return 0; }
    l->c = v; if (!s) l->m = v;
    return 1;
}

static void lin_pinta(Drawable d, Linea *l, int x, int y, int w, int h, int activa, const char *pista)
{
    rellena(d, activa ? U.act2 : U.gris, x, y, w, h); rellena(d, 0xffffff, x + 1, y + 1, w - 2, h - 2);
    if (!l->s[0] && pista) { texto(d, fu, U.gris, x + 7, y, w - 12, h, pista, 0); }
    int cx = ancho_t(fu, l->s, l->c), mx = ancho_t(fu, l->s, l->m), corr = cx > w - 16 ? cx - (w - 16) : 0; XRectangle r = { (short)(x + 2), (short)y, (unsigned short)(w - 4), (unsigned short)h };
    if (activa && l->m != l->c) { int a = (mx < cx ? mx : cx) - corr, b = (mx < cx ? cx : mx) - corr; if (a < 0) a = 0; rellena(d, hacia(U.act2, 0xffffff, .6), x + 7 + a, y + 3, b - a, h - 6); }
    XftColor k; xcol(0x141a17, &k); XftDraw *xd = XftDrawCreate(dpy, d, vis, cmap); XftDrawSetClipRectangles(xd, 0, 0, &r, 1);
    letras(xd, &k, fu, x + 7 - corr, y + (h + fu->ascent - fu->descent) / 2, l->s, (int)strlen(l->s)); XftDrawDestroy(xd);
    if (activa) rellena(d, 0x141a17, x + 7 + cx - corr, y + 4, 1, h - 8);
}

/* ---- botones y dialogos */
static void boton_p(Drawable d, int x, int y, int w, int h, const char *s, int que)     /* que: 0 normal, 1 principal, 2 rojo */
{
    rellena(d, que == 2 ? 0x8a1a14 : que ? U.borde : U.gris, x, y, w, h);
    if (que) degradado(d, que == 2 ? 0xe85048 : U.act1, que == 2 ? 0xb8241e : U.act2, x + 1, y + 1, w - 2, h - 2); else degradado(d, 0xffffff, U.papel, x + 1, y + 1, w - 2, h - 2);
    texto(d, fu, que == 2 ? 0xffffff : que ? U.acttxt : U.txt, x, y, w, h, s, 1);
}

static void titula(Window w, const char *s) { XChangeProperty(dpy, w, A_name, A_utf8, 8, PropModeReplace, (const unsigned char *)s, (int)strlen(s)); Xutf8SetWMProperties(dpy, w, s, s, NULL, 0, NULL, NULL, NULL); }
static int lee_tecla(XIC ic, XKeyEvent *e, char *b, int max, KeySym *k) { Status st; int n = ic ? Xutf8LookupString(ic, e, b, max - 1, k, &st) : XLookupString(e, b, max - 1, k, NULL); if (n < 0) n = 0; b[n] = 0; return n; }

/* pregunta algo y espera. ent = donde escribe el usuario (o NULL). Devuelve el numero de boton (0 = el principal, a la derecha) o -1 */
static int sin_padre; static void (*mientras)(XEvent *);                      /* lo que no es del dialogo */
static int dialogo(Window padre, const char *tit, const Pic *pic, const char *const *l, int n, Linea *ent, const char *const *bot, int nb, int rojo)
{
    int w = 300, h, bw[4], tx = pic && pic->px ? 88 : 18, res = -2, enc = -1, tot = 0;
    for (int i = 0; i < n; i++) { int t = ancho_t(i || n == 1 ? fu : fn, l[i], (int)strlen(l[i])) + tx + 22; if (t > w) w = t; }
    if (w > 620) w = 620;
    if (ent && w < 420) w = 420;
    for (int i = 0; i < nb; i++) { bw[i] = ancho_t(fu, bot[i], (int)strlen(bot[i])) + 34; if (bw[i] < 92) bw[i] = 92; tot += bw[i] + 10; }
    if (tot + 26 > w) w = tot + 26;
    h = 16 + n * 20 + (ent ? 42 : 0) + 56; if (tx > 20 && h < 150) h = 150;
    int sx = DisplayWidth(dpy, scr), sy = DisplayHeight(dpy, scr), x = (sx - w) / 2, y = (sy - h) / 2; Window q; if (sin_padre) padre = 0;
    if (padre) { Window r; int a, b; unsigned pw, ph, bo, de; if (XGetGeometry(dpy, padre, &r, &a, &b, &pw, &ph, &bo, &de)) { XTranslateCoordinates(dpy, padre, r, 0, 0, &a, &b, &q); x = a + ((int)pw - w) / 2; y = b + ((int)ph - h) / 3; } }
    else { Window r; int a, b; unsigned m; XQueryPointer(dpy, DefaultRootWindow(dpy), &r, &q, &x, &y, &a, &b, &m); x -= w / 2; y -= h / 2; }
    if (x + w > sx) x = sx - w;
    if (y + h > sy - 30) y = sy - 30 - h;
    if (x < 4) x = 4;
    if (y < 50) y = 50;
    XSetWindowAttributes sa = { .background_pixel = U.menu, .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask };
    Window v = XCreateWindow(dpy, DefaultRootWindow(dpy), x, y, (unsigned)w, (unsigned)h, 0, prof, InputOutput, vis, CWBackPixel | CWEventMask, &sa);
    XSizeHints *sz = XAllocSizeHints(); sz->flags = PMinSize | PMaxSize | USPosition; sz->min_width = sz->max_width = w; sz->min_height = sz->max_height = h; sz->x = x; sz->y = y;
    titula(v, tit); XSetWMNormalHints(dpy, v, sz); XFree(sz); if (padre) XSetTransientForHint(dpy, v, padre);
    XClassHint cl = { "cfilem", "CFileM" }; XSetClassHint(dpy, v, &cl); XSetWMProtocols(dpy, v, &A_del, 1);
    Atom t = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False), td = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False); XChangeProperty(dpy, v, t, XA_ATOM, 32, PropModeReplace, (unsigned char *)&td, 1);
    XIC ic = xim ? XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, v, XNFocusWindow, v, NULL) : NULL;
    XMapRaised(dpy, v); Pixmap pm = XCreatePixmap(dpy, v, (unsigned)w, (unsigned)h, (unsigned)prof);
    while (res == -2) {
        rellena(pm, U.menu, 0, 0, w, h); rellena(pm, U.papel, 0, h - 50, w, 50); rellena(pm, U.gris, 0, h - 51, w, 1);
        if (tx > 20) pon_pic(pm, pic, 16 + (64 - pic->w) / 2, 18, U.menu);
        for (int i = 0; i < n; i++) texto(pm, i || n == 1 ? fu : fn, U.txt, tx, 14 + i * 20, w - tx - 16, 20, l[i], 0);
        if (ent) lin_pinta(pm, ent, tx, 22 + n * 20, w - tx - 18, 28, 1, NULL);
        for (int i = 0, bx = w - 14; i < nb; i++) { bx -= bw[i]; boton_p(pm, bx, h - 40, bw[i], 30, bot[i], !i ? rojo ? 2 : 1 : 0); if (enc == i) { XSetForeground(dpy, gc, U.borde); XDrawRectangle(dpy, pm, gc, bx - 2, h - 42, (unsigned)bw[i] + 3, 33); } bx -= 10; }
        XCopyArea(dpy, pm, v, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0);
        XEvent e; XNextEvent(dpy, &e);
        if (XFilterEvent(&e, None)) continue;
        if (e.type == MappingNotify) { XRefreshKeyboardMapping(&e.xmapping); continue; }
        if (e.xany.window != v) { if (mientras && e.type != KeyPress && e.type != ButtonPress && e.type != ButtonRelease && e.type != MotionNotify) mientras(&e); continue; }
        if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == A_del) res = -1;
        if (e.type == FocusIn && ic) XSetICFocus(ic);
        if (e.type == KeyPress) { char b[64]; KeySym k = 0; int c = lee_tecla(ic, &e.xkey, b, sizeof b, &k); if (k == XK_Escape) res = -1; else if (k == XK_Return || k == XK_KP_Enter) res = enc > 0 ? enc : 0; else if (ent) lin_tecla(ent, k, b, c, e.xkey.state); else if (k == XK_Tab || k == XK_Left || k == XK_Right) enc = (enc + (k == XK_Right ? nb - 1 : 1)) % nb; }
        if (e.type == MotionNotify || e.type == ButtonRelease) { int mx = e.type == MotionNotify ? e.xmotion.x : e.xbutton.x, my = e.type == MotionNotify ? e.xmotion.y : e.xbutton.y; enc = -1; for (int i = 0, bx = w - 14; i < nb; i++) { bx -= bw[i]; if (mx >= bx && mx < bx + bw[i] && my >= h - 40 && my < h - 10) { enc = i; if (e.type == ButtonRelease && e.xbutton.button == Button1) res = i; } bx -= 10; } }
        if (e.type == ButtonPress && ent && e.xbutton.y > 20 + n * 20 && e.xbutton.y < 52 + n * 20) { int i = 0; while (ent->s[i] && tx + 7 + ancho_t(fu, ent->s, i) < e.xbutton.x - 3) i = lin_sig(ent, i); ent->c = ent->m = i; }
    }
    if (ic) XDestroyIC(ic);
    XFreePixmap(dpy, pm); XDestroyWindow(dpy, v); XSync(dpy, False);
    return res;
}
static void avisa(Window p, const char *tit, const char *a, const char *b) { const char *l[2] = { a, b }, *bo[] = { "Aceptar" }; dialogo(p, tit, NULL, l, b ? 2 : 1, NULL, bo, 1, 0); }

static void abre_letras(void)
{
    fu = XftFontOpenName(dpy, scr, "DejaVu Sans:pixelsize=12:rgba=none"); fn = XftFontOpenName(dpy, scr, "DejaVu Sans:bold:pixelsize=12:rgba=none");
    if (!fu) fu = XftFontOpenName(dpy, scr, "sans");
    if (!fn) fn = fu;
    A_del = XInternAtom(dpy, "WM_DELETE_WINDOW", False); A_prot = XInternAtom(dpy, "WM_PROTOCOLS", False); A_utf8 = XInternAtom(dpy, "UTF8_STRING", False); A_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    XSetLocaleModifiers(""); xim = XOpenIM(dpy, NULL, NULL, NULL);
}
#endif
