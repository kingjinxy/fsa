/* Host test of src/wii/card_shim.c (32-bit build so the SDK's u32 = unsigned long is 4 bytes).
   Replays the game's call sequence (src/game/card_mgr_803B9940.cpp, tu_803BACF8.cpp). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "dolphin/card.h"
#include "wii/card_shim.h"

static int begins, ends;
s64 OSGetTime(void) { return (s64)CARD_TIMER_HZ * 1234567; } /* 1234567 s after 2000 */
void OSSaveWindowBegin(void) { begins++; }
void OSSaveWindowEnd(void) { ends++; }

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

int main(int argc, char **argv) {
    char dir[256], path[300];
    snprintf(dir, sizeof dir, "%s/card", argc > 1 ? argv[1] : "/tmp/wii_card_test");
    system((snprintf(path, sizeof path, "rm -rf '%s'", dir), path));
    OSCardSetDirectory(dir);

    CARDInit();
    CHECK(CARDProbe(0) && !CARDProbe(1));
    CARDFileInfo fi;
    s32 mem, sector, freeB, freeF;
    CHECK(CARDMount(0, NULL, NULL) == 0 && CARDCheck(0) == 0);
    CHECK(CARDProbeEx(0, &mem, &sector) == 0 && sector == 0x2000);
    CHECK(CARDOpen(0, "gc4sword", &fi) == CARD_RESULT_NOFILE);
    CHECK(CARDFreeBlocks(0, &freeB, &freeF) == 0 && freeB == 251 * 0x2000 && freeF == 127);

    CHECK(CARDCreate(0, "gc4sword", 0x6000, &fi) == 0 && fi.length == 0x6000);
    CHECK(CARDCreate(0, "gc4sword", 0x6000, &fi) == CARD_RESULT_EXIST);
    CHECK(CARDCreate(0, "x", 0x1000, &fi) == CARD_RESULT_FATAL_ERROR);
    CHECK(CARDOpen(0, "gc4sword", &fi) == 0 && fi.length == 0x6000);
    CHECK(CARDFreeBlocks(0, &freeB, &freeF) == 0 && freeB == 248 * 0x2000 && freeF == 126);

    static u8 img[3][0x2000], back[0x2000];
    for (int i = 0; i < 3; i++) memset(img[i], 0x11 * (i + 1), sizeof img[i]);
    for (int i = 0; i < 3; i++) CHECK(CARDWrite(&fi, img[i], 0x2000, i * 0x2000) == 0);
    for (int i = 0; i < 3; i++) { CHECK(CARDRead(&fi, back, 0x2000, i * 0x2000) == 0 && !memcmp(back, img[i], 0x2000)); }
    CHECK(CARDWrite(&fi, img[0], 0x1000, 0) == CARD_RESULT_FATAL_ERROR);
    CHECK(CARDRead(&fi, back, 0x2000, 0x6000) == CARD_RESULT_LIMIT);

    CARDStat st;
    CHECK(CARDGetStatus(0, fi.fileNo, &st) == 0);
    CHECK(!memcmp(st.gameName, "G4SE", 4) && !memcmp(st.company, "01", 2) && !strcmp(st.fileName, "gc4sword"));
    CHECK(st.length == 0x6000 && st.time == 1234567 && st.iconAddr == 0xFFFFFFFFu && st.commentAddr == 0xFFFFFFFFu);
    /* what fn_803BBF08 sets */
    CARDSetBannerFormat(&st, CARD_STAT_BANNER_C8);
    CARDSetIconAnim(&st, CARD_STAT_ANIM_LOOP);
    CARDSetIconFormat(&st, 0, CARD_STAT_ICON_C8);
    CARDSetIconSpeed(&st, 0, CARD_STAT_SPEED_SLOW);
    st.iconAddr = 0; st.commentAddr = 0x1C00;
    CHECK(CARDSetStatus(0, fi.fileNo, &st) == 0);
    CARDStat s2;
    CHECK(CARDGetStatus(0, fi.fileNo, &s2) == 0);
    CHECK(CARDGetBannerFormat(&s2) == CARD_STAT_BANNER_C8 && CARDGetIconAnim(&s2) == CARD_STAT_ANIM_LOOP);
    CHECK(CARDGetIconFormat(&s2, 0) == CARD_STAT_ICON_C8 && CARDGetIconFormat(&s2, 1) == CARD_STAT_ICON_NONE);
    CHECK(CARDGetIconSpeed(&s2, 0) == CARD_STAT_SPEED_SLOW && CARDGetIconSpeed(&s2, 1) == CARD_STAT_SPEED_END);
    CHECK(s2.iconAddr == 0 && s2.commentAddr == 0x1C00);
    CHECK(s2.offsetBanner == 0 && s2.offsetBannerTlut == 96 * 32 && s2.offsetIcon[0] == 96 * 32 + 512 &&
          s2.offsetIcon[1] == 0xFFFFFFFFu && s2.offsetData == 96 * 32 + 512 + 1024 + 512);
    CHECK(CARDRead(&fi, back, 0x2000, 0x2000) == 0 && !memcmp(back, img[1], 0x2000)); /* data untouched */

    /* the file on disk is a .gci: 0x40-byte directory entry, then the blocks */
    snprintf(path, sizeof path, "%s/01-G4SE-gc4sword.gci", dir);
    struct stat sb;
    CHECK(stat(path, &sb) == 0 && sb.st_size == 0x40 + 0x6000);
    FILE *f = fopen(path, "rb");
    u8 h[0x40];
    CHECK(fread(h, 1, 0x40, f) == 0x40);
    CHECK(!memcmp(h, "G4SE01", 6) && !strcmp((char *)h + 8, "gc4sword") && h[0x34] == CARD_ATTR_PUBLIC);
    CHECK(h[0x38] == 0 && h[0x39] == 3); /* length: 3 blocks, big endian */
    CHECK(h[0x28] == 0 && h[0x29] == 0x12 && h[0x2A] == 0xD6 && h[0x2B] == 0x87); /* 1234567 = 0x12D687 */
    fclose(f);

    /* a new run finds the file */
    CARDUnmount(0);
    CARDInit();
    CHECK(CARDOpen(0, "gc4sword", &fi) == 0);
    u64 serial;
    CHECK(CARDGetSerialNo(0, &serial) == 0 && serial != 0);

    CHECK(CARDFormat(0) == 0);
    CHECK(CARDOpen(0, "gc4sword", &fi) == CARD_RESULT_NOFILE);
    CHECK(CARDFreeBlocks(0, &freeB, &freeF) == 0 && freeF == 127);

    CHECK(begins == ends && begins > 0);
    OSCardSetDirectory("/proc/nonexistent/x");
    CHECK(CARDMount(0, NULL, NULL) == CARD_RESULT_NOCARD && !CARDProbe(0));
    printf("PASS: %d save windows, all closed\n", begins);
    return 0;
}
