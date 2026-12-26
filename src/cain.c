/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * cain - Cain, el demonio de drivers de CarlOS.
 *
 * Cain de los Santos Kernels: la mascota de CarlOS (guino a la Iglesia de Emacs y a San IGNUcio,
 * el chiste viejo de la comunidad GNU) y, ya que se llama igual que el Cain biblico, aqui hace
 * de demonio: vigila los kernels y se asegura de que ningun hardware se quede sin su driver.
 *
 * Revisa el hardware que el kernel ya detecto (/sys/bus/ * /devices/ * /modalias) y, si un
 * dispositivo no tiene driver enganchado, busca el modulo que le toca (modprobe -R) y lo carga.
 * Es la red de seguridad de udev: el kernel de CarlOS viene de allmodconfig (miles de drivers
 * como modulo) y si udev se salta alguno, Cain lo carga en el fondo.
 *
 *   cain            arranca el demonio en segundo plano (el que usa cinit2)
 *   cain -f         demonio en primer plano (para verlo trabajar)
 *   cain scan       una pasada ahora mismo: carga lo que falte y dice que paso
 *   cain net        levanta la red ahora mismo (DHCP + DNS), sin esperar a NetworkManager
 *   cain check      una pasada SIN cargar nada: solo informa
 *   cain status     resumen de la ultima pasada del demonio
 *   cain log        ultimas lineas de /var/log/cain.log
 *
 * Red: Cain tambien levanta la red. Cada tarjeta Ethernet (no Wi-Fi) con cable y sin direccion
 * se levanta, pide DHCP con un cliente propio (RFC 2131), pone direccion, ruta por defecto y
 * escribe /etc/resolv.conf (DNS del router + respaldo publico). Renueva la concesion solo.
 * Si NetworkManager esta instalado, Cain le da GRACIA_NM segundos antes de actuar y no toca las
 * tarjetas que ya tienen direccion: NetworkManager sigue siendo el dueno del Wi-Fi y de lo suyo.
 *
 * Variables (para probar fuera de CarlOS): CAIN_SYS, CAIN_RUN, CAIN_LOG, CAIN_MODPROBE, CAIN_RESOLV
 *
 * Compilar:  gcc -O2 -Wall -static -o cain cain.c
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <dirent.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <linux/netlink.h>

#define MAXDEV 16384
#define REVISA_CADA 60          /* segundos entre revisiones sin eventos */
#define ESPERA_UDEV 2           /* segundos que se espera tras un evento, para que udev termine primero */
#define MAX_INTENTOS 2

enum { ST_NUEVO = 0, ST_CON_DRIVER, ST_CARGADO, ST_SIN_MODULO, ST_NO_ENGANCHA };

typedef struct {
    char key[200];              /* bus/dispositivo */
    char alias[420];
    char bus[32];
    char mods[200];             /* modulos candidatos */
    int  st, intentos, gen;
} Dev;

static Dev   *dev;
static int    ndev;
static int    gen;
static const char *SYS, *RUN, *LOGF, *MODPROBE;
static int    en_pantalla;      /* imprime lo que va al log */
static volatile sig_atomic_t salir;

static void on_term(int s) { (void)s; salir = 1; }

/* ---------------------------------------------------------------- utilidades */
static void hora(char *b, size_t n)
{
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    strftime(b, n, "%H:%M:%S", &tm);
}

static void logmsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logmsg(const char *fmt, ...)
{
    char h[16], msg[1024]; va_list ap;
    hora(h, sizeof h);
    va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    FILE *f = fopen(LOGF, "a");
    if (f) { fprintf(f, "[%s] %s\n", h, msg); fclose(f); }
    if (en_pantalla) { printf("[cain] %s\n", msg); fflush(stdout); }
}

static int leer(const char *path, char *buf, size_t n)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    while (r > 0 && (buf[r-1] == '\n' || buf[r-1] == ' ')) buf[--r] = 0;
    return (int)r;
}

static int existe(const char *path) { struct stat st; return lstat(path, &st) == 0; }

/* ejecuta argv sin shell; guarda stdout en out. Devuelve el codigo de salida (o -1) */
static int correr(char *const argv[], char *out, size_t outn)
{
    int p[2];
    if (out) out[0] = 0;
    if (pipe(p) < 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return -1; }
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        dup2(p[1], 1); if (nul >= 0) { dup2(nul, 2); dup2(nul, 0); }
        close(p[0]); close(p[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    size_t got = 0; char tmp[512]; ssize_t r;
    while ((r = read(p[0], tmp, sizeof tmp)) > 0)
        if (out && got + 1 < outn) {
            size_t c = (size_t)r < outn - 1 - got ? (size_t)r : outn - 1 - got;
            memcpy(out + got, tmp, c); got += c;
        }
    close(p[0]);
    if (out) out[got] = 0;
    int st;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void dormir_ms(int ms)
{
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

/* ---------------------------------------------------------------- tabla de dispositivos */
static Dev *buscar(const char *key)
{
    for (int i = 0; i < ndev; i++) if (!strcmp(dev[i].key, key)) return &dev[i];
    if (ndev >= MAXDEV) return NULL;
    Dev *d = &dev[ndev++];
    memset(d, 0, sizeof *d);
    snprintf(d->key, sizeof d->key, "%s", key);
    return d;
}

/* /sys/module/NOMBRE usa '_' donde el modulo puede decir '-' */
static int modulo_cargado(const char *mod)
{
    char n[128], p[512];
    snprintf(n, sizeof n, "%s", mod);
    for (char *c = n; *c; c++) if (*c == '-') *c = '_';
    snprintf(p, sizeof p, "%s/module/%s", SYS, n);
    return existe(p);
}

/* true si alguno de los modulos (uno por linea) aun no esta cargado */
static int falta_cargar(const char *mods)
{
    char copia[256]; snprintf(copia, sizeof copia, "%s", mods);
    for (char *t = strtok(copia, " \n"); t; t = strtok(NULL, " \n"))
        if (!modulo_cargado(t)) return 1;
    return 0;
}

static int enganchado(const char *bus, const char *nombre)
{
    char p[700];
    snprintf(p, sizeof p, "%s/bus/%s/devices/%s/driver", SYS, bus, nombre);
    return existe(p);
}

/* ---------------------------------------------------------------- una pasada */
static void procesa(Dev *d, const char *bus, const char *nombre, int aplicar)
{
    d->gen = gen;
    if (enganchado(bus, nombre)) {
        if (d->st != ST_CARGADO) d->st = ST_CON_DRIVER;
        return;
    }
    if (d->st == ST_SIN_MODULO) return;
    if (d->st == ST_NO_ENGANCHA && d->intentos >= MAX_INTENTOS) return;
    if (d->st == ST_CARGADO) {                       /* lo cargamos y se soltó: no insistir */
        d->st = ST_NO_ENGANCHA; return;
    }

    char salida[512] = "";
    char *rv[] = { (char *)MODPROBE, "-R", d->alias, NULL };
    int rc = correr(rv, salida, sizeof salida);
    if (rc != 0 || !salida[0]) {                     /* ningun modulo conoce este dispositivo */
        d->st = ST_SIN_MODULO;
        logmsg("sin driver disponible: %s  [%s]", d->key, d->alias);
        return;
    }
    for (char *c = salida; *c; c++) if (*c == '\n') *c = ' ';
    for (size_t n = strlen(salida); n > 0 && salida[n-1] == ' '; ) salida[--n] = 0;
    snprintf(d->mods, sizeof d->mods, "%s", salida);

    if (!aplicar) { d->st = ST_NUEVO; return; }

    int nuevo = falta_cargar(d->mods);
    d->intentos++;
    char *lg[] = { (char *)MODPROBE, "-b", "-q", d->alias, NULL };
    correr(lg, NULL, 0);
    for (int i = 0; i < 6 && !enganchado(bus, nombre); i++) dormir_ms(250);

    if (enganchado(bus, nombre)) {
        d->st = nuevo ? ST_CARGADO : ST_CON_DRIVER;
        if (nuevo) logmsg("cargado: %s -> %s", d->key, d->mods);
        else       logmsg("ya estaba cargado, se enlazo: %s -> %s", d->key, d->mods);
    } else {
        d->st = ST_NO_ENGANCHA;
        logmsg("%s: %s %s, pero el dispositivo no se enlazo (falta firmware o fallo el probe; mira dmesg)",
               d->key, nuevo ? "cargue" : "ya estaba", d->mods);
    }
}

typedef struct { int total, con, cargado, sinmod, noeng, nuevo; } Cuenta;

static int bus_interesa(const char *b)
{
    static const char *l[] = { "pci", "usb", "virtio", "sdio", "hid", "serio", "i2c", "spi", "mdio", "thunderbolt", NULL };
    for (int i = 0; l[i]; i++) if (!strcmp(b, l[i])) return 1;
    return 0;
}

static void escribe_estado(const Cuenta *c)
{
    char tmp[512], fin[512], h[16];
    snprintf(tmp, sizeof tmp, "%s/status.tmp", RUN);
    snprintf(fin, sizeof fin, "%s/status", RUN);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    hora(h, sizeof h);
    fprintf(f, "Cain - ultima revision a las %s\n", h);
    fprintf(f, "  dispositivos con identificador: %d\n", c->total);
    fprintf(f, "  con driver:                     %d\n", c->con);
    fprintf(f, "  cargados por Cain:              %d\n", c->cargado);
    fprintf(f, "  driver cargado pero sin enlazar:%d\n", c->noeng);
    fprintf(f, "  sin driver en este kernel:      %d\n", c->sinmod);
    int otros = 0;
    int cab = 0;
    for (int i = 0; i < ndev; i++) if (dev[i].gen == gen && dev[i].st == ST_CARGADO) {
        if (!cab++) fprintf(f, "\ncargados por Cain:\n");
        fprintf(f, "  %-28s %s\n", dev[i].key, dev[i].mods);
    }
    cab = 0;
    for (int i = 0; i < ndev; i++) if (dev[i].gen == gen && dev[i].st == ST_NO_ENGANCHA) {
        if (!cab++) fprintf(f, "\ndriver cargado pero el dispositivo no se enlazo (firmware? mira dmesg):\n");
        fprintf(f, "  %-28s %s\n", dev[i].key, dev[i].mods);
    }
    cab = 0;
    for (int i = 0; i < ndev; i++) if (dev[i].gen == gen && dev[i].st == ST_SIN_MODULO) {
        if (!bus_interesa(dev[i].bus)) { otros++; continue; }
        if (!cab++) fprintf(f, "\nhardware sin driver en este kernel:\n");
        fprintf(f, "  %-28s %s\n", dev[i].key, dev[i].alias);
    }
    if (otros) fprintf(f, "\n(ademas %d dispositivos internos sin driver: platform/acpi/etc., normal)\n", otros);
    fclose(f);
    rename(tmp, fin);
}

static Cuenta pasada(int aplicar)
{
    Cuenta c = { 0 };
    char p[600], dp[700], k[200], m[420];
    gen++;
    DIR *bd; struct dirent *b;
    snprintf(p, sizeof p, "%s/bus", SYS);
    if (!(bd = opendir(p))) return c;
    while ((b = readdir(bd))) {
        if (b->d_name[0] == '.') continue;
        snprintf(dp, sizeof dp, "%s/bus/%s/devices", SYS, b->d_name);
        DIR *dd = opendir(dp); struct dirent *e;
        if (!dd) continue;
        while ((e = readdir(dd))) {
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "%s/bus/%s/devices/%s/modalias", SYS, b->d_name, e->d_name);
            if (leer(p, m, sizeof m) <= 0) continue;
            snprintf(k, sizeof k, "%s/%s", b->d_name, e->d_name);
            Dev *d = buscar(k);
            if (!d) continue;
            snprintf(d->alias, sizeof d->alias, "%s", m);
            snprintf(d->bus, sizeof d->bus, "%s", b->d_name);
            int antes = d->st;
            procesa(d, b->d_name, e->d_name, aplicar);
            if (antes == ST_NUEVO && d->st == ST_CARGADO) c.nuevo++;
        }
        closedir(dd);
    }
    closedir(bd);
    for (int i = 0; i < ndev; i++) if (dev[i].gen == gen) {
        c.total++;
        switch (dev[i].st) {
        case ST_CON_DRIVER:   c.con++; break;
        case ST_CARGADO:      c.con++; c.cargado++; break;
        case ST_SIN_MODULO:   c.sinmod++; break;
        case ST_NO_ENGANCHA:  c.noeng++; break;
        default: break;                       /* ST_NUEVO: solo en modo "check" */
        }
    }
    escribe_estado(&c);
    return c;
}

/* ---------------------------------------------------------------- red: levantar interfaz, DHCP y DNS */
#define GRACIA_NM   10          /* s que se le da a NetworkManager (si esta instalado) antes de que Cain pida DHCP */
#define MAX_NIC     16
#define PASO_RED    3           /* s entre revisiones mientras alguna tarjeta no tiene red */

enum { N_NUEVO = 0, N_SIN_CABLE, N_ESPERA, N_AJENA, N_DHCP, N_FALLA };

typedef struct {
    char name[IFNAMSIZ];
    int estado, fallos, visto;
    time_t con_cable, reintento, renueva, caduca;
    uint32_t ip, mask, gw, srv, dns[4];
    int ndns;
    char dominio[96];
} Nic;

typedef struct {
    int tipo;
    uint32_t ip, mask, gw, srv, lease, t1, dns[4];
    int ndns;
    char dominio[96];
} Lease;

static Nic nic[MAX_NIC];
static int nnic;
static int gracia_off;          /* "cain net" a mano: sin espera */
static const char *RESOLV;

static const char *ipstr(uint32_t a)
{
    static char b[4][INET_ADDRSTRLEN]; static int i;
    i = (i + 1) & 3;
    inet_ntop(AF_INET, &a, b[i], sizeof b[i]);
    return b[i];
}

static int prefijo(uint32_t mask)
{
    int n = 0; uint32_t m = ntohl(mask);
    while (m & 0x80000000u) { n++; m <<= 1; }
    return n;
}

static int ctl_socket(void) { return socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); }

static uint32_t if_ip(const char *name)
{
    int s = ctl_socket(); struct ifreq r; uint32_t a = 0;
    if (s < 0) return 0;
    memset(&r, 0, sizeof r); snprintf(r.ifr_name, IFNAMSIZ, "%s", name);
    if (ioctl(s, SIOCGIFADDR, &r) == 0) a = ((struct sockaddr_in *)&r.ifr_addr)->sin_addr.s_addr;
    close(s);
    if ((ntohl(a) >> 16) == 0xA9FE) a = 0;           /* 169.254.x.x no cuenta */
    return a;
}

/* devuelve 1 si la tuvo que levantar, 0 si ya estaba arriba, -1 si fallo */
static int if_up(const char *name)
{
    int s = ctl_socket(), r = -1; struct ifreq q;
    if (s < 0) return -1;
    memset(&q, 0, sizeof q); snprintf(q.ifr_name, IFNAMSIZ, "%s", name);
    if (ioctl(s, SIOCGIFFLAGS, &q) == 0) {
        if (q.ifr_flags & IFF_UP) r = 0;
        else { q.ifr_flags |= IFF_UP; r = ioctl(s, SIOCSIFFLAGS, &q) == 0 ? 1 : -1; }
    }
    close(s);
    return r;
}

static int if_mac(const char *name, uint8_t *mac)
{
    int s = ctl_socket(), r = -1; struct ifreq q;
    if (s < 0) return -1;
    memset(&q, 0, sizeof q); snprintf(q.ifr_name, IFNAMSIZ, "%s", name);
    if (ioctl(s, SIOCGIFHWADDR, &q) == 0) { memcpy(mac, q.ifr_hwaddr.sa_data, 6); r = 0; }
    close(s);
    return r;
}

/* tarjeta cableada de verdad: tiene dispositivo detras, no es wifi, es Ethernet */
static int es_cableada(const char *name)
{
    char p[600], t[16];
    if (!strcmp(name, "lo")) return 0;
    snprintf(p, sizeof p, "%s/class/net/%s/device", SYS, name);   if (!existe(p)) return 0;
    snprintf(p, sizeof p, "%s/class/net/%s/wireless", SYS, name); if (existe(p)) return 0;
    snprintf(p, sizeof p, "%s/class/net/%s/phy80211", SYS, name); if (existe(p)) return 0;
    snprintf(p, sizeof p, "%s/class/net/%s/type", SYS, name);
    return leer(p, t, sizeof t) > 0 && atoi(t) == 1;
}

static int carrier(const char *name)        /* 1 hay cable, 0 no, -1 no se sabe */
{
    char p[600], t[8];
    snprintf(p, sizeof p, "%s/class/net/%s/carrier", SYS, name);
    if (leer(p, t, sizeof t) <= 0) return -1;
    return atoi(t) ? 1 : 0;
}

/* ---- cliente DHCP minimo (RFC 2131) ---- */
struct bootp {
    uint8_t op, htype, hlen, hops;
    uint32_t xid;
    uint16_t secs, flags;
    uint32_t ciaddr, yiaddr, siaddr, giaddr;
    uint8_t chaddr[16], sname[64], file[128], cookie[4], opts[312];
} __attribute__((packed));

enum { D_DISCOVER = 1, D_OFFER, D_REQUEST, D_DECLINE, D_ACK, D_NAK };

static long ms_ahora(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static int dhcp_socket(const char *name)
{
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), on = 1;
    struct sockaddr_in a;
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    if (setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, name, (socklen_t)strlen(name) + 1) < 0) { close(s); return -1; }
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(68);
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0) { close(s); return -1; }
    return s;
}

static int dhcp_envia(int s, int tipo, const uint8_t *mac, uint32_t xid, uint32_t ciaddr,
                      uint32_t pedida, uint32_t srv, uint32_t destino)
{
    static const uint8_t pr[] = { 1, 3, 6, 15, 28, 51, 58, 59 };   /* mascara, puerta, DNS, dominio, bcast, lease, T1, T2 */
    struct bootp p; uint8_t *o = p.opts; size_t len; struct sockaddr_in d;
    memset(&p, 0, sizeof p);
    p.op = 1; p.htype = 1; p.hlen = 6; p.xid = xid;
    p.flags = ciaddr ? 0 : htons(0x8000);           /* sin IP aun: que nos contesten por broadcast */
    p.ciaddr = ciaddr;
    memcpy(p.chaddr, mac, 6);
    memcpy(p.cookie, "\x63\x82\x53\x63", 4);
    *o++ = 53; *o++ = 1; *o++ = (uint8_t)tipo;
    *o++ = 61; *o++ = 7; *o++ = 1; memcpy(o, mac, 6); o += 6;
    if (pedida) { *o++ = 50; *o++ = 4; memcpy(o, &pedida, 4); o += 4; }
    if (srv)    { *o++ = 54; *o++ = 4; memcpy(o, &srv, 4);    o += 4; }
    *o++ = 55; *o++ = sizeof pr; memcpy(o, pr, sizeof pr); o += sizeof pr;
    *o++ = 255;
    len = (size_t)(o - (uint8_t *)&p);
    if (len < 300) len = 300;
    memset(&d, 0, sizeof d); d.sin_family = AF_INET; d.sin_port = htons(67); d.sin_addr.s_addr = destino;
    return sendto(s, &p, len, 0, (struct sockaddr *)&d, sizeof d) == (ssize_t)len ? 0 : -1;
}

/* espera una respuesta nuestra del tipo "esperado" (o un NAK). Devuelve el tipo o 0 si se acabo el tiempo */
static int dhcp_recibe(int s, uint32_t xid, const uint8_t *mac, int esperado, Lease *l, int ms)
{
    long fin = ms_ahora() + ms;
    uint8_t buf[1500];
    for (;;) {
        long resta = fin - ms_ahora();
        if (resta <= 0) return 0;
        struct pollfd pf = { .fd = s, .events = POLLIN };
        int r = poll(&pf, 1, (int)resta);
        if (r < 0 && errno == EINTR) { if (salir) return 0; continue; }
        if (r <= 0) return 0;
        ssize_t n = recv(s, buf, sizeof buf, 0);
        if (n < 241) continue;
        struct bootp *p = (struct bootp *)buf;
        if (p->op != 2 || p->xid != xid || memcmp(p->chaddr, mac, 6) || memcmp(p->cookie, "\x63\x82\x53\x63", 4)) continue;

        Lease t; memset(&t, 0, sizeof t);
        t.ip = p->yiaddr;
        for (ssize_t i = 240; i < n; ) {
            int c = buf[i++], len;
            if (c == 0) continue;
            if (c == 255 || i >= n) break;
            len = buf[i++];
            if (i + len > n) break;
            const uint8_t *v = buf + i;
            switch (c) {
            case 53: if (len >= 1) t.tipo = v[0]; break;
            case 1:  if (len >= 4) memcpy(&t.mask, v, 4); break;
            case 3:  if (len >= 4) memcpy(&t.gw, v, 4); break;
            case 6:  for (int k = 0; k + 4 <= len && t.ndns < 4; k += 4) memcpy(&t.dns[t.ndns++], v + k, 4); break;
            case 15: { int m = len < (int)sizeof t.dominio - 1 ? len : (int)sizeof t.dominio - 1;
                       memcpy(t.dominio, v, (size_t)m); t.dominio[m] = 0;
                       for (char *q = t.dominio; *q; q++) if (*q < 33 || *q > 126) *q = 0; } break;
            case 51: if (len >= 4) { uint32_t x; memcpy(&x, v, 4); t.lease = ntohl(x); } break;
            case 54: if (len >= 4) memcpy(&t.srv, v, 4); break;
            case 58: if (len >= 4) { uint32_t x; memcpy(&x, v, 4); t.t1 = ntohl(x); } break;
            }
            i += len;
        }
        if (t.tipo == esperado || t.tipo == D_NAK) { *l = t; return t.tipo; }
    }
}

static uint32_t aleatorio32(void)
{
    uint32_t x = 0; int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { if (read(fd, &x, sizeof x) != (ssize_t)sizeof x) x = 0; close(fd); }
    return x ? x : (uint32_t)(time(NULL) ^ getpid());
}

/* DISCOVER -> OFFER -> REQUEST -> ACK. 0 si hay concesion en *out */
static int dhcp_obtener(const Nic *n, Lease *out)
{
    static const int esperas[] = { 3000, 4000, 6000 };
    uint8_t mac[6]; Lease oferta, ack; int ok = -1;
    if (if_mac(n->name, mac) < 0) return -1;
    int s = dhcp_socket(n->name);
    if (s < 0) { logmsg("%s: no pude abrir el puerto DHCP (%s)", n->name, strerror(errno)); return -1; }

    for (int i = 0; i < 3 && ok < 0 && !salir; i++) {
        uint32_t xid = aleatorio32();
        if (dhcp_envia(s, D_DISCOVER, mac, xid, 0, 0, 0, 0xFFFFFFFFu) < 0) { dormir_ms(500); continue; }
        if (dhcp_recibe(s, xid, mac, D_OFFER, &oferta, esperas[i]) != D_OFFER) continue;
        if (!oferta.srv) continue;
        for (int j = 0; j < 2 && ok < 0; j++) {
            if (dhcp_envia(s, D_REQUEST, mac, xid, 0, oferta.ip, oferta.srv, 0xFFFFFFFFu) < 0) break;
            int r = dhcp_recibe(s, xid, mac, D_ACK, &ack, 3000);
            if (r == D_NAK) break;
            if (r == D_ACK) {
                if (!ack.mask) ack.mask = oferta.mask;
                if (!ack.gw)   ack.gw = oferta.gw;
                if (!ack.ndns) { memcpy(ack.dns, oferta.dns, sizeof ack.dns); ack.ndns = oferta.ndns; }
                if (!ack.dominio[0]) memcpy(ack.dominio, oferta.dominio, sizeof ack.dominio);
                if (!ack.srv)  ack.srv = oferta.srv;
                if (!ack.mask) ack.mask = htonl(0xFFFFFF00u);
                ack.ip = ack.ip ? ack.ip : oferta.ip;
                *out = ack; ok = 0;
            }
        }
    }
    close(s);
    return ok;
}

/* renovar la concesion contra el mismo servidor. 0 si lo logro */
static int dhcp_renueva(const Nic *n, Lease *out)
{
    uint8_t mac[6]; Lease a; int ok = -1;
    if (if_mac(n->name, mac) < 0) return -1;
    int s = dhcp_socket(n->name);
    if (s < 0) return -1;
    uint32_t xid = aleatorio32();
    if (dhcp_envia(s, D_REQUEST, mac, xid, n->ip, 0, 0, n->srv) == 0 &&
        dhcp_recibe(s, xid, mac, D_ACK, &a, 3000) == D_ACK && a.ip == n->ip) {
        if (!a.srv) a.srv = n->srv;
        *out = a; ok = 0;
    }
    close(s);
    return ok;
}

/* ---- configurar direccion y rutas ---- */
static int ruta_default(const char *name, uint32_t gw, int poner, int metrica)
{
    int s = ctl_socket(), r; struct rtentry rt;
    if (s < 0) return -1;
    memset(&rt, 0, sizeof rt);
    ((struct sockaddr_in *)&rt.rt_dst)->sin_family = AF_INET;
    ((struct sockaddr_in *)&rt.rt_genmask)->sin_family = AF_INET;
    ((struct sockaddr_in *)&rt.rt_gateway)->sin_family = AF_INET;
    ((struct sockaddr_in *)&rt.rt_gateway)->sin_addr.s_addr = gw;
    rt.rt_flags = RTF_UP | RTF_GATEWAY;
    rt.rt_metric = (short)(metrica + 1);
    rt.rt_dev = (char *)name;
    r = ioctl(s, poner ? SIOCADDRT : SIOCDELRT, &rt);
    close(s);
    return r;
}

static int aplica_ip(Nic *n, const Lease *l, int metrica)
{
    int s = ctl_socket(), r = 0; struct ifreq q;
    if (s < 0) return -1;
    memset(&q, 0, sizeof q); snprintf(q.ifr_name, IFNAMSIZ, "%s", n->name);
    q.ifr_addr.sa_family = AF_INET;
    ((struct sockaddr_in *)&q.ifr_addr)->sin_addr.s_addr = l->ip;
    if (ioctl(s, SIOCSIFADDR, &q) < 0) r = -1;
    ((struct sockaddr_in *)&q.ifr_netmask)->sin_family = AF_INET;
    ((struct sockaddr_in *)&q.ifr_netmask)->sin_addr.s_addr = l->mask;
    if (r == 0 && ioctl(s, SIOCSIFNETMASK, &q) < 0) r = -1;
    close(s);
    if (r < 0) return -1;
    if (n->gw) ruta_default(n->name, n->gw, 0, metrica);        /* quita la puerta vieja */
    if (l->gw && ruta_default(n->name, l->gw, 1, metrica) < 0 && errno != EEXIST)
        logmsg("%s: no pude poner la ruta por defecto via %s (%s)", n->name, ipstr(l->gw), strerror(errno));
    return 0;
}

static void guarda_lease(Nic *n, const Lease *l, time_t ahora)
{
    n->ip = l->ip; n->mask = l->mask; n->gw = l->gw; n->srv = l->srv;
    memcpy(n->dns, l->dns, sizeof n->dns); n->ndns = l->ndns;
    snprintf(n->dominio, sizeof n->dominio, "%s", l->dominio);
    uint32_t dur = l->lease ? l->lease : 3600;
    if (dur == 0xFFFFFFFFu) dur = 365u * 24 * 3600;
    uint32_t t1 = l->t1 && l->t1 < dur ? l->t1 : dur / 2;
    n->renueva = ahora + t1;
    n->caduca = ahora + dur;
}

/* ---- DNS ---- */
static int tiene_dns(void)
{
    FILE *f = fopen(RESOLV, "r"); char b[256]; int r = 0;
    if (!f) return 0;
    while (fgets(b, sizeof b, f)) if (!strncmp(b, "nameserver", 10) && b[10] != 0) { r = 1; break; }
    fclose(f);
    return r;
}

/* resolv.conf: los DNS que dieron los routers y, si faltan, respaldo publico (maximo 3 en glibc) */
static void escribe_dns(void)
{
    static const char *resp[] = { "1.1.1.1", "8.8.8.8", "9.9.9.9" };
    char lista[3][INET_ADDRSTRLEN]; int n = 0; char dominio[96] = "";
    char tmp[600]; FILE *f;
    for (int i = 0; i < nnic; i++) {
        if (nic[i].estado != N_DHCP) continue;
        if (!dominio[0]) snprintf(dominio, sizeof dominio, "%s", nic[i].dominio);
        for (int k = 0; k < nic[i].ndns && n < 3; k++) {
            const char *s = ipstr(nic[i].dns[k]); int dup = 0;
            if (nic[i].dns[k] == 0) continue;
            for (int j = 0; j < n; j++) if (!strcmp(lista[j], s)) dup = 1;
            if (!dup) snprintf(lista[n++], INET_ADDRSTRLEN, "%s", s);
        }
    }
    for (int r = 0; r < 3 && n < 3; r++) {
        int dup = 0;
        for (int j = 0; j < n; j++) if (!strcmp(lista[j], resp[r])) dup = 1;
        if (!dup) snprintf(lista[n++], INET_ADDRSTRLEN, "%s", resp[r]);
    }
    snprintf(tmp, sizeof tmp, "%s.cain", RESOLV);
    if (!(f = fopen(tmp, "w"))) { logmsg("no pude escribir %s (%s)", RESOLV, strerror(errno)); return; }
    fputs("# generado por Cain (DNS del DHCP + respaldo)\n", f);
    if (dominio[0]) fprintf(f, "search %s\n", dominio);
    for (int j = 0; j < n; j++) fprintf(f, "nameserver %s\n", lista[j]);
    fclose(f);
    chmod(tmp, 0644);
    if (rename(tmp, RESOLV) < 0) { logmsg("no pude escribir %s (%s)", RESOLV, strerror(errno)); unlink(tmp); return; }
    logmsg("DNS: %s%s%s%s%s", lista[0], n > 1 ? ", " : "", n > 1 ? lista[1] : "", n > 2 ? ", " : "", n > 2 ? lista[2] : "");
}

/* ---- estado y pasada ---- */
static void escribe_red(void)
{
    char tmp[512], fin[512], h[16], dur[48];
    time_t ahora = time(NULL);
    snprintf(tmp, sizeof tmp, "%s/red.tmp", RUN);
    snprintf(fin, sizeof fin, "%s/red", RUN);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    hora(h, sizeof h);
    fprintf(f, "Cain - red, ultima revision a las %s\n", h);
    if (!nnic) fputs("  (no hay tarjetas de red cableadas)\n", f);
    for (int i = 0; i < nnic; i++) {
        Nic *n = &nic[i];
        switch (n->estado) {
        case N_DHCP: {
            long r = (long)(n->caduca - ahora); if (r < 0) r = 0;
            if (r >= 86400) snprintf(dur, sizeof dur, "%ld d", r / 86400);
            else if (r >= 3600) snprintf(dur, sizeof dur, "%ld h", r / 3600);
            else snprintf(dur, sizeof dur, "%ld min", r / 60);
            fprintf(f, "  %-10s %s/%d  puerta %s  (DHCP de Cain, expira en %s)\n", n->name, ipstr(n->ip), prefijo(n->mask),
                    n->gw ? ipstr(n->gw) : "-", dur);
            break; }
        case N_AJENA:     fprintf(f, "  %-10s %s  (la configuro otro: NetworkManager u otro; Cain no la toca)\n", n->name, ipstr(n->ip)); break;
        case N_SIN_CABLE: fprintf(f, "  %-10s sin cable\n", n->name); break;
        case N_ESPERA:    fprintf(f, "  %-10s con cable, esperando a NetworkManager...\n", n->name); break;
        case N_FALLA:     fprintf(f, "  %-10s el DHCP no contesta (%d intentos); sigo probando\n", n->name, n->fallos); break;
        default:          fprintf(f, "  %-10s levantando...\n", n->name); break;
        }
    }
    FILE *r = fopen(RESOLV, "r");
    if (r) {
        char b[256]; int cab = 0;
        while (fgets(b, sizeof b, r)) if (!strncmp(b, "nameserver", 10)) {
            if (!cab++) fputs("DNS:", f);
            b[strcspn(b, "\n")] = 0; fprintf(f, " %s", b + 11);
        }
        if (cab) fputc('\n', f);
        fclose(r);
    }
    fclose(f);
    rename(tmp, fin);
}

static Nic *nic_buscar(const char *name)
{
    for (int i = 0; i < nnic; i++) if (!strcmp(nic[i].name, name)) return &nic[i];
    if (nnic >= MAX_NIC) return NULL;
    Nic *n = &nic[nnic++];
    memset(n, 0, sizeof *n);
    snprintf(n->name, sizeof n->name, "%s", name);
    return n;
}

/* una tarjeta; 1 si todavia no tiene red (hay que volver a mirar pronto) */
static int red_nic(Nic *n, time_t ahora, int *cambio_dns)
{
    int metrica = (int)(n - nic) * 10 + 100;

    if (n->estado == N_DHCP) {
        if (if_ip(n->name) != n->ip) { logmsg("%s: perdio su direccion; la pido de nuevo", n->name); n->estado = N_NUEVO; *cambio_dns = 1; }
        else if (ahora >= n->caduca) { logmsg("%s: la concesion DHCP expiro; la pido de nuevo", n->name); n->estado = N_NUEVO; *cambio_dns = 1; }
        else if (ahora >= n->renueva) {
            Lease l;
            if (dhcp_renueva(n, &l) == 0) { guarda_lease(n, &l, ahora); logmsg("%s: concesion DHCP renovada", n->name); }
            else n->renueva = ahora + 60;
        }
        if (n->estado == N_DHCP) return 0;
    }

    int up = if_up(n->name);
    if (up < 0) return 1;
    if (up == 1)                                   /* recien levantada: darle tiempo a negociar el enlace */
        for (int i = 0; i < 12 && carrier(n->name) != 1; i++) dormir_ms(250);

    if (carrier(n->name) != 1) {
        if (n->estado != N_SIN_CABLE) logmsg("%s: levantada, pero sin cable", n->name);
        n->estado = N_SIN_CABLE; n->con_cable = 0;
        return 1;
    }
    if (!n->con_cable) n->con_cable = ahora;

    uint32_t ip = if_ip(n->name);
    int gracia = (gracia_off || !existe("/usr/bin/NetworkManager")) ? 0 : GRACIA_NM;
    if (ip) {
        if (n->estado != N_AJENA) logmsg("%s ya tiene %s (la configuro otro); Cain no la toca", n->name, ipstr(ip));
        n->estado = N_AJENA; n->ip = ip;
        if (!tiene_dns() && ahora - n->con_cable >= gracia) escribe_dns();
        return 0;
    }
    if (n->estado == N_AJENA) n->estado = N_NUEVO;

    if (ahora - n->con_cable < gracia) { n->estado = N_ESPERA; return 1; }
    if (ahora < n->reintento) return 1;

    logmsg("%s: con cable, pidiendo DHCP...", n->name);
    Lease l;
    if (dhcp_obtener(n, &l) == 0) {
        n->ip = 0;
        if (aplica_ip(n, &l, metrica) < 0) {
            logmsg("%s: el DHCP dio %s pero no pude configurarla (%s)", n->name, ipstr(l.ip), strerror(errno));
            n->fallos++; n->reintento = ahora + 30; n->estado = N_FALLA;
            return 1;
        }
        guarda_lease(n, &l, ahora);
        n->estado = N_DHCP; n->fallos = 0;
        logmsg("%s: %s/%d, puerta %s, servidor %s", n->name, ipstr(l.ip), prefijo(l.mask), l.gw ? ipstr(l.gw) : "(ninguna)", ipstr(l.srv));
        *cambio_dns = 1;
        return 0;
    }
    n->fallos++;
    n->reintento = ahora + (n->fallos < 5 ? 15 : 60);
    if (n->estado != N_FALLA || n->fallos % 5 == 0)
        logmsg("%s: nadie contesta al DHCP (intento %d)", n->name, n->fallos);
    n->estado = N_FALLA;
    return 1;
}

/* una vuelta por todas las tarjetas. Devuelve cuantas siguen sin red */
static int red_pasada(void)
{
    time_t ahora = time(NULL);
    int pend = 0, cambio_dns = 0;
    char p[600];
    for (int i = 0; i < nnic; i++) nic[i].visto = 0;
    snprintf(p, sizeof p, "%s/class/net", SYS);
    DIR *d = opendir(p); struct dirent *e;
    if (d) {
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.' || strlen(e->d_name) >= IFNAMSIZ || !es_cableada(e->d_name)) continue;
            Nic *n = nic_buscar(e->d_name);
            if (!n) continue;
            n->visto = 1;
            pend += red_nic(n, ahora, &cambio_dns);
        }
        closedir(d);
    }
    for (int i = 0; i < nnic; ) {                  /* tarjetas que desaparecieron (USB desenchufado) */
        if (nic[i].visto) { i++; continue; }
        if (nic[i].estado == N_DHCP) cambio_dns = 1;
        logmsg("%s: ya no existe", nic[i].name);
        nic[i] = nic[--nnic];
    }
    if (cambio_dns) escribe_dns();
    escribe_red();
    return pend;
}

/* ---------------------------------------------------------------- demonio */
static int abre_uevents(void)
{
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    int s = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (s < 0) return -1;
    if (bind(s, (struct sockaddr *)&sa, sizeof sa) < 0) { close(s); return -1; }
    return s;
}

static void bucle(void)
{
    int nl = abre_uevents();
    if (nl < 0) logmsg("aviso: no pude escuchar eventos del kernel (%s); reviso cada %d s", strerror(errno), REVISA_CADA);
    logmsg("Cain en marcha (pid %d)", getpid());
    Cuenta c = pasada(1);
    logmsg("primera revision: %d dispositivos, %d con driver (%d cargados por Cain), %d sin enlazar, %d sin driver",
           c.total, c.con, c.cargado, c.noeng, c.sinmod);
    time_t prox_drv = time(NULL) + REVISA_CADA;
    int pend = red_pasada();

    while (!salir) {
        struct pollfd pf = { .fd = nl, .events = POLLIN };
        /* mientras alguna tarjeta no tenga red se mira seguido (el cable puede llegar sin avisar) */
        int r = poll(&pf, nl >= 0 ? 1 : 0, (pend ? PASO_RED : REVISA_CADA / 2) * 1000);
        if (r < 0 && errno != EINTR) break;
        if (salir) break;
        int evento = r > 0;
        if (evento) {                              /* hubo eventos: esperar a udev y revisar */
            char buf[4096];
            sleep(ESPERA_UDEV);
            while (recv(nl, buf, sizeof buf, 0) > 0) ;
        }
        if (evento || time(NULL) >= prox_drv) {
            Cuenta n = pasada(1);
            if (n.cargado != c.cargado || n.sinmod != c.sinmod || n.noeng != c.noeng)
                logmsg("revision: %d dispositivos, %d con driver (%d cargados por Cain), %d sin enlazar, %d sin driver",
                       n.total, n.con, n.cargado, n.noeng, n.sinmod);
            c = n;
            prox_drv = time(NULL) + REVISA_CADA;
        }
        pend = red_pasada();
    }
    logmsg("Cain termina");
    unlink("/run/cain.pid");
}

static void imprime_archivo(const char *path, int ultimas)
{
    FILE *f = fopen(path, "r");
    if (!f) { printf("cain: no hay %s (el demonio no ha corrido)\n", path); return; }
    char (*ln)[512] = calloc(ultimas > 0 ? ultimas : 1, 512);
    int n = 0; char b[512];
    while (fgets(b, sizeof b, f)) {
        if (ultimas > 0) { snprintf(ln[n % ultimas], 512, "%s", b); n++; }
        else fputs(b, stdout);
    }
    fclose(f);
    if (ultimas > 0)
        for (int i = n > ultimas ? n - ultimas : 0; i < n; i++) fputs(ln[i % ultimas], stdout);
    free(ln);
}

int main(int argc, char **argv)
{
    SYS      = getenv("CAIN_SYS")      ? getenv("CAIN_SYS")      : "/sys";
    RUN      = getenv("CAIN_RUN")      ? getenv("CAIN_RUN")      : "/run/cain";
    LOGF     = getenv("CAIN_LOG")      ? getenv("CAIN_LOG")      : "/var/log/cain.log";
    MODPROBE = getenv("CAIN_MODPROBE") ? getenv("CAIN_MODPROBE") : "modprobe";
    RESOLV   = getenv("CAIN_RESOLV")   ? getenv("CAIN_RESOLV")   : "/etc/resolv.conf";
    dev = calloc(MAXDEV, sizeof *dev);
    if (!dev) return 1;
    mkdir(RUN, 0755);

    const char *cmd = argc > 1 ? argv[1] : "";
    char st[600]; snprintf(st, sizeof st, "%s/status", RUN);

    char rd[600]; snprintf(rd, sizeof rd, "%s/red", RUN);
    if (!strcmp(cmd, "status")) { imprime_archivo(st, 0); putchar('\n'); imprime_archivo(rd, 0); return 0; }
    if (!strcmp(cmd, "net")) {
        if (geteuid() != 0) { fprintf(stderr, "cain: para configurar la red hay que ser root\n"); return 1; }
        en_pantalla = 1; gracia_off = 1;
        red_pasada();
        imprime_archivo(rd, 0);
        return 0;
    }
    if (!strcmp(cmd, "log"))    { imprime_archivo(LOGF, 40); return 0; }
    if (!strcmp(cmd, "scan") || !strcmp(cmd, "check")) {
        int aplicar = !strcmp(cmd, "scan");
        if (aplicar && geteuid() != 0) { fprintf(stderr, "cain: para cargar drivers hay que ser root (usa 'cain check' para solo mirar)\n"); return 1; }
        en_pantalla = 1;
        Cuenta c = pasada(aplicar);
        printf("\n%d dispositivos: %d con driver (%d cargados ahora), %d sin enlazar, %d sin driver en este kernel\n\n",
               c.total, c.con, c.cargado, c.noeng, c.sinmod);
        imprime_archivo(st, 0);
        return 0;
    }
    if (!strcmp(cmd, "-h") || !strcmp(cmd, "--help") || !strcmp(cmd, "help")) {
        puts("Cain de los Santos Kernels - el demonio de drivers de CarlOS\n\n"
             "cain [-f] | scan | check | net | status | log\n"
             "  (sin argumentos) demonio en segundo plano     scan   cargar lo que falte ahora\n"
             "  -f demonio en primer plano                   check  solo informar, sin cargar\n"
             "  status resumen de la ultima revision          log    ultimas lineas del log\n"
             "  net    levantar la red ahora (DHCP + DNS), sin esperar a NetworkManager");
        return 0;
    }
    if (strcmp(cmd, "") && strcmp(cmd, "-d") && strcmp(cmd, "-f")) {
        fprintf(stderr, "cain: no entiendo '%s' (prueba 'cain help')\n", cmd); return 1;
    }

    if (geteuid() != 0) { fprintf(stderr, "cain: el demonio necesita root\n"); return 1; }
    signal(SIGTERM, on_term); signal(SIGINT, on_term);
    if (!strcmp(cmd, "-f")) {
        en_pantalla = 1;
    } else {                                       /* a segundo plano */
        pid_t p = fork();
        if (p < 0) { perror("fork"); return 1; }
        if (p > 0) return 0;
        setsid();
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
    }
    FILE *pf = fopen("/run/cain.pid", "w");
    if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }
    bucle();
    return 0;
}
