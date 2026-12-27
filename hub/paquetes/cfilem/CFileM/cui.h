/* SPDX-License-Identifier: GPL-2.0-or-later
 * cui.h - lo que comparten CTerminal y CFileM: colores del tema de CWM, degradados y texto con Xft */
#ifndef CUI_H
#define CUI_H
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Display *dpy; static int scr; static Window win; static Visual *vis; static Colormap cmap; static GC gc; static int prof;
/* los colores salen del tema de CWM que este puesto; sin CWM: verde en CarlOS, naranja en CarlOS 32 */
static struct { unsigned long act1, act2, borde, acttxt, menu, txt, gris, papel; } U;

static unsigned long hacia(unsigned long a, unsigned long b, double t)
{
    unsigned long o = 0;
    for (int s = 16; s >= 0; s -= 8) { double x = (double)(a >> s & 255), y = (double)(b >> s & 255); o |= (unsigned long)(x + (y - x) * t + .5) << s; }
    return o;
}

static int lee_tema_en(const char *d)
{
    char p[720], l[200]; unsigned long act = 0; int hay = 0;
    snprintf(p, sizeof p, "%.600s/tema.conf", d);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    while (fgets(l, sizeof l, f)) {
        char *v = strchr(l, '='); if (!v) continue;
        *v++ = 0; unsigned long c = strtoul(v, NULL, 16);
        if (!strcmp(l, "act_bg")) act = c, hay = 1;
        if (!strcmp(l, "act_text")) U.acttxt = c;
        if (!strcmp(l, "act_border")) U.borde = c;
        if (!strcmp(l, "menu_bg")) U.menu = c;
        if (!strcmp(l, "menu_text")) U.txt = c;
        if (!strcmp(l, "dock_borde")) U.gris = c;
        if (!strcmp(l, "dock_bg")) U.papel = c;
    }
    fclose(f);
    if (hay) { U.act2 = act; U.act1 = hacia(act, 0xffffff, .3); }
    return hay;
}

static void lee_tema(void)
{
    int n32 = sizeof(void *) == 4;
    U.act2 = n32 ? 0xce5c06 : 0x228048; U.act1 = hacia(U.act2, 0xffffff, .3); U.borde = n32 ? 0x7e3400 : 0x14542e; U.acttxt = 0xffffff;
    U.menu = 0xf6faf6; U.txt = 0x1c2a22; U.gris = 0x96aca0; U.papel = 0xdee9e2;
    const char *e = getenv("CWM_TEMA"), *h = getenv("HOME"), *nv = getenv("CWM_NAVIDAD"); char d[3][500], p[600]; int n = 0;
    time_t t = time(NULL); struct tm *m = localtime(&t);
    int nav = nv ? *nv == '1' : (m->tm_mon == 10 && m->tm_mday >= 24) || m->tm_mon == 11 || (m->tm_mon == 0 && m->tm_mday <= 2);
    if (e) snprintf(d[n++], 500, "%.480s", e);
    if (h) snprintf(d[n++], 500, "%.450s/.config/cwm/tema", h);
    snprintf(d[n++], 500, "/usr/share/cwm/tema");
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%.490s-navidad", d[i]);
        if ((nav && lee_tema_en(p)) || lee_tema_en(d[i])) return;
    }
}

static void rellena(Drawable d, unsigned long c, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    XSetForeground(dpy, gc, c); XFillRectangle(dpy, d, gc, x, y, (unsigned)w, (unsigned)h);
}

static void degradado(Drawable d, unsigned long a, unsigned long b, int x, int y, int w, int h)
{
    for (int i = 0; i < h; i++) rellena(d, hacia(a, b, h > 1 ? (double)i / (h - 1) : 0), x, y + i, w, 1);
}

#include "letras.h"
static int ancho_t(XftFont *f, const char *s, int n) { return letras(NULL, NULL, f, 0, 0, s, n); }

static void xcol(unsigned long c, XftColor *o)
{
    XRenderColor r = { (unsigned short)((c >> 16 & 255) * 257), (unsigned short)((c >> 8 & 255) * 257), (unsigned short)((c & 255) * 257), 0xffff };
    XftColorAllocValue(dpy, vis, cmap, &r, o);
}

/* ali: 0 izquierda, 1 centro, 2 derecha. Si no cabe, lo corta con "..." */
static int texto(Drawable d, XftFont *f, unsigned long c, int x, int y, int w, int h, const char *s, int ali)
{
    char t[600]; int n = snprintf(t, sizeof t - 4, "%s", s);
    if (n > (int)sizeof t - 5) { n = (int)sizeof t - 5; while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--; t[n] = 0; }
    int tw = ancho_t(f, t, n);
    if (w > 0 && tw > w) {
        do { do n--; while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80); if (n <= 0) return 0; strcpy(t + n, "…"); } while (ancho_t(f, t, n + 3) > w);
        n += 3; tw = ancho_t(f, t, n);
    }
    if (ali == 1) x += (w - tw) / 2;
    if (ali == 2) x += w - tw;
    XftColor k; xcol(c, &k);
    XftDraw *xd = XftDrawCreate(dpy, d, vis, cmap);
    letras(xd, &k, f, x, y + (h + f->ascent - f->descent) / 2, t, n);
    XftDrawDestroy(xd);
    return tw;
}

/* ---- menu emergente: devuelve la opcion o -1. NULL = raya; una opcion que empieza con \1 sale en gris y no se puede elegir */
static void (*cui_expose)(XEvent *);
static int (*menu_otro)(int, int, int);           /* para barras de menus: (xraiz, yraiz, flecha) -> 0 o el numero del menu al que hay que brincar; menu() regresa -100 - numero */
static int menu(XftFont *f, int x, int y, const char *const *it, int n)
{
    int w = 80, h = 4, mh = 24, iy[41];
    for (int i = 0; i < n && i < 40; i++) {
        if (it[i]) { char b[200]; snprintf(b, sizeof b, "%s", it[i] + (*it[i] == 1)); char *a = strchr(b, '\t'); if (a) *a = ' '; int t = ancho_t(f, b, (int)strlen(b)) + (a ? 24 : 0); if (t > w) w = t; }
        iy[i] = h; h += it[i] ? mh : 9;
    }
    iy[n] = h; h += 4; w += 32;
    int sw = DisplayWidth(dpy, scr), sh = DisplayHeight(dpy, scr);
    if (x + w + 2 > sw) x = sw - w - 2;
    if (y + h + 2 > sh) y = y - h - 2 > 0 ? y - h - 2 : sh - h - 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = U.menu, .border_pixel = U.borde, .event_mask = ExposureMask };
    Window m = XCreateWindow(dpy, DefaultRootWindow(dpy), x, y, (unsigned)w, (unsigned)h, 1, prof, InputOutput, vis, CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask, &sa);
    XMapRaised(dpy, m);
    if (XGrabPointer(dpy, m, False, ButtonReleaseMask | PointerMotionMask | ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) != GrabSuccess) { XDestroyWindow(dpy, m); return -1; }
    XGrabKeyboard(dpy, m, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    int sel = -1, last = -2, res = -2, primero = 1;
    while (res == -2) {
        if (sel != last) {
            last = sel;
            Pixmap pm = XCreatePixmap(dpy, m, (unsigned)w, (unsigned)h, (unsigned)prof);
            rellena(pm, U.menu, 0, 0, w, h);
            for (int i = 0; i < n; i++) {
                if (!it[i]) { rellena(pm, U.gris, 8, iy[i] + 4, w - 16, 1); continue; }
                int gris = *it[i] == 1; char b[200]; snprintf(b, sizeof b, "%s", it[i] + gris); char *a = strchr(b, '\t'); if (a) *a++ = 0;
                if (i == sel) degradado(pm, U.act1, U.act2, 2, iy[i], w - 4, mh);
                texto(pm, f, i == sel ? U.acttxt : gris ? U.gris : U.txt, 14, iy[i], 0, mh, b, 0);
                if (a) texto(pm, f, i == sel ? U.acttxt : U.gris, 14, iy[i], w - 28, mh, a, 2);
            }
            XCopyArea(dpy, pm, m, gc, 0, 0, (unsigned)w, (unsigned)h, 0, 0); XFreePixmap(dpy, pm);
        }
        XEvent e;
        XMaskEvent(dpy, ButtonReleaseMask | PointerMotionMask | ButtonPressMask | ExposureMask | KeyPressMask, &e);
        if (e.type == Expose) { if (e.xexpose.window == m) last = -2; else if (cui_expose) cui_expose(&e); continue; }
        if (e.type == KeyPress) {
            KeySym k = XLookupKeysym(&e.xkey, 0); int d = k == XK_Down ? 1 : k == XK_Up ? -1 : 0;
            if (menu_otro && (k == XK_Left || k == XK_Right)) { int o = menu_otro(0, 0, k == XK_Left ? -1 : 1); if (o) res = -100 - o; continue; }
            if (k == XK_Escape) res = -1;
            else if (k == XK_Return && sel >= 0) res = sel;
            for (int v = 0; d && v < n; v++) { sel = sel < 0 && d < 0 ? n - 1 : (sel + d + n) % n; if (it[sel] && *it[sel] != 1) break; }
            continue;
        }
        int ex = e.type == MotionNotify ? e.xmotion.x : e.xbutton.x, ey = e.type == MotionNotify ? e.xmotion.y : e.xbutton.y;
        if (menu_otro && (ex < 0 || ey < 0 || ex >= w || ey >= h)) { int o = menu_otro(ex + x + 1, ey + y + 1, 0); if (o) { res = -100 - o; break; } }
        sel = -1;
        if (ex >= 0 && ex < w) for (int i = 0; i < n; i++) if (it[i] && *it[i] != 1 && ey >= iy[i] && ey < iy[i + 1]) sel = i;
        if (e.type == ButtonRelease) { if (sel < 0 && primero) { primero = 0; continue; } if (sel >= 0) res = sel; else if (ex < 0 || ey < 0 || ex >= w || ey >= h) res = -1; }
        if (e.type == ButtonPress && (ex < 0 || ey < 0 || ex >= w || ey >= h)) res = -1;
    }
    XUngrabKeyboard(dpy, CurrentTime); XUngrabPointer(dpy, CurrentTime);
    XDestroyWindow(dpy, m); XSync(dpy, False);
    return res;
}

static void abre_x(void)
{
    if (!(dpy = XOpenDisplay(NULL))) { fprintf(stderr, "no puedo abrir el display\n"); exit(1); }
    scr = DefaultScreen(dpy); vis = DefaultVisual(dpy, scr); cmap = DefaultColormap(dpy, scr); prof = DefaultDepth(dpy, scr);
    gc = XCreateGC(dpy, DefaultRootWindow(dpy), 0, NULL); XSetGraphicsExposures(dpy, gc, False);
    lee_tema();
}
#endif
