/* The save on a real memory card in slot A, copied to the SD card when that has none. The memory
   card is only read. A .gci is the card's directory entry followed by the file (card_shim.c). */
#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SAVE "sd:/fsa/saves/01-G4SE-gc4sword.gci"
#define SAVE_SIZE 0x6000

void CARDInit(void); /* card_shim.c: makes the folder */

/* `mem`: 32-byte aligned, CARD_WORKAREA_SIZE + 2 * SAVE_SIZE + 64 bytes. What to tell the player. */
const char *card_import(u8 *mem) {
    CARDInit();
    if (access(SAVE, F_OK) == 0) return "";
    s32 r;
    card_file file;
    CARD_Init("G4SE", "01");
    for (int i = 0; (r = CARD_ProbeEx(CARD_SLOTA, NULL, NULL)) == CARD_ERROR_BUSY && i < 50; i++) usleep(20000);
    if (r == CARD_ERROR_READY) r = CARD_Mount(CARD_SLOTA, mem, NULL);
    if (r < 0) {
        SYS_Report("card import: no usable memory card in slot A (%d)\n", (int)r);
        return "";
    }
    u8 *entry = mem + CARD_WORKAREA_SIZE, *data = entry + 64, *again = data + SAVE_SIZE;
    const char *note = "";
    if ((r = CARD_Open(CARD_SLOTA, "gc4sword", &file)) == CARD_ERROR_READY) {
        r = file.len == SAVE_SIZE ? CARD_GetStatusEx(CARD_SLOTA, file.filenum, (card_direntry *)entry) : CARD_ERROR_BROKEN;
        if (r >= 0) r = CARD_Read(&file, data, SAVE_SIZE, 0);
        if (r >= 0) r = CARD_Read(&file, again, SAVE_SIZE, 0); /* the card sends no checksum */
        if (r >= 0 && memcmp(data, again, SAVE_SIZE)) r = CARD_ERROR_IOERROR;
        CARD_Close(&file);
        if (r >= 0) {
            /* under another name until it is whole */
            FILE *f = fopen(SAVE ".tmp", "wb");
            int ok = f && fwrite(entry, 1, 64 + SAVE_SIZE, f) == 64 + SAVE_SIZE;
            if (f && fclose(f)) ok = 0;
            if (!ok || rename(SAVE ".tmp", SAVE)) remove(SAVE ".tmp"), r = CARD_ERROR_IOERROR;
        }
        note = r >= 0 ? "Your save was copied from the memory card in slot A."
                      : "The save on the memory card in slot A could not be copied.";
    }
    CARD_Unmount(CARD_SLOTA);
    SYS_Report("card import: %s (%d)\n", r >= 0 ? "copied" : r == CARD_ERROR_NOFILE ? "no save on the card" : "failed", (int)r);
    return note;
}
