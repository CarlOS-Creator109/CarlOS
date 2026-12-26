# SPDX-License-Identifier: GPL-2.0-or-later
# (zz-: tiene que ir despues de locale.sh, si no el escritorio sale sin idioma)
# CarlOS: al entrar como root en tty1 (autologin de cinit2) arranca el escritorio
export XDG_RUNTIME_DIR=/run/user/$(id -u)
[ -d "$XDG_RUNTIME_DIR" ] || { mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"; } 2>/dev/null
CX=/tmp/carlos-x-tried-$(id -u)

if [ "$(tty)" = /dev/tty1 ] && [ -z "$DISPLAY" ] \
   && ! grep -qwF carlos.text /proc/cmdline && [ ! -f "$CX" ]; then
    touch "$CX"                    # si X falla, no lo reintenta en bucle
    case "$(cat /etc/carlos/desktop 2>/dev/null)" in
        xfce) SES=/usr/bin/xfce4-session ;;
        cwm)  SES=/usr/lib/carlos/sesion-cwm ;;    # el normal; CWM es el paquete carlos-cwm del repo extra
        *)    SES=/usr/bin/startlxde ;;
    esac
    [ "$SES" != /usr/lib/carlos/sesion-cwm ] || [ -x /usr/bin/cwm-session ] || SES=/usr/bin/startlxde
    [ -x "$SES" ] || SES=/usr/bin/startlxde      # si lo desinstalaste, que no te quedes sin escritorio
    startx /usr/bin/dbus-run-session "$SES" -- vt1 -keeptty > /tmp/escritorio.log 2>&1
    echo
    echo "El escritorio se cerro. Logs: /tmp/escritorio.log y /var/log/Xorg.0.log"
    grep -qw sse2 /proc/cpuinfo || echo "Este procesador no tiene SSE2 (Pentium III o anterior): Xorg no puede correr aqui, solo la terminal."
    echo "Para volver a entrar: startx /usr/bin/dbus-run-session $SES"
    echo "Para apagar: apagar   |   reiniciar: reiniciar   |   root: sudo -i"
fi
