/*
	Copyright (c) 2026 lberwa

	This file is part of CavEX.

	CavEX is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <stdlib.h>
#include <string.h>

#include "mii_parts.h"

#define MAGIC 0x4D494950u /* 'MIIP' */
#define VERSION 1

uint32_t mii_parts_tex_size(int w, int h) {
	return (uint32_t)((w + 3) / 4) * (uint32_t)((h + 3) / 4) * 32u;
}

/* ---- writing ---- */

struct out_buf {
	uint8_t* data;
	size_t len, cap;
	bool bad;
};

static void put(struct out_buf* b, const void* p, size_t n) {
	if(b->bad)
		return;
	if(b->len + n > MII_PARTS_MAX) {
		b->bad = true;
		return;
	}
	if(b->len + n > b->cap) {
		size_t cap = b->cap ? b->cap : 4096;
		while(cap < b->len + n)
			cap *= 2;
		uint8_t* d = realloc(b->data, cap);
		if(!d) {
			b->bad = true;
			return;
		}
		b->data = d;
		b->cap = cap;
	}
	memcpy(b->data + b->len, p, n);
	b->len += n;
}

static void put8(struct out_buf* b, uint8_t v) {
	put(b, &v, 1);
}

static void put16(struct out_buf* b, uint16_t v) {
	uint8_t d[2] = {(uint8_t)(v >> 8), (uint8_t)v};
	put(b, d, 2);
}

static void put32(struct out_buf* b, uint32_t v) {
	uint8_t d[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8),
					(uint8_t)v};
	put(b, d, 4);
}

static void putf(struct out_buf* b, float f) {
	uint32_t v;
	memcpy(&v, &f, 4);
	put32(b, v);
}

bool mii_parts_write(const struct mii_parts* p, uint8_t** out, size_t* len) {
	struct out_buf b = {NULL, 0, 0, false};
	put32(&b, MAGIC);
	put16(&b, VERSION);
	const float scalars[] = {
		p->body_scale[0], p->body_scale[1], p->head_y,	 p->shoulder[0],
		p->shoulder[1],	  p->shoulder[2],	p->hip[0],	 p->hip[1],
		p->hip[2],		  p->arm_len,		p->shoe[0], p->shoe[1],
	};
	for(size_t i = 0; i < sizeof(scalars) / sizeof(scalars[0]); i++)
		putf(&b, scalars[i]);

	put8(&b, MII_PARTS_TEXTURES);
	for(int i = 0; i < MII_PARTS_TEXTURES; i++) {
		const struct mii_parts_tex* t = p->tex + i;
		bool has = t->w && t->h && t->rgb5a3;
		put16(&b, has ? t->w : 0);
		put16(&b, has ? t->h : 0);
		put8(&b, t->wrap_s);
		put8(&b, t->wrap_t);
		if(has)
			put(&b, t->rgb5a3, mii_parts_tex_size(t->w, t->h));
	}

	put8(&b, MII_PARTS_COUNT);
	for(int i = 0; i < MII_PARTS_COUNT; i++) {
		const struct mii_parts_mesh* m = p->part + i;
		bool has = m->nverts && m->pos && m->nrm && m->st && m->idx;
		uint16_t n = has ? m->nverts : 0;
		put16(&b, n);
		if(!n)
			continue;
		put8(&b, m->pos_frac);
		put8(&b, m->st_frac);
		put32(&b, m->color);
		put8(&b, (uint8_t)m->tex);
		put8(&b, m->flip);
		for(int k = 0; k < 3 * n; k++)
			put16(&b, (uint16_t)m->pos[k]);
		put(&b, m->nrm, 3u * n);
		for(int k = 0; k < 2 * n; k++)
			put16(&b, (uint16_t)m->st[k]);
		put32(&b, m->corners);
		for(uint32_t k = 0; k < m->corners; k++)
			put16(&b, m->idx[k]);
	}

	if(b.bad) {
		free(b.data);
		return false;
	}
	*out = b.data;
	*len = b.len;
	return true;
}

/* ---- reading ---- */

struct in_buf {
	const uint8_t* p;
	size_t left;
	bool bad;
};

static const uint8_t* take(struct in_buf* r, size_t n) {
	if(r->bad || n > r->left) {
		r->bad = true;
		return NULL;
	}
	const uint8_t* p = r->p;
	r->p += n;
	r->left -= n;
	return p;
}

static uint8_t get8(struct in_buf* r) {
	const uint8_t* p = take(r, 1);
	return p ? p[0] : 0;
}

static uint16_t get16(struct in_buf* r) {
	const uint8_t* p = take(r, 2);
	return p ? (uint16_t)(p[0] << 8 | p[1]) : 0;
}

static uint32_t get32(struct in_buf* r) {
	const uint8_t* p = take(r, 4);
	return p ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16
			| (uint32_t)p[2] << 8 | p[3]
			 : 0;
}

static float getf(struct in_buf* r) {
	uint32_t v = get32(r);
	float f;
	memcpy(&f, &v, 4);
	return f;
}

void mii_parts_free(struct mii_parts* p) {
	for(int i = 0; i < MII_PARTS_TEXTURES; i++)
		free(p->tex[i].rgb5a3);
	for(int i = 0; i < MII_PARTS_COUNT; i++) {
		free(p->part[i].pos);
		free(p->part[i].nrm);
		free(p->part[i].st);
		free(p->part[i].idx);
	}
	memset(p, 0, sizeof(*p));
}

static bool parse(struct in_buf* r, struct mii_parts* p) {
	if(get32(r) != MAGIC || get16(r) != VERSION)
		return false;
	float* scalars[] = {
		&p->body_scale[0], &p->body_scale[1], &p->head_y,  &p->shoulder[0],
		&p->shoulder[1],   &p->shoulder[2],	  &p->hip[0],  &p->hip[1],
		&p->hip[2],		   &p->arm_len,		  &p->shoe[0], &p->shoe[1],
	};
	for(size_t i = 0; i < sizeof(scalars) / sizeof(scalars[0]); i++) {
		float f = getf(r);
		/* no NaN or absurd sizes */
		if(!(f > -10000.0F && f < 10000.0F))
			return false;
		*scalars[i] = f;
	}

	if(get8(r) != MII_PARTS_TEXTURES)
		return false;
	for(int i = 0; i < MII_PARTS_TEXTURES; i++) {
		struct mii_parts_tex* t = p->tex + i;
		t->w = get16(r);
		t->h = get16(r);
		t->wrap_s = get8(r);
		t->wrap_t = get8(r);
		if(r->bad || t->wrap_s > 2 || t->wrap_t > 2
		   || t->w > MII_PARTS_TEX_MAX || t->h > MII_PARTS_TEX_MAX
		   || !t->w != !t->h)
			return false;
		if(!t->w)
			continue;
		uint32_t n = mii_parts_tex_size(t->w, t->h);
		const uint8_t* d = take(r, n);
		if(!d || !(t->rgb5a3 = malloc(n)))
			return false;
		memcpy(t->rgb5a3, d, n);
	}

	if(get8(r) != MII_PARTS_COUNT)
		return false;
	for(int i = 0; i < MII_PARTS_COUNT; i++) {
		struct mii_parts_mesh* m = p->part + i;
		m->nverts = get16(r);
		if(r->bad)
			return false;
		if(!m->nverts)
			continue;
		uint16_t n = m->nverts;
		m->pos_frac = get8(r);
		m->st_frac = get8(r);
		m->color = get32(r);
		m->tex = (int8_t)get8(r);
		m->flip = get8(r);
		if(m->pos_frac > 15 || m->st_frac > 15 || m->flip > 1 || m->tex < -1
		   || m->tex >= MII_PARTS_TEXTURES
		   || (m->tex >= 0 && !p->tex[m->tex].w))
			return false;
		m->pos = malloc(sizeof(int16_t) * 3 * n);
		m->nrm = malloc(3u * n);
		m->st = malloc(sizeof(int16_t) * 2 * n);
		if(!m->pos || !m->nrm || !m->st)
			return false;
		for(int k = 0; k < 3 * n; k++)
			m->pos[k] = (int16_t)get16(r);
		const uint8_t* nrm = take(r, 3u * n);
		if(!nrm)
			return false;
		memcpy(m->nrm, nrm, 3u * n);
		for(int k = 0; k < 2 * n; k++)
			m->st[k] = (int16_t)get16(r);
		m->corners = get32(r);
		if(r->bad || m->corners % 3 || m->corners > r->left / 2)
			return false;
		m->idx = malloc(sizeof(uint16_t) * (m->corners ? m->corners : 1));
		if(!m->idx)
			return false;
		for(uint32_t k = 0; k < m->corners; k++) {
			m->idx[k] = get16(r);
			if(m->idx[k] >= n)
				return false;
		}
	}
	return !r->bad && r->left == 0;
}

bool mii_parts_parse(const uint8_t* blob, size_t len, struct mii_parts* out) {
	if(!blob || len > MII_PARTS_MAX)
		return false;
	struct in_buf r = {blob, len, false};
	struct mii_parts p;
	memset(&p, 0, sizeof(p));
	if(!parse(&r, &p)) {
		mii_parts_free(&p);
		return false;
	}
	*out = p;
	return true;
}

void mii_parts_rgba(const struct mii_parts_tex* t, uint8_t* rgba) {
	int tw = (t->w + 3) / 4, th = (t->h + 3) / 4;
	const uint8_t* in = t->rgb5a3;
	for(int ty = 0; ty < th; ty++) {
		for(int tx = 0; tx < tw; tx++, in += 32) {
			for(int k = 0; k < 16; k++) {
				int x = tx * 4 + k % 4, y = ty * 4 + k / 4;
				if(x >= t->w || y >= t->h)
					continue;
				uint16_t v = (uint16_t)(in[2 * k] << 8 | in[2 * k + 1]);
				uint8_t* o = rgba + 4 * (y * t->w + x);
				if(v & 0x8000) {
					o[0] = (uint8_t)(((v >> 10) & 31) * 255 / 31);
					o[1] = (uint8_t)(((v >> 5) & 31) * 255 / 31);
					o[2] = (uint8_t)((v & 31) * 255 / 31);
					o[3] = 255;
				} else {
					o[0] = (uint8_t)(((v >> 8) & 15) * 17);
					o[1] = (uint8_t)(((v >> 4) & 15) * 17);
					o[2] = (uint8_t)((v & 15) * 17);
					o[3] = (uint8_t)(((v >> 12) & 7) * 255 / 7);
				}
			}
		}
	}
}
