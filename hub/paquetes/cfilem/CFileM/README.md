# CFileM

El administrador de archivos de CarlOS, y el que pone los iconos en el escritorio de CWM. Hecho desde cero en C con Xlib y Xft, sin GTK.

- Vista de iconos o de lista, miniaturas de imágenes y un icono distinto por tipo de archivo
- Copiar, mover, renombrar, papelera (con restaurar), comprimir y extraer
- Arrastrar y soltar entre ventanas y al escritorio; copiar y pegar con otros programas
- Buscar en la carpeta, ruta por pedazos, memorias USB (con `udisks2`)
- Toma los colores del tema de CWM

## Instalar

Necesita `libX11`, `libXft`, `libXrandr`, `libXext`, `fontconfig` y `gdk-pixbuf2`
(en Arch: `sudo pacman -S --needed libx11 libxft libxrandr libxext fontconfig gdk-pixbuf2 ttf-dejavu`).

    make && sudo make install

## Escritorio

CWM 0.8 o más nuevo lo arranca solo. Muestra lo que haya en `Escritorio` y en `Desktop`.
Para no tener iconos: `echo no > ~/.config/cwm/escritorio` y Reiniciar CWM.

Un acceso directo (`.desktop`) bajado de internet no se ejecuta sin preguntarte primero.

Los iconos de `iconos/` los dibuja `haz_iconos.py` con pygame. Licencia: GPL 2 o posterior.
