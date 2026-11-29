#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# dell-build.sh - corre en la VAIO: manda la compilacion del kernel a la Dell y
# trae de vuelta kernel/bzImage.
#
#   DELL=linuxdell@10.42.0.68 ./kernel/dell-build.sh        # IP/usuario de la Dell
#   KVER=7.1.8 ./kernel/dell-build.sh                       # version (por defecto la del kernel de la Vaio)
#   BASE=defconfig ./kernel/dell-build.sh                  # kernel minimo en vez de la config universal de Arch
#   JOBS=9 ./kernel/dell-build.sh                           # hilos de make (por defecto, los nucleos de la Dell)
#   ./kernel/dell-build.sh menuconfig                       # abre menuconfig en la Dell y luego compila
set -e
cd "$(dirname "$0")"
DELL=${DELL:-linuxdell@10.42.0.68}
KVER=${KVER:-$(uname -r | sed 's/-.*//')}
echo "== Dell: $DELL   kernel: $KVER =="

ssh "$DELL" 'mkdir -p ~/carlos-kernel'
scp -q carlos.fragment "$DELL":carlos-kernel/carlos.fragment

if [ "$1" = menuconfig ]; then
    ssh -t "$DELL" "cd ~/carlos-kernel/linux-$KVER 2>/dev/null || { echo 'primero compila una vez sin menuconfig'; exit 1; }; make menuconfig"
fi

ssh "$DELL" "KVER=$KVER JOBS=${JOBS:-} BASE=${BASE:-arch} bash -s" < remote-build.sh
scp "$DELL":carlos-kernel/linux-"$KVER"/arch/x86/boot/bzImage bzImage
scp "$DELL":carlos-kernel/modules.tar.gz modules.tar.gz
scp "$DELL":carlos-kernel/linux-"$KVER"/.config config   # la config exacta (va en el release)
echo "== listo: kernel/bzImage ($(du -h bzImage | cut -f1)) y kernel/modules.tar.gz ($(du -h modules.tar.gz | cut -f1)) =="
