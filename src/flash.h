#ifndef BG_FLASH_H
#define BG_FLASH_H
/* dev_blind mount handling for the Boot Gallery PS3 front-end.
 * The live boot screen lives at BG_FLASH_PATH once dev_blind is
 * mounted (by webMAN/Evilnat, or by us via sysLv2FsMount). */
#define BG_FLASH_PATH "/dev_blind/vsh/resource/coldboot.raf"

/* 0 if the flash file is readable (already mounted, or we mounted
 * it); -1 if it cannot be reached - callers must fail closed. */
int bg_flash_ensure(void);
/* Unmount only if bg_flash_ensure mounted it. Safe to call always. */
void bg_flash_release(void);
#endif
