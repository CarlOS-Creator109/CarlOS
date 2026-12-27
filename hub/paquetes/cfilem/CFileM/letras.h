/* SPDX-License-Identifier: GPL-2.0-or-later
 * letras.h - texto UTF-8 en el que, si la letra principal no tiene un caracter (japones, chino, coreano, simbolos...), se busca
 * otra instalada que si lo tenga.  Xft no lo hace solo: pinta cuadritos.  Lo comparten CWM, CTerminal y CFileM (es el mismo archivo).
 * Se incluye despues de declarar  dpy  y  scr. */
#ifndef LETRAS_H
#define LETRAS_H
typedef struct { uint32_t c; XftFont *de, *f; FT_UInt g; short an; } Letra;
static struct { XftFont *de, *f; } l_otras[48]; static int nl_otras;

/* busca una letra instalada que tenga el caracter, del mismo tamano y estilo que f; NULL si no hay */
static XftFont *otra_letra(XftFont *f, uint32_t c, const char *familia)
{
    static const char *const COPIA[] = { FC_PIXEL_SIZE, FC_WEIGHT, FC_SLANT, FC_RGBA, FC_ANTIALIAS, FC_HINT_STYLE };      /* lo demas de f estorba para encontrar otra */
    FcPattern *p = FcPatternCreate(), *q; FcCharSet *cs = FcCharSetCreate(), *tiene; FcResult r; FcValue v; XftFont *n = NULL;
    for (int i = 0; i < 6; i++) if (FcPatternGet(f->pattern, COPIA[i], 0, &v) == FcResultMatch) FcPatternAdd(p, COPIA[i], v, FcTrue);
    if (c >= 0x3000 && c < 0xA000) FcPatternAddString(p, FC_LANG, (const FcChar8 *)"ja");            /* kanji con forma japonesa */
    FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)familia); FcCharSetAddChar(cs, c); FcPatternAddCharSet(p, FC_CHARSET, cs); FcPatternAddBool(p, FC_COLOR, FcFalse);
    FcConfigSubstitute(NULL, p, FcMatchPattern); FcDefaultSubstitute(p); q = FcFontMatch(NULL, p, &r);
    if (q && FcPatternGetCharSet(q, FC_CHARSET, 0, &tiene) == FcResultMatch && FcCharSetHasChar(tiene, c)) { n = XftFontOpenPattern(dpy, q); if (n) q = NULL; }
    if (q) FcPatternDestroy(q);
    FcCharSetDestroy(cs); FcPatternDestroy(p); return n;
}

static const Letra *letra(XftFont *f, uint32_t c)
{
    static Letra t[2048]; Letra *l = &t[(c * 2654435761u ^ (uint32_t)((uintptr_t)f >> 4) * 40503u) >> 21]; XGlyphInfo m;
    if (l->de == f && l->c == c) return l;
    XftFont *u = f; FT_UInt g = XftCharIndex(dpy, f, c);
    for (int i = 0; !g && i < nl_otras; i++) if (l_otras[i].de == f && (g = XftCharIndex(dpy, l_otras[i].f, c))) u = l_otras[i].f;
    if (!g && c != 0xFFFD && nl_otras < 48) { XftFont *n = otra_letra(f, c, "sans"); if (n) { l_otras[nl_otras].de = f; l_otras[nl_otras++].f = n; if ((g = XftCharIndex(dpy, n, c))) u = n; } }
    XftGlyphExtents(dpy, u, &g, 1, &m); *l = (Letra){ c, f, u, g, m.xOff }; return l;
}

/* mide el texto y, si xd no es NULL, lo dibuja con la base en y */
static int letras(XftDraw *xd, const XftColor *k, XftFont *f, int x, int y, const char *s, int n)
{
    XftGlyphFontSpec sp[128]; int ns = 0, x0 = x;
    while (n > 0) {
        FcChar32 c; int b = FcUtf8ToUcs4((const FcChar8 *)s, &c, n); if (b < 1) { c = 0xFFFD; b = 1; }         /* un nombre que no es UTF-8 */
        s += b; n -= b; if ((c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF) continue;
        const Letra *l = letra(f, c < 32 ? ' ' : c);
        if (xd) { sp[ns++] = (XftGlyphFontSpec){ l->f, l->g, (short)x, (short)y }; if (ns == 128) { XftDrawGlyphFontSpec(xd, k, sp, ns); ns = 0; } }
        x += l->an;
    }
    if (ns) XftDrawGlyphFontSpec(xd, k, sp, ns);
    return x - x0;
}
#endif
