# CTerminal - la terminal de CarlOS
CC      ?= cc
CFLAGS  ?= -O2 -Wall
PREFIX  ?= /usr
DESTDIR ?=

cterminal: cterminal.c ajustes.h cui.h letras.h icono.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags xft) -o $@ cterminal.c -lX11 $(shell pkg-config --libs xft fontconfig) -lutil

install: cterminal
	install -Dm755 cterminal $(DESTDIR)$(PREFIX)/bin/cterminal
	install -Dm644 icono.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/128x128/apps/cterminal.png
	install -Dm644 cterminal.desktop $(DESTDIR)$(PREFIX)/share/applications/cterminal.desktop
	install -Dm644 config.ejemplo $(DESTDIR)$(PREFIX)/share/cterminal/config.ejemplo

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/cterminal $(DESTDIR)$(PREFIX)/share/icons/hicolor/128x128/apps/cterminal.png $(DESTDIR)$(PREFIX)/share/applications/cterminal.desktop $(DESTDIR)$(PREFIX)/share/cterminal/config.ejemplo

clean:
	rm -f cterminal

.PHONY: install uninstall clean
