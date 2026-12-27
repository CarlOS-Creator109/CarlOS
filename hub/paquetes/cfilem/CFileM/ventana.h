/* SPDX-License-Identifier: GPL-2.0-or-later
 * ventana.h - la ventana de CFileM, sus menus y los trabajos en marcha (lo de los trabajos y el menu de un archivo tambien lo usa el escritorio) */
#define MEN 25
#define HER 38
#define LAT 158
#define EST 24
#define BAR 11
static Pixmap buf; static XIC xic; static int corr, cur_i = -1, ancla = -1, enc_i = -1, enc_l = -1, enc_h = -1, men_on, men_x[6], arr_barra, liga, lx0, ly0, lx1, ly1, aprieta = -1, ax, ay; static unsigned aest;
static char *hi[60]; static int nhi, phi; static Linea ruta_l, busca_l; static int campo_l;      /* campo_l: 1 = escribe la ruta, 2 = busca */
static struct Lugar { char nom[80], ruta[600], dev[60]; const char *ic; int tipo, y; } lu[40]; static int nlu;        /* tipo: 0 titulo, 1 lugar, 2 memoria montada, 3 memoria sin montar */
static struct { int x, w, n; } miga[60]; static int nmiga; static int mont = -1;

/* ---------------------------------------------------------------- trabajos en marcha */
static void lee_obras(void)
{
    for (int i = 0; i < nob; i++) {
        struct Obra *o = &ob[i]; ssize_t n; int st, fin = 0;
        while ((n = read(o->fd, o->lee + o->nl, sizeof o->lee - 1 - (size_t)o->nl)) > 0) {
            o->nl += (int)n; o->lee[o->nl] = 0; char *a = o->lee, *q;
            while ((q = strchr(a, '\n'))) {
                *q = 0; int z = 0;
                if (sscanf(a, "P %lld %lld %n", &o->h, &o->t, &z) >= 2 && z) snprintf(o->ahora, sizeof o->ahora, "%.199s", a + z);
                else if (o->nerr < 7) { size_t k = o->err ? strlen(o->err) : 0; const char *m = !strncmp(a, "E ", 2) ? a + 2 : a; o->err = realloc(o->err, k + strlen(m) + 2); sprintf(o->err + k, "%s\n", m); o->nerr++; } else o->nerr++;
                a = q + 1; repinta = 1;
            }
            memmove(o->lee, a, strlen(a) + 1); o->nl = (int)strlen(o->lee); if (o->nl > (int)sizeof o->lee - 10) o->nl = 0;
        }
        if (n == 0) fin = 1;
        if (!fin) continue;
        st = 0; waitpid(o->pid, &st, 0); close(o->fd); struct Obra x = *o; memmove(o, o + 1, sizeof *o * (size_t)(nob - i - 1)); nob--; i--; releer = 1; repinta = 1;
        if (x.err && !(WIFEXITED(st) && !WEXITSTATUS(st))) { const char *l[8]; int k = 0; char *g = x.err, *s, m[60]; while ((s = strsep(&g, "\n")) && k < 7) if (*s) l[k++] = s; if (x.nerr > 7) { snprintf(m, sizeof m, "...y %d más", x.nerr - 7); l[k++] = m; } const char *b[] = { "Aceptar" }; dialogo(escritorio ? 0 : win, "No todo salió bien", NULL, l, k, NULL, b, 1, 0); }
        free(x.err);
    }
}
static void cancela(int i) { if (i < nob) kill(-ob[i].pid, SIGTERM); }
static void dice_obra(const struct Obra *o, char *b, size_t n) { static const char *v[] = { "Copiando", "Moviendo", "Borrando", "Tirando", "Trabajando:" }; snprintf(b, n, "%s %.150s", v[o->que], o->ahora); }

static void programa(char **v, const char *que)         /* un programa como trabajo (tar, unzip...) */
{
    int t[2]; if (nob == 8 || pipe2(t, O_CLOEXEC)) return;
    struct Obra *o = &ob[nob]; memset(o, 0, sizeof *o); o->que = 4; o->ini = ms(); snprintf(o->ahora, sizeof o->ahora, "%.190s", que);
    if (!(o->pid = fork())) { setpgid(0, 0); signal(SIGPIPE, SIG_DFL); int z = open("/dev/null", O_RDWR); dup2(z, 0); dup2(z, 1); dup2(t[1], 2); execvp(v[0], v); dprintf(2, "No encontré el programa %s\n", v[0]); _exit(127); }
    close(t[1]); if (o->pid < 0) { close(t[0]); return; }
    setpgid(o->pid, o->pid); o->fd = t[0]; fcntl(o->fd, F_SETFL, O_NONBLOCK); nob++; repinta = 1;
}

static int termina(const char *s, const char *f) { size_t a = strlen(s), b = strlen(f); return a > b && !strcasecmp(s + a - b, f); }
static int es_tar(const char *n) { static const char *e[] = { ".tar", ".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz", ".tar.zst" }; for (int i = 0; i < 8; i++) if (termina(n, e[i])) return 1; return 0; }
static void extrae(const Arch *a)
{
    char d[PATH_MAX], n[300], o[PATH_MAX]; dir_de(a, d); snprintf(n, sizeof n, "%.290s", a->nom); char *p;
    if (es_tar(n) || !strcmp(a->mime, "application/zip") || termina(n, ".7z") || termina(n, ".rar")) {
        if ((p = strcasestr(n, ".tar")) || (p = strrchr(n, '.'))) if (p != n) *p = 0;
        nombre_libre(d, n, o, sizeof o); if (mkdir(o, 0777)) { avisa(win, "Extraer", "No se pudo crear la carpeta:", err_es(errno)); return; }
        char *t[] = { "tar", "xf", a->ruta, "-C", o, NULL }, *z[] = { "unzip", "-q", a->ruta, "-d", o, NULL }, *py[] = { "python3", "-m", "zipfile", "-e", a->ruta, o, NULL }, *bs[] = { "bsdtar", "xf", a->ruta, "-C", o, NULL }, s7[PATH_MAX + 4]; snprintf(s7, sizeof s7, "-o%s", o); char *sz[] = { "7z", "x", "-y", a->ruta, s7, NULL };
        programa(es_tar(a->nom) ? t : !strcmp(a->mime, "application/zip") ? instalado("unzip") ? z : py : instalado("7z") ? sz : bs, a->nom); return;
    }
    p = strrchr(n, '.'); const char *c = p ? p : "", *g = !strcasecmp(c, ".xz") ? "xz" : !strcasecmp(c, ".bz2") ? "bzip2" : !strcasecmp(c, ".zst") ? "zstd" : "gzip"; if (p && p != n) *p = 0;
    nombre_libre(d, n, o, sizeof o); char *v[] = { "sh", "-c", "exec \"$0\" -dc < \"$1\" > \"$2\"", (char *)g, a->ruta, o, NULL }; programa(v, a->nom);
}

static void comprime(void)
{
    int n; char **v = elegidos(&n), d[PATH_MAX], o[PATH_MAX], b[300]; if (!n) { free(v); return; }
    snprintf(d, sizeof d, "%s", v[0]); padre_de(d); snprintf(b, sizeof b, "%.200s.tar.gz", n == 1 ? base_n(v[0]) : base_n(d)); nombre_libre(d, b, o, sizeof o);
    char **a = calloc((size_t)n + 8, sizeof *a); int k = 0; a[k++] = "tar"; a[k++] = "czf"; a[k++] = o; a[k++] = "-C"; a[k++] = d; a[k++] = "--";
    for (int i = 0; i < n; i++) { char r[PATH_MAX]; snprintf(r, sizeof r, "./%.300s", base_n(v[i])); a[k++] = dup_s(r); }
    programa(a, base_n(o)); for (int i = 6; i < k; i++) free(a[i]); free(a); suelta_v(v, n);
}

static void pon_fondo(const char *img)
{
    const char *c = getenv("CWM_CONFIG"); char p[900], l[1200], aj[60] = "llenar", nv[20] = "auto"; if (c) snprintf(p, sizeof p, "%.800s/fondo", c); else snprintf(p, sizeof p, "%.600s/.config/cwm/fondo", hogar);
    FILE *f = fopen(p, "r"); while (f && fgets(l, sizeof l, f)) { sscanf(l, "ajuste=%59s", aj); sscanf(l, "nieve=%19s", nv); } if (f) fclose(f);
    char d[900]; snprintf(d, sizeof d, "%s", p); padre_de(d); haz_dirs(d, 0755);
    if (!(f = fopen(p, "w"))) { avisa(win, "Fondo", "No se pudo guardar:", err_es(errno)); return; }
    fprintf(f, "fondo=imagen:%s\najuste=%s\nnieve=%s\n", img, aj, nv); fclose(f); char *v[] = { "sh", "-c", "cwm-fondo --olvida; cwm --recargar", NULL }; corre(v, hogar);
}

static void enlaza(void) { int n; char **v = elegidos(&n), b[PATH_MAX]; for (int i = 0; i < n; i++) { nombre_libre(dir_escritorio(), base_n(v[i]), b, sizeof b); if (symlink(v[i], b)) { avisa(win, "CFileM", "No se pudo crear el enlace:", err_es(errno)); break; } } suelta_v(v, n); }

static void menu_con(Arch *a, int x, int y)             /* Abrir con... */
{
    int o[24], n = abre_con(a->mime, o, 24), nf, r; const char *it[28]; char d[PATH_MAX], **f = elegidos(&nf); static char s[24][140], mime[200]; dir_de(a, d); snprintf(mime, sizeof mime, "%s", a->mime);
    for (int i = 0; i < n; i++) { snprintf(s[i], 140, "%s%s", apps[o[i]].nom, !i && n > 1 ? "  (el de siempre)" : ""); it[i] = s[i]; }
    int k = n; if (n) it[k++] = NULL; it[k++] = "Otro programa...";
    r = menu(fu, x, y, it, k); if (r == k - 1) otro_comando(f, nf, d);
    else if (r >= 0 && r < n) {
        if (r) { char m[300]; snprintf(m, sizeof m, "¿Abrir siempre con %.100s?", apps[o[r]].nom); const char *l[] = { m, mime }, *b[] = { "Siempre", "Solo esta vez", "Cancelar" }; int q = dialogo(win, "Abrir con", ico(a->ic, 64), l, 2, NULL, b, 3, 0); if (q < 0 || q == 2) { suelta_v(f, nf); return; } if (!q) prefiere(mime, apps[o[r]].id); }
        corre_app(&apps[o[r]], f, nf, d);
    }
    suelta_v(f, nf);
}

enum { M_ABRE = 1, M_CON, M_EXTRAE, M_FONDO, M_CORTA, M_COPIA, M_PEGA, M_PEGAD, M_NOMBRE, M_COMPRIME, M_ENLAZA, M_TIRA, M_BORRA, M_PROP, M_REST, M_CARP, M_ARCH, M_TERM, M_TODO, M_VACIA, M_RUTA, M_VENT, M_CIERRA, M_ICONOS, M_LISTA, M_MAS, M_MENOS, M_O0, M_O1, M_O2, M_O3, M_REVES, M_OCULTOS, M_RELEE, M_ATRAS, M_ADEL, M_ARRIBA, M_INICIO, M_ESCRI, M_PAPEL, M_ATAJOS, M_ACERCA };
typedef struct { const char *s; int a; } Op;
static int menu_op(int x, int y, const Op *o, int n) { const char *it[40]; for (int i = 0; i < n; i++) it[i] = o[i].s; int r = menu(fu, x, y, it, n); return r < -100 ? r : r < 0 ? 0 : o[r].a; }
static int hay_que_pegar(void) { return corte.s || XGetSelectionOwner(dpy, A_clip) != None; }

static void haz(int m, int xr, int yr);
static void menu_arch(int i, int xr, int yr)            /* clic derecho en un archivo */
{
    Op o[24]; int n = 0, varios = cuantos() > 1; Arch *a = &ar[i];
    if (!escritorio && es_papelera(aqui)) { o[n++] = (Op){ "Restaurar", M_REST }; o[n++] = (Op){ NULL, 0 }; o[n++] = (Op){ "Borrar para siempre", M_BORRA }; o[n++] = (Op){ "Propiedades", M_PROP }; haz(menu_op(xr, yr, o, n), xr, yr); return; }
    o[n++] = (Op){ "Abrir\tEnter", M_ABRE }; if (!a->dir && !a->roto) o[n++] = (Op){ "Abrir con...", M_CON };
    if (!varios && a->dir) o[n++] = (Op){ "Abrir terminal aquí", M_TERM };
    if (!varios && !strcmp(a->ic, "comprimido")) o[n++] = (Op){ "Extraer aquí", M_EXTRAE };
    if (!varios && !strcmp(a->ic, "imagen") && instalado("cwm-fondo")) o[n++] = (Op){ "Poner de fondo", M_FONDO };
    o[n++] = (Op){ NULL, 0 }; o[n++] = (Op){ "Cortar\tCtrl+X", M_CORTA }; o[n++] = (Op){ "Copiar\tCtrl+C", M_COPIA }; if (!varios && a->dir && hay_que_pegar()) o[n++] = (Op){ "Pegar adentro", M_PEGAD };
    o[n++] = (Op){ NULL, 0 }; if (!varios) o[n++] = (Op){ "Cambiar nombre...\tF2", M_NOMBRE };
    o[n++] = (Op){ "Comprimir en .tar.gz", M_COMPRIME }; if (!escritorio) o[n++] = (Op){ "Crear enlace en el escritorio", M_ENLAZA };
    o[n++] = (Op){ NULL, 0 }; o[n++] = (Op){ "Mover a la papelera\tSupr", M_TIRA }; o[n++] = (Op){ "Propiedades\tCtrl+I", M_PROP };
    haz(menu_op(xr, yr, o, n), xr, yr);
}

/* ---------------------------------------------------------------- moverse */
static void vigila_dir(void) { if (vigila >= 0) inotify_rm_watch(inot, vigila); vigila = inotify_add_watch(inot, aqui, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR); }
static void pon_titulo(void) { char b[400]; snprintf(b, sizeof b, "%.300s", !strcmp(aqui, esp[7]) ? "Papelera" : !strcmp(aqui, hogar) ? "Inicio" : base_n(aqui)); titula(win, b); }

static void carga(void)                                 /* vuelve a leer la carpeta sin perder lo elegido */
{
    Arch *v = ar; int nv = nar, err; char cn[300] = ""; if (cur_i >= 0 && cur_i < nar) snprintf(cn, sizeof cn, "%.299s", ar[cur_i].nom);
    ar = NULL; nar = 0; cur_i = ancla = enc_i = -1; err = lee_dir(aqui, busca_l.s); if (nar) qsort(ar, (size_t)nar, sizeof(Arch), cmp);
    for (int i = 0, j = 0; i < nar && nv; i++) for (int k = 0; k < nv; k++, j = (j + 1) % nv) if (v[j].nom && !strcmp(v[j].nom, ar[i].nom)) { ar[i].sel = v[j].sel; if (v[j].mini && v[j].fecha == ar[i].fecha && v[j].tam == ar[i].tam) { ar[i].p = v[j].p; ar[i].mini = 1; v[j].p.px = NULL; } break; }
    for (int i = 0; i < nar && *cn; i++) if (!strcmp(ar[i].nom, cn)) cur_i = ancla = i;
    for (int i = 0; i < nv; i++) suelta_a(&v[i]);
    free(v); repinta = 1;
    if (err == ENOENT) { char d[PATH_MAX]; struct stat s; snprintf(d, sizeof d, "%s", aqui); while (stat(d, &s) && strcmp(d, "/")) padre_de(d); snprintf(aqui, sizeof aqui, "%s", d); vigila_dir(); pon_titulo(); carga(); }
}

static void ve_a(const char *d_, int guarda)
{
    char d[PATH_MAX], viejo[PATH_MAX]; snprintf(d, sizeof d, "%s", d_); size_t n = strlen(d); while (n > 1 && d[n - 1] == '/') d[--n] = 0;
    if (!strcmp(d, esp[7])) haz_dirs(d, 0700);
    DIR *q = opendir(d); if (!q) { int e = errno; char m[400]; snprintf(m, sizeof m, "No se puede abrir %.300s", base_n(d)); avisa(win, "CFileM", m, err_es(e)); return; } closedir(q);
    snprintf(viejo, sizeof viejo, "%s", aqui); snprintf(aqui, sizeof aqui, "%s", d); busca_l.s[0] = 0; busca_l.c = busca_l.m = 0; campo_l = 0; vacia(); cur_i = ancla = -1; corr = 0; carga(); vigila_dir(); pon_titulo();
    if (strlen(viejo) > strlen(aqui)) { char p[PATH_MAX]; snprintf(p, sizeof p, "%s", viejo); padre_de(p); if (!strcmp(p, aqui)) for (int i = 0; i < nar; i++) if (!strcmp(ar[i].nom, base_n(viejo))) { cur_i = ancla = i; ar[i].sel = 1; } }          /* al subir queda marcada la carpeta de donde vienes */
    if (guarda) { while (nhi > phi + 1) free(hi[--nhi]); if (nhi == 60) { free(hi[0]); memmove(hi, hi + 1, sizeof *hi * 59); nhi--; } hi[nhi++] = dup_s(aqui); phi = nhi - 1; }
}
static void hist_ve(int d) { if (phi + d < 0 || phi + d >= nhi) return; phi += d; char p[PATH_MAX]; snprintf(p, sizeof p, "%s", hi[phi]); ve_a(p, 0); }
static void sube_dir(void) { char p[PATH_MAX]; snprintf(p, sizeof p, "%s", aqui); padre_de(p); if (strcmp(p, aqui)) ve_a(p, 1); }

/* ---------------------------------------------------------------- lugares de la izquierda */
static void etiqueta(const char *dev, char *o, size_t max)      /* el nombre que le pusieron a la memoria */
{
    DIR *d = opendir("/dev/disk/by-label"); struct dirent *e; char p[600], l[300]; o[0] = 0;
    while (d && (e = readdir(d))) { snprintf(p, sizeof p, "/dev/disk/by-label/%.250s", e->d_name); ssize_t n = readlink(p, l, sizeof l - 1); if (n <= 0) continue; l[n] = 0; if (strcmp(base_n(l), dev)) continue; size_t k = 0; int c; for (char *s = e->d_name; *s && k + 1 < max; s++) if (s[0] == '\\' && s[1] == 'x' && sscanf(s + 2, "%2x", &c) == 1) { o[k++] = (char)c; s += 3; } else o[k++] = *s; o[k] = 0; }
    if (d) closedir(d);
}
static long lee_num(const char *p) { FILE *f = fopen(p, "r"); long v = 0; if (f) { if (fscanf(f, "%ld", &v) != 1) v = 0; fclose(f); } return v; }

static void pon_lugar(int t, const char *n, const char *r, const char *dev, const char *ic) { if (nlu == 40) return; struct Lugar *l = &lu[nlu++]; memset(l, 0, sizeof *l); l->tipo = t; l->ic = ic; snprintf(l->nom, sizeof l->nom, "%.79s", n); snprintf(l->ruta, sizeof l->ruta, "%.599s", r); snprintf(l->dev, sizeof l->dev, "%.59s", dev); }
static void lugares(void)
{
    char l[1500], dv[300], mp[900], n[100]; nlu = 0; pon_lugar(0, "Lugares", "", "", NULL);
    for (int i = 0; i < 7; i++) if (esp[i][0]) pon_lugar(1, NESP[i], esp[i], "", IESP[i]);
    pon_lugar(1, "Papelera", esp[7], "", papelera_llena() ? "papelera-llena" : "papelera"); pon_lugar(0, "Memorias y discos", "", "", NULL); pon_lugar(1, "Sistema", "/", "", "disco");
    char ya[40][60]; int nya = 0; FILE *f = fopen("/proc/self/mounts", "r");
    while (f && fgets(l, sizeof l, f)) {
        if (sscanf(l, "%299s %899s", dv, mp) != 2) continue;
        char *o = mp; for (char *s = mp; *s; s++) { int c; if (*s == '\\' && sscanf(s + 1, "%3o", (unsigned *)&c) == 1) { *o++ = (char)c; s += 3; } else *o++ = *s; } *o = 0;
        if (!strncmp(dv, "/dev/", 5) && nya < 40) snprintf(ya[nya++], 60, "%.59s", base_n(dv));
        if (strncmp(mp, "/media/", 7) && strncmp(mp, "/run/media/", 11) && (strncmp(mp, "/mnt", 4) || (mp[4] == '/' && strchr(mp + 5, '/')))) continue;
        char q[400]; snprintf(q, sizeof q, "/sys/class/block/%.200s/../removable", base_n(dv)); int usb = lee_num(q) != 0; etiqueta(base_n(dv), n, sizeof n); pon_lugar(2, *n ? n : base_n(mp), mp, dv, strstr(dv, "/sr") ? "iso" : usb ? "usb" : "disco");
    }
    if (f) fclose(f);
    DIR *d = instalado("udisksctl") ? opendir("/sys/class/block") : NULL; struct dirent *e;
    while (d && (e = readdir(d))) {
        char q[500]; int m = 0; if (e->d_name[0] == '.' || !strncmp(e->d_name, "loop", 4) || !strncmp(e->d_name, "ram", 3) || !strncmp(e->d_name, "zram", 4)) continue;
        for (int i = 0; i < nya; i++) m |= !strcmp(ya[i], e->d_name);
        snprintf(q, sizeof q, "/sys/class/block/%.200s/partition", e->d_name); int part = !access(q, F_OK); snprintf(q, sizeof q, part ? "/sys/class/block/%.200s/../removable" : "/sys/class/block/%.200s/removable", e->d_name); if (m || !lee_num(q)) continue;
        snprintf(q, sizeof q, "/sys/class/block/%.200s/size", e->d_name); long long t = lee_num(q); etiqueta(e->d_name, n, sizeof n); if (t < 100 || (!part && !*n)) continue;          /* sin particiones y sin etiqueta: vacia o es el disco completo */
        char b[40]; if (!*n) snprintf(n, sizeof n, "Memoria de %s", tam_s(t * 512, b)); snprintf(q, sizeof q, "/dev/%.50s", e->d_name); pon_lugar(3, n, "", q, strstr(q, "/sr") ? "iso" : "usb");
    }
    if (d) closedir(d);
    int y = MEN + HER + 6; for (int i = 0; i < nlu; i++) { if (!lu[i].tipo && i) y += 10; lu[i].y = y; y += lu[i].tipo ? 27 : 22; }
}

static void monta(int i, int quita_)                    /* con udisks, sin contrasena para el usuario que esta sentado enfrente */
{
    char d[60], b[600] = "", p[600]; snprintf(d, sizeof d, "%s", lu[i].dev); int t[2], st = 1; if (pipe(t)) return;
    pid_t h = fork(); if (!h) { hijo(); dup2(t[1], 1); dup2(t[1], 2); close(t[0]); execlp("udisksctl", "udisksctl", quita_ ? "unmount" : "mount", "--no-user-interaction", "-b", d, (char *)NULL); _exit(127); }
    close(t[1]); size_t k = 0; ssize_t n; while (k < sizeof b - 1 && (n = read(t[0], b + k, sizeof b - 1 - k)) > 0) k += (size_t)n; b[k] = 0; close(t[0]); waitpid(h, &st, 0); b[strcspn(b, "\n")] = 0;
    if (st) { avisa(win, quita_ ? "Expulsar" : "Abrir memoria", quita_ ? "No se pudo expulsar. ¿Algún programa la está usando?" : "No se pudo abrir la memoria.", b); return; }
    if (quita_) { lugares(); repinta = 1; avisa(win, "Expulsar", "Ya puedes sacar la memoria.", NULL); return; }
    char *q = strstr(b, " at /"); if (q) { snprintf(p, sizeof p, "%s", q + 4); size_t z = strlen(p); if (z && p[z - 1] == '.') p[z - 1] = 0; lugares(); ve_a(p, 1); }
}

/* ---------------------------------------------------------------- donde va cada cosa */
static int vx(void) { return LAT; }
static int vy(void) { return MEN + HER + (cf.lista ? 24 : 0); }
static int vw(void) { return W - LAT - BAR; }
static int vh(void) { return H - vy() - EST; }
static int celw(void) { return cf.lado + 52 < 96 ? 96 : cf.lado + 52; }
static int celh(void) { return cf.lista ? 26 : cf.lado + 46; }
static int cols(void) { int c = cf.lista ? 1 : (vw() - 8) / celw(); return c < 1 ? 1 : c; }
static int alto_t(void) { return (nar + cols() - 1) / cols() * celh() + 12; }
static void donde(int i, int *x, int *y, int *w, int *h) { int c = cols(); *w = cf.lista ? vw() : celw(); *h = celh(); *x = vx() + (cf.lista ? 0 : 6 + i % c * *w); *y = vy() + 6 + i / c * *h - corr; }
static int en(int mx, int my)
{
    if (mx < vx() || mx >= vx() + vw() || my < vy() || my >= vy() + vh()) return -1;
    int c = cols(), f = (my - vy() - 6 + corr), k = cf.lista ? 0 : (mx - vx() - 6) / celw(); if (f < 0 || k >= c || mx < vx() + 6 * !cf.lista) return -1;
    int i = f / celh() * c + k, x, y, w, h; if (i >= nar) return -1;
    if (cf.lista) return mx < vx() + vw() - 330 || ar[i].sel ? i : -1;      /* en el vacio de la derecha se puede jalar para elegir varios */
    donde(i, &x, &y, &w, &h); return mx > x + 5 && mx < x + w - 5 && my > y + 1 ? i : -1;
}
static void corre_a(int v) { int m = alto_t() - vh(); if (v > m) v = m; if (v < 0) v = 0; if (v != corr) { corr = v; repinta = 1; } }
static void a_la_vista(int i) { int x, y, w, h; donde(i, &x, &y, &w, &h); if (y < vy()) corre_a(corr - (vy() - y) - 4); else if (y + h > vy() + vh()) corre_a(corr + y + h - vy() - vh() + 4); }

/* ---------------------------------------------------------------- dibujo */
static void poli(unsigned long c, XPoint *p, int n) { XSetForeground(dpy, gc, c); XFillPolygon(dpy, buf, gc, p, n, Convex, CoordModeOrigin); }
static void flecha_b(int x, int y, int d, int si)       /* d: 0 izq, 1 der, 2 arriba */
{
    unsigned long c = si ? hacia(U.act2, 0, .15) : U.gris; short X_ = (short)x, Y = (short)y;
    if (d < 2) { int s = d ? 1 : -1; XPoint p[3] = { { (short)(X_ + 7 * s), Y }, { X_, (short)(Y - 7) }, { X_, (short)(Y + 7) } }; poli(c, p, 3); rellena(buf, c, d ? x - 7 : x, y - 2, 7, 5); }
    else { XPoint p[3] = { { X_, (short)(Y - 8) }, { (short)(X_ - 7), (short)(Y - 1) }, { (short)(X_ + 7), (short)(Y - 1) } }; poli(c, p, 3); rellena(buf, c, x - 2, y - 1, 5, 8); }
}

static void pinta_menus(void)
{
    static const char *const N[] = { "Archivo", "Editar", "Ver", "Ir", "Ayuda" }; degradado(buf, hacia(U.menu, 0xffffff, .5), U.menu, 0, 0, W, MEN); men_x[0] = 4;
    for (int i = 0; i < 5; i++) { int w = ancho_t(fu, N[i], (int)strlen(N[i])) + 18; men_x[i + 1] = men_x[i] + w; if (men_on == i + 1) degradado(buf, U.act1, U.act2, men_x[i], 1, w, MEN - 2); texto(buf, fu, men_on == i + 1 ? U.acttxt : U.txt, men_x[i], 0, w, MEN - 1, N[i], 1); }
}
static int busca_x(void) { return W - 196; }
static void pinta_barra(void)
{
    unsigned long a = hacia(U.papel, 0xffffff, .5), b = U.papel; degradado(buf, a, b, 0, MEN, W, HER); rellena(buf, U.gris, 0, MEN + HER - 1, W, 1); rellena(buf, U.gris, 0, MEN - 1, W, 1);
    for (int i = 0; i < 4; i++) { int x = 6 + i * 32, si = i == 0 ? phi > 0 : i == 1 ? phi < nhi - 1 : i == 2 ? strcmp(aqui, "/") != 0 : 1; if (enc_h == i && si) { rellena(buf, U.gris, x, MEN + 5, 30, 27); degradado(buf, 0xffffff, U.papel, x + 1, MEN + 6, 28, 25); } if (i < 3) flecha_b(x + 15, MEN + 18, i, si); else pon_pic2(buf, ico("inicio", 22), x + 4, MEN + 7, a, b, MEN, HER); }
    int x0 = 140, w = busca_x() - x0 - 8;
    if (campo_l == 1) lin_pinta(buf, &ruta_l, x0, MEN + 5, w, 27, 1, NULL);
    else {
        rellena(buf, U.gris, x0, MEN + 5, w, 27); rellena(buf, 0xffffff, x0 + 1, MEN + 6, w - 2, 25); nmiga = 0; int x = x0 + 6, tot = 0, pz = 0; char s[60][120]; int n0[60], an[60]; size_t h = strlen(hogar);
        int en_h = strcmp(hogar, "/") && !strncmp(aqui, hogar, h) && (!aqui[h] || aqui[h] == '/'), pap = es_papelera(aqui); size_t i = pap ? strlen(esp[7]) : en_h ? h : 0;
        snprintf(s[pz], 120, "%s", pap ? "Papelera" : en_h ? "Inicio" : "Sistema"); n0[pz++] = pap || en_h ? (int)i : 1; if (!pap && !en_h) i = 0;
        while (aqui[i] && pz < 60) { while (aqui[i] == '/') i++; if (!aqui[i]) break; size_t k = strcspn(aqui + i, "/"); snprintf(s[pz], 120, "%.*s", (int)(k > 118 ? 118 : k), aqui + i); i += k; n0[pz++] = (int)i; }
        for (int k = 0; k < pz; k++) { an[k] = ancho_t(k == pz - 1 ? fn : fu, s[k], (int)strlen(s[k])) + 14; if (an[k] > 200) an[k] = 200; tot += an[k] + 10; }
        int k = 0; while (k < pz - 1 && tot > w - 20) tot -= an[k++] + 10;
        if (k) { texto(buf, fu, U.gris, x, MEN + 5, 16, 27, "…", 0); x += 14; }
        for (; k < pz; k++) { if (x + an[k] > x0 + w - 4) an[k] = x0 + w - 4 - x; if (an[k] < 10) break; miga[nmiga].x = x; miga[nmiga].w = an[k]; miga[nmiga].n = n0[k]; if (enc_h == 100 + nmiga) rellena(buf, hacia(U.act2, 0xffffff, .75), x, MEN + 8, an[k], 21); nmiga++; texto(buf, k == pz - 1 ? fn : fu, k == pz - 1 ? hacia(U.act2, 0, .25) : U.txt, x + 6, MEN + 5, an[k] - 8, 27, s[k], 0); x += an[k]; if (k < pz - 1) texto(buf, fu, U.gris, x, MEN + 5, 10, 27, "›", 1); x += 10; }
    }
    lin_pinta(buf, &busca_l, busca_x(), MEN + 5, 154, 27, campo_l == 2, "Buscar aquí");
    int x = W - 36; rellena(buf, U.gris, x, MEN + 5, 30, 27); degradado(buf, 0xffffff, enc_h == 5 ? hacia(U.act2, 0xffffff, .7) : U.papel, x + 1, MEN + 6, 28, 25); unsigned long c = hacia(U.act2, 0, .15);
    if (cf.lista) for (int i = 0; i < 4; i++) rellena(buf, c, x + 8 + i % 2 * 8, MEN + 12 + i / 2 * 8, 6, 6); else for (int i = 0; i < 3; i++) { rellena(buf, c, x + 7, MEN + 12 + i * 5, 3, 3); rellena(buf, c, x + 12, MEN + 12 + i * 5, 11, 3); }
}

static void pinta_lugares(void)
{
    rellena(buf, U.papel, 0, MEN + HER, LAT - 1, H - MEN - HER - EST); rellena(buf, U.gris, LAT - 1, MEN + HER, 1, H - MEN - HER - EST); int mejor = -1; size_t ml = 0;
    for (int i = 0; i < nlu; i++) { size_t n = strlen(lu[i].ruta); if (lu[i].tipo && lu[i].tipo < 3 && !strncmp(aqui, lu[i].ruta, n) && (!aqui[n] || aqui[n] == '/' || n == 1) && n > ml && (!strcmp(aqui, lu[i].ruta) || lu[i].tipo == 2)) mejor = i, ml = n; }
    for (int i = 0; i < nlu; i++) {
        struct Lugar *l = &lu[i]; if (l->y + 27 > H - EST) break;
        if (!l->tipo) { texto(buf, fn, hacia(U.txt, U.papel, .35), 10, l->y, LAT - 14, 20, l->nom, 0); continue; }
        int on = i == mejor, dd = dd_de && dd_dir[0] && !strcmp(dd_dir, l->ruta) && enc_l == i; unsigned long f = on ? U.act2 : i == enc_l || dd ? hacia(U.act2, U.papel, .7) : U.papel;
        if (on) degradado(buf, U.act1, U.act2, 4, l->y, LAT - 9, 26); else if (f != U.papel) rellena(buf, f, 4, l->y, LAT - 9, 26);
        pon_pic2(buf, ico(l->ic, 20), 12, l->y + 3, on ? U.act1 : f, on ? U.act2 : f, l->y, 26); texto(buf, fu, on ? U.acttxt : l->tipo == 3 ? hacia(U.txt, U.papel, .4) : U.txt, 38, l->y, LAT - (l->tipo == 2 ? 68 : 46), 26, l->nom, 0);
        if (l->tipo == 2) { XPoint p[3] = { { LAT - 18, (short)(l->y + 8) }, { LAT - 23, (short)(l->y + 14) }, { LAT - 13, (short)(l->y + 14) } }; unsigned long c = on ? U.acttxt : hacia(U.txt, U.papel, .3); poli(c, p, 3); rellena(buf, c, LAT - 23, l->y + 16, 11, 2); }
    }
}

static const Pic *su_pic(Arch *a, int lado) { return a->p.px && a->p.w <= lado && a->p.h <= lado ? &a->p : ico(a->ic, lado); }
static void col_lista(int *f, int *t, int *k) { *k = vx() + vw() - 104; *t = *k - 84; *f = *t - 150; if (vw() < 560) *k = vx() + vw() + 9999; if (vw() < 560) { *t = vx() + vw() - 84; *f = *t - 150; } if (vw() < 420) *f = -1; }

static void pinta_vista(void)
{
    rellena(buf, 0xffffff, LAT, MEN + HER, W - LAT, H - MEN - HER - EST); int f, t, k; char b[80]; col_lista(&f, &t, &k);
    int lado = cf.lista ? 20 : cf.lado, i0 = corr / celh() * cols(), dn = dd_de && dd_dir[0]; if (i0 < 0) i0 = 0;
    for (int i = i0; i < nar; i++) {
        int x, y, w, h; donde(i, &x, &y, &w, &h); if (y > vy() + vh()) break;
        Arch *a = &ar[i]; int blan = dn && a->dir && !strcmp(dd_dir, a->ruta); unsigned long bg = blan ? hacia(U.act2, 0xffffff, .4) : a->sel ? hacia(U.act2, 0xffffff, .68) : i == enc_i ? hacia(U.act2, 0xffffff, .9) : 0xffffff, tx = a->noleo || a->roto ? 0x8a938e : 0x1c2622; const Pic *p = su_pic(a, lado);
        if (corte.s && corte.mover) { size_t n = strlen(a->ruta); for (char *q = corte.s; (q = strstr(q, a->ruta)); q++) if ((q == corte.s || q[-1] == '\n') && (!q[n] || q[n] == '\n')) tx = 0xa0a8a4; }
        if (cf.lista) {
            if (i & 1 && bg == 0xffffff) bg = 0xf6f9f7;
            rellena(buf, bg, x, y, w, h); pon_pic(buf, p, x + 10 + (20 - p->w) / 2, y + 3 + (20 - p->h) / 2, bg); texto(buf, fu, tx, x + 38, y, (f > 0 ? f : t) - x - 48, h, a->ver, 0);
            if (f > 0) texto(buf, fu, 0x5d6862, f, y, 146, h, fecha_s(a->fecha, b), 0);
            texto(buf, fu, 0x5d6862, t, y, 74, h, a->dir ? "" : tam_s(a->tam, b), 2); if (k < W) texto(buf, fu, 0x5d6862, k + 4, y, 98, h, tipo_s(a), 0);
        } else {
            char l1[300], l2[300]; parte(a->ver, w - 12, l1, l2); int alto = lado + 12 + (l2[0] ? 30 : 16);
            if (bg != 0xffffff) { rellena(buf, bg, x + 3, y, w - 6, alto); if (a->sel) { XSetForeground(dpy, gc, hacia(U.act2, 0xffffff, .3)); XDrawRectangle(dpy, buf, gc, x + 3, y, (unsigned)w - 7, (unsigned)alto - 1); } }
            pon_pic(buf, p, x + (w - p->w) / 2, y + 5 + (lado - p->h), bg); texto(buf, fu, tx, x + 6, y + lado + 8, w - 12, 15, l1, 1); if (l2[0]) texto(buf, fu, tx, x + 6, y + lado + 22, w - 12, 15, l2, 1);
        }
        if (a->enlace) pon_pic(buf, ico("enlace", cf.lista ? 10 : 16), cf.lista ? x + 8 : x + (w + lado) / 2 - 14, cf.lista ? y + 14 : y + lado - 10, bg);
        if (a->noleo && !a->roto) pon_pic(buf, ico("candado", cf.lista ? 12 : 18), cf.lista ? x + 22 : x + (w - lado) / 2 - 2, cf.lista ? y + 2 : y + 4, bg);
        if (i == cur_i && !a->sel) { XSetForeground(dpy, gc, hacia(U.act2, 0xffffff, .5)); if (cf.lista) XDrawRectangle(dpy, buf, gc, x, y, (unsigned)w - 1, (unsigned)h - 1); }
    }
    if (cf.lista) {
        int y = MEN + HER; degradado(buf, 0xffffff, U.papel, LAT, y, W - LAT, 23); rellena(buf, U.gris, LAT, y + 23, W - LAT, 1); static const char *N[] = { "Nombre", "Modificado", "Tamaño", "Tipo" }; int cx[4] = { LAT + 38, f, t, k + 4 }, cw[4] = { 0, 146, 74, 98 };
        for (int i = 0; i < 4; i++) if (cx[i] > 0 && cx[i] < W) { char s[60]; snprintf(s, sizeof s, "%s%s", N[i], cf.orden == i ? cf.alreves ? "  ▴" : "  ▾" : ""); texto(buf, cf.orden == i ? fn : fu, U.txt, cx[i], y, cw[i], 23, s, i == 2 ? 2 : 0); }
    }
    if (!nar) texto(buf, fu, 0x8a938e, vx(), vy() + vh() / 2 - 20, vw(), 20, busca_l.s[0] ? "No hay nada con ese nombre" : !strcmp(aqui, esp[7]) ? "La papelera está vacía" : "Esta carpeta está vacía", 1);
    if (dn && !strcmp(dd_dir, aqui)) { XSetForeground(dpy, gc, U.act2); XSetLineAttributes(dpy, gc, 3, LineSolid, CapButt, JoinMiter); XDrawRectangle(dpy, buf, gc, vx() + 1, vy() + 1, (unsigned)vw() - 3, (unsigned)vh() - 3); XSetLineAttributes(dpy, gc, 0, LineSolid, CapButt, JoinMiter); }
    if (liga) { int x = lx0 < lx1 ? lx0 : lx1, y = (ly0 < ly1 ? ly0 : ly1) - corr, w = abs(lx1 - lx0), h = abs(ly1 - ly0); if (y < vy()) { h -= vy() - y; y = vy(); } if (h > 0) { XSetForeground(dpy, gc, U.act2); XSetLineAttributes(dpy, gc, 1, LineOnOffDash, CapButt, JoinMiter); XDrawRectangle(dpy, buf, gc, x, y, (unsigned)w, (unsigned)h); XSetLineAttributes(dpy, gc, 0, LineSolid, CapButt, JoinMiter); } }
    rellena(buf, 0xeef2f0, W - BAR, vy(), BAR, vh()); int tt = alto_t(); if (tt > vh()) { int hh = vh() * vh() / tt; if (hh < 24) hh = 24; int yy = vy() + (int)((long long)(vh() - hh) * corr / (tt - vh())); degradado(buf, arr_barra ? U.act1 : hacia(U.act2, 0xffffff, .45), arr_barra ? U.act2 : hacia(U.act2, 0xffffff, .25), W - BAR + 2, yy + 1, BAR - 4, hh - 2); }
}

static void pinta_estado(void)
{
    int y = H - EST; degradado(buf, U.papel, hacia(U.papel, 0, .05), 0, y, W, EST); rellena(buf, U.gris, 0, y, W, 1); char s[400], a[40], b[40]; long long t = 0; int n = 0, c = 0;
    if (nob) { dice_obra(&ob[0], s, sizeof s); double p = ob[0].t > 0 ? (double)ob[0].h / (double)ob[0].t : 0; if (p > 1) p = 1; int bx = W - 250; texto(buf, fu, U.txt, 10, y, bx - 20, EST, s, 0); rellena(buf, U.gris, bx, y + 6, 160, 12); rellena(buf, 0xffffff, bx + 1, y + 7, 158, 10); if (ob[0].que < 4) { degradado(buf, U.act1, U.act2, bx + 1, y + 7, (int)(158 * p), 10); } texto(buf, fu, hacia(0xb8241e, 0, .1), W - 80, y, 70, EST, "Cancelar", 2); return; }
    for (int i = 0; i < nar; i++) if (ar[i].sel) { n++; if (ar[i].dir) c++; else t += ar[i].tam; }
    if (n == 1) { int i = primero(); snprintf(s, sizeof s, "%.250s   %s", ar[i].ver, ar[i].dir ? "Carpeta" : tam_s(ar[i].tam, a)); } else if (n) snprintf(s, sizeof s, c == n ? "%d carpetas elegidas" : "%d elegidos,  %s", n, tam_s(t, a)); else snprintf(s, sizeof s, nar == 1 ? "%d elemento" : "%d elementos", nar);
    struct statvfs v; int w = 0; if (!statvfs(aqui, &v) && v.f_blocks) { snprintf(b, sizeof b, "%s", tam_s((long long)v.f_bavail * (long long)v.f_frsize, a)); char l[80]; snprintf(l, sizeof l, "Libre: %s", b); w = texto(buf, fu, hacia(U.txt, U.papel, .25), W - 180, y, 170, EST, l, 2); } texto(buf, fu, U.txt, 10, y, W - w - 40, EST, s, 0);
}

static void pinta(void)
{
    pinta_vista(); pinta_lugares(); pinta_barra(); pinta_menus(); pinta_estado(); XCopyArea(dpy, buf, win, gc, 0, 0, (unsigned)W, (unsigned)H, 0, 0); repinta = 0;
}

static int una_mini(void)                               /* carga la miniatura que falte de lo que se ve; 1 = habia alguna */
{
    for (int i = 0; i < nar; i++) {
        Arch *a = &ar[i]; int x, y, w, h; if (a->mini || (!a->icapp && strcmp(a->ic, "imagen"))) continue;
        if (!escritorio) { donde(i, &x, &y, &w, &h); if (y + h < vy() || y > vy() + vh()) continue; if (cf.lista && !a->icapp) continue; }
        a->mini = 1; int lado = escritorio ? 48 : cf.lista ? 20 : cf.lado; if (a->icapp) a->p = pic_app(a->icapp, lado); else if (a->tam < 60000000 && !a->noleo) a->p = lee_pic(a->ruta, lado);
        repinta = 1; return 1;
    }
    return 0;
}
static void olvida_minis(void) { for (int i = 0; i < nar; i++) { free(ar[i].p.px); ar[i].p.px = NULL; ar[i].mini = 0; } }

/* ---------------------------------------------------------------- ordenes */
static void ordena(int o) { if (cf.orden == o) cf.alreves = !cf.alreves; else { cf.orden = o; cf.alreves = 0; } guarda_cf(); carga(); }
static void ayuda(int que)
{
    static const char *const A[] = { "Atajos de teclado", "Enter  abrir            Retroceso o Alt+Arriba  subir", "Alt+Izquierda y Alt+Derecha  atrás y adelante", "Ctrl+C, Ctrl+X, Ctrl+V  copiar, cortar, pegar", "Ctrl+A  elegir todo      F2  cambiar nombre", "Supr  a la papelera     Shift+Supr  borrar para siempre", "Ctrl+Shift+N  carpeta nueva      Ctrl+N  ventana nueva", "Ctrl+L  escribir la ruta     Ctrl+F  buscar aquí", "Ctrl+H  ver ocultos    Ctrl+I  propiedades    F5  recargar    F4  terminal", "Arrastrar mueve; con Ctrl copia" };
    static const char *const B[] = { "CFileM " VERSION, "El administrador de archivos de CarlOS", "Hecho desde cero en C, con Xlib y Xft", "Union de Paz y Linux", "Licencia GPL 2 o posterior" }; const char *b[] = { "Aceptar" }; static Pic p; if (!p.px) { p = (Pic){ malloc(48 * 48 * 4), 48, 48 }; for (int i = 0; i < 48 * 48; i++) { uint32_t c = (uint32_t)icono_px[i], q = c >> 24; p.px[i] = q << 24 | (c >> 16 & 255) * q / 255 << 16 | (c >> 8 & 255) * q / 255 << 8 | (c & 255) * q / 255; } }
    if (que) dialogo(win, "Acerca de CFileM", &p, B, 5, NULL, b, 1, 0); else dialogo(win, "Ayuda", NULL, A, 10, NULL, b, 1, 0);
}

static void haz(int m, int xr, int yr)
{
    int i = primero(); char d[PATH_MAX]; snprintf(d, sizeof d, "%s", escritorio ? dir_escritorio() : aqui);
    switch (m) {
    case M_ABRE: { int n; char **v = elegidos(&n); int uno_solo = 0; for (int k = 0; k < nar; k++) if (ar[k].sel && ar[k].dir) uno_solo++; if (n == 1) { suelta_v(v, n); abre_arch(&ar[i]); break; }
        if (n > 12) { avisa(win, "Abrir", "Son demasiados a la vez. Elige hasta 12.", NULL); suelta_v(v, n); break; }
        for (int q = 0; q < n; q++) for (int k = 0; k < nar; k++) if (!strcmp(ar[k].ruta, v[q])) { if (ar[k].dir) ventana(v[q]); else abre_arch(&ar[k]); break; }
        (void)uno_solo; suelta_v(v, n); break; }
    case M_CON: if (i >= 0) menu_con(&ar[i], xr, yr); break;
    case M_EXTRAE: if (i >= 0) extrae(&ar[i]); break;
    case M_FONDO: if (i >= 0) pon_fondo(ar[i].ruta); break;
    case M_CORTA: a_corte(1); break;
    case M_COPIA: a_corte(0); break;
    case M_PEGA: pide_pegar(d); break;
    case M_PEGAD: if (i >= 0) pide_pegar(ar[i].ruta); break;
    case M_NOMBRE: renombra(); break;
    case M_COMPRIME: comprime(); break;
    case M_ENLAZA: enlaza(); break;
    case M_TIRA: borra_sel(0); break;
    case M_BORRA: borra_sel(1); break;
    case M_PROP: propiedades(); break;
    case M_REST: restaura(); break;
    case M_CARP: crea(d, 1); break;
    case M_ARCH: crea(d, 0); break;
    case M_TERM: if (i >= 0 && ar[i].dir && cuantos() == 1) en_terminal(NULL, ar[i].ruta); else en_terminal(NULL, d); break;
    case M_TODO: elige_todo(1); break;
    case M_VACIA: vacia_papelera(); break;
    case M_RUTA: campo_l = 1; lin_pon(&ruta_l, aqui); repinta = 1; break;
    case M_VENT: ventana(aqui); break;
    case M_CIERRA: saliendo = 1; break;
    case M_ICONOS: case M_LISTA: cf.lista = m == M_LISTA; corr = 0; olvida_minis(); guarda_cf(); repinta = 1; break;
    case M_MAS: if (cf.lado < 96) cf.lado += cf.lado < 64 ? 16 : 32; olvida_minis(); guarda_cf(); corre_a(corr); repinta = 1; break;
    case M_MENOS: if (cf.lado > 32) cf.lado -= cf.lado > 64 ? 32 : 16; olvida_minis(); guarda_cf(); corre_a(corr); repinta = 1; break;
    case M_O0: case M_O1: case M_O2: case M_O3: if (cf.orden != m - M_O0) ordena(m - M_O0); break;
    case M_REVES: ordena(cf.orden); break;
    case M_OCULTOS: cf.ocultos = !cf.ocultos; guarda_cf(); carga(); corre_a(corr); break;
    case M_RELEE: lugares(); olvida_minis(); carga(); break;
    case M_ATRAS: hist_ve(-1); break;
    case M_ADEL: hist_ve(1); break;
    case M_ARRIBA: sube_dir(); break;
    case M_INICIO: ve_a(hogar, 1); break;
    case M_ESCRI: ve_a(dir_escritorio(), 1); break;
    case M_PAPEL: ve_a(esp[7], 1); break;
    case M_ATAJOS: ayuda(0); break;
    case M_ACERCA: ayuda(1); break;
    }
}

static int otro_menu(int x, int y, int flecha)
{
    if (flecha) return (men_on - 1 + flecha + 5) % 5 + 1;
    int wx, wy; Window w; XTranslateCoordinates(dpy, DefaultRootWindow(dpy), win, x, y, &wx, &wy, &w); if (wy < 0 || wy >= MEN) return 0;
    for (int i = 0; i < 5; i++) if (wx >= men_x[i] && wx < men_x[i + 1]) return i + 1 == men_on ? 0 : i + 1;
    return 0;
}
static void barra_menu(int c)
{
    int r, xr = 0, yr = 0; Window w; int n = cuantos(), pap = es_papelera(aqui);
#define SI(c_, s_) ((c_) ? (s_) : "\1" s_)
#define MK(c_, s_) ((c_) ? "● " s_ : "    " s_)
    do {
        men_on = c; pinta(); Op o[20]; int k = 0;
        if (c == 1) { o[k++] = (Op){ "Ventana nueva\tCtrl+N", M_VENT }; o[k++] = (Op){ SI(!pap, "Carpeta nueva...\tCtrl+Shift+N"), M_CARP }; o[k++] = (Op){ SI(!pap, "Archivo nuevo..."), M_ARCH }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ "Abrir terminal aquí\tF4", M_TERM }; if (pap) o[k++] = (Op){ "Vaciar la papelera...", M_VACIA }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ SI(n, "Propiedades\tCtrl+I"), M_PROP }; o[k++] = (Op){ "Cerrar\tCtrl+W", M_CIERRA }; }
        if (c == 2) { o[k++] = (Op){ SI(n, "Cortar\tCtrl+X"), M_CORTA }; o[k++] = (Op){ SI(n, "Copiar\tCtrl+C"), M_COPIA }; o[k++] = (Op){ SI(hay_que_pegar() && !pap, "Pegar\tCtrl+V"), M_PEGA }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ "Elegir todo\tCtrl+A", M_TODO }; o[k++] = (Op){ SI(n == 1, "Cambiar nombre...\tF2"), M_NOMBRE }; o[k++] = (Op){ SI(n, "Comprimir en .tar.gz"), M_COMPRIME }; o[k++] = (Op){ NULL, 0 }; o[k++] = pap ? (Op){ SI(n, "Restaurar"), M_REST } : (Op){ SI(n, "Mover a la papelera\tSupr"), M_TIRA }; o[k++] = (Op){ SI(n, "Borrar para siempre...\tShift+Supr"), M_BORRA }; }
        if (c == 3) { o[k++] = (Op){ MK(!cf.lista, "Iconos"), M_ICONOS }; o[k++] = (Op){ MK(cf.lista, "Lista"), M_LISTA }; o[k++] = (Op){ "    Iconos más grandes\tCtrl +", M_MAS }; o[k++] = (Op){ "    Iconos más chicos\tCtrl -", M_MENOS }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ MK(cf.orden == 0, "Por nombre"), M_O0 }; o[k++] = (Op){ MK(cf.orden == 1, "Por fecha"), M_O1 }; o[k++] = (Op){ MK(cf.orden == 2, "Por tamaño"), M_O2 }; o[k++] = (Op){ MK(cf.orden == 3, "Por tipo"), M_O3 }; o[k++] = (Op){ MK(cf.alreves, "Al revés"), M_REVES }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ MK(cf.ocultos, "Ver ocultos\tCtrl+H"), M_OCULTOS }; o[k++] = (Op){ "    Recargar\tF5", M_RELEE }; }
        if (c == 4) { o[k++] = (Op){ SI(phi > 0, "Atrás\tAlt+Izquierda"), M_ATRAS }; o[k++] = (Op){ SI(phi < nhi - 1, "Adelante\tAlt+Derecha"), M_ADEL }; o[k++] = (Op){ "Arriba\tAlt+Arriba", M_ARRIBA }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ "Inicio\tAlt+Inicio", M_INICIO }; o[k++] = (Op){ "Escritorio", M_ESCRI }; o[k++] = (Op){ "Papelera", M_PAPEL }; o[k++] = (Op){ NULL, 0 }; o[k++] = (Op){ "Escribir la ruta\tCtrl+L", M_RUTA }; }
        if (c == 5) { o[k++] = (Op){ "Atajos de teclado", M_ATAJOS }; o[k++] = (Op){ "Acerca de CFileM", M_ACERCA }; }
        XTranslateCoordinates(dpy, win, DefaultRootWindow(dpy), men_x[c - 1], MEN - 1, &xr, &yr, &w); menu_otro = otro_menu; r = menu_op(xr, yr, o, k); menu_otro = NULL; if (r < -100) c = -100 - r;
    } while (r < -100);
    men_on = 0; repinta = 1; haz(r, xr, yr);
}

/* ---------------------------------------------------------------- teclado y mouse */
static void elige_i(int i, unsigned est)                /* con Ctrl agrega o quita, con Shift desde el anterior hasta este */
{
    if (est & ShiftMask && ancla >= 0) { if (!(est & ControlMask)) elige_todo(0); for (int k = i < ancla ? i : ancla; k <= (i < ancla ? ancla : i); k++) ar[k].sel = 1; } else if (est & ControlMask) { ar[i].sel = !ar[i].sel; ancla = i; } else { elige_todo(0); ar[i].sel = 1; ancla = i; }
    cur_i = i; repinta = 1;
}

static char tecleo[80]; static long tecleo_t;
static void tecla(XKeyEvent *e)
{
    char b[64]; KeySym k = 0; int n = lee_tecla(xic, e, b, sizeof b, &k), c = !!(e->state & ControlMask), s = !!(e->state & ShiftMask), a = !!(e->state & Mod1Mask); KeySym K = k >= XK_a && k <= XK_z ? k - 32 : k;
    if (campo_l) {
        Linea *l = campo_l == 1 ? &ruta_l : &busca_l; repinta = 1;
        if (k == XK_Escape) { if (campo_l == 2 && l->s[0]) { lin_pon(l, ""); l->m = 0; carga(); } campo_l = 0; return; }
        if (k == XK_Return || k == XK_KP_Enter) { if (campo_l == 1) { char p[PATH_MAX]; if (l->s[0] == '~') snprintf(p, sizeof p, "%s%s", hogar, l->s + 1); else if (l->s[0] != '/') une(p, aqui, l->s); else snprintf(p, sizeof p, "%s", l->s); campo_l = 0; struct stat st; if (!stat(p, &st) && !S_ISDIR(st.st_mode)) padre_de(p); if (*p) ve_a(p, 1); } else { campo_l = 0; if (nar) { elige_i(0, 0); } } return; }
        if (!(c && (K == XK_L || K == XK_F))) { if (lin_tecla(l, k, b, n, e->state) && campo_l == 2) { corr = 0; carga(); } return; }
    }
    if (c && s && K == XK_N) { haz(M_CARP, 0, 0); return; }
    if (c) switch (K) { case XK_C: haz(M_COPIA, 0, 0); return; case XK_X: haz(M_CORTA, 0, 0); return; case XK_V: if (!es_papelera(aqui)) haz(M_PEGA, 0, 0); return; case XK_A: haz(M_TODO, 0, 0); return; case XK_N: haz(M_VENT, 0, 0); return; case XK_I: propiedades(); return; case XK_W: case XK_Q: saliendo = 1; return; case XK_H: haz(M_OCULTOS, 0, 0); return;
        case XK_L: haz(M_RUTA, 0, 0); return; case XK_F: campo_l = 2; repinta = 1; return; case XK_plus: case XK_equal: case XK_KP_Add: haz(M_MAS, 0, 0); return; case XK_minus: case XK_KP_Subtract: haz(M_MENOS, 0, 0); return; }
    if (a) { if (k == XK_Left) hist_ve(-1); if (k == XK_Right) hist_ve(1); if (k == XK_Up) sube_dir(); if (k == XK_Home) ve_a(hogar, 1); return; }
    int co = cols(), i = cur_i, pag = vh() / celh() * co;
    switch (k) {
    case XK_BackSpace: sube_dir(); return;
    case XK_F2: haz(M_NOMBRE, 0, 0); return;
    case XK_F4: haz(M_TERM, 0, 0); return;
    case XK_F5: haz(M_RELEE, 0, 0); return;
    case XK_F10: barra_menu(1); return;
    case XK_Delete: borra_sel(s); return;
    case XK_Escape: elige_todo(0); return;
    case XK_Return: case XK_KP_Enter: if (cuantos()) haz(M_ABRE, 0, 0); return;
    case XK_Menu: if ((i = primero()) >= 0) { int x, y, w, h; Window q; donde(i, &x, &y, &w, &h); XTranslateCoordinates(dpy, win, DefaultRootWindow(dpy), x + w / 2, y + h / 2, &x, &y, &q); menu_arch(i, x, y); } return;
    case XK_Left: i = i < 0 ? 0 : i - 1; break;
    case XK_Right: i = i < 0 ? 0 : i + 1; break;
    case XK_Up: i = i < 0 ? 0 : i - co; break;
    case XK_Down: i = i < 0 ? 0 : i + co < nar ? i + co : i / co < (nar - 1) / co ? nar - 1 : i; break;
    case XK_Home: i = 0; break;
    case XK_End: i = nar - 1; break;
    case XK_Page_Up: i = i < 0 ? 0 : i - pag; if (i < 0) i = 0; break;
    case XK_Page_Down: i = i < 0 ? 0 : i + pag; if (i >= nar) i = nar - 1; break;
    case XK_space: if (tecleo[0] && ms() - tecleo_t < 900) goto letras; if (i >= 0 && i < nar) { ar[i].sel = !ar[i].sel; repinta = 1; } return;
    default: letras:
        if (n < 1 || (unsigned char)b[0] < 32 || b[0] == 127) return;           /* escribir brinca al archivo que empieza asi */
        if (ms() - tecleo_t > 900) tecleo[0] = 0;
        tecleo_t = ms(); if (strlen(tecleo) + (size_t)n < sizeof tecleo) strcat(tecleo, b);
        char t[200], v[600]; llana(tecleo, t, sizeof t); for (int q = 0; q < nar; q++) { llana(ar[q].ver, v, sizeof v); if (!strncmp(v, t, strlen(t))) { elige_i(q, 0); a_la_vista(q); return; } }
        return;
    }
    if (nar && i >= 0 && i < nar) { elige_i(i, s ? ShiftMask : 0); a_la_vista(i); }
}

static int que_her(int x, int y)                        /* botones de arriba: 0..3, 5 = lista/iconos, 100.. = pedazos de la ruta, 50 = la ruta, 60 = buscar */
{
    if (y < MEN + 4 || y > MEN + HER - 5) return -1;
    for (int i = 0; i < 4; i++) if (x >= 6 + i * 32 && x < 36 + i * 32) return i;
    if (x >= W - 36) return 5;
    if (x >= busca_x()) return x < busca_x() + 154 ? 60 : -1;
    if (campo_l != 1) for (int i = 0; i < nmiga; i++) if (x >= miga[i].x && x < miga[i].x + miga[i].w) return 100 + i;
    return x >= 140 && x < busca_x() - 8 ? 50 : -1;
}
static int que_lugar(int x, int y) { if (x < 0 || x >= LAT || y < MEN + HER || y >= H - EST) return -1; for (int i = 0; i < nlu; i++) if (lu[i].tipo && y >= lu[i].y && y < lu[i].y + 27) return i; return -1; }

static void boton(XButtonEvent *e)
{
    static Time ult; static int ui = -2; int x = e->x, y = e->y, i;
    if (e->button == 8) { hist_ve(-1); return; }
    if (e->button == 9) { hist_ve(1); return; }
    if (y < MEN) { if (e->button == Button1) for (i = 0; i < 5; i++) if (x >= men_x[i] && x < men_x[i + 1]) { barra_menu(i + 1); return; } return; }
    if (y < MEN + HER) {
        if (e->button != Button1) return;
        i = que_her(x, y); int era = campo_l; if (i != 50 && i != 60) campo_l = 0; repinta = 1;
        if (i == 0) hist_ve(-1); else if (i == 1) hist_ve(1); else if (i == 2) sube_dir(); else if (i == 3) ve_a(hogar, 1); else if (i == 5) haz(cf.lista ? M_ICONOS : M_LISTA, 0, 0); else if (i == 50) { if (era != 1) haz(M_RUTA, 0, 0); } else if (i == 60) campo_l = 2;
        else if (i >= 100) { char p[PATH_MAX]; snprintf(p, sizeof p, "%.*s", miga[i - 100].n, aqui); ve_a(p, 1); }
        return;
    }
    if (campo_l) { campo_l = 0; repinta = 1; }
    if (y >= H - EST) { if (nob && x > W - 86 && e->button == Button1) cancela(0); return; }
    if (x < LAT) {
        if ((i = que_lugar(x, y)) < 0) return;
        if (e->button == Button2 && lu[i].tipo < 3) ventana(lu[i].ruta);
        if (e->button == Button1) { if (lu[i].tipo == 3) monta(i, 0); else if (lu[i].tipo == 2 && x > LAT - 28) monta(i, 1); else ve_a(lu[i].ruta, 1); }
        if (e->button == Button3) { Op o[3]; int n = 0; if (lu[i].tipo == 3) o[n++] = (Op){ "Abrir la memoria", 1 }; else { o[n++] = (Op){ "Abrir", 1 }; o[n++] = (Op){ "Abrir en otra ventana", 2 }; } if (lu[i].tipo == 2) o[n++] = (Op){ "Expulsar", 3 }; if (!strcmp(lu[i].ruta, esp[7])) o[n++] = (Op){ "Vaciar la papelera...", 4 }; int r = menu_op(e->x_root, e->y_root, o, n); if (r == 1) { if (lu[i].tipo == 3) monta(i, 0); else ve_a(lu[i].ruta, 1); } if (r == 2) ventana(lu[i].ruta); if (r == 3) monta(i, 1); if (r == 4) vacia_papelera(); }
        return;
    }
    if (e->button == Button4 || e->button == Button5) { if (e->state & ControlMask) haz(e->button == Button4 ? M_MAS : M_MENOS, 0, 0); else corre_a(corr + (e->button == Button4 ? -1 : 1) * (cf.lista ? 78 : 90)); return; }
    if (cf.lista && y < vy()) { int f, t, k; col_lista(&f, &t, &k); if (e->button == Button1) ordena(x >= k ? 3 : x >= t ? 2 : f > 0 && x >= f ? 1 : 0); return; }
    if (x >= W - BAR) { if (e->button == Button1 && alto_t() > vh()) { int hh = vh() * vh() / alto_t(); if (hh < 24) hh = 24; int yy = vy() + (int)((long long)(vh() - hh) * corr / (alto_t() - vh())); arr_barra = y >= yy && y < yy + hh ? y - yy + 1 : hh / 2 + 1; if (y < yy || y >= yy + hh) corre_a((int)((long long)(y - hh / 2 - vy()) * (alto_t() - vh()) / (vh() - hh))); repinta = 1; } return; }
    i = en(x, y);
    if (e->button == Button3) {
        if (i >= 0) { if (!ar[i].sel) elige_i(i, 0); pinta(); menu_arch(i, e->x_root, e->y_root); return; }
        elige_todo(0); pinta(); int pap = es_papelera(aqui); Op o[] = { { SI(!pap, "Carpeta nueva...\tCtrl+Shift+N"), M_CARP }, { SI(!pap, "Archivo nuevo..."), M_ARCH }, { NULL, 0 }, { SI(hay_que_pegar() && !pap, "Pegar\tCtrl+V"), M_PEGA }, { "Elegir todo\tCtrl+A", M_TODO }, { NULL, 0 }, { "Abrir terminal aquí\tF4", M_TERM }, { cf.ocultos ? "No ver los ocultos\tCtrl+H" : "Ver ocultos\tCtrl+H", M_OCULTOS }, { pap ? "Vaciar la papelera..." : NULL, M_VACIA } };
        haz(menu_op(e->x_root, e->y_root, o, pap ? 9 : 8), e->x_root, e->y_root); return;
    }
    if (e->button == Button2 && i >= 0 && ar[i].dir) { ventana(ar[i].ruta); return; }
    if (e->button != Button1) return;
    if (i < 0) { if (!(e->state & (ControlMask | ShiftMask))) elige_todo(0); liga = 1; lx0 = lx1 = x; ly0 = ly1 = y + corr; ui = -2; return; }
    if (e->time - ult < 400 && ui == i && !(e->state & (ControlMask | ShiftMask))) { ui = -2; aprieta = -1; elige_i(i, 0); haz(M_ABRE, 0, 0); return; }
    ult = e->time; ui = i; aprieta = i; ax = x; ay = y; aest = e->state; if (!ar[i].sel || e->state & (ControlMask | ShiftMask)) { elige_i(i, e->state); aest |= 1u << 30; }
}

static void mueve(XMotionEvent *e)
{
    while (XCheckTypedWindowEvent(dpy, win, MotionNotify, (XEvent *)e)) ;
    int x = e->x, y = e->y, i;
    if (arr_barra) { int hh = vh() * vh() / alto_t(); if (hh < 24) hh = 24; if (vh() > hh) corre_a((int)((long long)(y - arr_barra + 1 - vy()) * (alto_t() - vh()) / (vh() - hh))); return; }
    if (liga) {
        lx1 = x < vx() ? vx() : x > vx() + vw() ? vx() + vw() : x; if (y < vy()) corre_a(corr - 14); if (y > vy() + vh()) corre_a(corr + 14); ly1 = (y < vy() ? vy() : y > vy() + vh() ? vy() + vh() : y) + corr;
        int a = lx0 < lx1 ? lx0 : lx1, b = lx0 < lx1 ? lx1 : lx0, c = (ly0 < ly1 ? ly0 : ly1) - corr, d = (ly0 < ly1 ? ly1 : ly0) - corr; for (i = 0; i < nar; i++) { int px_, py, w, h; donde(i, &px_, &py, &w, &h); int t = px_ + w - 8 > a && px_ + 8 < b && py + h - 6 > c && py + 4 < d; if (t) ar[i].sel = 1; else if (!(e->state & (ControlMask | ShiftMask))) ar[i].sel = 0; } repinta = 1; return;
    }
    if (aprieta >= 0 && e->state & Button1Mask) { if (abs(x - ax) + abs(y - ay) > 8) { aprieta = -1; if (cuantos()) { int n; char **v = elegidos(&n); arrastra(v, n, NULL); suelta_v(v, n); } } return; }
    i = en(x, y); if (i != enc_i) { enc_i = i; repinta = 1; }
    i = que_lugar(x, y); if (i != enc_l) { enc_l = i; repinta = 1; }
    i = que_her(x, y); if (i != enc_h) { enc_h = i; repinta = 1; }
}

static void suelta(XButtonEvent *e)
{
    if (arr_barra) { arr_barra = 0; repinta = 1; }
    if (liga) { liga = 0; repinta = 1; }
    if (aprieta >= 0 && e->button == Button1) { if (!(aest & 1u << 30) && aprieta < nar) elige_i(aprieta, 0); aprieta = -1; }
}

static const char *blanco_v(int xr, int yr)             /* si sueltan algo ahi, a que carpeta va */
{
    int x, y, i; Window w; XTranslateCoordinates(dpy, DefaultRootWindow(dpy), win, xr, yr, &x, &y, &w);
    if ((i = que_lugar(x, y)) >= 0) { if (enc_l != i) { enc_l = i; repinta = 1; } return lu[i].tipo < 3 ? lu[i].ruta : NULL; }
    if (x < LAT || y < MEN + HER || y >= H - EST) return NULL;
    if ((i = en(x, y)) >= 0 && ar[i].dir && !(mio && ar[i].sel)) return ar[i].ruta;
    return mio ? NULL : aqui;
}

static void expone(XEvent *e) { if (e->xany.window == win && !escritorio && buf) XCopyArea(dpy, buf, win, gc, 0, 0, (unsigned)W, (unsigned)H, 0, 0); }
static void evento_e(XEvent *e);
static void evento(XEvent *e)
{
    if (XFilterEvent(e, None)) return;
    if (e->type == MappingNotify) { XRefreshKeyboardMapping(&e->xmapping); return; }
    if (e->type == SelectionRequest) { XSelectionRequestEvent *r = &e->xselectionrequest; sirve(r, r->selection == X[X_SEL] ? lleva_rutas : corte.s, r->selection != X[X_SEL] && corte.mover); return; }
    if (e->type == SelectionNotify) { if (e->xselection.selection == X[X_SEL]) llego_arrastre(&e->xselection); else if (e->xselection.selection == A_clip) llego_pegar(&e->xselection); return; }
    if (e->type == ClientMessage && recibe(&e->xclient)) return;
    if (escritorio) { evento_e(e); return; }
    if (e->type == SelectionClear && e->xselectionclear.selection == A_clip) { free(corte.s); corte.s = NULL; repinta = 1; return; }
    if (e->xany.window != win) return;
    switch (e->type) {
    case Expose: expone(e); break;
    case ConfigureNotify: { while (XCheckTypedWindowEvent(dpy, win, ConfigureNotify, e)) ; int w = e->xconfigure.width, h = e->xconfigure.height; if (w == W && h == H) break; W = w; H = h; cf.w = w; cf.h = h; XFreePixmap(dpy, buf); buf = XCreatePixmap(dpy, win, (unsigned)W, (unsigned)H, (unsigned)prof); corre_a(corr); repinta = 1; break; }
    case KeyPress: tecla(&e->xkey); break;
    case ButtonPress: boton(&e->xbutton); break;
    case ButtonRelease: suelta(&e->xbutton); break;
    case MotionNotify: mueve(&e->xmotion); break;
    case LeaveNotify: if (enc_i >= 0 || enc_l >= 0 || enc_h >= 0) { enc_i = enc_l = enc_h = -1; repinta = 1; } break;
    case FocusIn: if (xic) XSetICFocus(xic); break;
    case FocusOut: if (xic) XUnsetICFocus(xic); break;
    case ClientMessage: if (e->xclient.message_type == A_prot && (Atom)e->xclient.data.l[0] == A_del) saliendo = 1; break;
    }
}

/* espera a que pase algo: X, la carpeta, un trabajo... Devuelve cuando hay que revisar */
static void espera(int lim)
{
    struct pollfd p[12] = { { ConnectionNumber(dpy), POLLIN, 0 }, { inot, POLLIN, 0 }, { mont, POLLPRI | POLLERR, 0 } }; int n = 3; for (int i = 0; i < nob; i++) p[n++] = (struct pollfd){ ob[i].fd, POLLIN, 0 };
    if (releer && (lim < 0 || lim > 120)) lim = 120;
    XFlush(dpy); if (XPending(dpy)) return;
    poll(p, (nfds_t)n, lim); char b[4096]; int algo = 0; while (inot >= 0 && read(inot, b, sizeof b) > 0) algo = 1;
    if (algo && !releer) releer = ms() + 120;
    if (mont >= 0 && p[2].revents) { char c; lseek(mont, 0, SEEK_SET); while (read(mont, b, sizeof b) > 0) ; (void)c; if (!escritorio) { lugares(); repinta = 1; } }
    lee_obras();
}

static int corre_ventana(const char *d)
{
    lugares(); blanco_p = blanco_v; mientras = evento; cui_expose = expone; W = cf.w; H = cf.h; int sw = DisplayWidth(dpy, scr), sh = DisplayHeight(dpy, scr); if (W > sw) W = sw;
    if (H > sh - 60) H = sh - 60;
    XSetWindowAttributes sa = { .background_pixel = 0xffffff, .bit_gravity = NorthWestGravity, .event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask | StructureNotifyMask | FocusChangeMask };
    win = XCreateWindow(dpy, DefaultRootWindow(dpy), 0, 0, (unsigned)W, (unsigned)H, 0, prof, InputOutput, vis, CWBackPixel | CWBitGravity | CWEventMask, &sa); buf = XCreatePixmap(dpy, win, (unsigned)W, (unsigned)H, (unsigned)prof);
    XSizeHints *s = XAllocSizeHints(); s->flags = PMinSize; s->min_width = 420; s->min_height = 260; XSetWMNormalHints(dpy, win, s); XFree(s); XClassHint cl = { "cfilem", "CFileM" }; XSetClassHint(dpy, win, &cl); XSetWMProtocols(dpy, win, &A_del, 1);
    static unsigned long ic[2 + ICONO_W * ICONO_H]; ic[0] = ICONO_W; ic[1] = ICONO_H; memcpy(ic + 2, icono_px, sizeof icono_px); XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_ICON", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)ic, 2 + ICONO_W * ICONO_H);
    long pid = getpid(); XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1);
    acepta_xdnd(win); xic = xim ? XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, win, XNFocusWindow, win, NULL) : NULL; mont = open("/proc/self/mounts", O_RDONLY | O_CLOEXEC); inotify_add_watch(inot, "/dev", IN_CREATE | IN_DELETE);
    XMapWindow(dpy, win); snprintf(aqui, sizeof aqui, "%s", hogar); ve_a(d, 1); if (!nhi) ve_a(hogar, 1); if (!nhi) ve_a("/", 1);
    while (!saliendo) {
        while (!saliendo && XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); evento(&e); }
        if (saliendo) break;
        if (releer && ms() >= releer) { releer = 0; lugares(); carga(); corre_a(corr); }
        if (repinta) { pinta(); XFlush(dpy); }
        espera(una_mini() ? 0 : -1);
    }
    if (nob) { const char *l[] = { "Todavía hay un trabajo en marcha", "Si lo cancelas, lo que falte se queda como estaba." }, *b[] = { "Esperar a que acabe", "Cancelarlo" }; if (dialogo(win, "CFileM", NULL, l, 2, NULL, b, 2, 0) == 1) for (int i = 0; i < nob; i++) cancela(i); XUnmapWindow(dpy, win); XFlush(dpy); while (nob) espera(-1); }
    guarda_cf(); if (corte.s && XGetSelectionOwner(dpy, A_clip) == win) { XUnmapWindow(dpy, win); XFlush(dpy); long f = ms() + 600000; while (corte.s && ms() < f) { while (XPending(dpy)) { XEvent e; XNextEvent(dpy, &e); evento(&e); } struct pollfd p = { ConnectionNumber(dpy), POLLIN, 0 }; XFlush(dpy); poll(&p, 1, 5000); } }      /* lo copiado sigue vivo 10 minutos despues de cerrar */
    XCloseDisplay(dpy); return 0;
}
