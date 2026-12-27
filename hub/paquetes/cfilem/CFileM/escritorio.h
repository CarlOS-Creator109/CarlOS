/* SPDX-License-Identifier: GPL-2.0-or-later
 * escritorio.h - los archivos de Escritorio (o Desktop) como iconos sobre el fondo animado.
 *
 * Cada icono es una ventana InputOnly (invisible, solo recibe el mouse) pegada hasta abajo. Su dibujo va en la propiedad
 * _CWM_ICONO de esa ventana: ancho y alto (uint32) y los pixeles ARGB ya multiplicados. cwm-fondo la lee y lo pinta
 * encima de las olas en cada cuadro, por eso se ven con bordes suaves y sin cuadro alrededor. Mover la ventana mueve el icono. */
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#define CW 104
#define CH 100
static char dirs[3][600]; static int ndirs; static struct { int x, y, w, h; } zona; static Atom A_icono, A_area; static int jala_x, jala_y;
static Window vav;                                      /* ventanita de avance */

static void donde_escritorio(void)                      /* Escritorio y Desktop pueden existir los dos: se ven juntos */
{
    static const char *const N[] = { "Escritorio", "Desktop" }; struct stat s, t; char p[600]; ndirs = 0; snprintf(dirs[ndirs++], 600, "%s", dir_escritorio());
    for (int i = 0; i < 2; i++) { int ya = 0; snprintf(p, sizeof p, "%.500s/%s", hogar, N[i]); if (stat(p, &s) || !S_ISDIR(s.st_mode)) continue; for (int k = 0; k < ndirs; k++) ya |= !stat(dirs[k], &t) && t.st_ino == s.st_ino && t.st_dev == s.st_dev; if (!ya) snprintf(dirs[ndirs++], 600, "%s", p); }
}

static void lee_zona(void)                              /* la pantalla principal, sin la barra ni los docks fijos */
{
    int n = 0, q = 0; const char *e = getenv("CWM_MONITORES"); zona.x = zona.y = 0; zona.w = DisplayWidth(dpy, scr); zona.h = DisplayHeight(dpy, scr);
    if (!e || sscanf(e, "%dx%d+%d+%d%n", &zona.w, &zona.h, &zona.x, &zona.y, &q) != 4) { XRRMonitorInfo *m = XRRGetMonitors(dpy, DefaultRootWindow(dpy), True, &n); for (int i = n - 1; m && i >= 0; i--) if (!i || m[i].primary) { zona.x = m[i].x; zona.y = m[i].y; zona.w = m[i].width; zona.h = m[i].height; if (m[i].primary) break; } if (m) XRRFreeMonitors(m); }
    Atom t; int f; unsigned long k = 0, b; unsigned char *d = NULL; int arriba = 26;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), A_area, 0, 4, False, XA_CARDINAL, &t, &f, &k, &b, &d) == Success && d) { if (k == 4) { long *a = (long *)d; int x0 = (int)a[0], y0 = (int)a[1], x1 = x0 + (int)a[2], y1 = y0 + (int)a[3]; arriba = 0; if (x0 > zona.x && x0 < zona.x + 200) { zona.w -= x0 - zona.x; zona.x = x0; } if (y0 > zona.y && y0 < zona.y + 200) { zona.h -= y0 - zona.y; zona.y = y0; } if (x1 < zona.x + zona.w && x1 > zona.x + zona.w - 200) zona.w = x1 - zona.x; if (y1 < zona.y + zona.h && y1 > zona.y + zona.h - 200) zona.h = y1 - zona.y; } XFree(d); }
    zona.y += arriba + 8; zona.h -= arriba + 16; zona.x += 8; zona.w -= 16;
}

/* ---- el dibujo: icono, nombre en blanco con sombra, y el recuadro si esta elegido */
static void manda_dibujo(Arch *a)
{
    static uint32_t o[2 + CW * CH]; uint32_t *p = o + 2; char l1[300], l2[300]; int w1, w2, nl; memset(o, 0, sizeof o); o[0] = CW; o[1] = CH; parte(a->ver, CW - 10, l1, l2); nl = l2[0] ? 2 : 1;
    int blan = dd_de && dd_dir[0] && a->dir && !strcmp(dd_dir, a->ruta); uint32_t t = (uint32_t)U.act2; Pixmap pm = XCreatePixmap(dpy, win, CW, 32, (unsigned)prof);
    rellena(pm, 0, 0, 0, CW, 32); w1 = texto(pm, fu, 0xffffff, 5, 0, CW - 10, 15, l1, 1); w2 = nl > 1 ? texto(pm, fu, 0xffffff, 5, 15, CW - 10, 15, l2, 1) : 0; if (w2 > w1) w1 = w2;
    if (a->sel || blan) { int x0 = (CW - w1) / 2 - 5, x1 = CW - x0, al = 215; for (int y = 56; y < 57 + nl * 15 + 2; y++) for (int x = x0; x < x1; x++) if (x >= 0 && x < CW && !((x == x0 || x == x1 - 1) && (y == 56 || y == 58 + nl * 15))) p[y * CW + x] = (uint32_t)al << 24 | (t >> 16 & 255) * (unsigned)al / 255 << 16 | (t >> 8 & 255) * (unsigned)al / 255 << 8 | (t & 255) * (unsigned)al / 255; for (int y = 0; y < 54; y++) for (int x = (CW - 56) / 2; x < (CW + 56) / 2; x++) p[y * CW + x] = 70u << 24 | (t >> 16 & 255) * 70 / 255 << 16 | (t >> 8 & 255) * 70 / 255 << 8 | (t & 255) * 70 / 255; }
    const Pic *q = su_pic(a, 48), *b = a->enlace ? ico("enlace", 16) : a->noleo ? ico("candado", 16) : NULL;
    for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) encima(&p[(3 + 48 - q->h + y) * CW + (CW - q->w) / 2 + x], q->px[y * q->w + x]);
    if (b && b->px) for (int y = 0; y < b->h; y++) for (int x = 0; x < b->w; x++) encima(&p[(38 + y) * CW + (CW + 48) / 2 - 12 + x], b->px[y * b->w + x]);
    XImage *im = XGetImage(dpy, pm, 0, 0, CW, 32, AllPlanes, ZPixmap); XFreePixmap(dpy, pm);
    if (im) {
        static unsigned char m[34][CW + 4]; memset(m, 0, sizeof m); for (int y = 0; y < 32; y++) for (int x = 0; x < CW; x++) m[y + 1][x + 2] = (unsigned char)(XGetPixel(im, x, y) >> 8 & 255);
        XDestroyImage(im);
        if (!a->sel && !blan) for (int y = 0; y < 33; y++) for (int x = 0; x < CW; x++) { int s = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int yy = y + j, xx = x + 2 + i; if (yy < 0 || yy > 33) continue; int v = m[yy][xx] * (j + i >= 0 ? 3 : 2); s += v; } s = s * 100 / 900; if (s > 215) s = 215; if (y + 56 < CH) encima(&p[(y + 56) * CW + x], (uint32_t)s << 24); }
        for (int y = 0; y < 32; y++) for (int x = 0; x < CW; x++) { uint32_t v = m[y + 1][x + 2]; if (v) encima(&p[(y + 57) * CW + x], v << 24 | v << 16 | v << 8 | v); }
    }
    XChangeProperty(dpy, a->w, A_icono, A_icono, 8, PropModeReplace, (unsigned char *)o, sizeof o);
}

static int choca(int x, int y, const Arch *yo_) { for (int i = 0; i < nar; i++) if (&ar[i] != yo_ && ar[i].puesto && abs(ar[i].x - x) < CW - 10 && abs(ar[i].y - y) < CH - 10) return 1; return 0; }
static void acomoda(int todos)                          /* los que tienen lugar guardado, ahi; los demas, en el primer hueco */
{
    char p[900], l[700]; ruta_cf(p, "escritorio"); FILE *f = fopen(p, "r"); int x, y, z;
    if (todos) for (int i = 0; i < nar; i++) ar[i].puesto = 0;
    while (f && fgets(l, sizeof l, f)) { l[strcspn(l, "\n")] = 0; z = 0; if (sscanf(l, "%d %d %n", &x, &y, &z) < 2 || !z) continue; for (int i = 0; i < nar; i++) if (!ar[i].puesto && !strcmp(ar[i].nom, l + z) && x >= 0 && y >= 0 && x + CW <= DisplayWidth(dpy, scr) && y + CH <= DisplayHeight(dpy, scr) && !choca(x, y, &ar[i])) { ar[i].x = x; ar[i].y = y; ar[i].puesto = 1; } }
    if (f) fclose(f);
    for (int i = 0; i < nar; i++) if (!ar[i].puesto) {
        for (int c = 0; c < 200 && !ar[i].puesto; c++) for (int r = 0; r < zona.h / CH && !ar[i].puesto; r++) { x = zona.x + c * CW; y = zona.y + r * CH; if (x + CW > zona.x + zona.w) { c = 200; break; } if (!choca(x, y, &ar[i])) { ar[i].x = x; ar[i].y = y; ar[i].puesto = 1; } }
        if (!ar[i].puesto) { ar[i].x = zona.x + rand() % (zona.w - CW + 1); ar[i].y = zona.y + rand() % (zona.h > CH ? zona.h - CH : 1); ar[i].puesto = 1; }
    }
    for (int i = 0; i < nar; i++) XMoveWindow(dpy, ar[i].w, ar[i].x, ar[i].y);
}
static void guarda_lugares(void) { char p[900], d[900], t[920]; ruta_cf(p, "escritorio"); snprintf(d, sizeof d, "%s", p); padre_de(d); haz_dirs(d, 0755); snprintf(t, sizeof t, "%s.nuevo", p); FILE *f = fopen(t, "w"); if (!f) return; for (int i = 0; i < nar; i++) if (!strchr(ar[i].nom, '\n')) fprintf(f, "%d %d %s\n", ar[i].x, ar[i].y, ar[i].nom); if (!fclose(f)) rename(t, p); }

static void lee_escritorio(void)
{
    Arch *v = ar; int nv = nar; ar = NULL; nar = 0; donde_escritorio();
    for (int i = 0; i < ndirs; i++) { lee_dir(dirs[i], NULL); inotify_add_watch(inot, dirs[i], IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_ONLYDIR); }
    if (nar) qsort(ar, (size_t)nar, sizeof(Arch), cmp);
    for (int i = 0; i < nar; i++) {
        Arch *a = &ar[i]; for (int k = 0; k < nv; k++) if (v[k].w && !strcmp(v[k].ruta, a->ruta)) { a->w = v[k].w; v[k].w = 0; a->x = v[k].x; a->y = v[k].y; a->puesto = v[k].puesto; a->sel = v[k].sel; if (v[k].mini && v[k].fecha == a->fecha && v[k].tam == a->tam) { a->p = v[k].p; a->mini = 1; v[k].p.px = NULL; } break; }
        if (!a->w) { XSetWindowAttributes sa = { .override_redirect = True, .event_mask = ButtonPressMask | ButtonReleaseMask | PointerMotionMask | KeyPressMask | FocusChangeMask }; a->w = XCreateWindow(dpy, DefaultRootWindow(dpy), -CW, -CH, CW, CH, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect | CWEventMask, &sa); acepta_xdnd(a->w); XChangeProperty(dpy, a->w, X[X_PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&win, 1); }
    }
    for (int i = 0; i < nv; i++) { if (v[i].w) XDestroyWindow(dpy, v[i].w); suelta_a(&v[i]); }
    free(v); acomoda(0); repinta = 1;
    for (int i = 0; i < nar; i++) { XWindowAttributes a; if (XGetWindowAttributes(dpy, ar[i].w, &a) && a.map_state == IsUnmapped) { manda_dibujo(&ar[i]); XLowerWindow(dpy, ar[i].w); XMapWindow(dpy, ar[i].w); } }
}

static int de_w(Window w) { for (int i = 0; i < nar; i++) if (ar[i].w == w) return i; return -1; }
static const char *blanco_e(int x, int y)
{
    for (int i = 0; i < nar; i++) if (ar[i].dir && !(mio && ar[i].sel) && x >= ar[i].x + 10 && x < ar[i].x + CW - 10 && y >= ar[i].y && y < ar[i].y + CH - 10) return ar[i].ruta;
    return mio ? NULL : dirs[0];
}

static void a_cuadricula(Arch *a)                       /* al hueco libre mas cercano, para que no se encimen */
{
    int c = zona.w / CW, f = zona.h / CH, mx = a->x, my = a->y; long md = LONG_MAX;
    if (a->x + CW / 2 < zona.x || a->x + CW / 2 > zona.x + zona.w || a->y + CH / 2 < zona.y || a->y + CH / 2 > zona.y + zona.h) return;          /* en otra pantalla: donde lo dejo */
    for (int i = 0; i < c; i++) for (int j = 0; j < f; j++) { int x = zona.x + i * CW, y = zona.y + j * CH; long d = (long)(x - a->x) * (x - a->x) + (long)(y - a->y) * (y - a->y); if (d < md && !choca(x, y, a)) { md = d; mx = x; my = y; } }
    a->x = mx; a->y = my;
}

static void sigue_e(int x, int y) { for (int i = 0; i < nar; i++) if (ar[i].sel) XMoveWindow(dpy, ar[i].w, ar[i].x + x - jala_x, ar[i].y + y - jala_y); }
static void toca(int si) { for (int i = 0; i < nar; i++) if (ar[i].sel) { if (si) XShapeCombineMask(dpy, ar[i].w, ShapeInput, 0, 0, None, ShapeSet); else XShapeCombineRectangles(dpy, ar[i].w, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted); } }      /* mientras se arrastra, el mouse pasa a traves */

static void jala_iconos(int xr, int yr)
{
    int n, r, x, y, a, b; unsigned m; Window q, z; char **v = elegidos(&n); jala_x = xr; jala_y = yr; toca(0); XSync(dpy, False); r = arrastra(v, n, sigue_e); toca(1); suelta_v(v, n);
    if (r == 2) {
        XQueryPointer(dpy, DefaultRootWindow(dpy), &q, &z, &x, &y, &a, &b, &m); int W_ = DisplayWidth(dpy, scr) - CW, H_ = DisplayHeight(dpy, scr) - CH;
        for (int i = 0; i < nar; i++) if (ar[i].sel) { int nx = ar[i].x + x - jala_x, ny = ar[i].y + y - jala_y; ar[i].x = nx < 0 ? 0 : nx > W_ ? W_ : nx; ar[i].y = ny < 0 ? 0 : ny > H_ ? H_ : ny; }
    }
    if (r == 2) { for (int i = 0; i < nar; i++) if (ar[i].sel) ar[i].puesto = 0; for (int i = 0; i < nar; i++) if (ar[i].sel) { a_cuadricula(&ar[i]); ar[i].puesto = 1; } }
    for (int i = 0; i < nar; i++) if (ar[i].sel) XMoveWindow(dpy, ar[i].w, ar[i].x, ar[i].y);
    if (r == 2) guarda_lugares();
}

static void evento_e(XEvent *e)
{
    static Time ult; static Window uw; static int px_, py; static unsigned pe; Window r = DefaultRootWindow(dpy); int i;
    if (e->type == SelectionClear) { if (e->xselectionclear.selection != A_clip && e->xselectionclear.selection != X[X_SEL]) saliendo = 1; else if (e->xselectionclear.selection == A_clip) { free(corte.s); corte.s = NULL; } return; }
    if (vav && e->xany.window == vav) { if (e->type == ButtonPress && e->xbutton.x > 250 && e->xbutton.y > 40) cancela(0); if (e->type == ClientMessage) cancela(0); return; }
    if (e->xany.window == r) { if (e->type == ConfigureNotify || (e->type == PropertyNotify && e->xproperty.atom == A_area)) { int a = zona.x, b = zona.y, c = zona.w, d = zona.h; lee_zona(); if (a != zona.x || b != zona.y || c != zona.w || d != zona.h) acomoda(1); } return; }
    if ((i = de_w(e->xany.window)) < 0) return;
    switch (e->type) {
    case ButtonPress:
        XSetInputFocus(dpy, ar[i].w, RevertToPointerRoot, e->xbutton.time);
        if (e->xbutton.button == Button3) { if (!ar[i].sel) elige_i(i, 0); for (int k = 0; k < nar; k++) manda_dibujo(&ar[k]); XFlush(dpy); menu_arch(i, e->xbutton.x_root, e->xbutton.y_root); return; }
        if (e->xbutton.button != Button1) return;
        if (e->xbutton.time - ult < 400 && uw == ar[i].w) { uw = 0; aprieta = -1; elige_i(i, 0); haz(M_ABRE, 0, 0); return; }
        ult = e->xbutton.time; uw = ar[i].w; aprieta = i; px_ = e->xbutton.x_root; py = e->xbutton.y_root; pe = e->xbutton.state; if (!ar[i].sel || pe & ControlMask) elige_i(i, pe & ControlMask); break;
    case MotionNotify: if (aprieta >= 0 && e->xmotion.state & Button1Mask && abs(e->xmotion.x_root - px_) + abs(e->xmotion.y_root - py) > 8) { aprieta = -1; uw = 0; if (cuantos()) { for (int k = 0; k < nar; k++) manda_dibujo(&ar[k]); jala_iconos(px_, py); } } break;
    case ButtonRelease: if (aprieta >= 0 && e->xbutton.button == Button1) { if (!(pe & ControlMask) && aprieta < nar && cuantos() > 1) elige_i(aprieta, 0); aprieta = -1; } break;
    case KeyPress: {
        KeySym k = XLookupKeysym(&e->xkey, 0); int c = !!(e->xkey.state & ControlMask); if (k == XK_Delete || k == XK_KP_Delete) borra_sel(!!(e->xkey.state & ShiftMask)); else if (k == XK_F2) renombra(); else if (k == XK_Return) haz(M_ABRE, 0, 0); else if (c && k == XK_i) propiedades(); else if (c && k == XK_c) haz(M_COPIA, 0, 0); else if (c && k == XK_x) haz(M_CORTA, 0, 0); else if (c && k == XK_v) haz(M_PEGA, 0, 0); else if (c && k == XK_a) elige_todo(1); else if (k == XK_Escape) elige_todo(0);
        if (k == XK_Up || k == XK_Down || k == XK_Left || k == XK_Right) { int m = -1; long md = LONG_MAX; for (int j = 0; j < nar; j++) { long dx = ar[j].x - ar[i].x, dy = ar[j].y - ar[i].y, a = k == XK_Up ? -dy : k == XK_Down ? dy : k == XK_Left ? -dx : dx, b = labs(k == XK_Up || k == XK_Down ? dx : dy); if (j != i && a > 10 && a + b * 3 < md) { md = a + b * 3; m = j; } } if (m >= 0) { elige_i(m, 0); XSetInputFocus(dpy, ar[m].w, RevertToPointerRoot, CurrentTime); } } break; }
    case FocusOut: if (e->xfocus.mode == NotifyNormal) { Window f; int z; XGetInputFocus(dpy, &f, &z); if (de_w(f) < 0) elige_todo(0); } break;          /* clic en otra parte: ya no hay nada elegido */
    }
}

static void pinta_avance(void)                          /* si un trabajo tarda, una ventanita con su barra */
{
    int hay = nob && ms() - ob[0].ini > 700; if (!hay) { if (vav) { XDestroyWindow(dpy, vav); vav = 0; } return; }
    if (!vav) { XSetWindowAttributes sa = { .background_pixel = U.menu, .event_mask = ExposureMask | ButtonPressMask }; int x = (DisplayWidth(dpy, scr) - 360) / 2; vav = XCreateWindow(dpy, DefaultRootWindow(dpy), x, 90, 360, 84, 0, prof, InputOutput, vis, CWBackPixel | CWEventMask, &sa); titula(vav, "CFileM"); XClassHint cl = { "cfilem", "CFileM" }; XSetClassHint(dpy, vav, &cl); XSizeHints *s = XAllocSizeHints(); s->flags = PMinSize | PMaxSize | USPosition; s->min_width = s->max_width = 360; s->min_height = s->max_height = 84; s->x = x; s->y = 90; XSetWMNormalHints(dpy, vav, s); XFree(s); XSetWMProtocols(dpy, vav, &A_del, 1); XMapWindow(dpy, vav); }
    char s[300]; dice_obra(&ob[0], s, sizeof s); double p = ob[0].t > 0 ? (double)ob[0].h / (double)ob[0].t : 0; if (p > 1) p = 1; Pixmap pm = XCreatePixmap(dpy, vav, 360, 84, (unsigned)prof);
    rellena(pm, U.menu, 0, 0, 360, 84); texto(pm, fu, U.txt, 14, 12, 332, 20, s, 0); rellena(pm, U.gris, 14, 48, 226, 14); rellena(pm, 0xffffff, 15, 49, 224, 12); if (ob[0].que < 4) degradado(pm, U.act1, U.act2, 15, 49, (int)(224 * p), 12); boton_p(pm, 254, 42, 92, 28, "Cancelar", 0); XCopyArea(dpy, pm, vav, gc, 0, 0, 360, 84, 0, 0); XFreePixmap(dpy, pm);
}

static int xerr(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }     /* una ventana que se cerro mientras la mirabamos */
static void base_e(void)
{
    escritorio = sin_padre = 1; XSetErrorHandler(xerr); XSetWindowAttributes sa = { .override_redirect = True, .event_mask = PropertyChangeMask }; win = XCreateWindow(dpy, DefaultRootWindow(dpy), -20, -20, 4, 4, 0, prof, InputOutput, vis, CWOverrideRedirect | CWEventMask, &sa);
    A_icono = XInternAtom(dpy, "_CWM_ICONO", False); A_area = XInternAtom(dpy, "_NET_WORKAREA", False); mientras = evento;
}

static int corre_escritorio(void)
{
    Atom sel = XInternAtom(dpy, "_CFILEM_ESCRITORIO", False); Window r = DefaultRootWindow(dpy); base_e(); blanco_p = blanco_e; XSetSelectionOwner(dpy, sel, win, CurrentTime);       /* solo uno a la vez: el anterior se despide */
    acepta_xdnd(win); XChangeProperty(dpy, win, X[X_PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&win, 1); acepta_xdnd(r); XChangeProperty(dpy, r, X[X_PROXY], XA_WINDOW, 32, PropModeReplace, (unsigned char *)&win, 1);
    XSelectInput(dpy, r, StructureNotifyMask | PropertyChangeMask); cf.orden = 0; cf.alreves = 0; lee_zona(); lee_escritorio();
    while (!saliendo) {
        while (!saliendo && XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); evento(&e); }
        if (saliendo) break;
        if (releer && ms() >= releer) { releer = 0; if (aprieta < 0) lee_escritorio(); else releer = ms() + 300; }
        if (repinta) { for (int i = 0; i < nar; i++) manda_dibujo(&ar[i]); repinta = 0; }
        if (nob || vav) pinta_avance();
        espera(una_mini() ? 0 : nob ? 150 : -1);
    }
    if (XGetSelectionOwner(dpy, sel) == None) { XDeleteProperty(dpy, r, X[X_PROXY]); XDeleteProperty(dpy, r, X[X_AWARE]); }
    while (nob) espera(-1);
    XCloseDisplay(dpy); return 0;
}

static int hace_uno(int que, const char *d)             /* --nueva-carpeta y --pegar, para el menu de CWM */
{
    base_e(); if (que == 2) { crea(d, 1); return 0; }
    pide_pegar(d); long lim = ms() + 5000;
    while ((pega_paso && ms() < lim) || nob || vav) { while (XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); evento(&e); } pinta_avance(); if (pega_paso || nob) espera(150); }
    return 0;
}
