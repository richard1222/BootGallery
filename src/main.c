/* Boot Gallery - coldboot boot screen gallery for PS3, by Richard (Saber).
 *
 * Browse the bundled boot screens with full previews, install one in
 * a single click (dev_blind mount, backup-first, hash-verified
 * write, auto-restore on any failure), or restore the previous boot
 * / the factory stock boot.
 *
 * Rendering: Neon Lounge's display stack (native RSX flip of a
 * 1280x720 SDL canvas) and its ui.c primitives, reused unchanged.
 * All flash logic lives in gallery.c and is host-tested.
 */
#include <SDL.h>
#include <io/pad.h>
#include <sysutil/sysutil.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "ui.h"
#include "gallery.h"
#include "flash.h"
#include "runtime_ps3.h"
#include "version.h"

#define ASSETS "/dev_hdd0/game/BGAL00001/USRDIR/"
#define GALLERY_DIR ASSETS "gallery"
#define BACKUP_DIR ASSETS "backup"

#define COL_BG        0x0a0c10
#define COL_PANEL     0x171c26
#define COL_PANEL2    0x11151c
#define COL_EDGE      0x2e3646
#define COL_BTN       0x232b38
#define COL_BTN_EDGE  0x46536b
#define COL_TEXT      0xe9eef5
#define COL_DIM       0x8b96a5
#define COL_FAINT     0x565f6d
#define COL_ACCENT    0x58a6ff
#define COL_ON_ACCENT 0x0a0c10
#define COL_GOOD      0x4cc38a
#define COL_BAD       0xe5534b

/* merged pad button bits */
#define B_UP     (1u << 0)
#define B_DOWN   (1u << 1)
#define B_LEFT   (1u << 2)
#define B_RIGHT  (1u << 3)
#define B_CROSS  (1u << 4)
#define B_CIRCLE (1u << 5)
#define B_TRI    (1u << 6)
#define B_SQUARE (1u << 7)
#define B_START  (1u << 8)
#define B_SELECT (1u << 9)

enum { ST_BROWSE, ST_CONFIRM, ST_RESULT };
enum { OP_NONE, OP_INSTALL, OP_RESTORE_PREV, OP_RESTORE_STOCK };

static FILE *g_log;
static int g_flash_ok;
static int g_live_index = -1;      /* gallery entry matching live flash, or -1 */
static char g_live_hex[65];
static int g_entry_ok[64];
static int g_sel;
static int g_state = ST_BROWSE;
static int g_pending_op = OP_NONE;
static char g_result[256];
static int g_result_good;
static SDL_Surface *g_preview;
static int g_preview_for = -1;
static Uint32 g_exit_hold_since;

static void bg_logf(const char *fmt, ...) {
    char line[512];
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fputs(line, g_log);
    fputc('\n', g_log);
    fflush(g_log);
}

static void refresh_live(void) {
    g_live_index = -1;
    g_live_hex[0] = 0;
    if (!g_flash_ok) return;
    g_live_index = bg_identify_file(BG_FLASH_PATH, g_live_hex);
    bg_logf("live boot hash %.12s -> entry %d", g_live_hex, g_live_index);
}

static uint32_t read_pad_mask(void) {
    uint32_t m = 0;
    int p;
    for (p = 0; p < 4; p++) {
        padData d;
        memset(&d, 0, sizeof(d));
        /* ioPadGetData zero-fills when nothing changed (len == 0):
         * only a successful read with data counts. */
        if (ioPadGetData((u32)p, &d) != 0 || d.len <= 0) continue;
        if (d.BTN_UP) m |= B_UP;
        if (d.BTN_DOWN) m |= B_DOWN;
        if (d.BTN_LEFT) m |= B_LEFT;
        if (d.BTN_RIGHT) m |= B_RIGHT;
        if (d.BTN_CROSS) m |= B_CROSS;
        if (d.BTN_CIRCLE) m |= B_CIRCLE;
        if (d.BTN_TRIANGLE) m |= B_TRI;
        if (d.BTN_SQUARE) m |= B_SQUARE;
        if (d.BTN_START) m |= B_START;
        if (d.BTN_SELECT) m |= B_SELECT;
    }
    return m;
}

static void load_preview(int index) {
    char path[1024];
    if (g_preview) { SDL_FreeSurface(g_preview); g_preview = NULL; }
    g_preview_for = index;
    if (index < 0 || index >= BG_ENTRY_COUNT) return;
    snprintf(path, sizeof(path), "%s/%s", GALLERY_DIR, BG_ENTRIES[index].preview_file);
    g_preview = SDL_LoadBMP(path);
    if (!g_preview) bg_logf("preview load failed: %s", path);
}

static void run_op(int op, SDL_Surface *screen);

static void draw(SDL_Surface *screen, const char *busy_msg) {
    char line[256];
    int i;

    ui_rect(screen, 0, 0, 1280, 720, COL_BG);
    ui_text(screen, 36, 24, 42, COL_TEXT, "BOOT GALLERY");
    snprintf(line, sizeof(line), "by %s  -  v%s", BG_AUTHOR, BG_VERSION);
    ui_text(screen, 38, 74, 18, COL_DIM, line);

    /* entry list */
    ui_rect(screen, 36, 120, 380, 446, COL_PANEL);
    ui_rect(screen, 36, 120, 380, 2, COL_EDGE);
    ui_rect(screen, 36, 564, 380, 2, COL_EDGE);
    for (i = 0; i < BG_ENTRY_COUNT; i++) {
        int y = 120 + i * 88;
        if (i == g_sel) {
            ui_rect(screen, 40, y + 6, 372, 76, COL_ACCENT);
            ui_text(screen, 56, y + 18, 26, COL_ON_ACCENT, BG_ENTRIES[i].name);
            if (i == g_live_index)
                ui_text(screen, 56, y + 50, 18, COL_ON_ACCENT, "CURRENT BOOT");
            else if (!g_entry_ok[i])
                ui_text(screen, 56, y + 50, 18, COL_ON_ACCENT, "FILE ERROR - cannot install");
        } else {
            ui_text(screen, 56, y + 18, 26, COL_TEXT, BG_ENTRIES[i].name);
            if (i == g_live_index)
                ui_text(screen, 56, y + 50, 18, COL_GOOD, "CURRENT BOOT");
            else if (!g_entry_ok[i])
                ui_text(screen, 56, y + 50, 18, COL_BAD, "FILE ERROR - cannot install");
        }
    }

    /* preview */
    ui_rect(screen, 452, 120, 792, 446, COL_PANEL2);
    ui_rect(screen, 452, 120, 792, 2, COL_EDGE);
    ui_rect(screen, 452, 564, 792, 2, COL_EDGE);
    ui_rect(screen, 452, 120, 2, 446, COL_EDGE);
    ui_rect(screen, 1242, 120, 2, 446, COL_EDGE);
    if (g_preview) {
        SDL_Rect dst = { 456, 124, 784, 438 };
        SDL_BlitScaled(g_preview, NULL, screen, &dst);
    } else {
        ui_text(screen, 700, 320, 26, COL_DIM, "No preview");
    }
    snprintf(line, sizeof(line), "%s   (sha256 %.12s...)",
             BG_ENTRIES[g_sel].name, BG_ENTRIES[g_sel].sha256);
    ui_text(screen, 452, 574, 18, COL_DIM, line);

    /* status bar */
    ui_rect(screen, 0, 612, 1280, 40, COL_PANEL2);
    if (!g_flash_ok) {
        ui_text(screen, 36, 622, 18, COL_BAD,
                "dev_blind is not available - installs are disabled (fail-safe)");
    } else if (g_live_index >= 0) {
        snprintf(line, sizeof(line), "Current boot: %s", BG_ENTRIES[g_live_index].name);
        ui_text(screen, 36, 622, 18, COL_TEXT, line);
    } else {
        ui_text(screen, 36, 622, 18, COL_DIM,
                "Current boot: custom (not one of the gallery boots)");
    }

    /* footer */
    ui_text(screen, 36, 668, 18, COL_DIM,
            "[X] Install    [Triangle] Restore Previous    [Square] Restore Stock    hold START+SELECT to exit");

    /* confirm overlay */
    if (g_state == ST_CONFIRM) {
        const char *what = "";
        if (g_pending_op == OP_INSTALL) what = BG_ENTRIES[g_sel].name;
        else if (g_pending_op == OP_RESTORE_PREV) what = "the previous boot";
        else if (g_pending_op == OP_RESTORE_STOCK) what = "the stock Sony boot";
        ui_rect(screen, 320, 240, 640, 220, COL_PANEL);
        ui_rect(screen, 320, 240, 640, 3, COL_ACCENT);
        ui_rect(screen, 320, 457, 640, 3, COL_ACCENT);
        snprintf(line, sizeof(line), "Install %s?", what);
        ui_text(screen, 352, 268, 26, COL_TEXT, line);
        ui_text(screen, 352, 316, 18, COL_DIM, "The current boot is backed up first,");
        ui_text(screen, 352, 340, 18, COL_DIM, "and the write is verified by hash.");
        ui_text(screen, 352, 396, 18, COL_TEXT, "[X] Yes, install it      [O] Cancel");
    }

    /* result overlay */
    if (g_state == ST_RESULT) {
        ui_rect(screen, 320, 240, 640, 220, COL_PANEL);
        ui_rect(screen, 320, 240, 640, 3, g_result_good ? COL_GOOD : COL_BAD);
        ui_rect(screen, 320, 457, 640, 3, g_result_good ? COL_GOOD : COL_BAD);
        ui_text(screen, 352, 268, 26, g_result_good ? COL_GOOD : COL_BAD,
                g_result_good ? "Done" : "Something went wrong");
        /* wrap the message at ~52 chars per line, up to 4 lines */
        {
            const char *p = g_result;
            int row = 0;
            while (*p && row < 4) {
                char chunk[56];
                int len = (int)strlen(p);
                int cut = len > 52 ? 52 : len;
                if (len > 52) {
                    int j = cut;
                    while (j > 0 && p[j] != ' ') j--;
                    if (j > 10) cut = j;
                }
                memcpy(chunk, p, (size_t)cut);
                chunk[cut] = 0;
                ui_text(screen, 352, 312 + row * 24, 18, COL_TEXT, chunk);
                p += cut;
                while (*p == ' ') p++;
                row++;
            }
        }
        ui_text(screen, 352, 424, 18, COL_DIM, "[X] OK");
    }

    if (busy_msg) {
        ui_rect(screen, 440, 320, 400, 80, COL_PANEL);
        ui_rect(screen, 440, 320, 400, 3, COL_ACCENT);
        ui_rect(screen, 440, 397, 400, 3, COL_ACCENT);
        ui_text(screen, 640 - (int)strlen(busy_msg) * 7, 350, 26, COL_TEXT, busy_msg);
    }
    (void)screen;
}

/* Draw one frame saying we're busy, present it, then do the
 * (synchronous, sub-second) flash operation and set the result. */
static void run_op(int op, SDL_Surface *screen) {
    char err[256];
    int rc = BG_OK;
    err[0] = 0;
    draw(screen, "Working...");
    display_present();

    if (op == OP_INSTALL) {
        bg_logf("install requested: %s", BG_ENTRIES[g_sel].id);
        if (!g_entry_ok[g_sel]) {
            snprintf(g_result, sizeof(g_result),
                     "This bundled file failed its hash check and will not be written.");
            g_result_good = 0;
            g_state = ST_RESULT;
            return;
        }
        rc = bg_install(GALLERY_DIR, g_sel, BG_FLASH_PATH, BACKUP_DIR, err, sizeof(err));
        if (rc == BG_OK)
            snprintf(g_result, sizeof(g_result),
                     "%s installed and verified by hash. Reboot the PS3 to see it.",
                     BG_ENTRIES[g_sel].name);
    } else if (op == OP_RESTORE_PREV) {
        bg_logf("restore previous requested");
        rc = bg_restore_previous(BG_FLASH_PATH, BACKUP_DIR, err, sizeof(err));
        if (rc == BG_OK)
            snprintf(g_result, sizeof(g_result),
                     "Previous boot restored and verified by hash. Reboot the PS3 to see it.");
    } else if (op == OP_RESTORE_STOCK) {
        int stock = 0, i;
        for (i = 0; i < BG_ENTRY_COUNT; i++)
            if (BG_ENTRIES[i].is_stock) stock = i;
        bg_logf("restore stock requested");
        if (!g_entry_ok[stock]) {
            snprintf(g_result, sizeof(g_result),
                     "The stock file failed its hash check and will not be written.");
            g_result_good = 0;
            g_state = ST_RESULT;
            return;
        }
        rc = bg_install(GALLERY_DIR, stock, BG_FLASH_PATH, BACKUP_DIR, err, sizeof(err));
        if (rc == BG_OK)
            snprintf(g_result, sizeof(g_result),
                     "Stock Sony boot installed and verified by hash. Reboot the PS3 to see it.");
    }

    if (rc != BG_OK) {
        snprintf(g_result, sizeof(g_result), "%s", err[0] ? err : "operation failed");
        g_result_good = 0;
        bg_logf("op %d failed rc=%d: %s", op, rc, g_result);
    } else {
        g_result_good = 1;
        bg_logf("op %d ok", op);
    }
    refresh_live();
    g_state = ST_RESULT;
}

int main(int argc, char **argv) {
    SDL_Surface *screen;
    uint32_t prev_mask = 0;
    int i, running = 1;
    (void)argc;
    (void)argv;

    if (SDL_Init(display_init_flags() | SDL_INIT_TIMER)) return 1;
    if (runtime_init()) { SDL_Quit(); return 4; }

    mkdir(ASSETS "backup", 0777);
    g_log = fopen(ASSETS "bg.log", "a");
    bg_logf("--- %s v%s start ---", BG_APP_NAME, BG_VERSION);

    screen = display_open();
    if (!screen) {
        bg_logf("display_open failed");
        display_close(); runtime_shutdown(); SDL_Quit();
        return 2;
    }
    if (ui_font_open(ASSETS "fonts/NotoSans-Regular.ttf")) {
        bg_logf("font open failed");
        display_close(); runtime_shutdown(); SDL_Quit();
        return 3;
    }
    if (ioPadInit(7) != 0) {
        bg_logf("ioPadInit failed");
        ui_font_close(); display_close(); runtime_shutdown(); SDL_Quit();
        return 5;
    }

    /* Fail closed: no dev_blind, no installs. The gallery still
     * opens so Rich can see the state instead of a black screen. */
    g_flash_ok = (bg_flash_ensure() == 0);
    bg_logf("dev_blind: %s", g_flash_ok ? "ready" : "UNAVAILABLE");

    /* Preview/RAF integrity: every bundled RAF must match the
     * allowlist before it can be installed. */
    for (i = 0; i < BG_ENTRY_COUNT; i++) {
        char path[1024], hex[65];
        snprintf(path, sizeof(path), "%s/%s", GALLERY_DIR, BG_ENTRIES[i].raf_file);
        g_entry_ok[i] = (bg_sha256_file(path, hex) == 0 &&
                         strcmp(hex, BG_ENTRIES[i].sha256) == 0);
        bg_logf("entry %s: %s", BG_ENTRIES[i].id, g_entry_ok[i] ? "ok" : "HASH MISMATCH");
    }
    refresh_live();
    if (g_live_index >= 0) g_sel = g_live_index;
    load_preview(g_sel);

    while (running) {
        Uint32 frame_start = SDL_GetTicks();
        Uint32 elapsed;
        uint32_t mask, pressed;
        sysUtilCheckCallback();
        if (runtime_exit_requested()) break;

        mask = read_pad_mask();
        pressed = mask & ~prev_mask;

        /* exit gesture: hold START+SELECT 1.5 s */
        if ((mask & B_START) && (mask & B_SELECT)) {
            if (!g_exit_hold_since) g_exit_hold_since = frame_start;
            if (frame_start - g_exit_hold_since >= 1500) running = 0;
        } else {
            g_exit_hold_since = 0;
        }

        if (g_state == ST_BROWSE) {
            if (pressed & B_DOWN) {
                g_sel = (g_sel + 1) % BG_ENTRY_COUNT;
                load_preview(g_sel);
            }
            if (pressed & B_UP) {
                g_sel = (g_sel + BG_ENTRY_COUNT - 1) % BG_ENTRY_COUNT;
                load_preview(g_sel);
            }
            if (g_flash_ok && (pressed & B_CROSS)) { g_pending_op = OP_INSTALL; g_state = ST_CONFIRM; }
            if (g_flash_ok && (pressed & B_TRI)) { g_pending_op = OP_RESTORE_PREV; g_state = ST_CONFIRM; }
            if (g_flash_ok && (pressed & B_SQUARE)) { g_pending_op = OP_RESTORE_STOCK; g_state = ST_CONFIRM; }
        } else if (g_state == ST_CONFIRM) {
            if (pressed & B_CIRCLE) g_state = ST_BROWSE;
            else if (pressed & B_CROSS) run_op(g_pending_op, screen);
        } else if (g_state == ST_RESULT) {
            if (pressed & (B_CROSS | B_CIRCLE)) g_state = ST_BROWSE;
        }

        draw(screen, NULL);
        prev_mask = mask;
        if (display_present()) break;
        elapsed = SDL_GetTicks() - frame_start;
        if (elapsed < 16) SDL_Delay(16 - elapsed);
    }

    bg_logf("exit");
    if (g_preview) SDL_FreeSurface(g_preview);
    bg_flash_release();
    ioPadEnd();
    ui_font_close();
    display_close();
    runtime_shutdown();
    SDL_Quit();
    if (g_log) fclose(g_log);
    return 0;
}
