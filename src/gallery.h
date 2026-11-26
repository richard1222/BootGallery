#ifndef BG_GALLERY_H
#define BG_GALLERY_H
#include <stddef.h>

/* Boot Gallery core logic: the bundled-RAF allowlist and the
 * backup-first / verify-after flash install engine. Pure stdio so it
 * is host-testable; paths are parameters (the PS3 front-end passes
 * the real /dev_blind path, the host tests pass temp dirs). */

typedef struct {
    const char *id;
    const char *name;
    const char *raf_file;     /* file name inside the gallery dir */
    const char *preview_file; /* file name inside the gallery dir */
    const char *sha256;       /* allowlist hash, lowercase hex */
    int is_stock;
} BgEntry;

extern const BgEntry BG_ENTRIES[];
extern const int BG_ENTRY_COUNT;

enum {
    BG_OK = 0,
    BG_ERR_IO = -1,              /* generic read/write failure */
    BG_ERR_NOT_ALLOWED = -2,     /* source hash != allowlist (wrong/corrupt RAF) */
    BG_ERR_NO_FLASH = -3,        /* live coldboot unreadable: fail closed */
    BG_ERR_BACKUP = -4,          /* backup copy/verify failed: nothing written */
    BG_ERR_COPY_RESTORED = -5,   /* write failed; previous boot restored + verified */
    BG_ERR_VERIFY_RESTORED = -6, /* post-write hash mismatch; backup restored + verified */
    BG_ERR_VERIFY_FATAL = -7,    /* verify failed AND restore failed: flash state unknown */
    BG_ERR_NO_BACKUP = -8,       /* restore requested but no backup exists */
    BG_ERR_BACKUP_CORRUPT = -9   /* backup no longer matches its recorded hash */
};

/* SHA-256 of a whole file as lowercase hex. 0 on success. */
int bg_sha256_file(const char *path, char out_hex[65]);
/* Streaming copy; 0 only if every byte landed and both files closed clean. */
int bg_copy_file(const char *src, const char *dst);
int bg_file_exists(const char *path);
/* Index of the gallery entry whose hash matches the file, or -1.
 * If out_hex is non-NULL it receives the file's hash either way. */
int bg_identify_file(const char *path, char out_hex[65]);

/* Install gallery entry `index`: verifies the bundled RAF against the
 * allowlist, backs up the current flash file into backup_dir
 * (previous.raf + previous.sha, hash-verified), writes the RAF, and
 * verifies by readback hash. Any failure after the backup restores
 * the backup and verifies the restore. */
int bg_install(const char *gallery_dir, int index, const char *flash_path,
               const char *backup_dir, char *err, size_t errlen);

/* Restore the boot backed up in backup_dir. The backup is checked
 * against its recorded hash first; the current flash is itself backed
 * up (pre_restore.raf) before the write, and becomes the new
 * "previous" on success, so Restore Previous toggles. */
int bg_restore_previous(const char *flash_path, const char *backup_dir,
                        char *err, size_t errlen);

/* Host-test fault injection only: 1 = flip one byte of the flash file
 * after the install copy, before the readback verify. Never set by
 * the PS3 front-end. */
void bg_debug_set_fault(int fault);

#endif
