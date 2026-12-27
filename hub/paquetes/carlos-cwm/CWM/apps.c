/* SPDX-License-Identifier: GPL-2.0-or-later
 * Programas instalados para el menu de CWM: lee los .desktop (los mismos que usan LXDE, Xfce...) y el PATH. */
#define _GNU_SOURCE
#include "apps.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *cat_nombre[N_CAT] = { "Accesorios", "Gráficos", "Internet", "Juegos", "Multimedia", "Oficina", "Programación",
                                  "Educación", "Configuración", "Sistema", "Otros" };
App *apps;
int n_apps;
char **comandos;
int n_comandos;
static char **ids;                      /* para que ~/.local/share tape al del sistema */
static int n_ids;
static unsigned long marca = 1;

static char *copia(const char *s) { char *d = strdup(s ? s : ""); if (!d) abort(); return d; }

void apps_norm(char *dst, const char *src, int n)
{
    static const char tabla[] = "aaaaaaaceeeeiiiidnooooo-ouuuuypsaaaaaaaceeeeiiiidnooooo-ouuuuypy";     /* U+00C0..U+00FF */
    int k = 0;
    for (const unsigned char *s = (const unsigned char *)src; *s && k < n - 1; s++) {
        if (*s == 0xC3 && (s[1] & 0xC0) == 0x80) { dst[k++] = tabla[s[1] & 63]; s++; }
        else dst[k++] = *s < 128 ? (char)tolower(*s) : (char)*s;
    }
    dst[k] = 0;
}

static int instalado(const char *prog)
{
    if (strchr(prog, '/')) return access(prog, X_OK) == 0;
    const char *p = getenv("PATH");
    char f[600];
    while (p && *p) {
        size_t n = strcspn(p, ":");
        snprintf(f, sizeof f, "%.*s/%s", (int)n, p, prog);
        if (access(f, X_OK) == 0) return 1;
        p += n; if (*p) p++;
    }
    return 0;
}

/* xterm y lxterminal quieren el comando en una sola palabra; los demas, separado */
void apps_en_terminal(char *dst, int n, const char *cmd, int esperar)
{
    static const char *t[] = { "cterminal", "lxterminal", "xterm", "urxvt", "st", "xfce4-terminal", "x-terminal-emulator" };
    char q[1400]; int k = 0, i;
    for (const char *s = cmd; *s && k < (int)sizeof q - 100; s++) {
        if (*s == '\'') { memcpy(q + k, "'\\''", 4); k += 4; } else q[k++] = *s;
    }
    q[k] = 0;
    if (esperar) strcat(q, "; printf \"\\n[Enter para cerrar] \"; read x");
    for (i = 0; i < 6 && !instalado(t[i]); i++) ;
    if (i < 3) snprintf(dst, (size_t)n, "exec %s -e '%s'", t[i], q);
    else if (i == 5) snprintf(dst, (size_t)n, "exec xfce4-terminal -x sh -c '%s'", q);
    else snprintf(dst, (size_t)n, "exec %s -e sh -c '%s'", t[i], q);
}

/* ---------------------------------------------------------------- .desktop */
static int tiene(const char *lista, const char *que)            /* "A;B;C;" */
{
    size_t n = strlen(que);
    for (const char *p = lista; p && *p; ) {
        size_t k = strcspn(p, ";");
        if (k == n && !strncmp(p, que, n)) return 1;
        p += k; if (*p) p++;
    }
    return 0;
}

static int categoria(const char *c)
{
    static const struct { const char *n; int c; } m[] = {
        { "Settings", C_CONF }, { "Game", C_JUEGOS }, { "Network", C_INTER }, { "Development", C_PROG }, { "Office", C_OFI },
        { "Graphics", C_GRAF }, { "AudioVideo", C_MULTI }, { "Audio", C_MULTI }, { "Video", C_MULTI }, { "Education", C_EDU },
        { "Science", C_EDU }, { "System", C_SIS }, { "Utility", C_ACCES } };
    for (unsigned i = 0; i < sizeof m / sizeof *m; i++) if (tiene(c, m[i].n)) return m[i].c;
    return C_OTROS;
}

static void escapes(char *s)            /* \s \n \t \\ */
{
    char *w = s;
    for (; *s; s++) {
        if (*s != '\\' || !s[1]) { *w++ = *s; continue; }
        s++;
        *w++ = *s == 's' ? ' ' : *s == 'n' ? '\n' : *s == 't' ? '\t' : *s;
    }
    *w = 0;
}

static void limpia_exec(char *dst, size_t n, const char *ex, const char *nombre)      /* quita %f %U ... */
{
    size_t k = 0;
    for (; *ex && k < n - 1; ex++) {
        if (*ex != '%') { dst[k++] = *ex; continue; }
        if (!*++ex) break;
        if (*ex == '%') dst[k++] = '%';
        else if (*ex == 'c') k += (size_t)snprintf(dst + k, n - k, "'%s'", strchr(nombre, '\'') ? "" : nombre);
        if (k >= n) k = n - 1;
    }
    while (k && dst[k - 1] == ' ') k--;
    dst[k] = 0;
}

static char lang[2][24];
static void lee_idioma(void)            /* es_MX.UTF-8 -> es_MX, es */
{
    const char *e = getenv("LC_ALL");
    if (!e || !*e) e = getenv("LC_MESSAGES");
    if (!e || !*e) e = getenv("LANG");
    snprintf(lang[0], sizeof lang[0], "%.*s", (int)strcspn(e ? e : "", ".@"), e ? e : "");
    snprintf(lang[1], sizeof lang[1], "%.*s", (int)strcspn(lang[0], "_"), lang[0]);
}

/* clave o clave[idioma]; guarda la mejor traduccion */
static void campo(const char *l, const char *clave, char *dst, size_t n, int *nivel)
{
    size_t k = strlen(clave);
    if (strncmp(l, clave, k)) return;
    const char *p = l + k; int nv = 1;
    if (*p == '[') {
        size_t t = strcspn(p + 1, "]");
        nv = t && strlen(lang[0]) == t && !strncmp(p + 1, lang[0], t) ? 3 : t && strlen(lang[1]) == t && !strncmp(p + 1, lang[1], t) ? 2 : 0;
        p += t + 2;
    }
    while (*p == ' ') p++;
    if (*p != '=' || nv <= *nivel) return;
    p++; while (*p == ' ') p++;
    snprintf(dst, n, "%s", p);
    *nivel = nv;
}

static void lee_desktop(const char *ruta)
{
    char l[2048], nombre[200] = "", gen[200] = "", claves[400] = "", ex[1024] = "", ic[300] = "", cat[400] = "", solo[200] = "", no[200] = "",
         tipo[40] = "", tr[300] = "", nd[10] = "", hid[10] = "", term[10] = "";
    int v[13] = { 0 }, dentro = 0;
    FILE *f = fopen(ruta, "r");
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (l[0] == '[') { if (dentro) break; dentro = !strcmp(l, "[Desktop Entry]"); continue; }
        if (!dentro || l[0] == '#') continue;
#define K(i, c, d) campo(l, c, d, sizeof d, &v[i])
        K(0, "Name", nombre); K(1, "GenericName", gen); K(2, "Keywords", claves); K(3, "Exec", ex); K(4, "Icon", ic);
        K(5, "Categories", cat); K(6, "OnlyShowIn", solo); K(7, "NotShowIn", no); K(8, "Type", tipo); K(9, "TryExec", tr);
        K(10, "NoDisplay", nd); K(11, "Hidden", hid); K(12, "Terminal", term);
    }
    fclose(f);
    if (strcmp(tipo, "Application") || !nombre[0] || !ex[0] || !strcmp(nd, "true") || !strcmp(hid, "true")) return;
    if ((solo[0] && !tiene(solo, "CWM") && !tiene(solo, "LXDE")) || tiene(no, "CWM") || (tr[0] && !instalado(tr))) return;
    escapes(nombre); escapes(ex);
    char cmd[1024], junto[1900], norm[1900];
    limpia_exec(cmd, sizeof cmd, ex, nombre);
    snprintf(junto, sizeof junto, "%s\n%s\n%s\n%s\n%s", nombre, gen, cat_nombre[categoria(cat)], claves, cmd);
    apps_norm(norm, junto, sizeof norm);
    if (n_apps % 64 == 0 && !(apps = realloc(apps, (size_t)(n_apps + 64) * sizeof *apps))) abort();
    apps[n_apps++] = (App){ copia(nombre), copia(cmd), copia(ic), copia(norm), categoria(cat), !strcmp(term, "true") };
}

static void recorre(const char *base, const char *sub, int nivel)
{
    char d[700], p[1000], id[400]; struct dirent *e; struct stat st;
    snprintf(d, sizeof d, "%s/%s", base, sub);
    DIR *dir = opendir(d);
    if (!dir) return;
    while ((e = readdir(dir))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        snprintf(id, sizeof id, "%.140s%s%.250s", sub, *sub ? "/" : "", e->d_name);
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (nivel < 3) recorre(base, id, nivel + 1); continue; }
        size_t n = strlen(id);
        if (n < 8 || strcmp(id + n - 8, ".desktop")) continue;
        for (char *s = id; *s; s++) if (*s == '/') *s = '-';
        int rep = 0;
        for (int i = 0; i < n_ids; i++) if (!strcmp(ids[i], id)) { rep = 1; break; }
        if (rep) continue;
        if (n_ids % 64 == 0 && !(ids = realloc(ids, (size_t)(n_ids + 64) * sizeof *ids))) abort();
        ids[n_ids++] = copia(id);
        lee_desktop(p);
    }
    closedir(dir);
}

/* ---------------------------------------------------------------- todo junto */
static int dirs_datos(char d[][400], int max)
{
    const char *h = getenv("XDG_DATA_HOME"), *s = getenv("XDG_DATA_DIRS"), *home = getenv("HOME");
    int n = 0;
    if (h && *h) snprintf(d[n++], 400, "%.380s/applications", h);
    else snprintf(d[n++], 400, "%.350s/.local/share/applications", home ? home : "");
    if (!s || !*s) s = "/usr/local/share:/usr/share";
    while (*s && n < max) {
        size_t k = strcspn(s, ":");
        if (k) snprintf(d[n++], 400, "%.*s/applications", (int)(k > 380 ? 380 : k), s);
        s += k; if (*s) s++;
    }
    return n;
}

static int por_nombre(const void *a, const void *b) { return strcmp(((const App *)a)->busca, ((const App *)b)->busca); }
static int por_texto(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void lee_comandos(void)
{
    const char *p = getenv("PATH");
    char d[500], f[900]; struct dirent *e; struct stat st;
    while (p && *p) {
        size_t n = strcspn(p, ":");
        snprintf(d, sizeof d, "%.*s", (int)n, p);
        p += n; if (*p) p++;
        DIR *dir = opendir(d);
        while (dir && (e = readdir(dir))) {
            snprintf(f, sizeof f, "%s/%s", d, e->d_name);
            if (e->d_name[0] == '.' || stat(f, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & 0111)) continue;
            if (n_comandos % 256 == 0 && !(comandos = realloc(comandos, (size_t)(n_comandos + 256) * sizeof *comandos))) abort();
            comandos[n_comandos++] = copia(e->d_name);
        }
        if (dir) closedir(dir);
    }
    qsort(comandos, (size_t)n_comandos, sizeof *comandos, por_texto);
    int k = 0;                                                  /* /bin y /usr/bin suelen ser lo mismo */
    for (int i = 0; i < n_comandos; i++) {
        if (k && !strcmp(comandos[k - 1], comandos[i])) free(comandos[i]);
        else comandos[k++] = comandos[i];
    }
    n_comandos = k;
}

int apps_actualiza(void)
{
    char d[24][400]; struct stat st;
    int n = dirs_datos(d, 24);
    unsigned long m = 7;
    for (int i = 0; i < n; i++) if (!stat(d[i], &st)) m = m * 31 + (unsigned long)st.st_mtim.tv_sec * 1000 + (unsigned long)st.st_mtim.tv_nsec / 1000000 + (unsigned long)i;
    for (const char *p = getenv("PATH"); p && *p; ) {
        size_t k = strcspn(p, ":"); char b[500];
        snprintf(b, sizeof b, "%.*s", (int)k, p);
        if (!stat(b, &st)) m = m * 31 + (unsigned long)st.st_mtim.tv_sec;
        p += k; if (*p) p++;
    }
    if (m == marca) return 0;
    marca = m;
    for (int i = 0; i < n_apps; i++) { free(apps[i].nombre); free(apps[i].cmd); free(apps[i].icono); free(apps[i].busca); }
    for (int i = 0; i < n_comandos; i++) free(comandos[i]);
    for (int i = 0; i < n_ids; i++) free(ids[i]);
    free(apps); free(comandos); free(ids);
    apps = NULL; comandos = NULL; ids = NULL; n_apps = n_comandos = n_ids = 0;
    lee_idioma();
    for (int i = 0; i < n; i++) recorre(d[i], "", 0);
    if (n_apps) qsort(apps, (size_t)n_apps, sizeof *apps, por_nombre);
    lee_comandos();
    return 1;
}

#ifdef PRUEBA
int main(void)
{
    apps_actualiza();
    for (int i = 0; i < n_apps; i++) printf("%-14s %-32s %s%s  [%s]\n", cat_nombre[apps[i].cat], apps[i].nombre, apps[i].terminal ? "(terminal) " : "", apps[i].cmd, apps[i].icono);
    printf("%d programas, %d comandos; segunda lectura: %d\n", n_apps, n_comandos, apps_actualiza());
}
#endif
