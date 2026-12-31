/* Just enough of libogc for tests/wii_ds/flow.c to run src/wii/ds_host.c on a PC. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32; typedef int8_t s8;
typedef int lwp_t;
typedef struct { void *data; u32 len; } ioctlv;
#define ATTRIBUTE_ALIGN(n) __attribute__((aligned(n)))
s32 IOS_Ioctlv(s32 fd, s32 ioctl, s32 in, s32 io, ioctlv *v);
s32 IOS_IoctlvFormat(s32 heap, s32 fd, s32 ioctl, const char *format, ...);
static inline s32 IOS_Open(const char *p, int m) { (void)p; (void)m; return 1; }
static inline s32 IOS_Close(s32 f) { (void)f; return 0; }
static inline s32 IOS_Ioctl(s32 f, int c, void *i, int il, void *o, int ol) { (void)f; (void)c; (void)i; (void)il; (void)o; (void)ol; return 0; }
static inline s32 iosCreateHeap(int n) { (void)n; return 1; }
static inline void *iosAlloc(s32 h, int n) { static u8 m[0x1000]; (void)h; (void)n; return m; }
static inline void *SYS_GetArena2Lo(void) { return 0; }
static inline void SYS_SetArena2Lo(void *p) { (void)p; }
static inline void SYS_Report(const char *f, ...) { (void)f; }
static inline int LWP_CreateThread(lwp_t *t, void *(*f)(void *), void *a, void *s, u32 n, u8 p) { (void)t; (void)f; (void)a; (void)s; (void)n; (void)p; return 0; }
static inline int LWP_JoinThread(lwp_t t, void **r) { (void)t; (void)r; return 0; }
static inline void iosFree(s32 h, void *p) { (void)h; (void)p; }
