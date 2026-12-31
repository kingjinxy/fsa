/* The port disc's apploader (our own, not Nintendo's): the console or a USB loader calls the
   entry, then asks main() what to read from the disc's partition until it returns 0, then
   jumps where final() says. Loads main.dol and the file table. Built by tools/wii_disc.py;
   no libraries, no initialised globals that change (it is loaded once and run once). */
typedef unsigned int u32;

#define LOW(a) (*(volatile u32 *)(0x80000000 + (a)))

static u32 info[8] __attribute__((aligned(32))); /* boot.bin 0x420: dol, fst, fst size, max size */
static u32 dol[64] __attribute__((aligned(32))); /* the DOL header */
static int step;

static void init(void (*report)(const char *, ...)) { (void)report; }

/* offset is in words, as on the disc */
static void want(void **dst, int *size, int *offset, void *to, u32 bytes, u32 words) {
    *dst = to;
    *size = (bytes + 31) & ~31u;
    *offset = words;
}

static int load(void **dst, int *size, int *offset) {
    if (step == 0) {
        step = 1;
        want(dst, size, offset, info, sizeof info, 0x420 >> 2);
        return 1;
    }
    if (step == 1) {
        step = 2;
        want(dst, size, offset, dol, sizeof dol, info[0]);
        return 1;
    }
    /* DOL header: 18 file offsets, 18 addresses, 18 sizes; the program clears its own bss */
    while (step - 2 < 18) {
        int s = step++ - 2;
        if (dol[36 + s]) {
            want(dst, size, offset, (void *)dol[18 + s], dol[36 + s], info[0] + (dol[s] >> 2));
            return 1;
        }
    }
    if (step == 20) { /* the file table, at the top of MEM1 */
        step = 21;
        u32 bytes = info[2] << 2, at = (0x81200000 - bytes) & ~31u; /* below this apploader */
        LOW(0x38) = at;
        LOW(0x3C) = info[3] << 2;
        want(dst, size, offset, (void *)at, bytes, info[1]);
        return 1;
    }
    return 0;
}

static void (*final(void))(void) { return (void (*)(void))dol[56]; }

void apploader_entry(void (**i)(void (*)(const char *, ...)), int (**m)(void **, int *, int *),
                     void (*(**f)(void))(void)) {
    *i = init;
    *m = load;
    *f = final;
}
