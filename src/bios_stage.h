#ifndef GIZLET_PSX_BIOS_STAGE_H
#define GIZLET_PSX_BIOS_STAGE_H

#include <stdbool.h>

/*
 * Validates a single-segment BIOS filename suitable for staging into
 * /save/system (rejects '.', '..', hidden dotfiles, path separators,
 * control characters, and pcsx_rearmed reserved values).
 */
bool is_safe_bios_filename(const char *name);

/*
 * Safely stages read-only BIOS files (e.g. custom Chinese-font BIOS files)
 * from content_bios_dir (such as /run/content/bios) into save_system_dir
 * (such as /save/system) as symlinks pointing to <symlink_target_prefix>/<name>.
 *
 * Security & persistence guarantees:
 * - Opens content_bios_dir and save_system_dir with O_DIRECTORY | O_NOFOLLOW.
 * - Accepts only regular files (S_ISREG via AT_SYMLINK_NOFOLLOW) inside
 *   content_bios_dir; skips symlinks, subdirectories, and special files.
 * - Never overwrites any existing file or symlink in save_system_dir so
 *   user-supplied BIOS files in /save/system always take precedence.
 * - Cleans up dangling symlinks in save_system_dir only when their target
 *   lies under <symlink_target_prefix>/ (leaving user files/symlinks untouched).
 *
 * Returns 0 on success (including when content_bios_dir is absent), -1 on error.
 */
int stage_content_bios(const char *content_bios_dir,
                       const char *save_system_dir,
                       const char *symlink_target_prefix);

#endif
