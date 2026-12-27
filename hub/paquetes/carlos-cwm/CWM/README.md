# CWM - CarlOS Window Manager

Gestor de ventanas hecho desde cero: el nucleo en C + Xlib y el estilo dibujado con pygame.
Trae barra, dock y un fondo animado para que nunca se vea negro.

    make                          # compila
    make probar                   # lo abre en una ventana (Xephyr)
    make probar PALETA=carlos     # auto (segun la fecha), carlos, navidad o noche

Para compilar en Arch: `libxft libxinerama libxrender libxrandr libxext gdk-pixbuf2 pkgconf ttf-dejavu python-pygame xorg-xrandr` (y `xorg-server-xephyr` para probar).

| Que | Como |
|---|---|
| Cerrar / minimizar / maximizar | carita roja de Cain / amarilla / verde, arriba a la izquierda (Cain pone ojitos tristes si acercas el mouse) |
| Maximizar | tambien doble clic en la barra o Alt+F10 |
| Pantalla completa | Alt+F11 |
| Mover | arrastrar la barra, o Alt + clic izquierdo |
| Tamano | arrastrar cualquier orilla o esquina, o Alt + clic derecho |
| Programas | clic en Cain (arriba), la tecla Windows o Alt+F2 |
| Menu rapido | clic en el escritorio |
| Iconos del escritorio | los pone CFileM si esta instalado: lo que haya en `Escritorio` o `Desktop`. Se quitan con `echo no > ~/.config/cwm/escritorio` |
| Menu de la ventana | clic en su nombre (arriba) o clic derecho en su barra |
| Cambiar de ventana | clic en su rectangulo en la barra; otro clic la minimiza, el de en medio la cierra, el derecho abre su menu |
| Lista de ventanas | clic en lo vacio de la barra de arriba, o clic de en medio en el escritorio |
| Dock | clic abre o trae la ventana; clic de en medio abre otra. Las minimizadas salen al final |
| Esconder el dock | jalarlo hacia abajo, o una de sus orillas hacia adentro |
| Sacar el dock | acerca el mouse a donde estaba: sale una pestanita; jalala hacia arriba o dale clic |
| Salir, suspender, hibernar, reiniciar, apagar | boton rojo de la barra, o Ctrl+Alt+Supr |
| Pasar la ventana a otra pantalla | Alt+F12, o desde el menu de la ventana |
| Teclas | Alt+Tab, Alt+F4, Alt+Enter (terminal) |

## Entrar desde LightDM

    make && sudo make install     # sudo make uninstall lo quita

En la pantalla de entrada elige la sesion "CWM (CarlOS)". Sirve igual en LXDM, SDDM y demas.
Lo que quieras abrir al entrar va en `~/.config/cwm/inicio` (es un script de sh, termina cada linea en `&`).
Si algo falla, el registro queda en `~/.cache/cwm.log`.

## Varias pantallas

Menu de Cain > Pantallas... (o `cwm-pantallas`). Arrastras las pantallas como las tienes en la mesa, eliges
resolucion, giro y cual es la principal, o las duplicas. Al aplicar tienes 15 segundos para decir que se ve bien;
si no contestas, regresa como estaba. Tambien decides donde van la barra y el dock, donde salen las ventanas
nuevas y si maximizar llena una pantalla o todas.

Recuerda un acomodo por cada combinacion de monitores (`~/.config/cwm/pantallas`) y lo pone al entrar o al conectarlos.

## Archivos

- `~/.config/cwm/menu` y `~/.config/cwm/dock`: mira `menu.ejemplo` y `dock.ejemplo`.
- `~/.config/cwm/tema`: lo que dibuja `cwm-tema`. Del 24 de noviembre al 2 de enero se usa `tema-navidad`.
- Tu propio estilo: edita `PALETAS` y las funciones de dibujo de `cwm-tema`.

## Programas

El panel de Cain junta lo instalado por categorias (lee los mismos .desktop que LXDE o Xfce). "Comandos" es todo lo demas
que se puede ejecutar, aunque no tenga icono. Escribe para buscar; Enter lo abre, y Shift+Enter o clic derecho lo abre en una terminal.
Si tienes `~/.config/cwm/menu`, sale arriba como "Mi menu".

## Salir y apagar

El boton rojo de la barra abre el menu de Cain. Cerrar sesion regresa a LightDM (o a la terminal, si entraste con startx).
Antes de cerrar sesion, reiniciar o apagar, CWM les pide a las ventanas que se cierren, para que cada programa pregunte
si falta guardar algo; si alguna no se cierra, te avisa antes de seguir. Usa login1, asi que sirve con systemd, elogind y CarlOS.

Hibernar necesita swap en disco y `resume=` en el arranque. Si falta algo, el boton sale en gris y al darle clic te dice que hacer
(`cwm-energia diagnostico`; no cambia nada solo).

## Barras y docks: modo editor

Boton de Cain > Acomodar (o `cwm --editar`, o clic derecho en la barra o el dock). Arrastra la barra o el dock a cualquier orilla
de cualquier pantalla; de lado se ponen verticales. En cada uno, el boton verde lo duplica y el rojo lo quita. Enter guarda, Esc cancela.
Se guarda en `~/.config/cwm/piezas`, una linea por pieza: `barra principal arriba`, `dock HDMI-1 izquierda enrollado`...
Si desconectas una pantalla, sus piezas esperan a que vuelva.

## Color de la barra

Boton de Cain > Color (o `cwm-color`): colores ya hechos o el que quieras con los tres controles; la barra cambia al momento.
Tambien `cwm-color naranja`, `cwm-color ff8800` y `cwm-color auto` (el del tema). En CarlOS 32 la de fabrica es naranja.

## Fondo

Panel de Cain > Fondo (o `cwm-fondos`): los animados o cualquier imagen que abra gdk-pixbuf, con nieve encima si quieres.
`cwm-fondos foto.jpg` la pone directo. En Arch, para webp instala `webp-pixbuf-loader`.

`cwm-fondo` es el que dibuja. Si pones un fondo con otro programa (feh, nitrogen, pcmanfm --desktop) se hace a un lado.
`CWM_FPS=10 cwm` lo hace mas ligero y `CWM_SIN_FONDO=1 cwm` lo apaga.

## Leyenda

Los botones estan a la izquierda porque Carlos queria decir derecha. Salio igualito a Mac, y asi se quedo.
