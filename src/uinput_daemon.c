/*
 * LotusKey - Universal Evdev/UInput Vietnamese Input Daemon (lotuskey-uinput)
 * Author: Victor Pham
 *
 * Works across ANY Linux Window Manager / Wayland Compositor / X11 session
 * (Hyprland, Sway, i3wm, bspwm, dwm, KDE, XFCE, GNOME, Wayfire, River)
 * without requiring toolkit IM modules.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <limits.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <linux/input.h>
#include <linux/uinput.h>

#include "lotuskey.h"
#include "lotus_charset.h"
#include "lotus_engine_rules.h"

#define MAX_KBD_DEVICES 16
#define VIRTUAL_DEV_NAME "LotusKey Virtual Keyboard"

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload_requested = 1;

typedef struct {
    lotuskey_session_t session;
    bool enabled;
    int input_method; /* LOTUS_IM_TELEX, LOTUS_IM_VNI, LOTUS_IM_TELEX_VNI */
    bool sen_flex;
    bool smart_bilingual;
    bool modern_orthography;
    bool quick_telex;
    bool w2u;
    bool bracket_transform;
    bool macro_enabled;
    bool macro_in_off_mode;
    bool auto_capitalize_macro;
    int restore_key_mode; /* LOTUS_RESTORE_KEY_* */
    int toggle_mode;      /* 0=both, 1=alt_z, 2=ctrl_shift, 3=shift_space, 4=none */
    int charset;
    bool lshift_down;
    bool rshift_down;
    bool lctrl_down;
    bool rctrl_down;
    bool lalt_down;
    bool ralt_down;
    bool lsuper_down;
    bool rsuper_down;
    bool capslock_on;
    bool other_key_in_chord;
    bool replayed_after_backspace;
    char last_bracket_key;
    char prev_composed[512];
    char raw_typed[512];
    size_t raw_typed_len;
} UInputEngineState;

static LotusMacroTable g_macros = { .count = 0 };

static void handle_sig(int sig) {
    if (sig == SIGUSR1) {
        g_reload_requested = 1;
    } else {
        g_running = 0;
    }
}

static void get_config_dir(char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') {
        snprintf(out, cap, "%s/LotusKey", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        snprintf(out, cap, "%s/.config/LotusKey", home);
        return;
    }
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0] != '\0') {
        snprintf(out, cap, "%s/.config/LotusKey", pw->pw_dir);
        return;
    }
    const char *xdg_rt = getenv("XDG_RUNTIME_DIR");
    if (xdg_rt && xdg_rt[0] != '\0') {
        snprintf(out, cap, "%s/LotusKey", xdg_rt);
        return;
    }
}

static void load_daemon_config(UInputEngineState *st) {
    char dir[PATH_MAX - 64];
    get_config_dir(dir, sizeof(dir));
    if (dir[0] == '\0') return;

    char macro_path[PATH_MAX];
    snprintf(macro_path, sizeof(macro_path), "%s/macros.conf", dir);
    lotus_rules_macro_load(&g_macros, macro_path);

    char env_path[PATH_MAX];
    snprintf(env_path, sizeof(env_path), "%s/config.env", dir);
    FILE *fp = fopen(env_path, "r");
    if (!fp) return;

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        size_t llen = strlen(line);
        if (llen == sizeof(line) - 1u && line[llen - 1u] != '\n') {
            int ch_drain;
            while ((ch_drain = fgetc(fp)) != EOF && ch_drain != '\n') {}
        }
        char key[64];
        char val[384];
        if (!lotus_env_parse_kv_line(line, key, sizeof(key), val, sizeof(val))) {
            continue;
        }
        if (strcmp(key, "ENABLED") == 0) {
            st->enabled = lotus_env_parse_bool(val, st->enabled);
        } else if (strcmp(key, "INPUT_METHOD") == 0) {
            st->input_method = lotus_parse_input_method_mode(val);
        } else if (strcmp(key, "GRAMMAR_PROFILE") == 0) {
            st->sen_flex = (strstr(val, "classic") == NULL);
        } else if (strcmp(key, "SMART_BILINGUAL") == 0) {
            st->smart_bilingual = lotus_env_parse_bool(val, st->smart_bilingual);
        } else if (strcmp(key, "MODERN_ORTHOGRAPHY") == 0) {
            st->modern_orthography = lotus_env_parse_bool(val, st->modern_orthography);
        } else if (strcmp(key, "QUICK_TELEX") == 0) {
            st->quick_telex = lotus_env_parse_bool(val, false);
        } else if (strcmp(key, "W2U") == 0) {
            st->w2u = lotus_env_parse_bool(val, st->w2u);
        } else if (strcmp(key, "BRACKET_TRANSFORM") == 0) {
            st->bracket_transform = lotus_env_parse_bool(val, st->bracket_transform);
        } else if (strcmp(key, "MACRO_ENABLED") == 0) {
            st->macro_enabled = lotus_env_parse_bool(val, st->macro_enabled);
        } else if (strcmp(key, "MACRO_IN_OFF_MODE") == 0) {
            st->macro_in_off_mode = lotus_env_parse_bool(val, false);
        } else if (strcmp(key, "AUTO_CAPITALIZE_MACRO") == 0) {
            st->auto_capitalize_macro = lotus_env_parse_bool(val, st->auto_capitalize_macro);
        } else if (strcmp(key, "TOGGLE_KEY") == 0) {
            if (strstr(val, "Both") || strstr(val, "both")) st->toggle_mode = 0;
            else if (strstr(val, "Shift") && (strstr(val, "Control") || strstr(val, "Ctrl"))) st->toggle_mode = 2;
            else if (strstr(val, "Alt") || strstr(val, "alt")) st->toggle_mode = 1;
            else if (strstr(val, "Space") || strstr(val, "space")) st->toggle_mode = 3;
            else if (strstr(val, "None") || strstr(val, "none")) st->toggle_mode = 4;
            else st->toggle_mode = 0;
        } else if (strcmp(key, "RESTORE_KEY") == 0) {
            st->restore_key_mode = lotus_parse_restore_key_mode(val);
        } else if (strcmp(key, "CHARSET") == 0) {
            st->charset = atoi(val);
        }
    }
    fclose(fp);

    if (st->session) {
        lotuskey_set_input_method(st->session, lotus_resolve_effective_input_method(st->input_method));
        lotuskey_set_grammar_profile(st->session, st->sen_flex ? LOTUSKEY_GRAMMAR_SEN_FLEX : LOTUSKEY_GRAMMAR_CLASSIC);
        lotuskey_set_smart_bilingual(st->session, st->smart_bilingual);
        lotuskey_set_modern_orthography(st->session, st->modern_orthography);
        lotuskey_set_quick_telex(st->session, false);
    }
}

static int setup_uinput_device(void) {
    int ufd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (ufd < 0) {
        ufd = open("/dev/input/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    }
    if (ufd < 0) return -1;

    ioctl(ufd, UI_SET_EVBIT, EV_KEY);
    ioctl(ufd, UI_SET_EVBIT, EV_SYN);
    for (int k = 1; k < 256; k++) {
        ioctl(ufd, UI_SET_KEYBIT, k);
    }

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x1D6B;
    usetup.id.product = 0x1995;
    snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "%s", VIRTUAL_DEV_NAME);

    if (ioctl(ufd, UI_DEV_SETUP, &usetup) < 0 || ioctl(ufd, UI_DEV_CREATE) < 0) {
        close(ufd);
        return -1;
    }
    return ufd;
}

static void emit_uinput_event(int ufd, uint16_t type, uint16_t code, int32_t val) {
    struct input_event ie;
    memset(&ie, 0, sizeof(ie));
    ie.type = type;
    ie.code = code;
    ie.value = val;
    ssize_t r = write(ufd, &ie, sizeof(ie));
    (void)r;
}

static void emit_backspaces(int ufd, size_t count) {
    for (size_t i = 0; i < count; i++) {
        emit_uinput_event(ufd, EV_KEY, KEY_BACKSPACE, 1);
        emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
        emit_uinput_event(ufd, EV_KEY, KEY_BACKSPACE, 0);
        emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
    }
}

static const char *find_abs_exec(const char *const *candidates) {
    for (size_t i = 0; candidates[i] != NULL; i++) {
        if (access(candidates[i], X_OK) == 0) {
            return candidates[i];
        }
    }
    return NULL;
}

static const char *resolve_text_injector_bin(void) {
    const char *wayland_disp = getenv("WAYLAND_DISPLAY");
    if (wayland_disp && wayland_disp[0] != '\0') {
        static const char *const kWtypePaths[] = {
            "/usr/bin/wtype", "/usr/local/bin/wtype", "/bin/wtype", NULL
        };
        const char *wtype_bin = find_abs_exec(kWtypePaths);
        if (wtype_bin) return wtype_bin;
    }
    static const char *const kXdotoolPaths[] = {
        "/usr/bin/xdotool", "/usr/local/bin/xdotool", "/bin/xdotool", NULL
    };
    return find_abs_exec(kXdotoolPaths);
}

static bool has_text_injector(void) {
    return resolve_text_injector_bin() != NULL;
}

static void inject_utf8_text(const char *utf8_text) {
    if (!utf8_text || utf8_text[0] == '\0') return;
    const char *bin = resolve_text_injector_bin();
    if (!bin) return;
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        const char *base = strrchr(bin, '/');
        base = base ? (base + 1) : bin;
        if (strcmp(base, "wtype") == 0) {
            char *const wargs[] = { (char *)"wtype", (char *)"--", (char *)utf8_text, NULL };
            execv(bin, wargs);
        } else {
            char *const xargs[] = {
                (char *)"xdotool", (char *)"type", (char *)"--clearmodifiers",
                (char *)"--", (char *)utf8_text, NULL
            };
            execv(bin, xargs);
        }
        _exit(127);
    } else if (pid > 0) {
        int status = 0;
        bool exited = false;
        for (int i = 0; i < 150; i++) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid || w < 0) {
                exited = true;
                break;
            }
            usleep(1000);
        }
        if (!exited) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
        while (waitpid(-1, NULL, WNOHANG) > 0) {}
    }
}

static char evdev_code_to_ascii(uint16_t code, bool shift, bool caps) {
    bool upper = shift ^ caps;
    switch (code) {
        case KEY_A: return upper ? 'A' : 'a';
        case KEY_B: return upper ? 'B' : 'b';
        case KEY_C: return upper ? 'C' : 'c';
        case KEY_D: return upper ? 'D' : 'd';
        case KEY_E: return upper ? 'E' : 'e';
        case KEY_F: return upper ? 'F' : 'f';
        case KEY_G: return upper ? 'G' : 'g';
        case KEY_H: return upper ? 'H' : 'h';
        case KEY_I: return upper ? 'I' : 'i';
        case KEY_J: return upper ? 'J' : 'j';
        case KEY_K: return upper ? 'K' : 'k';
        case KEY_L: return upper ? 'L' : 'l';
        case KEY_M: return upper ? 'M' : 'm';
        case KEY_N: return upper ? 'N' : 'n';
        case KEY_O: return upper ? 'O' : 'o';
        case KEY_P: return upper ? 'P' : 'p';
        case KEY_Q: return upper ? 'Q' : 'q';
        case KEY_R: return upper ? 'R' : 'r';
        case KEY_S: return upper ? 'S' : 's';
        case KEY_T: return upper ? 'T' : 't';
        case KEY_U: return upper ? 'U' : 'u';
        case KEY_V: return upper ? 'V' : 'v';
        case KEY_W: return upper ? 'W' : 'w';
        case KEY_X: return upper ? 'X' : 'x';
        case KEY_Y: return upper ? 'Y' : 'y';
        case KEY_Z: return upper ? 'Z' : 'z';
        case KEY_1: return shift ? '!' : '1';
        case KEY_2: return shift ? '@' : '2';
        case KEY_3: return shift ? '#' : '3';
        case KEY_4: return shift ? '$' : '4';
        case KEY_5: return shift ? '%' : '5';
        case KEY_6: return shift ? '^' : '6';
        case KEY_7: return shift ? '&' : '7';
        case KEY_8: return shift ? '*' : '8';
        case KEY_9: return shift ? '(' : '9';
        case KEY_0: return shift ? ')' : '0';
        case KEY_SPACE: return ' ';
        case KEY_MINUS: return shift ? '_' : '-';
        case KEY_EQUAL: return shift ? '+' : '=';
        case KEY_LEFTBRACE: return shift ? '{' : '[';
        case KEY_RIGHTBRACE: return shift ? '}' : ']';
        case KEY_BACKSLASH: return shift ? '|' : '\\';
        case KEY_SEMICOLON: return shift ? ':' : ';';
        case KEY_APOSTROPHE: return shift ? '"' : '\'';
        case KEY_GRAVE: return shift ? '~' : '`';
        case KEY_COMMA: return shift ? '<' : ',';
        case KEY_DOT: return shift ? '>' : '.';
        case KEY_SLASH: return shift ? '?' : '/';
        default: return 0;
    }
}

static bool is_keyboard_device(int fd) {
    char name[256] = {0};
    if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0) {
        if (strstr(name, VIRTUAL_DEV_NAME) != NULL) {
            return false; /* Never attach to our own virtual device */
        }
    }
    unsigned long evbit = 0;
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), &evbit) < 0) return false;
    if (!(evbit & (1UL << EV_KEY))) return false;

    unsigned char keybit[KEY_MAX / 8 + 1];
    memset(keybit, 0, sizeof(keybit));
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return false;

    /* Check if device has standard letter keys KEY_Q, KEY_A, KEY_Z */
    bool has_q = (keybit[KEY_Q / 8] & (1 << (KEY_Q % 8))) != 0;
    bool has_a = (keybit[KEY_A / 8] & (1 << (KEY_A % 8))) != 0;
    bool has_z = (keybit[KEY_Z / 8] & (1 << (KEY_Z % 8))) != 0;
    return has_q && has_a && has_z;
}

typedef struct {
    int count;
    struct pollfd pfds[MAX_KBD_DEVICES];
    dev_t rdevs[MAX_KBD_DEVICES];
} KbdDeviceSet;

static bool kbd_set_has_rdev(const KbdDeviceSet *set, dev_t rdev) {
    for (int i = 0; i < set->count; i++) {
        if (set->rdevs[i] == rdev) {
            return true;
        }
    }
    return false;
}

static void kbd_set_remove_at(KbdDeviceSet *set, int idx) {
    if (idx < 0 || idx >= set->count) return;
    if (set->pfds[idx].fd >= 0) {
        close(set->pfds[idx].fd);
    }
    if (idx + 1 < set->count) {
        set->pfds[idx] = set->pfds[set->count - 1];
        set->rdevs[idx] = set->rdevs[set->count - 1];
    }
    set->count--;
}

static void kbd_set_close_all(KbdDeviceSet *set) {
    for (int i = 0; i < set->count; i++) {
        if (set->pfds[i].fd >= 0) {
            close(set->pfds[i].fd);
        }
    }
    set->count = 0;
}

static int rescan_keyboards(KbdDeviceSet *set) {
    DIR *d = opendir("/dev/input");
    if (!d) return set->count;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && set->count < MAX_KBD_DEVICES) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[300];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct stat st_buf;
        if (fstat(fd, &st_buf) != 0 || kbd_set_has_rdev(set, st_buf.st_rdev)) {
            close(fd);
            continue;
        }
        if (is_keyboard_device(fd)) {
            set->pfds[set->count].fd = fd;
            set->pfds[set->count].events = POLLIN;
            set->pfds[set->count].revents = 0;
            set->rdevs[set->count] = st_buf.st_rdev;
            set->count++;
        } else {
            close(fd);
        }
    }
    closedir(d);
    return set->count;
}

static void sync_capslock_from_kbds(const KbdDeviceSet *kbds, bool *capslock_on) {
    if (!kbds || !capslock_on) return;
    for (int i = 0; i < kbds->count; i++) {
        unsigned long leds = 0;
        if (kbds->pfds[i].fd >= 0 && ioctl(kbds->pfds[i].fd, EVIOCGLED(sizeof(leds)), &leds) >= 0) {
            *capslock_on = (leds & (1UL << LED_CAPSL)) != 0;
            return;
        }
    }
}

static void reset_uinput_word_state(UInputEngineState *st) {
    if (st->session) {
        lotuskey_reset_session(st->session);
    }
    st->prev_composed[0] = '\0';
    st->raw_typed[0] = '\0';
    st->raw_typed_len = 0;
    st->last_bracket_key = 0;
    st->replayed_after_backspace = false;
}

static void sync_uinput_screen_diff(int ufd, UInputEngineState *st, const char *prev_buf, char typed_ascii, const char *curr) {
    char naive[520];
    snprintf(naive, sizeof(naive), "%s%c", prev_buf, typed_ascii);
    if (strcmp(curr, naive) != 0) {
        char prev_conv[1024];
        char curr_conv[1024];
        lotus_convert_charset(prev_buf, st->charset, prev_conv, sizeof(prev_conv));
        lotus_convert_charset(curr, st->charset, curr_conv, sizeof(curr_conv));

        size_t common_bytes = lotus_utf8_common_prefix_bytes(prev_conv, curr_conv);
        size_t del_n = lotus_utf8_codepoint_count(prev_conv + common_bytes) + 1; /* +1 for raw key just typed */
        const char *ins = curr_conv + common_bytes;
        if (ins[0] == '\0' || has_text_injector()) {
            emit_backspaces(ufd, del_n);
            inject_utf8_text(ins);
        }
    }
    snprintf(st->prev_composed, sizeof(st->prev_composed), "%s", curr);
}

int main(int argc, char **argv) {
    prctl(PR_SET_DUMPABLE, 0);

    bool check_only = false;
    bool daemonize = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check") == 0) check_only = true;
        else if (strcmp(argv[i], "--daemon") == 0 || strcmp(argv[i], "-d") == 0) daemonize = true;
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("LotusKey Universal Evdev/UInput Daemon (v%s)\n", lotuskey_get_version());
            printf("Usage: lotuskey-uinput [--check] [--daemon|-d]\n");
            return 0;
        }
    }

    int ufd = setup_uinput_device();
    KbdDeviceSet kbds;
    memset(&kbds, 0, sizeof(kbds));
    int n_kbds = rescan_keyboards(&kbds);

    if (check_only) {
        kbd_set_close_all(&kbds);
        if (ufd >= 0) {
            ioctl(ufd, UI_DEV_DESTROY);
            close(ufd);
        }
        if (ufd >= 0 && n_kbds > 0) {
            printf("OK: uinput available, %d keyboard(s) detected.\n", n_kbds);
            return 0;
        } else {
            fprintf(stderr, "WARN: uinput_fd=%d, keyboards=%d (user may need input/uinput group permissions).\n", ufd, n_kbds);
            return 1;
        }
    }

    if (ufd < 0 || n_kbds == 0) {
        fprintf(stderr, "LotusKey UInput: Cannot open /dev/uinput or /dev/input/event* (ufd=%d, kbds=%d).\n", ufd, n_kbds);
        fprintf(stderr, "Tip: Run `sudo usermod -aG input $USER` and ensure /dev/uinput is writable.\n");
        kbd_set_close_all(&kbds);
        if (ufd >= 0) close(ufd);
        return 1;
    }

    if (daemonize) {
        if (daemon(0, 0) < 0) {
            perror("daemon");
        }
    }

    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);
    signal(SIGUSR1, handle_sig);

    UInputEngineState st;
    memset(&st, 0, sizeof(st));
    st.session = lotuskey_create_session();
    st.enabled = true;
    st.sen_flex = true;
    st.smart_bilingual = true;
    st.modern_orthography = true;
    st.w2u = true;
    st.bracket_transform = true;
    st.macro_enabled = true;
    st.auto_capitalize_macro = true;
    st.restore_key_mode = 0;
    load_daemon_config(&st);
    sync_capslock_from_kbds(&kbds, &st.capslock_on);
    g_reload_requested = 0;

    int idle_ticks = 0;
    while (g_running) {
        if (g_reload_requested) {
            load_daemon_config(&st);
            g_reload_requested = 0;
        }
        if (kbds.count == 0) {
            usleep(500000);
            rescan_keyboards(&kbds);
            continue;
        }
        int prc = poll(kbds.pfds, (nfds_t)kbds.count, 500);
        if (prc == 0) {
            if (++idle_ticks >= 10) {
                idle_ticks = 0;
                rescan_keyboards(&kbds);
            }
            continue;
        }
        if (prc < 0) continue;
        idle_ticks = 0;

        bool need_rescan = false;
        for (int i = 0; i < kbds.count; ) {
            short rev = kbds.pfds[i].revents;
            if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                kbd_set_remove_at(&kbds, i);
                need_rescan = true;
                continue;
            }
            if (!(rev & POLLIN)) {
                i++;
                continue;
            }
            struct input_event ev;
            bool disconnected = false;
            while (1) {
                ssize_t rr = read(kbds.pfds[i].fd, &ev, sizeof(ev));
                if (rr == 0) {
                    disconnected = true;
                    break;
                }
                if (rr < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                        break;
                    }
                    disconnected = true;
                    break;
                }
                if (rr != (ssize_t)sizeof(ev)) {
                    break;
                }
                if (ev.type != EV_KEY) continue;
                bool is_press = (ev.value == 1 || ev.value == 2);
                bool is_release = (ev.value == 0);

                if (ev.code == KEY_LEFTSHIFT || ev.code == KEY_RIGHTSHIFT) {
                    bool ctrl_now = st.lctrl_down || st.rctrl_down;
                    bool shift_now = st.lshift_down || st.rshift_down;
                    if (is_release && ctrl_now && shift_now && !st.other_key_in_chord &&
                        (st.toggle_mode == 0 || st.toggle_mode == 2)) {
                        st.enabled = !st.enabled;
                        st.other_key_in_chord = true;
                        reset_uinput_word_state(&st);
                    }
                    if (ev.code == KEY_LEFTSHIFT) st.lshift_down = !is_release;
                    else st.rshift_down = !is_release;
                    ctrl_now = st.lctrl_down || st.rctrl_down;
                    shift_now = st.lshift_down || st.rshift_down;
                    if (!ctrl_now && !shift_now) st.other_key_in_chord = false;
                    continue;
                }
                if (ev.code == KEY_LEFTCTRL || ev.code == KEY_RIGHTCTRL) {
                    bool ctrl_now = st.lctrl_down || st.rctrl_down;
                    bool shift_now = st.lshift_down || st.rshift_down;
                    if (is_release && ctrl_now && shift_now && !st.other_key_in_chord &&
                        (st.toggle_mode == 0 || st.toggle_mode == 2)) {
                        st.enabled = !st.enabled;
                        st.other_key_in_chord = true;
                        reset_uinput_word_state(&st);
                    }
                    if (ev.code == KEY_LEFTCTRL) st.lctrl_down = !is_release;
                    else st.rctrl_down = !is_release;
                    ctrl_now = st.lctrl_down || st.rctrl_down;
                    shift_now = st.lshift_down || st.rshift_down;
                    if (!ctrl_now && !shift_now) st.other_key_in_chord = false;
                    continue;
                }
                if (ev.code == KEY_LEFTALT || ev.code == KEY_RIGHTALT) {
                    if (ev.code == KEY_LEFTALT) st.lalt_down = !is_release;
                    else st.ralt_down = !is_release;
                    continue;
                }
                if (ev.code == KEY_LEFTMETA || ev.code == KEY_RIGHTMETA) {
                    if (ev.code == KEY_LEFTMETA) st.lsuper_down = !is_release;
                    else st.rsuper_down = !is_release;
                    continue;
                }
                if (ev.code == KEY_CAPSLOCK && ev.value == 1) {
                    st.capslock_on = !st.capslock_on;
                    sync_capslock_from_kbds(&kbds, &st.capslock_on);
                    continue;
                }

                if (!is_press) continue;
                bool shift_down = st.lshift_down || st.rshift_down;
                bool ctrl_down = st.lctrl_down || st.rctrl_down;
                bool alt_down = st.lalt_down || st.ralt_down;
                bool super_down = st.lsuper_down || st.rsuper_down;
                if (ctrl_down || shift_down) st.other_key_in_chord = true;

                if (alt_down && !shift_down && !ctrl_down && !super_down && ev.code == KEY_Z && ev.value == 1 &&
                    (st.toggle_mode == 0 || st.toggle_mode == 1)) {
                    st.enabled = !st.enabled;
                    reset_uinput_word_state(&st);
                    continue;
                }
                if (shift_down && !ctrl_down && !alt_down && !super_down && ev.code == KEY_SPACE && ev.value == 1 &&
                    st.toggle_mode == 3) {
                    st.enabled = !st.enabled;
                    reset_uinput_word_state(&st);
                    continue;
                }

                if (ctrl_down || alt_down || super_down) {
                    reset_uinput_word_state(&st);
                    continue;
                }

                if (!st.enabled) {
                    if (st.macro_enabled && st.macro_in_off_mode) {
                        if (ev.code == KEY_BACKSPACE) {
                            lotus_raw_buffer_pop(st.raw_typed, &st.raw_typed_len);
                            continue;
                        }
                        char off_ch = evdev_code_to_ascii(ev.code, shift_down, st.capslock_on);
                        if (off_ch != 0 && lotus_ascii_isalnum(off_ch)) {
                            lotus_raw_buffer_append(st.raw_typed, &st.raw_typed_len, sizeof(st.raw_typed), off_ch);
                            continue;
                        }
                        if (st.raw_typed_len > 0 &&
                            (off_ch == ' ' || (off_ch != 0 && !lotus_ascii_isalnum(off_ch)) ||
                             ev.code == KEY_ENTER || ev.code == KEY_KPENTER || ev.code == KEY_TAB)) {
                            char expanded[512];
                            if (lotus_rules_macro_expand_word(&g_macros, true, st.auto_capitalize_macro,
                                                              st.raw_typed, st.raw_typed, expanded, sizeof(expanded)) &&
                                has_text_injector()) {
                                char exp_conv[1024];
                                lotus_convert_charset(expanded, st.charset, exp_conv, sizeof(exp_conv));
                                size_t del_n = st.raw_typed_len + 1u;
                                emit_backspaces(ufd, del_n);
                                if (off_ch != 0) {
                                    char final_str[1032];
                                    snprintf(final_str, sizeof(final_str), "%s%c", exp_conv, off_ch);
                                    inject_utf8_text(final_str);
                                } else {
                                    inject_utf8_text(exp_conv);
                                    emit_uinput_event(ufd, EV_KEY, ev.code, 1);
                                    emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
                                    emit_uinput_event(ufd, EV_KEY, ev.code, 0);
                                    emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
                                }
                            }
                        }
                    }
                    reset_uinput_word_state(&st);
                    continue;
                }

                if (lotus_should_restore_word(
                        st.restore_key_mode,
                        lotuskey_is_composing(st.session),
                        ev.code == KEY_ESC,
                        ev.code == KEY_BACKSPACE,
                        shift_down)) {
                    char raw_buf[512];
                    if (lotus_resolve_restore_raw_word(st.session, st.raw_typed, raw_buf, sizeof(raw_buf))) {
                        char prev_conv[1024];
                        lotus_convert_charset(st.prev_composed, st.charset, prev_conv, sizeof(prev_conv));
                        if (strcmp(prev_conv, raw_buf) != 0) {
                            size_t del_n = lotus_utf8_codepoint_count(prev_conv);
                            if (ev.code == KEY_BACKSPACE && del_n > 0) {
                                del_n -= 1; /* Physical Backspace already deleted 1 char */
                            }
                            emit_backspaces(ufd, del_n);
                            inject_utf8_text(raw_buf);
                        }
                    }
                    reset_uinput_word_state(&st);
                    continue;
                }

                if (ev.code == KEY_BACKSPACE) {
                    st.last_bracket_key = 0;
                    lotus_raw_buffer_pop(st.raw_typed, &st.raw_typed_len);
                    if (lotuskey_is_composing(st.session)) {
                        if (lotus_backspace_composing_session(
                                st.session,
                                lotus_is_vni_input_method(st.input_method),
                                &st.replayed_after_backspace)) {
                            const char *comp = lotuskey_get_composing_text(st.session);
                            snprintf(st.prev_composed, sizeof(st.prev_composed), "%s", comp ? comp : "");
                        } else {
                            reset_uinput_word_state(&st);
                        }
                    } else {
                        reset_uinput_word_state(&st);
                    }
                    continue;
                }

                char ch = evdev_code_to_ascii(ev.code, shift_down, st.capslock_on);
                if (ch == 0) {
                    if ((ev.code == KEY_ENTER || ev.code == KEY_KPENTER || ev.code == KEY_TAB) &&
                        lotuskey_is_composing(st.session)) {
                        lotuskey_commit_word(st.session);
                        const char *committed = lotuskey_get_last_text(st.session);
                        char final_utf8[512];
                        snprintf(final_utf8, sizeof(final_utf8), "%s", committed ? committed : st.prev_composed);

                        char expanded[512];
                        if (lotus_rules_macro_expand_word(&g_macros, st.macro_enabled, st.auto_capitalize_macro,
                                                          final_utf8, st.raw_typed, expanded, sizeof(expanded))) {
                            snprintf(final_utf8, sizeof(final_utf8), "%s", expanded);
                        }

                        char prev_conv[1024];
                        char final_conv[1024];
                        lotus_convert_charset(st.prev_composed, st.charset, prev_conv, sizeof(prev_conv));
                        lotus_convert_charset(final_utf8, st.charset, final_conv, sizeof(final_conv));
                        if (strcmp(prev_conv, final_conv) != 0) {
                            size_t common_bytes = lotus_utf8_common_prefix_bytes(prev_conv, final_conv);
                            size_t del_n = lotus_utf8_codepoint_count(prev_conv + common_bytes) + 1u;
                            emit_backspaces(ufd, del_n);
                            if (final_conv[common_bytes] != '\0') {
                                inject_utf8_text(final_conv + common_bytes);
                            }
                            emit_uinput_event(ufd, EV_KEY, ev.code, 1);
                            emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
                            emit_uinput_event(ufd, EV_KEY, ev.code, 0);
                            emit_uinput_event(ufd, EV_SYN, SYN_REPORT, 0);
                        }
                    }
                    reset_uinput_word_state(&st);
                    continue;
                }

                char prev_buf[512];
                snprintf(prev_buf, sizeof(prev_buf), "%s", st.prev_composed);

                LotusBracketAction br_act = lotus_apply_bracket_transform(
                    st.session,
                    st.input_method,
                    st.bracket_transform,
                    ch,
                    &st.last_bracket_key,
                    &st.replayed_after_backspace
                );
                if (br_act == LOTUS_BRACKET_REVERT_COMMIT) {
                    const char *rem = lotuskey_get_composing_text(st.session);
                    char prev_conv[1024];
                    char rem_conv[1024];
                    lotus_convert_charset(prev_buf, st.charset, prev_conv, sizeof(prev_conv));
                    lotus_convert_charset(rem ? rem : "", st.charset, rem_conv, sizeof(rem_conv));
                    size_t common_bytes = lotus_utf8_common_prefix_bytes(prev_conv, rem_conv);
                    size_t del_n = lotus_utf8_codepoint_count(prev_conv + common_bytes) + 1;
                    char final_str[1032];
                    snprintf(final_str, sizeof(final_str), "%s%c", rem_conv + common_bytes, ch);
                    emit_backspaces(ufd, del_n);
                    inject_utf8_text(final_str);
                    reset_uinput_word_state(&st);
                    continue;
                }
                if (br_act == LOTUS_BRACKET_TRANSFORMED) {
                    lotus_raw_buffer_append(st.raw_typed, &st.raw_typed_len, sizeof(st.raw_typed), ch);
                    const char *curr = lotuskey_get_composing_text(st.session);
                    sync_uinput_screen_diff(ufd, &st, prev_buf, ch, curr ? curr : "");
                    continue;
                }

                if (lotus_apply_initial_w_rule(st.session, st.input_method, st.w2u, ch)) {
                    lotus_raw_buffer_append(st.raw_typed, &st.raw_typed_len, sizeof(st.raw_typed), ch);
                    const char *curr = lotuskey_get_composing_text(st.session);
                    sync_uinput_screen_diff(ufd, &st, prev_buf, ch, curr ? curr : "");
                    continue;
                }

                bool hybrid_commit_digit = false;
                if (lotus_apply_hybrid_vni_digit(st.session, st.input_method, ch, &hybrid_commit_digit)) {
                    const char *curr = lotuskey_get_composing_text(st.session);
                    if (hybrid_commit_digit) {
                        char curr_conv[1024];
                        char prev_conv[1024];
                        lotus_convert_charset(prev_buf, st.charset, prev_conv, sizeof(prev_conv));
                        lotus_convert_charset(curr ? curr : "", st.charset, curr_conv, sizeof(curr_conv));
                        size_t common_bytes = lotus_utf8_common_prefix_bytes(prev_conv, curr_conv);
                        size_t del_n = lotus_utf8_codepoint_count(prev_conv + common_bytes) + 1u;
                        char final_str[1032];
                        snprintf(final_str, sizeof(final_str), "%s%c", curr_conv + common_bytes, ch);
                        emit_backspaces(ufd, del_n);
                        inject_utf8_text(final_str);
                        reset_uinput_word_state(&st);
                        continue;
                    }
                    lotus_raw_buffer_append(st.raw_typed, &st.raw_typed_len, sizeof(st.raw_typed), ch);
                    st.replayed_after_backspace = false;
                    sync_uinput_screen_diff(ufd, &st, prev_buf, ch, curr ? curr : "");
                    continue;
                }

                char effective_ch = ch;
                bool is_word_char = false;
                lotus_prepare_typing_key(
                    st.input_method,
                    lotuskey_get_composing_text(st.session),
                    lotuskey_is_composing(st.session),
                    ch,
                    &effective_ch,
                    &is_word_char
                );

                if (!is_word_char) {
                    if (lotuskey_is_composing(st.session)) {
                        lotuskey_commit_word(st.session);
                        const char *committed = lotuskey_get_last_text(st.session);
                        char final_utf8[512];
                        snprintf(final_utf8, sizeof(final_utf8), "%s", committed ? committed : prev_buf);

                        {
                            char expanded[512];
                            if (lotus_rules_macro_expand_word(&g_macros, st.macro_enabled, st.auto_capitalize_macro,
                                                              final_utf8, st.raw_typed, expanded, sizeof(expanded))) {
                                snprintf(final_utf8, sizeof(final_utf8), "%s", expanded);
                            }
                        }

                        char prev_conv[1024];
                        char final_conv[1024];
                        lotus_convert_charset(prev_buf, st.charset, prev_conv, sizeof(prev_conv));
                        lotus_convert_charset(final_utf8, st.charset, final_conv, sizeof(final_conv));
                        if (strcmp(prev_conv, final_conv) != 0) {
                            size_t common_bytes = lotus_utf8_common_prefix_bytes(prev_conv, final_conv);
                            size_t del_n = lotus_utf8_codepoint_count(prev_conv + common_bytes) + 1; /* +1 for trailing ch */
                            emit_backspaces(ufd, del_n);
                            char final_str[1032];
                            snprintf(final_str, sizeof(final_str), "%s%c", final_conv + common_bytes, ch);
                            inject_utf8_text(final_str);
                        }
                    }
                    reset_uinput_word_state(&st);
                    continue;
                }

                /* Auto-flush composing session before engine buffer cap */
                if (lotuskey_is_composing(st.session)) {
                    const char *raw_check = lotuskey_get_raw_text(st.session);
                    const char *comp_check = lotuskey_get_composing_text(st.session);
                    if ((raw_check && strlen(raw_check) >= 48) || (comp_check && strlen(comp_check) >= 48)) {
                        lotuskey_commit_word(st.session);
                        const char *flushed = lotuskey_get_last_text(st.session);
                        if (flushed && flushed[0] != '\0') {
                            char prev_conv[1024], flush_conv[1024];
                            lotus_convert_charset(prev_buf, st.charset, prev_conv, sizeof(prev_conv));
                            lotus_convert_charset(flushed, st.charset, flush_conv, sizeof(flush_conv));
                            if (strcmp(prev_conv, flush_conv) != 0 && has_text_injector()) {
                                size_t cb = lotus_utf8_common_prefix_bytes(prev_conv, flush_conv);
                                emit_backspaces(ufd, lotus_utf8_codepoint_count(prev_conv + cb));
                                inject_utf8_text(flush_conv + cb);
                            }
                        }
                        reset_uinput_word_state(&st);
                        prev_buf[0] = '\0';
                    }
                }

                char raw_before_key[512];
                if (st.raw_typed_len > 0 && st.raw_typed_len < sizeof(raw_before_key)) {
                    memcpy(raw_before_key, st.raw_typed, st.raw_typed_len);
                    raw_before_key[st.raw_typed_len] = '\0';
                } else {
                    raw_before_key[0] = '\0';
                }
                lotus_raw_buffer_append(st.raw_typed, &st.raw_typed_len, sizeof(st.raw_typed), ch);

                int32_t act = LOTUSKEY_ACTION_PASSTHROUGH;
                if (!lotus_apply_quick_telex(st.session, st.input_method, st.quick_telex,
                                           raw_before_key, effective_ch) &&
                    !lotus_apply_telex_pre_feed_correction(st.session, st.input_method,
                                                           st.replayed_after_backspace, effective_ch)) {
                    act = lotuskey_feed_char(st.session, (uint32_t)(unsigned char)effective_ch);
                    lotus_apply_telex_post_feed_correction(st.session, st.input_method, effective_ch);
                }
                st.replayed_after_backspace = false;
                if (act == LOTUSKEY_ACTION_COMMIT || !lotuskey_is_composing(st.session)) {
                    const char *committed = lotuskey_get_last_text(st.session);
                    const char *target = (committed && committed[0] != '\0') ? committed : prev_buf;
                    sync_uinput_screen_diff(ufd, &st, prev_buf, ch, target);
                    reset_uinput_word_state(&st);
                } else {
                    const char *curr = lotuskey_get_composing_text(st.session);
                    sync_uinput_screen_diff(ufd, &st, prev_buf, ch, curr ? curr : "");
                }
            }
            if (disconnected) {
                kbd_set_remove_at(&kbds, i);
                need_rescan = true;
            } else {
                i++;
            }
        }
        if (need_rescan) {
            rescan_keyboards(&kbds);
        }
    }

    lotuskey_destroy_session(st.session);
    kbd_set_close_all(&kbds);
    if (ufd >= 0) {
        ioctl(ufd, UI_DEV_DESTROY);
        close(ufd);
    }
    return 0;
}
