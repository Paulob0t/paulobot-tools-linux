#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define COL_ACTIVE "#89b4fa"
#define COL_USED   "#cdd6f4"
#define COL_URGENT "#f38ba8"
#define COL_EMPTY1 "#585b70"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char last_out[4096] = "";

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static int parse_int_field(const char *obj, const char *key, int defval) {
    const char *p = strstr(obj, key);
    if (!p) return defval;
    p = strchr(p, ':');
    if (!p) return defval;
    return atoi(skip_ws(p + 1));
}

static int parse_bool_field(const char *obj, const char *key) {
    const char *p = strstr(obj, key);
    if (!p) return 0;
    p = strchr(p, ':');
    if (!p) return 0;
    p = skip_ws(p + 1);
    return strncmp(p, "true", 4) == 0;
}

static void parse_str_field(const char *obj, const char *key, char *out, size_t cap) {
    out[0] = '\0';
    const char *p = strstr(obj, key);
    if (!p) return;
    p = strchr(p, ':');
    if (!p) return;
    p = strchr(p, '"');
    if (!p) return;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) {
        out[i++] = *p++;
    }
    out[i] = '\0';
}

static void render(void) {
    FILE *f = popen("mmsg get all-monitors 2>/dev/null", "r");
    if (!f) return;

    char buf[65536];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    pclose(f);
    buf[n] = '\0';
    if (n == 0) return;

    // Buscar bloque del monitor activo (o el primero si ninguno dice active:true).
    const char *mon = strstr(buf, "\"monitors\"");
    if (!mon) return;

    const char *active_mon = NULL;
    const char *first_mon = strchr(mon, '{');
    const char *scan = first_mon;
    while (scan) {
        const char *act = strstr(scan, "\"active\"");
        const char *next_tags = strstr(scan, "\"tags\"");
        if (act && (!next_tags || act < next_tags)) {
            if (parse_bool_field(act - 1, "\"active\"")) {
                active_mon = scan;
                break;
            }
        }
        scan = next_tags ? strstr(next_tags, "\"name\"") : NULL;
        if (scan) scan--;
    }
    if (!active_mon) active_mon = first_mon;
    if (!active_mon) return;

    char mon_name[128] = "";
    parse_str_field(active_mon, "\"name\"", mon_name, sizeof(mon_name));

    const char *tags = strstr(active_mon, "\"tags\"");
    if (!tags) return;
    const char *arr_start = strchr(tags, '[');
    const char *arr_end = arr_start ? strchr(arr_start, ']') : NULL;
    if (!arr_start || !arr_end) return;

    char text[3072] = "";
    size_t tlen = 0;
    int first_part = 1;

    const char *p = arr_start;
    while (p < arr_end) {
        const char *obj = strchr(p, '{');
        if (!obj || obj >= arr_end) break;
        const char *obj_end = strchr(obj, '}');
        if (!obj_end || obj_end > arr_end) break;

        size_t olen = (size_t)(obj_end - obj + 1);
        char item[512];
        if (olen >= sizeof(item)) olen = sizeof(item) - 1;
        memcpy(item, obj, olen);
        item[olen] = '\0';

        int idx = parse_int_field(item, "\"index\"", 0);
        int cnt = parse_int_field(item, "\"client_count\"", 0);
        int is_act = parse_bool_field(item, "\"is_active\"");
        int is_urg = parse_bool_field(item, "\"is_urgent\"");

        char part[256] = "";
        if (is_act) {
            snprintf(part, sizeof(part),
                     "<span color='%s' weight='bold' underline='single' underline_color='%s'>%d</span>",
                     COL_ACTIVE, COL_ACTIVE, idx);
        } else if (is_urg) {
            snprintf(part, sizeof(part), "<span color='%s'>%d</span>", COL_URGENT, idx);
        } else if (cnt > 0) {
            snprintf(part, sizeof(part), "<span color='%s'>%d</span>", COL_USED, idx);
        } else if (idx == 1) {
            snprintf(part, sizeof(part), "<span color='%s'>%d</span>", COL_EMPTY1, idx);
        }

        if (part[0] != '\0') {
            int added = snprintf(text + tlen, sizeof(text) - tlen, "%s%s", first_part ? "" : "  ", part);
            if (added > 0 && tlen + (size_t)added < sizeof(text)) {
                tlen += (size_t)added;
            }
            first_part = 0;
        }
        p = obj_end + 1;
    }

    char out[4096];
    snprintf(out, sizeof(out), "{\"text\": \"%s\", \"tooltip\": \"%s\"}", text, mon_name);

    pthread_mutex_lock(&lock);
    if (strcmp(out, last_out) != 0) {
        puts(out);
        fflush(stdout);
        snprintf(last_out, sizeof(last_out), "%s", out);
    }
    pthread_mutex_unlock(&lock);
}

static void *watch_thread(void *arg) {
    const char *what = (const char *)arg;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "mmsg watch %s 2>/dev/null", what);
    for (;;) {
        FILE *f = popen(cmd, "r");
        if (f) {
            char line[512];
            while (fgets(line, sizeof(line), f)) {
                render();
            }
            pclose(f);
        }
        sleep(1);
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--once") == 0) {
        render();
        return 0;
    }
    render();
    const char *topics[3] = {"all-tags", "all-monitors", "focusing-client"};
    for (int i = 0; i < 3; i++) {
        pthread_t tid;
        pthread_create(&tid, NULL, watch_thread, (void *)topics[i]);
        pthread_detach(tid);
    }
    for (;;) pause();
    return 0;
}
