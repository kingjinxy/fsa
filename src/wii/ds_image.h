/* See ds_image.c. */
#include <stdint.h>
#include <stdio.h>

#define DS_BLOCK 0x1EA /* program bytes in one Download Play packet */

uint32_t ds_station_file(FILE *rom, const char *name, uint8_t *out, uint32_t max);
uint16_t ds_crc16(const uint8_t *p, uint32_t len);
uint32_t ds_haxx(const uint8_t *nds, uint32_t len, uint8_t *out, uint32_t max);
uint32_t ds_blocks(const uint8_t *nds, uint32_t len, uint8_t *out, uint32_t max);
