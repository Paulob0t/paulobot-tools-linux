#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int is_active(void) {
    FILE *f = popen("systemd-inhibit --list --no-legend 2>/dev/null", "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "chamba ", 7) == 0) {
            found = 1;
            break;
        }
    }
    pclose(f);
    return found;
}

static void run_detached_inhibit(void) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execlp("systemd-inhibit", "systemd-inhibit",
               "--what=sleep:handle-lid-switch",
               "--who=chamba", "--why=sin suspender",
               "sleep", "infinity", (char *)NULL);
        _exit(1);
    }
}

static void notify(const char *msg) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("notify-send", "notify-send", "-u", "low", "-a", "Modo chamba", msg, (char *)NULL);
        _exit(1);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

static void signal_waybar(void) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("pkill", "pkill", "-RTMIN+10", "waybar", (char *)NULL);
        _exit(1);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

int main(int argc, char **argv) {
    const char *mode = (argc > 1) ? argv[1] : "status";

    if (strcmp(mode, "toggle") == 0) {
        if (is_active()) {
            pid_t pid = fork();
            if (pid == 0) {
                execlp("pkill", "pkill", "-f", "who=chamba", (char *)NULL);
                _exit(1);
            }
            if (pid > 0) waitpid(pid, NULL, 0);
            notify("\xf3\xb0\x9b\x8a Suspension normal");
        } else {
            run_detached_inhibit();
            notify("\xf3\xb0\x85\xb6 Sin suspender");
        }
        struct timespec ts = { .tv_sec = 0, .tv_nsec = 300000000L };
        nanosleep(&ts, NULL);
        signal_waybar();
        return 0;
    }

    if (is_active()) {
        puts("{\"text\":\"\xf3\xb0\x85\xb6\",\"class\":\"on\",\"tooltip\":\"Modo chamba: no se suspende\\nClic para apagar\"}");
    } else {
        puts("{\"text\":\"\xf3\xb0\x9b\x8a\",\"class\":\"off\",\"tooltip\":\"Modo chamba apagado\\nClic para no suspender\"}");
    }
    return 0;
}
