/* SPDX-License-Identifier: GPL-2.0-or-later
 * arrastra.h - arrastrar y soltar entre ventanas (protocolo XDND, asi funciona tambien con otros programas) */
enum { X_AWARE, X_PROXY, X_ENTER, X_POS, X_STATUS, X_LEAVE, X_DROP, X_FIN, X_SEL, X_COPY, X_MOVE, X_LIST, NX };
static Atom X[NX]; static int mio; static char *lleva_rutas;             /* lo que se esta arrastrando desde aqui */
static Window dd_de; static int dd_ok, dd_x, dd_y, dd_mover; static char dd_dir[PATH_MAX]; static Time dd_t;            /* lo que nos estan arrastrando */
static const char *blanco(int xr, int yr);              /* carpeta que hay en ese punto de la pantalla (o NULL); la pone cada modo */
static const char *(*blanco_p)(int, int);
static const char *blanco(int xr, int yr) { return blanco_p ? blanco_p(xr, yr) : NULL; }

static void prepara_xdnd(void)
{
    static char *n[] = { "XdndAware", "XdndProxy", "XdndEnter", "XdndPosition", "XdndStatus", "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection", "XdndActionCopy", "XdndActionMove", "XdndTypeList" };
    XInternAtoms(dpy, n, NX, False, X);
}
static void acepta_xdnd(Window w) { long v = 5; XChangeProperty(dpy, w, X[X_AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char *)&v, 1); }
static void dd_manda(Window a, Window campo, Atom t, long l0, long l1, long l2, long l3, long l4) { XEvent e = { .xclient = { .type = ClientMessage, .window = campo, .message_type = t, .format = 32, .data.l = { l0, l1, l2, l3, l4 } } }; XSendEvent(dpy, a, False, 0, &e); }
static long prop1(Window w, Atom p) { Atom t; int f; unsigned long n = 0, b; unsigned char *d = NULL; long r = 0; if (XGetWindowProperty(dpy, w, p, 0, 1, False, AnyPropertyType, &t, &f, &n, &b, &d) == Success && d) { if (n && f == 32) r = *(long *)d; XFree(d); } return r; }

/* la ventana que recibe en ese punto. *campo = la que hay que nombrar en el mensaje, el resultado = a la que se le manda */
static Window bajo(int xr, int yr, Window sin, Window *campo)
{
    Window r = DefaultRootWindow(dpy), w = r, h, px_ = prop1(r, X[X_PROXY]) ? (Window)prop1(r, X[X_PROXY]) : 0; int x, y;
    for (int k = 0; k < 12; k++) {
        if (w != r && prop1(w, X[X_AWARE])) { *campo = w; Window p = (Window)prop1(w, X[X_PROXY]); return p ? p : w; }
        h = None; XTranslateCoordinates(dpy, r, w, xr, yr, &x, &y, &h);
        if (w == r && h && h == sin) {                  /* la etiquetita que sigue al mouse no cuenta: busca debajo */
            Window q, p, *c = NULL; unsigned n = 0; h = None; if (XQueryTree(dpy, r, &q, &p, &c, &n)) for (int i = (int)n - 1; i >= 0 && !h; i--) { XWindowAttributes a; if (c[i] != sin && XGetWindowAttributes(dpy, c[i], &a) && a.map_state == IsViewable && xr >= a.x && yr >= a.y && xr < a.x + a.width + 2 * a.border_width && yr < a.y + a.height + 2 * a.border_width) h = c[i]; } if (c) XFree(c);
        }
        if (!h) break;
        w = h;
    }
    if (w == r && px_) { *campo = r; return px_; }
    *campo = 0; return 0;
}

static void evento(XEvent *e);
/* arrastra lo elegido hasta que sueltan el boton. Devuelve 1 si alguien lo recibio, 2 si cayo en el escritorio mismo (solo se acomodan los iconos) */
static int arrastra(char **v, int n, void (*sigue)(int, int))
{
    size_t k = 1; for (int i = 0; i < n; i++) k += strlen(v[i]) + 1;
    free(lleva_rutas); lleva_rutas = malloc(k); char *q = lleva_rutas; *q = 0; mio = 1; for (int i = 0; i < n; i++) q += sprintf(q, i ? "\n%s" : "%s", v[i]);
    Cursor c = XCreateFontCursor(dpy, XC_fleur), c2 = XCreateFontCursor(dpy, XC_hand2); XSetSelectionOwner(dpy, X[X_SEL], win, CurrentTime);
    if (XGrabPointer(dpy, DefaultRootWindow(dpy), False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, c, CurrentTime) != GrabSuccess) { mio = 0; return 0; }
    char t[300]; if (n == 1) snprintf(t, sizeof t, "%.120s", base_n(v[0])); else snprintf(t, sizeof t, "%d elementos", n);
    int tw = ancho_t(fu, t, (int)strlen(t)) + 20, res = 0, xr = 0, yr = 0, acepta = 0; Window dest = 0, campo = 0, et = 0; Atom acc = X[X_MOVE]; if (tw > 260) tw = 260;
    if (!sigue) { XSetWindowAttributes sa = { .override_redirect = True, .background_pixel = U.act2, .border_pixel = U.borde }; et = XCreateWindow(dpy, DefaultRootWindow(dpy), -500, 0, (unsigned)tw, 22, 1, prof, InputOutput, vis, CWOverrideRedirect | CWBackPixel | CWBorderPixel, &sa); XMapRaised(dpy, et); texto(et, fu, U.acttxt, 10, 0, tw - 20, 22, t, 0); }
    for (int fin = 0; !fin; ) {
        XEvent e; XNextEvent(dpy, &e);
        if (e.type == MotionNotify || e.type == ButtonRelease) {
            if (e.type == MotionNotify) while (XCheckTypedEvent(dpy, MotionNotify, &e)) ;
            unsigned est = e.type == MotionNotify ? e.xmotion.state : e.xbutton.state; xr = e.type == MotionNotify ? e.xmotion.x_root : e.xbutton.x_root; yr = e.type == MotionNotify ? e.xmotion.y_root : e.xbutton.y_root; acc = est & ControlMask ? X[X_COPY] : X[X_MOVE];
            if (et) { XMoveWindow(dpy, et, xr + 14, yr + 12); texto(et, fu, U.acttxt, 10, 0, tw - 20, 22, t, 0); }
            Window ca, d = bajo(xr, yr, et, &ca);
            if (d != dest || ca != campo) { if (dest) dd_manda(dest, campo, X[X_LEAVE], (long)win, 0, 0, 0, 0); dest = d; campo = ca; acepta = 0; if (dest) dd_manda(dest, campo, X[X_ENTER], (long)win, 5L << 24, (long)A_uri, 0, 0); }
            if (sigue) sigue(xr, yr);
            if (dest) dd_manda(dest, campo, X[X_POS], (long)win, 0, (long)xr << 16 | yr, CurrentTime, (long)acc);
            if (e.type == ButtonRelease) {              /* espera la ultima respuesta, pero no para siempre */
                long lim = ms() + 400; acepta = dest ? -1 : 0; XFlush(dpy);
                while (acepta < 0 && ms() < lim) { if (!XPending(dpy)) { struct pollfd p = { ConnectionNumber(dpy), POLLIN, 0 }; poll(&p, 1, 40); continue; } XNextEvent(dpy, &e); if (e.type == ClientMessage && e.xclient.message_type == X[X_STATUS]) { if ((Window)e.xclient.data.l[0] == campo || (Window)e.xclient.data.l[0] == dest) acepta = (int)(e.xclient.data.l[1] & 1); } else if (e.type != KeyPress) evento(&e); }
                fin = 1;
            }
        } else if (e.type == ClientMessage && e.xclient.message_type == X[X_STATUS]) { acepta = (int)(e.xclient.data.l[1] & 1); XChangeActivePointerGrab(dpy, ButtonReleaseMask | PointerMotionMask, acepta ? c2 : c, CurrentTime); }
        else if (e.type != KeyPress && e.type != ButtonPress) evento(&e);
    }
    XUngrabPointer(dpy, CurrentTime); if (et) XDestroyWindow(dpy, et);
    XFreeCursor(dpy, c); XFreeCursor(dpy, c2);
    if (dest && acepta > 0) { dd_manda(dest, campo, X[X_DROP], (long)win, 0, CurrentTime, 0, 0); res = 1; } else if (dest) { dd_manda(dest, campo, X[X_LEAVE], (long)win, 0, 0, 0, 0); if (campo == DefaultRootWindow(dpy) || dest == win) res = 2; }
    mio = 0; XFlush(dpy); return res;
}

/* ---- lo que nos traen. Devuelve 1 si el evento era de esto */
static int recibe(XClientMessageEvent *m)
{
    Atom t = m->message_type; long *l = m->data.l;
    if (t == X[X_ENTER]) {
        dd_de = (Window)l[0]; dd_ok = 0; dd_dir[0] = 0; for (int i = 2; i < 5; i++) dd_ok |= (Atom)l[i] == A_uri;
        if (l[1] & 1) { Atom a; int f; unsigned long n = 0, b; unsigned char *d = NULL; if (XGetWindowProperty(dpy, dd_de, X[X_LIST], 0, 200, False, XA_ATOM, &a, &f, &n, &b, &d) == Success && d) { for (unsigned long i = 0; i < n; i++) dd_ok |= ((Atom *)d)[i] == A_uri; XFree(d); } }
        return 1;
    }
    if (t == X[X_POS]) {
        dd_x = (int)(l[2] >> 16 & 0xffff); dd_y = (int)(l[2] & 0xffff); dd_mover = (Atom)l[4] == X[X_MOVE]; const char *d = dd_ok ? blanco(dd_x, dd_y) : NULL; char antes[PATH_MAX]; strcpy(antes, dd_dir);
        snprintf(dd_dir, sizeof dd_dir, "%s", d ? d : ""); if (strcmp(antes, dd_dir)) repinta = 1;
        dd_manda((Window)l[0], (Window)l[0], X[X_STATUS], (long)m->window, d ? 1 : 0, 0, 0, d ? (long)(dd_mover ? X[X_MOVE] : X[X_COPY]) : 0); return 1;
    }
    if (t == X[X_LEAVE]) { dd_dir[0] = 0; dd_de = 0; repinta = 1; return 1; }
    if (t == X[X_DROP]) { dd_t = (Time)l[2]; if (dd_ok && dd_dir[0]) XConvertSelection(dpy, X[X_SEL], A_uri, A_dato, win, dd_t); else dd_manda((Window)l[0], (Window)l[0], X[X_FIN], (long)m->window, 0, 0, 0, 0); return 1; }
    return t == X[X_STATUS] || t == X[X_FIN];
}

static void llego_arrastre(XSelectionEvent *e)
{
    char *d = e->property ? toma_dato(win, A_dato) : NULL, **v = NULL, dir[PATH_MAX]; int x = 0, n = d ? de_uris(d, &v, &x) : 0, mv = dd_mover; free(d); strcpy(dir, dd_dir);
    if (dd_de) dd_manda(dd_de, dd_de, X[X_FIN], (long)win, n > 0, (long)(mv ? X[X_MOVE] : X[X_COPY]), 0, 0);
    dd_de = 0; dd_dir[0] = 0; repinta = 1;
    struct stat s, t; if (mv && n && !stat(dir, &s) && !lstat(v[0], &t) && s.st_dev != t.st_dev && !es_papelera(dir)) mv = 0;      /* a otra memoria se copia, no se mueve */
    if (n && dir[0]) lleva(v, n, dir, mv);
    suelta_v(v, n);
}
