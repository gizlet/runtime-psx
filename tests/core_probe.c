#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct retro_system_info {
    const char *library_name;
    const char *library_version;
    const char *valid_extensions;
    bool need_fullpath;
    bool block_extract;
};

typedef void (*retro_get_system_info_fn)(struct retro_system_info *info);
typedef int (*snd_dlpath_fn)(char *path, size_t path_len, const char *name);
typedef void *(*snd_dlopen_fn)(const char *file, int mode, char *errbuf, size_t errbuflen);
typedef int (*snd_dlclose_fn)(void *handle);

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

static int probe_alsa_plugin(const char *plugin_name, const char *expected_path) {
    void *alsa = dlopen("libasound.so.2", RTLD_NOW);
    if (!alsa) {
        fprintf(stderr, "dlopen(libasound.so.2) failed: %s\n", dlerror());
        return 1;
    }

    snd_dlpath_fn dlpath_fn = NULL;
    snd_dlopen_fn dlopen_fn = NULL;
    snd_dlclose_fn dlclose_fn = NULL;
    *(void **)(&dlpath_fn) = dlsym(alsa, "snd_dlpath");
    *(void **)(&dlopen_fn) = dlsym(alsa, "snd_dlopen");
    *(void **)(&dlclose_fn) = dlsym(alsa, "snd_dlclose");
    if (!dlpath_fn || !dlopen_fn || !dlclose_fn) {
        fprintf(stderr, "libasound.so.2 missing snd_dlpath/snd_dlopen/snd_dlclose\n");
        dlclose(alsa);
        return 1;
    }

    char resolved[1024];
    memset(resolved, 0, sizeof(resolved));
    if (dlpath_fn(resolved, sizeof(resolved), plugin_name) != 0) {
        fprintf(stderr, "snd_dlpath(%s) failed\n", plugin_name);
        dlclose(alsa);
        return 1;
    }
    printf("alsa_plugin_resolved=%s\n", resolved);
    if (strcmp(resolved, expected_path) != 0) {
        fprintf(stderr, "snd_dlpath mismatch: got '%s', expected '%s'\n", resolved, expected_path);
        dlclose(alsa);
        return 1;
    }

    char errbuf[512];
    memset(errbuf, 0, sizeof(errbuf));
    void *plugin = dlopen_fn(plugin_name, RTLD_NOW, errbuf, sizeof(errbuf));
    if (!plugin) {
        fprintf(stderr, "snd_dlopen(%s) failed: %s\n", plugin_name, errbuf);
        dlclose(alsa);
        return 1;
    }
    printf("alsa_plugin_loaded=1\n");
    dlclose_fn(plugin);
    dlclose(alsa);
    return 0;
}

static int probe_unix_sock(const char *sock_path) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(sock_path) >= sizeof(addr.sun_path)) {
        fprintf(stderr, "socket path too long: %s\n", sock_path);
        close(fd);
        return 1;
    }
    strcpy(addr.sun_path, sock_path);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        perror("connect");
        close(fd);
        return 1;
    }
    printf("unix_sock_connected=1\n");
    close(fd);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && strcmp(argv[1], "--alsa-plugin") == 0) {
        return probe_alsa_plugin(argv[2], argv[3]);
    }
    if (argc == 3 && strcmp(argv[1], "--unix-sock") == 0) {
        return probe_unix_sock(argv[2]);
    }
    if (argc != 2) {
        fprintf(stderr, "usage: %s <libretro_core.so>\n"
                        "       %s --alsa-plugin <plugin.so> <expected_path>\n",
                argv[0], argv[0]);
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
