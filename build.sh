#!/bin/bash
# build.sh - arma CarlOS en la VAIO (la Dell solo compila el kernel)
#
#   ./build.sh deps        instala lo necesario (pacman)
#   ./build.sh sysroot     arma build/sysroot con Xfce (pacstrap, pide sudo)
#                          DESKTOP=lxde ./build.sh sysroot   -> LXDE en vez de Xfce
#   ./build.sh pkgs        compila los paquetes de CarlOS -> build/repo (repo [carlos])
#   ./build.sh sfs         instala los paquetes [carlos] en el sysroot y crea build/carlos.sfs
#   ./build.sh initrd      arma build/initrd.gz (BusyBox + cinit + cinfo + modulos tempranos)
#   ./build.sh run         prueba en QEMU (kernel + initrd + carlos.sfs como disco, 4 GB, -vga virtio)
#   ./build.sh iso         arma build/carlos.iso (GRUB, BIOS+UEFI)
#   ./build.sh run-iso     prueba la ISO en QEMU
#   ./build.sh all         initrd + sfs + iso (el sysroot se arma una vez aparte)
#   ./build.sh clean       borra build/ (menos el sysroot)
#
# Kernel: kernel/bzImage + kernel/modules.tar.gz (de kernel/dell-build.sh).
# Si no hay, usa /boot/vmlinuz-linux y los modulos de Arch de la Vaio para probar ya.
#   KERNEL=/ruta/bzImage ./build.sh run
set -e
cd "$(dirname "$0")"
B=build
STAGE=$B/rootfs
S=$B/sysroot
SUDO=${SUDO-sudo}; [ "$(id -u)" = 0 ] && SUDO=""
QMEM=${QMEM:-4096}

die() { echo "build.sh: $*" >&2; exit 1; }

# ------------------------------------------------------------ kernel y modulos
kernel_detect() {        # deja K (ruta del kernel) y V (version)
    if [ -n "$KERNEL" ]; then K=$KERNEL
    elif [ -f kernel/bzImage ]; then K=kernel/bzImage
    elif [ -f /boot/vmlinuz-linux ]; then
        K=/boot/vmlinuz-linux
        echo "AVISO: usando el kernel de Arch (/boot/vmlinuz-linux); aun no hay kernel/bzImage" >&2
    else die "no hay kernel: corre kernel/dell-build.sh o define KERNEL=..."; fi
    V=$(file -bL "$K" | sed -n 's/.*version \([^ ]*\).*/\1/p')
    [ -n "$V" ] || die "no pude leer la version de $K (falta 'file'?)"
}

modules_root() {         # deja MR: carpeta tal que $MR/lib/modules/$V existe
    if [ "$K" = kernel/bzImage ] && [ -f kernel/modules.tar.gz ]; then
        if [ ! -d "$B/kmods/usr/lib/modules/$V" ] || [ kernel/modules.tar.gz -nt "$B/kmods" ]; then
            rm -rf "$B/kmods"; mkdir -p "$B/kmods"
            tar xzf kernel/modules.tar.gz -C "$B/kmods"
        fi
        MR=$B/kmods/usr
    else
        MR=/usr
    fi
    [ -d "$MR/lib/modules/$V" ] || die "no encuentro modulos de $V en $MR/lib/modules (si actualizaste el kernel de Arch, reinicia la Vaio)"
}

# ------------------------------------------------------------ pasos
cmd_deps() {
    $SUDO pacman -S --needed busybox qemu-system-x86 cpio gcc grub xorriso mtools libisoburn \
        arch-install-scripts squashfs-tools zstd file kmod base-devel
}

check_static() {
    if ldd "$1" >/dev/null 2>&1 && ! ldd "$1" 2>&1 | grep -q "not a dynamic"; then
        die "$1 no es estatico (ldd lo ve dinamico). Usa un busybox estatico: BUSYBOX=/ruta ./build.sh initrd"
    fi
}

compile_cinfo() {
    mkdir -p $B
    if [ ! -f $B/cinfo ] || [ src/cinfo.c -nt $B/cinfo ]; then
        echo "== compilando cinfo (estatico) =="
        gcc -O2 -Wall -Wno-format-truncation -Wno-parentheses -static -o $B/cinfo src/cinfo.c
        strip $B/cinfo 2>/dev/null || true
    fi
}

# modulos que el initramfs necesita para encontrar el sistema
EARLY="loop squashfs overlay isofs sr_mod cdrom sd_mod ahci ata_piix ata_generic
       virtio_pci virtio_blk virtio_scsi usb_storage uas xhci_pci ehci_pci ohci_pci
       uhci_hcd nls_cp437 nls_iso8859_1 vfat ext4 nvme"

copy_early_modules() {
    local dst=$STAGE/lib/modules n=0
    mkdir -p "$dst"; : > "$dst/load.list"
    for m in $EARLY; do
        modprobe -d "${MR%/usr}" -S "$V" --show-depends "$m" 2>/dev/null |
        while read -r kind path _; do
            [ "$kind" = insmod ] || continue          # "builtin x" = ya va en el kernel
            f=$(basename "$path"); f=${f%.zst}; f=${f%.xz}; f=${f%.gz}
            grep -qx "$f" "$dst/load.list" && continue
            case "$path" in
                *.zst) zstd -qdc "$path" > "$dst/$f" ;;
                *.xz)  xz -dc "$path" > "$dst/$f" ;;
                *.gz)  gzip -dc "$path" > "$dst/$f" ;;
                *)     cp "$path" "$dst/$f" ;;
            esac
            echo "$f" >> "$dst/load.list"
        done
    done
    n=$(wc -l < "$dst/load.list")
    echo "== modulos tempranos en el initrd: $n (0 = el kernel ya los trae integrados) =="
}

cmd_initrd() {
    command -v cpio >/dev/null || die "falta cpio (./build.sh deps)"
    BB=${BUSYBOX:-$(command -v busybox || true)}
    [ -n "$BB" ] || die "falta busybox (./build.sh deps)"
    check_static "$BB"
    kernel_detect; modules_root; compile_cinfo

    rm -rf $STAGE; mkdir -p $STAGE
    cp -a rootfs/. $STAGE/
    mkdir -p $STAGE/{bin,sbin,usr/bin,usr/sbin,dev,proc,sys,tmp,run,mnt,root,newroot,var,boot}
    chmod 755 $STAGE/init

    cp "$BB" $STAGE/bin/busybox
    # enlaces RELATIVOS (busybox --install -s los deja absolutos y se rompen en el initramfs)
    for a in $($STAGE/bin/busybox --list); do [ "$a" = busybox ] || ln -sf busybox "$STAGE/bin/$a"; done
    cp $B/cinfo $STAGE/bin/cinfo
    copy_early_modules

    ( cd $STAGE && find . | cpio -o -H newc -R 0:0 --quiet | gzip -9 ) > $B/initrd.gz
    echo "== listo: $B/initrd.gz ($(du -h $B/initrd.gz | cut -f1)) para kernel $V =="
}

cmd_sysroot() {
    command -v pacstrap >/dev/null || die "falta pacstrap (./build.sh deps)"
    DESKTOP=${DESKTOP:-xfce}
    case "$DESKTOP" in
        xfce) DPKGS="xfce4" ;;
        lxde) DPKGS="lxde" ;;
        *) die "DESKTOP debe ser xfce o lxde" ;;
    esac
    PKGS="base bash kmod util-linux dbus dhcpcd iproute2 nano less which file
          linux-firmware mesa
          xorg-server xorg-xinit xorg-xauth xf86-video-vesa xf86-video-fbdev xf86-input-libinput
          ttf-dejavu xterm xorg-xrandr procps-ng sudo
          grub efibootmgr dosfstools e2fsprogs dialog arch-install-scripts $DPKGS"
    $SUDO mkdir -p $S
    echo "== pacstrap en $S ($DESKTOP), puede tardar y bajar ~1 GB =="
    # shellcheck disable=SC2086
    $SUDO pacstrap -c -M $S $PKGS
    echo "$DESKTOP" | $SUDO tee $S/.carlos-desktop >/dev/null
    echo "== sysroot listo ($( $SUDO du -sh $S | cut -f1)) =="
}

cmd_pkgs() {
    command -v makepkg >/dev/null || die "falta makepkg (pacman base-devel)"
    [ "$(id -u)" != 0 ] || [ -n "$ALLOW_ROOT_MAKEPKG" ] || die "makepkg no se corre como root"
    bash pkgs/build-repo.sh
}

# mete el repo [carlos] dentro del sistema y deja pacman listo para usarlo
setup_pacman() {
    echo "== repo [carlos] -> sysroot (/usr/share/carlos/repo) =="
    $SUDO mkdir -p $S/usr/share/carlos/repo
    $SUDO rm -f $S/usr/share/carlos/repo/*
    $SUDO cp $B/repo/*.pkg.tar.zst $B/repo/carlos.db* $B/repo/carlos.files* $S/usr/share/carlos/repo/
    if ! grep -q '^\[carlos\]' $S/etc/pacman.conf; then
        # va ANTES de [core]: si un paquete existe en los dos, gana el de CarlOS
        $SUDO sed -i '/^\[core\]/i # Repositorio de CarlOS (va antes que los de Arch)\n[carlos]\nSigLevel = Optional TrustAll\nServer = file:///usr/share/carlos/repo\n' $S/etc/pacman.conf
    fi
    # pacstrap -M no copio los mirrors: sin esto 'pacman -Syu' no tiene servidores
    if [ -f /etc/pacman.d/mirrorlist ] && ! grep -q '^Server' $S/etc/pacman.d/mirrorlist 2>/dev/null; then
        $SUDO cp /etc/pacman.d/mirrorlist $S/etc/pacman.d/mirrorlist
    fi
}

cmd_sfs() {
    [ -d $S/usr/bin ] || die "no hay sysroot: corre ./build.sh sysroot"
    command -v mksquashfs >/dev/null || die "falta squashfs-tools (./build.sh deps)"
    kernel_detect; modules_root
    [ -f $B/repo/carlos.db.tar.zst ] && [ -z "$(find src rootfs/etc pkgs kernel -newer $B/repo/carlos.db.tar.zst -type f | head -1)" ] \
        || cmd_pkgs
    setup_pacman

    # Ningun archivo del sistema debe ser de tu usuario de la Vaio (las versiones viejas
    # copiaban con cp -a y /root, /etc, /usr... quedaron con dueno uid 1000).
    if [ "$(id -u)" != 0 ]; then
        echo "== corrigiendo duenos (uid $(id -u) -> root) =="
        $SUDO find $S -xdev \( -uid "$(id -u)" -o -gid "$(id -g)" \) -exec chown -h root:root {} +
    fi
    $SUDO chmod 750 $S/root

    # restos de versiones viejas (antes eran archivos sueltos, ahora son paquetes)
    $SUDO rm -f $S/usr/local/bin/{apagar,reiniciar,carlos-fondo,cinfo} $S/root/.bash_profile

    echo "== instalando paquetes de CarlOS con pacman =="
    PK=$(cd $B/repo && ls *.pkg.tar.zst | grep -v -- '-debug-' | sed 's|^|/usr/share/carlos/repo/|')
    command -v arch-chroot >/dev/null || die "falta arch-chroot (./build.sh deps)"
    # Todo en un espacio de montajes PRIVADO (unshare): el sysroot montado sobre si
    # mismo (pacman lo exige) + arch-chroot. Al salir, el kernel tira esos montajes
    # solo: aunque algo falle, en el sistema de la Vaio no queda nada montado.
    R=$(realpath $S)
    # shellcheck disable=SC2016,SC2086
    $SUDO unshare --mount --propagation private sh -c \
        'R=$1; shift; mount --bind "$R" "$R" && exec arch-chroot "$R" pacman -U --noconfirm --needed --overwrite "*" "$@"' \
        sh "$R" $PACMAN_EXTRA $PK
    if findmnt -R "$(realpath $S)" -n -o TARGET | grep -qv "^$(realpath $S)\$"; then
        die "quedaron cosas montadas dentro de $S (revisa: findmnt -R $S)"
    fi

    $SUDO mkdir -p $S/etc/carlos
    [ -f $S/.carlos-desktop ] && $SUDO cp $S/.carlos-desktop $S/etc/carlos/desktop

    # kernel + initrd viajan DENTRO del sistema: el instalador los copia a /boot
    [ -f $B/initrd.gz ] || cmd_initrd
    $SUDO install -Dm644 "$K" $S/usr/lib/carlos/vmlinuz
    $SUDO install -Dm644 $B/initrd.gz $S/usr/lib/carlos/initrd.gz

    if [ -d "$S/usr/lib/modules/$V" ] && pacman -r $S -Qq linux-carlos >/dev/null 2>&1; then
        echo "== modulos: del paquete linux-carlos ($V) =="
    else
        echo "== modulos del kernel $V -> sysroot (sin paquete) =="
        for d in $S/usr/lib/modules/*; do       # borra modulos sueltos, no los de paquetes
            [ -d "$d" ] || continue
            pacman -r $S -Qqo "$S/usr/lib/modules/${d##*/}" >/dev/null 2>&1 || $SUDO rm -rf "$d"
        done
        $SUDO mkdir -p $S/usr/lib/modules
        $SUDO cp -a "$MR/lib/modules/$V" $S/usr/lib/modules/
    fi
    $SUDO depmod -b $S/usr "$V"

    echo "== squashfs (zstd) =="
    rm -f $B/carlos.sfs
    $SUDO mksquashfs $S $B/carlos.sfs -noappend -comp zstd -Xcompression-level 15 \
        -e .carlos-desktop var/cache/pacman/pkg -quiet
    $SUDO chown "$(id -u):$(id -g)" $B/carlos.sfs
    echo "== listo: $B/carlos.sfs ($(du -h $B/carlos.sfs | cut -f1)) =="
}

qemu_accel() { [ -w /dev/kvm ] && echo "-enable-kvm -cpu host" || echo "-accel tcg"; }

cmd_run() {
    [ -f $B/initrd.gz ] || cmd_initrd
    kernel_detect
    DISK=""
    [ -f $B/carlos.sfs ] && DISK="-drive file=$B/carlos.sfs,format=raw,if=virtio,readonly=on"
    [ -n "$DISK" ] || echo "AVISO: no hay $B/carlos.sfs; arranca solo la terminal de BusyBox"
    if [ -n "$SERIAL" ]; then
        qemu-system-x86_64 $(qemu_accel) -m $QMEM -kernel "$K" -initrd $B/initrd.gz $DISK \
            -append "console=ttyS0 $APPEND" -nographic
    else
        qemu-system-x86_64 $(qemu_accel) -m $QMEM -kernel "$K" -initrd $B/initrd.gz $DISK \
            -vga virtio -usb -device usb-tablet -append "console=tty0 $APPEND"
    fi
}

cmd_iso() {
    [ -f $B/initrd.gz ] || cmd_initrd
    command -v grub-mkrescue >/dev/null || die "falta grub (./build.sh deps)"
    kernel_detect
    rm -rf $B/iso; mkdir -p $B/iso/boot/grub $B/iso/carlos
    cp iso/boot/grub/grub.cfg $B/iso/boot/grub/
    cp "$K" $B/iso/boot/bzImage
    cp $B/initrd.gz $B/iso/boot/initrd.gz
    if [ -f $B/carlos.sfs ]; then
        ln -f $B/carlos.sfs $B/iso/carlos/carlos.sfs 2>/dev/null || cp $B/carlos.sfs $B/iso/carlos/
    else
        echo "AVISO: ISO sin carlos.sfs (solo la terminal de BusyBox)"
    fi
    grub-mkrescue -o $B/carlos.iso $B/iso -- -volid CARLOS_LIVE 2>&1 | tail -2
    echo "== listo: $B/carlos.iso ($(du -h $B/carlos.iso | cut -f1)) =="
}

cmd_run_iso() {
    [ -f $B/carlos.iso ] || cmd_iso
    qemu-system-x86_64 $(qemu_accel) -m $QMEM -cdrom $B/carlos.iso -boot d \
        -vga virtio -usb -device usb-tablet
}

case "${1:-help}" in
    deps)    cmd_deps ;;
    sysroot) cmd_sysroot ;;
    pkgs)    cmd_pkgs ;;
    sfs)     cmd_sfs ;;
    initrd)  cmd_initrd ;;
    run)     cmd_run ;;
    iso)     cmd_iso ;;
    run-iso) cmd_run_iso ;;
    all)     cmd_initrd; cmd_sfs; cmd_iso ;;
    clean)   findmnt -R "$(realpath -m $S)" >/dev/null 2>&1 && die "hay montajes en $S: sudo umount -R $S"
             rm -rf $B/rootfs $B/iso $B/kmods $B/initrd.gz $B/carlos.sfs $B/carlos.iso $B/cinfo ;;
    *)       sed -n '2,20p' "$0" ;;
esac
