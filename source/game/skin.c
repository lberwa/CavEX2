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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <direct.h>
#define SKIN_MKDIR(path) _mkdir(path)
#else
#define SKIN_MKDIR(path) mkdir(path, 0755)
#endif

#include "../lodepng/lodepng.h"
#include "../miikit/mii.h"
#include "../parson/parson.h"
#include "mii_parts.h"
#include "skin.h"

static char skin_dir[256] = "saves/skins";

void skin_set_dir(const char* dir) {
	snprintf(skin_dir, sizeof(skin_dir), "%s", dir ? dir : "");
}

uint8_t* skin_decode(const uint8_t* png, size_t len) {
	if(!png || len == 0 || len > SKIN_PNG_MAX)
		return NULL;
	unsigned w, h;
	/* check the size in the header first: lodepng reserves memory for the
	 * claimed size before it decodes anything */
	LodePNGState state;
	lodepng_state_init(&state);
	unsigned err = lodepng_inspect(&w, &h, &state, png, len);
	lodepng_state_cleanup(&state);
	if(err || w != SKIN_W || h != SKIN_H)
		return NULL;
	unsigned char* rgba = NULL;
	if(lodepng_decode32(&rgba, &w, &h, png, len)) {
		free(rgba);
		return NULL;
	}
	if(w != SKIN_W || h != SKIN_H) {
		free(rgba);
		return NULL;
	}
	return rgba;
}

bool skin_encode(const uint8_t* rgba, uint8_t** png, size_t* len) {
	unsigned char* out = NULL;
	size_t n = 0;
	if(lodepng_encode32(&out, &n, rgba, SKIN_W, SKIN_H) || n > SKIN_PNG_MAX) {
		free(out);
		return false;
	}
	*png = out;
	*len = n;
	return true;
}

static bool valid_id(const char* id) {
	if(!id || !*id || strlen(id) > 64)
		return false;
	for(const char* c = id; *c; c++) {
		bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z')
			|| (*c >= '0' && *c <= '9') || *c == '_' || *c == '-';
		if(!ok)
			return false;
	}
	return true;
}

static bool skin_path(const char* id, const char* ext, char* out,
					  size_t size) {
	if(!valid_id(id))
		return false;
	int n = snprintf(out, size, "%s/%s.%s", skin_dir, id, ext);
	return n > 0 && (size_t)n < size;
}

bool skin_load_png(const char* player_id, uint8_t png[SKIN_PNG_MAX],
				   size_t* len) {
	char path[320];
	if(!skin_path(player_id, "png", path, sizeof(path)))
		return false;
	FILE* f = fopen(path, "rb");
	if(!f)
		return false;
	size_t n = fread(png, 1, SKIN_PNG_MAX, f);
	/* one more byte available: the file is too large */
	int extra = fgetc(f);
	fclose(f);
	if(n == 0 || extra != EOF)
		return false;
	*len = n;
	return true;
}

/* creates every directory of skin_dir that is missing */
static void make_dirs(void) {
	char tmp[256];
	snprintf(tmp, sizeof(tmp), "%s", skin_dir);
	for(char* p = tmp + 1; *p; p++) {
		if(*p == '/') {
			*p = 0;
			SKIN_MKDIR(tmp);
			*p = '/';
		}
	}
	SKIN_MKDIR(tmp);
}

static bool write_file(const char* path, const void* data, size_t len) {
	FILE* f = fopen(path, "wb");
	if(!f)
		return false;
	bool ok = fwrite(data, 1, len, f) == len;
	ok = fclose(f) == 0 && ok;
	return ok;
}

static bool mii_empty(const uint8_t* mii) {
	if(!mii)
		return true;
	for(int i = 0; i < SKIN_MII_LEN; i++)
		if(mii[i])
			return false;
	return true;
}

static bool write_json(const char* path, const struct skin_recipe* r,
					   const uint8_t* mii, uint32_t rev, bool dirty) {
	JSON_Value* root = json_value_init_object();
	JSON_Value* parts = json_value_init_array();
	JSON_Value* colors = json_value_init_array();
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		json_array_append_number(json_array(parts), r->part[c]);
		json_array_append_number(json_array(colors), r->color[c]);
	}
	json_object_set_value(json_object(root), "part", parts);
	json_object_set_value(json_object(root), "color", colors);
	json_object_set_number(json_object(root), "rev", rev);
	json_object_set_boolean(json_object(root), "dirty", dirty);
	if(!mii_empty(mii)) {
		char hex[SKIN_MII_LEN * 2 + 1];
		for(int i = 0; i < SKIN_MII_LEN; i++)
			snprintf(hex + i * 2, 3, "%02x", mii[i]);
		json_object_set_string(json_object(root), "mii", hex);
	}
	bool ok = json_serialize_to_file(root, path) == JSONSuccess;
	json_value_free(root);
	return ok;
}

/* writes <id>.png (the bytes as given) and <id>.json */
static bool write_skin(const char* player_id, const uint8_t* png, size_t len,
					   const struct skin_recipe* r, const uint8_t* mii,
					   uint32_t rev, bool dirty) {
	char png_path[320], json_path[320];
	if(!skin_path(player_id, "png", png_path, sizeof(png_path))
	   || !skin_path(player_id, "json", json_path, sizeof(json_path)))
		return false;
	make_dirs();
	return write_file(png_path, png, len)
		&& write_json(json_path, r, mii, rev, dirty);
}

bool skin_save_parts(const char* player_id, const uint8_t* blob, size_t len) {
	char path[320];
	if(!skin_path(player_id, "miip", path, sizeof(path)) || !blob || !len)
		return false;
	make_dirs();
	return write_file(path, blob, len);
}

bool skin_load_parts(const char* player_id, uint8_t** blob, size_t* len) {
	char path[320];
	if(!skin_path(player_id, "miip", path, sizeof(path)))
		return false;
	FILE* f = fopen(path, "rb");
	if(!f)
		return false;
	uint8_t* d = malloc(MII_PARTS_MAX);
	size_t n = d ? fread(d, 1, MII_PARTS_MAX, f) : 0;
	/* one more byte available: too large */
	bool ok = n > 0 && fgetc(f) == EOF;
	fclose(f);
	if(!ok) {
		free(d);
		return false;
	}
	*blob = d;
	*len = n;
	return true;
}

bool skin_save(const char* player_id, const uint8_t* rgba,
			   const struct skin_recipe* r, const uint8_t* mii) {
	uint32_t rev = 0;
	bool dirty;
	if(!skin_sync_state(player_id, &rev, &dirty))
		rev = 0;
	uint8_t* png;
	size_t len;
	if(!skin_encode(rgba, &png, &len))
		return false;
	bool ok = write_skin(player_id, png, len, r, mii, rev, true);
	free(png);
	/* parts belong to a Mii */
	char path[320];
	if(ok && mii_empty(mii) && skin_path(player_id, "miip", path, sizeof(path)))
		remove(path);
	return ok;
}

bool skin_store(const char* player_id, const uint8_t* png, size_t len,
				const struct skin_recipe* r, const uint8_t* mii, uint32_t rev) {
	uint8_t* rgba = skin_decode(png, len);
	if(!rgba)
		return false;
	free(rgba);
	bool ok = write_skin(player_id, png, len, r, mii, rev, false);
	/* parts belong to a Mii */
	char path[320];
	if(ok && mii_empty(mii) && skin_path(player_id, "miip", path, sizeof(path)))
		remove(path);
	return ok;
}

bool skin_sync_state(const char* player_id, uint32_t* rev, bool* dirty) {
	char path[320];
	if(!skin_path(player_id, "json", path, sizeof(path)))
		return false;
	JSON_Value* root = json_parse_file(path);
	JSON_Object* o = json_object(root);
	bool ok = o != NULL;
	if(ok) {
		double v = json_object_get_number(o, "rev");
		*rev = (v > 0 && v < 4294967296.0) ? (uint32_t)v : 0;
		/* files from before the sync count as edited here */
		int d = json_object_get_boolean(o, "dirty");
		*dirty = d != 0;
	}
	json_value_free(root);
	return ok;
}

bool skin_mark_synced(const char* player_id, uint32_t rev) {
	char path[320];
	struct skin_recipe r;
	uint8_t mii[SKIN_MII_LEN];
	if(!skin_path(player_id, "json", path, sizeof(path))
	   || !skin_load_recipe(player_id, &r))
		return false;
	bool has_mii = skin_load_mii(player_id, mii);
	return write_json(path, &r, has_mii ? mii : NULL, rev, false);
}

bool skin_mii_valid(const uint8_t* raw) {
	return !skin_mii_problem(raw)[0];
}

const char* skin_mii_problem(const uint8_t* raw) {
	if(mii_empty(raw))
		return "no Mii";
	mii m;
	mii_unpack(raw, &m);
	const char* why = NULL;
	if(mii_check(&m, &why) == MII_OK)
		return "";
	return why ? why : "invalid";
}

bool skin_load_mii(const char* player_id, uint8_t mii[SKIN_MII_LEN]) {
	char path[320];
	if(!skin_path(player_id, "json", path, sizeof(path)))
		return false;
	JSON_Value* root = json_parse_file(path);
	const char* hex = json_object_get_string(json_object(root), "mii");
	bool ok = hex && strlen(hex) == SKIN_MII_LEN * 2;
	uint8_t out[SKIN_MII_LEN];
	for(int i = 0; ok && i < SKIN_MII_LEN; i++) {
		unsigned v;
		char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
		char* end;
		v = (unsigned)strtoul(pair, &end, 16);
		ok = *end == 0;
		out[i] = (uint8_t)v;
	}
	json_value_free(root);
	if(!ok || mii_empty(out))
		return false;
	memcpy(mii, out, SKIN_MII_LEN);
	return true;
}

bool skin_load_recipe(const char* player_id, struct skin_recipe* r) {
	char path[320];
	if(!skin_path(player_id, "json", path, sizeof(path)))
		return false;
	JSON_Value* root = json_parse_file(path);
	JSON_Array* parts = json_object_get_array(json_object(root), "part");
	JSON_Array* colors = json_object_get_array(json_object(root), "color");
	bool ok = parts && colors && json_array_get_count(parts) == SKIN_CAT_COUNT
		&& json_array_get_count(colors) == SKIN_CAT_COUNT;
	if(ok) {
		for(int c = 0; c < SKIN_CAT_COUNT; c++) {
			double p = json_array_get_number(parts, c);
			double k = json_array_get_number(colors, c);
			r->part[c] = (p >= 0 && p < 256) ? (uint8_t)p : 0;
			r->color[c] = (k >= 0 && k < 256) ? (uint8_t)k : 0;
		}
	}
	json_value_free(root);
	return ok;
}

void skin_delete(const char* player_id) {
	char path[320];
	if(skin_path(player_id, "png", path, sizeof(path)))
		remove(path);
	if(skin_path(player_id, "json", path, sizeof(path)))
		remove(path);
	if(skin_path(player_id, "miip", path, sizeof(path)))
		remove(path);
}
