#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

struct retro_system_info {
    const char *library_name;
    const char *library_version;
    const char *valid_extensions;
    bool need_fullpath;
    bool block_extract;
};

typedef void (*retro_get_system_info_fn)(struct retro_system_info *info);

static bool has_ext(const char *exts, const char *needle) {
    if (!exts) return false;
    size_t nlen = strlen(needle);
    const char *p = exts;
    while (*p) {
        const char *bar = strchr(p, '|');
        size_t len = bar ? (size_t)(bar - p) : strlen(p);
        if (len == nlen && strncmp(p, needle, nlen) == 0) return true;
        if (!bar) break;
        p = bar + 1;
    }
    return false;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <libretro_core.so>\n", argv[0]);
        return 2;
    }
    void *handle = dlopen(argv[1], RTLD_NOW);
    if (!handle) {
        fprintf(stderr, "dlopen(%s) failed: %s\n", argv[1], dlerror());
        return 1;
    }

    static const char *const REQUIRED_SYMS[] = {
        "retro_init",
        "retro_deinit",
        "retro_get_system_info",
        "retro_get_system_av_info",
        "retro_load_game",
        "retro_run",
    };
    for (size_t i = 0; i < sizeof(REQUIRED_SYMS) / sizeof(REQUIRED_SYMS[0]); i++) {
        if (!dlsym(handle, REQUIRED_SYMS[i])) {
            fprintf(stderr, "missing exported symbol %s: %s\n", REQUIRED_SYMS[i], dlerror());
            dlclose(handle);
            return 1;
        }
    }

    retro_get_system_info_fn get_info = NULL;
    *(void **)(&get_info) = dlsym(handle, "retro_get_system_info");
    struct retro_system_info info;
    memset(&info, 0, sizeof(info));
    get_info(&info);

    printf("library_name=%s\n", info.library_name ? info.library_name : "");
    printf("library_version=%s\n", info.library_version ? info.library_version : "");
    printf("valid_extensions=%s\n", info.valid_extensions ? info.valid_extensions : "");
    printf("need_fullpath=%d\n", info.need_fullpath ? 1 : 0);

    static const char *const REQUIRED_EXTS[] = {
        "chd", "pbp", "cue", "bin", "m3u", "iso", "img", "exe",
    };
    for (size_t i = 0; i < sizeof(REQUIRED_EXTS) / sizeof(REQUIRED_EXTS[0]); i++) {
        if (!has_ext(info.valid_extensions, REQUIRED_EXTS[i])) {
            fprintf(stderr, "valid_extensions missing '%s' (got: %s)\n",
                    REQUIRED_EXTS[i], info.valid_extensions ? info.valid_extensions : "");
            dlclose(handle);
            return 1;
        }
    }

    dlclose(handle);
    return 0;
}
