#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif

#include "bios_stage.h"
#include "cli.h"
#include "input_cfg.h"

#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    const char *key;
    const char *val;
} MockEnvItem;

typedef struct {
    const MockEnvItem *items;
    size_t count;
} MockEnv;

static const char *mock_lookup(const char *key, void *ctx) {
    const MockEnv *env = (const MockEnv *)ctx;
    for (size_t i = 0; i < env->count; i++) {
        if (strcmp(env->items[i].key, key) == 0) return env->items[i].val;
    }
    return NULL;
}

static char *read_entire_file(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    assert(sz >= 0);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    assert(buf != NULL);
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static void write_file_str(const char *path, const char *data) {
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    assert(fputs(data, f) >= 0);
    assert(fclose(f) == 0);
}

static void assert_line(const char *path, const char *expected) {
    char *content = read_entire_file(path);
    size_t elen = strlen(expected);
    const char *p = content;
    bool found = false;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len == elen && strncmp(p, expected, elen) == 0) {
            found = true;
            break;
        }
        if (!nl) break;
        p = nl + 1;
    }
    if (!found) {
        fprintf(stderr, "Missing expected line in %s: %s\n--- actual ---\n%s\n", path, expected, content);
        abort();
    }
    free(content);
}

static void assert_absent_prefix(const char *path, const char *prefix) {
    char *content = read_entire_file(path);
    size_t plen = strlen(prefix);
    const char *p = content;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len >= plen && strncmp(p, prefix, plen) == 0) {
            fprintf(stderr, "Unexpected prefix in %s: %s\n--- actual ---\n%s\n", path, prefix, content);
            abort();
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(content);
}

static void fmt_check(char *dst, size_t cap, const char *a, const char *b) {
    int n = snprintf(dst, cap, "%s%s", a, b);
    assert(n >= 0 && (size_t)n < cap);
}

static void test_cli_and_core_mapping(void) {
    MockEnvItem items[] = {
        {"GIZLET_RUNTIME_1", "/data/device/runtime/1"},
    };
    MockEnv m = {items, 1};
    EnvConfig env = load_env_config(mock_lookup, &m);
    ParsedCommand cmd;
    char err[256];

    const char *argv1[] = {
        "run", "--dir=/data/apps/psx_game", "--entry=discs/game.chd",
        "--save=/data/saves/psx_game", "--", "--core", "pcsx_rearmed", "--max-frames=120"
    };
    assert(parse_cli_args(8, argv1, &env, &cmd, err, sizeof(err)) == 0);
    assert(cmd.kind == CMD_RUN);
    assert(strcmp(cmd.run.dir, "/data/apps/psx_game") == 0);
    assert(strcmp(cmd.run.entry, "discs/game.chd") == 0);
    assert(strcmp(cmd.run.save, "/data/saves/psx_game") == 0);
    assert(strcmp(cmd.run.core_so, PCSX_REARMED_CORE_SO) == 0);
    assert(cmd.run.pass_count == 1);
    assert(strcmp(cmd.run.pass_args[0], "--max-frames=120") == 0);

    const char *aliases[] = {
        "pcsx_rearmed", "pcsx-rearmed", "pcsx_rearmed_libretro",
        "pcsx_rearmed_libretro.so", "psx", "ps1",
    };
    for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++) {
        const char *so = resolve_core_so(aliases[i], "disc.dat", err, sizeof(err));
        assert(so != NULL && strcmp(so, PCSX_REARMED_CORE_SO) == 0);
    }

    const char *exts[] = {
        "game.pbp", "game.PBP", "game.chd", "game.CHD", "game.cue",
        "game.bin", "game.m3u", "game.iso", "game.img", "game.ccd",
        "game.toc", "game.cbn", "game.mdf", "homebrew.exe", "music.psf",
    };
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        const char *so = resolve_core_so(NULL, exts[i], err, sizeof(err));
        assert(so != NULL && strcmp(so, PCSX_REARMED_CORE_SO) == 0);
    }

    assert(resolve_core_so("../../evil.so", "game.chd", err, sizeof(err)) == NULL);
    assert(resolve_core_so("nestopia", "game.chd", err, sizeof(err)) == NULL);
    assert(resolve_core_so(NULL, "readme.txt", err, sizeof(err)) == NULL);

    /* Env fallbacks for GIZLET_PAYLOAD_ROOT and GIZLET_SAVE_DIR. */
    MockEnvItem fb_items[] = {
        {"GIZLET_PAYLOAD_ROOT", "/run/payload"},
        {"GIZLET_SAVE_DIR", "/data/saves/psx"},
    };
    MockEnv fb = {fb_items, 2};
    EnvConfig fb_env = load_env_config(mock_lookup, &fb);
    const char *argv_fb[] = {"run", "--entry", "game.pbp"};
    assert(parse_cli_args(3, argv_fb, &fb_env, &cmd, err, sizeof(err)) == 0);
    assert(strcmp(cmd.run.dir, "/run/payload") == 0);
    assert(strcmp(cmd.run.save, "/data/saves/psx") == 0);
    assert(strcmp(cmd.run.core_so, PCSX_REARMED_CORE_SO) == 0);

    /* Reject unsafe entry paths and missing args. */
    const char *bad_entries[] = {
        "", "/abs/game.chd", "../escape.chd", "a/../b.chd",
        "./game.chd", "a//b.chd", "a\\b.chd", "C:game.chd"
    };
    for (size_t i = 0; i < sizeof(bad_entries) / sizeof(bad_entries[0]); i++) {
        assert(!validate_entry_relpath(bad_entries[i], err, sizeof(err)));
    }
    const char *bad_unknown[] = {"run", "--dir=/x", "--entry=a.chd", "--save=/s", "--bogus"};
    assert(parse_cli_args(5, bad_unknown, &env, &cmd, err, sizeof(err)) != 0);
}

static void test_input_cfg(void) {
    char tmp_tmpl[] = "/tmp/psx-input-test.XXXXXX";
    char *work = mkdtemp(tmp_tmpl);
    assert(work != NULL);

    char out1[256], out2[256], out3[256], err[256];
    fmt_check(out1, sizeof(out1), work, "/default");
    RetroArchLaunchOpts opts1 = {
        .browse_dir = "/run/content",
        .gizlet_lang = "zh-CN",
        .osd_font_path = "/data/device/runtime/1/share/fonts/GizletSans-Regular.ttf",
    };
    assert(write_retroarch_input_cfg(GIZLET_DEFAULT_INPUT_SH, out1, &opts1, err, sizeof(err)) == 0);
    char l1[512], a1[512];
    fmt_check(l1, sizeof(l1), out1, "/launch.cfg");
    fmt_check(a1, sizeof(a1), out1, "/autoconfig/Microsoft X-Box 360 pad.cfg");
    assert_line(l1, "rgui_browser_directory = \"/run/content\"");
    assert_line(l1, "user_language = \"12\"");
    assert_line(l1, "video_font_path = \"/data/device/runtime/1/share/fonts/GizletSans-Regular.ttf\"");
    assert_line(l1, "menu_swap_ok_cancel_buttons = \"false\"");
    assert_line(l1, "input_analog_deadzone = \"0.2\"");
    assert_line(a1, "input_b_btn = \"0\"");
    assert_line(a1, "input_a_btn = \"1\"");
    assert_line(a1, "input_device = \"Microsoft X-Box 360 pad\"");
    assert_line(a1, "input_y_btn = \"2\"");
    assert_line(a1, "input_x_btn = \"3\"");
    assert_line(a1, "input_l2_axis = \"+2\"");
    assert_line(a1, "input_r2_axis = \"+5\"");
    assert_line(a1, "input_enable_hotkey_btn = \"6\"");
    assert_line(a1, "input_toggle_fast_forward_axis = \"+5\"");

    const char *swapped_sh =
        "GIZLET_INPUT_VERSION=1\n"
        "GIZLET_SWAP_AB_RESOLVED=1\n"
        "GIZLET_GAMEPAD_A=south\n"
        "GIZLET_GAMEPAD_B=east\n"
        "GIZLET_GAMEPAD_X=north\n"
        "GIZLET_GAMEPAD_Y=west\n"
        "GIZLET_GAMEPAD_SELECT=back\n"
        "GIZLET_GAMEPAD_L1=left_shoulder\n"
        "GIZLET_GAMEPAD_R1=right_shoulder\n"
        "GIZLET_GAMEPAD_R2=right_trigger\n"
        "GIZLET_KEYBOARD_A=Space\n"
        "GIZLET_KEYBOARD_B=Backspace\n"
        "GIZLET_KEYBOARD_SELECT=KeyO\n"
        "GIZLET_DEADZONE_LEFT=0.25\n"
        "GIZLET_DEADZONE_RIGHT=0.18\n";
    fmt_check(out2, sizeof(out2), work, "/swapped");
    RetroArchLaunchOpts opts2 = {.browse_dir = "/run/content", .gizlet_lang = "en", .osd_font_path = NULL};
    assert(write_retroarch_input_cfg(swapped_sh, out2, &opts2, err, sizeof(err)) == 0);
    char l2[512], a2[512];
    fmt_check(l2, sizeof(l2), out2, "/launch.cfg");
    fmt_check(a2, sizeof(a2), out2, "/autoconfig/Microsoft X-Box 360 pad.cfg");
    assert_line(l2, "user_language = \"0\"");
    assert_absent_prefix(l2, "video_font_path");
    assert_line(l2, "menu_swap_ok_cancel_buttons = \"true\"");
    assert_line(a2, "input_b_btn = \"0\"");
    assert_line(a2, "input_a_btn = \"1\"");

    const char *no_select_sh =
        "GIZLET_INPUT_VERSION=1\n"
        "GIZLET_SWAP_AB_RESOLVED=0\n"
        "GIZLET_DEADZONE_LEFT=0.2\n"
        "GIZLET_DEADZONE_RIGHT=0.18\n";
    fmt_check(out3, sizeof(out3), work, "/noselect");
    RetroArchLaunchOpts opts3 = {.browse_dir = "/run/content", .gizlet_lang = NULL, .osd_font_path = NULL};
    assert(write_retroarch_input_cfg(no_select_sh, out3, &opts3, err, sizeof(err)) == 0);
    char l3[512], a3[512];
    fmt_check(l3, sizeof(l3), out3, "/launch.cfg");
    fmt_check(a3, sizeof(a3), out3, "/autoconfig/Microsoft X-Box 360 pad.cfg");
    assert_absent_prefix(l3, "user_language");
    assert_absent_prefix(l3, "video_font_path");
    assert_line(l3, "input_enable_hotkey = \"nul\"");
    assert_absent_prefix(a3, "input_enable_hotkey_btn");

    assert(write_retroarch_input_cfg("GIZLET_INPUT_VERSION=2\n", out3, &opts3, err, sizeof(err)) != 0);
    RetroArchLaunchOpts bad_browse = {.browse_dir = "/bad\"dir", .gizlet_lang = NULL, .osd_font_path = NULL};
    assert(write_retroarch_input_cfg(GIZLET_DEFAULT_INPUT_SH, out3, &bad_browse, err, sizeof(err)) != 0);
    RetroArchLaunchOpts bad_font = {.browse_dir = "/run/content", .gizlet_lang = "zh-CN", .osd_font_path = "/bad\nfont.ttf"};
    assert(write_retroarch_input_cfg(GIZLET_DEFAULT_INPUT_SH, out3, &bad_font, err, sizeof(err)) != 0);

    assert(retroarch_lang_from_gizlet_env(NULL) == -1);
    assert(retroarch_lang_from_gizlet_env("") == -1);
    assert(retroarch_lang_from_gizlet_env("zh-CN") == 12);
    assert(retroarch_lang_from_gizlet_env("zh_CN.UTF-8") == 12);
    assert(retroarch_lang_from_gizlet_env("zh-TW") == 11);
    assert(retroarch_lang_from_gizlet_env("zh-HK") == 11);
    assert(retroarch_lang_from_gizlet_env("zh-Hant") == 11);
    assert(retroarch_lang_from_gizlet_env("ja-JP") == 1);
    assert(retroarch_lang_from_gizlet_env("ko-KR") == 10);
    assert(retroarch_lang_from_gizlet_env("ru-RU") == 9);
    assert(retroarch_lang_from_gizlet_env("en") == 0);
    assert(retroarch_lang_from_gizlet_env("january") == 0);

    char rm_cmd[600];
    assert(snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", work) < (int)sizeof(rm_cmd));
    assert(system(rm_cmd) == 0);
}

static void test_bios_staging(void) {
    assert(is_safe_bios_filename("scph5501.bin"));
    assert(is_safe_bios_filename("psxonpsp660.bin"));
    assert(is_safe_bios_filename("zh_font_bios.bin"));
    assert(!is_safe_bios_filename(""));
    assert(!is_safe_bios_filename("."));
    assert(!is_safe_bios_filename(".."));
    assert(!is_safe_bios_filename(".hidden.bin"));
    assert(!is_safe_bios_filename("sub/scph5501.bin"));
    assert(!is_safe_bios_filename("bad|name.bin"));
    assert(!is_safe_bios_filename("bad\"name.bin"));
    assert(!is_safe_bios_filename("auto"));
    assert(!is_safe_bios_filename("HLE"));

    char tmp_tmpl[] = "/tmp/psx-bios-test.XXXXXX";
    char *work = mkdtemp(tmp_tmpl);
    assert(work != NULL);

    char content_bios[512], save_sys[512], absent_bios[512], outside_file[512];
    fmt_check(content_bios, sizeof(content_bios), work, "/content_bios");
    fmt_check(save_sys, sizeof(save_sys), work, "/save_sys");
    fmt_check(absent_bios, sizeof(absent_bios), work, "/no_such_bios");
    fmt_check(outside_file, sizeof(outside_file), work, "/secret.txt");
    assert(mkdir(content_bios, 0755) == 0);
    assert(mkdir(save_sys, 0755) == 0);
    write_file_str(outside_file, "secret-outside");

    /* Missing content bios dir succeeds quietly. */
    assert(stage_content_bios(absent_bios, save_sys, content_bios) == 0);

    /* Seed content bios dir with valid files, a symlink escape, a subdir, and a dotfile. */
    char p_5501[512], p_zh[512], p_escape[512], p_subdir[512], p_dot[512];
    fmt_check(p_5501, sizeof(p_5501), content_bios, "/scph5501.bin");
    fmt_check(p_zh, sizeof(p_zh), content_bios, "/zh_font.bin");
    fmt_check(p_escape, sizeof(p_escape), content_bios, "/escape.bin");
    fmt_check(p_subdir, sizeof(p_subdir), content_bios, "/subdir");
    fmt_check(p_dot, sizeof(p_dot), content_bios, "/.DS_Store");
    write_file_str(p_5501, "pkg-5501");
    write_file_str(p_zh, "pkg-zh-font");
    assert(symlink(outside_file, p_escape) == 0);
    assert(mkdir(p_subdir, 0755) == 0);
    write_file_str(p_dot, "dot");

    /* User already placed their own scph5501.bin and a custom symlink in save_sys. */
    char u_5501[512], u_stale_managed[512], u_stale_user[512];
    fmt_check(u_5501, sizeof(u_5501), save_sys, "/scph5501.bin");
    fmt_check(u_stale_managed, sizeof(u_stale_managed), save_sys, "/removed_pkg.bin");
    fmt_check(u_stale_user, sizeof(u_stale_user), save_sys, "/user_link.bin");
    write_file_str(u_5501, "user-own-5501");
    char managed_target[512];
    fmt_check(managed_target, sizeof(managed_target), content_bios, "/removed_pkg.bin");
    assert(symlink(managed_target, u_stale_managed) == 0);
    assert(symlink("/nonexistent/user/bios.bin", u_stale_user) == 0);

    assert(stage_content_bios(content_bios, save_sys, content_bios) == 0);

    /* User's existing scph5501.bin must NOT be overwritten. */
    struct stat st;
    assert(lstat(u_5501, &st) == 0 && S_ISREG(st.st_mode));
    char *u_data = read_entire_file(u_5501);
    assert(strcmp(u_data, "user-own-5501") == 0);
    free(u_data);

    /* New zh_font.bin must be symlinked to content_bios/zh_font.bin. */
    char dst_zh[512], link_buf[PATH_MAX];
    fmt_check(dst_zh, sizeof(dst_zh), save_sys, "/zh_font.bin");
    assert(lstat(dst_zh, &st) == 0 && S_ISLNK(st.st_mode));
    ssize_t ln = readlink(dst_zh, link_buf, sizeof(link_buf) - 1);
    assert(ln > 0);
    link_buf[ln] = '\0';
    assert(strcmp(link_buf, p_zh) == 0);

    /* Symlink escape, subdir, and dotfile must NOT be staged. */
    char dst_escape[512], dst_subdir[512], dst_dot[512];
    fmt_check(dst_escape, sizeof(dst_escape), save_sys, "/escape.bin");
    fmt_check(dst_subdir, sizeof(dst_subdir), save_sys, "/subdir");
    fmt_check(dst_dot, sizeof(dst_dot), save_sys, "/.DS_Store");
    assert(lstat(dst_escape, &st) != 0 && errno == ENOENT);
    assert(lstat(dst_subdir, &st) != 0 && errno == ENOENT);
    assert(lstat(dst_dot, &st) != 0 && errno == ENOENT);

    /* Stale managed symlink removed; user's own dangling symlink preserved. */
    assert(lstat(u_stale_managed, &st) != 0 && errno == ENOENT);
    assert(lstat(u_stale_user, &st) == 0 && S_ISLNK(st.st_mode));

    /* If a previously staged BIOS file is replaced by a symlink, prune it on re-stage. */
    assert(unlink(p_zh) == 0);
    assert(symlink(outside_file, p_zh) == 0);
    assert(stage_content_bios(content_bios, save_sys, content_bios) == 0);
    assert(lstat(dst_zh, &st) != 0 && errno == ENOENT);

    /* Symlinked content_bios dir itself must be safely ignored via O_NOFOLLOW. */
    char sym_bios_dir[512], save_sys2[512];
    fmt_check(sym_bios_dir, sizeof(sym_bios_dir), work, "/sym_bios");
    fmt_check(save_sys2, sizeof(save_sys2), work, "/save_sys2");
    assert(symlink(content_bios, sym_bios_dir) == 0);
    assert(mkdir(save_sys2, 0755) == 0);
    assert(stage_content_bios(sym_bios_dir, save_sys2, "/run/content/bios") == 0);
    char dst_zh2[512];
    fmt_check(dst_zh2, sizeof(dst_zh2), save_sys2, "/zh_font.bin");
    assert(lstat(dst_zh2, &st) != 0 && errno == ENOENT);

    char rm_cmd[600];
    assert(snprintf(rm_cmd, sizeof(rm_cmd), "rm -rf '%s'", work) < (int)sizeof(rm_cmd));
    assert(system(rm_cmd) == 0);
}

int main(void) {
    test_cli_and_core_mapping();
    test_input_cfg();
    test_bios_staging();
    puts("test_runner: all unit tests passed");
    return 0;
}
