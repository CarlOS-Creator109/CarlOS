#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build-repo.sh - compila los paquetes de CarlOS y arma el repo [carlos]
# Salida: build/repo/*.cpk + carlos.json     (lo llama ./build.sh pkgs; sin root)
set -e -o pipefail
cd "$(dirname "$0")"
OUT=$(realpath -m "../${CARLOS_B:-build}/repo")
KD=../${CARLOS_KD:-kernel}
[ "$CPKGS_ARCH" != i686 ] || export PATH="$PWD/32:$PATH"       # aqui hay un gcc que compila para 32 bits
: "${OUT:?}"                            # nunca seguir con OUT vacio
mkdir -p "$OUT"
rm -f "$OUT"/*.cpk "$OUT"/*.pkg.tar.* "$OUT"/carlos.*

PKGS="cpkgs carlos-base carlos-runit carlos-cain cain-demonio cinfo carlos-instalador carlos-csound carlos-cnet carlos-cmedia"
if [ -f "$KD/bzImage" ] && [ -f "$KD/modules.tar.gz" ]; then
    PKGS="$PKGS linux-carlos"
else
    echo "== sin $KD/bzImage + modules.tar.gz: salto linux-carlos =="
fi
python3 -I ../cpkgs/cpkgs-build "$OUT" $PKGS
