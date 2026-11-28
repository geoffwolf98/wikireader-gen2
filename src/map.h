/*
 * zimwiki - map tiles: NAME.MAP, made by ZIMAPS (build_atlas.py) and
 * shown by the map view (app.c).
 *
 * One seamless map per zoom level, cut into 256 x 256 tiles of 1-bit
 * pixels (rows of 32 bytes, MSB the leftmost pixel, a set bit black: the
 * frame buffer's own layout).  Little endian:
 *
 *   header (64 bytes)
 *     0  magic "ZWMP"         4  version (1 or 2, see the index)
 *     8  tile size (256)     12  levels
 *    16  smallest zoom       20  largest zoom
 *    24  start zoom          28  start x, 32 start y (world pixels at the
 *                                start zoom: the centre of the map)
 *   levels (32 bytes each, from offset 64, closest last)
 *     0  zoom   4  first tile x   8  first tile y   12  columns   16  rows
 *    20  index offset (u64)
 *    28  scale, 16.16 fixed point (0 = 1.0): the level is the zoom's map
 *        drawn this much larger, e.g. 1.5 for a step of 1.5 after zoom 17
 *   index (per level, columns x rows, row by row; 8 bytes each)
 *     version 1: 0  offset of the tile's data (u32)   4  its length (u32)
 *     version 2: one u64, the offset in the low 48 bits, the length in the
 *                high 16 (maps over 4 GB)
 *     length 0 is a white tile, or, with the offset all ones (0xFFFFFFFF,
 *     or 2^48 - 1 in version 2), a tile outside the mapped area (hatched)
 *   tile data: a zstd frame of the 8192 byte bitmap, or the bitmap itself
 *   when its length is 8192
 *
 * A map over 4 GB is cut into pieces for FAT32: NAME.MAP, then NAME.M01,
 * NAME.M02 ..., each but the last a power of two in size; read as one file.
 *
 * A world pixel at zoom z is the usual web map one: 256 * 2^z across, times
 * the level's scale.  Zooming in or out goes to the next level, and the
 * position is converted by the ratio of the two levels' sizes.
 */
#ifndef MAP_H
#define MAP_H

#include "zw.h"

#define MAP_MAGIC   0x504d575au	/* "ZWMP" */
#define MAP_VERSION 2	/* the newest read; 1 is read too */
#define MAP_TILE    256
#define MAP_TILE_BYTES (MAP_TILE * MAP_TILE / 8)
#define MAP_LEVELS  24

typedef struct map_level {
	uint32_t z, tx0, ty0, cols, rows;
	uint64_t idx_off;
	uint32_t scale;		/* 16.16, 65536 = 1.0 */
} map_level_t;

typedef struct map_file {
	zw_io_t io;
	uint32_t version, nlev, zmin, zmax;
	uint32_t start_z, start_x, start_y;
	map_level_t lev[MAP_LEVELS];
} map_file_t;

int map_open(map_file_t *m, const zw_io_t *io);
/* the index of the plain (scale 1.0) level for zoom z, or -1 */
int map_find_z(const map_file_t *m, uint32_t z);
/* a level's width in world pixels / 256, as 16.16 */
uint64_t map_level_w(const map_level_t *l);
/* v (world pixels at level from) in world pixels at level to */
int32_t map_convert(const map_file_t *m, int32_t v, int from, int to);
#define MAP_OUTSIDE_OFF 0xffffffffu
/* tile (tx, ty) of level lv into out (MAP_TILE_BYTES): 1 = read, 0 = white,
 * MAP_T_OUTSIDE = outside the mapped area (out cleared for both), < 0 = error */
#define MAP_T_OUTSIDE 2
int map_tile(map_file_t *m, int lv, uint32_t tx, uint32_t ty, uint8_t *out);

#endif
