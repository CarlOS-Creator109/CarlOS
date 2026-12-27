/* SPDX-License-Identifier: GPL-2.0-or-later
 * ajustes.h - la ventana de Preferencias de CTerminal y su archivo ~/.config/cterminal/config.
 * No detiene la terminal: es otra ventana en el mismo ciclo, y lo que cambias se ve en el momento. */
typedef struct { char fuente[120]; int px, hist, menus, forma; long fondo, letra, sel, cur; uint32_t pal[16]; } Aju;     /* un color en -1 = el del tema de CWM */
static const uint32_t PAL0[16] = { 0x232a26, 0xe0564c, 0x4fbf6b, 0xe6b83c, 0x4d8fe0, 0xb877db, 0x3fb8b0, 0xc9d3cd, 0x5e6b64, 0xff7a6e, 0x7ce695, 0xffd866, 0x7db4ff, 0xd9a0f5, 0x70dcd4, 0xffffff };
static Aju aj, aj_antes; static Window pw; static Pixmap pb; static XIC pic_;
#define PW 640
#define PH 500
static struct { char n[60]; } *fuentes; static int nfu;
static int p_que, p_enc = -1, p_jala; static double p_h, p_s, p_v; static char p_hex[8]; static int p_escribe;           /* p_que: 0 fondo, 1 letra, 2 cursor, 3 seleccion, 4.. = color 0 a 15 */

static const struct { const char *n; long fondo, letra, sel, cur; uint32_t pal[16]; } ESQ[] = {
    { "Como CWM", -1, -1, -1, -1, { 0 } },
    { "Negro", 0x000000, 0xe8e8e8, 0x3a5f8f, 0xffffff, { 0 } },
    { "Papel", 0xfbfaf4, 0x25302a, 0xb9d8c4, 0x228048, { 0x25302a, 0xc0322a, 0x1f8a43, 0xa07008, 0x2460b8, 0x8c3cb0, 0x0f7f88, 0x8a938e, 0x5d6862, 0xe0483c, 0x2fa858, 0xc08a14, 0x3a7ce0, 0xaa58d0, 0x1c9ca6, 0x101512 } },
    { "Fósforo verde", 0x04120a, 0x4dff88, 0x0f5c30, 0x9dffbe, { 0x0a2415, 0x9be06a, 0x3df07a, 0xc8f06a, 0x2fc88a, 0x7de0a0, 0x5cf0c0, 0xa8ffc8, 0x1f6b3c, 0xb8ff86, 0x7dffa8, 0xe2ff92, 0x5ce8ac, 0xa4f8c0, 0x90ffdc, 0xe4fff0 } },
    { "Ámbar", 0x170c02, 0xffb648, 0x6e4108, 0xffdc9a, { 0x2a1806, 0xff7a3c, 0xe0a83c, 0xffd05c, 0xd08a3c, 0xf09a5c, 0xe8c070, 0xffd8a0, 0x7a4c14, 0xff9c68, 0xf4c464, 0xffe48c, 0xe8a85c, 0xffb884, 0xf8d890, 0xfff0d8 } },
    { "Naranja 32", 0x1a100a, 0xf4e6da, 0xa84a08, 0xff8c2a, { 0x2e2018, 0xf05a3c, 0x8cc05a, 0xffb43c, 0x6a9cd8, 0xd084b8, 0x6cc0b0, 0xe0d0c4, 0x7a6254, 0xff8468, 0xb0e07c, 0xffd070, 0x94c0f4, 0xeca8d8, 0x94e0d0, 0xffffff } },
    { "Noche", 0x0c1226, 0xd4def4, 0x2c4a8c, 0x8cc0ff, { 0x1a2340, 0xf0647c, 0x6cd89c, 0xf4c86c, 0x6c9cff, 0xc48cff, 0x5cd0e8, 0xc4d0ec, 0x56648c, 0xff8c9c, 0x94f4bc, 0xffe094, 0x9cc0ff, 0xdcb4ff, 0x8ce8f8, 0xffffff } },
    { "Retro azul", 0x4038a8, 0xb4aef0, 0x7c74dc, 0xb4aef0, { 0x000000, 0xb05c50, 0x80c460, 0xd8e084, 0x4038a8, 0xb868b4, 0x88d0d0, 0xb4b4b4, 0x68686c, 0xdc8c80, 0xb0f090, 0xf0f8ac, 0x9890f0, 0xe098dc, 0xb0f0f0, 0xffffff } } };
#define N_ESQ ((int)(sizeof ESQ / sizeof *ESQ))
static const int R_ESQ[4] = { 14, 34, 134, 26 };          /* x, y del primero, ancho, alto */

static unsigned long col_de(const Aju *a, int q)
{
    if (q >= 4) return a->pal[q - 4];
    long c = q == 0 ? a->fondo : q == 1 ? a->letra : q == 2 ? a->cur : a->sel;
    if (c >= 0) return (unsigned long)c;
    return q == 0 ? hacia(0x101412, U.act2, .05) : q == 3 ? hacia(U.act2, 0x000000, .1) : q == 2 && a->letra >= 0 ? (unsigned long)a->letra : 0xe4ece7;
}

static void otro_historial(int n)                       /* cambia cuantos renglones se guardan, sin perder los mas nuevos */
{
    if (n < 1) n = 1;
    if (n == hist_max) return;
    for (int i = 0; i < ntab; i++) {
        Term *t = tab[i]; Ren *h = calloc((size_t)n, sizeof(Ren)); int k = 0;
        for (int j = 0; j < t->hn; j++) if (t->hn - j <= n) h[k++] = *hist(t, j); else free(hist(t, j)->c);
        free(t->his); t->his = h; t->hn = k; t->hini = 0; t->vista = 0; t->sel = 0;
    }
    hist_max = n;
}

static void aplica(const Aju *a)
{
    int letra = strcmp(fuente, a->fuente) || px != a->px;
    snprintf(fuente, sizeof fuente, "%s", a->fuente); px = px0 = a->px; men_h = a->menus ? 25 : 0; forma = a->forma;
    c_fondo = col_de(a, 0); c_letra = col_de(a, 1); c_cur = col_de(a, 2); c_sel = col_de(a, 3); memcpy(paleta, a->pal, sizeof a->pal);
    if (!win) { hist_max = a->hist; return; }
    otro_historial(a->hist);
    if (letra) abre_letra();
    XSetWindowBackground(dpy, win, c_fondo);
    int c, r; cuadricula(&c, &r); for (int i = 0; i < ntab; i++) { mide(tab[i], c, r); todo(tab[i]); }
    repinta = 1;
}

static void ruta_conf(char *p, size_t n)
{
    const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME");
    if (x && *x) snprintf(p, n, "%.500s/cterminal/config", x); else snprintf(p, n, "%.500s/.config/cterminal/config", h ? h : "");
}

static void de_fabrica(Aju *a) { *a = (Aju){ "DejaVu Sans Mono", 14, 5000, 1, 1, -1, -1, -1, -1, { 0 } }; memcpy(a->pal, PAL0, sizeof PAL0); }

static void ajustes(void)
{
    char p[600], l[300]; de_fabrica(&aj);
    for (int i = 0; i < 216; i++) { int v[3] = { i / 36, i / 6 % 6, i % 6 }; uint32_t c = 0; for (int k = 0; k < 3; k++) c = c << 8 | (uint32_t)(v[k] ? 55 + 40 * v[k] : 0); paleta[16 + i] = c; }
    for (int i = 0; i < 24; i++) paleta[232 + i] = (uint32_t)(8 + 10 * i) * 0x10101u;
    ruta_conf(p, sizeof p); FILE *f = fopen(p, "r");
    while (f && fgets(l, sizeof l, f)) {
        char *v = strchr(l, '='); if (!v || *l == '#') continue;
        *v++ = 0; v[strcspn(v, "\r\n")] = 0; char *fin, *q = *v == '#' ? v + 1 : v; long c = strtol(q, &fin, 16); int n = atoi(v); if (fin == q || c < 0 || c > 0xffffff) c = -1;
        if (!strcmp(l, "fuente") && *v) snprintf(aj.fuente, sizeof aj.fuente, "%.119s", v);
        if (!strcmp(l, "tamano") && n >= 6 && n <= 60) aj.px = n;
        if (!strcmp(l, "historial") && n >= 1 && n <= 1000000) aj.hist = n;
        if (!strcmp(l, "menus")) aj.menus = strcmp(v, "no") != 0;
        if (!strcmp(l, "cursor")) aj.forma = !strcmp(v, "raya") ? 5 : !strcmp(v, "abajo") ? 3 : 1;
        if (!strcmp(l, "fondo")) aj.fondo = c;
        if (!strcmp(l, "letra")) aj.letra = c;
        if (!strcmp(l, "seleccion")) aj.sel = c;
        if (!strcmp(l, "color_cursor")) aj.cur = c;
        if (!strncmp(l, "color", 5) && l[5] >= '0' && l[5] <= '9' && c >= 0) { int k = atoi(l + 5); if (k < 16) aj.pal[k] = (uint32_t)c; else if (k < 256) paleta[k] = (uint32_t)c; }
    }
    if (f) fclose(f);
    aplica(&aj);
}

static int guarda_aj(void)
{
    char p[600], t[620]; ruta_conf(p, sizeof p); snprintf(t, sizeof t, "%s.nuevo", p);
    for (char *q = p + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    FILE *f = fopen(t, "w"); if (!f) return 0;
    fprintf(f, "# Ajustes de CTerminal; los escribe Editar > Preferencias, y tambien los puedes cambiar aqui.\nfuente=%s\ntamano=%d\nhistorial=%d\nmenus=%s\ncursor=%s\n", aj.fuente, aj.px, aj.hist, aj.menus ? "si" : "no", aj.forma == 5 ? "raya" : aj.forma == 3 ? "abajo" : "bloque");
    fprintf(f, "# lo que no aparece aqui sigue al tema de CWM\n");
    if (aj.fondo >= 0) fprintf(f, "fondo=%06lx\n", aj.fondo);
    if (aj.letra >= 0) fprintf(f, "letra=%06lx\n", aj.letra);
    if (aj.sel >= 0) fprintf(f, "seleccion=%06lx\n", aj.sel);
    if (aj.cur >= 0) fprintf(f, "color_cursor=%06lx\n", aj.cur);
    for (int i = 0; i < 16; i++) if (aj.pal[i] != PAL0[i]) fprintf(f, "color%d=%06x\n", i, aj.pal[i]);
    return fclose(f) == 0 && rename(t, p) == 0;
}

static void avisa_otras(void)                           /* que las demas ventanas de CTerminal lean los ajustes nuevos */
{
    Atom t, l = XInternAtom(dpy, "_NET_CLIENT_LIST", False), m = XInternAtom(dpy, "_CTERMINAL_RECARGA", False); int f; unsigned long n = 0, b; unsigned char *d = NULL;
    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), l, 0, 1024, False, XA_WINDOW, &t, &f, &n, &b, &d) != Success || !d) return;
    for (unsigned long i = 0; i < n; i++) {
        Window w = ((Window *)d)[i]; XClassHint c = { NULL, NULL };
        if (w == win || !XGetClassHint(dpy, w, &c)) continue;
        if (c.res_class && !strcmp(c.res_class, "CTerminal")) { XEvent e = { .xclient = { .type = ClientMessage, .window = w, .message_type = m, .format = 32 } }; XSendEvent(dpy, w, False, 0, &e); }
        XFree(c.res_name); XFree(c.res_class);
    }
    XFree(d);
}

/* ---- colores: tono, viveza y brillo */
static unsigned long hsv(double h, double s, double v)
{
    double r, g, b, f = h * 6 - (int)(h * 6), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch ((int)(h * 6) % 6) { case 0: r = v, g = t, b = p; break; case 1: r = q, g = v, b = p; break; case 2: r = p, g = v, b = t; break; case 3: r = p, g = q, b = v; break; case 4: r = t, g = p, b = v; break; default: r = v, g = p, b = q; }
    return (unsigned long)(r * 255 + .5) << 16 | (unsigned long)(g * 255 + .5) << 8 | (unsigned long)(b * 255 + .5);
}
static void a_hsv(unsigned long c)
{
    double r = (double)(c >> 16 & 255) / 255, g = (double)(c >> 8 & 255) / 255, b = (double)(c & 255) / 255, M = r > g ? r > b ? r : b : g > b ? g : b, m = r < g ? r < b ? r : b : g < b ? g : b, d = M - m;
    p_v = M; p_s = M > 0 ? d / M : 0;
    if (d > 0) { p_h = M == r ? (g - b) / d : M == g ? 2 + (b - r) / d : 4 + (r - g) / d; p_h /= 6; if (p_h < 0) p_h += 1; }          /* un gris conserva el tono que tenia */
}
static void elige_col(int q) { p_que = q; unsigned long c = col_de(&aj, q); a_hsv(c); snprintf(p_hex, sizeof p_hex, "%06lx", c); p_escribe = 0; }
static void pon_col(unsigned long c)
{
    if (p_que >= 4) aj.pal[p_que - 4] = (uint32_t)c; else *(p_que == 0 ? &aj.fondo : p_que == 1 ? &aj.letra : p_que == 2 ? &aj.cur : &aj.sel) = (long)c;
    aplica(&aj);
}

/* ---- donde va cada cosa */
enum { B_GUARDA = 200, B_CANCELA, B_FABRICA, B_FA, B_FS, B_MENOS, B_MAS, B_HMENOS, B_HMAS, B_MEN, B_C1, B_C2, B_C3, B_TEMA, B_SV, B_H, B_HEX };
static const struct { int id, x, y, w, h; const char *s; } BT[] = {
    { B_GUARDA, 534, 462, 94, 28, "Guardar" }, { B_CANCELA, 432, 462, 94, 28, "Cancelar" }, { B_FABRICA, 14, 462, 104, 28, "De fábrica" },
    { B_FA, 230, 354, 26, 26, "<" }, { B_FS, 466, 354, 26, 26, ">" }, { B_MENOS, 230, 388, 26, 26, "-" }, { B_MAS, 306, 388, 26, 26, "+" }, { B_HMENOS, 466, 388, 26, 26, "-" }, { B_HMAS, 602, 388, 26, 26, "+" },
    { B_C1, 230, 422, 74, 26, "Bloque" }, { B_C2, 308, 422, 74, 26, "Raya" }, { B_C3, 386, 422, 74, 26, "Abajo" }, { B_MEN, 506, 422, 122, 26, "" }, { B_TEMA, 506, 292, 122, 24, "Seguir a CWM" } };
#define SVX 164
#define SVY 166
#define SVW 256
#define SVH 150

static void cuadro_col(int q, int *x, int *y, int *w, int *h)
{
    if (q < 4) { *x = 164 + q * 118; *y = 34; *w = 110; *h = 44; } else { *x = 164 + (q - 4) % 8 * 58; *y = 100 + (q - 4) / 8 * 28; *w = 54; *h = 24; }
}

static void pinta_pref(void)
{
    static const char *const NQ[] = { "Fondo", "Letra", "Cursor", "Selección" }; char b[200];
    rellena(pb, U.menu, 0, 0, PW, PH); rellena(pb, U.papel, 0, 0, 156, 453); rellena(pb, U.gris, 156, 0, 1, 453); rellena(pb, U.gris, 0, 453, PW, 1); rellena(pb, U.papel, 0, 454, PW, PH - 454);
    texto(pb, fu, hacia(U.act2, 0, .3), 14, 8, 0, 20, "Esquemas", 0); texto(pb, fu, hacia(U.act2, 0, .3), 164, 8, 0, 20, "Colores (clic para cambiarlos)", 0);
    for (int i = 0; i < N_ESQ; i++) {
        int y = R_ESQ[1] + i * 32; Aju e = aj; e.fondo = ESQ[i].fondo; e.letra = ESQ[i].letra; e.cur = ESQ[i].cur; const uint32_t *p = ESQ[i].pal[15] ? ESQ[i].pal : PAL0;
        rellena(pb, p_enc == 100 + i ? U.act2 : U.gris, R_ESQ[0] - 1, y - 1, R_ESQ[2] + 2, R_ESQ[3] + 2); rellena(pb, col_de(&e, 0), R_ESQ[0], y, R_ESQ[2], R_ESQ[3]);
        texto(pb, fu, col_de(&e, 1), R_ESQ[0] + 7, y, R_ESQ[2] - 40, R_ESQ[3] - 4, ESQ[i].n, 0); for (int k = 0; k < 6; k++) rellena(pb, p[k + 1], R_ESQ[0] + 7 + k * 20, y + R_ESQ[3] - 5, 18, 3);
    }
    for (int q = 0; q < 20; q++) {
        int x, y, w, h; cuadro_col(q, &x, &y, &w, &h); unsigned long c = col_de(&aj, q); int claro = (c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255) > 1300;
        rellena(pb, q == p_que ? U.act2 : U.gris, x - (q == p_que ? 2 : 1), y - (q == p_que ? 2 : 1), w + (q == p_que ? 4 : 2), h + (q == p_que ? 4 : 2)); rellena(pb, c, x, y, w, h);
        if (q < 4) texto(pb, fu, claro ? 0x101010 : 0xffffff, x, y, w, h, NQ[q], 1);
    }
    texto(pb, fu, U.txt, 164, 80, 0, 18, "Los 16 colores de los programas (ls, vim...)", 0);
    XImage *im = XCreateImage(dpy, vis, (unsigned)prof, ZPixmap, 0, malloc(SVW * SVH * 4), SVW, SVH, 32, 0);        /* viveza a lo ancho, brillo a lo alto */
    for (int y = 0; y < SVH; y++) for (int x = 0; x < SVW; x++) XPutPixel(im, x, y, hsv(p_h, (double)x / (SVW - 1), 1 - (double)y / (SVH - 1)));
    rellena(pb, U.gris, SVX - 1, SVY - 1, SVW + 2, SVH + 2); XPutImage(dpy, pb, gc, im, 0, 0, SVX, SVY, SVW, SVH); XDestroyImage(im);
    int cx = SVX + (int)(p_s * (SVW - 1)), cy = SVY + (int)((1 - p_v) * (SVH - 1)); XSetForeground(dpy, gc, 0); XDrawArc(dpy, pb, gc, cx - 6, cy - 6, 12, 12, 0, 360 * 64); XSetForeground(dpy, gc, 0xffffff); XDrawArc(dpy, pb, gc, cx - 5, cy - 5, 10, 10, 0, 360 * 64);
    rellena(pb, U.gris, 435, SVY - 1, 26, SVH + 2); for (int y = 0; y < SVH; y++) rellena(pb, hsv((double)y / SVH, 1, 1), 436, SVY + y, 24, 1);
    cy = SVY + (int)(p_h * SVH); rellena(pb, 0, 432, cy - 2, 32, 5); rellena(pb, 0xffffff, 433, cy - 1, 30, 3);
    if (p_que < 4) snprintf(b, sizeof b, "%s", NQ[p_que]); else snprintf(b, sizeof b, "Color %d", p_que - 4);
    texto(pb, fu, U.txt, 476, 164, 152, 20, b, 1); rellena(pb, U.gris, 476, 186, 152, 54); rellena(pb, col_de(&aj, p_que), 477, 187, 150, 52);
    rellena(pb, p_escribe ? U.act2 : U.gris, 506, 252, 122, 28); rellena(pb, 0xffffff, 507, 253, 120, 26); snprintf(b, sizeof b, "#%s%s", p_hex, p_escribe ? "|" : ""); texto(pb, fu, 0x141a17, 516, 252, 110, 28, b, 0); texto(pb, fu, U.txt, 476, 252, 0, 28, "Hex", 0);
    texto(pb, fu, U.txt, 164, 326, 0, 20, "Letra y cursor", 0); rellena(pb, U.gris, 262, 336, 366, 1);
    texto(pb, fu, U.txt, 164, 354, 0, 26, "Tipo", 0); rellena(pb, 0xffffff, 258, 354, 206, 26); texto(pb, fu, 0x141a17, 262, 354, 198, 26, aj.fuente, 1);
    texto(pb, fu, U.txt, 164, 388, 0, 26, "Tamaño", 0); snprintf(b, sizeof b, "%d", aj.px); rellena(pb, 0xffffff, 258, 388, 46, 26); texto(pb, fu, 0x141a17, 258, 388, 46, 26, b, 1);
    texto(pb, fu, U.txt, 354, 388, 0, 26, "Historial", 0); snprintf(b, sizeof b, "%d renglones", aj.hist); rellena(pb, 0xffffff, 494, 388, 106, 26); texto(pb, fu, 0x141a17, 494, 388, 106, 26, b, 1); texto(pb, fu, U.txt, 164, 422, 0, 26, "Cursor", 0);
    for (unsigned i = 0; i < sizeof BT / sizeof *BT; i++) {
        int id = BT[i].id, on = id == B_GUARDA || (id == B_C1 && aj.forma < 3) || (id == B_C2 && aj.forma == 5) || (id == B_C3 && aj.forma == 3), x = BT[i].x, y = BT[i].y, w = BT[i].w, h = BT[i].h; const char *s = id == B_MEN ? aj.menus ? "Menús: sí" : "Menús: no" : BT[i].s;
        if (id == B_TEMA && p_que > 3) s = "Color de fábrica";
        rellena(pb, on || p_enc == id ? U.borde : U.gris, x, y, w, h); if (on) degradado(pb, U.act1, U.act2, x + 1, y + 1, w - 2, h - 2); else degradado(pb, 0xffffff, U.papel, x + 1, y + 1, w - 2, h - 2);
        texto(pb, fu, on ? U.acttxt : U.txt, x, y, w, h, s, 1);
    }
    XCopyArea(dpy, pb, pw, gc, 0, 0, PW, PH, 0, 0);
}

static int cmp_fu(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }
static void lista_fuentes(void)
{
    FcPattern *p = FcNameParse((const FcChar8 *)":spacing=mono"); FcObjectSet *o = FcObjectSetBuild(FC_FAMILY, NULL); FcFontSet *s = FcFontList(NULL, p, o);
    nfu = 0; free(fuentes); fuentes = calloc((size_t)(s ? s->nfont : 0) + 2, sizeof *fuentes); snprintf(fuentes[nfu++].n, 60, "%.59s", aj.fuente);
    for (int i = 0; s && i < s->nfont; i++) { FcChar8 *n; int ya = 0; if (FcPatternGetString(s->fonts[i], FC_FAMILY, 0, &n) != FcResultMatch) continue; for (int k = 0; k < nfu; k++) ya |= !strncmp(fuentes[k].n, (char *)n, 59); if (!ya) snprintf(fuentes[nfu++].n, 60, "%.59s", (char *)n); }
    qsort(fuentes, (size_t)nfu, sizeof *fuentes, cmp_fu);
    if (s) FcFontSetDestroy(s);
    FcObjectSetDestroy(o); FcPatternDestroy(p);
}

static void preferencias(void)
{
    if (pw) { XRaiseWindow(dpy, pw); XSetInputFocus(dpy, pw, RevertToParent, CurrentTime); return; }
    if (px != px0) aj.px = px;                          /* si ya le hiciste zoom, ese es el tamano */
    aj_antes = aj; lista_fuentes();
    int x, y, sw = DisplayWidth(dpy, scr), sh = DisplayHeight(dpy, scr); Window q; XTranslateCoordinates(dpy, win, DefaultRootWindow(dpy), W + 12, 0, &x, &y, &q);
    if (x + PW > sw) x = x - W - 24 - PW > 0 ? x - W - 24 - PW : sw - PW - 8;
    if (y + PH > sh - 10) y = sh - PH - 10;
    if (x < 0) x = 0;
    if (y < 50) y = 50;
    XSetWindowAttributes sa = { .background_pixel = U.menu, .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask };
    pw = XCreateWindow(dpy, DefaultRootWindow(dpy), x, y, PW, PH, 0, prof, InputOutput, vis, CWBackPixel | CWEventMask, &sa); pb = XCreatePixmap(dpy, pw, PW, PH, (unsigned)prof);
    const char *t = "Preferencias de CTerminal"; XChangeProperty(dpy, pw, A_name, A_utf8, 8, PropModeReplace, (const unsigned char *)t, (int)strlen(t)); Xutf8SetWMProperties(dpy, pw, t, t, NULL, 0, NULL, NULL, NULL);
    XSizeHints *s = XAllocSizeHints(); s->flags = PMinSize | PMaxSize | USPosition; s->min_width = s->max_width = PW; s->min_height = s->max_height = PH; s->x = x; s->y = y; XSetWMNormalHints(dpy, pw, s); XFree(s);
    XClassHint cl = { "cterminal", "CTerminalAjustes" }; XSetClassHint(dpy, pw, &cl); XSetTransientForHint(dpy, pw, win); XSetWMProtocols(dpy, pw, &A_del, 1);
    pic_ = xim ? XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, pw, XNFocusWindow, pw, NULL) : NULL;
    elige_col(0); XMapRaised(dpy, pw);
}

static void cierra_pref(int guardar)
{
    if (guardar) { if (guarda_aj()) avisa_otras(); else { snprintf(pregunta, sizeof pregunta, "No pude guardar los ajustes en tu carpeta .config"); preg_que = 3; } } else { aj = aj_antes; aplica(&aj); }
    if (pic_) XDestroyIC(pic_);
    pic_ = NULL; XFreePixmap(dpy, pb); XDestroyWindow(dpy, pw); pw = 0; p_jala = 0; p_enc = -1; repinta = 1;
}

static int que_hay(int mx, int my)
{
    for (int i = 0; i < N_ESQ; i++) if (mx >= R_ESQ[0] && mx < R_ESQ[0] + R_ESQ[2] && my >= R_ESQ[1] + i * 32 && my < R_ESQ[1] + i * 32 + R_ESQ[3]) return 100 + i;
    for (int q = 0; q < 20; q++) { int x, y, w, h; cuadro_col(q, &x, &y, &w, &h); if (mx >= x && mx < x + w && my >= y && my < y + h) return q; }
    for (unsigned i = 0; i < sizeof BT / sizeof *BT; i++) if (mx >= BT[i].x && mx < BT[i].x + BT[i].w && my >= BT[i].y && my < BT[i].y + BT[i].h) return BT[i].id;
    if (mx >= SVX && mx < SVX + SVW && my >= SVY && my < SVY + SVH) return B_SV;
    if (mx >= 432 && mx < 466 && my >= SVY && my < SVY + SVH) return B_H;
    if (mx >= 506 && mx < 628 && my >= 252 && my < 280) return B_HEX;
    return -1;
}

static void jala_col(int mx, int my)
{
    double a = (double)(mx - SVX) / (SVW - 1), b = (double)(my - SVY) / (SVH - 1); a = a < 0 ? 0 : a > 1 ? 1 : a; b = b < 0 ? 0 : b > 1 ? 1 : b;
    if (p_jala == B_SV) p_s = a, p_v = 1 - b; else p_h = b > .999 ? .999 : b;
    unsigned long c = hsv(p_h, p_s, p_v); snprintf(p_hex, sizeof p_hex, "%06lx", c); pon_col(c);
}

static void evento_pref(XEvent *e)
{
    int k;
    if (e->type == ClientMessage && (Atom)e->xclient.data.l[0] == A_del) { cierra_pref(0); return; }
    if (e->type == FocusIn && pic_) XSetICFocus(pic_);
    if (e->type == MotionNotify) { while (XCheckTypedWindowEvent(dpy, pw, MotionNotify, e)) ; if (p_jala) jala_col(e->xmotion.x, e->xmotion.y); else { k = que_hay(e->xmotion.x, e->xmotion.y); if (k == p_enc) return; p_enc = k; } }
    if (e->type == ButtonRelease) p_jala = 0;
    if (e->type == ButtonPress && (e->xbutton.button == Button1 || e->xbutton.button == Button4 || e->xbutton.button == Button5)) {
        k = que_hay(e->xbutton.x, e->xbutton.y); int f = 0;
        if (e->xbutton.button != Button1) { if (k != B_MENOS && k != B_MAS) return; k = e->xbutton.button == Button4 ? B_MAS : B_MENOS; }
        p_escribe = 0;
        if (k >= 0 && k < 20) elige_col(k);
        else if (k >= 100 && k < 100 + N_ESQ) { k -= 100; aj.fondo = ESQ[k].fondo; aj.letra = ESQ[k].letra; aj.sel = ESQ[k].sel; aj.cur = ESQ[k].cur; memcpy(aj.pal, ESQ[k].pal[15] ? ESQ[k].pal : PAL0, sizeof aj.pal); aplica(&aj); elige_col(p_que); }
        else switch (k) {
        case B_GUARDA: cierra_pref(1); return;
        case B_CANCELA: cierra_pref(0); return;
        case B_FABRICA: de_fabrica(&aj); aplica(&aj); elige_col(p_que); break;
        case B_FA: case B_FS: for (int i = 0; i < nfu; i++) if (!strncmp(fuentes[i].n, aj.fuente, 59)) f = i; f = (f + (k == B_FS ? 1 : nfu - 1)) % nfu; snprintf(aj.fuente, sizeof aj.fuente, "%s", fuentes[f].n); aplica(&aj); break;
        case B_MENOS: if (aj.px > 6) aj.px--; aplica(&aj); break;
        case B_MAS: if (aj.px < 60) aj.px++; aplica(&aj); break;
        case B_HMENOS: aj.hist = aj.hist > 10000 ? aj.hist / 2 : aj.hist > 1000 ? aj.hist - 1000 : aj.hist > 500 ? 500 : aj.hist; aplica(&aj); break;
        case B_HMAS: aj.hist = aj.hist < 1000 ? 1000 : aj.hist < 10000 ? aj.hist + 1000 : aj.hist < 80000 ? aj.hist * 2 : aj.hist; aplica(&aj); break;
        case B_MEN: aj.menus = !aj.menus; aplica(&aj); break;
        case B_C1: aj.forma = 1; aplica(&aj); break;
        case B_C2: aj.forma = 5; aplica(&aj); break;
        case B_C3: aj.forma = 3; aplica(&aj); break;
        case B_TEMA: if (p_que < 4) { *(p_que == 0 ? &aj.fondo : p_que == 1 ? &aj.letra : p_que == 2 ? &aj.cur : &aj.sel) = -1; aplica(&aj); } else pon_col(PAL0[p_que - 4]); elige_col(p_que); break;
        case B_SV: case B_H: p_jala = k; jala_col(e->xbutton.x, e->xbutton.y); break;
        case B_HEX: p_escribe = 1; p_hex[0] = 0; break;
        }
    }
    if (e->type == KeyPress) {
        char b[32]; KeySym s = 0; int n = pic_ ? Xutf8LookupString(pic_, &e->xkey, b, sizeof b - 1, &s, &(Status){ 0 }) : XLookupString(&e->xkey, b, sizeof b - 1, &s, NULL); size_t l = strlen(p_hex);
        if (s == XK_Escape) { cierra_pref(0); return; }
        if ((s == XK_Return || s == XK_KP_Enter) && !p_escribe) { cierra_pref(1); return; }
        if (s == XK_Return || s == XK_KP_Enter) elige_col(p_que);
        if (p_escribe && s == XK_BackSpace && l) p_hex[l - 1] = 0;
        if (p_escribe && n == 1 && l < 6 && strchr("0123456789abcdefABCDEF", b[0])) { p_hex[l] = b[0]; p_hex[l + 1] = 0; if (l == 5) { unsigned long c = strtoul(p_hex, NULL, 16); pon_col(c); a_hsv(c); } }
    }
    pinta_pref();
}
