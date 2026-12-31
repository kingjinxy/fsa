/* ds_image.c against the user's Download Station ROM (or one dspatch.py made from it) and our client. */
#include <assert.h>
#include <string.h>
#include "../../src/wii/ds_image.h"

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint8_t client[1 << 19], image[1 << 19], signed_[1 << 19], blocks[1 << 20];

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *rom = fopen(argv[1], "rb"), *f = fopen(argv[2], "rb");
    assert(rom && f);
    uint32_t n = fread(client, 1, sizeof client, f);

    uint32_t len = ds_station_file(rom, "ds_demo_client.srl", signed_, sizeof signed_);
    assert(len > 0x200);
    assert(ds_crc16(signed_, 0x15E) == (signed_[0x15E] | signed_[0x15F] << 8));
    uint32_t rom_len = le32(signed_ + 0x80); /* the signature follows the program */
    assert(rom_len + 0x88 <= len && !memcmp(signed_ + rom_len, "ac", 2));
    assert(ds_station_file(rom, "icon.nbfp", image, sizeof image) == 0x20);
    assert(ds_station_file(rom, "icon.nbfc", image, sizeof image) == 0x200);
    assert(!ds_station_file(rom, "nothing", image, sizeof image));

    uint32_t b = ds_blocks(signed_, len, blocks, sizeof blocks), size9 = le32(signed_ + 0x2C);
    assert(b && b % DS_BLOCK == 0);
    assert(!memcmp(blocks, signed_ + le32(signed_ + 0x20), size9));
    uint32_t at7 = (size9 + DS_BLOCK - 1) / DS_BLOCK * DS_BLOCK;
    assert(!memcmp(blocks + at7, signed_ + le32(signed_ + 0x30), le32(signed_ + 0x3C)));

    uint32_t h = ds_haxx(client, n, image, sizeof image);
    assert(h && h % 0x200 == 0 && le32(image + 0x80) == h);
    assert(ds_crc16(image, 0x15E) == (image[0x15E] | image[0x15F] << 8));
    assert(!memcmp(image + 0x200, client + le32(client + 0x20), le32(client + 0x2C)));
    assert(!memcmp(image + le32(image + 0x30), client + le32(client + 0x30), le32(client + 0x3C)));
    assert(!ds_haxx(client, 0x1000, image, sizeof image)); /* cut short */

    printf("PASS: station client %u bytes (%u blocks), our program %u -> %u bytes\n", len, b / DS_BLOCK, n, h);
    return 0;
}
