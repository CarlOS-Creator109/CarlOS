#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build-repo.sh - compila los paquetes de CarlOS y arma el repo [carlos]
# Salida: build/repo/*.cpk + carlos.json     (lo llama ./build.sh pkgs; sin root)
set -e -o pipefail
cd "$(dirname "$0")"
OUT=$(realpath -m ../build/repo)
: "${OUT:?}"                            # nunca seguir con OUT vacio
mkdir -p "$OUT"
rm -f "$OUT"/*.cpk "$OUT"/*.pkg.tar.* "$OUT"/carlos.*

PKGS="cpkgs carlos-base carlos-runit carlos-cain cain-demonio cinfo carlos-instalador carlos-csound carlos-cnet carlos-cmedia"
if [ -f ../kernel/bzImage ] && [ -f ../kernel/modules.tar.gz ]; then
    PKGS="$PKGS linux-carlos"
else
    echo "== sin kernel/bzImage + modules.tar.gz: salto linux-carlos =="
fi
python3 -I ../cpkgs/cpkgs-build "$OUT" $PKGS
