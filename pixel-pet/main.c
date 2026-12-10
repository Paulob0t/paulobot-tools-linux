#define _POSIX_C_SOURCE 200809L
#include "bubble.h"
#include "pets.h"
#include "png_loader.h"
#include "wl_layer_backend.h"

#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PIXEL_SCALE 4
#define PET_SZ 120
// Ventana ancha/alta para que quepa la burbuja a 2x encima del salto.
#define WIN_W 260
#define WIN_H 200

typedef enum { STATE_WALK = 0, STATE_SIT, STATE_SLEEP, STATE_JUMP, STATE_STRETCH, STATE_LICK, STATE_GOTO } PetState;

#define JUMP_TICKS 8
#define JUMP_HEIGHT 30

static volatile sig_atomic_t running = 1;
static pthread_mutex_t ctx_lock = PTHREAD_MUTEX_INITIALIZER;
static char ctx_text[128] = "";
static MsgKind ctx_kind = MSG_APP;
static int ctx_seq = 0;
// 1 si la ventana enfocada esta en pantalla completa (juegos): el gato se esconde solo.
static volatile int auto_hidden = 0;

static void on_sig(int sig) {
    (void)sig;
    running = 0;
}

static void render_builtin_frame(const PetTheme *theme, const char *const sp[SPRITE_H], int flip_x, uint32_t *buf) {
    memset(buf, 0, (size_t)(WIN_W * WIN_H) * sizeof(uint32_t));
    int off_x = (WIN_W - SPRITE_W * PIXEL_SCALE) / 2;
    int off_y = WIN_H - SPRITE_H * PIXEL_SCALE;
    for (int y = 0; y < SPRITE_H; y++) {
        const char *row = sp[y];
        for (int x = 0; x < SPRITE_W; x++) {
            int sx = flip_x ? (SPRITE_W - 1 - x) : x;
            uint32_t col = theme_pixel(theme, row[sx], sx, y);
            for (int dy = 0; dy < PIXEL_SCALE; dy++) {
                int base = (off_y + y * PIXEL_SCALE + dy) * WIN_W + off_x + x * PIXEL_SCALE;
                for (int dx = 0; dx < PIXEL_SCALE; dx++) {
                    buf[base + dx] = col;
                }
            }
        }
    }
}

static void blit_pet_center(const uint32_t *src80, uint32_t *dst140, int lift) {
    memset(dst140, 0, (size_t)(WIN_W * WIN_H) * sizeof(uint32_t));
    int off_x = (WIN_W - PET_SZ) / 2;
    // lift: pixeles hacia arriba (salto); el espacio libre sobre la mascota es WIN_H - PET_SZ.
    int off_y = WIN_H - PET_SZ - lift;
    for (int y = 0; y < PET_SZ; y++) {
        memcpy(dst140 + (off_y + y) * WIN_W + off_x,
               src80 + y * PET_SZ,
               (size_t)PET_SZ * sizeof(uint32_t));
    }
}

static int read_hook_bubble(char *out, size_t cap) {
    const char *home = getenv("HOME");
    if (!home) return 0;
    char path[512];
    snprintf(path, sizeof(path), "%s/.cache/pixel-pet/bubble", home);
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (time(NULL) - st.st_mtime > 15) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = 0;
    if (fgets(out, (int)cap, f)) {
        out[strcspn(out, "\r\n")] = '\0';
        if (out[0] != '\0') ok = 1;
    }
    fclose(f);
    return ok;
}

static int read_bot_task(char *out, size_t cap) {
    FILE *f = popen("agente-bot programar --lista 2>/dev/null", "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, "activa]")) continue;
        char proj[32] = "TAREA";
        const char *rb = strstr(line, "] ");
        if (rb) {
            rb += 2;
            size_t pi = 0;
            while (*rb && *rb != ' ' && *rb != '\xc2' && pi + 1 < sizeof(proj)) {
                proj[pi++] = *rb++;
            }
            proj[pi] = '\0';
        }
        const char *pr = strstr(line, "próxima ");
        if (pr) {
            const char *p = pr + strlen("próxima ");
            while (*p && *p != ' ') p++;
            if (*p == ' ') p++;
            while (*p && *p != ' ') p++;
            if (*p == ' ') p++;
            char hhmm[8] = "";
            snprintf(hhmm, sizeof(hhmm), "%.5s", p);
            snprintf(out, cap, "%s %s", proj, hhmm);
        } else {
            snprintf(out, cap, "%s ACTIVA", proj);
        }
        found = 1;
        break;
    }
    pclose(f);
    return found;
}

static void extract_json_str(const char *obj, const char *key, char *out, size_t cap) {
    out[0] = '\0';
    const char *p = strstr(obj, key);
    if (!p) return;
    p += strlen(key);
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
}

// Busca claude o agy entre los descendientes de pid (la terminal enfocada).
static const char *term_agent(int root) {
    if (root <= 1) return NULL;
    static int pids[4096], ppids[4096];
    static char comms[4096][16];
    int n = 0;
    DIR *d = opendir("/proc");
    if (!d) return NULL;
    struct dirent *e;
    while ((e = readdir(d)) && n < 4096) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[64], line[256];
        snprintf(path, sizeof(path), "/proc/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        if (fgets(line, sizeof(line), f)) {
            char *lp = strchr(line, '('), *rp = strrchr(line, ')');
            if (lp && rp && rp > lp) {
                int len = (int)(rp - lp - 1);
                if (len > 15) len = 15;
                memcpy(comms[n], lp + 1, (size_t)len);
                comms[n][len] = '\0';
                char st;
                int pp;
                if (sscanf(rp + 2, "%c %d", &st, &pp) == 2) {
                    pids[n] = atoi(e->d_name);
                    ppids[n] = pp;
                    n++;
                }
            }
        }
        fclose(f);
    }
    closedir(d);
    const char *found = NULL;
    for (int i = 0; i < n && !found; i++) {
        int is_claude = strcmp(comms[i], "claude") == 0;
        int is_agy = strcmp(comms[i], "agy") == 0;
        if (!is_claude && !is_agy) continue;
        // subir por los padres hasta root (max 32 saltos)
        int p = ppids[i];
        for (int hop = 0; hop < 32 && p > 1; hop++) {
            if (p == root) { found = is_agy ? "AGY" : "CLAUDE"; break; }
            int k = 0;
            while (k < n && pids[k] != p) k++;
            if (k == n) break;
            p = ppids[k];
        }
    }
    return found;
}

static int focused_pid(const char *client_json) {
    const char *p = strstr(client_json, "\"id\":");
    if (!p) return -1;
    int id = atoi(p + 5);
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "mmsg get client %d 2>/dev/null", id);
    FILE *f = popen(cmd, "r");
    if (!f) return -1;
    char buf[2048];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    pclose(f);
    buf[n] = '\0';
    const char *pp = strstr(buf, "\"pid\":");
    return pp ? atoi(pp + 6) : -1;
}

static void read_active_app(char *out, size_t cap) {
    out[0] = '\0';
    FILE *f = popen("mmsg get all-monitors 2>/dev/null", "r");
    if (!f) return;
    char buf[16384];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    pclose(f);
    buf[n] = '\0';
    if (n == 0) return;

    const char *mon = strstr(buf, "\"active\":true");
    if (!mon) mon = buf;
    const char *ac = strstr(mon, "\"active_client\"");
    if (!ac) return;

    char raw_id[64] = "", raw_title[128] = "";
    extract_json_str(ac, "\"appid\":\"", raw_id, sizeof(raw_id));
    extract_json_str(ac, "\"title\":\"", raw_title, sizeof(raw_title));

    for (size_t i = 0; raw_id[i]; i++) raw_id[i] = (char)tolower((unsigned char)raw_id[i]);
    if (!raw_id[0]) return;

    const char *prefix = raw_id;
    char clean[64] = "";
    snprintf(clean, sizeof(clean), "%s", raw_title);

    if (strstr(raw_id, "foot") || strstr(raw_id, "kitty") || strstr(raw_id, "alacritty")) {
        prefix = "TERM";
        // Claude Code pone en el titulo un spinner/estrella (simbolo no ASCII, ej. ◑ ✳ ⠂)
        // seguido de espacio y la tarea.
        unsigned char c0 = (unsigned char)clean[0];
        char low[128];
        size_t li = 0;
        for (; clean[li] && li + 1 < sizeof(low); li++) low[li] = (char)tolower((unsigned char)clean[li]);
        low[li] = '\0';
        const char *agent = term_agent(focused_pid(ac));
        if (agent) {
            prefix = agent;
        } else if (strstr(low, "agy") || strstr(low, "antigravity") || strstr(low, "gemini")) {
            prefix = "AGY";
        } else if (strstr(low, "claude") || (c0 >= 0xE2 && c0 <= 0xEF)) {
            prefix = "CLAUDE";
        }
        if (c0 >= 0xC0) {
            // quitar el simbolo inicial y el espacio
            char *sp = strchr(clean, ' ');
            if (sp) memmove(clean, sp + 1, strlen(sp + 1) + 1);
        } else if (strcmp(prefix, "TERM") == 0) {
            char *col = strchr(clean, ':');
            if (col && col[1]) memmove(clean, col + 1, strlen(col + 1) + 1);
        }
    } else if (strstr(raw_id, "brave") || strstr(raw_id, "firefox") || strstr(raw_id, "chrom")) {
        prefix = "WEB";
        char *dash = strstr(clean, " - Brave");
        if (dash) *dash = '\0';
    } else if (strstr(raw_id, "obsidian")) {
        prefix = "OBS";
        char *dash = strstr(clean, " - ");
        if (dash) *dash = '\0';
    } else if (strstr(raw_id, "code") || strstr(raw_id, "agy") || strstr(raw_id, "cursor")) {
        prefix = "DEV";
        char *dash = strstr(clean, " - ");
        if (dash) *dash = '\0';
    } else if (strstr(raw_id, "steam")) {
        prefix = "STEAM";
    }

    char *t = clean;
    while (*t == ' ') t++;
    if (t[0]) {
        snprintf(out, cap, "%s: %s", prefix, t);
    } else {
        snprintf(out, cap, "%s", prefix);
    }
}

// Notificacion mas nueva de mako. Devuelve 1 solo si su id es nuevo.
static int read_notif(char *out, size_t cap, int *last_id, int quiet) {
    FILE *f = popen("makoctl list 2>/dev/null", "r");
    if (!f) return 0;
    char line[256];
    int best = -1;
    char best_sum[160] = "";
    while (fgets(line, sizeof(line), f)) {
        int id;
        char sum[160];
        if (sscanf(line, "Notification %d: %159[^\n]", &id, sum) == 2 && id > best) {
            best = id;
            snprintf(best_sum, sizeof(best_sum), "%s", sum);
        }
    }
    pclose(f);
    if (best <= *last_id) return 0;
    *last_id = best;
    if (quiet) return 0;
    snprintf(out, cap, "%s", best_sum);
    return 1;
}

// Cancion actual si se esta reproduciendo. Devuelve 1 solo cuando cambia.
static int read_music(char *out, size_t cap, char *last, size_t last_cap) {
    FILE *f = popen("playerctl status 2>/dev/null && playerctl metadata --format '{{artist}} - {{title}}' 2>/dev/null", "r");
    if (!f) return 0;
    char st[32] = "", track[160] = "";
    if (fgets(st, sizeof(st), f) && !fgets(track, sizeof(track), f)) track[0] = '\0';
    pclose(f);
    st[strcspn(st, "\r\n")] = '\0';
    track[strcspn(track, "\r\n")] = '\0';
    if (strcmp(st, "Playing") != 0 || !track[0]) return 0;
    if (strcmp(track, last) == 0) return 0;
    snprintf(last, last_cap, "%s", track);
    const char *t = track;
    if (strncmp(t, " - ", 3) == 0) t += 3;  // sin artista
    snprintf(out, cap, "%s", t);
    return 1;
}

static int looks_like_warning(const char *s) {
    if (s[0] == '!') return 1;
    char low[128];
    size_t i = 0;
    for (; s[i] && i + 1 < sizeof(low); i++) low[i] = (char)tolower((unsigned char)s[i]);
    low[i] = '\0';
    return strstr(low, "error") || strstr(low, "fail") || strstr(low, "fall");
}

static void *context_thread(void *arg) {
    (void)arg;
    char last_msg[128] = "";
    char last_track[160] = "";
    int last_notif = -1;
    int cycle = 0;
    // Primera pasada callada: no anunciar notificaciones viejas al arrancar.
    { char tmp[8]; read_notif(tmp, sizeof(tmp), &last_notif, 1); }
    while (running) {
        char msg[128] = "";
        MsgKind kind = MSG_APP;
        if (read_hook_bubble(msg, sizeof(msg))) {
            kind = looks_like_warning(msg) ? MSG_WARN : MSG_HOOK;
            if (msg[0] == '!') memmove(msg, msg + 1, strlen(msg));
        } else if (read_notif(msg, sizeof(msg), &last_notif, 0)) {
            kind = MSG_NOTIF;
        } else if (read_music(msg, sizeof(msg), last_track, sizeof(last_track))) {
            kind = MSG_MUSIC;
        } else if (cycle % 4 == 0 && read_bot_task(msg, sizeof(msg))) {
            // cada 4 ciclos recuerda la tarea programada
            kind = MSG_TASK;
        } else {
            read_active_app(msg, sizeof(msg));
        }
        cycle++;

        FILE *fc = popen("mmsg get focusing-client 2>/dev/null", "r");
        if (fc) {
            char fb[4096];
            size_t fn = fread(fb, 1, sizeof(fb) - 1, fc);
            pclose(fc);
            fb[fn] = '\0';
            auto_hidden = strstr(fb, "\"is_fullscreen\":true") != NULL;
        }

        pthread_mutex_lock(&ctx_lock);
        if (msg[0]) ctx_kind = kind;
        if (msg[0] && strcmp(msg, last_msg) != 0) {
            snprintf(ctx_text, sizeof(ctx_text), "%s", msg);
            snprintf(last_msg, sizeof(last_msg), "%s", msg);
            ctx_seq++;
        } else if (msg[0]) {
            snprintf(ctx_text, sizeof(ctx_text), "%s", msg);
        }
        pthread_mutex_unlock(&ctx_lock);
        sleep(2);
    }
    return NULL;
}

static const PetTheme *find_pet(const char *name) {
    if (!name) return &PET_THEMES[0];
    for (int i = 0; i < PET_COUNT; i++) {
        if (strcmp(name, PET_THEMES[i].name) == 0) return &PET_THEMES[i];
    }
    return NULL;
}

static void list_all_pets(void) {
    for (int i = 0; i < PET_COUNT; i++) puts(PET_THEMES[i].name);
    const char *home = getenv("HOME");
    if (!home) return;
    char dir[512];
    snprintf(dir, sizeof(dir), "%s/.config/pixel-pet/pets", home);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' || find_pet(ent->d_name)) continue;
        puts(ent->d_name);
    }
    closedir(d);
}

static void read_configured_pet(char *out, size_t cap) {
    const char *home = getenv("HOME");
    snprintf(out, cap, "%s", PET_THEMES[0].name);
    if (!home) return;
    char path[512];
    snprintf(path, sizeof(path), "%s/.config/pixel-pet/pet", home);
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)cap, f)) {
        out[strcspn(out, "\r\n ")] = '\0';
        if (out[0] == '\0') snprintf(out, cap, "%s", PET_THEMES[0].name);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    const char *pet_arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--list") == 0) {
            list_all_pets();
            return 0;
        } else if (strcmp(argv[i], "--pet") == 0 && i + 1 < argc) {
            pet_arg = argv[++i];
        } else if (strncmp(argv[i], "--pet=", 6) == 0) {
            pet_arg = argv[i] + 6;
        }
    }

    char cfg_pet[64];
    if (!pet_arg) {
        read_configured_pet(cfg_pet, sizeof(cfg_pet));
        pet_arg = cfg_pet;
    }

    PngPet png_pet;
    int use_png = load_png_pet(pet_arg, PET_SZ, PET_SZ, &png_pet);
    const PetTheme *theme = use_png ? NULL : find_pet(pet_arg);

    if (!use_png && !theme) {
        fprintf(stderr, "mascota desconocida: %s\n", pet_arg);
        return 1;
    }

    if (wl_pet_init(WIN_W, WIN_H) != 0) {
        fprintf(stderr, "no se pudo iniciar wayland layer-shell\n");
        free_png_pet(&png_pet);
        return 1;
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    srand((unsigned)time(NULL));

    pthread_t th;
    pthread_create(&th, NULL, context_thread, NULL);
    pthread_detach(th);

    int min_x = 0, max_x = 1920;
    wl_pet_world_bounds(&min_x, &max_x);
    // La ventana es mas ancha que el gato: dejar que el margen transparente
    // salga de pantalla para que el gato llegue a las orillas.
    int side = (WIN_W - PET_SZ) / 2;
    int x_lo = min_x - side;
    int limit_r = max_x - WIN_W + side;
    if (limit_r <= x_lo) limit_r = x_lo + 100;

    int x = x_lo + (limit_r - x_lo) / 3;
    int vx = 2;
    int flip_x = 0;
    PetState state = STATE_WALK;
    int ticks_in_state = 0;
    int next_change = 60 + (rand() % 80);
    int frame_idx = 0;

    int last_seq = -1;
    int bubble_ticks = 0;
    int bubble_age = 0;
    MsgKind cur_kind = MSG_APP;
    char cur_bubble[128] = "";

    // Color de acento para los iconos: el tono mas comun del gato,
    // oscurecido si es muy claro para que se vea sobre la burbuja.
    uint32_t accent = 0x5B6B8C;
    if (use_png) {
        static uint32_t seen[64], cnt[64];
        int ns = 0;
        const uint32_t *w0 = png_pet.walk[0];
        for (int i = 0; i < PET_SZ * PET_SZ; i++) {
            uint32_t px = w0[i];
            if ((px >> 24) != 0xFF) continue;
            uint32_t rgb = px & 0xFFFFFF;
            int r = (int)(rgb >> 16), g = (int)((rgb >> 8) & 0xFF), b = (int)(rgb & 0xFF);
            if (r + g + b < 120) continue;  // contorno
            int k = 0;
            while (k < ns && seen[k] != rgb) k++;
            if (k == ns) { if (ns == 64) continue; seen[ns] = rgb; cnt[ns++] = 0; }
            cnt[k]++;
        }
        int best = -1;
        for (int k = 0; k < ns; k++) if (best < 0 || cnt[k] > cnt[best]) best = k;
        if (best >= 0) {
            uint32_t c = seen[best];
            int r = (int)(c >> 16), g = (int)((c >> 8) & 0xFF), b = (int)(c & 0xFF);
            if ((r * 3 + g * 6 + b) / 10 > 160) { r = r * 45 / 100; g = g * 45 / 100; b = b * 55 / 100; }
            accent = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    } else if (theme) {
        accent = theme->c_2 & 0xFFFFFF;
    }

    uint32_t pet_buf[PET_SZ * PET_SZ];
    uint32_t win_buf[WIN_W * WIN_H];
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 125000000L };

    static const char *pet_msgs[] = { "prrr~", "miau!", "más mimos", "prrrrrr", "¿y mis croquetas?" };

    int target_x = 0;
    int goto_quiet = 0;   // corrida de "seguir mouse": sin burbujas
    int follow = 0, hidden = 0;
    int last_status = -1;
    char status_path[512];
    snprintf(status_path, sizeof(status_path), "%s/.cache/pixel-pet/status", getenv("HOME") ? getenv("HOME") : "/tmp");
    char cmd_path[512];
    snprintf(cmd_path, sizeof(cmd_path), "%s/.cache/pixel-pet/cmd", getenv("HOME") ? getenv("HOME") : "/tmp");

    while (running) {
        // Ordenes externas (pixel-pet-ctl): una linea en ~/.cache/pixel-pet/cmd
        FILE *cf = fopen(cmd_path, "r");
        if (cf) {
            char cl[160] = "";
            if (!fgets(cl, sizeof(cl), cf)) cl[0] = '\0';
            fclose(cf);
            unlink(cmd_path);
            cl[strcspn(cl, "\r\n")] = '\0';
            int gx;
            const char *say = NULL;
            if (sscanf(cl, "goto %d", &gx) == 1) {
                target_x = gx - WIN_W / 2;
                if (target_x < x_lo) target_x = x_lo;
                if (target_x > limit_r) target_x = limit_r;
                state = STATE_GOTO;
                ticks_in_state = 0;
                next_change = 1 << 30;
                say = "¡voy!";
                goto_quiet = 0;
            } else if (strcmp(cl, "hide") == 0) hidden = 1;
            else if (strcmp(cl, "show") == 0) hidden = 0;
            else if (strcmp(cl, "togglehide") == 0) hidden = !hidden;
            else if (strcmp(cl, "follow") == 0) follow = 1;
            else if (strcmp(cl, "unfollow") == 0) follow = 0;
            else if (strcmp(cl, "togglefollow") == 0) {
                follow = !follow;
                say = follow ? "¡te sigo!" : "ok, me quedo";
            } else if (strcmp(cl, "sit") == 0) { state = STATE_SIT; ticks_in_state = 0; next_change = 80; }
            else if (strcmp(cl, "sleep") == 0) { state = STATE_SLEEP; ticks_in_state = 0; next_change = 240; }
            else if (strcmp(cl, "walk") == 0) { state = STATE_WALK; ticks_in_state = 0; next_change = 80; }
            else if (use_png && strcmp(cl, "jump") == 0) { state = STATE_JUMP; ticks_in_state = 0; next_change = JUMP_TICKS; }
            else if (use_png && strcmp(cl, "stretch") == 0) { state = STATE_STRETCH; ticks_in_state = 0; next_change = 24; }
            else if (use_png && strcmp(cl, "lick") == 0) { state = STATE_LICK; ticks_in_state = 0; next_change = 40; }
            else if (strncmp(cl, "say ", 4) == 0) say = cl + 4;
            if (say) {
                snprintf(cur_bubble, sizeof(cur_bubble), "%s", say);
                cur_kind = (say == cl + 4) ? MSG_HOOK : MSG_PET;
                bubble_ticks = (say == cl + 4) ? 48 : 16;
                bubble_age = 0;
            }
        }

        int eff_hidden = hidden || auto_hidden;
        int st_now = hidden | (auto_hidden << 1) | (follow << 2);
        if (st_now != last_status) {
            last_status = st_now;
            FILE *sf = fopen(status_path, "w");
            if (sf) {
                fprintf(sf, "%s%s%s\n", hidden ? "oculto" : "visible",
                        auto_hidden ? " (pantalla completa)" : "", follow ? ", siguiendo mouse" : "");
                fclose(sf);
            }
        }

        // Seguir el mouse: cada ~0.5 s mira el cursor y corre si esta lejos.
        if (follow && !eff_hidden && frame_idx % 4 == 0) {
            FILE *cp = popen("mmsg get cursorpos 2>/dev/null", "r");
            if (cp) {
                char cb[256] = "";
                size_t cn = fread(cb, 1, sizeof(cb) - 1, cp);
                pclose(cp);
                cb[cn] = '\0';
                const char *xp = strstr(cb, "\"x\":");
                if (xp) {
                    int tx = atoi(xp + 4) - WIN_W / 2;
                    if (tx < x_lo) tx = x_lo;
                    if (tx > limit_r) tx = limit_r;
                    if (state == STATE_GOTO) {
                        target_x = tx;
                    } else if (tx - x > 60 || x - tx > 60) {
                        target_x = tx;
                        state = STATE_GOTO;
                        ticks_in_state = 0;
                        next_change = 1 << 30;
                        goto_quiet = 1;
                    }
                }
            }
        }

        if (wl_pet_take_click()) {
            // Caricia: se sienta, ronronea y suelta un corazon.
            state = STATE_SIT;
            ticks_in_state = 0;
            next_change = 30;
            snprintf(cur_bubble, sizeof(cur_bubble), "%s", pet_msgs[rand() % 5]);
            cur_kind = MSG_PET;
            bubble_ticks = 24;
            bubble_age = 0;
        }
        ticks_in_state++;
        if (ticks_in_state >= next_change) {
            ticks_in_state = 0;
            int r = rand() % 10;
            if (r < 5 && use_png && rand() % 4 == 0) {
                // Variedad: a veces estirarse, lamerse o saltar en lugar de caminar.
                int e = rand() % 3;
                if (e == 0) { state = STATE_STRETCH; next_change = 24; }
                else if (e == 1) { state = STATE_LICK; next_change = 24 + (rand() % 24); }
                else { state = STATE_JUMP; next_change = JUMP_TICKS; }
            } else if (r < 5) {
                state = STATE_WALK;
                next_change = 50 + (rand() % 90);
                if (rand() % 2 == 0) { vx = 2; flip_x = 0; }
                else { vx = -2; flip_x = 1; }
            } else if (r < 8) {
                state = STATE_SIT;
                next_change = 30 + (rand() % 50);
            } else {
                state = STATE_SLEEP;
                next_change = 45 + (rand() % 60);
            }
        }

        if (state == STATE_GOTO) {
            int dx = target_x - x;
            if (dx > -6 && dx < 6) {
                x = target_x;
                state = STATE_SIT;
                ticks_in_state = 0;
                next_change = 60;
                if (!goto_quiet) {
                    snprintf(cur_bubble, sizeof(cur_bubble), "¡aquí estoy!");
                    cur_kind = MSG_PET;
                    bubble_ticks = 24;
                    bubble_age = 0;
                }
            } else {
                // corre: 3x la velocidad normal
                x += dx > 0 ? 6 : -6;
                flip_x = dx < 0;
                vx = dx > 0 ? 2 : -2;
            }
        } else if (state == STATE_WALK || state == STATE_JUMP) {
            x += (state == STATE_JUMP) ? vx * 2 : vx;
            if (x <= x_lo) { x = x_lo; vx = 2; flip_x = 0; }
            else if (x >= limit_r) { x = limit_r; vx = -2; flip_x = 1; }
        }

        if (use_png) {
            const uint32_t *src = png_pet.walk[(frame_idx / 2) % png_pet.walk_n];
            if (state == STATE_SIT && png_pet.sit_n > 0) {
                src = png_pet.sit[(frame_idx / 6) % png_pet.sit_n];
            } else if (state == STATE_SLEEP && png_pet.sleep_n > 0) {
                src = png_pet.sleep[(frame_idx / 6) % png_pet.sleep_n];
            } else if (state == STATE_STRETCH && png_pet.stretch_n > 0) {
                // Una sola pasada: 6 ticks por frame, se queda en el ultimo.
                int i = ticks_in_state / 6;
                src = png_pet.stretch[i < png_pet.stretch_n ? i : png_pet.stretch_n - 1];
            } else if (state == STATE_LICK && png_pet.lick_n > 0) {
                src = png_pet.lick[(frame_idx / 3) % png_pet.lick_n];
            } else if (state == STATE_JUMP) {
                src = png_pet.jump_n > 0 ? png_pet.jump[(ticks_in_state * png_pet.jump_n) / JUMP_TICKS % png_pet.jump_n]
                                         : png_pet.walk[png_pet.walk_n > 1 ? 1 : 0];
            }
            int lift = 0;
            if (state == STATE_JUMP) {
                int t = ticks_in_state;
                lift = 4 * JUMP_HEIGHT * t * (JUMP_TICKS - t) / (JUMP_TICKS * JUMP_TICKS);
            }
            // Dormido no se voltea: las Zzz saldrian al reves.
            if (flip_x && state != STATE_SLEEP) flip_buf_x(src, pet_buf, PET_SZ, PET_SZ);
            else memcpy(pet_buf, src, sizeof(pet_buf));
            blit_pet_center(pet_buf, win_buf, lift);
        } else {
            const char *const *sp = WALK_FRAMES[(frame_idx / 2) % 2];
            if (state == STATE_SIT) sp = SIT_FRAMES[(frame_idx / 6) % 2];
            else if (state == STATE_SLEEP) sp = SLEEP_FRAMES[(frame_idx / 6) % 2];
            render_builtin_frame(theme, sp, flip_x, win_buf);
        }

        pthread_mutex_lock(&ctx_lock);
        int busy_pet = (cur_kind == MSG_PET && bubble_ticks > 0);
        if (ctx_seq != last_seq && !busy_pet) {
            last_seq = ctx_seq;
            snprintf(cur_bubble, sizeof(cur_bubble), "%s", ctx_text);
            cur_kind = ctx_kind;
            bubble_ticks = 48; // ~6 segundos al cambiar
            bubble_age = 0;
        } else if (frame_idx % 200 == 0 && ctx_text[0] && bubble_ticks == 0) {
            snprintf(cur_bubble, sizeof(cur_bubble), "%s", ctx_text);
            cur_kind = ctx_kind;
            bubble_ticks = 36; // recordatorio cada ~25s
            bubble_age = 0;
        }
        pthread_mutex_unlock(&ctx_lock);

        // Altura del gato en este tick (salto) para que burbuja y hitbox lo sigan.
        int cur_lift = 0;
        if (state == STATE_JUMP) {
            int t = ticks_in_state;
            cur_lift = 4 * JUMP_HEIGHT * t * (JUMP_TICKS - t) / (JUMP_TICKS * JUMP_TICKS);
        }
        int pet_top = WIN_H - PET_SZ - cur_lift;

        if (bubble_ticks > 0) {
            // Punta de la colita: sobre la cabeza (lado hacia donde mira).
            int head_dx = (state == STATE_SLEEP) ? 0 : (flip_x ? -21 : 21);
            int head_y = pet_top + (state == STATE_SLEEP ? 57 : 21);
            draw_bubble(win_buf, WIN_W, WIN_H, cur_bubble, cur_kind, accent,
                        WIN_W / 2 + head_dx, head_y, min_x - x, max_x - x,
                        bubble_age, bubble_ticks);
            bubble_ticks--;
            bubble_age++;
        }

        if (eff_hidden) {
            // Escondido: cuadro vacio y sin zona de click (no estorba al jugar).
            memset(win_buf, 0, sizeof(win_buf));
            wl_pet_set_hitbox(0, 0, 0, 0);
        } else {
            wl_pet_set_hitbox((WIN_W - PET_SZ) / 2 + 12, pet_top + 24, PET_SZ - 24, PET_SZ - 24);
        }

        int exit_code = 0;
        frame_idx++;
        if (wl_pet_step(win_buf, x, 0) != 0) {
            exit_code = 1;
            break;
        }
        nanosleep(&ts, NULL);
    }

    free_png_pet(&png_pet);
    wl_pet_close();
    return running ? 1 : 0;
}
