/*
	Copyright (c) 2026

	This file is part of CavEX2.

	CavEX2 is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX2 is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX2.  If not, see <http://www.gnu.org/licenses/>.
*/

/* Thrown snowballs and eggs, shot arrows (b1.7.3). The server simulates the
 * flight and decides hits; a client gets one CRPC_SPAWN_PROJECTILE and flies
 * the same path itself for drawing. An arrow that hits a block sticks
 * (CRPC_PROJECTILE_STATE), falls again when that block goes and is picked up
 * by players walking into it. */

#include <assert.h>
#include <math.h>
#include <stdlib.h>

#include "../block/aabb.h"
#include "../block/blocks.h"
#include "../block/blocks_data.h"
#include "../game/game_state.h"
#include "../graphics/render_item.h"
#include "../item/inventory.h"
#include "../item/items.h"
#include "../network/client_interface.h"
#include "../network/server_interface.h"
#include "../network/server_local.h"
#include "../network/server_out.h"
#include "../platform/displaylist.h"
#include "../platform/gfx.h"
#include "../platform/texture.h"
#include "../sound/sound.h"
#include "entity.h"
#include "projectile_physics.h"

/* a stuck arrow is collected by a player this close (feet to eye line) */
#define PROJECTILE_PICKUP_RANGE 1.0F
/* push on a player hit by a projectile (blocks/tick) */
#define PROJECTILE_PUSH_SPEED 0.4F
#define PROJECTILE_PUSH_LIFT 0.2F
/* arrow damage: mob health scale (a melee hit is 5) / player hearts */
#define ARROW_MOB_DAMAGE 4
#define ARROW_PLAYER_HEARTS 2
/* a stuck arrow is turned off its flight line by this much per axis
 * (radians, about 9 to 20 degrees, random side) */
#define ARROW_STUCK_TILT_MIN 0.15F
#define ARROW_STUCK_TILT_MAX 0.35F

static float projectile_random_tilt(void) {
	float r = (float)rand() / (float)RAND_MAX;
	float tilt = ARROW_STUCK_TILT_MIN
		+ r * (ARROW_STUCK_TILT_MAX - ARROW_STUCK_TILT_MIN);
	return (rand() & 1) ? tilt : -tilt;
}

/* the block boxes of the projectile's world (projectile_block_boxes) */
static size_t projectile_boxes(void* ctx, int x, int y, int z,
							   struct AABB* out, size_t max) {
	struct entity* e = ctx;
	struct block_data blk;

	if(y < 0 || y >= WORLD_HEIGHT)
		return 0;
	if(!entity_get_block(e, x, y, z, &blk)) {
		/* an unloaded server chunk is not empty space */
		if(!e->on_server || max < 1)
			return 0;
		aabb_setsize(out, 1.0F, 1.0F, 1.0F);
		aabb_translate(out, x, y, z);
		return 1;
	}

	struct block* b = blocks[blk.type];
	if(!b || !b->getBoundingBox)
		return 0;

	struct block_data neighbours[SIDE_MAX];
	for(int k = 0; k < SIDE_MAX; k++) {
		int ox, oy, oz;
		blocks_side_offset((enum side)k, &ox, &oy, &oz);
		if(!entity_get_block(e, x + ox, y + oy, z + oz, neighbours + k))
			neighbours[k] = (struct block_data) {.type = BLOCK_AIR};
	}
	struct block_info info = {
		.block = &blk, .neighbours = neighbours, .x = x, .y = y, .z = z};

	size_t count = b->getBoundingBox(&info, true, NULL);
	if(count == 0)
		return 0;
	struct AABB boxes[count];
	b->getBoundingBox(&info, true, boxes);
	if(count > max)
		count = max;
	for(size_t k = 0; k < count; k++) {
		out[k] = boxes[k];
		aabb_translate(out + k, x, y, z);
	}
	return count;
}

static bool projectile_in_water(struct entity* e) {
	struct block_data blk;
	return entity_get_block(e, floorf(e->pos[0]), floorf(e->pos[1]),
							floorf(e->pos[2]), &blk)
		&& (blk.type == BLOCK_WATER_FLOW || blk.type == BLOCK_WATER_STILL);
}

static void projectile_orient_to_velocity(struct entity* e) {
	float horizontal = sqrtf(e->vel[0] * e->vel[0] + e->vel[2] * e->vel[2]);
	if(horizontal < 1e-6F && fabsf(e->vel[1]) < 1e-6F)
		return;
	e->orient[0] = atan2f(e->vel[0], e->vel[2]);
	e->orient[1] = atan2f(e->vel[1], horizontal);
}

/* One flight tick against the blocks: moves to the first block touched (or
 * the full step). Returns true on a block hit, with its coordinates. The
 * velocity is not changed here. */
static bool projectile_move_blocks(struct entity* e, vec3 to, float* t,
								   int hit_block[3]) {
	enum projectile_kind kind = e->data.projectile.kind;
	glm_vec3_add(e->pos, e->vel, to);
	*t = 1.0F;
	return projectile_sweep_blocks(e->pos, to, projectile_size(kind),
								   projectile_boxes, e, t, hit_block);
}

/* b1.7.3 order: move with the current velocity, then drag and gravity */
static void projectile_finish_step(struct entity* e, vec3 new_pos) {
	bool in_water = projectile_in_water(e);
	glm_vec3_copy(new_pos, e->pos);
	projectile_orient_to_velocity(e);
	projectile_step_velocity(e->data.projectile.kind, e->vel, in_water);
}

static void projectile_send_state(struct entity* e) {
	svout_rpc_send(&(struct client_rpc) {
		.type = CRPC_PROJECTILE_STATE,
		.payload.projectile_state.entity_id = e->id,
		.payload.projectile_state.pos = {e->pos[0], e->pos[1], e->pos[2]},
		.payload.projectile_state.vel = {e->vel[0], e->vel[1], e->vel[2]},
		.payload.projectile_state.stuck = e->data.projectile.stuck,
		.payload.projectile_state.yaw = e->orient[0],
		.payload.projectile_state.pitch = e->orient[1],
	});
}

static void player_box(struct server_player* p, struct AABB* out) {
	float half = 0.3F; /* GUARD_PLAYER_WIDTH / 2 */
	float feet = (float)p->y - 1.62F; /* GUARD_EYE_HEIGHT */
	*out = (struct AABB) {(float)p->x - half, feet, (float)p->z - half,
						  (float)p->x + half, feet + 1.8F, (float)p->z + half};
}

static void projectile_hit_player(struct entity* e, struct server_local* s,
								  int pid) {
	struct server_player* p = s->players[pid];
	if(e->data.projectile.kind == PROJECTILE_ARROW)
		server_local_set_player_health(
			s, pid, p->health - ARROW_PLAYER_HEARTS * HEALTH_PER_HEART);

	float hd = sqrtf(e->vel[0] * e->vel[0] + e->vel[2] * e->vel[2]);
	float hx = hd > 0.01F ? e->vel[0] / hd : 0.0F;
	float hz = hd > 0.01F ? e->vel[2] / hd : 0.0F;
	float push[3] = {hx * PROJECTILE_PUSH_SPEED, PROJECTILE_PUSH_LIFT,
					 hz * PROJECTILE_PUSH_SPEED};
	server_local_guard_knockback(s, pid, push);
	svout_rpc_send(&(struct client_rpc) {
		CRPC_PLAYER_ID(pid)
		.type = CRPC_PLAYER_KNOCKBACK,
		.payload.player_knockback.vel = {push[0], push[1], push[2]},
	});
}

static void projectile_hit_mob(struct entity* e, struct server_local* s,
							   struct entity* mob) {
	/* knocked back along the flight: "from" a point behind the projectile */
	vec3 from;
	glm_vec3_sub(e->pos, e->vel, from);
	int pid = e->data.projectile.owner_id ? (int)e->data.projectile.owner_id - 1
										  : 0;
	short damage
		= e->data.projectile.kind == PROJECTILE_ARROW ? ARROW_MOB_DAMAGE : 0;
	server_local_hit_mob(s, mob, damage, from, pid);
}

/* A stuck arrow touched by a player: survival collects one arrow, creative
 * gets nothing; either way the arrow is gone. Returns true to remove it. */
static bool projectile_try_pickup(struct entity* e, struct server_local* s) {
	enum world_dim dim = server_local_entity_dim(s, e);

	for(int i = 0; i < s->players_cap; i++) {
		struct server_player* p = s->players[i];
		if(!p->active || !p->has_pos || p->dimension != dim)
			continue;
		struct AABB box;
		player_box(p, &box);
		if(e->pos[0] < box.x1 - PROJECTILE_PICKUP_RANGE
		   || e->pos[0] > box.x2 + PROJECTILE_PICKUP_RANGE
		   || e->pos[1] < box.y1 - PROJECTILE_PICKUP_RANGE
		   || e->pos[1] > box.y2 + PROJECTILE_PICKUP_RANGE
		   || e->pos[2] < box.z1 - PROJECTILE_PICKUP_RANGE
		   || e->pos[2] > box.z2 + PROJECTILE_PICKUP_RANGE)
			continue;

		if(p->creative)
			return true;

		struct item_data arrow = {.id = ITEM_ARROW, .count = 1};
		if(!p->active_inventory || !p->active_inventory->logic
		   || !p->active_inventory->logic->on_collect)
			continue;
		uint8_t old_pid = s->active_player_id;
		s->active_player_id = (uint8_t)i;
		p->active_inventory->logic->on_collect(p->active_inventory, &arrow);
		s->active_player_id = old_pid;
		if(arrow.count != 0)
			continue; /* inventory full */

		svout_rpc_send(&(struct client_rpc) {
			CRPC_PLAYER_ID(i)
			.type = CRPC_PICKUP_ITEM,
			.payload.pickup_item.entity_id = e->id,
			.payload.pickup_item.collector_id = 0,
		});
		return true;
	}
	return false;
}

static bool projectile_stuck_server_tick(struct entity* e,
										 struct server_local* s) {
	if(e->data.projectile.age >= PROJECTILE_LIFETIME_TICKS)
		return true;

	struct AABB boxes[8];
	if(projectile_boxes(e, e->data.projectile.stuck_block[0],
						e->data.projectile.stuck_block[1],
						e->data.projectile.stuck_block[2], boxes, 8)
	   == 0) {
		/* its block went: it falls again (b1.7.3) */
		e->data.projectile.stuck = false;
		glm_vec3_zero(e->vel);
		projectile_send_state(e);
		return false;
	}

	return projectile_try_pickup(e, s);
}

static bool projectile_server_tick(struct entity* e, struct server_local* s) {
	assert(e && s);

	glm_vec3_copy(e->pos, e->pos_old);
	glm_vec2_copy(e->orient, e->orient_old);
	e->data.projectile.age++;

	if(e->data.projectile.stuck)
		return projectile_stuck_server_tick(e, s);

	if(e->data.projectile.age >= PROJECTILE_LIFETIME_TICKS)
		return true;

	enum projectile_kind kind = e->data.projectile.kind;
	float size = projectile_size(kind);
	vec3 to;
	float t;
	int hit_block[3];
	bool block_hit = projectile_move_blocks(e, to, &t, hit_block);

	/* the nearest mob or player on the way (before the block) */
	struct entity* hit_mob = NULL;
	int hit_player = -1;
	float best = block_hit ? t : 1.0F;

	dict_entity_it_t it;
	for(dict_entity_it(it, s->entities); !dict_entity_end_p(it);
		dict_entity_next(it)) {
		struct entity* m = dict_entity_ref(it)->value;
		if(m == e || m->type != ENTITY_MONSTER || m->health <= 0
		   || m->world != e->world || !m->getBoundingBox)
			continue;
		struct AABB box;
		float mt;
		m->getBoundingBox(m, &box);
		if(projectile_sweep_box(e->pos, to, size, &box, &mt) && mt <= best) {
			best = mt;
			hit_mob = m;
		}
	}

	enum world_dim dim = server_local_entity_dim(s, e);
	for(int i = 0; i < s->players_cap; i++) {
		struct server_player* p = s->players[i];
		if(!p->active || !p->has_pos || p->dimension != dim)
			continue;
		if((uint32_t)i + 1 == e->data.projectile.owner_id
		   && e->data.projectile.age <= PROJECTILE_IGNORE_OWNER_TICKS)
			continue;
		struct AABB box;
		float pt;
		player_box(p, &box);
		if(projectile_sweep_box(e->pos, to, size, &box, &pt) && pt <= best) {
			best = pt;
			hit_player = i;
			hit_mob = NULL;
		}
	}

	if(hit_mob || hit_player >= 0) {
		glm_vec3_lerp(e->pos, to, best, e->pos);
		if(hit_player >= 0)
			projectile_hit_player(e, s, hit_player);
		else
			projectile_hit_mob(e, s, hit_mob);
		if(kind == PROJECTILE_ARROW)
			server_local_sound(e->data.projectile.owner_id
								   ? (int)e->data.projectile.owner_id - 1 : 0,
							   SOUND_EVENT_PCM, pcm_bowhit1 + rand() % 4,
							   e->pos, 1.0F);
		return true;
	}

	if(block_hit) {
		vec3 at;
		glm_vec3_lerp(e->pos, to, t, at);
		if(kind != PROJECTILE_ARROW) {
			glm_vec3_copy(at, e->pos);
			return true;
		}
		projectile_orient_to_velocity(e);
		/* tilt it a little: stuck exactly along the shot it would be seen
		 * only end-on by the shooter */
		e->orient[0] += projectile_random_tilt();
		e->orient[1] += projectile_random_tilt();
		glm_vec2_copy(e->orient, e->orient_old);
		glm_vec3_copy(at, e->pos);
		glm_vec3_zero(e->vel);
		e->data.projectile.stuck = true;
		e->data.projectile.age = 0;
		for(int k = 0; k < 3; k++)
			e->data.projectile.stuck_block[k] = hit_block[k];
		projectile_send_state(e);
		server_local_sound(e->data.projectile.owner_id
							   ? (int)e->data.projectile.owner_id - 1 : 0,
						   SOUND_EVENT_PCM, pcm_bowhit1 + rand() % 4, e->pos,
						   1.0F);
		return false;
	}

	projectile_finish_step(e, to);
	return false;
}

/* The client flies the same path for drawing; hits are the server's. On a
 * block it stops and waits for the server's stuck state or removal. */
static bool projectile_client_tick(struct entity* e) {
	assert(e);

	glm_vec3_copy(e->pos, e->pos_old);
	glm_vec2_copy(e->orient, e->orient_old);

	if(e->data.projectile.stuck
	   || (e->vel[0] == 0.0F && e->vel[1] == 0.0F && e->vel[2] == 0.0F
		   && e->data.projectile.age > 0 && e->on_ground))
		return false;

	e->data.projectile.age++;
	vec3 to;
	float t;
	int hit_block[3];
	if(projectile_move_blocks(e, to, &t, hit_block)) {
		projectile_orient_to_velocity(e);
		glm_vec3_lerp(e->pos, to, t, e->pos);
		glm_vec3_zero(e->vel);
		e->on_ground = true;
		return false;
	}
	projectile_finish_step(e, to);
	return false;
}

/* half the length of the drawn arrow (1/256 units): 0.35 blocks */
#define ARROW_HALF_LENGTH 90

/* An arrow is flat like tall grass: two crossed quads along the local z
 * axis (the flight direction), both showing the arrow icon. The icon's
 * arrow runs diagonally (tip in the upper right corner, feathers in the lower
 * left), so each quad is a diamond with the tip corner at +z. */
static void projectile_render_arrow(struct item* it, mat4 mv, uint8_t light) {
	static struct displaylist dl;
	static bool dl_ready = false;
	if(!dl_ready) {
		displaylist_init(&dl, 16, 3 * 2 + 2 * 2 + 1);
		dl_ready = true;
	}

	uint16_t s = it->render_data.item.texture_x * 16;
	uint16_t t = it->render_data.item.texture_y * 16;
	const int16_t d = ARROW_HALF_LENGTH;
	/* icon corner -> (across, along) in the quad's plane */
	const struct {
		int16_t across, along;
		uint16_t s, t;
	} corners[4] = {
		{0, d, s + 16, t},        /* upper right: the tip, forward */
		{d, 0, s, t},             /* upper left */
		{0, -d, s, t + 16},       /* lower left: the feathers */
		{-d, 0, s + 16, t + 16},  /* lower right */
	};

	displaylist_reset(&dl);
	for(int plane = 0; plane < 2; plane++) {
		for(int k = 0; k < 4; k++) {
			int16_t a = corners[k].across;
			displaylist_pos(&dl, plane ? 0 : a, plane ? a : 0,
							corners[k].along);
			displaylist_color(&dl, light);
			displaylist_texcoord(&dl, corners[k].s, corners[k].t);
		}
	}

	gfx_bind_texture(&texture_items);
	gfx_matrix_modelview(mv);
	gfx_cull_func(MODE_NONE);
	gfx_lighting(true);
	displaylist_render_immediate(&dl, 8);
	gfx_lighting(false);
	gfx_cull_func(MODE_BACK);
	gfx_matrix_modelview(GLM_MAT4_IDENTITY);
}

static void projectile_render(struct entity* e, mat4 view, float tick_delta) {
	assert(e);

	uint16_t item_id = e->data.projectile.kind == PROJECTILE_ARROW ?
		ITEM_ARROW :
		(e->data.projectile.kind == PROJECTILE_EGG ? ITEM_EGG :
													 ITEM_SNOW_BALL);
	struct item_data data = {.id = item_id, .count = 1};
	struct item* it = item_get(&data);
	if(!it || !it->renderItem)
		return;

	vec3 pos;
	glm_vec3_lerp(e->pos_old, e->pos, tick_delta, pos);

	struct block_data in_block;
	uint8_t light = 0xFF;
	if(entity_get_block(e, floorf(pos[0]), floorf(pos[1]), floorf(pos[2]),
						&in_block))
		light = (in_block.torch_light << 4) | in_block.sky_light;
	render_item_update_light(light);

	if(e->data.projectile.kind != PROJECTILE_ARROW) {
		/* a camera-facing sprite: undo the view rotation */
		mat4 model, rot;
		glm_translate_make(model, pos);
		glm_mat4_identity(rot);
		for(int r = 0; r < 3; r++)
			for(int c = 0; c < 3; c++)
				rot[c][r] = view[r][c];
		glm_mat4_mul(model, rot, model);
		glm_scale_uni(model, 0.25F);
		glm_translate(model, (vec3) {-0.5F, -0.5F, -0.5F});
		mat4 mv;
		glm_mat4_mul(view, model, mv);
		it->renderItem(it, &data, mv, false, R_ITEM_ENV_ENTITY);
		return;
	}

	float yaw = e->orient_old[0]
		+ (e->orient[0] - e->orient_old[0]) * tick_delta;
	float pitch = e->orient_old[1]
		+ (e->orient[1] - e->orient_old[1]) * tick_delta;
	if(fabsf(e->orient[0] - e->orient_old[0]) > GLM_PIf)
		yaw = e->orient[0];

	mat4 model, mv;
	glm_translate_make(model, pos);
	glm_rotate_y(model, yaw, model);
	glm_rotate_x(model, -pitch, model);
	glm_mat4_mul(view, model, mv);
	projectile_render_arrow(it, mv, light);
}

static size_t getBoundingBox(const struct entity* e, struct AABB* out) {
	assert(e && out);
	float size = projectile_size(e->data.projectile.kind);
	aabb_setsize_centered(out, size, size, size);
	aabb_translate(out, e->pos[0], e->pos[1], e->pos[2]);
	return 1;
}

void entity_projectile(uint32_t id, struct entity* e, bool server, void* world,
					   uint8_t kind) {
	assert(e && world);

	entity_default_init(e, server, world);

	e->id = id;
	e->name = NULL;
	e->type = ENTITY_PROJECTILE;
	e->tick_server = projectile_server_tick;
	e->tick_client = projectile_client_tick;
	e->render = projectile_render;
	e->teleport = entity_default_teleport;
	e->getBoundingBox = getBoundingBox;
	e->onRightClick = NULL;
	e->onLeftClick = NULL;
	e->leftClickText = NULL;
	e->rightClickText = NULL;

	e->health = 1;
	e->drop_item = (struct item_data) {.id = 0};

	e->data.projectile.kind = kind <= PROJECTILE_ARROW ? kind : PROJECTILE_SNOWBALL;
	e->data.projectile.owner_id = 0;
	e->data.projectile.age = 0;
	e->data.projectile.stuck = false;
	for(int k = 0; k < 3; k++)
		e->data.projectile.stuck_block[k] = 0;
}
