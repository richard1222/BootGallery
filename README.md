# Boot Gallery

Boot Gallery v1.00 - by Richard (Saber)

WHAT IT DOES
Boot Gallery is a boot screen manager for your PS3. It keeps a gallery of coldboot boot screens - the image your PS3 shows while it starts up - with a full-screen preview of each one, and installs the one you pick in a single click. No PC, no FTP, no manual flash copying: pick a boot screen, confirm, reboot, done.

WHAT'S IN THE GALLERY
- Miku + Akeno - Welcome Saber
- Miku + Akeno
- Lily + Akeno
- Saber + Rias (Original)
- Stock Sony Coldboot
The app reads your console at startup and tags whichever boot screen is currently installed, so you always know where you're starting from.

HOW IT WORKS - AND WHY IT'S SAFE
Changing a boot screen means writing to the PS3's flash, so Boot Gallery treats every install as a transaction:
1. It checks the chosen boot file against its built-in verified list - only the five genuine files in the gallery can ever be written.
2. It backs up your CURRENT boot screen first, and verifies the backup by hash.
3. It writes the new boot screen, then reads it back from the flash and verifies it by hash.
4. If the read-back doesn't match, it automatically restores your backup and verifies that too.
Restore Previous (one click) swaps back to whatever you had before, and Restore Stock returns you to Sony's original boot screen - both go through the same backup-and-verify path. If the flash isn't accessible, the app still opens so you can browse the gallery, but installs stay locked instead of risking a bad write.

WHY IT'S BETTER
- One click on the console itself - the old way was a PC, an FTP client, and manually copying files into dev_blind.
- You see exactly what you're installing: every preview is the real image extracted from the boot file itself, not a mock-up.
- The backup-and-verify flow means a failed install puts your old boot screen back by itself - you're never left with a half-written flash file and a prayer.

NOTES
- The stock boot screen's preview is a labeled placeholder: Sony's stock file carries no extractable image. The stock file itself is byte-exact.
- After installing, reboot the PS3 to see your new boot screen.

Requirements: PS3 with CFW or HEN (needs dev_blind access to install).

## Build

Built with PSL1GHT + SDL2 (portlibs). Build the installable package:

```
make pkg
```

Host tests (gallery and install-safety logic, run against the bundled assets in `local/package/USRDIR/gallery`):

```
make host-test
```

## Credits

by Richard (Saber)

## Community

- Discord server: https://discord.gg/kxjXMva2NG
- Discord: unosdoppleganger
