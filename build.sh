#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build.sh - arma CarlOS en la VAIO (la Dell solo compila el kernel)
#
#   ./build.sh deps        instala lo necesario en la Vaio (pacman)
#   ./build.sh sysroot     arma build/sysroot con CWM (cpkgs, pide sudo)
#                          DESKTOP=lxde (o xfce) ./build.sh sysroot   -> otro escritorio (el normal es CWM)
#   ./build.sh add P...    instala paquetes en el sysroot ya hecho (ej: add mpv netsurf)
#   ./build.sh pkgs        compila los paquetes de CarlOS -> build/repo (repo [carlos])
#   ./build.sh sfs         instala los paquetes [carlos] en el sysroot y crea build/carlos.sfs
#                          CARLOS_LANG=en_US.UTF-8 CARLOS_KBD=us ./build.sh sfs  -> otro idioma/teclado
#   ./build.sh initrd      arma build/initrd.gz (BusyBox + cinit + cinfo + modulos tempranos)
#   ./build.sh run         prueba en QEMU (kernel + initrd + carlos.sfs; KVM, 2 nucleos, 4 GB, HDA)
#   ./build.sh iso         arma build/carlos.iso (GRUB, BIOS+UEFI)
#   ./build.sh run-iso     prueba la ISO en QEMU (+ disco virtual de 24 GB para cinstall)
#   ./build.sh run-disk    arranca CarlOS instalado en ese disco virtual
#   ./build.sh all         initrd + sfs + iso (el sysroot se arma una vez aparte)
#   ./build.sh release     todo + build/release/carlos-VER/ (ISO, kernel, fuentes, SHA256SUMS)
#   ./build.sh clean       borra build/ (menos el sysroot)
#
# Kernel: kernel/bzImage + kernel/modules.tar.gz (de kernel/dell-build.sh).
# Si no hay, usa /boot/vmlinuz-linux y los modulos de Arch de la Vaio para probar ya.
#   KERNEL=/ruta/bzImage ./build.sh run
#
# CarlOS 32 (procesadores i686): lo mismo con BITS=32 delante. Todo va aparte, en build32/ y kernel/32/:
#   BITS=32 ./kernel/dell-build.sh && BITS=32 ./build.sh sysroot && BITS=32 ./build.sh all && BITS=32 ./build.sh run-iso
set -e
cd "$(dirname "$0")"
BITS=${BITS:-64}
case "$BITS" in
    64) B=build;   KD=kernel;    ARCH=x86_64 ;;
    32) B=build32; KD=kernel/32; ARCH=i686 ;;
    *) echo "BITS debe ser 64 o 32" >&2; exit 1 ;;
esac
export CARLOS_B=$B CARLOS_KD=$KD CPKGS_ARCH=$ARCH
R32=hub/raiz32                          # mini sistema de 32 bits: de ahi salen gcc y busybox
STAGE=$B/rootfs
S=$B/sysroot
SUDO=${SUDO-sudo}; [ "$(id -u)" = 0 ] && SUDO=""
CPKGS="env CPKGS_ARCH=$ARCH python3 -I $PWD/cpkgs/cpkgs"
# paquetes de la base (nombres de Void)
BASE_PKGS="base-files runit bash coreutils util-linux eudev dbus dhcpcd iproute2 nano less which file
    grep sed gawk tar gzip findutils procps-ng shadow sudo kmod kbd glibc-locales ncurses
    linux-firmware linux-firmware-network linux-firmware-intel linux-firmware-nvidia sof-firmware
    mesa-dri xorg-server xinit xauth xf86-video-vesa xf86-video-fbdev xf86-input-libinput
    setxkbmap xkeyboard-config dejavu-fonts-ttf xterm xrandr
    grub grub-x86_64-efi efibootmgr dosfstools e2fsprogs dialog
    python3 python3-pip zstd openssl ca-certificates iputils wget curl mpv netsurf"
if [ "$BITS" = 32 ]; then               # GRUB para los dos UEFI, y sin firmware que solo usan equipos modernos
    BASE_PKGS="$BASE_PKGS grub-i386-efi"
    for p in linux-firmware-nvidia sof-firmware; do BASE_PKGS=${BASE_PKGS/$p/}; done
fi
QMEM=${QMEM:-4096}
QCPUS=${QCPUS:-2}                       # nucleos de la VM (el Turion II tiene 2)
QDISK=${QDISK:-$B/disco.img}         # disco virtual para probar cinstall
QDISK_GB=${QDISK_GB:-24}
QAUDIO=${QAUDIO:-pipewire}              # pipewire | pa | alsa | none
CARLOS_LANG=${CARLOS_LANG:-es_MX.UTF-8} # idioma del live
CARLOS_KBD=${CARLOS_KBD:-es}           # teclado del live
# van en el repo [carlos] pero NO en la imagen: se bajan al instalar (cinstall) o con cpkgs
REPO_ONLY=${REPO_ONLY:-carlos-cmedia}

die() { echo "build.sh: $*" >&2; exit 1; }

# ------------------------------------------------------------ kernel y modulos
kernel_detect() {        # deja K (ruta del kernel) y V (version)
    if [ -n "$KERNEL" ]; then K=$KERNEL
    elif [ -f $KD/bzImage ]; then K=$KD/bzImage
    elif [ "$BITS" = 32 ]; then die "falta el kernel de 32: BITS=32 ./kernel/dell-build.sh"
    elif [ -f /boot/vmlinuz-linux ]; then
        K=/boot/vmlinuz-linux
        echo "AVISO: usando el kernel de Arch (/boot/vmlinuz-linux); aun no hay kernel/bzImage" >&2
    else die "no hay kernel: corre kernel/dell-build.sh o define KERNEL=..."; fi
    V=$(file -bL "$K" | sed -n 's/.*version \([^ ]*\).*/\1/p')
    [ -n "$V" ] || die "no pude leer la version de $K (falta 'file'?)"
}

modules_root() {         # deja MR: carpeta tal que $MR/lib/modules/$V existe
    if [ "$K" = $KD/bzImage ] && [ -f $KD/modules.tar.gz ]; then
        if [ ! -d "$B/kmods/usr/lib/modules/$V" ] || [ $KD/modules.tar.gz -nt "$B/kmods" ]; then
            rm -rf "$B/kmods"; mkdir -p "$B/kmods"
            tar xzf $KD/modules.tar.gz -C "$B/kmods"
        fi
        MR=$B/kmods/usr
    else
        MR=/usr
    fi
    [ -d "$MR/lib/modules/$V" ] || die "no encuentro modulos de $V en $MR/lib/modules (si actualizaste el kernel de Arch, reinicia la Vaio)"
}

# ------------------------------------------------------------ pasos
cmd_deps() {
    $SUDO pacman -S --needed python openssl zstd busybox qemu-system-x86 qemu-img qemu-ui-gtk qemu-audio-pipewire qemu-audio-pa cpio gcc grub xorriso mtools libisoburn \
        squashfs-tools file kmod
}

check_static() {
    if ldd "$1" >/dev/null 2>&1 && ! ldd "$1" 2>&1 | grep -q "not a dynamic"; then
        die "$1 no es estatico (ldd lo ve dinamico). Usa un busybox estatico: BUSYBOX=/ruta ./build.sh initrd"
    fi
}

raiz32() {               # la arma crepo; la primera vez baja unos 200 MB
    [ -x $R32/usr/bin/gcc ] && ls $R32/usr/bin/busybox.static >/dev/null 2>&1 || BITS=32 ./hub/crepo raiz busybox-static
}

compile_cinfo() {
    mkdir -p $B
    if [ ! -f $B/cinfo ] || [ src/cinfo.c -nt $B/cinfo ]; then
        echo "== compilando cinfo (estatico) =="
        [ "$BITS" = 64 ] || { raiz32; local PATH="$PWD/pkgs/32:$PATH"; }
        gcc -O2 -Wall -Wno-format-truncation -Wno-parentheses -Wno-stringop-truncation -static -o $B/cinfo src/cinfo.c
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
    [ "$BITS" = 64 ] || { raiz32; BUSYBOX=${BUSYBOX:-$R32/usr/bin/busybox.static}; }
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

cpk() {   # cpkgs trabajando sobre el sysroot (las descargas quedan en build/cache)
    $SUDO $CPKGS --root "$S" --cache "$PWD/$B/cache" -y "$@"
}

cmd_sysroot() {
    command -v zstd >/dev/null || die "falta zstd (./build.sh deps)"
    [ ! -d $S/var/lib/pacman ] || die "build/sysroot es el viejo de Arch: sudo rm -rf --one-file-system $S"
    DESKTOP=${DESKTOP:-cwm}
    # CWM es LXDE + carlos-cwm: un sysroot de LXDE se convierte solo, sin borrarlo
    if [ "$DESKTOP" = cwm ] && [ "$(cat $S/.carlos-desktop 2>/dev/null)" = lxde ]; then
        echo "== el sysroot era de LXDE: le agrego CWM =="
    elif [ -f $S/.carlos-desktop ] && [ "$(cat $S/.carlos-desktop)" != "$DESKTOP" ]; then
        die "build/sysroot ya es de $(cat $S/.carlos-desktop); para cambiar a $DESKTOP: sudo umount -R $S 2>/dev/null; sudo rm -rf --one-file-system $S"
    fi
    case "$DESKTOP" in
        xfce) DPKGS="xfce4" ;;
        lxde) DPKGS="lxde" ;;
        cwm)  DPKGS="lxde mousepad carlos-cwm cterminal cfilem"      # carlos-cwm, cterminal y cfilem salen del repo extra; de LXDE se usan los programas, y queda de respaldo
              [ -f cpkgs/keys/extra.pem ] || die "falta cpkgs/keys/extra.pem (tu llave publica): cd hub && ./crepo llave" ;;
        *) die "DESKTOP debe ser cwm, lxde o xfce" ;;
    esac
    mkdir -p $B; $SUDO mkdir -p $S
    echo "== cpkgs -> $S ($DESKTOP), baja ~900 MB la primera vez =="
    cpk -Sy
    # shellcheck disable=SC2086
    cpk -S $BASE_PKGS $DPKGS
    echo "$DESKTOP" | $SUDO tee $S/.carlos-desktop >/dev/null
    echo "== sysroot listo ($( $SUDO du -sh $S | cut -f1)) =="
}

cmd_pkgs() {
    [ "$BITS" = 64 ] || raiz32
    bash pkgs/build-repo.sh
}

sysroot_chroot() {      # cualquier comando dentro del sysroot
    [ -d $S/usr/bin ] || die "no hay sysroot: corre ./build.sh sysroot"
    $SUDO sh pkgs/carlos-base/files/usr/bin/carlos-chroot "$(realpath $S)" "$@"
}

cmd_add() {
    [ $# -gt 0 ] || die "uso: ./build.sh add paquete [paquete...]"
    [ -d $S/usr/bin ] || die "no hay sysroot: corre ./build.sh sysroot"
    cpk -Syu "$@"
    echo "== instalado en el sysroot: $* (ahora ./build.sh sfs) =="
}

# mete el repo [carlos] dentro del sistema
setup_repo() {
    echo "== repo [carlos] -> sysroot (/usr/share/carlos/repo) =="
    $SUDO mkdir -p $S/usr/share/carlos/repo
    $SUDO rm -f $S/usr/share/carlos/repo/*
    $SUDO cp $B/repo/*.cpk $B/repo/carlos.json $S/usr/share/carlos/repo/
}

sysroot_limpio() {     # nada montado dentro del sysroot (si no, entra el /dev de la Vaio a la imagen)
    local m
    # findmnt -R CARPETA no ve montajes DENTRO si la carpeta no es montaje: revisar la lista completa
    m=$(findmnt -rn -o TARGET | grep -F "$(realpath -m $S)/" || true)
    [ -z "$m" ] || die "hay cosas montadas dentro de $S:
$m
quitalas con:  sudo umount -R $S   (o sudo umount -lR $S)  y vuelve a intentar"
}

cmd_sfs() {
    [ -d $S/usr/bin ] || die "no hay sysroot: corre ./build.sh sysroot"
    sysroot_limpio
    command -v mksquashfs >/dev/null || die "falta squashfs-tools (./build.sh deps)"
    kernel_detect; modules_root
    [ -f $B/repo/carlos.json ] && [ -z "$(find src rootfs/etc pkgs cpkgs kernel -newer $B/repo/carlos.json -type f | head -1)" ] \
        || cmd_pkgs
    setup_repo

    # Ningun archivo del sistema debe ser de tu usuario de la Vaio (las versiones viejas
    # copiaban con cp -a y /root, /etc, /usr... quedaron con dueno uid 1000).
    if [ "$(id -u)" != 0 ]; then
        echo "== corrigiendo duenos (uid $(id -u) -> root) =="
        $SUDO find $S -xdev \( -uid "$(id -u)" -o -gid "$(id -g)" \) -exec chown -h root:root {} +
    fi
    $SUDO chmod 750 $S/root

    # restos de versiones viejas (antes eran archivos sueltos, ahora son paquetes)
    $SUDO rm -f $S/usr/local/bin/{apagar,reiniciar,carlos-fondo,cinfo} $S/root/.bash_profile

    echo "== instalando paquetes de CarlOS con cpkgs =="
    cpk -Sy
    PK=""
    for n in $(python3 -I -c 'import json,sys; print(*json.load(open(sys.argv[1])))' $B/repo/carlos.json); do
        case " $REPO_ONLY " in *" $n "*) continue ;; esac     # solo repo, no imagen
        PK="$PK $n"
    done
    # shellcheck disable=SC2086
    cpk --reinstall -S $PK

    # lo que es "solo repo" no se queda en la imagen
    for n in $REPO_ONLY; do
        if $CPKGS --root $S -Qq "$n" >/dev/null 2>&1; then
            echo "== $n: solo va en el repo, lo saco de la imagen =="
            cpk -Rs "$n" || true
        fi
    done

    echo "== idioma $CARLOS_LANG, teclado $CARLOS_KBD (del live) =="
    sysroot_chroot carlos-idioma  -r / "$CARLOS_LANG" >/dev/null
    sysroot_chroot carlos-teclado -r / "$CARLOS_KBD"

    $SUDO mkdir -p $S/etc/carlos
    [ -f $S/.carlos-desktop ] && $SUDO cp $S/.carlos-desktop $S/etc/carlos/desktop

    # kernel + initrd viajan DENTRO del sistema: el instalador los copia a /boot
    [ -f $B/initrd.gz ] || cmd_initrd
    $SUDO install -Dm644 "$K" $S/usr/lib/carlos/vmlinuz
    $SUDO install -Dm644 $B/initrd.gz $S/usr/lib/carlos/initrd.gz

    if [ -d "$S/usr/lib/modules/$V" ] && $CPKGS --root $S -Qq linux-carlos >/dev/null 2>&1; then
        echo "== modulos: del paquete linux-carlos ($V) =="
    else
        echo "== modulos del kernel $V -> sysroot (sin paquete) =="
        $SUDO rm -rf $S/usr/lib/modules/*
        $SUDO mkdir -p $S/usr/lib/modules
        $SUDO cp -a "$MR/lib/modules/$V" $S/usr/lib/modules/
    fi
    $SUDO depmod -b $S/usr "$V"

    echo "== squashfs (zstd) =="
    rm -f $B/carlos.sfs
    sysroot_limpio
    # dev/ proc/ sys/ run/ tmp/ van VACIOS: se llenan al arrancar
    $SUDO mksquashfs $S $B/carlos.sfs -noappend -comp zstd -Xcompression-level 15 -quiet \
        -wildcards -e .carlos-desktop 'var/cache/cpkgs/*' 'dev/*' 'proc/*' 'sys/*' 'run/*' 'tmp/*'
    NOD=$(unsquashfs -lls $B/carlos.sfs 2>/dev/null | grep -c '^[bc]' || true)
    [ "$NOD" -le 5 ] || die "el squashfs trae $NOD nodos de dispositivo: algo estaba montado en $S"
    $SUDO chown "$(id -u):$(id -g)" $B/carlos.sfs
    echo "== listo: $B/carlos.sfs ($(du -h $B/carlos.sfs | cut -f1)) =="
}

# ------------------------------------------------------------ release para GitHub
cmd_release() {
    VER=$(sed -n 's/^CarlOS \([0-9.]*\).*/\1/p' rootfs/etc/carlos-release)
    [ -n "$VER" ] || die "no pude leer la version de rootfs/etc/carlos-release"
    echo "== release CarlOS $VER: se rehace todo para que la ISO sea coherente =="
    cmd_initrd; cmd_sfs; cmd_iso
    kernel_detect
    R=$B/release/carlos-$VER
    [ "$BITS" = 64 ] || R=$R-i686
    rm -rf "$R"; mkdir -p "$R"

    ln -f $B/carlos.iso "$R/carlos-$VER-$ARCH.iso" 2>/dev/null || cp $B/carlos.iso "$R/carlos-$VER-$ARCH.iso"

    # kernel: binario + modulos + config exacta (+ codigo fuente si lo tienes)
    if [ "$K" = $KD/bzImage ]; then
        tar czf "$R/linux-carlos-$V.tar.gz" -C $KD bzImage modules.tar.gz
        [ -f $KD/config ] && cp $KD/config "$R/config-$V" \
            || echo "AVISO: falta kernel/config (scp linuxdell@...:carlos-kernel/linux-X/.config kernel/config)"
        cp kernel/carlos.fragment "$R/"
        KSRC=$(ls kernel/linux-*.tar.xz 2>/dev/null | head -1)
        if [ -n "$KSRC" ]; then cp "$KSRC" "$R/"
        else echo "AVISO: sin kernel/linux-X.tar.xz: el release no lleva el codigo del kernel (la GPL lo pide)"; fi
    else
        echo "AVISO: el release usa el kernel de Arch de la Vaio, no linux-carlos"
    fi

    # paquetes de CarlOS (repo [carlos]) y lista de todo lo que trae la imagen
    tar czf "$R/repo-carlos-$VER.tar.gz" -C $B/repo .
    $CPKGS --root $S -Q > "$R/paquetes.txt"
    BBV=$("${BUSYBOX:-busybox}" 2>&1 | head -1)
    {
        echo "# Codigo fuente de CarlOS $VER"
        echo
        echo "- **CarlOS** (cinit, cinit2, cinfo, cinstall, paquetes, build.sh): este repositorio,"
        echo "  licencia GPL-2.0-or-later. El tag de este release es el codigo exacto."
        echo "- **Kernel Linux $V** (GPL-2.0-only): \`$(basename "${KSRC:-linux-X.tar.xz}")\` de kernel.org"
        echo "  + \`config-$V\` (config exacta) + \`carlos.fragment\` (lo que CarlOS cambia sobre la config base)."
        echo "- **BusyBox** del initramfs: ${BBV:-busybox} (paquete de Arch de la Vaio \`busybox\`, codigo en busybox.net)."
        echo "- **Sistema base**: paquetes de Void Linux sin modificar; lista exacta con versiones en"
        echo "  \`paquetes.txt\`. El codigo y las recetas de cada uno estan en https://github.com/void-linux/void-packages"
    } > "$R/FUENTES.md"
    {
        echo "# CarlOS $VER (Cain)"
        echo
        echo "Kernel: $V"
        echo "Escritorio: $(cat $S/etc/carlos/desktop 2>/dev/null || echo xfce)"
        echo
        echo "## Probar"
        echo "Graba \`carlos-$VER-$ARCH.iso\` en una USB (\`sudo dd if=carlos-$VER-$ARCH.iso of=/dev/sdX bs=4M status=progress\`)"
        echo "o usala en QEMU / VirtualBox. Usuario del live: \`carlos\` (sin contrasena)."
        echo
        echo "## Instalar"
        echo "Icono \"Instalar CarlOS\" en el escritorio, o \`sudo cinstall\`."
        echo
        echo "## Verificar la descarga"
        echo "\`sha256sum -c SHA256SUMS\`"
    } > "$R/NOTAS.md"
    ( cd "$R" && sha256sum -- * > SHA256SUMS )
    echo "== release listo en $R =="
    ls -lh "$R" | tail -n +2
    echo
    echo "Para publicarlo (con gh):"
    echo "  git tag v$VER && git push origin v$VER"
    echo "  gh release create v$VER $R/* --title \"CarlOS $VER (Cain)\" --notes-file $R/NOTAS.md"
}

qemu_accel() {
    if [ -w /dev/kvm ]; then echo "-enable-kvm -cpu host"
    else echo "AVISO: sin acceso a /dev/kvm: QEMU va a ir MUY lento (sudo usermod -aG kvm $USER)" >&2
         echo "-accel tcg"; fi
}

qemu_disk() {          # crea el disco de 24 GB la primera vez (qcow2: crece segun se usa)
    if [ ! -f "$QDISK" ]; then
        command -v qemu-img >/dev/null || die "falta qemu-img (paquete qemu-img)"
        mkdir -p "$(dirname "$QDISK")"
        qemu-img create -q -f qcow2 "$QDISK" "${QDISK_GB}G"
        echo "== disco virtual nuevo: $QDISK (${QDISK_GB} GB, crece segun se usa) =="
    fi
}

# lo comun a run / run-iso / run-disk: KVM, 2 nucleos, 4 GB, Intel HDA, virtio-vga, tablet USB
qemu_base() {
    QARGS=( $(qemu_accel) -smp "$QCPUS" -m "$QMEM" -vga virtio -usb -device usb-tablet )
    if [ "$QAUDIO" != none ]; then
        QARGS+=( -audiodev "$QAUDIO,id=snd0" -device intel-hda -device hda-duplex,audiodev=snd0 )
    fi
}

cmd_run() {
    [ -f $B/initrd.gz ] || cmd_initrd
    kernel_detect; qemu_base; qemu_disk
    DISK=()
    [ -f $B/carlos.sfs ] && DISK=( -drive "file=$B/carlos.sfs,format=raw,if=virtio,readonly=on" )
    [ ${#DISK[@]} -gt 0 ] || echo "AVISO: no hay $B/carlos.sfs; arranca solo la terminal de BusyBox"
    DISK+=( -drive "file=$QDISK,format=qcow2,if=virtio" )
    if [ -n "$SERIAL" ]; then
        qemu-system-x86_64 "${QARGS[@]}" -kernel "$K" -initrd $B/initrd.gz "${DISK[@]}" \
            -append "console=ttyS0 $APPEND" -nographic
    else
        qemu-system-x86_64 "${QARGS[@]}" -kernel "$K" -initrd $B/initrd.gz "${DISK[@]}" \
            -append "console=tty0 $APPEND"
    fi
}

cmd_iso() {
    [ -f $B/initrd.gz ] || cmd_initrd
    command -v grub-mkrescue >/dev/null || die "falta grub (./build.sh deps)"
    kernel_detect
    # si una compilacion anterior con sudo dejo build/iso como root, el rm normal falla: reintenta con sudo
    rm -rf $B/iso 2>/dev/null || $SUDO rm -rf $B/iso
    mkdir -p $B/iso/boot/grub $B/iso/carlos
    cp iso/boot/grub/grub.cfg $B/iso/boot/grub/
    cp -r pkgs/carlos-instalador/files/usr/share/carlos/grub $B/iso/boot/grub/carlos   # tema: fondo de Cain
    if [ "$BITS" = 32 ]; then           # el aspecto de CarlOS 32 va encima (files32/)
        cp -r pkgs/carlos-instalador/files32/usr/share/carlos/grub/. $B/iso/boot/grub/carlos/
        sed -i 's/^menuentry "CarlOS (/menuentry "CarlOS 32 (/' $B/iso/boot/grub/grub.cfg
    fi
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

cmd_run_iso() {           # live desde la ISO + disco virtual de 24 GB para instalar
    [ -f $B/carlos.iso ] || cmd_iso
    qemu_base; qemu_disk
    qemu-system-x86_64 "${QARGS[@]}" -cdrom $B/carlos.iso \
        -drive "file=$QDISK,format=qcow2,if=virtio" -boot d
}

cmd_run_disk() {          # arrancar lo que cinstall dejo en el disco virtual
    [ -f "$QDISK" ] || die "no hay $QDISK: instala primero con ./build.sh run-iso"
    qemu_base
    qemu-system-x86_64 "${QARGS[@]}" -drive "file=$QDISK,format=qcow2,if=virtio" -boot c
}

case "${1:-help}" in
    deps)    cmd_deps ;;
    sysroot) cmd_sysroot ;;
    pkgs)    cmd_pkgs ;;
    add)     shift; cmd_add "$@" ;;
    sfs)     cmd_sfs ;;
    initrd)  cmd_initrd ;;
    run)     cmd_run ;;
    iso)     cmd_iso ;;
    run-iso) cmd_run_iso ;;
    run-disk) cmd_run_disk ;;
    all)     cmd_initrd; cmd_sfs; cmd_iso ;;
    release) cmd_release ;;
    clean)   findmnt -rn -o TARGET | grep -qF "$(realpath -m $S)" && die "hay montajes en $S: sudo umount -R $S"
             rm -rf $B/rootfs $B/iso $B/kmods $B/repo $B/initrd.gz $B/carlos.sfs $B/carlos.iso $B/cinfo ;;
    *)       sed -n '2,25p' "$0" ;;
esac
