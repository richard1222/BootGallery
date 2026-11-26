#include "gallery.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* The bundled boots. Hashes verified against the files on disk at
 * packaging time (host test re-verifies). The Lily+Genesis RAF
 * (481e8345...) is deliberately NOT here: Rich rejected that
 * character outright. */
const BgEntry BG_ENTRIES[] = {
    { "miku_welcome", "Miku + Akeno - Welcome Saber", "miku_welcome.raf", "miku_welcome.bmp",
      "5394431f828ff5f9a6748c58ed46db45661dc90d46a9c025f33892e3c94f2ba1", 0 },
    { "miku_plain", "Miku + Akeno", "miku_plain.raf", "miku_plain.bmp",
      "f724aaa8dd580b4c735e9142334f8c9a2dce3bf444adee362b098e09d8b7df90", 0 },
    { "lily_akeno", "Lily + Akeno", "lily_akeno.raf", "lily_akeno.bmp",
      "418581d326e0e167c3b6cf2f1fd721d60627e2b3741c756c2962c3d0cf44f0c1", 0 },
    { "saber_rias", "Saber + Rias (Original)", "saber_rias.raf", "saber_rias.bmp",
      "63ca8a28ab77681e99663ece08b9318db020942dcd1531b117f20c5d231b644a", 0 },
    { "stock", "Stock Sony Coldboot", "stock.raf", "stock.bmp",
      "6b08a53da5e2388985e616c53deaff7cce7ab16982b4fe31c9985b745e217a68", 1 },
};
const int BG_ENTRY_COUNT = (int)(sizeof(BG_ENTRIES) / sizeof(BG_ENTRIES[0]));

static int g_fault = 0;
void bg_debug_set_fault(int fault) { g_fault = fault; }

static void set_err(char *err, size_t errlen, const char *msg) {
    if (err && errlen) snprintf(err, errlen, "%s", msg);
}

static void join_path(char *out, size_t outlen, const char *dir, const char *file) {
    snprintf(out, outlen, "%s/%s", dir, file);
}

int bg_file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int bg_sha256_file(const char *path, char out_hex[65]) {
    FILE *f = fopen(path, "rb");
    BG_SHA256_CTX ctx;
    uint8_t buf[8192], hash[32];
    size_t n;
    if (!f) return -1;
    bg_sha256_init(&ctx);
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        bg_sha256_update(&ctx, buf, n);
    if (ferror(f)) { fclose(f); return -1; }
    fclose(f);
    bg_sha256_final(&ctx, hash);
    bg_sha256_hex(hash, out_hex);
    return 0;
}

int bg_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    FILE *out;
    uint8_t buf[8192];
    size_t n;
    int bad = 0;
    if (!in) return -1;
    out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { bad = 1; break; }
    }
    if (ferror(in)) bad = 1;
    if (fflush(out) != 0) bad = 1;
    if (fclose(out) != 0) bad = 1;
    fclose(in);
    if (bad) { remove(dst); return -1; }
    return 0;
}

int bg_identify_file(const char *path, char out_hex[65]) {
    char hex[65];
    int i;
    if (bg_sha256_file(path, hex) != 0) return -1;
    if (out_hex) memcpy(out_hex, hex, 65);
    for (i = 0; i < BG_ENTRY_COUNT; i++)
        if (strcmp(hex, BG_ENTRIES[i].sha256) == 0) return i;
    return -1;
}

static int write_text_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fputs(text, f);
    if (fclose(f) != 0) return -1;
    return 0;
}

static int read_text_file(const char *path, char *out, size_t outlen) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return -1;
    n = fread(out, 1, outlen - 1, f);
    fclose(f);
    out[n] = 0;
    /* trim trailing whitespace/newlines */
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' '))
        out[--n] = 0;
    return 0;
}

/* Copy src -> dst and prove dst hashes to expect_hex. */
static int copy_and_verify(const char *src, const char *dst, const char *expect_hex) {
    char hex[65];
    if (bg_copy_file(src, dst) != 0) return -1;
    if (bg_sha256_file(dst, hex) != 0) return -1;
    return strcmp(hex, expect_hex) == 0 ? 0 : -1;
}

/* Back up the current flash file to backup_dir/<raf_name> plus a
 * .sha sidecar, verified against the hash the flash file had when
 * read. raf_name includes the .raf extension. */
static int make_backup(const char *flash_path, const char *backup_dir,
                       const char *raf_name, const char *flash_hex) {
    char dst[1024], sidecar[1024];
    size_t len;
    join_path(dst, sizeof(dst), backup_dir, raf_name);
    if (copy_and_verify(flash_path, dst, flash_hex) != 0) return -1;
    snprintf(sidecar, sizeof(sidecar), "%s", dst);
    len = strlen(sidecar);
    if (len >= 4) memcpy(sidecar + len - 3, "sha", 3);
    return write_text_file(sidecar, flash_hex);
}

/* Restore backup_dir/previous.raf onto the flash and verify it. */
static int restore_from_backup(const char *flash_path, const char *backup_dir,
                               const char *backup_hex) {
    char src[1024], hex[65];
    join_path(src, sizeof(src), backup_dir, "previous.raf");
    if (bg_copy_file(src, flash_path) != 0) return -1;
    if (bg_sha256_file(flash_path, hex) != 0) return -1;
    return strcmp(hex, backup_hex) == 0 ? 0 : -1;
}

static void fault_flip_byte(const char *path) {
    FILE *f = fopen(path, "r+b");
    int c;
    if (!f) return;
    c = fgetc(f);
    if (c != EOF) {
        fseek(f, 0, SEEK_SET);
        fputc(c ^ 0xff, f);
    }
    fclose(f);
}

int bg_install(const char *gallery_dir, int index, const char *flash_path,
               const char *backup_dir, char *err, size_t errlen) {
    const BgEntry *e;
    char src[1024], src_hex[65], cur_hex[65], hex[65];
    if (index < 0 || index >= BG_ENTRY_COUNT) {
        set_err(err, errlen, "bad gallery entry");
        return BG_ERR_IO;
    }
    e = &BG_ENTRIES[index];
    join_path(src, sizeof(src), gallery_dir, e->raf_file);

    /* 1. Wrong-RAF guard: the bundled file must hash to the allowlist
     * entry before anything else happens. */
    if (bg_sha256_file(src, src_hex) != 0) {
        set_err(err, errlen, "bundled RAF unreadable");
        return BG_ERR_IO;
    }
    if (strcmp(src_hex, e->sha256) != 0) {
        set_err(err, errlen, "bundled RAF does not match its expected hash - refusing to write");
        return BG_ERR_NOT_ALLOWED;
    }

    /* 2. The live boot must be readable; fail closed otherwise. */
    if (bg_sha256_file(flash_path, cur_hex) != 0) {
        set_err(err, errlen, "current coldboot.raf is not readable (dev_blind not mounted?) - nothing written");
        return BG_ERR_NO_FLASH;
    }

    /* 3. Backup first, verified. No backup, no write. */
    mkdir(backup_dir, 0777);
    if (make_backup(flash_path, backup_dir, "previous.raf", cur_hex) != 0) {
        set_err(err, errlen, "could not back up the current boot - nothing written");
        return BG_ERR_BACKUP;
    }

    /* 4. Write the new boot. */
    if (bg_copy_file(src, flash_path) != 0) {
        if (restore_from_backup(flash_path, backup_dir, cur_hex) == 0) {
            set_err(err, errlen, "write failed midway - previous boot restored and verified");
            return BG_ERR_COPY_RESTORED;
        }
        set_err(err, errlen, "write failed AND restore failed - check flash before rebooting");
        return BG_ERR_VERIFY_FATAL;
    }
    if (g_fault == 1) fault_flip_byte(flash_path);

    /* 5. Verify by readback hash; auto-restore on mismatch. */
    if (bg_sha256_file(flash_path, hex) != 0 || strcmp(hex, e->sha256) != 0) {
        if (restore_from_backup(flash_path, backup_dir, cur_hex) == 0) {
            set_err(err, errlen, "written file failed verification - previous boot restored and verified");
            return BG_ERR_VERIFY_RESTORED;
        }
        set_err(err, errlen, "written file failed verification AND restore failed - check flash before rebooting");
        return BG_ERR_VERIFY_FATAL;
    }
    return BG_OK;
}

int bg_restore_previous(const char *flash_path, const char *backup_dir,
                        char *err, size_t errlen) {
    char bak[1024], sidecar[1024], expect[65], bak_hex[65], cur_hex[65], hex[65];
    join_path(bak, sizeof(bak), backup_dir, "previous.raf");
    join_path(sidecar, sizeof(sidecar), backup_dir, "previous.sha");

    if (!bg_file_exists(bak)) {
        set_err(err, errlen, "no previous boot has been backed up yet");
        return BG_ERR_NO_BACKUP;
    }
    /* The backup must still be exactly what was recorded. */
    if (read_text_file(sidecar, expect, sizeof(expect)) != 0 ||
        bg_sha256_file(bak, bak_hex) != 0 || strcmp(bak_hex, expect) != 0) {
        set_err(err, errlen, "the saved previous boot is missing or damaged - refusing to write it");
        return BG_ERR_BACKUP_CORRUPT;
    }
    if (bg_sha256_file(flash_path, cur_hex) != 0) {
        set_err(err, errlen, "current coldboot.raf is not readable (dev_blind not mounted?) - nothing written");
        return BG_ERR_NO_FLASH;
    }
    /* Keep a rollback of what's live now before overwriting it. */
    if (make_backup(flash_path, backup_dir, "pre_restore.raf", cur_hex) != 0) {
        set_err(err, errlen, "could not back up the current boot - nothing written");
        return BG_ERR_BACKUP;
    }
    if (copy_and_verify(bak, flash_path, expect) != 0) {
        char pre[1024];
        join_path(pre, sizeof(pre), backup_dir, "pre_restore.raf");
        if (copy_and_verify(pre, flash_path, cur_hex) == 0) {
            set_err(err, errlen, "restore failed verification - current boot put back and verified");
            return BG_ERR_VERIFY_RESTORED;
        }
        set_err(err, errlen, "restore failed AND rollback failed - check flash before rebooting");
        return BG_ERR_VERIFY_FATAL;
    }
    (void)hex;
    /* Toggle: what was live before the restore becomes the previous. */
    {
        char pre[1024], presha[1024], newsha[1024];
        join_path(pre, sizeof(pre), backup_dir, "pre_restore.raf");
        join_path(presha, sizeof(presha), backup_dir, "pre_restore.sha");
        join_path(newsha, sizeof(newsha), backup_dir, "previous.sha");
        remove(bak);
        rename(pre, bak);
        remove(newsha);
        rename(presha, newsha);
    }
    return BG_OK;
}
