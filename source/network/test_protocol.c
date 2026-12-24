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

/* Network protocol tests (PC only): wire encoding, RPC round trips for every
 * message type, truncation handling and a real loopback TCP session with
 * handshake, keep-alive and chunk transfer. Run: ./test_protocol */

#ifdef PROTO_TESTING

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "net_conn.h"
#include "net_socket.h"
#include "protocol.h"
#include "skin_table.h"
#include "../game/mii_parts.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...)                                                       \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
			printf(__VA_ARGS__);                                               \
			printf("\n");                                                      \
		}                                                                      \
	} while(0)

static uint32_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static uint32_t rng_state = 12345;
static uint8_t rnd8(void) {
	rng_state = rng_state * 1103515245u + 12345u;
	return (uint8_t)(rng_state >> 16);
}

/* ------------------------------------------------- chunk buffer "pool" */

static int chunk_bufs_live = 0;
static uint8_t* test_chunk_alloc(void) {
	chunk_bufs_live++;
	return malloc(PROTO_CHUNK_MAX_RAW);
}
static void test_chunk_release(uint8_t* b) {
	chunk_bufs_live--;
	free(b);
}
static uint8_t* test_chunk_alloc_empty(void) {
	return NULL;
}

/* ------------------------------------------------------------ wire tests */

static void test_wire(void) {
	struct wire_buf b;
	wire_init(&b);
	wire_u32(&b, 0x01020304u);
	wire_f32(&b, 1.0f);
	wire_i16(&b, -2);
	wire_f64(&b, -0.5);
	wire_str(&b, "Wii");

	static const uint8_t expect[] = {
		0x01, 0x02, 0x03, 0x04,                         /* u32 */
		0x3F, 0x80, 0x00, 0x00,                         /* 1.0f */
		0xFF, 0xFE,                                     /* -2 */
		0xBF, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* -0.5 */
		0x00, 0x03, 'W', 'i', 'i',                      /* str */
	};
	CHECK(b.len == sizeof(expect) && !memcmp(b.data, expect, sizeof(expect)),
		  "wire byte order");

	struct wire_reader r;
	wire_reader_init(&r, b.data, b.len);
	CHECK(wire_get_u32(&r) == 0x01020304u, "get u32");
	CHECK(wire_get_f32(&r) == 1.0f, "get f32");
	CHECK(wire_get_i16(&r) == -2, "get i16");
	CHECK(wire_get_f64(&r) == -0.5, "get f64");
	char s[8];
	wire_get_str(&r, s, sizeof(s));
	CHECK(!strcmp(s, "Wii") && !r.err && wire_remaining(&r) == 0, "get str");
	CHECK(wire_get_u8(&r) == 0 && r.err, "read past end sets err");
	wire_free(&b);
}

/* ---------------------------------------------- generic RPC round trips */

/* encode(decode(encode(x))) must equal encode(x), and every truncated
 * prefix must fail cleanly */
/* Random payload bytes can hold invalid values (a bool of 0x02, a dimension
 * of 17): normalize them with one decode pass first, then check symmetry. */
static void normalize_server(struct server_rpc* c) {
	struct wire_buf t;
	wire_init(&t);
	proto_write_server_rpc(&t, c, 0);
	struct wire_reader r;
	wire_reader_init(&r, t.data, t.len);
	uint16_t id;
	struct server_rpc n;
	if(proto_read_server_rpc(&r, &n, &id) == PROTO_OK)
		*c = n;
	wire_free(&t);
}

static void normalize_client(struct client_rpc* c) {
	struct wire_buf t;
	wire_init(&t);
	proto_write_client_rpc(&t, c, 0);
	struct wire_reader r;
	wire_reader_init(&r, t.data, t.len);
	uint16_t id;
	struct client_rpc n;
	if(proto_read_client_rpc(&r, &n, &id, NULL, NULL) == PROTO_OK)
		*c = n;
	wire_free(&t);
}

static void check_server_roundtrip(const struct server_rpc* in, const char* name) {
	struct wire_buf a, b;
	wire_init(&a);
	wire_init(&b);
	CHECK(proto_write_server_rpc(&a, in, 0x1234), "%s: encode", name);

	struct server_rpc out;
	uint16_t net_id = 0;
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	enum proto_result res = proto_read_server_rpc(&r, &out, &net_id);
	CHECK(res == PROTO_OK && net_id == 0x1234 && out.type == in->type,
		  "%s: decode", name);
	CHECK(wire_remaining(&r) == 0, "%s: trailing bytes", name);

	if(res == PROTO_OK) {
		proto_write_server_rpc(&b, &out, net_id);
		CHECK(a.len == b.len && !memcmp(a.data, b.data, a.len),
			  "%s: re-encode differs", name);
		if(out.type == SRPC_LOAD_WORLD)
			string_clear(out.payload.load_world.name);
	}

	/* a load_world cut right before the save keys is the format of older
	 * senders, which stays readable */
	size_t old_format_len = (size_t)-1;
	if(in->type == SRPC_LOAD_WORLD) {
		old_format_len = a.len;
		for(int i = 0; i < SRPC_LOCAL_SLOTS; i++)
			old_format_len -= 2 + strlen(in->payload.load_world.player_keys[i]);
	}

	for(size_t cut = 0; cut < a.len; cut++) {
		if(cut == old_format_len)
			continue;
		struct server_rpc t;
		wire_reader_init(&r, a.data, cut);
		enum proto_result tr = proto_read_server_rpc(&r, &t, &net_id);
		CHECK(tr == PROTO_ERROR, "%s: prefix %zu/%zu accepted", name, cut,
			  a.len);
		if(tr == PROTO_OK && t.type == SRPC_LOAD_WORLD)
			string_clear(t.payload.load_world.name);
	}

	wire_free(&a);
	wire_free(&b);
}

static void check_client_roundtrip(const struct client_rpc* in, const char* name) {
	struct wire_buf a, b;
	wire_init(&a);
	wire_init(&b);
	CHECK(proto_write_client_rpc(&a, in, 0x4321), "%s: encode", name);

	struct client_rpc out;
	uint16_t net_id = 0;
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	enum proto_result res = proto_read_client_rpc(
		&r, &out, &net_id, test_chunk_alloc, test_chunk_release);
	CHECK(res == PROTO_OK && net_id == 0x4321 && out.type == in->type,
		  "%s: decode", name);
	CHECK(wire_remaining(&r) == 0, "%s: trailing bytes", name);

	if(res == PROTO_OK) {
		proto_write_client_rpc(&b, &out, net_id);
		CHECK(a.len == b.len && !memcmp(a.data, b.data, a.len),
			  "%s: re-encode differs", name);
		if(out.type == CRPC_CHUNK)
			test_chunk_release(out.payload.chunk.ids);
	}

	for(size_t cut = 0; cut < a.len; cut++) {
		struct client_rpc t;
		wire_reader_init(&r, a.data, cut);
		enum proto_result tr = proto_read_client_rpc(
			&r, &t, &net_id, test_chunk_alloc, test_chunk_release);
		CHECK(tr == PROTO_ERROR, "%s: prefix %zu/%zu accepted", name, cut,
			  a.len);
		if(tr == PROTO_OK && t.type == CRPC_CHUNK)
			test_chunk_release(t.payload.chunk.ids);
	}

	wire_free(&a);
	wire_free(&b);
}

static void test_server_rpcs(void) {
	for(int type = 0; type <= SRPC_CHUNK_ACK; type++) {
		if(type == SRPC_LOAD_WORLD)
			continue; /* holds a string_t, tested separately */
		for(int round = 0; round < 8; round++) {
			struct server_rpc c;
			memset(&c, 0, sizeof(c));
			uint8_t* p = (uint8_t*)&c.payload;
			for(size_t i = 0; i < sizeof(c.payload); i++)
				p[i] = rnd8();
			c.type = (enum server_rpc_type)type;
			normalize_server(&c);
			char name[32];
			snprintf(name, sizeof(name), "srpc %d", type);
			check_server_roundtrip(&c, name);
		}
	}

	struct server_rpc lw;
	memset(&lw, 0, sizeof(lw));
	lw.type = SRPC_LOAD_WORLD;
	string_init_set_str(lw.payload.load_world.name, "saves/World 1");
	lw.payload.load_world.find_spawn = true;
	lw.payload.load_world.num_players = 2;
	/* save keys of the local slots: slot 1 plays, slot 2 is empty */
	snprintf(lw.payload.load_world.player_keys[0],
			 sizeof(lw.payload.load_world.player_keys[0]), "%s",
			 "p_0123456789abcdef");
	check_server_roundtrip(&lw, "load_world");

	struct wire_buf b;
	wire_init(&b);
	proto_write_server_rpc(&b, &lw, 7);
	struct server_rpc out;
	uint16_t id;
	struct wire_reader r;
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_server_rpc(&r, &out, &id) == PROTO_OK
			  && !strcmp(string_get_cstr(out.payload.load_world.name),
						 "saves/World 1")
			  && out.payload.load_world.find_spawn
			  && out.payload.load_world.num_players == 2
			  && !strcmp(out.payload.load_world.player_keys[0],
						 "p_0123456789abcdef")
			  && out.payload.load_world.player_keys[1][0] == 0,
		  "load_world content with the players' save keys");
	string_clear(out.payload.load_world.name);
	string_clear(lw.payload.load_world.name);
	wire_free(&b);

	/* semantic spot check: values survive exactly */
	struct server_rpc pos;
	memset(&pos, 0, sizeof(pos));
	pos.type = SRPC_PLAYER_POS;
	pos.payload.player_pos.x = -12345.678;
	pos.payload.player_pos.y = 64.5;
	pos.payload.player_pos.z = 1e9;
	pos.payload.player_pos.rx = -90.0f;
	pos.payload.player_pos.flying = true;
	wire_init(&b);
	proto_write_server_rpc(&b, &pos, 1);
	wire_reader_init(&r, b.data, b.len);
	proto_read_server_rpc(&r, &out, &id);
	CHECK(out.payload.player_pos.x == -12345.678
			  && out.payload.player_pos.y == 64.5
			  && out.payload.player_pos.z == 1e9
			  && out.payload.player_pos.rx == -90.0f
			  && out.payload.player_pos.flying
			  && !out.payload.player_pos.sprinting,
		  "player_pos values");
	wire_free(&b);

	/* unknown type */
	uint8_t bogus[] = {200, 0, 1};
	wire_reader_init(&r, bogus, sizeof(bogus));
	CHECK(proto_read_server_rpc(&r, &out, &id) == PROTO_ERROR, "unknown srpc");
}

static void fill_chunk(struct client_rpc* c, uint8_t* buf) {
	size_t n = 16 * 128 * 16;
	for(size_t i = 0; i < n * 5 / 2; i++)
		buf[i] = (i % 7 == 0) ? rnd8() : (uint8_t)(i / 4096); /* compressible */
	memset(c, 0, sizeof(*c));
	c->type = CRPC_CHUNK;
	c->payload.chunk.x = -32;
	c->payload.chunk.z = 48;
	c->payload.chunk.sx = 16;
	c->payload.chunk.sy = 128;
	c->payload.chunk.sz = 16;
	c->payload.chunk.dimension = WORLD_DIM_NETHER;
	c->payload.chunk.ids = buf;
	c->payload.chunk.metadata = buf + n;
	c->payload.chunk.lighting_sky = buf + n + n / 2;
	c->payload.chunk.lighting_torch = buf + n * 2;
}

static void test_client_rpcs(void) {
	for(int type = 0; type <= CRPC_PROJECTILE_STATE; type++) {
		if(type == CRPC_CHUNK)
			continue; /* holds pointers, tested separately */
		if(type == CRPC_PLAYER_SKIN)
			continue; /* bytes in the skin table, tested separately */
		for(int round = 0; round < 8; round++) {
			struct client_rpc c;
			memset(&c, 0, sizeof(c));
			uint8_t* p = (uint8_t*)&c.payload;
			for(size_t i = 0; i < sizeof(c.payload); i++)
				p[i] = rnd8();
			c.type = (enum client_rpc_type)type;
			normalize_client(&c);
			char name[32];
			snprintf(name, sizeof(name), "crpc %d", type);
			check_client_roundtrip(&c, name);
		}
	}

	/* an item keeps its 16-bit damage and its enchantment */
	{
		struct client_rpc in;
		memset(&in, 0, sizeof(in));
		in.type = CRPC_INVENTORY_SLOT;
		in.payload.inventory_slot.window = 3;
		in.payload.inventory_slot.slot = 7;
		in.payload.inventory_slot.item = (struct item_data) {
			.id = 276, .durability = 1500, .count = 1, .enchant = 0x13};
		struct wire_buf t;
		wire_init(&t);
		proto_write_client_rpc(&t, &in, 2);
		struct wire_reader tr;
		wire_reader_init(&tr, t.data, t.len);
		struct client_rpc o;
		uint16_t oid;
		CHECK(proto_read_client_rpc(&tr, &o, &oid, NULL, NULL) == PROTO_OK
				  && o.payload.inventory_slot.item.id == 276
				  && o.payload.inventory_slot.item.durability == 1500
				  && o.payload.inventory_slot.item.count == 1
				  && o.payload.inventory_slot.item.enchant == 0x13,
			  "item: damage %u, enchant %x",
			  o.payload.inventory_slot.item.durability,
			  o.payload.inventory_slot.item.enchant);
		wire_free(&t);
	}

	/* semantic spot check: bool + dimension + signed values survive */
	struct client_rpc sb;
	memset(&sb, 0, sizeof(sb));
	sb.type = CRPC_SET_BLOCK;
	sb.payload.set_block.x = -100;
	sb.payload.set_block.y = 127;
	sb.payload.set_block.z = 2000000;
	sb.payload.set_block.block = (struct block_data) {
		.type = 54, .metadata = 9, .sky_light = 15, .torch_light = 3};
	sb.payload.set_block.dimension = WORLD_DIM_NETHER;
	sb.payload.set_block.placement_id = 0xDEADBEEFu;
	sb.payload.set_block.placement_player_id = 3;
	sb.payload.set_block.suppress_block_particles = true;
	{
		struct wire_buf t;
		wire_init(&t);
		proto_write_client_rpc(&t, &sb, 2);
		struct wire_reader tr;
		wire_reader_init(&tr, t.data, t.len);
		struct client_rpc o;
		uint16_t oid;
		proto_read_client_rpc(&tr, &o, &oid, NULL, NULL);
		CHECK(o.payload.set_block.x == -100 && o.payload.set_block.y == 127
				  && o.payload.set_block.z == 2000000
				  && o.payload.set_block.block.type == 54
				  && o.payload.set_block.block.metadata == 9
				  && o.payload.set_block.block.sky_light == 15
				  && o.payload.set_block.block.torch_light == 3
				  && o.payload.set_block.dimension == WORLD_DIM_NETHER
				  && o.payload.set_block.placement_id == 0xDEADBEEFu
				  && o.payload.set_block.placement_player_id == 3
				  && o.payload.set_block.suppress_block_particles,
			  "set_block values");
		wire_free(&t);
	}

	static uint8_t raw[PROTO_CHUNK_MAX_RAW];
	struct client_rpc ch;
	fill_chunk(&ch, raw);
	check_client_roundtrip(&ch, "chunk");

	struct wire_buf b;
	wire_init(&b);
	proto_write_client_rpc(&b, &ch, 3);
	printf("  chunk frame: %zu bytes (raw %d)\n", b.len, PROTO_CHUNK_MAX_RAW);

	struct client_rpc out;
	uint16_t id;
	struct wire_reader r;
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_client_rpc(&r, &out, &id, test_chunk_alloc,
								test_chunk_release)
				  == PROTO_OK
			  && out.payload.chunk.x == -32 && out.payload.chunk.z == 48
			  && out.payload.chunk.dimension == WORLD_DIM_NETHER
			  && !memcmp(out.payload.chunk.ids, raw, PROTO_CHUNK_MAX_RAW),
		  "chunk content");
	test_chunk_release(out.payload.chunk.ids);

	/* pool empty -> RETRY, no leak */
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_client_rpc(&r, &out, &id, test_chunk_alloc_empty, NULL)
			  == PROTO_RETRY,
		  "chunk retry when pool empty");
	wire_free(&b);

	CHECK(chunk_bufs_live == 0, "chunk buffers leaked: %d", chunk_bufs_live);
}

static void test_handshake_codec(void) {
	struct proto_hello h;
	memset(&h, 0, sizeof(h));
	h.version = PROTO_VERSION;
	strcpy(h.game_version, "0.3.3_f3");
	h.num_local = 2;
	strcpy(h.names[0], "Player1");
	strcpy(h.names[1], "Player2");

	struct wire_buf b;
	wire_init(&b);
	proto_write_hello(&b, &h);
	struct proto_hello o;
	struct wire_reader r;
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_hello(&r, &o) && o.num_local == 2
			  && !strcmp(o.names[1], "Player2") && o.version == PROTO_VERSION,
		  "hello round trip");

	b.data[0] ^= 0xFF; /* wrong magic */
	wire_reader_init(&r, b.data, b.len);
	CHECK(!proto_read_hello(&r, &o), "hello bad magic rejected");
	wire_free(&b);

	/* frame peek */
	wire_init(&b);
	size_t f = proto_frame_begin(&b, PMSG_PING);
	wire_u32(&b, 99);
	proto_frame_end(&b, f);
	uint8_t type;
	const uint8_t* payload;
	size_t plen, flen;
	CHECK(proto_frame_peek(b.data, b.len, &type, &payload, &plen, &flen) == 1
			  && type == PMSG_PING && plen == 4 && flen == b.len,
		  "frame peek");
	CHECK(proto_frame_peek(b.data, b.len - 1, &type, &payload, &plen, &flen)
			  == 0,
		  "partial frame");
	uint8_t huge[] = {0x7F, 0xFF, 0xFF, 0xFF, 1};
	CHECK(proto_frame_peek(huge, sizeof(huge), &type, &payload, &plen, &flen)
			  == -1,
		  "oversized frame rejected");
	wire_free(&b);
}

/* --------------------------------------------------------- loopback TCP */

#define TEST_PORT 25599
#define TEST_RPCS 200

struct server_result {
	bool hello_ok;
	int rpcs_received;
	bool order_ok;
	int pings;
};

static void* server_thread(void* arg) {
	struct server_result* res = arg;
	int lfd = nsock_listen(TEST_PORT);
	if(lfd < 0)
		return NULL;

	int fd = NSOCK_INVALID;
	uint32_t start = now_ms();
	while(fd < 0 && now_ms() - start < 3000) {
		fd = nsock_accept(lfd, NULL, 0);
		if(fd < 0)
			usleep(1000);
	}
	nsock_close(lfd);
	if(fd < 0)
		return NULL;

	struct net_conn c;
	net_conn_init(&c, fd, now_ms());
	bool welcomed = false;
	bool sent_chunks = false;
	static uint8_t raw[PROTO_CHUNK_MAX_RAW];
	res->order_ok = true;

	start = now_ms();
	while(now_ms() - start < 5000) {
		if(!net_conn_pump(&c, now_ms()))
			break;

		uint8_t type;
		struct wire_reader r;
		while(net_conn_peek(&c, &type, &r) == 1) {
			if(type == PMSG_HELLO) {
				struct proto_hello h;
				res->hello_ok = proto_read_hello(&r, &h)
					&& h.version == PROTO_VERSION && h.num_local == 2;
				struct proto_welcome w = {.num_local = h.num_local};
				for(int i = 0; i < h.num_local; i++)
					w.net_ids[i] = (uint16_t)(1000 + i);
				size_t f = net_conn_begin(&c, PMSG_WELCOME);
				proto_write_welcome(&c.out, &w);
				net_conn_end(&c, f);
				welcomed = true;
			} else if(type == PMSG_PING) {
				uint32_t t = wire_get_u32(&r);
				size_t f = net_conn_begin(&c, PMSG_PONG);
				wire_u32(&c.out, t);
				net_conn_end(&c, f);
				res->pings++;
			} else if(type == PMSG_SERVER_RPC && welcomed) {
				struct server_rpc call;
				uint16_t id;
				if(proto_read_server_rpc(&r, &call, &id) == PROTO_OK) {
					if(call.payload.hotbar_slot.slot
					   != (size_t)(res->rpcs_received % 9))
						res->order_ok = false;
					res->rpcs_received++;
				}
			} else if(type == PMSG_BYE) {
				net_conn_pop(&c);
				goto done;
			}
			net_conn_pop(&c);
		}

		if(welcomed && !sent_chunks) {
			/* a burst of big frames exercises partial sends/reads */
			for(int k = 0; k < 20; k++) {
				struct client_rpc ch;
				fill_chunk(&ch, raw);
				ch.payload.chunk.x = k * 16;
				size_t f = net_conn_begin(&c, PMSG_CLIENT_RPC);
				proto_write_client_rpc(&c.out, &ch, 1000);
				net_conn_end(&c, f);
			}
			sent_chunks = true;
		}

		int fds[1] = {c.fd};
		bool ww[1] = {net_conn_want_write(&c)};
		nsock_wait(fds, ww, 1, 5);
	}
done:
	/* flush the remaining output before closing */
	for(int i = 0; i < 200 && net_conn_want_write(&c); i++) {
		net_conn_pump(&c, now_ms());
		usleep(1000);
	}
	net_conn_close(&c);
	return NULL;
}

static void test_loopback(void) {
	struct server_result sres;
	memset(&sres, 0, sizeof(sres));
	pthread_t t;
	pthread_create(&t, NULL, server_thread, &sres);
	usleep(50 * 1000); /* let the server bind */

	int fd = nsock_connect("127.0.0.1", TEST_PORT);
	CHECK(fd >= 0, "connect to loopback server");
	if(fd < 0) {
		pthread_join(t, NULL);
		return;
	}

	struct net_conn c;
	net_conn_init(&c, fd, now_ms());

	struct proto_hello h;
	memset(&h, 0, sizeof(h));
	h.version = PROTO_VERSION;
	strcpy(h.game_version, "test");
	h.num_local = 2;
	strcpy(h.names[0], "A");
	strcpy(h.names[1], "B");
	strcpy(h.console_id, "0123456789abcdef");
	size_t f = net_conn_begin(&c, PMSG_HELLO);
	proto_write_hello(&c.out, &h);
	net_conn_end(&c, f);

	bool welcomed = false;
	struct proto_welcome w;
	int chunks = 0;
	bool chunks_ok = true;
	int rpcs_sent = 0;
	bool bye_sent = false;

	uint32_t start = now_ms();
	while(now_ms() - start < 5000 && !c.closed) {
		if(!net_conn_pump(&c, now_ms()))
			break;

		uint8_t type;
		struct wire_reader r;
		while(net_conn_peek(&c, &type, &r) == 1) {
			if(type == PMSG_WELCOME) {
				welcomed = proto_read_welcome(&r, &w);
			} else if(type == PMSG_CLIENT_RPC) {
				struct client_rpc call;
				uint16_t id;
				enum proto_result res = proto_read_client_rpc(
					&r, &call, &id, test_chunk_alloc, test_chunk_release);
				if(res == PROTO_OK && call.type == CRPC_CHUNK) {
					if(call.payload.chunk.x != chunks * 16 || id != 1000)
						chunks_ok = false;
					test_chunk_release(call.payload.chunk.ids);
					chunks++;
				} else {
					chunks_ok = false;
				}
			}
			net_conn_pop(&c);
		}

		if(welcomed && rpcs_sent < TEST_RPCS) {
			for(; rpcs_sent < TEST_RPCS; rpcs_sent++) {
				struct server_rpc call;
				memset(&call, 0, sizeof(call));
				call.type = SRPC_HOTBAR_SLOT;
				call.payload.hotbar_slot.slot = (size_t)(rpcs_sent % 9);
				f = net_conn_begin(&c, PMSG_SERVER_RPC);
				proto_write_server_rpc(&c.out, &call, w.net_ids[0]);
				net_conn_end(&c, f);
			}
		}

		/* wait for a keep-alive round trip before saying goodbye */
		if(chunks == 20 && rpcs_sent == TEST_RPCS && !bye_sent
		   && now_ms() - start > NET_CONN_PING_INTERVAL_MS + 300) {
			f = net_conn_begin(&c, PMSG_BYE);
			net_conn_end(&c, f);
			bye_sent = true;
		}
		if(bye_sent && !net_conn_want_write(&c))
			break;

		int fds[1] = {c.fd};
		bool ww[1] = {net_conn_want_write(&c)};
		nsock_wait(fds, ww, 1, 5);
	}

	net_conn_close(&c);
	pthread_join(t, NULL);

	CHECK(welcomed && w.num_local == 2 && w.net_ids[0] == 1000
			  && w.net_ids[1] == 1001,
		  "welcome with net ids");
	CHECK(sres.hello_ok, "server accepted hello");
	CHECK(sres.rpcs_received == TEST_RPCS && sres.order_ok,
		  "server got %d/%d rpcs in order", sres.rpcs_received, TEST_RPCS);
	CHECK(chunks == 20 && chunks_ok, "client got %d/20 chunks intact", chunks);
	CHECK(sres.pings >= 1, "keep-alive ping received");
	CHECK(chunk_bufs_live == 0, "chunk buffers leaked: %d", chunk_bufs_live);
}

/* ---------------------------------------------------------------- skins */

static struct skin_data* make_skin(size_t len, uint8_t seed) {
	struct skin_data* d = calloc(1, sizeof(*d) + len);
	d->png_len = (uint16_t)len;
	for(int i = 0; i < SKIN_MII_LEN; i++)
		d->mii[i] = (uint8_t)(seed + i);
	for(size_t i = 0; i < len; i++)
		d->png[i] = (uint8_t)(seed * 3 + i * 7);
	return d;
}

static void test_skin_srpc_roundtrip(void) {
	struct server_rpc in;
	memset(&in, 0, sizeof(in));
	in.type = SRPC_PLAYER_SKIN;
	in.payload.player_skin.skin = make_skin(3000, 5);
	struct wire_buf a;
	wire_init(&a);
	CHECK(proto_write_server_rpc(&a, &in, 3), "skin srpc: encode");
	struct server_rpc out;
	uint16_t net_id;
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	CHECK(proto_read_server_rpc(&r, &out, &net_id) == PROTO_OK,
		  "skin srpc: decode");
	struct skin_data* d = out.payload.player_skin.skin;
	CHECK(d && d->png_len == 3000
			  && !memcmp(d->png, in.payload.player_skin.skin->png, 3000)
			  && !memcmp(d->mii, in.payload.player_skin.skin->mii,
						 SKIN_MII_LEN),
		  "skin srpc: payload differs");
	CHECK(wire_remaining(&r) == 0, "skin srpc: trailing bytes");
	CHECK(d && d->parts_len == 0 && !d->parts, "skin srpc: parts from nowhere");
	skin_data_free(d);
	skin_data_free(in.payload.player_skin.skin);

	/* every truncation is an error, never a crash or a leak */
	for(size_t cut = 0; cut < a.len; cut += 97) {
		struct wire_reader t;
		wire_reader_init(&t, a.data, cut);
		struct server_rpc o;
		CHECK(proto_read_server_rpc(&t, &o, &net_id) == PROTO_ERROR,
			  "skin srpc: cut %zu accepted", cut);
	}
	wire_free(&a);
}

/* the finished Mii (mii_parts) travels with the skin */
static void test_skin_srpc_parts(void) {
	struct server_rpc in;
	memset(&in, 0, sizeof(in));
	in.type = SRPC_PLAYER_SKIN;
	struct skin_data* d = make_skin(500, 2);
	d->parts_len = 70000;
	d->parts = malloc(d->parts_len);
	for(uint32_t i = 0; i < d->parts_len; i++)
		d->parts[i] = (uint8_t)(i * 11);
	in.payload.player_skin.skin = d;
	struct wire_buf a;
	wire_init(&a);
	CHECK(proto_write_server_rpc(&a, &in, 3), "parts srpc: encode");
	struct server_rpc out;
	uint16_t net_id;
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	CHECK(proto_read_server_rpc(&r, &out, &net_id) == PROTO_OK,
		  "parts srpc: decode");
	struct skin_data* o = out.payload.player_skin.skin;
	CHECK(o && o->parts_len == 70000 && o->parts
			  && !memcmp(o->parts, d->parts, 70000),
		  "parts srpc: parts differ");
	skin_data_free(o);
	skin_data_free(d);
	wire_free(&a);

	/* more than MII_PARTS_MAX: refused */
	wire_init(&a);
	wire_u8(&a, SRPC_PLAYER_SKIN);
	wire_u16(&a, 0);
	wire_u16(&a, 4);
	uint8_t zero[SKIN_MII_LEN + 4] = {0};
	wire_bytes(&a, zero, sizeof(zero));
	wire_u32(&a, MII_PARTS_MAX + 1);
	uint8_t* big = calloc(1, MII_PARTS_MAX + 1);
	wire_bytes(&a, big, MII_PARTS_MAX + 1);
	free(big);
	wire_reader_init(&r, a.data, a.len);
	CHECK(proto_read_server_rpc(&r, &out, &net_id) == PROTO_ERROR,
		  "parts srpc: oversize accepted");
	wire_free(&a);
}

static void test_skin_crpc_parts(void) {
	skin_table_clear();
	struct skin_data* d = make_skin(300, 4);
	uint8_t parts[5000];
	for(size_t i = 0; i < sizeof(parts); i++)
		parts[i] = (uint8_t)(i * 5);
	CHECK(skin_table_put(8, d->png, d->png_len, d->mii, parts, sizeof(parts)),
		  "parts table put");
	struct client_rpc in;
	memset(&in, 0, sizeof(in));
	in.type = CRPC_PLAYER_SKIN;
	in.payload.player_skin.entity_id = 0xFF000008u;
	in.payload.player_skin.slot = 8;
	struct wire_buf a;
	wire_init(&a);
	CHECK(proto_write_client_rpc(&a, &in, 1), "parts crpc: encode");
	skin_table_clear();
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	struct client_rpc out;
	uint16_t net_id;
	CHECK(proto_read_client_rpc(&r, &out, &net_id, test_chunk_alloc,
								test_chunk_release)
			  == PROTO_OK,
		  "parts crpc: decode");
	uint8_t* back = NULL;
	size_t n = skin_table_get_parts(8, &back);
	CHECK(n == sizeof(parts) && back && !memcmp(back, parts, n),
		  "parts crpc: table parts differ (%zu)", n);
	free(back);
	skin_data_free(d);
	wire_free(&a);
	skin_table_clear();
}

static void test_skin_srpc_oversize(void) {
	struct wire_buf a;
	wire_init(&a);
	wire_u8(&a, SRPC_PLAYER_SKIN);
	wire_u16(&a, 0);
	wire_u16(&a, SKIN_PNG_MAX + 1);
	uint8_t zero[SKIN_MII_LEN] = {0};
	wire_bytes(&a, zero, sizeof(zero));
	uint8_t* big = calloc(1, SKIN_PNG_MAX + 1);
	wire_bytes(&a, big, SKIN_PNG_MAX + 1);
	wire_u32(&a, 0);
	free(big);
	struct server_rpc out;
	uint16_t net_id;
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	CHECK(proto_read_server_rpc(&r, &out, &net_id) == PROTO_ERROR,
		  "skin srpc: oversize accepted");
	wire_free(&a);
}

static void test_skin_crpc_roundtrip(void) {
	struct skin_data* d = make_skin(1234, 9);
	CHECK(skin_table_put(7, d->png, d->png_len, d->mii, NULL, 0), "table put");
	struct client_rpc in;
	memset(&in, 0, sizeof(in));
	in.type = CRPC_PLAYER_SKIN;
	in.payload.player_skin.entity_id = 0xFF000007u;
	in.payload.player_skin.slot = 7;
	struct wire_buf a;
	wire_init(&a);
	CHECK(proto_write_client_rpc(&a, &in, 1), "skin crpc: encode");
	skin_table_clear();

	/* a truncated message leaves the table alone */
	struct wire_reader t;
	wire_reader_init(&t, a.data, a.len - 1);
	struct client_rpc out;
	uint16_t net_id;
	CHECK(proto_read_client_rpc(&t, &out, &net_id, test_chunk_alloc,
								test_chunk_release)
			  == PROTO_ERROR,
		  "skin crpc: cut accepted");
	uint8_t png[SKIN_PNG_MAX], mii[SKIN_MII_LEN];
	CHECK(skin_table_get(7, png, mii) == 0, "skin crpc: cut stored");

	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	CHECK(proto_read_client_rpc(&r, &out, &net_id, test_chunk_alloc,
								test_chunk_release)
			  == PROTO_OK,
		  "skin crpc: decode");
	CHECK(out.type == CRPC_PLAYER_SKIN
			  && out.payload.player_skin.entity_id == 0xFF000007u
			  && out.payload.player_skin.slot == 7,
		  "skin crpc: header differs");
	CHECK(skin_table_get(7, png, mii) == 1234 && !memcmp(png, d->png, 1234)
			  && !memcmp(mii, d->mii, SKIN_MII_LEN),
		  "skin crpc: table differs");
	skin_data_free(d);
	wire_free(&a);
	skin_table_clear();
}

static void test_skin_crpc_empty(void) {
	skin_table_clear();
	struct client_rpc in;
	memset(&in, 0, sizeof(in));
	in.type = CRPC_PLAYER_SKIN;
	in.payload.player_skin.entity_id = 0xFF000009u;
	in.payload.player_skin.slot = 9;
	struct wire_buf a;
	wire_init(&a);
	CHECK(proto_write_client_rpc(&a, &in, 1), "skin crpc empty: encode");
	/* the receiver had an old skin for this slot: it goes away */
	uint8_t one[4] = {1, 2, 3, 4}, mii[SKIN_MII_LEN] = {0};
	skin_table_put(9, one, sizeof(one), mii, NULL, 0);
	struct wire_reader r;
	wire_reader_init(&r, a.data, a.len);
	struct client_rpc out;
	uint16_t net_id;
	CHECK(proto_read_client_rpc(&r, &out, &net_id, test_chunk_alloc,
								test_chunk_release)
			  == PROTO_OK,
		  "skin crpc empty: decode");
	uint8_t png[SKIN_PNG_MAX];
	CHECK(skin_table_get(9, png, mii) == 0, "skin crpc empty: not removed");
	wire_free(&a);
}

static void test_skin_table_limits(void) {
	uint8_t png[16] = {0}, mii[SKIN_MII_LEN] = {0};
	CHECK(!skin_table_put(1024, png, sizeof(png), mii, NULL, 0), "slot 1024 accepted");
	uint8_t* big = calloc(1, SKIN_PNG_MAX + 1);
	CHECK(!skin_table_put(1, big, SKIN_PNG_MAX + 1, mii, NULL, 0), "oversize accepted");
	CHECK(!skin_table_put(1, big, 0, mii, NULL, 0), "empty accepted");
	free(big);
	CHECK(skin_table_put(1023, png, sizeof(png), mii, NULL, 0), "slot 1023 refused");
	skin_table_remove(1023);
	uint8_t out[SKIN_PNG_MAX];
	CHECK(skin_table_get(1023, out, mii) == 0, "remove failed");
	CHECK(skin_table_get(5000, out, mii) == 0, "far slot not empty");
	CHECK(!skin_table_put(2, png, sizeof(png), mii, out, MII_PARTS_MAX + 1),
		  "oversize parts accepted");
}

/* a projectile keeps its kind, owner, motion, stuck state and orientation */
static void test_projectile_rpcs(void) {
	struct client_rpc in, out;
	struct wire_buf b;
	struct wire_reader r;
	uint16_t id;

	memset(&in, 0, sizeof(in));
	in.type = CRPC_SPAWN_PROJECTILE;
	in.payload.spawn_projectile.entity_id = 77;
	in.payload.spawn_projectile.kind = 2;
	in.payload.spawn_projectile.owner_id = 3;
	in.payload.spawn_projectile.pos[0] = 1.5F;
	in.payload.spawn_projectile.pos[1] = 70.25F;
	in.payload.spawn_projectile.pos[2] = -4.0F;
	in.payload.spawn_projectile.vel[0] = 0.5F;
	in.payload.spawn_projectile.vel[1] = -0.25F;
	in.payload.spawn_projectile.vel[2] = 2.0F;
	in.payload.spawn_projectile.stuck = true;
	in.payload.spawn_projectile.yaw = 1.25F;
	in.payload.spawn_projectile.pitch = -0.5F;
	in.payload.spawn_projectile.dimension = WORLD_DIM_NETHER;
	wire_init(&b);
	proto_write_client_rpc(&b, &in, 1);
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_client_rpc(&r, &out, &id, NULL, NULL) == PROTO_OK
			  && out.type == CRPC_SPAWN_PROJECTILE,
		  "spawn_projectile: decode");
	CHECK(out.payload.spawn_projectile.entity_id == 77
			  && out.payload.spawn_projectile.kind == 2
			  && out.payload.spawn_projectile.owner_id == 3
			  && out.payload.spawn_projectile.pos[1] == 70.25F
			  && out.payload.spawn_projectile.vel[2] == 2.0F
			  && out.payload.spawn_projectile.stuck
			  && out.payload.spawn_projectile.yaw == 1.25F
			  && out.payload.spawn_projectile.pitch == -0.5F
			  && out.payload.spawn_projectile.dimension == WORLD_DIM_NETHER,
		  "spawn_projectile: fields");
	wire_free(&b);

	memset(&in, 0, sizeof(in));
	in.type = CRPC_PROJECTILE_STATE;
	in.payload.projectile_state.entity_id = 78;
	in.payload.projectile_state.pos[0] = 3.0F;
	in.payload.projectile_state.vel[1] = -0.1F;
	in.payload.projectile_state.stuck = false;
	in.payload.projectile_state.yaw = 0.75F;
	in.payload.projectile_state.pitch = 0.125F;
	wire_init(&b);
	proto_write_client_rpc(&b, &in, 1);
	wire_reader_init(&r, b.data, b.len);
	CHECK(proto_read_client_rpc(&r, &out, &id, NULL, NULL) == PROTO_OK
			  && out.type == CRPC_PROJECTILE_STATE,
		  "projectile_state: decode");
	CHECK(out.payload.projectile_state.entity_id == 78
			  && out.payload.projectile_state.pos[0] == 3.0F
			  && out.payload.projectile_state.vel[1] == -0.1F
			  && !out.payload.projectile_state.stuck
			  && out.payload.projectile_state.yaw == 0.75F
			  && out.payload.projectile_state.pitch == 0.125F,
		  "projectile_state: fields");
	wire_free(&b);
}

int main(void) {
	skin_table_init();
	printf("skins\n");
	test_skin_srpc_roundtrip();
	test_skin_srpc_oversize();
	test_skin_srpc_parts();
	test_skin_crpc_parts();
	test_skin_crpc_roundtrip();
	test_skin_crpc_empty();
	test_skin_table_limits();
	printf("wire\n");
	test_wire();
	printf("handshake codec\n");
	test_handshake_codec();
	printf("server rpcs\n");
	test_server_rpcs();
	printf("client rpcs\n");
	test_client_rpcs();
	test_projectile_rpcs();
	printf("loopback\n");
	test_loopback();

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#else
/* avoid an empty translation unit in the game build */
typedef int test_protocol_unused;
#endif /* PROTO_TESTING */
