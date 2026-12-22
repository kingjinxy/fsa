#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "dolphin/card.h"
#include "wii/card_shim.h"

/* from os_shim.c / sdk_shim.c */
extern s64 OSGetTime(void);
extern void OSSaveWindowBegin(void);
extern void OSSaveWindowEnd(void);

#ifndef CARD_SYSTEM_BLOCK_SIZE
#define CARD_SYSTEM_BLOCK_SIZE 0x2000u
#endif
#define SECTOR 0x2000u
#define GCI_HEADER 0x40u
#define CARD_BLOCKS 251u /* a 16 Mbit card: 256 blocks less the 5 system blocks */
#define GAME_CODE "G4SE" /* the disc ID the SDK copies into every file it creates (USA) */
#define COMPANY "01"
#define PREFIX COMPANY "-" GAME_CODE "-"
#define SERIAL 0x4734534534303100ull /* a fixed "card": there is one */

static char dir[200] = "sd:/fsa/saves";
static int present;
static char names[CARD_MAX_FILE][CARD_FILENAME_MAX + 1]; /* fileNo -> file name, rebuilt on scan */
static int nnames;

void OSCardSetDirectory(const char *d) {
    snprintf(dir, sizeof dir, "%s", d);
    present = 0;
}

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static u16 be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static void put32(u8 *p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void put16(u8 *p, u16 v) { p[0] = v >> 8; p[1] = v; }

/* CARDDir as stored: gameName[4] company[2] pad bannerFormat fileName[32] time iconAddr
   iconFormat iconSpeed permission copyTimes startBlock length pad[2] commentAddr */
enum { D_GAME = 0, D_COMPANY = 4, D_BANNER = 7, D_NAME = 8, D_TIME = 0x28, D_ICONADDR = 0x2C,
       D_ICONFMT = 0x30, D_ICONSPD = 0x32, D_PERM = 0x34, D_COPY = 0x35, D_START = 0x36,
       D_LEN = 0x38, D_COMMENT = 0x3C };

static u32 now_secs(void) { return (u32)(OSGetTime() / CARD_TIMER_HZ); }

static void path_of(char *out, size_t n, const char *name) {
    snprintf(out, n, "%s/" PREFIX "%s.gci", dir, name);
}

/* sd:/a/b/c -> make each level */
static int ensure_dir(void) {
    char p[sizeof dir];
    snprintf(p, sizeof p, "%s", dir);
    for (char *s = strchr(p, '/'); ; s = strchr(s + 1, '/')) {
        if (s) *s = 0;
        if (p[0] && !(s && s[-1] == ':')) mkdir(p, 0777);
        if (!s) break;
        *s = '/';
    }
    struct stat st;
    return stat(dir, &st) == 0 && S_ISDIR(st.st_mode);
}

static int scan(void) {
    nnames = 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    size_t pl = strlen(PREFIX);
    while ((e = readdir(d)) && nnames < CARD_MAX_FILE) {
        size_t l = strlen(e->d_name);
        if (l > pl + 4 && !strncmp(e->d_name, PREFIX, pl) && !strcmp(e->d_name + l - 4, ".gci") &&
            l - pl - 4 <= CARD_FILENAME_MAX) {
            memcpy(names[nnames], e->d_name + pl, l - pl - 4);
            names[nnames][l - pl - 4] = 0;
            nnames++;
        }
    }
    closedir(d);
    return 1;
}

static int find(const char *name) {
    for (int i = 0; i < nnames; i++)
        if (!strcmp(names[i], name)) return i;
    return -1;
}

static s32 read_hdr(int fileNo, u8 *h) {
    char p[300];
    if (fileNo < 0 || fileNo >= nnames) return CARD_RESULT_NOFILE;
    path_of(p, sizeof p, names[fileNo]);
    FILE *f = fopen(p, "rb");
    if (!f) return CARD_RESULT_NOFILE;
    size_t n = fread(h, 1, GCI_HEADER, f);
    fclose(f);
    return n == GCI_HEADER ? 0 : CARD_RESULT_BROKEN;
}

/* header and/or data written and synced inside a save window */
static s32 write_at(const char *path, const char *mode, long off, const void *buf, size_t n, int create) {
    OSSaveWindowBegin();
    FILE *f = fopen(path, mode);
    s32 r = CARD_RESULT_IOERROR;
    if (f) {
        if (fseek(f, off, SEEK_SET) == 0 && fwrite(buf, 1, n, f) == n && fflush(f) == 0 &&
            fsync(fileno(f)) == 0)
            r = 0;
        fclose(f);
    }
    OSSaveWindowEnd();
    if (r && !create) present = 0;
    return r;
}

void CARDInit(void) { present = ensure_dir() && scan(); }

BOOL CARDProbe(s32 chan) { return chan == 0 && present; }

s32 CARDProbeEx(s32 chan, s32 *memSize, s32 *sectorSize) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    if (memSize) *memSize = 16; /* Mbit */
    if (sectorSize) *sectorSize = SECTOR;
    return CARD_RESULT_READY;
}

s32 CARDMount(s32 chan, void *workArea, CARDCallback detach) {
    (void)workArea; (void)detach;
    if (chan != 0) return CARD_RESULT_NOCARD;
    present = ensure_dir() && scan();
    return present ? CARD_RESULT_READY : CARD_RESULT_NOCARD;
}

s32 CARDUnmount(s32 chan) { (void)chan; return CARD_RESULT_READY; }
s32 CARDCheck(s32 chan) { return chan == 0 && present ? CARD_RESULT_READY : CARD_RESULT_NOCARD; }

s32 CARDGetSerialNo(s32 chan, u64 *serial) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    *serial = SERIAL;
    return CARD_RESULT_READY;
}

s32 CARDFormat(s32 chan) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    char p[300];
    scan();
    for (int i = 0; i < nnames; i++) {
        path_of(p, sizeof p, names[i]);
        if (remove(p)) return CARD_RESULT_IOERROR;
    }
    nnames = 0;
    return CARD_RESULT_READY;
}

s32 CARDFreeBlocks(s32 chan, s32 *byteNotUsed, s32 *filesNotUsed) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    u32 used = 0;
    u8 h[GCI_HEADER];
    scan();
    for (int i = 0; i < nnames; i++)
        if (!read_hdr(i, h)) used += be16(h + D_LEN);
    if (byteNotUsed) *byteNotUsed = (CARD_BLOCKS - (used > CARD_BLOCKS ? CARD_BLOCKS : used)) * SECTOR;
    if (filesNotUsed) *filesNotUsed = CARD_MAX_FILE - nnames;
    return CARD_RESULT_READY;
}

s32 CARDOpen(s32 chan, const char *name, CARDFileInfo *fi) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    scan();
    int n = find(name);
    u8 h[GCI_HEADER];
    if (n < 0) return CARD_RESULT_NOFILE;
    s32 r = read_hdr(n, h);
    if (r) return r;
    fi->chan = chan; fi->fileNo = n; fi->offset = 0;
    fi->length = be16(h + D_LEN) * SECTOR; fi->iBlock = be16(h + D_START);
    return CARD_RESULT_READY;
}

s32 CARDClose(CARDFileInfo *fi) { (void)fi; return CARD_RESULT_READY; }

s32 CARDCreate(s32 chan, const char *name, u32 size, CARDFileInfo *fi) {
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    if (strlen(name) >= CARD_FILENAME_MAX) return CARD_RESULT_NAMETOOLONG;
    if (size == 0 || size % SECTOR) return CARD_RESULT_FATAL_ERROR;
    scan();
    if (find(name) >= 0) return CARD_RESULT_EXIST;
    if (nnames >= CARD_MAX_FILE) return CARD_RESULT_LIMIT;
    s32 freeBytes, freeFiles;
    CARDFreeBlocks(chan, &freeBytes, &freeFiles);
    if ((u32)freeBytes < size) return CARD_RESULT_INSSPACE;

    static u8 buf[GCI_HEADER + SECTOR]; /* header, then zero blocks written one at a time */
    char p[300];
    path_of(p, sizeof p, name);
    memset(buf, 0, sizeof buf);
    memcpy(buf + D_GAME, GAME_CODE, 4);
    memcpy(buf + D_COMPANY, COMPANY, 2);
    buf[6] = 0xFF;
    strncpy((char *)buf + D_NAME, name, CARD_FILENAME_MAX);
    put32(buf + D_TIME, now_secs());
    put32(buf + D_ICONADDR, 0xFFFFFFFFu);
    buf[D_PERM] = CARD_ATTR_PUBLIC;
    put16(buf + D_LEN, size / SECTOR);
    put16(buf + D_LEN + 2, 0xFFFF);
    put32(buf + D_COMMENT, 0xFFFFFFFFu);
    s32 r = write_at(p, "wb", 0, buf, GCI_HEADER, 1);
    memset(buf, 0, GCI_HEADER);
    for (u32 off = 0; !r && off < size; off += SECTOR)
        r = write_at(p, "r+b", GCI_HEADER + off, buf, SECTOR, 1);
    if (r) { remove(p); return r; }
    scan();
    int n = find(name);
    fi->chan = chan; fi->fileNo = n; fi->offset = 0; fi->length = size; fi->iBlock = 0;
    return CARD_RESULT_READY;
}

s32 CARDRead(CARDFileInfo *fi, void *buf, s32 length, s32 offset) {
    char p[300];
    if (length <= 0 || length % CARD_READ_SIZE || offset < 0 || offset % CARD_READ_SIZE)
        return CARD_RESULT_FATAL_ERROR;
    if (fi->fileNo < 0 || fi->fileNo >= nnames) return CARD_RESULT_NOFILE;
    if (offset + length > fi->length) return CARD_RESULT_LIMIT;
    path_of(p, sizeof p, names[fi->fileNo]);
    FILE *f = fopen(p, "rb");
    if (!f) { present = 0; return CARD_RESULT_IOERROR; }
    size_t n = fseek(f, GCI_HEADER + offset, SEEK_SET) == 0 ? fread(buf, 1, length, f) : 0;
    fclose(f);
    return n == (size_t)length ? CARD_RESULT_READY : CARD_RESULT_IOERROR;
}

s32 CARDWrite(CARDFileInfo *fi, const void *buf, s32 length, s32 offset) {
    char p[300];
    if (length <= 0 || length % SECTOR || offset < 0 || offset % SECTOR) return CARD_RESULT_FATAL_ERROR;
    if (fi->fileNo < 0 || fi->fileNo >= nnames) return CARD_RESULT_NOFILE;
    if (offset + length > fi->length) return CARD_RESULT_LIMIT;
    path_of(p, sizeof p, names[fi->fileNo]);
    return write_at(p, "r+b", GCI_HEADER + offset, buf, length, 0);
}

/* the banner, icon and TLUT offsets within the file (libs/sdk/dolphin/card/CARDStat.c) */
static void icon_offsets(const u8 *h, CARDStat *st) {
    u32 off = be32(h + D_ICONADDR);
    u8 banner = h[D_BANNER];
    u16 fmt = be16(h + D_ICONFMT);
    int tlut = 0;
    if (off == 0xFFFFFFFFu) { st->bannerFormat = 0; st->iconFormat = 0; st->iconSpeed = 0; off = 0; } /* as the SDK: the formats still decide the offsets */
    switch (banner & CARD_STAT_BANNER_MASK) {
    case CARD_STAT_BANNER_C8:
        st->offsetBanner = off; off += CARD_BANNER_WIDTH * CARD_BANNER_HEIGHT;
        st->offsetBannerTlut = off; off += 2 * 256;
        break;
    case CARD_STAT_BANNER_RGB5A3:
        st->offsetBanner = off; off += 2 * CARD_BANNER_WIDTH * CARD_BANNER_HEIGHT;
        st->offsetBannerTlut = 0xFFFFFFFFu;
        break;
    default: st->offsetBanner = st->offsetBannerTlut = 0xFFFFFFFFu;
    }
    for (int i = 0; i < CARD_ICON_MAX; i++) {
        switch (fmt >> (2 * i) & CARD_STAT_ICON_MASK) {
        case CARD_STAT_ICON_C8: st->offsetIcon[i] = off; off += CARD_ICON_WIDTH * CARD_ICON_HEIGHT; tlut = 1; break;
        case CARD_STAT_ICON_RGB5A3: st->offsetIcon[i] = off; off += 2 * CARD_ICON_WIDTH * CARD_ICON_HEIGHT; break;
        default: st->offsetIcon[i] = 0xFFFFFFFFu;
        }
    }
    if (tlut) { st->offsetIconTlut = off; off += 2 * 256; } else st->offsetIconTlut = 0xFFFFFFFFu;
    st->offsetData = off;
}

s32 CARDGetStatus(s32 chan, s32 fileNo, CARDStat *st) {
    u8 h[GCI_HEADER];
    if (fileNo < 0 || fileNo >= CARD_MAX_FILE) return CARD_RESULT_FATAL_ERROR;
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    s32 r = read_hdr(fileNo, h);
    if (r) return r;
    memcpy(st->gameName, h + D_GAME, 4);
    memcpy(st->company, h + D_COMPANY, 2);
    st->length = be16(h + D_LEN) * SECTOR;
    memcpy(st->fileName, h + D_NAME, CARD_FILENAME_MAX);
    st->time = be32(h + D_TIME);
    st->bannerFormat = h[D_BANNER];
    st->iconAddr = be32(h + D_ICONADDR);
    st->iconFormat = be16(h + D_ICONFMT);
    st->iconSpeed = be16(h + D_ICONSPD);
    st->commentAddr = be32(h + D_COMMENT);
    icon_offsets(h, st);
    return CARD_RESULT_READY;
}

s32 CARDSetStatus(s32 chan, s32 fileNo, CARDStat *st) {
    u8 h[GCI_HEADER];
    char p[300];
    if (fileNo < 0 || fileNo >= CARD_MAX_FILE ||
        (st->iconAddr != 0xFFFFFFFFu && st->iconAddr >= CARD_READ_SIZE) ||
        (st->commentAddr != 0xFFFFFFFFu &&
         st->commentAddr % CARD_SYSTEM_BLOCK_SIZE > CARD_SYSTEM_BLOCK_SIZE - CARD_COMMENT_SIZE))
        return CARD_RESULT_FATAL_ERROR;
    if (chan != 0 || !present) return CARD_RESULT_NOCARD;
    s32 r = read_hdr(fileNo, h);
    if (r) return r;
    h[D_BANNER] = st->bannerFormat;
    put32(h + D_ICONADDR, st->iconAddr);
    put16(h + D_ICONFMT, st->iconFormat);
    put16(h + D_ICONSPD, st->iconSpeed);
    put32(h + D_COMMENT, st->commentAddr);
    icon_offsets(h, st);
    if (st->iconAddr == 0xFFFFFFFFu) put16(h + D_ICONSPD, (be16(h + D_ICONSPD) & ~3u) | CARD_STAT_SPEED_FAST);
    put32(h + D_TIME, now_secs());
    path_of(p, sizeof p, names[fileNo]);
    return write_at(p, "r+b", 0, h, GCI_HEADER, 0);
}
