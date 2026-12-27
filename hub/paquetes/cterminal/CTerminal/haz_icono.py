#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""haz_icono.py - dibuja con pygame el icono (icono.png e icono.h). Solo hace falta si quieres cambiarlo."""
import os
import struct
import sys
import zlib
os.environ.update(PYGAME_HIDE_SUPPORT_PROMPT="1", SDL_VIDEODRIVER="dummy")
import pygame  # noqa: E402
N = 512


def base(a, b):
    g = pygame.Surface((N, N), pygame.SRCALPHA, 32)
    pygame.draw.rect(g, (255, 255, 255), (12, 12, N - 24, N - 24), border_radius=100)
    d = pygame.Surface((1, N), 0, 32)
    for y in range(N):
        d.set_at((0, y), tuple(int(a[i] + (b[i] - a[i]) * y / N) for i in range(3)))
    g.blit(pygame.transform.scale(d, (N, N)), (0, 0), special_flags=pygame.BLEND_RGB_MULT)
    pygame.draw.rect(g, tuple(int(c * .6) for c in b), (12, 12, N - 24, N - 24), 11, border_radius=100)
    return g


def cterminal():                        # Cain asomado adentro de una terminal, con su cursor
    g = base((70, 82, 76), (18, 24, 21))
    v = (120, 240, 150)
    pygame.draw.lines(g, v, False, [(84, 104), (156, 164), (84, 224)], 32)
    pygame.draw.rect(g, v, (190, 204, 120, 30), border_radius=10)
    for i in range(12):
        t = i / 11
        pygame.draw.circle(g, (int(60 + 154 * t), int(214 + 41 * t), int(70 - 70 * t)), (330 + int(6 * t), 356 - int(6 * t)), 104 - i * 4)
    for x in (300, 370):
        pygame.draw.circle(g, (0, 0, 0), (x, 330), 13)
    return g


def cfilem():                           # una carpeta con la cara de Cain
    g = pygame.Surface((N, N), pygame.SRCALPHA, 32)
    osc = (178, 118, 16)
    pygame.draw.rect(g, osc, (28, 92, 214, 112), border_radius=36)
    pygame.draw.rect(g, (226, 160, 34), (28, 134, 456, 298), border_radius=36)
    pygame.draw.rect(g, (255, 255, 255), (70, 118, 372, 112), border_radius=12)
    pygame.draw.rect(g, (255, 206, 84), (28, 186, 456, 246), border_radius=36)
    pygame.draw.rect(g, osc, (28, 186, 456, 246), 11, border_radius=36)
    for i in range(12):
        t = i / 11
        pygame.draw.circle(g, (int(60 + 154 * t), int(214 + 41 * t), int(70 - 70 * t)), (254 + int(6 * t), 314 - int(6 * t)), 92 - i * 4)
    for x in (226, 292):
        pygame.draw.circle(g, (0, 0, 0), (x, 294), 12)
    return g


pygame.display.init()
pygame.display.set_mode((1, 1), 0, 32)
s = globals()[sys.argv[1]]()
c = pygame.transform.smoothscale(s, (48, 48))
b = pygame.image.tostring(c, "RGBA")
with open("icono.h", "w") as f:
    f.write("/* generado por haz_icono.py */\n#define ICONO_W 48\n#define ICONO_H 48\nstatic const unsigned long icono_px[48 * 48] = {\n")
    p = ["0x%02x%02x%02x%02x" % (b[i + 3], b[i], b[i + 1], b[i + 2]) for i in range(0, len(b), 4)]
    for i in range(0, len(p), 12):
        f.write("    " + ", ".join(p[i:i + 12]) + ",\n")
    f.write("};\n")
n = 128
r = pygame.image.tostring(pygame.transform.smoothscale(s, (n, n)), "RGBA")
z = zlib.compress(b"".join(b"\0" + r[y * n * 4:(y + 1) * n * 4] for y in range(n)), 9)
k = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))      # noqa: E731
open("icono.png", "wb").write(b"\x89PNG\r\n\x1a\n" + k(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)) + k(b"IDAT", z) + k(b"IEND", b""))
