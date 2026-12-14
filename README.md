# CarlOS

Kernel Linux propio + `cinit` (BusyBox) con Cain + sistema base Arch con Xfce (o LXDE).

- **Vaio**: arma todo (initramfs, sistema, ISO, QEMU).
- **Dell**: solo compila el kernel (`kernel/dell-build.sh`): trae `kernel/bzImage` y `kernel/modules.tar.gz`.

## Arranque

1. GRUB -> kernel + `initrd.gz`
2. `cinit` (initramfs, BusyBox): dispositivos letra por letra, Cain, busca `carlos.sfs`
   (CD/USB/disco/virtio), lo monta con squashfs + overlay y hace `switch_root`
3. `cinit2` (dentro del sistema): udev, dbus, red, autologin de root en tty1 -> Xfce

Opciones del kernel: `carlos.shell` (quedarse en BusyBox), `carlos.text` (sin escritorio),
`typems=N` (velocidad del texto), `nomodeset` (video seguro), `root=...` (instalado).

## Uso (en la Vaio)

    ./build.sh deps                 # una vez
    ./build.sh sysroot              # una vez: baja Xfce y Arch base (~1 GB, pide sudo)
    DESKTOP=lxde ./build.sh sysroot # ...o con LXDE
    ./build.sh add mpv netsurf      # agrega paquetes de Arch al sysroot ya hecho
    ./build.sh pkgs                 # compila los paquetes de CarlOS -> build/repo
    ./build.sh initrd               # BusyBox + cinit + modulos tempranos
    ./build.sh sfs                  # instala [carlos] con pacman y crea build/carlos.sfs
    ./build.sh run                  # prueba en QEMU
    ./build.sh iso                  # build/carlos.iso
    ./build.sh run-iso      # ISO + disco virtual de 24 GB (para probar cinstall)
    ./build.sh run-disk     # arrancar lo instalado en ese disco

QEMU: KVM, 2 nucleos, 4 GB, Intel HDA (QAUDIO=pipewire|pa|alsa|none), virtio-vga.
Cambia con QMEM=, QCPUS=, QDISK=, QDISK_GB=.

Sin `kernel/bzImage` usa el kernel y los modulos de Arch de la Vaio.
Al cambiar de kernel hay que repetir `initrd` y `sfs` (los modulos van con su version).

## Piezas

- `rootfs/init`                cinit (etapa 1)
- `pkgs/`                      paquetes de CarlOS (repo [carlos]):
    - `carlos-base`  cinit2, escritorio automatico, apagar/reiniciar, os-release (hook)
    - `carlos-cain`  logo ANSI, fondos 16:9 y 4:3, carlos-fondo
    - `cinfo`        el comando cinfo
    - `linux-carlos` kernel de la Dell + modulos (solo si hay kernel/bzImage)
    - `carlos-instalador` cinstall, el instalador
    - `carlos-csound` CSound: PipeWire + WirePlumber + pavucontrol; arranca con la sesion
    - `carlos-cnet`   CNet: NetworkManager (nmtui, applet de Wi-Fi), iw, Netsurf
    - `carlos-cmedia` CMedia: mpv, VLC (+ plugin ffmpeg), ffmpeg, VA-API, gpicview
- `rootfs/etc/cain/`           logo de Cain (open, blink, happy)
- `src/cinfo.c`                cinfo (estilo fastfetch, detecta GPU por PCI); `cinfo --cain`: ver CAIN.md
- `kernel/carlos.fragment`     opciones de kernel encima de la config de Arch
- `iso/boot/grub/grub.cfg`     menu de GRUB

## En el escritorio

- Apagar / reiniciar: `apagar` / `reiniciar` en una terminal (systemd no es el PID 1,
  asi que el boton de Xfce no apaga).
- Si el escritorio falla, queda una terminal en tty1 y login en tty2 (Ctrl+Alt+F2).
  Logs: `/tmp/escritorio.log` y `/var/log/Xorg.0.log`.

## Paquetes: repo [carlos]

CarlOS usa pacman con los repos de Arch y uno propio, `[carlos]`, que va ANTES de
`[core]` en `/etc/pacman.conf` (si un paquete esta en los dos, gana el de CarlOS).

- El repo va dentro de la imagen en `/usr/share/carlos/repo` (`Server = file://...`).
- Dentro de CarlOS: `pacman -Sl carlos`, `pacman -Syu` actualiza tambien lo de CarlOS.
- Para sacar una version nueva de algo: sube `pkgver`/`pkgrel` en su PKGBUILD,
  `./build.sh pkgs && ./build.sh sfs`.
- En el live lo que instales vive en RAM y se pierde al reiniciar.

## Instalar en disco: cinstall

En el live hay un icono "Instalar CarlOS" en el escritorio (o `sudo cinstall` en una terminal).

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
Arch Linux conservan cada uno su licencia.

## Idioma y teclado

    carlos-idioma es_MX.UTF-8     # o en_US.UTF-8, es_ES.UTF-8, pt_BR.UTF-8...
    carlos-teclado latam          # o es, us, br, fr, de, gb

El live viene en es_MX.UTF-8 con teclado latam (cambia con CARLOS_LANG= / CARLOS_KBD=
al hacer ./build.sh sfs). En GRUB: carlos.lang=... carlos.kbd=... (hay una entrada en
ingles con teclado US). El instalador pregunta idioma, teclado y los extras (CSound, CNet,
CMedia), y los DESCARGA al disco antes del primer arranque con pacman -Syu.
CMedia solo va en el repo [carlos] (REPO_ONLY), no en la ISO: la ISO queda mas ligera.
