#include "render/shared_shader_constants.h"
#ifndef RENDER_RENDER_WATER_GLOBALS_H
#define RENDER_RENDER_WATER_GLOBALS_H

#include "math/real_math_types.h"

struct s_water_ripple_render_state
{
    float depth_bias;
    char reserved[0x1C];
    unsigned long ripple_index;
    long ripple_buffer_index;
};

extern "C" {
extern const real_vector4d *g_water_memexport_stream_constants;
extern const float k_random_word_normalization;
extern long g_water_tessellation_primitive_type;
extern const unsigned int k_water_tessellation_primitive_counts[][2];
extern bool g_water_interaction_enabled;
extern int g_water_camera_in_water;
extern long g_water_part_count;
extern long g_water_cluster_part_indices[];
extern int g_water_ripple_write_index;
extern s_water_ripple_render_state g_water_ripple_render_state;
extern void *g_water_ripple_update_buffer_address;
extern unsigned char g_water_refraction_enabled;
// The original Xbox (port/xbox/override: this header is the game's with this change): render_water.cpp's
// c_water_renderer::update_water_part_list stores a whole XMMATRIX into this array through an (XMMATRIX *) cast,
// which the compiler makes an aligned 16-byte store (movaps), while the array itself is declared with float
// alignment; where it lands at an address that is not a multiple of 16 the store faults (a general protection fault,
// reported as a read of address 0, on the render thread at the first frame in a level with water). The game's data
// layout decided it: a few bytes more or less of data anywhere ahead of render_water.cpp's moved it from a multiple
// of 16 (every build so far) to 4 past one. Declared aligned here, the definition (render_water.cpp includes this
// header ahead of it) is placed on a 16-byte boundary in every build, as the Xbox 360's was.
extern real_vector4d g_water_inverse_view_projection_matrix[4] __attribute__((aligned(16)));
extern float g_render_far_plane;
extern unsigned char g_water_wireframe_enabled;
extern void *g_water_ripple_append_buffer_address;
}

extern "C" long g_water_interaction_last_time;
extern "C" {
extern long g_rasterizer_current_z_buffer_mode;
extern long g_rasterizer_alpha_blend_mode;
}

#endif
