#include "flash.h"
#include <sys/file.h>
#include <stdio.h>

static int g_we_mounted = 0;

static int flash_readable(void) {
    FILE *f = fopen(BG_FLASH_PATH, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int bg_flash_ensure(void) {
    int r;
    if (flash_readable()) return 0;   /* already mounted by the CFW/webMAN */
    r = sysLv2FsMount("CELL_FS_IOS:BUILTIN_FLSH1", "CELL_FS_FAT", "/dev_blind", 0);
    if (r != 0) return -1;
    if (!flash_readable()) {
        /* Mount claimed success but the file is not there: leave the
         * system as we found it and fail closed. */
        sysLv2FsUnmount("/dev_blind");
        return -1;
    }
    g_we_mounted = 1;
    return 0;
}

void bg_flash_release(void) {
    if (g_we_mounted) {
        sysLv2FsUnmount("/dev_blind");
        g_we_mounted = 0;
    }
}
