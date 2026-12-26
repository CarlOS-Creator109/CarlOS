#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Servidor del repo externo de CarlOS para Render. Sin dependencias.

    GitHub (almacen) -> Render (esto) -> cpkgs -> CarlOS

Cada .cpk se trae de GitHub y se pasa a cpkgs conforme llega: no se guarda nada en Render. Tampoco conoce la llave privada;
si alguien se metiera aqui no podria cambiar un paquete, porque cpkgs revisa tu firma.

  /repo.cpkrepo         indice firmado (lo que pide cpkgs -Sy); /repo-i686.cpkrepo es el de CarlOS 32
  /NOMBRE-VER_REL.cpk   el paquete, traido de GitHub; solo los que estan en el indice
  /llave.pem            llave publica
  /                     la lista, para verla en el navegador
  /health               para Render

Variables: GH_REPO (usuario/repo), GH_TAG (paquetes), CACHE_TTL (120 segundos), ORIGEN (otra direccion, para pruebas), PORT,
PASAR (no = mandar a cpkgs directo a GitHub, por si se acaba la cuota de trafico de Render)
"""
import base64
import html
import json
import os
import threading
import time
import urllib.parse
import urllib.request
from http.client import HTTPException
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

AQUI = os.path.dirname(os.path.realpath(__file__))
GH = os.environ.get("GH_REPO", "CarlOS-Creator109/CarlOS").strip("/")
ORIGEN = os.environ.get("ORIGEN", "https://github.com/%s/releases/download/%s" % (GH, os.environ.get("GH_TAG", "paquetes"))).rstrip("/")
TTL = float(os.environ.get("CACHE_TTL", "120"))
MAXIMO = 32 << 20
PASAR = os.environ.get("PASAR", "si").lower() not in ("no", "0")


def lee(n):
    try:
        with open(os.path.join(AQUI, n), "rb") as f:
            return f.read()
    except OSError:
        return b""


LLAVE, CAIN = lee("llave-publica.pem"), base64.b64encode(lee("cain.png")).decode()


class Indice:
    def __init__(self, nombre):
        self.nombre = nombre
        self.candado, self.bytes, self.info, self.archivos, self.hora, self.error = threading.Lock(), b"", {}, {}, 0.0, ""

    def dame(self):
        with self.candado:
            if time.time() - self.hora > TTL:
                self.hora = time.time()             # si GitHub falla no insistir en cada visita: se sirve lo ultimo bueno
                try:
                    r = urllib.request.Request(ORIGEN + "/" + self.nombre, headers={"User-Agent": "carlos-paquetes"})
                    with urllib.request.urlopen(r, timeout=20) as f:
                        b = f.read(MAXIMO + 1)
                    cab, _, cuerpo = b.partition(b"\n")
                    if len(b) > MAXIMO or not cab.startswith(b"CPKREPO1 "):
                        raise ValueError("eso no es un indice de cpkgs")
                    d = json.loads(cuerpo)
                    arch = {"%s.%s.cpk" % (p["pkgver"], p["architecture"]): n for n, p in d["paquetes"].items()}
                    self.bytes, self.info, self.archivos, self.error = b, d, arch, ""
                except Exception as e:              # noqa: BLE001
                    self.error = "%s: %s" % (type(e).__name__, e)
                    print(self.nombre + ":", self.error, flush=True)
            return self


IDX, IDX32 = Indice("repo.cpkrepo"), Indice("repo-i686.cpkrepo")

PAGINA = """<!doctype html><html lang=es><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>Paquetes de CarlOS</title><link rel=icon href="data:image/png;base64,%(cain)s"><style>
:root{color-scheme:light dark;--f:#f4f7f2;--t:#1c2a22;--g:#5f6e66;--l:#cdd7d0;--v:#22804a;--c:#fff}
@media(prefers-color-scheme:dark){:root{--f:#151b18;--t:#e4ece7;--g:#9aa9a0;--l:#33403a;--v:#5cc882;--c:#1d2521}}
body{font:16px/1.5 system-ui,sans-serif;background:var(--f);color:var(--t);max-width:820px;margin:0 auto;padding:28px 18px}
header{display:flex;gap:16px;align-items:center}h1{margin:0;font-size:1.7rem}p{margin:.4em 0}.g{color:var(--g)}
pre{background:var(--c);border:1px solid var(--l);border-radius:8px;padding:12px;overflow-x:auto}
input{font:inherit;width:100%%;box-sizing:border-box;padding:10px 12px;border:1px solid var(--l);border-radius:8px;background:var(--c);color:inherit;margin:18px 0 6px}
article{border-top:1px solid var(--l);padding:12px 0}article b{color:var(--v)}code{font-size:.92em}</style>
<header><img src="data:image/png;base64,%(cain)s" alt="Cain" width=64><div><h1>Paquetes de CarlOS</h1><p class=g>Repo externo <b>%(nombre)s</b>, %(n)d paquetes. Cain los cuida.</p></div></header>
%(error)s<input id=q placeholder="Buscar" aria-label="Buscar paquete"><main>%(filas)s</main>
<h2>Usarlo en CarlOS</h2><pre>sudo cpkgs -Sy NOMBRE</pre>
<p>Si tu CarlOS es anterior a este repo, agrega esto en <code>/etc/cpkgs/cpkgs.conf</code>, antes de la línea de <code>void</code> (necesita cpkgs 0.2):</p>
<pre>repo %(nombre)s %(url)s %(nombre)s.pem cpk
espejo %(nombre)s %(origen)s</pre><p>y guarda <a href=/llave.pem>la llave pública</a> en <code>/usr/share/cpkgs/keys/%(nombre)s.pem</code>.</p>
<script>q.oninput=()=>{const t=q.value.toLowerCase();document.querySelectorAll('article').forEach(a=>a.hidden=!a.textContent.toLowerCase().includes(t))}</script></html>"""


def pagina(i, i32, url):
    con32 = i32.info.get("paquetes", {})
    e, filas = html.escape, []
    for n, p in sorted({**con32, **i.info.get("paquetes", {})}.items()):
        v = p["pkgver"][len(n) + 1:]
        lic = " · " + e(p["license"]) if p.get("license") else ""
        filas.append("<article><b>%s</b> %s<p>%s</p><p class=g><code>sudo cpkgs -S %s</code> · %.1f MB%s%s</p></article>"
                     % (e(n), e(v), e(p.get("short_desc", "")), e(n), p.get("filename-size", 0) / 1e6, lic,
                        "" if n not in con32 else " · 32 bits" if n not in i.info.get("paquetes", {}) else " · 64 y 32 bits"))
    err = "<p><b>GitHub no contestó bien:</b> %s</p>" % e(i.error) if i.error else ""
    return (PAGINA % dict(cain=CAIN, nombre=e(i.info.get("nombre", "extra")), n=len(filas), error=err, url=e(url), origen=e(ORIGEN),
                          filas="".join(filas) or "<p class=g>Todavía no hay paquetes publicados.</p>")).encode()


class H(BaseHTTPRequestHandler):
    server_version, protocol_version = "carlos-paquetes/1", "HTTP/1.1"

    def log_message(self, f, *a):
        print(f % a, flush=True)

    def manda(self, cod, cuerpo=b"", tipo="text/plain; charset=utf-8", **cab):
        self.send_response(cod)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(cuerpo)))
        self.send_header("X-Content-Type-Options", "nosniff")
        for k, v in cab.items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(cuerpo)

    def paquete(self, arch, p):
        url, tam, tipo = ORIGEN + "/" + urllib.parse.quote(arch), p.get("filename-size"), "application/octet-stream"
        if not PASAR:
            return self.manda(302, Location=url)
        try:
            g = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "carlos-paquetes"}), timeout=30)
        except OSError as e:
            print("paquete %s: %s" % (arch, e), flush=True)
            return self.manda(502, ("GitHub no me dio %s: %s\n" % (arch, e)).encode())
        with g:
            tam = g.headers.get("Content-Length") or tam
            self.send_response(200)
            self.send_header("Content-Type", tipo)
            if tam:
                self.send_header("Content-Length", str(tam))
            self.send_header("Connection", "close")     # si GitHub se corta a medias, cpkgs ve que falta y reintenta
            self.end_headers()
            self.close_connection = True
            if self.command == "HEAD":
                return
            try:
                while True:
                    b = g.read(1 << 16)
                    if not b:
                        break
                    self.wfile.write(b)
            except (OSError, HTTPException) as e:
                print("paquete %s a medias: %s" % (arch, e), flush=True)

    def do_GET(self):
        r = urllib.parse.unquote(self.path.split("?", 1)[0])
        if r == "/health":
            return self.manda(200, b"ok\n")
        if r == "/llave.pem":
            return self.manda(200 if LLAVE else 404, LLAVE or b"falta llave-publica.pem\n", "application/x-pem-file")
        i = IDX32.dame() if r == "/repo-i686.cpkrepo" or r.endswith(".i686.cpk") else IDX.dame()
        if r in ("/repo.cpkrepo", "/repo-i686.cpkrepo"):
            if not i.bytes:
                return self.manda(503, ("no pude leer GitHub: %s\n" % i.error).encode())
            return self.manda(200, i.bytes, "application/octet-stream")
        if r[1:] in i.archivos:
            return self.paquete(r[1:], i.info["paquetes"][i.archivos[r[1:]]])
        if r == "/":
            prot = self.headers.get("X-Forwarded-Proto", "http").split(",")[0]
            return self.manda(200, pagina(i, IDX32.dame(), "%s://%s" % (prot, self.headers.get("Host", "TU-SERVIDOR"))), "text/html; charset=utf-8")
        self.manda(404, "eso no está en el repo\n".encode())

    do_HEAD = do_GET


if __name__ == "__main__":
    puerto = int(os.environ.get("PORT", "8080"))
    print("sirviendo %s en el puerto %d" % (ORIGEN, puerto), flush=True)
    ThreadingHTTPServer(("0.0.0.0", puerto), H).serve_forever()
