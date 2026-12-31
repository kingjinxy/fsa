/* Dolphin DVD calls served from files. File numbers, directory order and name matching come from
   the disc's own fst.bin, so they are the disc's (libs/sdk/dolphin/dvd/dvdfs.c).
   Reads run one at a time on one thread, by priority then age. Differences from the drive:
   no seek time, a busy read is cancelled only once it finishes, and callbacks run on that thread
   with interrupts off (the SDK runs them in the DI interrupt). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "wii/dvd_shim.h"
#include "wii/sdk_dvd.h"

#define READ_ASYNC 1u
#define READ_SYNC 2u
#define CANCEL 0x100u /* or'ed into command */
#define PRIOS 4
#define OPEN_FILES 4

static const char *root_dir;
static u8 *fst;      /* 12-byte big-endian entries, then the names */
static u32 entries;
static const char *names;
static DVDDiskID disk_id;
static int fatal;
static int on_disc; /* the file table is the port disc's: offsets in it are disc words */
static DVDCommandBlock *head[PRIOS], *active;
static int started, stopping;
static struct { u32 entry; FILE *f; } cache[OPEN_FILES];

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static int is_dir(u32 i) { return fst[i * 12] != 0; }
static const char *name_of(u32 i) { return names + (be32(fst + i * 12) & 0xFFFFFF); }
static u32 offset_of(u32 i) { return be32(fst + i * 12 + 4); } /* a directory's parent */
static u32 length_of(u32 i) { return be32(fst + i * 12 + 8); } /* a directory's end */
static u32 next_of(u32 i) { return is_dir(i) ? length_of(i) : i + 1; }

void OSDvdSetDirectory(const char *root) { root_dir = root; }

static int load_disc(void) {
    if (!(fst = (u8 *)dvd_disc_fst())) return 0;
    entries = be32(fst + 8);
    names = (const char *)fst + entries * 12;
    memcpy(&disk_id, "G4SE01", 6); /* the game's own disc (USA), as the original reads it */
    on_disc = 1;
    return 1;
}

static int load(const char *root) {
    char path[300];
    snprintf(path, sizeof path, "%s/sys/fst.bin", root);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size < 12 || !(fst = malloc(size + 1)) || fread(fst, 1, size, f) != (size_t)size) { fclose(f); return 0; }
    fclose(f);
    fst[size] = 0;
    entries = be32(fst + 8);
    names = (const char *)fst + entries * 12;
    snprintf(path, sizeof path, "%s/sys/boot.bin", root);
    if (!(f = fopen(path, "rb"))) return 0;
    size_t n = fread(&disk_id, 1, sizeof disk_id, f);
    fclose(f);
    root_dir = root;
    return n == sizeof disk_id;
}

/* "<root>/files/a/b/name" of an entry. */
static void path_of(u32 entry, char *out, size_t size) {
    u32 chain[16], depth = 0;
    for (u32 e = entry; e != 0 && depth < 16;) {
        chain[depth++] = e;
        if (is_dir(e)) { e = offset_of(e); continue; }
        /* a file's directory is the innermost one before it whose range holds it */
        u32 d = e;
        while (--d && !(is_dir(d) && length_of(d) > e)) {}
        e = d;
    }
    size_t n = snprintf(out, size, "%s/files", root_dir);
    while (depth && n < size) n += snprintf(out + n, size - n, "/%s", name_of(chain[--depth]));
}

static FILE *open_entry(u32 entry) {
    static int victim;
    for (int i = 0; i < OPEN_FILES; i++)
        if (cache[i].f && cache[i].entry == entry) return cache[i].f;
    char path[300];
    path_of(entry, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (cache[victim].f) fclose(cache[victim].f);
    cache[victim].f = f;
    cache[victim].entry = entry;
    victim = (victim + 1) % OPEN_FILES;
    return f;
}

/* block->offset is the disc address, as with the drive: find the file holding it. */
static int do_read(DVDCommandBlock *b) {
    DVDFileInfo *fi = (DVDFileInfo *)b; /* cb is the first member */
    u32 at = b->offset - fi->startAddr;
    u32 in_file = at < fi->length ? fi->length - at : 0;
    u32 want = b->length < in_file ? b->length : in_file;
    if (on_disc) {
        /* lengths and offsets are the drive's (32 and 4 bytes), so this stays inside addr */
        if (want && !dvd_disc_read(b->addr, (want + 31) & ~31u, fi->startAddr + at / 4)) return 0;
        memset((u8 *)b->addr + want, 0, b->length - want);
        dvd_flush(b->addr, b->length);
        return 1;
    }
    u32 entry = 1;
    while (entry < entries && (is_dir(entry) || offset_of(entry) != fi->startAddr || length_of(entry) != fi->length))
        entry++;
    if (entry == entries) return 0;
    FILE *f = open_entry(entry);
    if (!f || fseek(f, at, SEEK_SET) != 0 || fread(b->addr, 1, want, f) != want) return 0;
    memset((u8 *)b->addr + want, 0, b->length - want); /* the last 32-byte block may pass the end */
    dvd_flush(b->addr, b->length); /* the drive wrote memory directly, not through the cache */
    return 1;
}

/* Ends a read that has left the queue; called without the lock. */
static void finish(DVDCommandBlock *b, s32 state, s32 result) {
    DVDFileInfo *fi = (DVDFileInfo *)b;
    int async = (b->command & ~CANCEL) == READ_ASYNC;
    DVDCallback cb = fi->callback;
    b->transferredSize = state == DVD_STATE_END ? b->length : 0;
    dvd_lock();
    b->state = state;
    dvd_broadcast();
    dvd_unlock();
    if (async && cb) {
        unsigned long level = dvd_irq_off();
        cb(result, fi);
        dvd_irq_restore(level);
    }
}

static void reader(void) {
    for (;;) {
        dvd_lock();
        DVDCommandBlock *b = NULL;
        while (!b) {
            for (int p = 0; p < PRIOS && !b && !stopping; p++)
                if ((b = head[p])) head[p] = b->next;
            if (!b) dvd_wait();
        }
        b->state = DVD_STATE_BUSY;
        active = b;
        dvd_unlock();

        dvd_timed(0);
        int ok = do_read(b);
        dvd_timed(b->length);

        dvd_lock();
        active = NULL;
        if (!ok) fatal = 1;
        dvd_broadcast(); /* dvd_stop waits for this */
        dvd_unlock();
        if (b->command & CANCEL) finish(b, DVD_STATE_CANCELED, DVD_RESULT_CANCELED);
        else if (!ok) finish(b, DVD_STATE_FATAL_ERROR, DVD_RESULT_FATAL_ERROR);
        else finish(b, DVD_STATE_END, (s32)b->length);
    }
}

void DVDInit(void) {
    if (started) return;
    started = 1;
    if (!(root_dir ? load(root_dir) : load_disc() || load("sd:/fsa") || load("usb:/fsa"))) fatal = 1;
    dvd_start(reader);
}

void dvd_stop(void) {
    if (!started) return;
    dvd_lock();
    stopping = 1;
    while (active) dvd_wait();
    dvd_unlock();
    for (int i = 0; i < OPEN_FILES; i++)
        if (cache[i].f) {
            fclose(cache[i].f);
            cache[i].f = NULL;
        }
}

static void queue(DVDFileInfo *fi, void *addr, s32 length, s32 offset, s32 prio, u32 command) {
    if (offset < 0 || (u32)offset > fi->length || length < 0 ||
        (u32)(offset + length) >= fi->length + DVD_MIN_TRANSFER_SIZE) {
        printf("DVD read out of the file: offset %d length %d of %u\n", (int)offset, (int)length, (unsigned)fi->length);
        abort(); /* the SDK panics */
    }
    DVDCommandBlock *b = &fi->cb;
    b->next = NULL;
    b->command = command;
    b->offset = fi->startAddr + offset;
    b->length = length;
    b->addr = addr;
    b->transferredSize = 0;
    dvd_lock();
    b->state = DVD_STATE_WAITING;
    DVDCommandBlock **tail = &head[prio < 0 || prio >= PRIOS ? PRIOS - 1 : prio];
    while (*tail) tail = &(*tail)->next;
    *tail = b;
    dvd_broadcast();
    dvd_unlock();
}

BOOL DVDReadAsyncPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, DVDCallback callback, s32 prio) {
    fi->callback = callback;
    queue(fi, addr, length, offset, prio, READ_ASYNC);
    return TRUE;
}

s32 DVDReadPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, s32 prio) {
    queue(fi, addr, length, offset, prio, READ_SYNC);
    dvd_lock();
    while (fi->cb.state == DVD_STATE_WAITING || fi->cb.state == DVD_STATE_BUSY) dvd_wait();
    s32 state = fi->cb.state;
    s32 done = (s32)fi->cb.transferredSize;
    dvd_unlock();
    if (state == DVD_STATE_END) return done;
    return state == DVD_STATE_CANCELED ? DVD_RESULT_CANCELED : DVD_RESULT_FATAL_ERROR;
}

s32 DVDCancel(DVDCommandBlock *b) {
    dvd_lock();
    for (int p = 0; p < PRIOS; p++)
        for (DVDCommandBlock **q = &head[p]; *q; q = &(*q)->next)
            if (*q == b) {
                *q = b->next;
                dvd_unlock();
                finish(b, DVD_STATE_CANCELED, DVD_RESULT_CANCELED);
                return 0;
            }
    if (active == b) {
        b->command |= CANCEL;
        while (b->state == DVD_STATE_BUSY) dvd_wait();
    }
    dvd_unlock();
    return 0;
}

BOOL DVDClose(DVDFileInfo *fi) {
    DVDCancel(&fi->cb);
    return TRUE;
}

s32 DVDGetCommandBlockStatus(const DVDCommandBlock *b) { return b->state; }

s32 DVDGetDriveStatus(void) {
    if (fatal) return DVD_STATE_FATAL_ERROR;
    dvd_lock();
    s32 state = active ? active->state : DVD_STATE_END;
    dvd_unlock();
    return state;
}

int DVDCheckDisk(void) { return !fatal; }

DVDDiskID *DVDGetCurrentDiskID(void) { return &disk_id; }

/* Does the path component at `path` name `name`? Case-insensitive, ends at '/' or NUL. */
static int same(const char *path, const char *name) {
    while (*name)
        if (tolower((unsigned char)*path++) != tolower((unsigned char)*name++)) return 0;
    return *path == '/' || *path == '\0';
}

/* The current directory is always the root: nothing calls DVDChangeDir. */
s32 DVDConvertPathToEntrynum(const char *path) {
    u32 dir = 0;
    if (!fst) return -1;
    for (;;) {
        if (*path == '\0') return dir;
        if (*path == '/') { dir = 0; path++; continue; }
        if (path[0] == '.') {
            if (path[1] == '.' && path[2] == '/') { dir = offset_of(dir); path += 3; continue; }
            if (path[1] == '.' && path[2] == '\0') return offset_of(dir);
            if (path[1] == '/') { path += 2; continue; }
            if (path[1] == '\0') return dir;
        }
        const char *end = path;
        while (*end && *end != '/') end++;
        u32 i = dir + 1;
        while (i < length_of(dir) && !((is_dir(i) || !*end) && same(path, name_of(i)))) i = next_of(i);
        if (i >= length_of(dir)) return -1;
        if (!*end) return i;
        dir = i;
        path = end + 1;
    }
}

BOOL DVDFastOpen(s32 entry, DVDFileInfo *fi) {
    if (!fst || entry < 0 || (u32)entry >= entries || is_dir(entry)) return FALSE;
    fi->startAddr = offset_of(entry);
    fi->length = length_of(entry);
    fi->callback = NULL;
    fi->cb.state = DVD_STATE_END;
    return TRUE;
}

BOOL DVDOpen(const char *path, DVDFileInfo *fi) { return DVDFastOpen(DVDConvertPathToEntrynum(path), fi); }

BOOL DVDOpenDir(char *path, DVDDir *dir) {
    s32 entry = DVDConvertPathToEntrynum(path);
    if (entry < 0 || !is_dir(entry)) return FALSE;
    dir->entryNum = entry;
    dir->location = entry + 1;
    dir->next = length_of(entry);
    return TRUE;
}

BOOL DVDReadDir(DVDDir *dir, DVDDirEntry *out) {
    u32 i = dir->location;
    if (i <= dir->entryNum || dir->next <= i) return FALSE;
    out->entryNum = i;
    out->isDir = is_dir(i);
    out->name = (char *)name_of(i);
    dir->location = next_of(i);
    return TRUE;
}

BOOL DVDCloseDir(DVDDir *dir) {
    (void)dir;
    return TRUE;
}
