#ifndef PARTICLES_H
#define PARTICLES_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// ------------------------ Config ------------------------------
typedef struct {
	float min;
	float max;
} RangeF;

typedef struct {
	uint8_t r_min, r_max;
	uint8_t g_min, g_max;
	uint8_t b_min, b_max;
	uint8_t a_min, a_max;
} RangeColor;

typedef struct {
	float spawn_x;
	float spawn_y;
	float spawn_radius;

	float emit_rate;  // particles per second

	RangeF angle_deg;
	RangeF speed_start;
	RangeF speed_end;

	RangeF lifetime;

	RangeF size_start;
	RangeF size_end;

	RangeColor color_start;
	RangeColor color_end;

	RangeF rotation_start;  // degrees
	RangeF rot_speed;       // degrees per second

	Texture2D* atlas;    // NULL = circles
	Rectangle src_rect;  // Region within atlas

	int blend_mode;

	float gravity_x;
	float gravity_y;

	uint32_t max_particles;
} EmitterConfig;

// ------------------------ Runtime data ------------------------------
typedef struct {
	float* x;
	float* y;
	float* vx;
	float* vy;
	float* life;

	float* t;         // normalized lifetime
	float* size;
	float* rotation;
	uint32_t* color;

	float* life_max;
	float* size_start;
	float* size_end;
	float* speed_start;
	float* speed_end;
	float* rot_speed;
	uint32_t* color_start;
	uint32_t* color_end;

	uint32_t count;
	uint32_t capacity;

	void* memory_block;
} ParticlePool;

typedef struct {
	EmitterConfig config;
	ParticlePool pool;

	float emit_accumulator;
	bool active;

	float offset_x;
	float offset_y;
} Emitter;

typedef struct {
	Emitter* emitters;
	uint32_t emitter_count;
	uint32_t emitter_capacity;

	uint64_t rng_state;
} ParticleSystem;

// ------------------------ API ------------------------------
ParticleSystem* particle_system_create(void);
void particle_system_destroy(ParticleSystem* sys);

void particle_system_update(ParticleSystem* sys, float dt);
void particle_system_render(const ParticleSystem* sys);
uint32_t particle_system_get_particle_count(const ParticleSystem* sys);


Emitter* particle_system_add_emitter(ParticleSystem* sys, const EmitterConfig* config);
bool particle_system_remove_emitter(ParticleSystem* sys, Emitter* em);

void emitter_set_position(Emitter* em, float x, float y);
void emitter_start(Emitter* em);
void emitter_stop(Emitter* em);
void emitter_burst(Emitter* em, ParticleSystem* sys, uint32_t count);

#endif  // PARTICLES_H
