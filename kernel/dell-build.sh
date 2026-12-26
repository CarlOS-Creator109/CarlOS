#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# dell-build.sh - corre en la VAIO: manda la compilacion del kernel a la Dell y
# trae de vuelta kernel/bzImage.
#
#   DELL=linuxdell@192.168.1.70 ./kernel/dell-build.sh        # IP/usuario de la Dell
#   KVER=7.1.8 ./kernel/dell-build.sh                       # version (por defecto 7.4)
#   BASE=debian ./kernel/dell-build.sh                     # base: config de Debian 13 (por defecto es allmodconfig de upstream sin depuracion)
#   ONLY_CONFIG=1 ./kernel/dell-build.sh                   # solo arma y revisa la config (rapido), no compila
#   JOBS=9 ./kernel/dell-build.sh                           # hilos de make (por defecto, los nucleos de la Dell)
#   ./kernel/dell-build.sh menuconfig                       # abre menuconfig en la Dell y luego compila
set -e
cd "$(dirname "$0")"
DELL=${DELL:-linuxdell@192.168.1.70}
KVER=${KVER:-7.4}
echo "== Dell: $DELL   kernel: $KVER =="

ssh "$DELL" 'mkdir -p ~/carlos-kernel'
scp -q carlos.fragment "$DELL":carlos-kernel/carlos.fragment
DEB=$(ls debian-config-* 2>/dev/null | tail -1)      # config base de Debian 13 que va en kernel/
[ -n "$DEB" ] && scp -q "$DEB" "$DELL":carlos-kernel/base-debian.config

if [ "$1" = menuconfig ]; then
    ssh -t "$DELL" "cd ~/carlos-kernel/linux-$KVER 2>/dev/null || { echo 'primero compila una vez sin menuconfig'; exit 1; }; make menuconfig"
fi

ssh "$DELL" "KVER=$KVER JOBS=${JOBS:-} BASE=${BASE:-allmod} ONLY_CONFIG=${ONLY_CONFIG:-} bash -s" < remote-build.sh
[ -z "$ONLY_CONFIG" ] || { echo "== ONLY_CONFIG: config revisada, no se compilo =="; exit 0; }
scp "$DELL":carlos-kernel/linux-"$KVER"/arch/x86/boot/bzImage bzImage
scp "$DELL":carlos-kernel/modules.tar.gz modules.tar.gz
scp "$DELL":carlos-kernel/linux-"$KVER"/.config config   # la config exacta (va en el release)
echo "== listo: kernel/bzImage ($(du -h bzImage | cut -f1)) y kernel/modules.tar.gz ($(du -h modules.tar.gz | cut -f1)) =="
