/* The Dolphin DVD API over the extracted disc on SD or USB (src/wii/dvd_shim.c).
   <root>/sys/{fst.bin,boot.bin} and <root>/files/..., as `dolphin-tool extract` writes them. */
#pragma once

/* Before DVDInit; otherwise DVDInit tries sd:/fsa, then usb:/fsa. */
void OSDvdSetDirectory(const char *root);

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
