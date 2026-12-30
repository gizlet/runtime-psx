#define _POSIX_C_SOURCE 200809L

#include "input_cfg.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

const char GIZLET_DEFAULT_INPUT_SH[] =
    "GIZLET_INPUT_VERSION=1\n"
    "GIZLET_INPUT_FROM_FILE=0\n"
    "GIZLET_SWAP_AB_RESOLVED=0\n"
    "GIZLET_GAMEPAD_UP=dpad_up\n"
    "GIZLET_GAMEPAD_DOWN=dpad_down\n"
    "GIZLET_GAMEPAD_LEFT=dpad_left\n"
    "GIZLET_GAMEPAD_RIGHT=dpad_right\n"
    "GIZLET_GAMEPAD_A=east\n"
    "GIZLET_GAMEPAD_B=south\n"
    "GIZLET_GAMEPAD_X=north\n"
    "GIZLET_GAMEPAD_Y=west\n"
    "GIZLET_GAMEPAD_L1=left_shoulder\n"
    "GIZLET_GAMEPAD_R1=right_shoulder\n"
    "GIZLET_GAMEPAD_L2=left_trigger\n"
    "GIZLET_GAMEPAD_R2=right_trigger\n"
    "GIZLET_GAMEPAD_SELECT=back\n"
    "GIZLET_GAMEPAD_START=start\n"
    "GIZLET_GAMEPAD_L3=left_stick\n"
    "GIZLET_GAMEPAD_R3=right_stick\n"
    "GIZLET_KEYBOARD_UP=ArrowUp,KeyW\n"
    "GIZLET_KEYBOARD_DOWN=ArrowDown,KeyS\n"
    "GIZLET_KEYBOARD_LEFT=ArrowLeft,KeyA\n"
    "GIZLET_KEYBOARD_RIGHT=ArrowRight,KeyD\n"
    "GIZLET_KEYBOARD_A=Space,Enter,KeyK\n"
    "GIZLET_KEYBOARD_B=Backspace,KeyJ\n"
    "GIZLET_KEYBOARD_X=KeyI\n"
    "GIZLET_KEYBOARD_Y=KeyU\n"
    "GIZLET_KEYBOARD_L1=KeyQ\n"
    "GIZLET_KEYBOARD_R1=KeyE\n"
    "GIZLET_KEYBOARD_L2=KeyZ\n"
    "GIZLET_KEYBOARD_R2=KeyC\n"
    "GIZLET_KEYBOARD_SELECT=KeyO\n"
    "GIZLET_KEYBOARD_START=KeyP\n"
    "GIZLET_KEYBOARD_L3=\n"
    "GIZLET_KEYBOARD_R3=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_UP=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_DOWN=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_LEFT=\n"
    "GIZLET_KEYBOARD_LEFT_STICK_RIGHT=\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_UP=KeyR\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_DOWN=KeyF\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_LEFT=\n"
    "GIZLET_KEYBOARD_RIGHT_STICK_RIGHT=\n"
    "GIZLET_DEADZONE_LEFT=0.2\n"
    "GIZLET_DEADZONE_RIGHT=0.18\n";

typedef struct {
    const char *pos;
    const char *code;
    bool is_axis;
} PosBind;

/*
 * Canonical Gizlet OS Xbox 360 virtual gamepad (`Microsoft X-Box 360 pad`,
 * 045e:028e v0x0110) Linux `xpad` udev indices:
 *   EV_KEY: south=0, east=1, west=2 (BTN_NORTH/BTN_X), north=3 (BTN_WEST/BTN_Y),
 *           L1=4, R1=5, back=6, start=7, guide=8, L3=9, R3=10
 *   EV_ABS: LStick=0/1, L2=+2 (ABS_Z), RStick=3/4, R2=+5 (ABS_RZ), D-Pad=h0*
 */
static const PosBind POS_BINDS[] = {
    {"south", "0", false},
    {"east", "1", false},
    {"west", "2", false},
    {"north", "3", false},
    {"left_shoulder", "4", false},
    {"right_shoulder", "5", false},
    {"back", "6", false},
    {"start", "7", false},
    {"guide", "8", false},
    {"left_stick", "9", false},
    {"right_stick", "10", false},
    {"left_trigger", "+2", true},
    {"right_trigger", "+5", true},
    {"dpad_up", "h0up", false},
    {"dpad_down", "h0down", false},
    {"dpad_left", "h0left", false},
    {"dpad_right", "h0right", false},
};

typedef struct {
    const char *w3c;
    const char *ra;
} KeyEntry;

static const KeyEntry KEY_MAP[] = {
    {"ArrowUp", "up"},
    {"ArrowDown", "down"},
    {"ArrowLeft", "left"},
    {"ArrowRight", "right"},
    {"Enter", "enter"},
    {"Space", "space"},
    {"Escape", "escape"},
    {"Backspace", "backspace"},
    {"Tab", "tab"},
    {"Minus", "minus"},
    {"Equal", "equals"},
    {"BracketLeft", "leftbracket"},
    {"BracketRight", "rightbracket"},
    {"Backslash", "backslash"},
    {"Semicolon", "semicolon"},
    {"Quote", "quote"},
    {"Backquote", "backquote"},
    {"Comma", "comma"},
    {"Period", "period"},
    {"Slash", "slash"},
    {"ShiftLeft", "shift"},
    {"ShiftRight", "rshift"},
    {"ControlLeft", "ctrl"},
    {"ControlRight", "rctrl"},
    {"AltLeft", "alt"},
    {"AltRight", "ralt"},
    {"MetaLeft", "lmeta"},
    {"MetaRight", "rmeta"},
};

#define MAX_KV 128

typedef struct {
    char *key;
    char *val;
} KvPair;

typedef struct {
    KvPair items[MAX_KV];
    size_t count;
} KvStore;

static void kv_free(KvStore *store) {
    for (size_t i = 0; i < store->count; i++) {
        free(store->items[i].key);
        free(store->items[i].val);
    }
    store->count = 0;
}

static const char *kv_get(const KvStore *store, const char *key) {
    for (size_t i = 0; i < store->count; i++) {
        if (strcmp(store->items[i].key, key) == 0) {
            return store->items[i].val;
        }
    }
    return "";
}

static int kv_set(KvStore *store, const char *key, const char *val) {
    for (size_t i = 0; i < store->count; i++) {
        if (strcmp(store->items[i].key, key) == 0) {
            char *copy = strdup(val);
            if (!copy) return -1;
            free(store->items[i].val);
            store->items[i].val = copy;
            return 0;
        }
    }
    if (store->count >= MAX_KV) return -1;
    char *kcopy = strdup(key);
    char *vcopy = strdup(val);
    if (!kcopy || !vcopy) {
        free(kcopy);
        free(vcopy);
        return -1;
    }
    store->items[store->count].key = kcopy;
    store->items[store->count].val = vcopy;
    store->count++;
    return 0;
}

static bool valid_gizlet_key(const char *k) {
    if (strncmp(k, "GIZLET_", 7) != 0 || !k[7]) return false;
    for (const char *p = k + 7; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

static bool valid_deadzone(const char *s) {
    if (!s || !s[0]) return false;
    bool seen_digit = false;
    bool seen_dot = false;
    for (const char *p = s; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            seen_digit = true;
        } else if (*p == '.' && !seen_dot && seen_digit && p[1] >= '0' && p[1] <= '9') {
            seen_dot = true;
        } else {
            return false;
        }
    }
    if (!seen_digit) return false;
    char *end = NULL;
    double v = strtod(s, &end);
    return end && *end == '\0' && v >= 0.0 && v <= 0.9;
}

static const PosBind *pos_to_bind(const char *tok, size_t len) {
    for (size_t i = 0; i < sizeof(POS_BINDS) / sizeof(POS_BINDS[0]); i++) {
        if (strlen(POS_BINDS[i].pos) == len && strncmp(tok, POS_BINDS[i].pos, len) == 0) {
            return &POS_BINDS[i];
        }
    }
    return NULL;
}

static const PosBind *first_bind(const char *list) {
    if (!list || !list[0]) return NULL;
    const char *cur = list;
    while (*cur) {
        const char *comma = strchr(cur, ',');
        size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
        const PosBind *b = pos_to_bind(cur, len);
        if (b) return b;
        if (!comma) break;
        cur = comma + 1;
    }
    return NULL;
}

static void emit_pad_bind(FILE *af, const char *opt_base, const PosBind *b) {
    if (!b) return;
    fprintf(af, "%s_%s = \"%s\"\n", opt_base, b->is_axis ? "axis" : "btn", b->code);
}

static bool w3c_to_ra(const char *code, size_t len, char out[32]) {
    for (size_t i = 0; i < sizeof(KEY_MAP) / sizeof(KEY_MAP[0]); i++) {
        if (strlen(KEY_MAP[i].w3c) == len && strncmp(code, KEY_MAP[i].w3c, len) == 0) {
            snprintf(out, 32, "%s", KEY_MAP[i].ra);
            return true;
        }
    }
    if (len == 4 && strncmp(code, "Key", 3) == 0 && code[3] >= 'A' && code[3] <= 'Z') {
        out[0] = (char)tolower((unsigned char)code[3]);
        out[1] = '\0';
        return true;
    }
    if (len == 6 && strncmp(code, "Digit", 5) == 0 && code[5] >= '0' && code[5] <= '9') {
        snprintf(out, 32, "num%c", code[5]);
        return true;
    }
    if ((len == 2 || len == 3) && code[0] == 'F') {
        if (len == 2 && code[1] >= '1' && code[1] <= '9') {
            snprintf(out, 32, "f%c", code[1]);
            return true;
        }
        if (len == 3 && code[1] == '1' && code[2] >= '0' && code[2] <= '2') {
            snprintf(out, 32, "f1%c", code[2]);
            return true;
        }
    }
    return false;
}

static void first_key(const char *list, char out[32]) {
    if (!list || !list[0]) {
        snprintf(out, 32, "nul");
        return;
    }
    const char *cur = list;
    while (*cur) {
        const char *comma = strchr(cur, ',');
        size_t len = comma ? (size_t)(comma - cur) : strlen(cur);
        if (w3c_to_ra(cur, len, out)) return;
        if (!comma) break;
        cur = comma + 1;
    }
    snprintf(out, 32, "nul");
}

static int mkdir_p_mode(const char *path, mode_t mode) {
    char buf[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) return -1;
    memcpy(buf, path, len + 1);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, mode) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(buf, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

static char *find_gizlet_cli(void) {
    const char *env_cli = getenv("GIZLET_CLI");
    if (env_cli && env_cli[0]) {
        return strdup(env_cli);
    }
    if (access("/usr/bin/gizlet", X_OK) == 0) {
        return strdup("/usr/bin/gizlet");
    }
    const char *path_env = getenv("PATH");
    if (!path_env) return NULL;
    char *copy = strdup(path_env);
    if (!copy) return NULL;
    char *saveptr = NULL;
    for (char *dir = strtok_r(copy, ":", &saveptr); dir; dir = strtok_r(NULL, ":", &saveptr)) {
        if (!dir[0]) continue;
        size_t needed = strlen(dir) + strlen("/gizlet") + 1;
        char *cand = malloc(needed);
        if (!cand) {
            free(copy);
            return NULL;
        }
        snprintf(cand, needed, "%s/gizlet", dir);
        if (access(cand, X_OK) == 0) {
            free(copy);
            return cand;
        }
        free(cand);
    }
    free(copy);
    return NULL;
}

int resolve_gizlet_input_sh(char **out_buf, char *err, size_t err_cap) {
    *out_buf = NULL;
    char *cli = find_gizlet_cli();
    if (!cli) {
        *out_buf = strdup(GIZLET_DEFAULT_INPUT_SH);
        if (!*out_buf) {
            snprintf(err, err_cap, "out of memory");
            return -1;
        }
        return 0;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        snprintf(err, err_cap, "pipe failed: %s", strerror(errno));
        free(cli);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        snprintf(err, err_cap, "fork failed: %s", strerror(errno));
        close(pipefd[0]);
        close(pipefd[1]);
        free(cli);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) _exit(127);
        close(pipefd[1]);
        execl(cli, cli, "input", "resolve", "--sh", (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);

    size_t cap = 4096;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        free(cli);
        snprintf(err, err_cap, "out of memory");
        return -1;
    }
    for (;;) {
        if (len + 1024 > cap) {
            if (cap >= 256 * 1024) {
                free(buf);
                close(pipefd[0]);
                waitpid(pid, NULL, 0);
                free(cli);
                snprintf(err, err_cap, "gizlet input resolve --sh output exceeded 256 KiB");
                return -1;
            }
            cap *= 2;
            char *next = realloc(buf, cap);
            if (!next) {
                free(buf);
                close(pipefd[0]);
                waitpid(pid, NULL, 0);
                free(cli);
                snprintf(err, err_cap, "out of memory");
                return -1;
            }
            buf = next;
        }
        ssize_t n = read(pipefd[0], buf + len, cap - len - 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
            close(pipefd[0]);
            waitpid(pid, NULL, 0);
            free(cli);
            snprintf(err, err_cap, "read from gizlet CLI failed: %s", strerror(errno));
            return -1;
        }
        if (n == 0) break;
        len += (size_t)n;
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        snprintf(err, err_cap, "%s input resolve --sh failed (exit %d)", cli, code);
        free(buf);
        free(cli);
        return -1;
    }
    free(cli);
    buf[len] = '\0';
    *out_buf = buf;
    return 0;
}

static int parse_sh_payload(const char *sh_text, KvStore *store, char *err, size_t err_cap) {
    memset(store, 0, sizeof(*store));
    const char *p = sh_text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len > 0 && p[len - 1] == '\r') len--;
        if (len > 0) {
            char *line = malloc(len + 1);
            if (!line) {
                kv_free(store);
                snprintf(err, err_cap, "out of memory");
                return -1;
            }
            memcpy(line, p, len);
            line[len] = '\0';
            char *eq = strchr(line, '=');
            if (!eq || eq == line) {
                free(line);
                kv_free(store);
                snprintf(err, err_cap, "input-config: malformed line from gizlet input resolve");
                return -1;
            }
            *eq = '\0';
            const char *key = line;
            const char *val = eq + 1;
            if (!valid_gizlet_key(key)) {
                snprintf(err, err_cap, "input-config: unexpected key from gizlet input resolve: %s", key);
                free(line);
                kv_free(store);
                return -1;
            }
            if (kv_set(store, key, val) != 0) {
                free(line);
                kv_free(store);
                snprintf(err, err_cap, "input-config: failed storing key");
                return -1;
            }
            free(line);
        }
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}

static bool lang_prefix_match(const char *s, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return *s == '\0' || *s == '-' || *s == '_' || *s == '.' || *s == '@';
}

int retroarch_lang_from_gizlet_env(const char *gizlet_lang) {
    if (!gizlet_lang) return -1;
    while (*gizlet_lang == ' ' || *gizlet_lang == '\t' ||
           *gizlet_lang == '\n' || *gizlet_lang == '\r') {
        gizlet_lang++;
    }
    if (!gizlet_lang[0]) return -1;

    static const struct {
        const char *prefix;
        int ra_lang;
    } LANG_TABLE[] = {
        {"zh-tw", 11}, {"zh_tw", 11},
        {"zh-hk", 11}, {"zh_hk", 11},
        {"zh-mo", 11}, {"zh_mo", 11},
        {"zh-hant", 11}, {"zh_hant", 11},
        {"zh", 12},
        {"ja", 1},
        {"ko", 10},
        {"ru", 9},
        {"en", 0},
    };
    for (size_t i = 0; i < sizeof(LANG_TABLE) / sizeof(LANG_TABLE[0]); i++) {
        if (lang_prefix_match(gizlet_lang, LANG_TABLE[i].prefix)) {
            return LANG_TABLE[i].ra_lang;
        }
    }
    return 0;
}

static bool valid_cfg_path_value(const char *s) {
    if (!s || !s[0]) return false;
    for (const char *p = s; *p; p++) {
        if (*p == '"' || *p == '\r' || *p == '\n') return false;
    }
    return true;
}

int write_retroarch_input_cfg(const char *sh_text, const char *out_dir,
                              const RetroArchLaunchOpts *opts,
                              char *err, size_t err_cap) {
    if (!opts || !valid_cfg_path_value(opts->browse_dir)) {
        snprintf(err, err_cap, "input-config: invalid browse directory");
        return -1;
    }
    if (opts->osd_font_path && opts->osd_font_path[0] &&
        !valid_cfg_path_value(opts->osd_font_path)) {
        snprintf(err, err_cap, "input-config: invalid OSD font path");
        return -1;
    }

    KvStore store;
    if (parse_sh_payload(sh_text, &store, err, err_cap) != 0) {
        return -1;
    }

    const char *ver = kv_get(&store, "GIZLET_INPUT_VERSION");
    if (strcmp(ver, "1") != 0) {
        snprintf(err, err_cap, "input-config: unsupported GIZLET_INPUT_VERSION: %s", ver);
        kv_free(&store);
        return -1;
    }
    const char *swap_val = kv_get(&store, "GIZLET_SWAP_AB_RESOLVED");
    if (strcmp(swap_val, "0") != 0 && strcmp(swap_val, "1") != 0) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_SWAP_AB_RESOLVED: %s", swap_val);
        kv_free(&store);
        return -1;
    }
    bool swap_ab = (swap_val[0] == '1');

    const char *dz_left = kv_get(&store, "GIZLET_DEADZONE_LEFT");
    if (!valid_deadzone(dz_left)) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_DEADZONE_LEFT: %s", dz_left);
        kv_free(&store);
        return -1;
    }
    const char *dz_right = kv_get(&store, "GIZLET_DEADZONE_RIGHT");
    if (!valid_deadzone(dz_right)) {
        snprintf(err, err_cap, "input-config: invalid GIZLET_DEADZONE_RIGHT: %s", dz_right);
        kv_free(&store);
        return -1;
    }

    char autoconfig_dir[4096];
    char launch_path[4096];
    char autoconfig_path[4096];
    if (snprintf(autoconfig_dir, sizeof(autoconfig_dir), "%s/autoconfig", out_dir) >= (int)sizeof(autoconfig_dir) ||
        snprintf(launch_path, sizeof(launch_path), "%s/launch.cfg", out_dir) >= (int)sizeof(launch_path) ||
        snprintf(autoconfig_path, sizeof(autoconfig_path), "%s/autoconfig/Microsoft X-Box 360 pad.cfg", out_dir) >= (int)sizeof(autoconfig_path)) {
        snprintf(err, err_cap, "input-config: output path too long");
        kv_free(&store);
        return -1;
    }
    if (mkdir_p_mode(autoconfig_dir, 0700) != 0) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", autoconfig_dir, strerror(errno));
        kv_free(&store);
        return -1;
    }
    (void)chmod(autoconfig_dir, 0700);

    FILE *lf = fopen(launch_path, "w");
    if (!lf) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", launch_path, strerror(errno));
        kv_free(&store);
        return -1;
    }

    fprintf(lf, "rgui_browser_directory = \"%s\"\n", opts->browse_dir);
    int ra_lang = retroarch_lang_from_gizlet_env(opts->gizlet_lang);
    if (ra_lang >= 0) {
        fprintf(lf, "user_language = \"%d\"\n", ra_lang);
    }
    if (opts->osd_font_path && opts->osd_font_path[0]) {
        fprintf(lf, "video_font_path = \"%s\"\n", opts->osd_font_path);
    }
    fprintf(lf, "menu_swap_ok_cancel_buttons = \"%s\"\n", swap_ab ? "true" : "false");
    fprintf(lf, "input_analog_deadzone = \"%s\"\n", dz_left);

    static const struct {
        const char *ra_opt;
        const char *gizlet_key;
    } KBD_FIELDS[] = {
        {"input_player1_up", "GIZLET_KEYBOARD_UP"},
        {"input_player1_down", "GIZLET_KEYBOARD_DOWN"},
        {"input_player1_left", "GIZLET_KEYBOARD_LEFT"},
        {"input_player1_right", "GIZLET_KEYBOARD_RIGHT"},
        {"input_player1_a", "GIZLET_KEYBOARD_A"},
        {"input_player1_b", "GIZLET_KEYBOARD_B"},
        {"input_player1_x", "GIZLET_KEYBOARD_X"},
        {"input_player1_y", "GIZLET_KEYBOARD_Y"},
        {"input_player1_l", "GIZLET_KEYBOARD_L1"},
        {"input_player1_r", "GIZLET_KEYBOARD_R1"},
        {"input_player1_l2", "GIZLET_KEYBOARD_L2"},
        {"input_player1_r2", "GIZLET_KEYBOARD_R2"},
        {"input_player1_select", "GIZLET_KEYBOARD_SELECT"},
        {"input_player1_start", "GIZLET_KEYBOARD_START"},
        {"input_player1_l3", "GIZLET_KEYBOARD_L3"},
        {"input_player1_r3", "GIZLET_KEYBOARD_R3"},
        {"input_player1_l_y_minus", "GIZLET_KEYBOARD_LEFT_STICK_UP"},
        {"input_player1_l_y_plus", "GIZLET_KEYBOARD_LEFT_STICK_DOWN"},
        {"input_player1_l_x_minus", "GIZLET_KEYBOARD_LEFT_STICK_LEFT"},
        {"input_player1_l_x_plus", "GIZLET_KEYBOARD_LEFT_STICK_RIGHT"},
        {"input_player1_r_y_minus", "GIZLET_KEYBOARD_RIGHT_STICK_UP"},
        {"input_player1_r_y_plus", "GIZLET_KEYBOARD_RIGHT_STICK_DOWN"},
        {"input_player1_r_x_minus", "GIZLET_KEYBOARD_RIGHT_STICK_LEFT"},
        {"input_player1_r_x_plus", "GIZLET_KEYBOARD_RIGHT_STICK_RIGHT"},
    };
    char kbuf[32];
    for (size_t i = 0; i < sizeof(KBD_FIELDS) / sizeof(KBD_FIELDS[0]); i++) {
        first_key(kv_get(&store, KBD_FIELDS[i].gizlet_key), kbuf);
        fprintf(lf, "%s = \"%s\"\n", KBD_FIELDS[i].ra_opt, kbuf);
    }

    char hk_key[32], key_x[32], key_l1[32], key_r1[32], key_r2[32];
    first_key(kv_get(&store, "GIZLET_KEYBOARD_SELECT"), hk_key);
    fprintf(lf, "input_enable_hotkey = \"%s\"\n", hk_key);
    if (strcmp(hk_key, "nul") != 0) {
        first_key(kv_get(&store, "GIZLET_KEYBOARD_X"), key_x);
        first_key(kv_get(&store, "GIZLET_KEYBOARD_L1"), key_l1);
        first_key(kv_get(&store, "GIZLET_KEYBOARD_R1"), key_r1);
        first_key(kv_get(&store, "GIZLET_KEYBOARD_R2"), key_r2);
        fprintf(lf, "input_menu_toggle = \"%s\"\n", key_x);
        fprintf(lf, "input_load_state = \"%s\"\n", key_l1);
        fprintf(lf, "input_save_state = \"%s\"\n", key_r1);
        fprintf(lf, "input_toggle_fast_forward = \"%s\"\n", key_r2);
    } else {
        fprintf(lf, "input_menu_toggle = \"nul\"\n");
        fprintf(lf, "input_load_state = \"nul\"\n");
        fprintf(lf, "input_save_state = \"nul\"\n");
        fprintf(lf, "input_toggle_fast_forward = \"nul\"\n");
    }

    if (ferror(lf) || fclose(lf) != 0) {
        snprintf(err, err_cap, "input-config: failed writing %s", launch_path);
        kv_free(&store);
        return -1;
    }
    (void)chmod(launch_path, 0600);

    FILE *af = fopen(autoconfig_path, "w");
    if (!af) {
        snprintf(err, err_cap, "input-config: failed creating %s: %s", autoconfig_path, strerror(errno));
        kv_free(&store);
        return -1;
    }

    /*
     * When GIZLET_SWAP_AB_RESOLVED=1, menu_swap_ok_cancel_buttons = "true"
     * flips Menu OK/Cancel on RetroArch's UI layer. Swap A/B back in the
     * RetroPad autoconfig so menus do not double-swap and standard SNES/NES/GBA
     * face-button gameplay keeps East=RetroPad-A and South=RetroPad-B.
     */
    const PosBind *btn_a = first_bind(kv_get(&store, "GIZLET_GAMEPAD_A"));
    const PosBind *btn_b = first_bind(kv_get(&store, "GIZLET_GAMEPAD_B"));
    if (swap_ab) {
        const PosBind *tmp = btn_a;
        btn_a = btn_b;
        btn_b = tmp;
    }
    const PosBind *btn_x = first_bind(kv_get(&store, "GIZLET_GAMEPAD_X"));
    const PosBind *btn_y = first_bind(kv_get(&store, "GIZLET_GAMEPAD_Y"));
    const PosBind *btn_l1 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_L1"));
    const PosBind *btn_r1 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_R1"));
    const PosBind *btn_l2 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_L2"));
    const PosBind *btn_r2 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_R2"));
    const PosBind *btn_select = first_bind(kv_get(&store, "GIZLET_GAMEPAD_SELECT"));
    const PosBind *btn_start = first_bind(kv_get(&store, "GIZLET_GAMEPAD_START"));
    const PosBind *btn_l3 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_L3"));
    const PosBind *btn_r3 = first_bind(kv_get(&store, "GIZLET_GAMEPAD_R3"));
    const PosBind *btn_up = first_bind(kv_get(&store, "GIZLET_GAMEPAD_UP"));
    const PosBind *btn_down = first_bind(kv_get(&store, "GIZLET_GAMEPAD_DOWN"));
    const PosBind *btn_left = first_bind(kv_get(&store, "GIZLET_GAMEPAD_LEFT"));
    const PosBind *btn_right = first_bind(kv_get(&store, "GIZLET_GAMEPAD_RIGHT"));

    fprintf(af, "input_driver = \"udev\"\n");
    fprintf(af, "input_device = \"Microsoft X-Box 360 pad\"\n");
    fprintf(af, "input_device_display_name = \"Xbox 360 Controller\"\n");
    fprintf(af, "input_vendor_id = \"1118\"\n");
    fprintf(af, "input_product_id = \"654\"\n");

    const struct {
        const char *opt;
        const PosBind *val;
    } PAD_BINDS[] = {
        {"input_b", btn_b},
        {"input_a", btn_a},
        {"input_x", btn_x},
        {"input_y", btn_y},
        {"input_l", btn_l1},
        {"input_r", btn_r1},
        {"input_l2", btn_l2},
        {"input_r2", btn_r2},
        {"input_select", btn_select},
        {"input_start", btn_start},
        {"input_l3", btn_l3},
        {"input_r3", btn_r3},
        {"input_up", btn_up},
        {"input_down", btn_down},
        {"input_left", btn_left},
        {"input_right", btn_right},
    };
    for (size_t i = 0; i < sizeof(PAD_BINDS) / sizeof(PAD_BINDS[0]); i++) {
        emit_pad_bind(af, PAD_BINDS[i].opt, PAD_BINDS[i].val);
    }

    fprintf(af, "input_l_x_plus_axis = \"+0\"\n");
    fprintf(af, "input_l_x_minus_axis = \"-0\"\n");
    fprintf(af, "input_l_y_plus_axis = \"+1\"\n");
    fprintf(af, "input_l_y_minus_axis = \"-1\"\n");
    fprintf(af, "input_r_x_plus_axis = \"+3\"\n");
    fprintf(af, "input_r_x_minus_axis = \"-3\"\n");
    fprintf(af, "input_r_y_plus_axis = \"+4\"\n");
    fprintf(af, "input_r_y_minus_axis = \"-4\"\n");

    if (btn_select) {
        emit_pad_bind(af, "input_enable_hotkey", btn_select);
        emit_pad_bind(af, "input_menu_toggle", btn_x);
        emit_pad_bind(af, "input_load_state", btn_l1);
        emit_pad_bind(af, "input_save_state", btn_r1);
        emit_pad_bind(af, "input_toggle_fast_forward", btn_r2);
    }

    if (ferror(af) || fclose(af) != 0) {
        snprintf(err, err_cap, "input-config: failed writing %s", autoconfig_path);
        kv_free(&store);
        return -1;
    }
    (void)chmod(autoconfig_path, 0600);
    kv_free(&store);
    return 0;
}
