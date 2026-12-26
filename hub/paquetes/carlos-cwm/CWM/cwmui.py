# SPDX-License-Identifier: GPL-2.0-or-later
"""Piezas que comparten las ventanas de CWM (cwm-pantallas y cwm-fondos): letra, botones y listas con pygame."""
import os
import struct
import sys
import zlib

FONDO, TEXTO, GRIS, LINEA, VERDE, BLANCO = (244, 247, 242), (28, 42, 34), (110, 124, 116), (200, 212, 204), (34, 128, 72), (255, 255, 255)


class Letra:
    """Letra horneada (letra.bin): no depende de que pygame traiga SDL_ttf."""
    def __init__(s, pg):
        s.pg, s.t, s.cache = pg, [], {}
        aqui = os.path.dirname(os.path.realpath(__file__))
        ruta = next((p for p in (aqui + "/letra.bin", "/usr/share/cwm/letra.bin", aqui + "/../share/cwm/letra.bin") if os.path.isfile(p)), None)
        if not ruta:
            sys.exit("CWM: falta letra.bin (reinstala CWM)")
        d, p = zlib.decompress(open(ruta, "rb").read()), 5
        for _ in range(d[4]):
            alto, _asc, n = struct.unpack_from("<BBH", d, p)
            p, g = p + 4, {}
            for _ in range(n):
                cp, adv, w, h, dx, dy = struct.unpack_from("<IBBBbB", d, p)
                p += 9
                g[chr(cp)] = (adv, w, h, dx, dy, d[p:p + w * h])
                p += w * h
            s.t.append((alto, g))

    def ancho(s, i, txt):
        g = s.t[i][1]
        return sum(g.get(c, g.get("?", (0,)))[0] for c in txt)

    def pinta(s, sup, i, x, y, txt, col, ali=0, maxw=0):
        alto, g = s.t[i]
        if maxw and s.ancho(i, txt) > maxw:
            while txt and s.ancho(i, txt + "…") > maxw:
                txt = txt[:-1]
            txt += "…"
        x -= [0, s.ancho(i, txt) // 2, s.ancho(i, txt)][ali]
        for c in txt:
            adv, w, h, dx, dy, a = g.get(c) or g["?"]
            if w:
                k = (i, c, col)
                if k not in s.cache:
                    px = bytearray(bytes(col + (0,)) * (w * h))
                    px[3::4] = a
                    s.cache[k] = s.pg.image.frombuffer(bytes(px), (w, h), "RGBA").convert_alpha()
                sup.blit(s.cache[k], (x + dx, y + dy))
            x += adv


class Ventana:
    def __init__(s, titulo, clase, tam):
        os.environ.setdefault("PYGAME_HIDE_SUPPORT_PROMPT", "1")
        os.environ["SDL_VIDEO_X11_WMCLASS"] = clase
        import pygame
        s.pg, s.tam = pygame, tam
        pygame.display.init()
        s.scr = pygame.display.set_mode(tam)
        pygame.display.set_caption(titulo)
        s.L = Letra(pygame)
        s.zonas, s.lista, s.mouse = [], None, (-1, -1)

    def boton(s, r, txt, fn, fuerte=False, activo=True):
        r = s.pg.Rect(r)
        enc = r.collidepoint(s.mouse) and activo and not s.lista
        col = VERDE if fuerte else BLANCO
        if enc:
            col = (44, 150, 88) if fuerte else (228, 240, 232)
        s.pg.draw.rect(s.scr, col if activo else (232, 236, 232), r, border_radius=6)
        s.pg.draw.rect(s.scr, VERDE if fuerte else LINEA, r, 1, border_radius=6)
        s.L.pinta(s.scr, 1 if fuerte else 0, r.centerx, r.centery - 8, txt, BLANCO if fuerte else TEXTO if activo else GRIS, 1, r.w - 12)
        if activo:
            s.zonas.append((r, fn))

    def opcion(s, x, y, w, titulo, valor, opciones, fn, activo=True):
        """opciones: [(texto, valor)]"""
        s.L.pinta(s.scr, 0, x, y + 6, titulo, TEXTO if activo else GRIS)
        r = s.pg.Rect(x + 128, y, w - 128, 27)
        txt = next((t for t, v in opciones if v == valor), str(valor))
        s.boton(r, txt, lambda: s.abre(r, opciones, valor, fn), activo=activo)
        s.pg.draw.polygon(s.scr, GRIS, [(r.right - 16, r.y + 11), (r.right - 8, r.y + 11), (r.right - 12, r.y + 16)])

    def abre(s, r, opciones, valor, fn):
        n = min(len(opciones), 9)
        alto = n * 24 + 4
        y = r.bottom + 2 if r.bottom + 2 + alto < s.tam[1] else r.y - alto - 2
        i = next((k for k, o in enumerate(opciones) if o[1] == valor), 0)
        s.lista = dict(r=s.pg.Rect(r.x, y, r.w, alto), ops=opciones, val=valor, fn=fn, n=n, sc=max(0, min(i - n // 2, len(opciones) - n)))

    def dibuja_lista(s):
        if not s.lista:
            return
        pg, scr, q = s.pg, s.scr, s.lista
        pg.draw.rect(scr, BLANCO, q["r"], border_radius=4)
        pg.draw.rect(scr, VERDE, q["r"], 1, border_radius=4)
        for i in range(q["n"]):
            t, v = q["ops"][q["sc"] + i]
            r = pg.Rect(q["r"].x + 2, q["r"].y + 2 + i * 24, q["r"].w - 4, 24)
            enc = r.collidepoint(s.mouse)
            if enc:
                pg.draw.rect(scr, VERDE, r, border_radius=3)
            s.L.pinta(scr, 1 if v == q["val"] else 0, r.x + 10, r.y + 4, t, BLANCO if enc else TEXTO, 0, r.w - 20)
        if len(q["ops"]) > q["n"]:
            hb = max(14, q["r"].h * q["n"] // len(q["ops"]))
            yb = q["r"].y + (q["r"].h - hb) * q["sc"] // (len(q["ops"]) - q["n"])
            pg.draw.rect(scr, LINEA, (q["r"].right - 6, yb, 4, hb), border_radius=2)

    def clic_lista(s, p):
        """True si el clic era para la lista desplegada."""
        if not s.lista:
            return False
        q, s.lista = s.lista, None
        if q["r"].collidepoint(p):
            i = q["sc"] + min(q["n"] - 1, max(0, (p[1] - q["r"].y - 2) // 24))
            q["fn"](q["ops"][i][1])
        return True

    def clic_zonas(s, p):
        for r, fn in reversed(s.zonas):
            if r.collidepoint(p):
                fn()
                return True
        return False

    def rueda(s, dy):
        q = s.lista
        q["sc"] = max(0, min(q["sc"] - dy, len(q["ops"]) - q["n"]))
