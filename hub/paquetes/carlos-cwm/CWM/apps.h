/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef APPS_H
#define APPS_H
enum { C_ACCES, C_GRAF, C_INTER, C_JUEGOS, C_MULTI, C_OFI, C_PROG, C_EDU, C_CONF, C_SIS, C_OTROS, N_CAT };
extern const char *cat_nombre[N_CAT];

typedef struct {
    char *nombre, *cmd, *icono, *busca;         /* busca: nombre, tipo y palabras clave, sin acentos y en minusculas */
    int cat, terminal;
} App;

extern App *apps;                               /* ordenados por nombre */
extern int n_apps;
extern char **comandos;                         /* todo lo ejecutable del PATH, ordenado */
extern int n_comandos;

int apps_actualiza(void);                       /* vuelve a leer solo si cambio algo; 1 = cambio */
void apps_norm(char *dst, const char *src, int n);      /* minusculas y sin acentos (UTF-8) */
void apps_en_terminal(char *dst, int n, const char *cmd, int esperar);
#endif
