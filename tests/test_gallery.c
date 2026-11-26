/* Host tests for Boot Gallery core logic (gallery.c + sha256.c).
 * Usage: test_gallery <gallery_dir_with_bundled_rafs_and_previews> */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#include "gallery.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("ok   %s\n", msg); } \
    else { printf("FAIL %s\n", msg); failures++; } \
} while (0)

static const char *GENESIS_SHA =
    "481e8345669529ce8a44ce921c5b728b5519112ca1f1da321bf84d28d69edb85";

static void write_file(const char *path, const char *data) {
    FILE *f = fopen(path, "wb");
    fputs(data, f);
    fclose(f);
}

static void flip_byte(const char *path) {
    FILE *f = fopen(path, "r+b");
    int c = fgetc(f);
    fseek(f, 0, SEEK_SET);
    fputc(c ^ 0xff, f);
    fclose(f);
}

static void path_join(char *out, size_t n, const char *a, const char *b) {
    snprintf(out, n, "%s/%s", a, b);
}

int main(int argc, char **argv) {
    const char *gallery;
    char tmp[256], flash[512], bakdir[512], p[512], hex[65], hex2[65], err[256];
    int i, rc;

    if (argc < 2) { printf("usage: test_gallery <gallery_dir>\n"); return 2; }
    gallery = argv[1];

    /* --- SHA-256 known vectors (via a temp file) --- */
    snprintf(tmp, sizeof(tmp), "/tmp/bgtestXXXXXX");
    {
        int fd = mkstemp(tmp);
        if (fd < 0) { printf("mkstemp failed\n"); return 2; }
        close(fd);
    }
    write_file(tmp, "abc");
    rc = bg_sha256_file(tmp, hex);
    CHECK(rc == 0 && strcmp(hex,
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
        "sha256(\"abc\") vector");
    write_file(tmp, "");
    rc = bg_sha256_file(tmp, hex);
    CHECK(rc == 0 && strcmp(hex,
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0,
        "sha256(\"\") vector");

    /* --- allowlist table sanity --- */
    CHECK(BG_ENTRY_COUNT == 5, "exactly 5 gallery entries");
    {
        int stock = 0, genesis = 0, dup = 0;
        for (i = 0; i < BG_ENTRY_COUNT; i++) {
            int j;
            if (BG_ENTRIES[i].is_stock) stock++;
            if (strcmp(BG_ENTRIES[i].sha256, GENESIS_SHA) == 0) genesis++;
            for (j = i + 1; j < BG_ENTRY_COUNT; j++)
                if (strcmp(BG_ENTRIES[i].id, BG_ENTRIES[j].id) == 0) dup = 1;
        }
        CHECK(stock == 1, "exactly one stock entry");
        CHECK(!genesis, "Lily+Genesis RAF is NOT in the allowlist");
        CHECK(!dup, "entry ids unique");
    }

    /* --- bundled files round-trip: hash + preview dims --- */
    for (i = 0; i < BG_ENTRY_COUNT; i++) {
        char msg[128];
        path_join(p, sizeof(p), gallery, BG_ENTRIES[i].raf_file);
        rc = bg_sha256_file(p, hex);
        snprintf(msg, sizeof(msg), "bundled %s matches allowlist hash", BG_ENTRIES[i].raf_file);
        CHECK(rc == 0 && strcmp(hex, BG_ENTRIES[i].sha256) == 0, msg);
        CHECK(bg_identify_file(p, NULL) == i, "identify_file finds the entry");
        path_join(p, sizeof(p), gallery, BG_ENTRIES[i].preview_file);
        {
            FILE *f = fopen(p, "rb");
            unsigned char hdr[26];
            long w = 0, h = 0;
            int got = 0;
            if (f) {
                got = (int)fread(hdr, 1, 26, f);
                fclose(f);
                if (got == 26 && hdr[0] == 'B' && hdr[1] == 'M') {
                    w = hdr[18] | (hdr[19] << 8) | (hdr[20] << 16) | ((long)hdr[21] << 24);
                    h = hdr[22] | (hdr[23] << 8) | (hdr[24] << 16) | ((long)hdr[25] << 24);
                    if (h < 0) h = -h;
                }
            }
            snprintf(msg, sizeof(msg), "preview %s is a 1280x720 BMP", BG_ENTRIES[i].preview_file);
            CHECK(w == 1280 && h == 720, msg);
        }
    }

    /* --- install / backup / verify in a temp sandbox --- */
    {
        char base[256];
        snprintf(base, sizeof(base), "/tmp/bgsandXXXXXX");
        if (!mkdtemp(base)) { printf("mkdtemp failed\n"); return 2; }
        path_join(flash, sizeof(flash), base, "coldboot.raf");
        path_join(bakdir, sizeof(bakdir), base, "backup");
        mkdir(bakdir, 0777);

        /* restore with no backup yet */
        rc = bg_restore_previous(flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_ERR_NO_BACKUP, "restore with no backup -> BG_ERR_NO_BACKUP");

        /* install with missing flash fails closed */
        rc = bg_install(gallery, 0, flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_ERR_NO_FLASH, "install with unreadable flash -> BG_ERR_NO_FLASH");

        write_file(flash, "ORIGINAL-BOOT-SENTINEL");
        bg_sha256_file(flash, hex);   /* sentinel hash */

        rc = bg_install(gallery, 0, flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_OK, "install entry 0 succeeds");
        bg_sha256_file(flash, hex2);
        CHECK(strcmp(hex2, BG_ENTRIES[0].sha256) == 0, "flash now hashes to entry 0");
        path_join(p, sizeof(p), bakdir, "previous.raf");
        bg_sha256_file(p, hex2);
        CHECK(strcmp(hex2, hex) == 0, "backup holds the sentinel boot");
        path_join(p, sizeof(p), bakdir, "previous.sha");
        {
            FILE *f = fopen(p, "rb");
            char buf[80] = { 0 };
            if (f) { (void)!fread(buf, 1, 64, f); fclose(f); }
            CHECK(strncmp(buf, hex, 64) == 0, "backup sidecar records the sentinel hash");
        }

        /* install entry 2, then restore-previous toggles */
        rc = bg_install(gallery, 2, flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_OK, "install entry 2 succeeds");
        rc = bg_restore_previous(flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_OK, "restore previous succeeds");
        bg_sha256_file(flash, hex2);
        CHECK(strcmp(hex2, BG_ENTRIES[0].sha256) == 0, "restore brought back entry 0");
        rc = bg_restore_previous(flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_OK, "second restore succeeds (toggle)");
        bg_sha256_file(flash, hex2);
        CHECK(strcmp(hex2, BG_ENTRIES[2].sha256) == 0, "toggle restore brought back entry 2");

        /* corrupted backup is refused, flash untouched */
        path_join(p, sizeof(p), bakdir, "previous.raf");
        flip_byte(p);
        rc = bg_restore_previous(flash, bakdir, err, sizeof(err));
        CHECK(rc == BG_ERR_BACKUP_CORRUPT, "corrupted backup -> BG_ERR_BACKUP_CORRUPT");
        bg_sha256_file(flash, hex2);
        CHECK(strcmp(hex2, BG_ENTRIES[2].sha256) == 0, "flash untouched after corrupt-backup refusal");

        /* fault injection: post-copy corruption -> verify fails -> auto-restore */
        bg_debug_set_fault(1);
        rc = bg_install(gallery, 1, flash, bakdir, err, sizeof(err));
        bg_debug_set_fault(0);
        CHECK(rc == BG_ERR_VERIFY_RESTORED, "corrupted write -> BG_ERR_VERIFY_RESTORED");
        bg_sha256_file(flash, hex2);
        CHECK(strcmp(hex2, BG_ENTRIES[2].sha256) == 0, "auto-restore put entry 2 back, verified");
    }

    /* --- wrong-RAF guard: tampered bundled file is refused --- */
    {
        char gdir[256], srcp[512], dstp[512];
        snprintf(gdir, sizeof(gdir), "/tmp/bggalXXXXXX");
        if (!mkdtemp(gdir)) { printf("mkdtemp failed\n"); return 2; }
        for (i = 0; i < BG_ENTRY_COUNT; i++) {
            path_join(srcp, sizeof(srcp), gallery, BG_ENTRIES[i].raf_file);
            path_join(dstp, sizeof(dstp), gdir, BG_ENTRIES[i].raf_file);
            bg_copy_file(srcp, dstp);
        }
        path_join(dstp, sizeof(dstp), gdir, BG_ENTRIES[3].raf_file);
        flip_byte(dstp);
        {
            char base2[256];
            snprintf(base2, sizeof(base2), "/tmp/bgsand2XXXXXX");
            if (!mkdtemp(base2)) { printf("mkdtemp failed\n"); return 2; }
            path_join(flash, sizeof(flash), base2, "coldboot.raf");
            path_join(bakdir, sizeof(bakdir), base2, "backup");
            mkdir(bakdir, 0777);
            write_file(flash, "KEEP-ME");
            bg_sha256_file(flash, hex);
            rc = bg_install(gdir, 3, flash, bakdir, err, sizeof(err));
            CHECK(rc == BG_ERR_NOT_ALLOWED, "tampered RAF -> BG_ERR_NOT_ALLOWED");
            bg_sha256_file(flash, hex2);
            CHECK(strcmp(hex2, hex) == 0, "flash untouched after wrong-RAF refusal");
        }
    }

    printf(failures ? "\n%d FAILURES\n" : "\nALL TESTS PASSED\n", failures);
    return failures ? 1 : 0;
}
