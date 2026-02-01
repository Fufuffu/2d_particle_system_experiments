#include "template.h"

#define SCREEN_WIDTH 1664
#define SCREEN_HEIGHT 936

GameMemory* g_mem;

void game_init_window() {
	SetConfigFlags(FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
	InitWindow(SCREEN_WIDTH, SCREEN_HEIGHT, "Particle System Demo");
	SetExitKey(KEY_NULL);
}

static void init_fire_smoke(void) {
	g_mem->ps = particle_system_create();

	EmitterConfig fire_cfg = {
		.spawn_x = 0.0f,
		.spawn_y = 0.0f,
		.spawn_radius = 10.0f,

		.emit_rate = 1000.0f,

		.angle_deg = {-110.0f, -70.0f},
		.speed_start = {100.0f, 200.0f},
		.speed_end = {20.0f, 50.0f},

		.lifetime = {0.5f, 1.5f},

		.size_start = {15.0f, 25.0f},
		.size_end = {2.0f, 5.0f},

		.color_start =
		{
			.r_min = 255, .r_max = 255,
			.g_min = 150, .g_max = 220,
			.b_min = 0,   .b_max = 50,
			.a_min = 255, .a_max = 255,
		},
		.color_end =
		{
			.r_min = 255, .r_max = 255,
			.g_min = 0,   .g_max = 50,
			.b_min = 0,   .b_max = 0,
			.a_min = 0,   .a_max = 30,
		},

		.rotation_start = {0.0f, 360.0f},
		.rot_speed = {-90.0f, 90.0f},

		.atlas = &g_mem->atlas,
		.src_rect = {0, 0, 512, 512},

		.blend_mode = BLEND_ADDITIVE,
		.max_particles = 10000,
	};

	g_mem->fire = particle_system_add_emitter(g_mem->ps, &fire_cfg);
	emitter_set_position(g_mem->fire, SCREEN_WIDTH / 2.0f, SCREEN_HEIGHT / 2.0f);
	emitter_start(g_mem->fire);

	EmitterConfig smoke_cfg = {
		.spawn_x = 0.0f,
		.spawn_y = -10.0f,
		.spawn_radius = 20.0f,

		.emit_rate = 200.0f,

		.angle_deg = {-100.0f, -80.0f},
		.speed_start = {30.0f, 60.0f},
		.speed_end = {10.0f, 20.0f},

		.lifetime = {2.0f, 10.0f},

		.size_start = {40.0f, 60.0f},
		.size_end = {80.0f, 120.0f},

		.color_start =
		{
			.r_min = 80,  .r_max = 120,
			.g_min = 80,  .g_max = 120,
			.b_min = 80,  .b_max = 120,
			.a_min = 130, .a_max = 170,
		},
		.color_end =
		{
			.r_min = 50, .r_max = 80,
			.g_min = 50, .g_max = 80,
			.b_min = 50, .b_max = 80,
			.a_min = 0,  .a_max = 0,
		},

		.rotation_start = {0.0f, 360.0f},
		.rot_speed = {-30.0f, 30.0f},

		.atlas = &g_mem->atlas,
		.src_rect = {512, 0, 512, 512},

		.blend_mode = BLEND_ALPHA,
		.max_particles = 10000,
	};

	g_mem->smoke = particle_system_add_emitter(g_mem->ps, &smoke_cfg);
	emitter_set_position(g_mem->smoke, SCREEN_WIDTH / 2.0f, SCREEN_HEIGHT / 2.0f);
	emitter_start(g_mem->smoke);
}

static void init_water_sprinkler(void) {
	float sprinkler_x = SCREEN_WIDTH / 2.0f;
	float sprinkler_y = SCREEN_HEIGHT - 100.0f;

	float stream_angles[] = { -110.0f, -100.0f, -90.0f, -80.0f, -70.0f };

	for (int i = 0; i < 5; i++) {
		EmitterConfig water_cfg = {
			.spawn_x = 0.0f,
			.spawn_y = 0.0f,
			.spawn_radius = 3.0f,

			.emit_rate = 600.0f,

			.angle_deg = { stream_angles[i] - 3.0f, stream_angles[i] + 3.0f },
			.speed_start = { 300.0f, 400.0f },
			.speed_end = { 150.0f, 250.0f },

			.lifetime = { 1.5f, 2.5f },

			.size_start = { 4.0f, 8.0f },
			.size_end = { 2.0f, 4.0f },

			.color_start =
			{
				.r_min = 100, .r_max = 150,
				.g_min = 180, .g_max = 220,
				.b_min = 230, .b_max = 255,
				.a_min = 200, .a_max = 255,
			},
			.color_end =
			{
				.r_min = 80,  .r_max = 120,
				.g_min = 200, .g_max = 240,
				.b_min = 255, .b_max = 255,
				.a_min = 50,  .a_max = 100,
			},

			.rotation_start = { 0.0f, 0.0f },
			.rot_speed = { 0.0f, 0.0f },

			.atlas = &g_mem->atlas,
			.src_rect = {0, 0, 512, 512},

			.blend_mode = BLEND_ALPHA,
			.gravity_x = 0.0f,
			.gravity_y = 400.0f,
			.max_particles = 3000,
		};

		g_mem->water_streams[i] = particle_system_add_emitter(g_mem->ps, &water_cfg);
		emitter_set_position(g_mem->water_streams[i], sprinkler_x, sprinkler_y);
		emitter_start(g_mem->water_streams[i]);
	}
}

void game_init() {
	g_mem = (GameMemory*)malloc(sizeof(GameMemory));
	assert(g_mem && "RAM? :(");

	g_mem->atlas = LoadTexture("../../../../assets/atlas.png");

	init_fire_smoke();
	init_water_sprinkler();
}

bool game_update() {
	float dt = GetFrameTime();

	Vector2 mouse = GetMousePosition();
	emitter_set_position(g_mem->fire, mouse.x, mouse.y);
	emitter_set_position(g_mem->smoke, mouse.x, mouse.y);

	if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
		emitter_burst(g_mem->fire, g_mem->ps, 200);
	}

	if (IsKeyPressed(KEY_SPACE)) {
		if (g_mem->fire->active) {
			emitter_stop(g_mem->fire);
			emitter_stop(g_mem->smoke);
		}
		else {
			emitter_start(g_mem->fire);
			emitter_start(g_mem->smoke);
		}
	}

	particle_system_update(g_mem->ps, dt);

	BeginDrawing();
	{
		ClearBackground(BLACK);

		particle_system_render(g_mem->ps);

		DrawFPS(10, 10);
		DrawText(TextFormat("Particles: %u",
			particle_system_get_particle_count(g_mem->ps)),
			10, 35, 20, WHITE);
		DrawText("Move mouse to control fire", 10, 60, 16, GRAY);
		DrawText("Click for burst, Space to toggle", 10, 80, 16, GRAY);
	}
	EndDrawing();

	return !WindowShouldClose();
}

void game_shutdown() {
	particle_system_destroy(g_mem->ps);
	UnloadTexture(g_mem->atlas);
}

void game_shutdown_window() {
	CloseWindow();
}

void* game_memory() {
	return g_mem;
}

size_t game_memory_size() {
	return sizeof(GameMemory);
}

void game_hotreloaded(void* memory) {
	g_mem = (GameMemory*)memory;
}

bool game_should_restart() {
	return IsKeyDown(KEY_R);
}