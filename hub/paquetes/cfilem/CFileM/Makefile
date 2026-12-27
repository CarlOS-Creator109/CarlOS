# CFileM - el administrador de archivos de CarlOS
CC      ?= cc
CFLAGS  ?= -O2 -Wall
GRANDES  = -D_FILE_OFFSET_BITS=64 -D_TIME_BITS=64        # en 32 bits: archivos de mas de 2 GB y fechas despues de 2038
PREFIX  ?= /usr
DESTDIR ?=
LIBS     = xft fontconfig xrandr xext gdk-pixbuf-2.0

cfilem: cfilem.c cui.h letras.h dibujo.h obra.h tipos.h arrastra.h ventana.h escritorio.h icono.h
	$(CC) $(CFLAGS) $(GRANDES) $(shell pkg-config --cflags $(LIBS)) -o $@ cfilem.c -lX11 $(shell pkg-config --libs $(LIBS))

install: cfilem
	install -Dm755 cfilem $(DESTDIR)$(PREFIX)/bin/cfilem
	install -d $(DESTDIR)$(PREFIX)/share/cfilem/iconos
	install -m644 iconos/*.png $(DESTDIR)$(PREFIX)/share/cfilem/iconos/
	install -Dm644 icono.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/128x128/apps/cfilem.png
	install -Dm644 cfilem.desktop $(DESTDIR)$(PREFIX)/share/applications/cfilem.desktop

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/cfilem $(DESTDIR)$(PREFIX)/share/icons/hicolor/128x128/apps/cfilem.png $(DESTDIR)$(PREFIX)/share/applications/cfilem.desktop
	rm -rf $(DESTDIR)$(PREFIX)/share/cfilem

clean:
	rm -f cfilem

.PHONY: install uninstall clean
