/* The Dolphin DVD API over the extracted disc on SD or USB (src/wii/dvd_shim.c).
   <root>/sys/{fst.bin,boot.bin} and <root>/files/..., as `dolphin-tool extract` writes them. */
#pragma once

/* The game ID of the disc tools/wii_disc.py builds (at 0x80000000 when started from it). */
#define PORT_DISC_ID "XFSE01"
/* dvd_thread.c. dvd_disc_init: at the start of main(), before the game takes the memory the
   apploader put the disc's file table in. dvd_disc_fst: that table, NULL unless started from the
   port's disc. dvd_disc_read: of the disc's partition through IOS, 32-byte aligned, the disc
   offset in words; 0 on failure. */
void dvd_disc_init(void);
const void *dvd_disc_fst(void);
int dvd_disc_read(void *addr, unsigned long length, unsigned long words);

/* Before DVDInit; otherwise DVDInit tries sd:/fsa, then usb:/fsa. */
void OSDvdSetDirectory(const char *root);
/* Before unmounting the card: finishes the read in progress, starts no more, closes the files. */
void dvd_stop(void);

/* Threading underneath: src/wii/dvd_thread.c on the Wii, pthreads in tests/wii_dvd.
   One lock and one condition. dvd_wait is called with the lock held. */
void dvd_lock(void);
void dvd_unlock(void);
void dvd_wait(void);
void dvd_broadcast(void);
void dvd_start(void (*thread)(void));
unsigned long dvd_irq_off(void);
void dvd_irq_restore(unsigned long level);
void dvd_flush(void *addr, unsigned long length);
/* Before a read (0) and after it (its bytes): how long they take goes to the log. */
void dvd_timed(unsigned long bytes);
