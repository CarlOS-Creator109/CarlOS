// SPDX-License-Identifier: GPL-2.0-or-later
/* cinfo - informacion del sistema CarlOS, estilo fastfetch
 *
 *   gcc -O2 -static -o cinfo cinfo.c
 *
 * Sin argumentos: logo de Cain + datos con colores.
 * Con banderas imprime solo un dato (lo usa cinit):
 *   --kbd --mouse --other --cpu --gpu --ram --disks --net --others
 *   --type MS TEXTO   escribe TEXTO letra por letra (MS ms entre letras)
 *   --cain            la ficha oficial de Cain
 * CINFO_ROOT=/ruta  antepone un prefijo a /proc y /sys (para pruebas).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <ctype.h>
#include <sys/utsname.h>
#include <time.h>

static const char *ROOT = "";
static int use_color = 1;

/* ---------- utilidades ---------- */
static int readf(const char *p, char *buf, size_t n)
{
    char full[512];
    snprintf(full, sizeof full, "%s%s", ROOT, p);
    FILE *f = fopen(full, "r");
    buf[0] = 0;
    if (!f) return 0;
    size_t r = fread(buf, 1, n - 1, f);
    buf[r] = 0;
    fclose(f);
    while (r > 0 && (buf[r-1] == '\n' || buf[r-1] == '\r' || buf[r-1] == ' '))
        buf[--r] = 0;
    return 1;
}

static void squeeze(char *s)           /* colapsa espacios repetidos */
{
    char *w = s; int sp = 0;
    while (*s == ' ') s++;
    for (; *s; s++) {
        if (*s == ' ') { if (!sp) *w++ = ' '; sp = 1; }
        else { *w++ = *s; sp = 0; }
    }
    while (w > s && w[-1] == ' ') w--;
    *w = 0;
}

typedef struct { char *it[32]; int n; } List;

static void ladd(List *l, const char *s)
{
    if (!*s) return;
    for (int i = 0; i < l->n; i++) if (!strcmp(l->it[i], s)) return;
    if (l->n < 32) l->it[l->n++] = strdup(s);
}

static void ljoin(List *l, char *out, size_t n, int max)
{
    out[0] = 0;
    for (int i = 0; i < l->n && i < max; i++) {
        if (i) strncat(out, ", ", n - strlen(out) - 1);
        strncat(out, l->it[i], n - strlen(out) - 1);
    }
    if (l->n > max) {
        char t[32];
        snprintf(t, sizeof t, " (+%d)", l->n - max);
        strncat(out, t, n - strlen(out) - 1);
    }
    if (!l->n) snprintf(out, n, "(ninguno)");
}

/* ---------- entradas: teclado / mouse / otros ---------- */
static int noise(const char *name)
{
    static const char *bad[] = { "Button", "Bus", "Switch", "Speaker",
        "Consumer", "System Control", "HDA", "Headphone", "Mic", "Jack",
        "HDMI", "Hotkeys", "Camera", "Webcam", NULL };
    for (int i = 0; bad[i]; i++) if (strstr(name, bad[i])) return 1;
    return 0;
}

static void input_devs(List *kbd, List *mouse, List *other)
{
    char full[512], line[512], name[256] = "";
    snprintf(full, sizeof full, "%s/proc/bus/input/devices", ROOT);
    FILE *f = fopen(full, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "N: Name=\"", 9)) {
            char *q = line + 9, *e = strrchr(q, '"');
            if (e) *e = 0;
            snprintf(name, sizeof name, "%s", q);
        } else if (!strncmp(line, "H: Handlers=", 12)) {
            if (strstr(line, "mouse"))                     ladd(mouse, name);
            else if (strstr(line, "kbd") && (strstr(line, "leds") || strcasestr(name, "keyboard"))) ladd(kbd, name);
            else if (!noise(name))                         ladd(other, name);
        }
    }
    fclose(f);
}

/* ---------- CPU / RAM ---------- */
static void get_cpu(char *out, size_t n)
{
    char full[512], line[512], model[256] = "";
    int cnt = 0;
    snprintf(full, sizeof full, "%s/proc/cpuinfo", ROOT);
    FILE *f = fopen(full, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "processor", 9)) cnt++;
            else if (!model[0] && !strncmp(line, "model name", 10)) {
                char *c = strchr(line, ':');
                if (c) { snprintf(model, sizeof model, "%s", c + 1); }
                char *nl = strchr(model, '\n'); if (nl) *nl = 0;
                squeeze(model);
            }
        }
        fclose(f);
    }
    snprintf(out, n, "%s x%d", model[0] ? model : "desconocida", cnt);
}

static void get_ram(char *out, size_t n)
{
    char full[512], line[256];
    long tot = 0, av = 0;
    snprintf(full, sizeof full, "%s/proc/meminfo", ROOT);
    FILE *f = fopen(full, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "MemTotal:", 9))     tot = atol(line + 9);
            if (!strncmp(line, "MemAvailable:", 13)) av  = atol(line + 13);
        }
        fclose(f);
    }
    snprintf(out, n, "%ld MB / %ld MB", (tot - av) / 1024, tot / 1024);
}

/* ---------- GPU (busca por PCI, no necesita driver) ---------- */
struct gpu_id { unsigned v, d; const char *name; };
static const struct gpu_id gpus[] = {
    { 0x1002, 0x9712, "Radeon HD 4225/4250 (RS880M)" },
    { 0x1002, 0x9715, "Radeon HD 4250 (RS880)" },
    { 0x8086, 0x0102, "HD Graphics 2000 (Sandy Bridge)" },
    { 0x8086, 0x0112, "HD Graphics 3000 (Sandy Bridge)" },
    { 0x1234, 0x1111, "Standard VGA" },
    { 0x1013, 0x00b8, "GD 5446" },
    { 0x15ad, 0x0405, "SVGA II" },
    { 0x1af4, 0x1050, "virtio GPU" },
    { 0x80ee, 0xbeef, "VirtualBox Graphics" },
    { 0, 0, NULL }
};
static const char *vendor_name(unsigned v)
{
    switch (v) {
    case 0x1002: return "AMD/ATI";
    case 0x8086: return "Intel";
    case 0x10de: return "NVIDIA";
    case 0x1234: return "QEMU";
    case 0x15ad: return "VMware";
    case 0x80ee: return "VirtualBox";
    case 0x1af4: return "virtio";
    case 0x1013: return "Cirrus";
    }
    return "?";
}

static void get_gpu(char *out, size_t n)
{
    char dir[512], p[600], b[64];
    List l = { {0}, 0 };
    snprintf(dir, sizeof dir, "%s/sys/bus/pci/devices", ROOT);
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/class", e->d_name);
            if (!readf(p, b, sizeof b)) continue;
            if ((strtoul(b, NULL, 16) >> 16) != 0x03) continue;   /* display */
            unsigned v, dv;
            snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/vendor", e->d_name);
            readf(p, b, sizeof b); v = strtoul(b, NULL, 16);
            snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/device", e->d_name);
            readf(p, b, sizeof b); dv = strtoul(b, NULL, 16);
            const char *nm = NULL;
            for (int i = 0; gpus[i].name; i++)
                if (gpus[i].v == v && gpus[i].d == dv) nm = gpus[i].name;
            char t[320];
            if (nm) snprintf(t, sizeof t, "%s %s", vendor_name(v), nm);
            else    snprintf(t, sizeof t, "%s [%04x:%04x]", vendor_name(v), v, dv);
            ladd(&l, t);
        }
        closedir(d);
    }
    ljoin(&l, out, n, 3);
}

/* ---------- discos / red ---------- */
static void get_disks(char *out, size_t n)
{
    char dir[512], p[600], b[128];
    List l = { {0}, 0 };
    snprintf(dir, sizeof dir, "%s/sys/block", ROOT);
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            const char *s = e->d_name;
            if (s[0] == '.' || !strncmp(s, "loop", 4) || !strncmp(s, "ram", 3) ||
                !strncmp(s, "zram", 4) || !strncmp(s, "fd", 2) ||
                !strncmp(s, "dm-", 3) || !strncmp(s, "md", 2)) continue;
            snprintf(p, sizeof p, "/sys/block/%s/size", s);
            readf(p, b, sizeof b);
            double gb = atof(b) * 512.0 / 1e9;
            char t[320];
            snprintf(t, sizeof t, "%.100s %.0f GB", s, gb);
            ladd(&l, t);
        }
        closedir(d);
    }
    ljoin(&l, out, n, 4);
}

static void get_net(char *out, size_t n)
{
    char dir[512], p[600], b[64];
    List l = { {0}, 0 };
    snprintf(dir, sizeof dir, "%s/sys/class/net", ROOT);
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.' || !strcmp(e->d_name, "lo")) continue;
            snprintf(p, sizeof p, "/sys/class/net/%s/operstate", e->d_name);
            readf(p, b, sizeof b);
            char t[320];
            snprintf(t, sizeof t, "%.100s (%.40s)", e->d_name, b[0] ? b : "?");
            ladd(&l, t);
        }
        closedir(d);
    }
    ljoin(&l, out, n, 3);
}

static void get_uptime(char *out, size_t n)
{
    char b[64];
    readf("/proc/uptime", b, sizeof b);
    long s = (long)atof(b);
    if (s >= 3600) snprintf(out, n, "%ldh %ldm", s / 3600, (s % 3600) / 60);
    else           snprintf(out, n, "%ldm %lds", s / 60, s % 60);
}

static void get_screen(char *out, size_t n)
{
    char b[64];
    /* dentro de X: la resolucion real (la del framebuffer es la de la consola) */
    if (getenv("DISPLAY") && !*ROOT) {
        FILE *p = popen("xrandr --current 2>/dev/null", "r");
        if (p) {
            char line[256], best[64] = "";
            int count = 0;
            while (fgets(line, sizeof line, p)) {
                if (strchr(line, '*')) {
                    char res[64];
                    if (sscanf(line, " %63s", res) == 1) {
                        if (count) strncat(best, ", ", sizeof best - strlen(best) - 1);
                        strncat(best, res, sizeof best - strlen(best) - 1);
                        count++;
                    }
                }
            }
            pclose(p);
            if (count) { snprintf(out, n, "%s", best); return; }
        }
    }
    if (readf("/sys/class/graphics/fb0/virtual_size", b, sizeof b) && b[0]) {
        char *c = strchr(b, ','); if (c) *c = 'x';
        snprintf(out, n, "%s", b);
    } else snprintf(out, n, "modo texto (VGA)");
}

/* ---------- salida ---------- */
static void kv(char *dst, size_t n, const char *k, const char *v)
{
    if (use_color) snprintf(dst, n, "\033[1;93m%s\033[0m: %s", k, v);
    else           snprintf(dst, n, "%s: %s", k, v);
}

static int visible_len(const char *s)
{
    int n = 0;
    while (*s) {
        if (*s == '\033') { while (*s && *s != 'm') s++; if (*s) s++; continue; }
        n++; s++;
    }
    return n;
}

/* logo a la izquierda, lineas a la derecha (centradas respecto al logo) */
static void side_by_side(const char *logo_path, char **info, int ni, int palette)
{
    char line[512];
    char *logo[64]; int nl = 0;
    if (logo_path && strcmp(logo_path, "none")) {
        FILE *f = fopen(logo_path, "r");
        if (f) {
            while (nl < 64 && fgets(line, sizeof line, f)) {
                line[strcspn(line, "\n")] = 0;
                logo[nl++] = strdup(line);
            }
            fclose(f);
        }
    }
    int pad = 0;
    for (int i = 0; i < nl; i++) { int v = visible_len(logo[i]); if (v > pad) pad = v; }
    if (nl) pad += 3;

    int rows = nl > ni ? nl : ni;
    /* centra la info verticalmente respecto al logo */
    int off = nl > ni ? (nl - ni) / 2 : 0;
    for (int r = 0; r < rows; r++) {
        int w = 0;
        if (r < nl) { fputs(logo[r], stdout); w = visible_len(logo[r]); }
        for (; w < pad; w++) putchar(' ');
        int k = r - off;
        if (k >= 0 && k < ni) fputs(info[k], stdout);
        putchar('\n');
    }
    if (use_color && palette) {   /* paleta de colores como fastfetch */
        for (int i = 0; i < pad; i++) putchar(' ');
        for (int c = 40; c <= 47; c++) printf("\033[%dm  ", c);
        printf("\033[0m\n");
    }
}

static void pretty(const char *logo_path)
{
    char host[64] = "carlos", b[256], rel[128];
    gethostname(host, sizeof host);
    const char *user = getenv("USER"); if (!user) user = "root";

    char *info[24]; int ni = 0;
    char tmp[600];
    #define ADD(k, v) do { kv(tmp, sizeof tmp, k, v); info[ni++] = strdup(tmp); } while (0)

    snprintf(tmp, sizeof tmp, use_color ? "\033[1;92m%s@%s\033[0m" : "%s@%s", user, host);
    info[ni++] = strdup(tmp);
    snprintf(tmp, sizeof tmp, "%.*s", (int)(strlen(user) + 1 + strlen(host)),
             "------------------------------------------------");
    info[ni++] = strdup(tmp);

    if (!readf("/etc/carlos-release", rel, sizeof rel) || !rel[0])
        snprintf(rel, sizeof rel, "CarlOS");
    ADD("SO", rel);
    struct utsname u; uname(&u);
    snprintf(b, sizeof b, "%s %s", u.release, u.machine); ADD("Kernel", b);
    get_uptime(b, sizeof b);   ADD("Uptime", b);
    {   /* shell real: $SHELL, y si es BusyBox, decirlo */
        const char *sh = getenv("SHELL");
        char rp[256] = "";
        if (!sh || !*sh) sh = "/bin/sh";
        ssize_t n = readlink(sh, rp, sizeof rp - 1);
        if (n > 0) rp[n] = 0;
        const char *base = strrchr(sh, '/') ? strrchr(sh, '/') + 1 : sh;
        if (strstr(rp, "busybox") || !strcmp(sh, "/bin/sh") && access("/bin/busybox", X_OK) == 0)
            snprintf(b, sizeof b, "busybox ash");
        else
            snprintf(b, sizeof b, "%s", base);
        ADD("Shell", b);
    }
    get_screen(b, sizeof b);   ADD("Pantalla", b);
    get_cpu(b, sizeof b);      ADD("CPU", b);
    get_gpu(b, sizeof b);      ADD("GPU", b);
    get_ram(b, sizeof b);      ADD("RAM", b);
    get_disks(b, sizeof b);    ADD("Discos", b);
    get_net(b, sizeof b);      ADD("Red", b);

    side_by_side(logo_path, info, ni, 1);
}

/* escribe TEXT letra por letra, MS milisegundos entre letras.
 * Los codigos de color (ESC ... letra) salen de golpe, sin pausa. */
static void typewrite(int ms, const char *t)
{
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    for (; *t; t++) {
        if (*t == '\033') {
            putchar(*t++);
            while (*t && !isalpha((unsigned char)*t)) putchar(*t++);
            if (*t) putchar(*t); else break;
            continue;
        }
        putchar(*t);
        fflush(stdout);
        if (ms > 0) nanosleep(&ts, NULL);
    }
    putchar('\n');
}

/* ---------- Cain con gorro: del 24 de noviembre al 2 de enero ---------- */
/* CINFO_NAVIDAD=1 / 0 fuerza la temporada (para probar); CINFO_CAIN_DIR cambia /etc/cain */
static int en_navidad(void)
{
    const char *f = getenv("CINFO_NAVIDAD");
    if (f && *f) return atoi(f) != 0;
    time_t t = time(NULL); struct tm tm;
    localtime_r(&t, &tm);
    return (tm.tm_mon == 10 && tm.tm_mday >= 24) || tm.tm_mon == 11 || (tm.tm_mon == 0 && tm.tm_mday <= 2);
}

/* ruta del logo de Cain ("open", "happy"...): con gorro en temporada si existe navidad-NOMBRE.ansi */
static const char *logo_cain(const char *nombre)
{
    static char ruta[300];
    const char *dir = getenv("CINFO_CAIN_DIR");
    if (!dir || !*dir) dir = "/etc/cain";
    if (en_navidad()) {
        snprintf(ruta, sizeof ruta, "%s/navidad-%s.ansi", dir, nombre);
        if (access(ruta, R_OK) == 0) return ruta;
    }
    snprintf(ruta, sizeof ruta, "%s/%s.ansi", dir, nombre);
    return ruta;
}

/* ---------- cinfo --cain: la ficha oficial de Cain ---------- */
static void cain_card(void)
{
    /* nacio el 29/nov/2026 (hora de Mexico) */
    struct tm nac = {0};
    nac.tm_year = 2026 - 1900; nac.tm_mon = 10; nac.tm_mday = 29; nac.tm_hour = 12;
    long dias = (long)(difftime(time(NULL), mktime(&nac)) / 86400.0) + 1;
    if (dias < 1) dias = 1;
    char edad[64];
    snprintf(edad, sizeof edad, "%ld %s", dias, dias == 1 ? "dia" : "dias");

    char *info[24]; int ni = 0;
    char tmp[300];
    #define L(txt) info[ni++] = strdup(txt)
    #define KV(k, v) do { kv(tmp, sizeof tmp, k, v); info[ni++] = strdup(tmp); } while (0)
    snprintf(tmp, sizeof tmp, use_color ? "\033[1;92m%s\033[0m" : "%s", "Cain de los santos kernels");
    L(tmp);
    L("--------------------------");
    KV("Edad", edad);
    KV("Tipo", "bola de luz movil");
    KV("Nacimiento", "29/nov/2026, en GIMP");
    KV("Gustos", "no tiene, es una bola");
    KV("Creador", "Carlos J.");
    KV("Estados", "abierto, parpadeando, contento (^^)");
    KV("Habitat", "/etc/cain/, la consola VGA");
    L("         y el fondo de Xfce, en su loma");
    KV("Debilidad", "las lectoras de CD vacias");
    KV("Nota", "segun la fisica no deberia");
    L("      ser posible. Si ve un Cain en la");
    L("      vida real, vaya al psicologo.");
    #undef L
    #undef KV
    side_by_side(logo_cain("happy"), info, ni, 0);
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "--type")) {      /* cinfo --type MS TEXTO */
        typewrite(atoi(argv[2]), argv[3]);
        return 0;
    }
    const char *r = getenv("CINFO_ROOT");
    if (r) ROOT = r;
    const char *logo = NULL;                 /* NULL = el de Cain (con gorro en Navidad) */
    char b[512];
    List kbd = {{0},0}, mouse = {{0},0}, other = {{0},0};
    int mode = 0;

    if (getenv("NO_COLOR")) use_color = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--plain")) use_color = 0;
        else if (!strcmp(argv[i], "--logo") && i + 1 < argc) logo = argv[++i];
        else if (!strcmp(argv[i], "--version")) { puts("cinfo 0.4 (CarlOS)"); return 0; }
        else if (!strcmp(argv[i], "--cain")) { cain_card(); return 0; }
        else if (!strcmp(argv[i], "--help")) {
            puts("uso: cinfo [--plain] [--logo ARCHIVO|none] "
                 "[--kbd|--mouse|--other|--cpu|--gpu|--ram|--disks|--net|--others]\n"
                 "       cinfo --type MS TEXTO   (escribe letra por letra)\n"
                 "       cinfo --cain            (la ficha oficial de Cain)");
            return 0;
        } else mode = i;
    }

    if (!mode) { pretty(logo ? logo : logo_cain("open")); return 0; }

    const char *m = argv[mode];
    if (!strcmp(m, "--kbd") || !strcmp(m, "--mouse") || !strcmp(m, "--other")) {
        input_devs(&kbd, &mouse, &other);
        ljoin(!strcmp(m, "--kbd") ? &kbd : !strcmp(m, "--mouse") ? &mouse : &other,
              b, sizeof b, 3);
    } else if (!strcmp(m, "--cpu"))   get_cpu(b, sizeof b);
    else if (!strcmp(m, "--gpu"))     get_gpu(b, sizeof b);
    else if (!strcmp(m, "--ram"))     get_ram(b, sizeof b);
    else if (!strcmp(m, "--disks"))   get_disks(b, sizeof b);
    else if (!strcmp(m, "--net"))     get_net(b, sizeof b);
    else if (!strcmp(m, "--others")) {
        char d[256], n[256];
        get_disks(d, sizeof d); get_net(n, sizeof n);
        if (d[0] == '(')      snprintf(b, sizeof b, "%.240s", n);   /* sin discos */
        else if (n[0] == '(') snprintf(b, sizeof b, "%.240s", d);   /* sin red */
        else                  snprintf(b, sizeof b, "%.240s; %.240s", d, n);
    } else { fprintf(stderr, "cinfo: opcion desconocida %s\n", m); return 1; }
    puts(b);
    return 0;
}
