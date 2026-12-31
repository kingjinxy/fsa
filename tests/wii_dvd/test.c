/* Host test of the DVD shim against the extracted disc (orig/). Every file is read through the shim
   and compared with a plain read; then priorities, callbacks, cancel and a missing file. */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include "wii/dvd_shim.h"
#include "wii/sdk_dvd.h"

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static volatile int gate; /* holds the reader inside a callback */
static void (*reader_fn)(void);
static void *run(void *p) { (void)p; reader_fn(); return NULL; }
void dvd_start(void (*f)(void)) { pthread_t t; reader_fn = f; pthread_create(&t, NULL, run, NULL); }
void dvd_lock(void) { pthread_mutex_lock(&m); }
void dvd_unlock(void) { pthread_mutex_unlock(&m); }
void dvd_wait(void) { pthread_cond_wait(&c, &m); }
void dvd_broadcast(void) { pthread_cond_broadcast(&c); }
unsigned long dvd_irq_off(void) { return 0; }
void dvd_irq_restore(unsigned long l) { (void)l; }
void dvd_flush(void *a, unsigned long n) { (void)a; (void)n; }
void dvd_timed(unsigned long n) { (void)n; }

static int order[8], results[8], done;
static DVDFileInfo f[4];
static void cb(s32 result, DVDFileInfo *fi) {
    int i = fi - f;
    order[done] = i;
    results[i] = result;
    while (i == 0 && gate) usleep(1000);
    __sync_fetch_and_add(&done, 1);
}

static int files, dirs;
static void walk(const char *disc, const char *host) {
    DVDDir d;
    DVDDirEntry e;
    assert(DVDOpenDir((char *)disc, &d));
    while (DVDReadDir(&d, &e)) {
        char sub[256], path[512];
        snprintf(sub, sizeof sub, "%s/%s", disc, e.name);
        snprintf(path, sizeof path, "%s/%s", host, e.name);
        assert(DVDConvertPathToEntrynum(sub) == (s32)e.entryNum);
        for (char *p = sub; *p; p++) *p = toupper((unsigned char)*p); /* names match in any case */
        assert(DVDConvertPathToEntrynum(sub) == (s32)e.entryNum);
        snprintf(sub, sizeof sub, "%s/%s", disc, e.name);
        if (e.isDir) { dirs++; walk(sub, path); continue; }
        DVDFileInfo fi;
        assert(DVDFastOpen(e.entryNum, &fi));
        FILE *h = fopen(path, "rb");
        assert(h);
        fseek(h, 0, SEEK_END);
        assert((u32)ftell(h) == fi.length);
        rewind(h);
        static u8 a[0x10000], b[0x10000];
        for (u32 at = 0; at < fi.length; at += sizeof a) {
            u32 left = fi.length - at;
            /* the game rounds lengths up to 32: the tail must read as zero */
            s32 len = left < sizeof a ? (left + 31) & ~31 : sizeof a;
            memset(a, 0xCC, sizeof a);
            memset(b, 0, sizeof b);
            assert(fread(b, 1, len, h) == (left < (u32)len ? left : (u32)len));
            assert(DVDReadPrio(&fi, a, len, at, 2) == len);
            assert(memcmp(a, b, len) == 0);
        }
        fclose(h);
        assert(DVDClose(&fi));
        files++;
    }
}

/* no disc here: files */
const void *dvd_disc_fst(void) { return NULL; }
int dvd_disc_read(void *addr, unsigned long length, unsigned long words) { (void)addr; (void)length; (void)words; return 0; }

int main(int argc, char **argv) {
    char host[300];
    OSDvdSetDirectory(argv[1]);
    DVDInit();
    assert(DVDCheckDisk() && DVDGetDriveStatus() == DVD_STATE_END);
    assert(memcmp(DVDGetCurrentDiskID()->gameName, "G4SE", 4) == 0);
    snprintf(host, sizeof host, "%s/files", argv[1]);
    walk("", host);
    assert(DVDConvertPathToEntrynum("/no/such/file") == -1);

    /* hold the reader in file 0's callback, queue the rest, then: priority order, cancel a waiter */
    static u8 buf[4][64];
    DVDFileInfo any;
    assert(DVDOpen("opening.bnr", &any));
    for (int i = 0; i < 4; i++) f[i] = any;
    gate = 1;
    DVDReadAsyncPrio(&f[0], buf[0], 64, 0, cb, 2);
    while (results[0] != 64) usleep(1000);
    DVDReadAsyncPrio(&f[1], buf[1], 64, 0, cb, 3);
    DVDReadAsyncPrio(&f[2], buf[2], 64, 0, cb, 0);
    DVDReadAsyncPrio(&f[3], buf[3], 64, 0, cb, 2);
    assert(DVDGetCommandBlockStatus(&f[1].cb) == DVD_STATE_WAITING);
    done = 1; /* so the cancel callback does not land in slot 0 */
    DVDCancel(&f[3].cb);
    assert(results[3] == DVD_RESULT_CANCELED && f[3].cb.state == DVD_STATE_CANCELED);
    gate = 0;
    while (done < 5) usleep(1000); /* cancel, file 0, then 2 and 1 */
    assert(order[done - 2] == 2 && order[done - 1] == 1);

    /* a file that has gone missing is a disc error (the first file of the walk, long out of the open-file cache) */
    if (argc > 2) {
        OSDvdSetDirectory(argv[2]); /* a copy of the table with no files */
        DVDFileInfo gone;
        DVDDir d;
        DVDDirEntry e;
        assert(DVDOpenDir("", &d));
        do assert(DVDReadDir(&d, &e)); while (!e.isDir);
        assert(DVDOpenDir(e.name, &d));
        do assert(DVDReadDir(&d, &e)); while (e.isDir);
        assert(DVDFastOpen(e.entryNum, &gone));
        assert(DVDReadPrio(&gone, buf[0], 64, 0, 2) == DVD_RESULT_FATAL_ERROR);
        assert(DVDGetDriveStatus() == DVD_STATE_FATAL_ERROR && !DVDCheckDisk());
    }
    /* stopped before the card is unmounted: nothing more is read */
    dvd_stop();
    DVDFileInfo after = f[0];
    DVDReadAsyncPrio(&after, buf[0], 0, 0, NULL, 2);
    usleep(20000);
    assert(DVDGetCommandBlockStatus(&after.cb) == DVD_STATE_WAITING);
    printf("PASS: %d files and %d directories match the disc's table and bytes\n", files, dirs);
    return 0;
}
