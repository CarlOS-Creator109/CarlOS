# CarlOS

Kernel Linux propio + `cinit` (BusyBox) con Cain + paquetes de Void Linux (con `cpkgs`) y CWM, su propio gestor de ventanas (o LXDE, o Xfce).

- **Vaio**: arma todo (initramfs, sistema, ISO, QEMU).
- **Dell**: solo compila el kernel (`kernel/dell-build.sh`): trae `kernel/bzImage` y `kernel/modules.tar.gz`.

## Der CarlOS Pakt

*Vertrag über Freundschaft, Zusammenarbeit und gegenseitigen Beistand* entre **Void**, **CarlOS** y el **kernel Linux**.

> **«Unión de Paz y Linux»**

1. Linux entrega el kernel y no exige nada, salvo respetar la GPL.
2. Void compila los paquetes. CarlOS no los recompila ni se queja.
3. CarlOS conserva la soberanía sobre su arranque, su instalador, su gestor de paquetes (`cpkgs`), la configuración de su kernel y la cara de Cain.
4. Ninguna parte invadirá a otra. En especial, nadie le impondrá a CarlOS ni `systemd` ni `pacman`.
5. Si algo se rompe, la culpa es del Pakt.

## Paquetes de afuera

Ademas de `[carlos]` y Void, `cpkgs` lee repos externos firmados. El de CarlOS se llama `extra` y se arma con lo que hay en
[hub/](hub/README.md): GitHub guarda los paquetes, Render da la direccion y tu llave los firma.

    sudo cpkgs -Sy carlos-cwm cterminal cfilem     # el gestor de ventanas, la terminal y el de archivos, todos propios
    echo lxde | sudo tee /etc/carlos/desktop       # entrar a LXDE en vez de CWM (cwm para regresar)

## Arranque

Por defecto el arranque del kernel se ve en pantalla (VGA/framebuffer). Cuando arranca `cinit`
se borra ese log y se baja el ruido del kernel; con `carlos.debug` no se borra nada. Con `quiet`
en la linea del kernel el kernel arranca callado desde el principio.

1. GRUB -> kernel + `initrd.gz`
2. `cinit` (initramfs, BusyBox): dispositivos letra por letra, Cain, busca `carlos.sfs`
   (CD/USB/disco/virtio), lo monta con squashfs + overlay y hace `switch_root`
3. `cinit2` (dentro del sistema): udev, dbus, red, autologin de root en tty1 -> Xfce

Opciones del kernel: `carlos.shell` (quedarse en BusyBox), `carlos.text` (sin escritorio),
`typems=N` (velocidad del texto), `nomodeset` (video seguro), `root=...` (instalado).

## Uso (en la Vaio)

    ./build.sh deps                 # una vez
    ./build.sh sysroot              # una vez: cpkgs baja la base y CWM (~900 MB, pide sudo)
    DESKTOP=xfce ./build.sh sysroot # ...o con Xfce, o lxde (el normal es CWM)
    ./build.sh add mpv netsurf      # agrega paquetes de Void al sysroot ya hecho
    ./build.sh pkgs                 # compila los paquetes de CarlOS -> build/repo
    ./build.sh initrd               # BusyBox + cinit + modulos tempranos
    ./build.sh sfs                  # instala [carlos] con cpkgs y crea build/carlos.sfs
    ./build.sh run                  # prueba en QEMU
    ./build.sh iso                  # build/carlos.iso
    ./build.sh run-iso      # ISO + disco virtual de 24 GB (para probar cinstall)
    ./build.sh run-disk     # arrancar lo instalado en ese disco

QEMU: KVM, 2 nucleos, 4 GB, Intel HDA (QAUDIO=pipewire|pa|alsa|none), virtio-vga.
Cambia con QMEM=, QCPUS=, QDISK=, QDISK_GB=.

Sin `kernel/bzImage` usa el kernel y los modulos de la Vaio.

## Kernel

    ./kernel/dell-build.sh                  # compila en la Dell: allmodconfig de upstream SIN depuracion + carlos.fragment
    ONLY_CONFIG=1 ./kernel/dell-build.sh    # solo arma y revisa la config (segundos), no compila
    BASE=debian ./kernel/dell-build.sh      # alternativa mas chica: config de Debian 13 + carlos.fragment
    BASE=defconfig ./kernel/dell-build.sh   # base casi minima

Directo en la Dell: `cd ~/carlos-kernel && KVER=7.4 bash remote-build.sh 2>&1 | tee build.log`.

`remote-build.sh` revisa la config antes de compilar y se niega si trae depuracion pesada
(KASAN, PROVE_LOCKING, KCOV, GCOV, autotests...; `allmodconfig` pelado los activa todos) o si algo que el initramfs necesita no
quedo integrado (BINFMT_SCRIPT, SQUASHFS, OVERLAY_FS, USB/SATA, HID, DRM...). 
Al cambiar de kernel hay que repetir `initrd` y `sfs` (los modulos van con su version).

## CarlOS 32

Para procesadores de 32 bits (i686). Es lo mismo con `BITS=32` delante, y va aparte: `build32/`, `kernel/32/`, `hub/raiz32/`.

    BITS=32 ./kernel/dell-build.sh                                                  # el kernel, en la Dell
    cd hub && BITS=32 ./crepo compilar && BITS=32 ./crepo publicar && cd ..         # CWM, CTerminal y CFileM de 32 en el repo extra
    BITS=32 ./build.sh sysroot && BITS=32 ./build.sh all && BITS=32 ./build.sh run-iso

- El escritorio pide **SSE2**: Pentium 4, Pentium M, Atom o mas nuevo. En un Pentium III arranca, pero solo la terminal.
- Lo que se ve distinto esta en `pkgs/*/files32/`: esos archivos van encima de los de `files/`.
- Los programas en C no necesitan el gcc de Arch: `pkgs/32/gcc` usa el de `hub/raiz32`.

## Piezas

- `rootfs/init`                cinit (etapa 1)
- `pkgs/`                      paquetes de CarlOS (repo [carlos]):
    - `carlos-runit`  runit como PID 1: `cinit` (initramfs) pinta el arranque y pasa a `runit-init`;
      etapa 1 (`/etc/runit/1`: montajes, udev, idioma, usuario del live), etapa 2 (`runsvdir` vigila
      los servicios de `/var/service`: dbus, polkit, red, Cain, login1d, ttys) y etapa 3 (apagado limpio).
      `systemctl start|stop|restart|status|enable|disable` se traducen a `sv`. Si algo falla, agrega
      `carlos.init=cinit2` en la linea del kernel (GRUB, tecla `e`) y arranca con el cinit2 viejo.
    - `carlos-base`  cinit2, escritorio automatico, apagar/reiniciar, os-release (hook)
      Apagar y reiniciar (sin systemd): `/usr/lib/carlos/parar` hace el trabajo (avisa a los programas,
      sincroniza el disco y llama a reboot(2)). Lo usan `reboot`, `poweroff`, `halt`, `shutdown`, `apagar`,
      `reiniciar` y un `systemctl` de mentira (solo apagar/reiniciar; enable/disable no hacen nada).
      Los botones de Xfce llaman a org.freedesktop.login1 por D-Bus: `login1d` (Python puro, lo arranca
      cinit2) contesta y llama a `parar`. `CARLOS_PARAR_DRY=1 parar reboot` muestra los pasos sin apagar.
    - `carlos-cain`  logo ANSI, fondos 16:9 y 4:3, carlos-fondo
    - `cinfo`        el comando cinfo
    - `linux-carlos` kernel de la Dell + modulos (solo si hay kernel/bzImage)
    - `carlos-instalador` cinstall, el instalador
    - `carlos-csound` CSound: PipeWire + WirePlumber + pavucontrol; arranca con la sesion
    - `carlos-cnet`   CNet: NetworkManager (nmtui, applet de Wi-Fi), iw, Netsurf
    - `carlos-cmedia` CMedia: mpv, VLC (+ plugin ffmpeg), ffmpeg, VA-API, gpicview
- `rootfs/etc/cain/`           logo de Cain (open, blink, happy)
- `pkgs/carlos-instalador/files/usr/share/carlos/grub/`  tema de GRUB (fondo de Cain; con gorro y nieve del 24 nov al 2 ene). Lo usan el ISO y el sistema instalado
- `src/cain.c`                 Cain: carga los drivers que falten y levanta la red con DHCP + DNS (`cain scan`, `cain check`, `cain net`, `cain status`, `cain log`)
- `src/cinfo.c`                cinfo (estilo fastfetch, detecta GPU por PCI); `cinfo --cain`: ver CAIN.md
- `kernel/carlos.fragment`     opciones de kernel encima de la config base
- `iso/boot/grub/grub.cfg`     menu de GRUB

## En el escritorio

- Apagar / reiniciar: `apagar` / `reiniciar` en una terminal (systemd no es el PID 1,
  asi que el boton de Xfce no apaga).
- Si el escritorio falla, queda una terminal en tty1 y login en tty2 (Ctrl+Alt+F2).
  Logs: `/tmp/escritorio.log` y `/var/log/Xorg.0.log`.

## Paquetes: cpkgs

`cpkgs` (en `cpkgs/`, hecho en Python) es el gestor de CarlOS. Usa dos repos, en este orden:

1. `[carlos]`: tus paquetes (`pkgs/*/receta`), dentro de la imagen en `/usr/share/carlos/repo`.
2. `[extra]`: tus paquetes de afuera (`hub/`), por Render.
3. `[void]`: Void Linux, para todo lo que no este en los dos de arriba. Cada descarga se verifica (sha256 + firma RSA).

Si algo no baja, `cpkgs` prueba las otras direcciones (`espejo`), actualiza las listas y, si el que falla es `extra`, lo busca en Void.

    cpkgs -Sy          cpkgs -S paq       cpkgs -Ss texto    cpkgs -Syu
    cpkgs -R paq       cpkgs -Rs paq      cpkgs -Q           cpkgs -Qo /ruta

- Las recetas son bash (`pkgname`, `pkgver`, `pkgrel`, `depends`, `backup`, `package()`).
  Las dependencias llevan **nombres de Void** (`cpkgs -Ss` para encontrarlos).
- Para sacar version nueva: sube `pkgver`/`pkgrel` y `./build.sh pkgs && ./build.sh sfs`.
- Despues de cambios, `cpkgs` corre los scripts de `/etc/cpkgs/hooks.d/`.
- La base (glibc y librerias) es la de Void; el kernel, el arranque y los paquetes
  `[carlos]` son de CarlOS.
- En el live lo que instales vive en RAM y se pierde al reiniciar.

## Instalar en disco: cinstall

En el live hay un icono "Instalar CarlOS" en el escritorio: abre `cinstall-gui`, el instalador grafico (Python + pygame, `pkgs/carlos-instalador/files/usr/bin/cinstall-gui`, estilo Calamares: Bienvenida, Region y teclado, Disco, Usuario, Opciones, Resumen, Instalacion, Fin). No instala por si mismo: junta tus respuestas y llama a `cinstall --env-file`. El instalador de texto sigue disponible con `sudo cinstall`.

- Disco completo (borra todo; pide escribir BORRAR) o una particion existente.
- BIOS o UEFI (lo detecta). En UEFI: particion EFI de 512 MB + ext4.
- Copia la imagen LIMPIA (no el live en uso), crea tu usuario con sudo, root bloqueado,
  autologin opcional, swap opcional, GRUB con las mismas entradas que la ISO.
- El kernel y el initrd vienen dentro de la imagen (/usr/lib/carlos/).
- En modo particion con BIOS puedes no tocar el arranque: te da el bloque para tu GRUB.
- Log: /tmp/cinstall.log

El usuario del live es `carlos` (sin contrasena, sudo sin contrasena). En GRUB,
`carlos.root` entra como root.

## Release

    ./build.sh release      # rehace todo y deja build/release/carlos-VER/

Lleva la ISO, el kernel (bzImage + modulos + config), el repo [carlos], la lista de
paquetes, FUENTES.md, NOTAS.md y SHA256SUMS. Para cumplir la GPL con el kernel, pon
el codigo que compilaste en kernel/ (ej. kernel/linux-7.3.6.tar.xz) y la config en
kernel/config (dell-build.sh ya la trae).

## Licencia

CarlOS (cinit, cinit2, cinfo, cinstall, scripts y paquetes propios) es software libre
bajo la **GNU GPL version 2 o (a tu eleccion) cualquier version posterior**
(GPL-2.0-or-later). Ver `LICENSE`. El kernel Linux es GPL-2.0-only; los paquetes de
Void Linux conservan cada uno su licencia.

## Idioma y teclado

    carlos-idioma es_MX.UTF-8     # o en_US.UTF-8, es_ES.UTF-8, pt_BR.UTF-8...
    carlos-teclado latam          # o es, us, br, fr, de, gb

El live viene en es_MX.UTF-8 con teclado es (España; cambia con CARLOS_LANG= / CARLOS_KBD=
al hacer ./build.sh sfs). En GRUB: carlos.lang=... carlos.kbd=... (hay una entrada en
ingles con teclado US). El instalador pregunta idioma, teclado y los extras (CSound, CNet,
CMedia), y los DESCARGA al disco antes del primer arranque con cpkgs -Syu.
CMedia solo va en el repo [carlos] (REPO_ONLY), no en la ISO: la ISO queda mas ligera.
