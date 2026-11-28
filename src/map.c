/*
 * zimwiki - map tiles (see map.h)
 */
#include <string.h>
#include "map.h"
#define ZSTD_STATIC_LINKING_ONLY
#include "zstd.h"

int map_open(map_file_t *m, const zw_io_t *io)
{
	uint8_t hdr[64], lv[32];
	uint32_t i;
	int r;
	memset(m, 0, sizeof(*m));
	m->io = *io;
	if ((r = zw_io_read(io, 0, hdr, sizeof(hdr))) < 0)
		return r;
	m->version = zw_rd32(hdr + 4);
	if (zw_rd32(hdr) != MAP_MAGIC || m->version < 1 || m->version > MAP_VERSION ||
	    zw_rd32(hdr + 8) != MAP_TILE)
		return ZW_EFORMAT;
	m->nlev = zw_rd32(hdr + 12);
	m->zmin = zw_rd32(hdr + 16);
	m->zmax = zw_rd32(hdr + 20);
	m->start_z = zw_rd32(hdr + 24);
	m->start_x = zw_rd32(hdr + 28);
	m->start_y = zw_rd32(hdr + 32);
	if (!m->nlev || m->nlev > MAP_LEVELS || m->zmin > m->zmax || m->zmax > 22)
		return ZW_EFORMAT;
	for (i = 0; i < m->nlev; ++i) {
		map_level_t *l = &m->lev[i];
		if ((r = zw_io_read(io, 64 + 32 * i, lv, sizeof(lv))) < 0)
			return r;
		l->z = zw_rd32(lv);
		l->tx0 = zw_rd32(lv + 4);
		l->ty0 = zw_rd32(lv + 8);
		l->cols = zw_rd32(lv + 12);
		l->rows = zw_rd32(lv + 16);
		l->idx_off = zw_rd64(lv + 20);
		l->scale = zw_rd32(lv + 28) ? zw_rd32(lv + 28) : 65536;
		if (i && map_level_w(l) <= map_level_w(&m->lev[i - 1]))
			return ZW_EFORMAT;	/* closest last */
		if (l->z > 22 || !l->cols || !l->rows || l->scale < 32768 || l->scale > 4 * 65536 ||
		    l->idx_off + (uint64_t)l->cols * l->rows * 8 > io->size)
			return ZW_EFORMAT;
	}
	if (map_find_z(m, m->start_z) < 0)
		m->start_z = m->lev[0].z;
	return ZW_OK;
}

int map_find_z(const map_file_t *m, uint32_t z)
{
	uint32_t i;
	for (i = 0; i < m->nlev; ++i)
		if (m->lev[i].z == z && m->lev[i].scale == 65536)
			return (int)i;
	return -1;
}

uint64_t map_level_w(const map_level_t *l)
{
	return ((uint64_t)1 << l->z) * l->scale;
}

int32_t map_convert(const map_file_t *m, int32_t v, int from, int to)
{
	int64_t wf = (int64_t)map_level_w(&m->lev[from]), wt = (int64_t)map_level_w(&m->lev[to]);
	return (int32_t)((int64_t)v * wt / wf);
}

static void *map_zalloc(void *opaque, size_t size)
{
	(void)opaque;
	return zw_alloc(size);
}

static void map_zfree(void *opaque, void *q)
{
	(void)opaque;
	zw_free(q);
}

int map_tile(map_file_t *m, int lv, uint32_t tx, uint32_t ty, uint8_t *out)
{
	static ZSTD_DCtx *dctx;
	static uint8_t cbuf[MAP_TILE_BYTES];
	const map_level_t *l = lv >= 0 && (uint32_t)lv < m->nlev ? &m->lev[lv] : NULL;
	uint8_t ent[8];
	uint64_t off, outside;
	uint32_t len;
	size_t r;
	int e;
	memset(out, 0, MAP_TILE_BYTES);
	if (!l || tx < l->tx0 || ty < l->ty0 || tx - l->tx0 >= l->cols || ty - l->ty0 >= l->rows)
		return MAP_T_OUTSIDE;
	if ((e = zw_io_read(&m->io, l->idx_off + 8 * ((uint64_t)(ty - l->ty0) * l->cols + (tx - l->tx0)),
			    ent, 8)) < 0)
		return e;
	if (m->version >= 2) {
		uint64_t v = zw_rd64(ent);
		off = v & (((uint64_t)1 << 48) - 1);
		len = (uint32_t)(v >> 48);
		outside = ((uint64_t)1 << 48) - 1;
	} else {
		off = zw_rd32(ent);
		len = zw_rd32(ent + 4);
		outside = MAP_OUTSIDE_OFF;
	}
	if (!len)
		return off == outside ? MAP_T_OUTSIDE : 0;
	if (len == MAP_TILE_BYTES)
		return (e = zw_io_read(&m->io, off, out, len)) < 0 ? e : 1;
	if (len > sizeof(cbuf))
		return ZW_EFORMAT;
	if ((e = zw_io_read(&m->io, off, cbuf, len)) < 0)
		return e;
	if (!dctx) {
		static const ZSTD_customMem mem = { map_zalloc, map_zfree, NULL };
		if (!(dctx = ZSTD_createDCtx_advanced(mem)))
			return ZW_ENOMEM;
	}
	r = ZSTD_decompressDCtx(dctx, out, MAP_TILE_BYTES, cbuf, len);
	if (ZSTD_isError(r) || r != MAP_TILE_BYTES) {
		memset(out, 0, MAP_TILE_BYTES);
		return ZW_EFORMAT;
	}
	return 1;
}
