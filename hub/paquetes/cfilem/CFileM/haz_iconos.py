#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""haz_iconos.py - dibuja con pygame los iconos de carpetas y tipos de archivo (iconos/*.png). Solo hace falta si quieres cambiarlos."""
import math
import os
import struct
import zlib
os.environ.update(PYGAME_HIDE_SUPPORT_PROMPT="1", SDL_VIDEODRIVER="dummy")
import pygame  # noqa: E402
N, T = 512, 96
pygame.display.init(); pygame.font.init(); pygame.display.set_mode((1, 1), 0, 32)      # noqa: E702
NEG = pygame.font.Font(None, 150)
R, C, P, L = pygame.draw.rect, pygame.draw.circle, pygame.draw.polygon, pygame.draw.line
BL = (255, 255, 255)


def osc(c, k=.6):
    return tuple(int(v * k) for v in c)


def cla(c, k=.5):
    return tuple(int(v + (255 - v) * k) for v in c)


def nueva():
    return pygame.Surface((N, N), pygame.SRCALPHA, 32)


def grad(g, forma, a, b):               # rellena una forma con degradado de arriba a abajo
    m = nueva(); forma(m)               # noqa: E702
    d = pygame.Surface((1, N), pygame.SRCALPHA, 32)
    for y in range(N):
        d.set_at((0, y), tuple(int(a[i] + (b[i] - a[i]) * y / N) for i in range(3)) + (255,))
    m.blit(pygame.transform.scale(d, (N, N)), (0, 0), special_flags=pygame.BLEND_RGBA_MULT)
    g.blit(m, (0, 0))


def linea(g, c, a, b, w):
    L(g, c, a, b, w); C(g, c, a, w // 2); C(g, c, b, w // 2)       # noqa: E702


def carpeta(dib=None, c=(255, 200, 72)):
    g = nueva(); o = osc(c, .62)        # noqa: E702
    R(g, o, (24, 78, 214, 120), border_radius=34)
    R(g, osc(c, .85), (24, 122, 464, 326), border_radius=34)
    R(g, BL, (62, 106, 388, 120), border_radius=12)
    grad(g, lambda s: R(s, BL, (24, 176, 464, 272), border_radius=34), cla(c, .55), osc(c, .92))
    R(g, o, (24, 176, 464, 272), 11, border_radius=34)
    if dib:
        k = nueva(); dib(k, osc(c, .5)); g.blit(k, (0, 0))          # noqa: E702
    return g


def hoja(c, dib, banda=None):
    g = nueva(); b = osc(c, .7)         # noqa: E702
    f = [(84, 24), (322, 24), (428, 130), (428, 488), (84, 488)]
    grad(g, lambda s: P(s, BL, f), (255, 255, 255), (226, 233, 229))
    for i in range(5):
        linea(g, b, f[i], f[(i + 1) % 5], 12)
    P(g, cla(c, .55), [(322, 24), (428, 130), (322, 130)]); pygame.draw.lines(g, b, True, [(322, 24), (428, 130), (322, 130)], 10)         # noqa: E702
    if dib:
        dib(g, c)
    if banda:
        R(g, c, (40, 330, 344, 118), border_radius=22); R(g, b, (40, 330, 344, 118), 9, border_radius=22)      # noqa: E702
        t = NEG.render(banda, True, BL); k = min(1, 300 / t.get_width()); t = pygame.transform.smoothscale(t, (int(t.get_width() * k), int(t.get_height() * k)))      # noqa: E702
        g.blit(t, (212 - t.get_width() // 2, 392 - t.get_height() // 2))
    return g


def cain(g, x, y, r):
    for i in range(12):
        t = i / 11
        C(g, (int(60 + 154 * t), int(214 + 41 * t), int(70 - 70 * t)), (x + int(r * .07 * t), y - int(r * .07 * t)), int(r * (1 - .47 * t)))
    for d in (-.32, .4):
        C(g, (0, 0, 0), (x + int(r * d), y - int(r * .24)), max(2, int(r * .13)))


def rengl(g, y0, y1, c=(150, 164, 157), x1=370):
    for i, y in enumerate(range(y0, y1, 44)):
        linea(g, c, (136, y), (x1 if i % 3 != 2 else 290, y), 16)


def nota(g, c):
    linea(g, c, (222, 230), (222, 390), 20); linea(g, c, (344, 200), (344, 360), 20)       # noqa: E702
    P(g, c, [(212, 200), (354, 168), (354, 220), (212, 252)])
    pygame.draw.ellipse(g, c, (152, 358, 84, 64)); pygame.draw.ellipse(g, c, (274, 328, 84, 64))        # noqa: E702


def paisaje(g, x, y, w, h):
    s = pygame.Surface((w, h), pygame.SRCALPHA, 32); s.fill((126, 200, 246))       # noqa: E702
    C(s, (255, 214, 64), (w * 3 // 4, h // 3), h // 7)
    P(s, (64, 158, 92), [(0, h), (w // 3, h * 2 // 5), (w * 2 // 3, h)]); P(s, (40, 122, 70), [(w // 3, h), (w * 2 // 3, h // 2), (w, h * 4 // 5), (w, h)])       # noqa: E702
    g.blit(s, (x, y)); R(g, (70, 90, 80), (x, y, w, h), 9)          # noqa: E702


def play(g, x, y, r, c):
    C(g, c, (x, y), r); P(g, BL, [(x - r * 2 // 5, y - r // 2), (x - r * 2 // 5, y + r // 2), (x + r * 3 // 5, y)])          # noqa: E702


def flecha(g, c):
    linea(g, c, (256, 220), (256, 372), 34); P(g, c, [(174, 312), (338, 312), (256, 410)])          # noqa: E702


def casa(g, c):
    P(g, c, [(256, 206), (372, 310), (140, 310)]); R(g, c, (174, 300, 164, 110)); R(g, cla((255, 200, 72), .4), (232, 340, 48, 70))       # noqa: E702


def escri(g, c):
    R(g, c, (148, 224, 216, 142), border_radius=16); R(g, cla((255, 200, 72), .6), (166, 242, 180, 106)); R(g, c, (232, 362, 48, 30)); R(g, c, (190, 388, 132, 20), border_radius=8)      # noqa: E702


def engrane(g, x, y, r, c):
    for i in range(8):
        a = i * math.pi / 4; linea(g, c, (x, y), (x + int(math.cos(a) * r), y + int(math.sin(a) * r)), r // 3)      # noqa: E702
    C(g, c, (x, y), int(r * .76)); C(g, BL, (x, y), int(r * .32))        # noqa: E702


def codigo(g, c):
    pygame.draw.lines(g, c, False, [(206, 196), (136, 262), (206, 328)], 26); pygame.draw.lines(g, c, False, [(306, 196), (376, 262), (306, 328)], 26); linea(g, c, (282, 176), (230, 350), 18)       # noqa: E702


def terminal(g, c):
    R(g, (24, 32, 28), (124, 176, 264, 210), border_radius=22); pygame.draw.lines(g, (120, 240, 150), False, [(160, 222), (206, 262), (160, 302)], 20); R(g, (120, 240, 150), (222, 300, 90, 20), border_radius=8)      # noqa: E702


def tabla(g, c):
    R(g, c, (132, 180, 248, 220), border_radius=10)
    for j in range(4):
        for i in range(3):
            R(g, cla(c, .75) if j == 0 else BL, (144 + i * 77, 192 + j * 51, 69, 43))


def cierre(g, c):
    for i in range(9):
        R(g, (110, 120, 114), (232 + (i % 2) * 26, 30 + i * 28, 26, 22), border_radius=5)
    R(g, c, (226, 282, 64, 92), border_radius=16); R(g, BL, (244, 326, 28, 32), border_radius=8)        # noqa: E702


def caja():
    g = nueva(); c = (206, 150, 84)     # noqa: E702
    P(g, cla(c, .35), [(256, 40), (468, 138), (256, 240), (44, 138)])
    P(g, c, [(44, 138), (256, 240), (256, 476), (44, 370)]); P(g, osc(c, .8), [(468, 138), (256, 240), (256, 476), (468, 370)])        # noqa: E702
    P(g, cla(c, .7), [(150, 89), (194, 69), (406, 167), (406, 230), (362, 252), (362, 190)])
    pygame.draw.lines(g, osc(c, .5), True, [(256, 40), (468, 138), (468, 370), (256, 476), (44, 370), (44, 138)], 12)
    pygame.draw.lines(g, osc(c, .5), False, [(44, 138), (256, 240), (468, 138)], 10); L(g, osc(c, .5), (256, 240), (256, 476), 10)        # noqa: E702
    cain(g, 150, 316, 66)
    return g


def disco_cd():
    g = nueva()
    for i in range(230, 60, -1):
        h = pygame.Color(0); h.hsva = ((i * 2.2) % 360, 22, 92, 100); C(g, h, (256, 256), i)       # noqa: E702
    for a in (.6, 3.7):
        P(g, (255, 255, 255, 255), [(256, 256), (256 + 226 * math.cos(a), 256 + 226 * math.sin(a)), (256 + 226 * math.cos(a + .35), 256 + 226 * math.sin(a + .35))])
    C(g, (100, 112, 106), (256, 256), 234, 11); C(g, (190, 200, 195), (256, 256), 78); C(g, (100, 112, 106), (256, 256), 78, 8); C(g, (0, 0, 0, 0), (256, 256), 34)        # noqa: E702
    return g


def disco():
    g = nueva(); c = (150, 162, 156)    # noqa: E702
    grad(g, lambda s: P(s, BL, [(96, 110), (416, 110), (484, 270), (28, 270)]), (244, 248, 246), (176, 188, 182))
    grad(g, lambda s: R(s, BL, (28, 262, 456, 152), border_radius=30), (190, 200, 195), (120, 132, 126))
    R(g, osc(c), (28, 262, 456, 152), 11, border_radius=30); pygame.draw.lines(g, osc(c), False, [(34, 270), (96, 110), (416, 110), (478, 270)], 11)        # noqa: E702
    C(g, (90, 226, 120), (418, 338), 22); C(g, osc(c), (418, 338), 22, 6); linea(g, osc(c), (84, 338), (250, 338), 18)        # noqa: E702
    return g


def usb():
    g = nueva(); c = (58, 142, 214)     # noqa: E702
    R(g, (206, 214, 210), (176, 26, 160, 130), border_radius=10); R(g, (90, 102, 96), (176, 26, 160, 130), 11, border_radius=10)       # noqa: E702
    for x in (208, 272):
        R(g, (90, 102, 96), (x, 64, 34, 40))
    grad(g, lambda s: R(s, BL, (126, 146, 260, 340), border_radius=44), cla(c, .35), c)
    R(g, osc(c), (126, 146, 260, 340), 11, border_radius=44); cain(g, 256, 322, 78)      # noqa: E702
    return g


def papelera(llena):
    g = nueva(); c = (120, 176, 148)    # noqa: E702
    if llena:
        for x, y, r in ((186, 112, 56), (272, 88, 66), (336, 124, 50)):
            C(g, (246, 248, 247), (x, y), r); C(g, (140, 152, 146), (x, y), r, 9); L(g, (140, 152, 146), (x - 20, y - 14), (x + 14, y + 6), 8)       # noqa: E702
    grad(g, lambda s: P(s, BL, [(92, 150), (420, 150), (384, 486), (128, 486)]), cla(c, .5), c)
    for x in (188, 256, 324):
        linea(g, osc(c, .75), (x, 214), (256 + (x - 256) * 85 // 100, 430), 18)
    pygame.draw.lines(g, osc(c), True, [(92, 150), (420, 150), (384, 486), (128, 486)], 13)
    R(g, cla(c, .3), (66, 128, 380, 50), border_radius=22); R(g, osc(c), (66, 128, 380, 50), 11, border_radius=22)       # noqa: E702
    if not llena:
        R(g, osc(c), (206, 86, 100, 50), 13, border_radius=18)
    return g


def programa():
    g = nueva(); c = (74, 150, 104)     # noqa: E702
    grad(g, lambda s: R(s, BL, (28, 66, 456, 380), border_radius=34), (252, 254, 253), (220, 230, 224))
    grad(g, lambda s: R(s, BL, (28, 66, 456, 88), border_top_left_radius=34, border_top_right_radius=34), cla(c, .3), c)
    R(g, osc(c), (28, 66, 456, 380), 12, border_radius=34); engrane(g, 256, 300, 112, c)       # noqa: E702
    for i, k in enumerate(((255, 96, 88), (255, 196, 60), (96, 214, 110))):
        C(g, k, (80 + i * 52, 110), 18)
    return g


def roto(g, c):
    linea(g, (214, 60, 52), (180, 220), (332, 372), 36); linea(g, (214, 60, 52), (332, 220), (180, 372), 36)         # noqa: E702


def enlace():                           # se pone en la esquina
    g = nueva(); R(g, BL, (16, 16, 480, 480), border_radius=90); R(g, (60, 76, 68), (16, 16, 480, 480), 36, border_radius=90)       # noqa: E702
    linea(g, (40, 110, 200), (150, 370), (300, 220), 70); P(g, (40, 110, 200), [(180, 110), (402, 110), (402, 332)])         # noqa: E702
    return g


def candado():
    g = nueva(); C(g, (110, 90, 30), (256, 190), 120, 50); R(g, (250, 196, 60), (90, 200, 332, 270), border_radius=50); R(g, (110, 90, 30), (90, 200, 332, 270), 26, border_radius=50); C(g, (110, 90, 30), (256, 330), 42)       # noqa: E702
    return g


GR = (110, 128, 119)
TODOS = {
    "carpeta": carpeta(), "inicio": carpeta(casa), "escritorio": carpeta(escri), "descargas": carpeta(flecha),
    "documentos": carpeta(lambda g, c: [linea(g, c, (164, y), (348 if y < 350 else 280, y), 22) for y in (236, 290, 344, 398)]),
    "musica": carpeta(nota), "imagenes": carpeta(lambda g, c: paisaje(g, 150, 220, 212, 176)), "videos": carpeta(lambda g, c: play(g, 256, 314, 92, c)),
    "archivo": hoja(GR, lambda g, c: rengl(g, 190, 420)), "texto": hoja((92, 130, 160), lambda g, c: rengl(g, 180, 330), "TXT"),
    "codigo": hoja((66, 110, 190), codigo), "script": hoja((52, 140, 84), terminal), "imagen": hoja((44, 150, 160), lambda g, c: paisaje(g, 120, 176, 272, 220)),
    "audio": hoja((196, 80, 170), nota), "video": hoja((214, 84, 60), lambda g, c: play(g, 256, 300, 104, c)), "pdf": hoja((206, 44, 40), lambda g, c: rengl(g, 180, 310), "PDF"),
    "comprimido": hoja((190, 140, 40), cierre), "documento": hoja((44, 104, 200), lambda g, c: rengl(g, 180, 310, cla(c, .4)), "DOC"), "hoja": hoja((36, 146, 84), tabla),
    "presentacion": hoja((226, 116, 36), lambda g, c: (R(g, c, (132, 190, 248, 170), border_radius=12), R(g, BL, (150, 208, 212, 134)), [R(g, cla(c, .3), (176 + i * 58, 316 - k, 40, k)) for i, k in enumerate((40, 90, 66))], linea(g, c, (256, 360), (256, 420), 16))),
    "web": hoja((40, 134, 206), lambda g, c: (C(g, cla(c, .7), (256, 298), 108), C(g, c, (256, 298), 108, 14), pygame.draw.ellipse(g, c, (204, 190, 104, 216), 12), L(g, c, (150, 298), (362, 298), 12), L(g, c, (166, 246), (346, 246), 10), L(g, c, (166, 350), (346, 350), 10))),
    "letra": hoja((120, 84, 190), lambda g, c: g.blit(pygame.transform.smoothscale(pygame.font.Font(None, 330).render("Aa", True, c), (250, 200)), (130, 194))),
    "ajustes": hoja((120, 130, 126), lambda g, c: engrane(g, 256, 306, 104, c)), "roto": hoja(GR, roto),
    "programa": programa(), "paquete": caja(), "iso": disco_cd(), "disco": disco(), "usb": usb(), "papelera": papelera(0), "papelera-llena": papelera(1), "enlace": enlace(), "candado": candado(),
}


def png(s, n, ruta):
    r = pygame.image.tostring(pygame.transform.smoothscale(s, (n, n)), "RGBA")
    k = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))      # noqa: E731
    z = zlib.compress(b"".join(b"\0" + r[y * n * 4:(y + 1) * n * 4] for y in range(n)), 9)
    open(ruta, "wb").write(b"\x89PNG\r\n\x1a\n" + k(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)) + k(b"IDAT", z) + k(b"IEND", b""))


if __name__ == "__main__":
    os.makedirs("iconos", exist_ok=True)
    for nom, sup in TODOS.items():
        png(sup, T, "iconos/%s.png" % nom)
    print(len(TODOS), "iconos")
