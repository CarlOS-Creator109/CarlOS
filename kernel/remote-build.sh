#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# remote-build.sh - se ejecuta EN LA DELL (lo lanza dell-build.sh desde la Vaio por SSH)
# Variables:
#   KVER  version (ej. 7.3.6)
#   JOBS  hilos de make (por defecto nproc)
#   BASE  arch (config del kernel de Arch que corre la Dell, universal) | defconfig (minima)
# Espera ~/carlos-kernel/carlos.fragment ya copiado.
# Deja: linux-KVER/arch/x86/boot/bzImage  y  ~/carlos-kernel/modules.tar.gz
set -e
[ -n "$KVER" ] || { echo "falta KVER"; exit 1; }
BASE=${BASE:-arch}
W=$HOME/carlos-kernel
cd "$W"
SRC=linux-$KVER

if [ ! -d "$SRC" ]; then
    # usa un tarball que ya tengas (en ~/carlos-kernel o en ~); si no, lo baja
    T=""
    for c in "$W/$SRC.tar.xz" "$HOME/$SRC.tar.xz"; do [ -f "$c" ] && T=$c && break; done
    if [ -z "$T" ]; then
        MAJOR=${KVER%%.*}
        URL=https://cdn.kernel.org/pub/linux/kernel/v$MAJOR.x/linux-$KVER.tar.xz
        echo "== bajando $URL =="
        curl -fL -o "$W/$SRC.tar.xz" "$URL"
        T=$W/$SRC.tar.xz
    fi
    echo "== usando $T =="
    xz -t "$T" || { echo "el tarball esta incompleto o danado: borralo y vuelve a bajarlo"; exit 1; }
    tar xf "$T"
fi

cd "$SRC"
STAMP=.carlos-base-$BASE
if [ ! -f .config ] || [ ! -f "$STAMP" ] || [ "$W/carlos.fragment" -nt .config ]; then
    if [ "$BASE" = arch ] && [ -r /proc/config.gz ]; then
        echo "== base: config del kernel de Arch ($(uname -r)) =="
        zcat /proc/config.gz > .config
    else
        echo "== base: defconfig =="
        make defconfig
    fi
    scripts/kconfig/merge_config.sh -m .config "$W/carlos.fragment"
    make olddefconfig
    rm -f .carlos-base-*; touch "$STAMP"
fi

JOBS=${JOBS:-$(nproc)}
echo "== compilando kernel + modulos con -j$JOBS =="
make -j"$JOBS" bzImage modules

echo "== empaquetando modulos =="
rm -rf "$W/modroot"
make -s modules_install INSTALL_MOD_PATH="$W/modroot/usr" INSTALL_MOD_STRIP=1
tar czf "$W/modules.tar.gz" -C "$W/modroot" usr
ls -lh arch/x86/boot/bzImage "$W/modules.tar.gz"
