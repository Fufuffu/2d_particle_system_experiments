#include "particles.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "rlgl.h"

// ------------------------ Constants ------------------------------
#define CACHE_LINE_SIZE 64
#define INITIAL_EMITTER_CAPACITY 8

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#ifndef DEG2RAD
#define DEG2RAD (PI / 180.0f)
#endif

// ------------------------ Memory ------------------------------
#define ALIGN_UP(size, align) (((size) + (align) - 1) & ~((align) - 1))

static void* aligned_alloc_impl(size_t size, size_t alignment) {
#ifdef _WIN32
	return _aligned_malloc(size, alignment);
#else
	void* ptr = NULL;
	posix_memalign(&ptr, alignment, size);
	return ptr;
#endif
}

static void aligned_free_impl(void* ptr) {
#ifdef _WIN32
	_aligned_free(ptr);
#else
	free(ptr);
#endif
}

// ------------------------ RNG (xorshift64) ------------------------------
static inline uint64_t rng_next(uint64_t* state) {
	uint64_t x = *state;
	x ^= x << 13;
	x ^= x >> 7;
	x ^= x << 17;
	*state = x;
	return x;
}

static inline float rng_float(uint64_t* state) {
	return (float)(rng_next(state) & 0xFFFFFF) / (float)0xFFFFFF;
}

static inline float range_sample(const RangeF* range, uint64_t* rng) {
	return range->min + rng_float(rng) * (range->max - range->min);
}

static inline uint8_t range_sample_u8(uint8_t min, uint8_t max, uint64_t* rng) {
	if (min == max) return min;
	return min + (uint8_t)(rng_next(rng) % (max - min + 1));
}

// ------------------------ Color manipulation ------------------------------
static inline Color color_unpack(uint32_t packed) {
	Color c;
	c.r = (uint8_t)(packed & 0xFF);
	c.g = (uint8_t)((packed >> 8) & 0xFF);
	c.b = (uint8_t)((packed >> 16) & 0xFF);
	c.a = (uint8_t)((packed >> 24) & 0xFF);
	return c;
}

static inline uint32_t color_lerp_packed(uint32_t c0, uint32_t c1, float t) {
	// Use fixed-point for integer-only lerp
	uint32_t t_fixed = (uint32_t)(t * 256.0f);

	uint32_t r0 = c0 & 0xFF;
	uint32_t g0 = (c0 >> 8) & 0xFF;
	uint32_t b0 = (c0 >> 16) & 0xFF;
	uint32_t a0 = (c0 >> 24) & 0xFF;

	uint32_t r1 = c1 & 0xFF;
	uint32_t g1 = (c1 >> 8) & 0xFF;
	uint32_t b1 = (c1 >> 16) & 0xFF;
	uint32_t a1 = (c1 >> 24) & 0xFF;

	uint32_t r = r0 + (((int32_t)(r1 - r0) * (int32_t)t_fixed) >> 8);
	uint32_t g = g0 + (((int32_t)(g1 - g0) * (int32_t)t_fixed) >> 8);
	uint32_t b = b0 + (((int32_t)(b1 - b0) * (int32_t)t_fixed) >> 8);
	uint32_t a = a0 + (((int32_t)(a1 - a0) * (int32_t)t_fixed) >> 8);

	return (r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16) | ((a & 0xFF) << 24);
}

static inline uint32_t range_color_sample(const RangeColor* rc, uint64_t* rng) {
	uint8_t r = range_sample_u8(rc->r_min, rc->r_max, rng);
	uint8_t g = range_sample_u8(rc->g_min, rc->g_max, rng);
	uint8_t b = range_sample_u8(rc->b_min, rc->b_max, rng);
	uint8_t a = range_sample_u8(rc->a_min, rc->a_max, rng);
	return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
}

// ------------------------ Pool management ------------------------------
static bool pool_init(ParticlePool* pool, uint32_t capacity) {
	size_t float_array_size = ALIGN_UP(capacity * sizeof(float), CACHE_LINE_SIZE);
	size_t uint32_array_size = ALIGN_UP(capacity * sizeof(uint32_t), CACHE_LINE_SIZE);

	size_t total_size = (14 * float_array_size) + (3 * uint32_array_size);

	pool->memory_block = aligned_alloc_impl(total_size, CACHE_LINE_SIZE);
	if (!pool->memory_block) return false;

	memset(pool->memory_block, 0, total_size);

	uint8_t* ptr = (uint8_t*)pool->memory_block;

	pool->x = (float*)ptr;
	ptr += float_array_size;
	pool->y = (float*)ptr;
	ptr += float_array_size;
	pool->vx = (float*)ptr;
	ptr += float_array_size;
	pool->vy = (float*)ptr;
	ptr += float_array_size;
	pool->life = (float*)ptr;
	ptr += float_array_size;

	pool->t = (float*)ptr;
	ptr += float_array_size;
	pool->size = (float*)ptr;
	ptr += float_array_size;
	pool->rotation = (float*)ptr;
	ptr += float_array_size;
	pool->color = (uint32_t*)ptr;
	ptr += uint32_array_size;

	pool->life_max = (float*)ptr;
	ptr += float_array_size;
	pool->size_start = (float*)ptr;
	ptr += float_array_size;
	pool->size_end = (float*)ptr;
	ptr += float_array_size;
	pool->speed_start = (float*)ptr;
	ptr += float_array_size;
	pool->speed_end = (float*)ptr;
	ptr += float_array_size;
	pool->rot_speed = (float*)ptr;
	ptr += float_array_size;
	pool->color_start = (uint32_t*)ptr;
	ptr += uint32_array_size;
	pool->color_end = (uint32_t*)ptr;

	pool->count = 0;
	pool->capacity = capacity;

	return true;
}

static void pool_destroy(ParticlePool* pool) {
	if (pool->memory_block) {
		aligned_free_impl(pool->memory_block);
		pool->memory_block = NULL;
	}
	pool->count = 0;
	pool->capacity = 0;
}

static inline void pool_swap(ParticlePool* pool, uint32_t a, uint32_t b) {
#define SWAP_FIELD(arr, type)            \
    do {                                 \
        type tmp = pool->arr[a];         \
        pool->arr[a] = pool->arr[b];     \
        pool->arr[b] = tmp;              \
    } while (0)

	SWAP_FIELD(x, float);
	SWAP_FIELD(y, float);
	SWAP_FIELD(vx, float);
	SWAP_FIELD(vy, float);
	SWAP_FIELD(life, float);
	SWAP_FIELD(t, float);
	SWAP_FIELD(size, float);
	SWAP_FIELD(rotation, float);
	SWAP_FIELD(color, uint32_t);
	SWAP_FIELD(life_max, float);
	SWAP_FIELD(size_start, float);
	SWAP_FIELD(size_end, float);
	SWAP_FIELD(speed_start, float);
	SWAP_FIELD(speed_end, float);
	SWAP_FIELD(rot_speed, float);
	SWAP_FIELD(color_start, uint32_t);
	SWAP_FIELD(color_end, uint32_t);

#undef SWAP_FIELD
}

static void pool_spawn(ParticlePool* pool, const EmitterConfig* cfg, float base_x, float base_y, uint64_t* rng) {
	if (pool->count >= pool->capacity) return;

	uint32_t i = pool->count++;

	float angle = rng_float(rng) * 2.0f * PI;
	float radius = rng_float(rng) * cfg->spawn_radius;
	pool->x[i] = base_x + cfg->spawn_x + cosf(angle) * radius;
	pool->y[i] = base_y + cfg->spawn_y + sinf(angle) * radius;

	float emit_angle = range_sample(&cfg->angle_deg, rng) * DEG2RAD;
	float speed = range_sample(&cfg->speed_start, rng);
	pool->vx[i] = cosf(emit_angle) * speed;
	pool->vy[i] = sinf(emit_angle) * speed;

	pool->speed_start[i] = speed;
	pool->speed_end[i] = range_sample(&cfg->speed_end, rng);

	float life = range_sample(&cfg->lifetime, rng);
	pool->life[i] = life;
	pool->life_max[i] = life;
	pool->t[i] = 0.0f;

	pool->size_start[i] = range_sample(&cfg->size_start, rng);
	pool->size_end[i] = range_sample(&cfg->size_end, rng);
	pool->size[i] = pool->size_start[i];

	pool->color_start[i] = range_color_sample(&cfg->color_start, rng);
	pool->color_end[i] = range_color_sample(&cfg->color_end, rng);
	pool->color[i] = pool->color_start[i];

	pool->rotation[i] = range_sample(&cfg->rotation_start, rng);
	pool->rot_speed[i] = range_sample(&cfg->rot_speed, rng);
}

static void pool_update(ParticlePool* pool, float dt, float gravity_x, float gravity_y) {
	uint32_t i = 0;

	while (i < pool->count) {
		pool->life[i] -= dt;

		if (pool->life[i] <= 0.0f) {
			// kill particle
			uint32_t last = pool->count - 1;
			if (i != last) {
				pool_swap(pool, i, last);
			}
			pool->count--;
			continue;
		}

		// Physics
		pool->vx[i] += gravity_x * dt;
		pool->vy[i] += gravity_y * dt;
		pool->x[i] += pool->vx[i] * dt;
		pool->y[i] += pool->vy[i] * dt;

		// Interpolation
		float t = 1.0f - (pool->life[i] / pool->life_max[i]);
		pool->t[i] = t;

		pool->size[i] = pool->size_start[i] + (pool->size_end[i] - pool->size_start[i]) * t;
		pool->color[i] = color_lerp_packed(pool->color_start[i], pool->color_end[i], t);
		pool->rotation[i] += pool->rot_speed[i] * dt;

		// Speed interpolation
		// TODO: Get rid of this along the speed_end params and just let gravity do its thing?
		float current_speed = pool->speed_start[i] + (pool->speed_end[i] - pool->speed_start[i]) * t;
		float vx = pool->vx[i];
		float vy = pool->vy[i];
		float v_mag = sqrtf(vx * vx + vy * vy);
		if (v_mag > 0.0001f) {
			float scale = current_speed / v_mag;
			pool->vx[i] = vx * scale;
			pool->vy[i] = vy * scale;
		}

		i++;
	}
}

// ------------------------ Emitters ------------------------------
static void emitter_render_batch(const Emitter* em) {
	const ParticlePool* pool = &em->pool;
	Texture2D* atlas = em->config.atlas;

	if (atlas && atlas->id > 0) {
		Rectangle src = em->config.src_rect;

		float u0 = src.x / (float)atlas->width;
		float v0 = src.y / (float)atlas->height;
		float u1 = (src.x + src.width) / (float)atlas->width;
		float v1 = (src.y + src.height) / (float)atlas->height;

		rlSetTexture(atlas->id);
		rlBegin(RL_QUADS);

		for (uint32_t i = 0; i < pool->count; i++) {
			float x = pool->x[i];
			float y = pool->y[i];
			float half = pool->size[i] * 0.5f;
			float rot = pool->rotation[i] * DEG2RAD;
			float c = cosf(rot);
			float s = sinf(rot);

			// Rotated corner offsets
			float top_left = -half * c + half * s, dy0 = -half * s - half * c;
			float bottom_left = -half * c - half * s, dy1 = -half * s + half * c;
			float bottom_right = half * c - half * s, dy2 = half * s + half * c;
			float top_right = half * c + half * s, dy3 = half * s - half * c;

			uint32_t col = pool->color[i];
			unsigned char r = (unsigned char)(col & 0xFF);
			unsigned char g = (unsigned char)((col >> 8) & 0xFF);
			unsigned char b = (unsigned char)((col >> 16) & 0xFF);
			unsigned char a = (unsigned char)((col >> 24) & 0xFF);

			// Vertices (TL, BL, BR, TR order for RL_QUADS)
			rlColor4ub(r, g, b, a); rlTexCoord2f(u0, v0); rlVertex2f(x + top_left, y + dy0);
			rlColor4ub(r, g, b, a); rlTexCoord2f(u0, v1); rlVertex2f(x + bottom_left, y + dy1);
			rlColor4ub(r, g, b, a); rlTexCoord2f(u1, v1); rlVertex2f(x + bottom_right, y + dy2);
			rlColor4ub(r, g, b, a); rlTexCoord2f(u1, v0); rlVertex2f(x + top_right, y + dy3);
		}

		rlEnd();
		rlSetTexture(0);
	}
	else {
		for (uint32_t i = 0; i < pool->count; i++) {
			Color col = color_unpack(pool->color[i]);
			DrawCircle((int)pool->x[i], (int)pool->y[i], pool->size[i] * 0.5f, col);
		}
	}
}

static void emitter_emit(Emitter* em, ParticleSystem* sys, float dt) {
	if (!em->active) return;

	em->emit_accumulator += em->config.emit_rate * dt;

	while (em->emit_accumulator >= 1.0f && em->pool.count < em->pool.capacity) {
		pool_spawn(&em->pool, &em->config, em->offset_x, em->offset_y, &sys->rng_state);
		em->emit_accumulator -= 1.0f;
	}

	em->emit_accumulator = fminf(em->emit_accumulator, em->config.emit_rate);
}

// ------------------------ Particle system management ------------------------------
ParticleSystem* particle_system_create(void) {
	ParticleSystem* sys = (ParticleSystem*)calloc(1, sizeof(ParticleSystem));
	if (!sys) return NULL;

	sys->emitters =
		(Emitter*)calloc(INITIAL_EMITTER_CAPACITY, sizeof(Emitter));
	if (!sys->emitters) {
		free(sys);
		return NULL;
	}

	sys->emitter_count = 0;
	sys->emitter_capacity = INITIAL_EMITTER_CAPACITY;
	sys->rng_state = 0x853c49e6748fea9bULL;

	return sys;
}

void particle_system_destroy(ParticleSystem* sys) {
	if (!sys) return;

	for (uint32_t i = 0; i < sys->emitter_count; i++) {
		pool_destroy(&sys->emitters[i].pool);
	}

	free(sys->emitters);
	free(sys);
}

void particle_system_update(ParticleSystem* sys, float dt) {
	if (!sys) return;

	for (uint32_t i = 0; i < sys->emitter_count; i++) {
		Emitter* em = &sys->emitters[i];

		emitter_emit(em, sys, dt);
		pool_update(&em->pool, dt, em->config.gravity_x, em->config.gravity_y);
	}
}

void particle_system_render(const ParticleSystem* sys) {
	if (!sys) return;

	for (uint32_t i = 0; i < sys->emitter_count; i++) {
		const Emitter* em = &sys->emitters[i];
		if (em->config.blend_mode == BLEND_ALPHA) {
			emitter_render_batch(em);
		}
	}

	BeginBlendMode(BLEND_ADDITIVE);
	for (uint32_t i = 0; i < sys->emitter_count; i++) {
		const Emitter* em = &sys->emitters[i];
		if (em->config.blend_mode == BLEND_ADDITIVE) {
			emitter_render_batch(em);
		}
	}
	EndBlendMode();
}

uint32_t particle_system_get_particle_count(const ParticleSystem* sys) {
	if (!sys) return 0;

	uint32_t total = 0;
	for (uint32_t i = 0; i < sys->emitter_count; i++) {
		total += sys->emitters[i].pool.count;
	}
	return total;
}

// ------------------------ Emitter management ------------------------------
Emitter* particle_system_add_emitter(ParticleSystem* sys, const EmitterConfig* config) {
	if (!sys || !config) return NULL;

	if (sys->emitter_count >= sys->emitter_capacity) {
		uint32_t new_cap = sys->emitter_capacity * 2;
		Emitter* new_arr = (Emitter*)realloc(sys->emitters, new_cap * sizeof(Emitter));
		if (!new_arr) return NULL;
		sys->emitters = new_arr;
		sys->emitter_capacity = new_cap;
	}

	Emitter* em = &sys->emitters[sys->emitter_count];
	memset(em, 0, sizeof(Emitter));

	em->config = *config;
	em->active = false;
	em->emit_accumulator = 0.0f;
	em->offset_x = 0.0f;
	em->offset_y = 0.0f;

	if (!pool_init(&em->pool, config->max_particles)) {
		return NULL;
	}

	sys->emitter_count++;
	return em;
}

bool particle_system_remove_emitter(ParticleSystem* sys, Emitter* em) {
	if (!sys || !em) return false;

	ptrdiff_t index = em - sys->emitters;
	if (index < 0 || (uint32_t)index >= sys->emitter_count) return false;

	pool_destroy(&em->pool);

	uint32_t last = sys->emitter_count - 1;
	if ((uint32_t)index != last) {
		sys->emitters[index] = sys->emitters[last];
	}
	sys->emitter_count--;

	return true;
}

void emitter_set_position(Emitter* em, float x, float y) {
	if (!em) return;
	em->offset_x = x;
	em->offset_y = y;
}

void emitter_start(Emitter* em) {
	if (!em) return;
	em->active = true;
}

void emitter_stop(Emitter* em) {
	if (!em) return;
	em->active = false;
}

void emitter_burst(Emitter* em, ParticleSystem* sys, uint32_t count) {
	if (!em || !sys) return;

	for (uint32_t i = 0; i < count && em->pool.count < em->pool.capacity; i++) {
		pool_spawn(&em->pool, &em->config, em->offset_x, em->offset_y, &sys->rng_state);
	}
}
