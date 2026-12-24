#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif

#include "bios_stage.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool is_safe_bios_filename(const char *name) {
    if (!name || !name[0]) return false;
    if (name[0] == '.') return false;
    if (strcmp(name, "auto") == 0 || strcmp(name, "HLE") == 0) return false;
    size_t len = 0;
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '\\' || c == ':' || c == '|' || c == '"' ||
            c < 0x20 || c == 0x7f) {
            return false;
        }
        len++;
        if (len >= 256) return false;
    }
    return true;
}

static void prune_stale_managed_symlinks(int sys_fd, int bios_fd,
                                         const char *prefix, size_t prefix_len) {
    int dup_fd = dup(sys_fd);
    if (dup_fd < 0) return;
    DIR *dir = fdopendir(dup_fd);
    if (!dir) {
        close(dup_fd);
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        const char *name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;

        struct stat lst;
        if (fstatat(sys_fd, name, &lst, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (!S_ISLNK(lst.st_mode)) continue;

        char target[PATH_MAX];
        ssize_t n = readlinkat(sys_fd, name, target, sizeof(target) - 1);
        if (n <= 0 || (size_t)n >= sizeof(target)) continue;
        target[n] = '\0';

        if ((size_t)n <= prefix_len + 1 ||
            strncmp(target, prefix, prefix_len) != 0 ||
            target[prefix_len] != '/') {
            continue;
        }

        const char *tail = target + prefix_len + 1;
        bool valid_source = false;
        if (bios_fd >= 0 && is_safe_bios_filename(tail)) {
            struct stat src_st;
            if (fstatat(bios_fd, tail, &src_st, AT_SYMLINK_NOFOLLOW) == 0 &&
                S_ISREG(src_st.st_mode)) {
                valid_source = true;
            }
        }
        if (!valid_source) {
            (void)unlinkat(sys_fd, name, 0);
        }
    }
    closedir(dir);
}

int stage_content_bios(const char *content_bios_dir,
                       const char *save_system_dir,
                       const char *symlink_target_prefix) {
    if (!content_bios_dir || !save_system_dir || !symlink_target_prefix) {
        errno = EINVAL;
        return -1;
    }
    size_t prefix_len = strlen(symlink_target_prefix);
    if (prefix_len == 0 || symlink_target_prefix[0] != '/' ||
        symlink_target_prefix[prefix_len - 1] == '/') {
        errno = EINVAL;
        return -1;
    }

    int sys_fd = open(save_system_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (sys_fd < 0) {
        return -1;
    }

    int bios_fd = open(content_bios_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int bios_err = (bios_fd < 0) ? errno : 0;

    prune_stale_managed_symlinks(sys_fd, bios_fd, symlink_target_prefix, prefix_len);

    if (bios_fd < 0) {
        close(sys_fd);
        if (bios_err == ENOENT || bios_err == ENOTDIR || bios_err == ELOOP || bios_err == EACCES) {
            return 0;
        }
        errno = bios_err;
        return -1;
    }

    DIR *bios_dir = fdopendir(bios_fd);
    if (!bios_dir) {
        int saved = errno;
        close(bios_fd);
        close(sys_fd);
        errno = saved;
        return -1;
    }

    struct dirent *ent;
    while ((ent = readdir(bios_dir)) != NULL) {
        const char *name = ent->d_name;
        if (!is_safe_bios_filename(name)) continue;

        struct stat src_st;
        if (fstatat(bios_fd, name, &src_st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (!S_ISREG(src_st.st_mode)) continue;

        struct stat dst_st;
        if (fstatat(sys_fd, name, &dst_st, AT_SYMLINK_NOFOLLOW) == 0) {
            /* Preserve existing user-supplied file or symlink in /save/system. */
            continue;
        }
        if (errno != ENOENT) continue;

        char link_target[PATH_MAX];
        int written = snprintf(link_target, sizeof(link_target), "%s/%s",
                               symlink_target_prefix, name);
        if (written < 0 || (size_t)written >= sizeof(link_target)) continue;

        if (symlinkat(link_target, sys_fd, name) != 0 && errno != EEXIST) {
            /* Best-effort: continue staging other BIOS files without aborting boot. */
            continue;
        }
    }

    closedir(bios_dir);
    close(sys_fd);
    return 0;
}
