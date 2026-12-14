#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build-repo.sh - compila los paquetes de CarlOS y arma el repo [carlos]
# Salida: build/repo/*.pkg.tar.zst + carlos.db.tar.zst
# (lo llama ./build.sh pkgs; makepkg NO se corre como root)
set -e -o pipefail
cd "$(dirname "$0")"
OUT=$(realpath -m ../build/repo)
: "${OUT:?}"                            # nunca seguir con OUT vacio
mkdir -p "$OUT"
rm -f "$OUT"/*.pkg.tar.* "$OUT"/carlos.db* "$OUT"/carlos.files* "$OUT"/*.log

PKGS="carlos-base carlos-cain cinfo carlos-instalador carlos-csound carlos-cnet carlos-cmedia"
if [ -f ../kernel/bzImage ] && [ -f ../kernel/modules.tar.gz ]; then
    PKGS="$PKGS linux-carlos"
else
    echo "== sin kernel/bzImage + modules.tar.gz: salto linux-carlos =="
fi

for p in $PKGS; do
    echo "== paquete: $p =="
    if ! ( cd "$p" && PKGDEST="$OUT" PKGEXT=.pkg.tar.zst \
            makepkg -f -d --noconfirm --noprogressbar > "$OUT/$p.log" 2>&1 ); then
        echo "ERROR compilando $p; ultimas lineas de build/repo/$p.log:"
        tail -15 "$OUT/$p.log"
        exit 1
    fi
    rm -rf "$p/src" "$p/pkg"
done

cd "$OUT"
rm -f ./*-debug-*.pkg.tar.zst          # por si makepkg.conf genera paquetes -debug
repo-add -q carlos.db.tar.zst ./*.pkg.tar.zst
echo "== repo [carlos] listo en build/repo =="
ls -1 "$OUT"/*.pkg.tar.zst | sed 's|.*/|   |'
