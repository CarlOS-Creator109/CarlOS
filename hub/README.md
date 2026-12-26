# hub: el repo externo de paquetes de CarlOS

    tu PC (crepo: compila y FIRMA) --> GitHub (release "paquetes": almacen) --> Render (server.py) --> cpkgs --> CarlOS

Es la receta del hub de BASIC-OS, con una diferencia: aqui lo que se baja se instala como **root**, asi que no hay subida
abierta con clave. El indice va firmado con tu llave privada, que solo esta en tu PC. Si alguien se mete a Render o a GitHub
y cambia algo, `cpkgs` lo rechaza.

Los paquetes pasan por Render conforme llegan de GitHub, sin guardarse ahi. Si Render esta caido, `cpkgs` usa el `espejo`.
El plan gratis incluye 5 GB de trafico al mes; si se acercan, pon la variable `PASAR=no` en Render y `cpkgs` baja directo de GitHub.

## Una sola vez

1. `./crepo llave` crea la llave (`~/.config/crepo/extra.pem`). **Guarda una copia en una USB** y no la subas a ningun lado.
2. Sube CarlOS a GitHub (con `hub/llave-publica.pem`) y corre `./crepo compilar && ./crepo publicar`.
3. En Render: New > Blueprint > el repo de CarlOS. Usa el `render.yaml`; no hay que poner ninguna clave.
4. Si la direccion no quedo `carlos-sikf.onrender.com`, cambiala en `cpkgs/cpkgs.conf`.

## Agregar un programa

    ./crepo nuevo mi-programa          # y llena paquetes/mi-programa/receta
    ./crepo compilar mi-programa
    ./crepo publicar

La receta es como las de `pkgs/` (y las de Arch), mas `makedepends`, `source` y `sha256sums`. Se compila en `raiz/`, un mini sistema
con los paquetes de Void y sin internet, como usuario normal. Lo que baje de internet va en `source` con su sha256.
Si cambias la receta pero no la version, sube `pkgrel`: lo publicado no se pisa.

## Si la gente quiere mandar paquetes

Que manden la **receta** (un pull request o un issue), nunca el `.cpk`. Tu la lees, la compilas y la firmas. Una receta corre
comandos en tu PC y su resultado se instala como root en la de otros: revisa a donde apuntan los `source` y que hace `build()`.
