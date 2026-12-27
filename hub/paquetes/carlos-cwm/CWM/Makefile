# CWM - CarlOS Window Manager
CC      ?= cc
CFLAGS  ?= -O2 -Wall
PREFIX  ?= /usr
DESTDIR ?=
PALETA  ?= auto
XFT     := $(shell pkg-config --cflags xft gdk-pixbuf-2.0)
PIX     := $(shell pkg-config --libs gdk-pixbuf-2.0)

all: cwm cwm-fondo tema/tema/tema.conf

# el tema se dibuja al compilar, con tu usuario: asi sudo no necesita pygame
tema/tema/tema.conf: cwm-tema cain.png cain-navidad.png
	./cwm-tema --salida tema/tema

cwm: cwm.c apps.c apps.h letras.h
	$(CC) $(CFLAGS) $(XFT) -o $@ cwm.c apps.c -lX11 -lXft -lfontconfig -lXrender -lXrandr -lXext $(PIX)

cwm-fondo: cwm-fondo.c
	$(CC) $(CFLAGS) -O3 -ffast-math $(XFT) -o $@ cwm-fondo.c -lX11 -lXext -lXinerama $(PIX) -lm

# lo abre en una ventana aparte, sin tocar tu escritorio (necesita Xephyr y pygame)
probar: all
	./cwm-tema --paleta $(PALETA) --salida ./tema-prueba
	Xephyr :7 -screen 1280x720 & x=$$!; sleep 1; PATH="$$PWD:$$PATH" CWM_TEMA="$$PWD/tema-prueba" cwm -display :7; kill $$x

install: all
	install -Dm755 cwm $(DESTDIR)$(PREFIX)/bin/cwm
	install -Dm755 cwm-fondo $(DESTDIR)$(PREFIX)/bin/cwm-fondo
	install -Dm755 cwm-tema $(DESTDIR)$(PREFIX)/bin/cwm-tema
	install -Dm755 cwm-pantallas $(DESTDIR)$(PREFIX)/bin/cwm-pantallas
	install -Dm755 cwm-fondos $(DESTDIR)$(PREFIX)/bin/cwm-fondos
	install -Dm755 cwm-color $(DESTDIR)$(PREFIX)/bin/cwm-color
	install -Dm755 cwm-energia $(DESTDIR)$(PREFIX)/bin/cwm-energia
	install -Dm755 cwm-session $(DESTDIR)$(PREFIX)/bin/cwm-session
	install -Dm644 cwm.desktop $(DESTDIR)/usr/share/xsessions/cwm.desktop
	install -Dm644 cwmui.py $(DESTDIR)$(PREFIX)/share/cwm/cwmui.py
	install -Dm644 letra.bin $(DESTDIR)$(PREFIX)/share/cwm/letra.bin
	install -Dm644 cain.png $(DESTDIR)$(PREFIX)/share/cwm/cain.png
	install -Dm644 cain-navidad.png $(DESTDIR)$(PREFIX)/share/cwm/cain-navidad.png
	cp -r tema/tema tema/tema-navidad $(DESTDIR)$(PREFIX)/share/cwm/
	chmod -R u=rwX,go=rX $(DESTDIR)$(PREFIX)/share/cwm

uninstall:
	rm -f $(addprefix $(DESTDIR)$(PREFIX)/bin/,cwm cwm-fondo cwm-tema cwm-pantallas cwm-fondos cwm-color cwm-energia cwm-session) $(DESTDIR)/usr/share/xsessions/cwm.desktop
	rm -rf $(DESTDIR)$(PREFIX)/share/cwm

clean:
	rm -rf cwm cwm-fondo tema tema-prueba tema-prueba-navidad

.PHONY: all probar install uninstall clean
