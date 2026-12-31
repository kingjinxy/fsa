/* What the Wii sends a DS over Download Play, made from the user's own DS Download Station ROM and
   our DS client. No Wii code here, so tests/wii_ds runs it on a PC.
   Ported from FIX94/wii-ds-rom-sender source/ndsfile.c (MIT, Copyright (C) 2017 FIX94;
   tests/ds_wireless/wii/LICENSE.wii-ds-rom-sender). The loader bytes are HaxxStation's
   (Gericom/dspatch), as that project carries them. LZO compression is left out: it only shortens
   the transfer. */
#include <string.h>
#include "ds_image.h"

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24; }

static int read_at(FILE *f, uint32_t at, void *buf, uint32_t len) {
    return !fseek(f, at, SEEK_SET) && fread(buf, 1, len, f) == len;
}

/* The file called name anywhere in the ROM's file system: its length, or 0. */
uint32_t ds_station_file(FILE *rom, const char *name, uint8_t *out, uint32_t max) {
    static uint8_t fnt[0x4000];
    uint8_t h[16];
    if (!read_at(rom, 0x40, h, 16)) return 0;
    uint32_t fnt_at = le32(h), fnt_len = le32(h + 4), fat_at = le32(h + 8);
    if (fnt_len < 8 || fnt_len > sizeof fnt || !read_at(rom, fnt_at, fnt, fnt_len)) return 0;
    /* the root's entry: where the name lists start, and the first file's number */
    uint32_t i = le32(fnt), id = fnt[4] | fnt[5] << 8, want = strlen(name);
    while (i < fnt_len) {
        uint8_t n = fnt[i++];
        if (!n) continue;                          /* a directory ends */
        if (n & 0x80) { i += (n & 0x7F) + 2; continue; } /* a subdirectory's name and number */
        if (n == want && i + n <= fnt_len && !memcmp(fnt + i, name, n)) {
            uint8_t at[8];
            if (!read_at(rom, fat_at + id * 8, at, 8)) return 0;
            uint32_t from = le32(at), len = le32(at + 4) - from;
            return from && len && len <= max && read_at(rom, from, out, len) ? len : 0;
        }
        i += n, id++;
    }
    return 0;
}

uint16_t ds_crc16(const uint8_t *p, uint32_t len) {
    uint16_t crc = 0xFFFF;
    while (len--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (0xA001 & -(crc & 1));
    }
    return crc;
}

static const uint8_t loader[] = {
	0x44, 0x30, 0x9F, 0xE5, 0x2C, 0x00, 0x93, 0xE5, 0x2C, 0x10, 0x9F, 0xE5,
	0x01, 0x00, 0x40, 0xE0, 0x28, 0x10, 0x9F, 0xE5, 0x01, 0x00, 0x80, 0xE0,
	0x24, 0x10, 0x9F, 0xE5, 0x24, 0x20, 0x9F, 0xE5, 0x28, 0xE0, 0x9F, 0xE5,
	0x3E, 0xFF, 0x2F, 0xE1, 0x24, 0xE0, 0x9F, 0xE5, 0x3E, 0xFF, 0x2F, 0xE1,
	0x01, 0x00, 0xA0, 0xE3, 0x1C, 0xE0, 0x9F, 0xE5, 0x1E, 0xFF, 0x2F, 0xE1,
	0x00, 0xAE, 0x11, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
	0x20, 0x6D, 0x11, 0x00, 0x40, 0xE8, 0x3F, 0x02, 0x08, 0xBB, 0x32, 0x02,
	0x24, 0xAF, 0x32, 0x02, 0x78, 0x3A, 0x32, 0x02
};

/* HaxxStation's wrapping of an unsigned program, for the Download Station client to start. Returns
   the length. The ARM7 part must load into main RAM (ours does); the sender's fix for one that
   doesn't is left out. */
uint32_t ds_haxx(const uint8_t *nds, uint32_t len, uint8_t *out, uint32_t max) {
    if (len < 0x200) return 0;
    uint32_t off9 = le32(nds + 0x20), size9 = le32(nds + 0x2C);
    uint32_t off7 = le32(nds + 0x30), ram7 = le32(nds + 0x38), size7 = le32(nds + 0x3C);
    if (off9 > len || size9 > len - off9 || off7 > len || size7 > len - off7 || ram7 >= 0x03000000) return 0;
    uint32_t to9 = 0x200, to7 = to9 + ((size9 + 0x1FF) & ~0x1FFu);
    uint32_t total = to7 + ((size7 + 0x1FF) & ~0x1FFu);
    if (total > max) return 0;
    memset(out, 0, total);
    memcpy(out, "HOMEBREW", 8);
    memset(out + 0xC, '#', 4);
    out[0x14] = 0xB;
    put32(out + 0x20, 0x180);              /* the "ARM9 program" is the loader ... */
    put32(out + 0x24, le32(nds + 0x24));
    put32(out + 0x28, 0x02332C40);         /* ... written over rsa_GetDecodedHash */
    put32(out + 0x2C, 0x100);
    put32(out + 0x30, to7);
    put32(out + 0x34, le32(nds + 0x34));
    put32(out + 0x38, ram7);
    put32(out + 0x3C, size7);
    put32(out + 0x80, total);
    memcpy(out + 0xC0, nds + 0xC0, 0x9E);  /* the logo */
    uint16_t crc = ds_crc16(out, 0x15E);
    out[0x15E] = crc, out[0x15F] = crc >> 8;
    memcpy(out + 0x180, loader, sizeof loader);
    put32(out + 0x180 + 0x3C, to7);        /* where the loader finds the real program */
    put32(out + 0x180 + 0x40, to9);
    put32(out + 0x180 + 0x44, le32(nds + 0x28));
    put32(out + 0x180 + 0x48, size9);
    memcpy(out + to9, nds + off9, size9);
    memcpy(out + to7, nds + off7, size7);
    return total;
}

/* A signed program's ARM9 and ARM7 parts as the DS asks for them, in DS_BLOCK pieces. A part's last,
   short piece is filled with the end of the one before. Returns the length. */
uint32_t ds_blocks(const uint8_t *nds, uint32_t len, uint8_t *out, uint32_t max) {
    uint32_t total = 0;
    for (int part = 0; part < 2; part++) {
        if (len < 0x160) return 0;
        uint32_t off = le32(nds + 0x20 + 0x10 * part), size = le32(nds + 0x2C + 0x10 * part);
        uint32_t whole = size - size % DS_BLOCK, rounded = whole + (size > whole ? DS_BLOCK : 0);
        if (off > len || size > len - off || size < DS_BLOCK || rounded > max - total) return 0;
        memcpy(out + total, nds + off, whole);
        if (size > whole) {
            memcpy(out + total + whole, nds + off + whole - DS_BLOCK, DS_BLOCK);
            memcpy(out + total + whole, nds + off + whole, size - whole);
        }
        total += rounded;
    }
    return total;
}
