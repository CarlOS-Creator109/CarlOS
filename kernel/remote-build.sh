#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# remote-build.sh - se ejecuta EN LA DELL (lo lanza dell-build.sh desde la Vaio por SSH)
# Variables:
#   KVER         version (ej. 7.4)
#   JOBS         hilos de make (por defecto nproc)
#   BASE         allmod    (por defecto) allmodconfig de upstream, SIN depuracion ni autotests:
#                            todos los drivers como modulos + carlos.fragment (lo del arranque =y).
#                            No depende de la config de ninguna distro.
#                debian    config de Debian 13 (kernel/debian-config-*) + carlos.fragment
#                defconfig kernel casi minimo + carlos.fragment (solo hardware comun)
#   BITS         32 = kernel i686 para CarlOS 32, en su propia carpeta (linux-KVER-32); por defecto 64
#   ONLY_CONFIG  1 = arma y revisa .config y se detiene (no compila)
# Espera en ~/carlos-kernel: carlos.fragment y base-debian.config (los copia dell-build.sh).
# Deja: linux-KVER/arch/x86/boot/bzImage  y  ~/carlos-kernel/modules.tar.gz
#
# OJO: un allmodconfig "pelado" activa KASAN, PROVE_LOCKING, KCOV, GCOV y todos los autotests:
# el kernel tarda minutos en arrancar, no llega a /init y los modulos pesan cientos de MB.
# Por eso BASE=allmod pasa por limpia_config(), y despues se revisa la config completa
# y el script se niega a compilar si aparece depuracion pesada.
set -e
[ -n "$KVER" ] || { echo "falta KVER"; exit 1; }
BASE=${BASE:-allmod}
W=$HOME/carlos-kernel
cd "$W"
SRC=linux-$KVER; TAR=$SRC; MODS=modules.tar.gz; MR=modroot
if [ "$BITS" = 32 ]; then
    export ARCH=i386
    SRC=linux-$KVER-32; MODS=modules32.tar.gz; MR=modroot32
    [ "$BASE" != debian ] || { echo "la config de Debian es de 64 bits: usa BASE=allmod o BASE=defconfig"; exit 1; }
fi

# una carpeta sin Makefile no es un arbol de fuentes (vacia, a medias, o solo con resultados
# viejos): no se borra, se aparta con otro nombre y se vuelve a extraer el tarball
if [ -d "$SRC" ] && [ ! -f "$SRC/Makefile" ]; then
    OLD="$SRC.sin-fuentes-$(date +%Y%m%d-%H%M%S)"
    echo "== $SRC no tiene Makefile: lo muevo a $OLD y extraigo de nuevo =="
    mv "$SRC" "$OLD"
fi
if [ ! -d "$SRC" ]; then
    # usa un tarball que ya tengas (en ~/carlos-kernel o en ~); si no, lo baja
    T=""
    for c in "$W/$TAR.tar.xz" "$HOME/$TAR.tar.xz"; do [ -f "$c" ] && T=$c && break; done
    if [ -z "$T" ]; then
        MAJOR=${KVER%%.*}
        URL=https://cdn.kernel.org/pub/linux/kernel/v$MAJOR.x/$TAR.tar.xz
        echo "== bajando $URL =="
        curl -fL -o "$W/$TAR.tar.xz" "$URL"
        T=$W/$TAR.tar.xz
    fi
    echo "== usando $T =="
    xz -t "$T" || { echo "el tarball esta incompleto o danado: borralo y vuelve a bajarlo"; exit 1; }
    if [ "$BITS" = 32 ]; then mkdir "$SRC.tmp" && tar xf "$T" -C "$SRC.tmp" --strip-components=1 && mv "$SRC.tmp" "$SRC"
    else tar xf "$T"; fi
fi

# Apaga depuracion, sanitizers, autotests y firma de modulos. Se itera porque algunas opciones
# de depuracion las vuelven a encender otras que las "seleccionan" (i915, red, lockdown...).
limpia_config() {
    local DIS="KASAN KCSAN KMSAN UBSAN KCOV GCOV_KERNEL PROVE_LOCKING LOCKDEP LOCK_STAT KUNIT
        FAULT_INJECTION RCU_TORTURE_TEST CRYPTO_SELFTESTS COMPILE_TEST WERROR RUNTIME_TESTING_MENU
        KGDB FUNCTION_TRACER STACK_TRACER BOOTTIME_TRACING DEBUG_INFO_BTF DEBUG_INFO_BTF_MODULES
        DEBUG_INFO_DWARF4 DEBUG_INFO_DWARF5 DEBUG_INFO_DWARF_TOOLCHAIN_DEFAULT MODULE_COMPRESS
        KFENCE NOTIFIER_ERROR_INJECTION SOFTLOCKUP_DETECTOR DETECT_HUNG_TASK SECURITY_LOCKDOWN_LSM
        MODULE_SIG MODULE_SIG_FORCE MODULE_SIG_ALL"
    local pass s args
    for pass in 1 2 3 4; do
        args=()
        for s in $DIS; do args+=( -d "$s" ); done
        # cualquier *_DEBUG*, *_SELFTEST(S), *_STARTUP_TEST, *_KUNIT_TEST, TEST_* (DYNAMIC_DEBUG y los DEBUG_FS se quedan)
        for s in $(grep -oE '^CONFIG_[A-Z0-9_]+=[ym]' .config | sed 's/^CONFIG_//; s/=.//' |
                   grep -E '(^DEBUG_[A-Z0-9_]+$|_DEBUG$|_DEBUG_[A-Z0-9_]+$|_SELFTESTS?$|_STARTUP_TEST$|_KUNIT_TEST$|^TEST_|^DEBUG_RODATA_TEST$)' |
                   grep -vE '^(DEBUG_INFO_NONE|DEBUG_FS|DEBUG_FS_ALLOW_ALL|DEBUG_KERNEL|DYNAMIC_DEBUG|DYNAMIC_DEBUG_CORE|DEBUG_BUGVERBOSE|DEBUG_BUGVERBOSE_DETAILED|DEBUG_MISC|DEBUG_PERF_USE_VMALLOC|DEBUG_SECTION_MISMATCH|DEBUG_DRIVER|DEBUG_DEVRES)$'); do
            args+=( -d "$s" )
        done
        scripts/config "${args[@]}" -e DEBUG_INFO_NONE \
                       --set-str SYSTEM_TRUSTED_KEYS "" --set-str SYSTEM_REVOCATION_KEYS ""
        make olddefconfig >/dev/null
    done
}

cd "$SRC"
STAMP=.carlos-base-$BASE
if [ ! -f .config ] || [ ! -f "$STAMP" ] || [ "$W/carlos.fragment" -nt .config ] \
   || { [ "$BASE" = debian ] && [ "$W/base-debian.config" -nt .config ]; }; then
    # arbol con otra config anterior (p.ej. un allmodconfig): limpiar para que no queden .ko viejos
    # que inflan modules.tar.gz. Si solo cambia el fragment (ya hay sello) no se limpia.
    [ -f "$STAMP" ] || make -s mrproper
    case "$BASE" in
    allmod)
        echo "== base: allmodconfig de upstream (sin depuracion) =="
        make allmodconfig
        limpia_config
        ;;
    debian)
        [ -f "$W/base-debian.config" ] || { echo "falta $W/base-debian.config (lo copia dell-build.sh)"; exit 1; }
        echo "== base: config de Debian 13 (kernel/debian-config-*) =="
        cp "$W/base-debian.config" .config
        # Lo que Debian trae y aqui estorba:
        #  - llaves de confianza de Canonical/Debian que no existen en el arbol (rompe make)
        #  - firma de modulos obligatoria (los modulos de CarlOS no se firman con llave de Debian)
        #  - BTF/DWARF: horas de compilacion y GB en la Dell, y pahole
        scripts/config --set-str SYSTEM_TRUSTED_KEYS "" \
                       --set-str SYSTEM_REVOCATION_KEYS "" \
                       -d MODULE_SIG_FORCE \
                       -d DEBUG_INFO_BTF -d DEBUG_INFO_BTF_MODULES \
                       -d DEBUG_INFO_DWARF_TOOLCHAIN_DEFAULT -e DEBUG_INFO_NONE \
                       -d MODULE_COMPRESS -d MODULE_COMPRESS_XZ -d MODULE_COMPRESS_ALL
        make olddefconfig
        ;;
    defconfig)
        echo "== base: defconfig =="
        make defconfig
        ;;
    *) echo "BASE debe ser allmod, debian o defconfig (recibi: $BASE)"; exit 1 ;;
    esac
    scripts/kconfig/merge_config.sh -m .config "$W/carlos.fragment"
    # 32 bits: hasta ~3.5 GB de RAM y sin PAE, que algunos Pentium M no tienen. Los discos IDE y SATA de esa epoca van
    # integrados: si fueran modulos, el live no encontraria su propio CD/disco para poder cargarlos.
    if [ "$BITS" = 32 ]; then
        scripts/config -d 64BIT -e M686 -e SMP -d NOHIGHMEM -e HIGHMEM4G -d X86_PAE -e X86_GENERIC --set-str LOCALVERSION "-carlos32"
        for s in PATA_VIA PATA_SIS PATA_ALI PATA_AMD PATA_ATIIXP PATA_SERVERWORKS PATA_JMICRON PATA_CMD64X PATA_SIL680 PATA_OLDPIIX \
                 PATA_MPIIX PATA_HPT366 PATA_HPT37X PATA_IT821X PATA_PDC2027X PATA_PDC_OLD PATA_SCH PATA_CS5536 \
                 SATA_VIA SATA_SIS SATA_NV SATA_SIL SATA_SIL24 SATA_ULI SATA_SVW SATA_PROMISE; do scripts/config -e $s; done
    fi
    make olddefconfig
    rm -f .carlos-base-*; touch "$STAMP"
fi

# ---------------------------------------------------------------- revision de la config
# 1) no puede haber depuracion pesada  2) lo que el initramfs necesita tiene que ser =y
MAL=0
for s in KASAN KCSAN KMSAN UBSAN KCOV GCOV_KERNEL PROVE_LOCKING LOCKDEP DEBUG_OBJECTS \
         DMA_API_DEBUG DEBUG_PAGEALLOC SLUB_DEBUG_ON DEBUG_KMEMLEAK \
         FTRACE_STARTUP_TEST RING_BUFFER_STARTUP_TEST FAULT_INJECTION KUNIT RCU_TORTURE_TEST \
         CRYPTO_SELFTESTS DEBUG_VM DEBUG_TEST_DRIVER_REMOVE MODULE_SIG_FORCE \
         SECURITY_LOADPIN SECURITY_LOADPIN_ENFORCE OF_UNITTEST DEBUG_DRIVER PANIC_ON_OOPS; do
    if grep -qE "^CONFIG_$s=[ym]" .config; then echo "MAL: CONFIG_$s esta activado"; MAL=1; fi
done
for s in BINFMT_SCRIPT BINFMT_ELF DEVTMPFS DEVTMPFS_MOUNT TMPFS BLK_DEV_INITRD RD_GZIP VT VT_CONSOLE \
         INPUT_EVDEV HID USB_HID HID_GENERIC SERIO_I8042 KEYBOARD_ATKBD \
         USB_XHCI_HCD USB_EHCI_HCD USB_OHCI_HCD USB_UHCI_HCD USB_STORAGE SCSI BLK_DEV_SD BLK_DEV_SR \
         ATA SATA_AHCI ATA_PIIX BLK_DEV_LOOP ISO9660_FS SQUASHFS SQUASHFS_ZSTD OVERLAY_FS EXT4_FS \
         VFAT_FS DRM DRM_SIMPLEDRM FB FRAMEBUFFER_CONSOLE VIRTIO_BLK VIRTIO_PCI VIRTIO_NET E1000 R8169; do
    grep -qE "^CONFIG_$s=y" .config || { echo "MAL: CONFIG_$s deberia ser =y: $(grep -E "^(# )?CONFIG_$s[ =]" .config || echo 'no existe')"; MAL=1; }
done
if [ "$BITS" = 32 ]; then
    for s in X86_32 M686 HIGHMEM4G PATA_VIA PATA_SIS SATA_SIL; do grep -q "^CONFIG_$s=y" .config || { echo "MAL: CONFIG_$s deberia ser =y"; MAL=1; }; done
    ! grep -qE "^CONFIG_(64BIT|X86_PAE)=y" .config || { echo "MAL: quedo de 64 bits o con PAE"; MAL=1; }
fi
if [ "$MAL" = 1 ]; then
    echo "== la config no sirve para el live: corrige carlos.fragment (o la base) y repite =="
    exit 1
fi
echo "== config OK: $(grep -c '=y$' .config) integradas, $(grep -c '=m$' .config) modulos =="
[ -z "$ONLY_CONFIG" ] || { echo "== ONLY_CONFIG: me detengo aqui =="; exit 0; }

JOBS=${JOBS:-$(nproc)}
echo "== compilando kernel + modulos con -j$JOBS =="
make -j"$JOBS" bzImage modules

echo "== empaquetando modulos =="
rm -rf "$W/$MR"
make -s modules_install INSTALL_MOD_PATH="$W/$MR/usr" INSTALL_MOD_STRIP=1
tar czf "$W/$MODS" -C "$W/$MR" usr
ls -lh arch/x86/boot/bzImage "$W/$MODS"
