# CTerminal

La terminal de CarlOS. Está hecha desde cero en C con Xlib y Xft: sin GTK ni VTE.

- Barra de menús (Archivo, Editar, Pestañas, Ayuda) y pestañas
- Colores de 16, 256 y 24 bits; negrita, cursiva, subrayado y tachado
- Historial de 5000 renglones, copiar y pegar, zoom con `Ctrl +` y `Ctrl -`
- Mouse dentro de vim, tmux, htop y parecidos
- Toma los colores del tema de CWM (verde, rojo de Navidad, naranja en 32 bits o el que elijas)
- Preferencias (`Ctrl+Shift+P`): selector de colores, 8 esquemas, tipo y tamaño de letra, cursor e historial, con vista en vivo
- Avisa antes de cerrar si hay un programa corriendo

## Instalar

Necesita `libX11`, `libXft` y `fontconfig` (en Arch: `sudo pacman -S --needed libx11 libxft fontconfig ttf-dejavu`).

    make && sudo make install

## Uso

    cterminal [-d CARPETA] [-T TITULO] [-g 90x26] [-e COMANDO ARGS...]

Los atajos están en **Ayuda → Atajos de teclado**. Los ajustes van en `~/.config/cterminal/config`; mira `config.ejemplo`.

Licencia: GPL 2 o posterior.
