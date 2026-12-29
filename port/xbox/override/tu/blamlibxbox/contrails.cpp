// The original Xbox (port/xbox/override): the game's file with its trails, beams and light volumes handed to the renderer (build 110)
// blamlibxbox/contrails.obj: from the records 0x14b590 0x14b6e8 0x14bb18 0x14bdd8 0x232ce8 0x2b4548 0x2b4620 0x2b46d8 0x2b4770 0x2b4840 0x2b4948 0x2b49b0 0x2b4a98 0x2b4b50 0x2b4c38 0x2b4d28 0x2b4ee8 0x2b4f50 0x2b4fa8 0x2b5090 0x2b5130 0x2b5200 0x2b52f0 0x2b5308 0x2b5558 0x2b5630 0x2b5830 0x2b5990 0x2b5b08 0x2b5d00 0x2b5d08 0x2b5e68 0x2b6018 0x2b60d0 0x2b6170 0x2b6190 0x2b6230 0x2b6250 0x2b62f0 0x2b6310 0x2b63b0 0x2b6ff8 0x45f268 0x45f2c8 0x45fd80 0x45fe20 0x461210 0x552d60
// @address 0x8c43a8 g_effect_budget_limits
// @address 0x11df7f8 g_light_volume_location_data
#include "effects/effect_runtime_storage.h"
// @address 0x11df790 g_particle_instance_owner_data
// @address 0x11df7f4 g_particle_instance_location_data
// @address 0x11df814 g_particle_instance_data
// @address 0x11df804 g_contrail_gpu_data
// @address 0x11df820 g_contrail_gpu_row_data
#include "effects/particle_array_globals.h"
#include "memory/tls_data_arrays.h"
// @flags /TP /O2
#include <xtl.h>
#include "math/matrix_math_types.h"
#include "effects/effect_array_globals.h"
#include "memory/data_types.h"
#include "gpu_particle/contrail_update_shader_pair.h"
// @address 0x2b7830 ?evaluate@?$c_editable_property@Vc_light_volume_states@@@@QBAMPBVc_light_volume_states@@@Z
// @address 0x232ce8 ?__tls_set_g_contrail_location_allocator@@YAXPAX@Z
// @address 0x2b6ff8 ?__tls_set_g_contrail_profile_allocator@@YAXPAX@Z
// @address 0x45f2c8 ?__tls_set_g_contrail_allocator@@YAXPAX@Z
// @address 0x552d60 ?__tls_set_g_contrail_system_allocator@@YAXPAX@Z
// @address 0x2b4d10 ?__tls_set_g_decal_array_allocator@@YAXPAX@Z
// @address 0x2b5e50 ?__tls_set_g_hs_thread_non_deterministic_data_allocator@@YAXPAX@Z
// @address 0x2b4530 ?__tls_set_g_object_list_header_data_allocator@@YAXPAX@Z
// @address 0x1ec580 ?data_delete_all@@YAXPAUs_data_array@@@Z
// @address 0x1ec160 ?data_new@@YAPAUs_data_array@@PBDJJJPAVc_allocation_base@@@Z
// @address 0x1ec830 ?data_set_new_base_address@@YAXPAPAUs_data_array@@PAU1@@Z
// @address 0xaae70 ?datum_new@@YAJPAUs_data_array@@@Z
// @address 0x4614b0 ?initialize_shaders@c_contrail_gpu@@CAXXZ
// @address 0x1d6bb0 ?restricted_region_free_member@@YAXJJ@Z
// @address 0x46af10 ?rasterizer_vertex_get_stride_from_declaration@@YAEPBUrasterizer_vertex_declaration@@@Z
// @address 0x2b4a98 ?query_effect@c_contrail_system@@QAAXM@Z
#include "cseries/crt_xdk.h"
#include <stdlib.h>
#include "tag_files/tag_types.h"
#include "cache/restricted_memory_regions.h"
#include "effects/contrails.h"
#include "effects/decals.h"
#include "hs/hs_runtime.h"
#include "hs/object_lists.h"
#include "rasterizer/rasterizer_vertex_definitions.h"
#include "effects/effects.h"
#include "gpu_particle/contrail_gpu_types.h"
#include "gpu_particle/contrail_gpu.h"
#include "gpu_particle/particle_block.h"
#include "effects/particle.h"
#include "effects/effect_contrail_location_types.h"
#include "effects/particle_system_limits_owner_types.h"
#include "effects/transparent_sort_layer_types.h"
#include "effects/event_status_types.h"
#include "effects/effect_contrail_profile_types.h"
#include "render/render_objects_static_lighting.h"
#include "rasterizer/rasterizer_vertex_types.h"
#include "math/real_math_types.h"
#include "effects/light_volume_states.h"
#include "effects/light_volumes_globals.h"
#include "cache/restricted_memory.h"
#include "cache/restricted_memory_registration.h"
#include "math/function_definitions.h"
#include "effects/contrails_globals.h"
#include "gpu_particle/gpu_particle_globals.h"
#include "memory/data.h"
#include "math/random_math_range.h"
#include "cache/cache_files.h"
#include "visibility/visibility_projections_and_volumes.h"
#include "math/real_math_globals.h"

#include "effects/effect_lightprobe_slot_data.h"


#include "effects/effect_budget_limits.h"

#include "effects/effect_gpu_states.h"

#include "gpu_particle/contrail_queue_system.h"
#include "gpu_particle/spawn_shader_pair.h"
#include "gpu_particle/contrail_shader_globals.h"
#include "effects/contrail_profile.h"
#include "effects/contrail.h"
#include "effects/contrail_location.h"
#include "effects/contrail_system.h"
#include "effects/editable_property.h"
#include "effects/contrail_definition_types.h"
#include "tag_files/tag_groups.h"
#include "effects/contrail_states_types.h"
#include "cache/restricted_memory_layout.h"
#include "multithreading/thread_tls.h"
#include "cache/restricted_memory_regions_inline.h"
#include "effects/contrail_gpu.h"
#include "math/real_math.h"
#include "scenario/scenario_resource_registry.h"

void __tls_set_g_contrail_location_allocator(void *object)
{
    data_set_new_base_address((s_data_array **)&g_effect_lightprobe_slot_data, (s_data_array *)object);
}
static __forceinline void invalidate_data_array(s_data_array *array)
{
    array->valid = false;
}

// @address 0x7be9b8 g_contrail_spawn_shaders

static __forceinline void contrails_make_data_valid(s_data_array *data)
{
    data->valid = true;
    data_delete_all(data);
}
__forceinline c_contrail_gpu *c_contrail_gpu::get(long index)
{
        return datum_get<c_contrail_gpu>((s_data_array *)g_contrail_gpu_data, index);
    }
__forceinline void c_contrail_gpu::initialize_for_map()
{
        initialize_shaders();
        x_queued_buffer_system.reset_active();
        contrails_make_data_valid((s_data_array *)g_contrail_gpu_data);
        contrails_make_data_valid((s_data_array *)g_contrail_gpu_row_data);
    }
__forceinline void c_contrail_gpu::dispose_from_map()
{
        invalidate_data_array((s_data_array *)g_contrail_gpu_row_data);
        invalidate_data_array((s_data_array *)g_contrail_gpu_data);
        x_queued_buffer_system.reset_active();
        dispose_shaders();
    }

// @address 0x7bea08 g_contrail_update_shaders

__forceinline void c_contrail_gpu::dispose_shaders()
{
    g_contrail_spawn_shaders.dispose();
    g_contrail_update_shaders.dispose();
    g_contrail_render_vertex_shader.shader_reference = 0;
}


__forceinline void c_contrail_profile::initialize_for_map() { contrails_make_data_valid((s_data_array *)g_contrail_profile_data); }
__forceinline void c_contrail_profile::dispose_from_map() { invalidate_data_array((s_data_array *)g_contrail_profile_data); }
__forceinline void c_contrail::initialize_for_map() { contrails_make_data_valid(g_contrail_data_array); }
__forceinline void c_contrail::dispose_from_map() { invalidate_data_array(g_contrail_data_array); }
__forceinline void c_contrail_location::initialize_for_map() { contrails_make_data_valid(g_contrail_location_data); }
__forceinline void c_contrail_location::dispose_from_map() { invalidate_data_array(g_contrail_location_data); }

static __forceinline float contrail_real_random_range(unsigned long *seed, float minimum, float maximum)
{
    random_seed_next(seed);
    float fraction = (float)(*seed >> 16) * 1.5259022e-05f;
    return minimum + fraction * (maximum - minimum);
}
__forceinline float c_contrail::real_internal_random_range(float minimum, float maximum) const
{
    return contrail_real_random_range(&random_seed, minimum, maximum);
}


__forceinline long c_contrail_gpu::create(long owner)
{
    long index = datum_new((s_data_array *)g_contrail_gpu_data);
    c_contrail_gpu *gpu = &((c_contrail_gpu *)((s_data_array *)g_contrail_gpu_data)->data)[(unsigned short)index];
    gpu->contrail_index = owner;
    gpu->first_row_index = -1;
    gpu->profile_count = 0;
    gpu->flags = 0;
    return index;
}
static __forceinline const c_contrail_definition *contrail_get_definition(const c_contrail *contrail)
{
    const c_contrail_location *location = c_contrail_location::get(contrail->location_index);
    const char *system_data = g_contrail_system_data->data;
    const c_contrail_system *system = (const c_contrail_system *)(system_data + (unsigned short)location->system_index * sizeof(c_contrail_system));
    const s_contrail_system_definition *definition =
        (const s_contrail_system_definition *)((void *)tag_get(0, system->definition_index));
    return &definition->contrails[contrail->definition_index];
}

// @address 0x8c43b4 k_contrail_default_used_flags
extern "C" {
unsigned long k_contrail_default_used_flags;
}
// @address 0x14b590 ?frame_advance_all@c_contrail_system@@SAXM@Z
void c_contrail_system::frame_advance_all(float delta_time)
{
    if (!(delta_time <= 0.0f)) {
        c_data_iterator<c_contrail_system> iterator;
        iterator.begin(g_contrail_system_data);
        while (iterator.next()) {
            c_contrail_system *system = iterator.get_datum();
            system->query_effect(delta_time);
            if (system->get_should_pulse()) system->pulse(delta_time, false);
        }
    }
    c_data_iterator<c_contrail_system> iterator;
    iterator.begin(g_contrail_system_data);
    while (iterator.next()) {
        c_contrail_system *system = iterator.get_datum();
        if (system->get_should_frame_advance()) system->frame_advance(delta_time);
        if (!system->get_should_live() && !system->get_should_frame_advance()) contrail_system_destroy(iterator.get_index());
    }
}
// @address 0x14bdd8 contrail_evaluate_instance_properties
static __forceinline s_contrails_property_row *contrails_property_row_get(const s_particle_instance *instance)
{
    const s_effect_contrail_location *entry = datum_get<s_effect_contrail_location>(g_particle_instance_location_data, instance->location_index);
    const s_effect_contrail_profile *location = datum_get<s_effect_contrail_profile>(g_particle_instance_owner_data, entry->owner_index);
    const s_contrails_property_block *block =
        (const s_contrails_property_block *)((void *)tag_get(0, location->effect_index));
    return &block->rows[instance->definition_index];
}
static __forceinline void contrails_property_evaluate(s_contrails_property_row *row, long property_index, long *value, s_object_14 *states)
{
    if (*value == -1 || !row->properties[property_index].is_constant_over_time())
        *(float *)value = row->properties[property_index].evaluate((const c_light_volume_states *)states);
}
void contrail_evaluate_instance_properties(s_particle_instance *instance, float unused, s_object_14 *states)
{
    if (instance != states->source) {
        unsigned long valid = states->valid;
        states->source = instance;
        states->valid = valid & ~0x30;
        contrail_states_update_values(states, 48);
    }
    s_contrails_property_row *row = contrails_property_row_get(instance);
    contrails_property_evaluate(row, 0, (long *)&instance->length, states);
    contrails_property_evaluate(row, 1, (long *)&instance->offset, states);
    contrails_property_evaluate(row, 2, (long *)&instance->density, states);
    contrails_property_evaluate(row, 3, (long *)&instance->profile_length, states);
}
// @address 0x2b4548 contrails_initialize
extern "C" void contrails_initialize()
{
    g_contrail_system_data = data_new("contrail_system", 160, sizeof(c_contrail_system), 0, (c_allocation_base *)&g_contrail_system_allocator);
    g_contrail_location_data = data_new("contrail", 160, sizeof(c_contrail_location), 0,
        (c_allocation_base *)&g_contrail_location_allocator);
    g_contrail_data_array = data_new("contrail", 160, sizeof(c_contrail), 0, (c_allocation_base *)&g_contrail_allocator);
    g_contrail_profile_data = data_new("contrail_profile", 1, sizeof(c_contrail_profile), 0,
        (c_allocation_base *)&g_contrail_profile_allocator);
    contrail_gpu_initialize();
}



// @address 0x2b4620 ?initialize_for_map@c_contrail_system@@SAXXZ
void c_contrail_system::initialize_for_map()
{
    contrails_make_data_valid(g_contrail_system_data);
    c_contrail_location::initialize_for_map();
    c_contrail::initialize_for_map();
    c_contrail_profile::initialize_for_map();
    c_contrail_gpu::initialize_for_map();
}

// @address 0x2b46d8 ?dispose_from_map@c_contrail_system@@SAXXZ
void c_contrail_system::dispose_from_map()
{
    c_contrail_gpu::dispose_from_map();
    c_contrail_profile::dispose_from_map();
    c_contrail::dispose_from_map();
    c_contrail_location::dispose_from_map();
    invalidate_data_array(g_contrail_system_data);
}

static __forceinline void contrails_destroy_system(long index)
{
    if (index != -1) {
        c_contrail_system *system = c_contrail_system::get(index);
        long location_index = system->first_location;
        system->first_location = -1;
        if (location_index != -1) {
            c_contrail_location::destroy(location_index);
        }
        ::datum_delete(g_contrail_system_data, index);
    }
}

// @address 0x2b4770 contrail_systems_dispose_unused
extern "C" void contrail_systems_dispose_unused(const s_game_non_bsp_zone_set *old_zone_set, const s_game_non_bsp_zone_set *new_zone_set,
    c_scenario_resource_registry *pending_zone_registry)
{
    c_data_iterator<c_contrail_system> iterator;
    iterator.begin(g_contrail_system_data);
    while (iterator.next()) {
        c_contrail_system *system = iterator.get_datum();
        long definition_index = system->definition_index & 65535;
        if (!pending_zone_registry->is_tag_available(definition_index))
            contrails_destroy_system(iterator.get_index());
    }
}

// @address 0x2b4840 ?create@c_contrail_system@@SAJEJJEJJE@Z
long c_contrail_system::create(unsigned char type, long definition_index, long owner, unsigned char priority, long location, long unused, unsigned char extra)
{
    long result = -1;
    if (g_contrail_system_data->actual_count + 1 <=
        g_effect_budget_limits->table->blocks[_contrail_system_budget].limits[type].maximum_count) {
        long index = datum_new(g_contrail_system_data);
        c_contrail_system *system = get(index);
        system->definition_index = definition_index;
        system->type = type;
        system->owner = owner;
        system->priority = priority;
        system->location = (short)location;
        system->first_location = -1;
        system->age = 0.0f;
        system->pulse_time = 0.0f;
        system->distance = 0.0f;
        system->extra = extra;
        system->bsp_index = -1;
        system->lod = 0;
        system->set_flag(1, true);
        system->set_flag(2, true);
        system->set_flag(4, false);
        system->set_flag(8, false);
        system->set_flag(16, false);
        g_contrail_system_creation_enabled[type] = true;
        result = index;
    } else {
        g_contrail_system_creation_enabled[type] = false;
    }
    return result;
}

// @address 0x2b4948 contrail_system_destroy
extern "C" void contrail_system_destroy(long index)
{
    contrails_destroy_system(index);
}

static __forceinline void contrails_location_add_sibling(c_contrail_location *location, long index)
{
    if (location->sibling == -1) location->sibling = index;
    else {
        c_contrail_location *next = c_contrail_location::get(location->sibling);
        next->add_sibling(index);
    }
}
// @address 0x2b49b0 ?add_contrail_location@c_contrail_system@@QAAJPBUreal_matrix4x3@@K@Z
long c_contrail_system::add_contrail_location(const real_matrix4x3 *matrix, unsigned long seed)
{
    long system_index = (this - (c_contrail_system *)g_contrail_system_data->data) | (identifier << 16);
    long index = c_contrail_location::create(type, system_index, matrix, seed);
    if (index != -1) {
        if (first_location == -1) first_location = index;
        else {
            c_contrail_location *location = c_contrail_location::get(first_location);
            contrails_location_add_sibling(location, index);
        }
    }
    return index;
}

// @address 0x2b4b50 ?pulse@c_contrail_system@@QAAXM_N@Z
// @address 0x2b4a98 ?query_effect@c_contrail_system@@QAAXM@Z
void c_contrail_system::query_effect(float delta_time)
{
    if (!(delta_time <= 0.0f))
        effect_update_contrail_system((s_effect_update_location *)this, delta_time);
    unsigned long status = effect_get_event_status(owner, priority, location, &age);
    if (status >= 1) {
        if (status != 1)
            flags &= ~3;
        else
            set_flag(2, age == 0.0f);
    } else {
        flags |= 2;
    }
}
void c_contrail_system::pulse(float delta_time, bool force)
{
    c_contrail_states states;
    states.set_contrail_system(this);
    long index = first_location;
    while (index != -1) {
        c_contrail_location *location = c_contrail_location::get(index);
        contrail_location_pulse(location, delta_time, force || !get_should_pulse(), &states);
        index = location->sibling;
    }
    set_flag(4, true);
}
// @address 0x2b4d28 ?create@c_contrail_location@@SAJEJPBUreal_matrix4x3@@K@Z
long c_contrail_location::create(unsigned char type, long parent, const real_matrix4x3 *matrix, unsigned long seed)
{
    long result = -1;
    if (g_contrail_location_data->actual_count + 1 <=
        g_effect_budget_limits->table->blocks[_contrail_location_budget].limits[type].maximum_count) {
        result = datum_new(g_contrail_location_data);
        c_contrail_location *location = get(result);
        location->sibling = -1;
        location->system_index = parent;
        location->contrail_index = -1;
        location->matrix = *matrix;
        location->last_position = matrix->position;
        location->velocity = *global_zero_vector3d;
        const c_contrail_system *system = c_contrail_system::get(parent);
        const s_contrail_system_definition *definition =
            (const s_contrail_system_definition *)tag_get(0, system->definition_index);
        c_contrail *previous = 0;
        for (long i = 0; i < definition->count; ++i) {
            long index = c_contrail::create(type, result, i, seed);
            if (index != -1) {
                if (previous) previous->sibling = index;
                else location->contrail_index = index;
                previous = c_contrail::get(index);
            }
        }
        g_contrail_location_creation_enabled[type] = true;
    } else {
        g_contrail_location_creation_enabled[type] = false;
    }
    return result;
}

// @address 0x2b4ee8 ?destroy@c_contrail_location@@SAXJ@Z
void c_contrail_location::destroy(long index)
{
    c_contrail_location *location = get(index);
    if (location->contrail_index != -1) {
        c_contrail::destroy(location->contrail_index);
    }
    if (location->sibling != -1) {
        destroy(location->sibling);
    }
    ::datum_delete(g_contrail_location_data, index);
}

// @address 0x2b4f50 ?add_sibling@c_contrail_location@@QAAXJ@Z
void c_contrail_location::add_sibling(long index)
{
    if (sibling == -1) {
        sibling = index;
    } else {
        c_contrail_location *next;
        next = get(sibling);
        next->add_sibling(index);
    }
}

// @address 0x2b4fa8 contrail_location_update_matrix
extern "C" void contrail_location_update_matrix(c_contrail_location *location, float delta_time, const real_matrix4x3 *matrix)
{
    real_point3d old_position = location->matrix.position;
    location->matrix = *matrix;
    real_vector3d velocity;
    if (delta_time == 0.0f) {
        velocity = *global_zero_vector3d;
    } else {
        float inverse_delta_time = 1.0f / delta_time;
        velocity.i = (old_position.x - location->matrix.position.x) * inverse_delta_time;
        velocity.j = (old_position.y - location->matrix.position.y) * inverse_delta_time;
        velocity.k = (old_position.z - location->matrix.position.z) * inverse_delta_time;
    }
    location->velocity = velocity;
}

// @address 0x2b5090 contrail_location_pulse
extern "C" void contrail_location_pulse(c_contrail_location *location, float delta_time, bool force, c_contrail_states *states)
{
    if (location != states->location) {
        states->location = location;
        states->flags &= ~0x800u;
        states->update_states(0x800);
    }
    long index = location->contrail_index;
    while (index != -1) {
        c_contrail *contrail = c_contrail::get(index);
        contrail->pulse(delta_time, force, states);
        index = contrail->sibling;
    }
}


__forceinline void c_contrail::frame_advance(float delta_time)
{
    c_contrail_gpu *gpu = c_contrail_gpu::get(gpu_index);
    set_should_frame_advance(gpu->get_alive());
}

// @address 0x2b5130 ?frame_advance@c_contrail_location@@QAAXM@Z
void c_contrail_location::frame_advance(float delta_time)
{
    bool should_frame_advance = false;
    long index = contrail_index;
    while (index != -1) {
        c_contrail *contrail = c_contrail::get(index);
        contrail->frame_advance(delta_time);
        should_frame_advance = should_frame_advance || contrail->get_should_frame_advance();
        index = contrail->get_next_sibling_index();
    }
    set_should_frame_advance(should_frame_advance);
}

// @address 0x2b52f0 contrail_set_base_address
extern "C" void contrail_set_base_address(void *object)
{
    data_set_new_base_address(&g_contrail_data_array, (s_data_array *)object);
}

// @address 0x2b5308 ?create@c_contrail@@SAJEJJK@Z
long c_contrail::create(unsigned char type, long parent, long definition_index, unsigned long seed)
{
    long index = -1;
    if (g_contrail_data_array->actual_count + 1 <= g_effect_budget_limits->table->blocks[_contrail_budget].limits[type].maximum_count) {
        index = datum_new(g_contrail_data_array);
        c_contrail *contrail = get(index);
        contrail->location_index = parent;
        contrail->definition_index = definition_index;
        contrail->sibling = -1;
        contrail->first_profile = -1;
        contrail->gpu_index = c_contrail_gpu::create(index);
        const c_contrail_definition *definition = contrail_get_definition(contrail);
        contrail->flags = 0;
        contrail->set_should_frame_advance(false);
        contrail->random_seed = seed;
        for (long random_index = 0; random_index < 2; ++random_index)
            contrail->random[random_index] = contrail->real_internal_random_range(0.0f, 1.0f);
        contrail->age = 0.0f;
        contrail->distance = 0.0f;
        contrail->position = *global_origin3d;
        contrail->initial0 = (bool)((definition->flags >> 3) & 1) ? contrail->random[0] : 0.0f;
        contrail->initial1 = (bool)((definition->flags >> 4) & 1) ? contrail->random[1] : 0.0f;
        contrail->property0 = -1;
        contrail->property1 = -1;
        g_contrail_creation_enabled[type] = true;
    } else {
        g_contrail_creation_enabled[type] = false;
    }
    return index;
}

// @address 0x2b5558 ?destroy@c_contrail@@SAXJ@Z
void c_contrail::destroy(long index)
{
    c_contrail *contrail = get(index);
    long profile_index = contrail->first_profile;
    while (profile_index != -1) {
        c_contrail_profile *profile = c_contrail_profile::get(profile_index);
        long next_profile_index = profile->get_next_sibling_index();
        c_contrail_profile::destroy(profile_index);
        profile_index = next_profile_index;
    }
    long gpu_index = contrail->gpu_index;
    if (gpu_index != -1) {
        c_contrail_gpu *gpu = c_contrail_gpu::get(gpu_index);
        particle_block_delete_contrail_block(gpu->first_row_index, true);
        gpu->profile_count = 0;
        gpu->first_row_index = -1;
        gpu->flags = 0;
        ::datum_delete((s_data_array *)g_contrail_gpu_data, gpu_index);
    }
    long sibling_index = contrail->sibling;
    if (sibling_index != -1) {
        destroy(sibling_index);
    }
    ::datum_delete(g_contrail_data_array, index);
}

static __forceinline c_contrail_gpu *contrails_gpu_get(long index)
{
    return datum_get<c_contrail_gpu>((s_data_array *)g_contrail_gpu_data, index);
}
// ---------- PORT_XBOX_RENDER (build 110): trails, beams and light volumes on the NV2A (port/xbox/render/xr_trails.h).
// The Xbox 360 kept them on its GPU; here each new profile of a trail goes to the renderer as c_contrail::create_profile makes
// it, and once a view the beams and the light volumes the game has are handed over with their tags' functions worked out.
#include "render_methods/render_method_definitions.h"
#include "bitmaps/bitmap_group_definitions.h"
#include "bitmaps/bitmap_data.h"
#include "bitmaps/bitmap_group.h"
#include "rasterizer/rasterizer_textures_cache.h"
#include "effects/light_volume_types.h"
#include "effects/light_volume_location.h"
#include "effects/particle_instance_types.h"
#include "camera/director_storage_types.h"
#include "memory/tls_globals.h"

// (port/xbox/render/xr_game.h's, which this unit has no include path to: they must match field for field)
#define XR_GAME_PARTICLE_SAMPLES 9
#define XR_GAME_STRIP_PLACES 13
struct xr_game_strip_look
{
    const void *texture_header, *alpha_header, *palette_header;
    long tag, kind, blend_mode, fogged;
    int linear_base, linear_palette;
    float tiling[2], scroll[2];
    float fade_range, fade_cutoff;
    float acceleration[3];
    float size[XR_GAME_PARTICLE_SAMPLES], alpha[XR_GAME_PARTICLE_SAMPLES], color[3][XR_GAME_PARTICLE_SAMPLES];
    float row[XR_GAME_PARTICLE_SAMPLES], black[XR_GAME_PARTICLE_SAMPLES];
};
struct xr_game_trail_point
{
    unsigned long trail, look;
    float position[3], velocity[3];
    float inverse_lifespan, length, size, start;
    float color[4];
    float alpha, intensity;
    long temporary;
};
struct xr_game_strip
{
    unsigned long look;
    long camera, reversed;
    float origin[3], way[3];
    float offset, length, start;
    float profiles, profile_length, brightness_ratio;
    long count;
    float width[XR_GAME_STRIP_PLACES], color[XR_GAME_STRIP_PLACES][4], row[XR_GAME_STRIP_PLACES], black[XR_GAME_STRIP_PLACES];
};
extern "C" long xr_game_particle_limit(void);
extern "C" int xr_game_particle_in_view(const float *position, float size);
extern "C" int xr_game_strip_wants_look(unsigned long key);
extern "C" int xr_game_strips_open(void);
extern "C" void xr_game_trail_point(const struct xr_game_trail_point *point, const struct xr_game_strip_look *look);
extern "C" void xr_game_strip(const struct xr_game_strip *strip, const struct xr_game_strip_look *look);

template<class t_states> static float port_xbox_strip_value(const c_editable_property_base *property, const t_states *states)
{
    float value = property->evaluate(states);
    return value == value && value > -1.0e6f && value < 1.0e6f ? value : 0.0f;
}

// (the function of a property lies after its four selector bytes; the number it gives is a place in its colours)
template<class t_states> static void port_xbox_strip_color(const c_editable_property_base *property, const t_states *states, float *color)
{
    real_rgb_color mapped = { 1.0f, 1.0f, 1.0f };
    ((const c_function_definition *)((const char *)property + 4))->map_to_color_range_legacy(port_xbox_strip_value(property, states), &mapped);
    color[0] = mapped.red;
    color[1] = mapped.green;
    color[2] = mapped.blue;
}

// (as particle_block.cpp's: linear light to the display's terms, what is over white kept)
static void port_xbox_strip_display(float *color)
{
    float most = 1.0f;
    for (long channel = 0; channel < 3; channel++)
        if (color[channel] > most)
            most = color[channel];
    for (long channel = 0; channel < 3; channel++)
    {
        const float share = color[channel] / most;
        if (share < 1.0f)
            color[channel] = share > 0.0f ? most * (float)pow((double)share, 1.0 / 2.2) : 0.0f;
    }
}

static const void *port_xbox_strip_texture(const s_render_method_postprocess_definition *postprocess, long number, long *curve)
{
    if (curve)
        *curve = 0;
    if (number < 0 || number >= postprocess->textures.count)
        return 0;
    const s_render_method_texture *texture = (const s_render_method_texture *)postprocess->textures.address + number;
    if (texture->bitmap.index == -1)
        return 0;
    const bitmap_group *group = (const bitmap_group *)tag_get('bitm', texture->bitmap.index);
    long bitmap_index = texture->index;
    if (bitmap_index > group->bitmaps.count - 1)
        bitmap_index = group->bitmaps.count - 1;
    c_rasterizer_texture_ref texture_ref;
    texture_ref.clear();
    const bitmap_data *entry = 0;
    if (bitmap_index < 0 ||
        !::bitmap_group_get_xenon_hardware_format(texture->bitmap.index, bitmap_index, &texture_ref, &entry, (__int64 *)0) ||
        !texture_ref.valid())
        return 0;
    if (curve)
        *curve = ((const bitmap_data *)group->bitmaps.address)[bitmap_index].curve;
    return texture_ref.get_d3d_texture();
}

// the material: the options in the templates' order (albedo: 0 its texture, 1 a palette's colours, 2 those with an alpha map;
// blend; black point; fog)
static void port_xbox_strip_material(xr_game_strip_look *look, const c_render_method *shader, bool light_volume, bool *black_point)
{
    const s_render_method_postprocess_definition *postprocess = shader->postprocess.count > 0 ? shader->get_postprocess_definition() : 0;
    look->blend_mode = 9;   // (its light added by its alpha)
    *black_point = false;
    if (!postprocess)
        return;
    const long albedo = shader->get_selected_option(0);
    long curve = 0, palette_curve = 0;
    look->blend_mode = postprocess->alpha_blend_mode;
    look->texture_header = port_xbox_strip_texture(postprocess, 0, &curve);
    if (albedo == 1 || albedo == 2)
        look->palette_header = port_xbox_strip_texture(postprocess, 1, &palette_curve);
    if (albedo == 2)
        look->alpha_header = port_xbox_strip_texture(postprocess, 2, 0);
    look->linear_base = curve == 3;
    look->linear_palette = palette_curve == 3;
    if (light_volume)
        look->fogged = shader->get_selected_option(2) > 0;
    else
    {
        *black_point = shader->get_selected_option(2) > 0;
        look->fogged = shader->get_selected_option(3) > 0;
    }
}

// one new profile of a trail, with the states as c_contrail::initialize_profile left them
static void port_xbox_trail_profile(const c_contrail *contrail, const c_contrail_profile *profile, const c_contrail_states *states, bool temporary)
{
    if (xr_game_particle_limit() <= 0)
        return;
    const c_contrail_location *location = datum_get<c_contrail_location>(g_contrail_location_data, contrail->location_index);
    const c_contrail_system *system = datum_get<c_contrail_system>(g_contrail_system_data, location->system_index);
    const c_contrail_definition *definition = contrail_get_definition(contrail);
    // (what only the one who fires sees stands in their camera's space: not drawn here)
    if (system->extra == 1 || !(profile->lifespan > 0.0f))
        return;
    struct xr_game_trail_point point;
    memset(&point, 0, sizeof(point));
    point.trail = (unsigned long)contrail->identifier * 0x9E3779B1UL ^ (unsigned long)(size_t)contrail;
    point.look = (unsigned long)(size_t)definition ^ 0x434E544CUL;
    point.position[0] = profile->position.x;
    point.position[1] = profile->position.y;
    point.position[2] = profile->position.z;
    point.velocity[0] = profile->velocity.i;
    point.velocity[1] = profile->velocity.j;
    point.velocity[2] = profile->velocity.k;
    point.inverse_lifespan = 1.0f / profile->lifespan;
    point.length = (contrail->flags & 2) ? profile->cumulative_length : 0.0f;
    point.size = 1.0f;
    point.start = contrail->initial0;
    point.color[0] = profile->color.red;
    point.color[1] = profile->color.green;
    point.color[2] = profile->color.blue;
    if (point.color[0] + point.color[1] + point.color[2] < 0.01f)
        point.color[0] = point.color[1] = point.color[2] = 1.0f;
    else
        port_xbox_strip_display(point.color);
    for (long channel = 0; channel < 3; channel++)
        if (point.color[channel] > 1.0f)
            point.color[channel] = 1.0f;
    point.color[3] = profile->scale < 0.0f ? 0.0f : profile->scale > 1.0f ? 1.0f : profile->scale;
    point.temporary = temporary;
    const bool wanted = xr_game_strip_wants_look(point.look) != 0;
    static xr_game_strip_look look;   // (large, and one thread makes the profiles)
    bool black_point = false;
    c_contrail_states aged = *states;
    // (the profile's four random numbers: the GPU had them as shares of one)
    for (long value = 2; value < 6; value++)
        aged.values[value] = profile->random[value - 2] * (1.0f / 65535.0f);
    // (and the rest, of which the game works out only what its own processor's part reads)
    const game_time_globals_definition *clock = tls_game_time_globals();
    aged.values[1] = 0.0f;
    aged.values[6] = clock ? (float)(clock->time % clock->ticks_per_second) * clock->tick_length : 0.0f;
    aged.values[7] = system->age;
    aged.values[8] = 0.0f;
    aged.values[9] = contrail->random[0];
    aged.values[10] = contrail->random[1];
    aged.values[11] = sqrtf(location->velocity.i * location->velocity.i + location->velocity.j * location->velocity.j +
        location->velocity.k * location->velocity.k);
    aged.values[12] = (float)system->lod;
    aged.values[13] = system->effect_scale_a;
    aged.values[14] = system->effect_scale_b;
    aged.values[15] = 0.0f;
    // (these two follow the trail's own age and speed as a rule, not a point's: then they are given with every point)
    const bool fades = ((const unsigned char *)&definition->profile_secondary_alpha)[0] == 0;
    const bool dims = ((const unsigned char *)&definition->profile_intensity)[0] == 0;
    point.alpha = fades ? 1.0f : port_xbox_strip_value(&definition->profile_secondary_alpha, &aged);
    const float strength = dims ? 1.0f : port_xbox_strip_value(&definition->profile_intensity, &aged);
    point.intensity = strength > 1.0f ? strength : strength > 0.0f ? (float)pow((double)strength, 1.0 / 2.2) : 0.0f;
    if (!wanted)
    {
        xr_game_trail_point(&point, 0);
        return;
    }
    memset(&look, 0, sizeof(look));
    look.tag = system->definition_index;
    port_xbox_strip_material(&look, &definition->shader, false, &black_point);
    look.tiling[0] = definition->uv_tiling_rate.i;
    look.tiling[1] = definition->second_flag && definition->first_flag == 2 ? definition->uv_tiling_rate.j * 0.5f : definition->uv_tiling_rate.j;
    look.scroll[0] = definition->uv_scroll_rate.i;
    look.scroll[1] = definition->uv_scroll_rate.j;
    if (definition->flags & 0x20)
    {
        look.fade_range = definition->origin_fade_range;
        look.fade_cutoff = definition->origin_fade_cutoff;
    }
    {
        // (a vector between two, by its function: they lie behind the property)
        const float *ends = (const float *)((const char *)&definition->profile_self_acceleration + sizeof(c_editable_property_base));
        aged.values[0] = 0.0f;
        const float share = port_xbox_strip_value((const c_editable_property_base *)&definition->profile_self_acceleration, &aged);
        for (long axis = 0; axis < 3; axis++)
        {
            const float value = ends[axis] + (ends[axis + 3] - ends[axis]) * share;
            look.acceleration[axis] = value == value && value > -1000.0f && value < 1000.0f ? value : 0.0f;
        }
    }
    for (long sample = 0; sample < XR_GAME_PARTICLE_SAMPLES; sample++)
    {
        aged.values[0] = (float)sample / (float)(XR_GAME_PARTICLE_SAMPLES - 1);
        float color[3];
        port_xbox_strip_color(&definition->profile_color, &aged, color);
        const float intensity = dims ? port_xbox_strip_value(&definition->profile_intensity, &aged) : 1.0f;
        for (long channel = 0; channel < 3; channel++)
            color[channel] *= intensity;
        port_xbox_strip_display(color);
        for (long channel = 0; channel < 3; channel++)
            look.color[channel][sample] = color[channel];
        look.size[sample] = port_xbox_strip_value(&definition->profile_size, &aged);
        look.alpha[sample] = port_xbox_strip_value(&definition->profile_alpha, &aged) *
            (fades ? port_xbox_strip_value(&definition->profile_secondary_alpha, &aged) : 1.0f);
        look.row[sample] = look.palette_header ? port_xbox_strip_value(&definition->profile_palette, &aged) : 0.0f;
        look.black[sample] = black_point ? port_xbox_strip_value(&definition->profile_black_point, &aged) : 0.0f;
    }
    xr_game_trail_point(&point, &look);
}

// what a place along a beam or a light volume looks like: the tags' functions there
static void port_xbox_strip_place(struct xr_game_strip *strip, long place, const c_light_volume_states *states, const c_editable_property_base *thickness,
    const c_editable_property_base *color, const c_editable_property_base *alpha, const c_editable_property_base *intensity)
{
    const float strength = port_xbox_strip_value(intensity, states);
    strip->width[place] = port_xbox_strip_value(thickness, states);
    port_xbox_strip_color(color, states, strip->color[place]);
    for (long channel = 0; channel < 3; channel++)
        strip->color[place][channel] *= strength;
    port_xbox_strip_display(strip->color[place]);
    strip->color[place][3] = port_xbox_strip_value(alpha, states);
    strip->row[place] = strip->black[place] = 0.0f;
}

// whether a system shows to this user (1: only to who carries it; 2: only to the others)
static __forceinline bool port_xbox_strip_shows(long type, long flags, long user)
{
    const bool own = user >= 0 && (flags & (1 << user)) != 0;
    return !(type == 1 && !own) && !(type == 2 && own);
}

extern "C" void port_xbox_effect_strips(long user)
{
    if (!xr_game_strips_open())
        return;
    // (only one who sees through their own eyes is told from the others: effects_render)
    if (user != -1 && ((s_controllers *)g_director_globals)->slots[user].perspective != 0)
        user = -1;
    game_time_globals_definition *clock = tls_game_time_globals();
    const float seconds = clock ? (float)(clock->time % clock->ticks_per_second) * clock->tick_length : 0.0f;
    static struct xr_game_strip strip;   // (large; the views are drawn on one thread)
    static xr_game_strip_look look;
    c_light_volume_states states(0.0f);
    float *values = (float *)&states + 3;   // (the numbers the tags' functions read, after three pointers)
    // the beams
    if (g_light_volume_system_data)
    {
        c_data_iterator<c_light_volume_system> iterator;
        iterator.begin((s_data_array *)g_light_volume_system_data);
        while (iterator.next())
        {
            const c_light_volume_system *system = iterator.get_datum();
            if (!((system->m_flags >> 2) & 1) || system->m_definition_index == -1 ||
                !port_xbox_strip_shows(system->first_person_type, system->first_person_flags, user))
                continue;
            for (long location_index = system->m_first_location_index; location_index != -1;)
            {
                const c_light_volume_location *location = c_light_volume_location::get(location_index);
                location_index = location->m_sibling_index;
                for (long volume_index = location->m_light_volume_index; volume_index != -1;)
                {
                    const c_light_volume *volume = c_light_volume::get(volume_index);
                    volume_index = volume->m_next_light_volume_index;
                    const s_light_volume_definition *definition = volume->get_definition();
                    const float length = volume->m_offset;
                    if (!(length > 0.001f) || !(length < 1.0e5f))
                        continue;
                    memset(&strip, 0, sizeof(strip));
                    strip.look = (unsigned long)(size_t)definition ^ 0x4245414DUL;
                    strip.camera = location->first_person_flags & 1;
                    strip.origin[0] = location->m_position.x;
                    strip.origin[1] = location->m_position.y;
                    strip.origin[2] = location->m_position.z;
                    strip.way[0] = location->m_forward.i;
                    strip.way[1] = location->m_forward.j;
                    strip.way[2] = location->m_forward.k;
                    strip.offset = volume->m_density == volume->m_density && volume->m_density > -1.0e5f && volume->m_density < 1.0e5f ?
                        volume->m_density : 0.0f;
                    strip.length = length;
                    strip.start = (definition->appearance_flags & 0x10) ? volume->m_random_values[0] : 0.0f;
                    strip.profile_length = strip.profiles = strip.brightness_ratio = 1.0f;
                    strip.count = XR_GAME_STRIP_PLACES;
                    values[0] = 0.0f;
                    values[1] = values[2] = seconds;
                    values[3] = system->m_age;
                    values[4] = 0.0f;
                    values[5] = volume->m_random_values[0];
                    values[6] = volume->m_random_values[1];
                    values[7] = length;
                    values[8] = (float)system->m_lod;
                    values[9] = system->m_effect_scale_a;
                    values[10] = system->m_effect_scale_b;
                    values[11] = 0.0f;
                    const bool wanted = xr_game_strip_wants_look(strip.look) != 0;
                    bool black_point = definition->m_shader.get_selected_option(2) > 0;
                    const bool palette = definition->m_shader.get_selected_option(0) > 0;
                    if (wanted)
                    {
                        memset(&look, 0, sizeof(look));
                        look.tag = system->m_definition_index;
                        look.kind = 1;
                        port_xbox_strip_material(&look, &definition->m_shader, false, &black_point);
                        look.tiling[0] = definition->uv_tiling_rate.i;
                        look.tiling[1] = definition->type == 2 ? definition->uv_tiling_rate.j * 0.5f : definition->uv_tiling_rate.j;
                        look.scroll[0] = definition->uv_scroll_rate.i;
                        look.scroll[1] = definition->uv_scroll_rate.j;
                        if (definition->appearance_flags & 2)
                        {
                            look.fade_range = definition->profile_scale;
                            look.fade_cutoff = definition->profile_bias;
                        }
                    }
                    const float whole = volume->m_length > length ? volume->m_length : length;
                    for (long place = 0; place < strip.count; place++)
                    {
                        values[0] = (float)place / (float)(strip.count - 1) * (length / whole);
                        port_xbox_strip_place(&strip, place, &states, &definition->m_profile_thickness, &definition->m_profile_color,
                            &definition->m_profile_alpha, &definition->m_profile_intensity);
                        if (palette)
                            strip.row[place] = port_xbox_strip_value(&definition->m_profile_palette, &states);
                        if (black_point)
                            strip.black[place] = port_xbox_strip_value(&definition->m_profile_black_point, &states);
                    }
                    xr_game_strip(&strip, wanted ? &look : 0);
                }
            }
        }
    }
    // the light volumes
    if (g_particle_instance_owner_data)
    {
        c_data_iterator<c_light_volume_system> iterator;
        iterator.begin((s_data_array *)g_particle_instance_owner_data);
        while (iterator.next())
        {
            const c_light_volume_system *system = iterator.get_datum();
            if (!((system->m_flags >> 2) & 1) || system->m_definition_index == -1 ||
                !port_xbox_strip_shows(system->first_person_type, system->first_person_flags, user))
                continue;
            const s_contrails_property_block *block = (const s_contrails_property_block *)((void *)tag_get(0, system->m_definition_index));
            for (long location_index = system->m_first_location_index; location_index != -1;)
            {
                const s_effect_contrail_location *location =
                    datum_get<s_effect_contrail_location>(g_particle_instance_location_data, location_index);
                location_index = location->next_index;
                for (long instance_index = location->first_instance_index; instance_index != -1;)
                {
                    const s_particle_instance *instance = datum_get<s_particle_instance>((s_data_array *)g_particle_instance_data, instance_index);
                    instance_index = instance->next;
                    const s_contrails_property_row *definition = &block->rows[instance->definition_index];
                    const float length = instance->length, profiles = instance->density * instance->length;
                    if (!(length > 0.0001f) || !(length < 1.0e5f) || !(profiles >= 1.0f) || !(profiles < 1.0e5f))
                        continue;
                    memset(&strip, 0, sizeof(strip));
                    strip.look = (unsigned long)(size_t)definition ^ 0x4C54564CUL;
                    strip.camera = location->pad10 & 1;
                    strip.origin[0] = location->position.x;
                    strip.origin[1] = location->position.y;
                    strip.origin[2] = location->position.z;
                    if (!strip.camera && !xr_game_particle_in_view(strip.origin, length + instance->profile_length + 1.0f))
                        continue;
                    strip.way[0] = location->direction.i;
                    strip.way[1] = location->direction.j;
                    strip.way[2] = location->direction.k;
                    strip.offset = instance->offset;
                    strip.length = length;
                    strip.profiles = profiles;
                    strip.profile_length = instance->profile_length;
                    strip.brightness_ratio = definition->brightness_ratio;
                    strip.count = 5;
                    values[0] = 0.0f;
                    values[1] = seconds;
                    values[2] = system->m_age;
                    values[3] = 0.0f;
                    values[4] = instance->random_values[0];
                    values[5] = instance->random_values[1];
                    values[6] = (float)system->m_lod;
                    values[7] = system->m_effect_scale_a;
                    values[8] = system->m_effect_scale_b;
                    values[9] = values[10] = values[11] = 0.0f;
                    const bool wanted = xr_game_strip_wants_look(strip.look) != 0;
                    if (wanted)
                    {
                        bool black_point;
                        memset(&look, 0, sizeof(look));
                        look.tag = system->m_definition_index;
                        look.kind = 2;
                        port_xbox_strip_material(&look, &definition->shader, true, &black_point);
                    }
                    for (long place = 0; place < strip.count; place++)
                    {
                        values[0] = (float)place / (float)(strip.count - 1);
                        port_xbox_strip_place(&strip, place, &states, &definition->profile_thickness, &definition->profile_color,
                            &definition->profile_alpha, &definition->profile_intensity);
                    }
                    xr_game_strip(&strip, wanted ? &look : 0);
                }
            }
        }
    }
}

// @address 0x2b5830 ?create_profile@c_contrail@@AAAXKPAVc_contrail_states@@_NPBTreal_point3d@@M@Z
void c_contrail::create_profile(unsigned long queue_context, c_contrail_states *states, bool temporary, const real_point3d *direction, float profile_distance)
{
    long profile_index = first_profile;
    if (profile_index == -1 || !c_contrail_profile::get(profile_index)->get_temporary())
        profile_index = c_contrail_profile::create(this);
    if (profile_index != -1) {
        c_contrail_profile *profile = c_contrail_profile::get(profile_index);
        if (profile_index != first_profile) {
            profile->sibling = first_profile;
            first_profile = profile_index;
        }
        initialize_profile(profile, states, direction, profile_distance);
        profile->set_temporary(temporary);
        if (!temporary) {
            flags |= 2;
            position = profile->position;
            distance = profile->cumulative_length;
        }
        port_xbox_trail_profile(this, profile, states, temporary);
        c_contrail_gpu *gpu = contrails_gpu_get(gpu_index);
        gpu->queue_profile(queue_context, (c_contrail_profile const *)profile, temporary);
        c_contrail_profile::destroy(profile_index);
        first_profile = -1;
    }
}

// @address 0x2b5d00 ?render_callback@c_contrail@@CAXPBXJ@Z
void c_contrail::render_callback(const void *data, long user_data)
{
    ((const c_contrail *)data)->render();
}

static __forceinline const c_contrail_location *contrails_profile_location_get(long index)
{
    return datum_get<c_contrail_location>(g_contrail_location_data, index);
}
// @address 0x2b5d08 ?render@c_contrail@@QBAXXZ
void c_contrail::render() const
{
    c_contrail_states states;
    const c_contrail_location *location = contrails_profile_location_get(location_index);
    const char *system_data = g_contrail_system_data->data;
    states.set_contrail_system((const c_contrail_system *)(system_data + (unsigned short)location->system_index * sizeof(c_contrail_system)));
    if (c_contrail_location::get(location_index) != states.location) {
        states.location = c_contrail_location::get(location_index);
        states.flags &= ~0x800u;
        states.update_states(0x800);
    }
    if (this != states.contrail) {
        states.contrail = this;
        states.flags &= ~0x600u;
        states.update_states(0x600);
    }
    c_contrail_gpu::get(gpu_index)->render(&states);
}

// @address 0x2b5e68 ?create@c_contrail_profile@@SAJPBVc_contrail@@@Z
long c_contrail_profile::create(const c_contrail *contrail)
{
    long index = datum_new((s_data_array *)g_contrail_profile_data);
    if (index != -1) {
        c_contrail_profile *profile = get(index);
        profile->sibling = -1;
        profile->flags = 0;
        profile->age = 0.0f;
        for (long random_index = 0; random_index < 4; ++random_index) {
            profile->random[random_index] = (unsigned short)(long)(contrail->real_internal_random_range(0.0f, 1.0f) * 65535.0f);
        }
        g_contrail_profile_creation_enabled = true;
    } else {
        g_contrail_profile_creation_enabled = false;
    }
    return index;
}


// @address 0x2b6018 ?evaluate@?$c_editable_property@Vc_contrail_states@@@@QBAMPBVc_contrail_states@@@Z
float c_editable_property<c_contrail_states>::evaluate(const c_contrail_states *states) const
{
    if (m_flags & 0x20)
        return m_constant;
    float value = m_function.evaluate_scalar(states->values[m_input], states->values[m_range]);
    int modifier_input = m_modifier_input;
    if (modifier_input != -1)
    {
        switch (m_modifier)
        {
        case 1: value = states->values[modifier_input] + value; break;
        case 2: value = states->values[modifier_input] * value; break;
        }
    }
    return value;
}

// @address 0x2b60d0 ?allocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_system_allocator@@YAXPAX@Z@@UAAPAXIPBD@Z
template<> void *t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_system_allocator>::allocate(unsigned int size, const char *name)
{
    long member_index = g_restricted_regions[2].add_member(name, "", size, 0, __tls_set_g_object_list_header_data_allocator, 0, 0);
    data_set_new_base_address(&g_contrail_system_data, (s_data_array *)restricted_region_get_member_address(2, member_index));
    m_member_index = member_index;
    m_thread_id = get_current_thread_index();
    return restricted_region_get_member_address(2, m_member_index);
}

// @address 0x2b6170 ?deallocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_system_allocator@@YAXPAX@Z@@UAAXPAX@Z
template<> void t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_system_allocator>::deallocate(void *address)
{
    g_contrail_system_data = 0;
    restricted_region_free_member(2, m_member_index);
}

// @address 0x2b6190 ?allocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_location_allocator@@YAXPAX@Z@@UAAPAXIPBD@Z
template<> void *t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_location_allocator>::allocate(unsigned int size, const char *name)
{
    long member_index = g_restricted_regions[2].add_member(name, "", size, 0, __tls_set_g_decal_array_allocator, 0, 0);
    data_set_new_base_address(&g_contrail_location_data, (s_data_array *)restricted_region_get_member_address(2, member_index));
    m_member_index = member_index;
    m_thread_id = get_current_thread_index();
    return restricted_region_get_member_address(2, m_member_index);
}

// @address 0x2b6230 ?deallocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_location_allocator@@YAXPAX@Z@@UAAXPAX@Z
template<> void t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_location_allocator>::deallocate(void *address)
{
    g_contrail_location_data = 0;
    restricted_region_free_member(2, m_member_index);
}

// @address 0x2b6250 ?allocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_allocator@@YAXPAX@Z@@UAAPAXIPBD@Z
template<> void *t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_allocator>::allocate(unsigned int size, const char *name)
{
    long member_index = g_restricted_regions[2].add_member(name, "", size, 0, contrail_set_base_address, 0, 0);
    data_set_new_base_address(&g_contrail_data_array, (s_data_array *)restricted_region_get_member_address(2, member_index));
    m_member_index = member_index;
    m_thread_id = get_current_thread_index();
    return restricted_region_get_member_address(2, m_member_index);
}

// @address 0x2b62f0 ?deallocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_allocator@@YAXPAX@Z@@UAAXPAX@Z
template<> void t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_allocator>::deallocate(void *address)
{
    g_contrail_data_array = 0;
    restricted_region_free_member(2, m_member_index);
}

// @address 0x2b6310 ?allocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_profile_allocator@@YAXPAX@Z@@UAAPAXIPBD@Z
template<> void *t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_profile_allocator>::allocate(unsigned int size, const char *name)
{
    long member_index = g_restricted_regions[2].add_member(name, "", size, 0, __tls_set_g_hs_thread_non_deterministic_data_allocator, 0, 0);
    data_set_new_base_address(&g_contrail_profile_data, (s_data_array *)restricted_region_get_member_address(2, member_index));
    m_member_index = member_index;
    m_thread_id = get_current_thread_index();
    return restricted_region_get_member_address(2, m_member_index);
}

// @address 0x2b63b0 ?deallocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_contrail_profile_allocator@@YAXPAX@Z@@UAAXPAX@Z
template<> void t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_profile_allocator>::deallocate(void *address)
{
    g_contrail_profile_data = 0;
    restricted_region_free_member(2, m_member_index);
}

void __tls_set_g_contrail_profile_allocator(void *object)
{
    data_set_new_base_address(&g_light_volume_location_data, (s_data_array *)object);
}

// @address 0x45f268 ?particle_emitter_gpu_try_and_get@@YAPAXH@Z
void *particle_emitter_gpu_try_and_get(int handle)
{
    s_data_array *data = (s_data_array *)g_particle_emitter_gpu_data;
    void *result = 0;
    if (handle != -1) {
        int absolute_index = handle & 0xffff;
        if (absolute_index < data->first_unallocated) {
            short *datum = (short *)(data->data + data->size * absolute_index);
            int identifier = *datum;
            if (identifier != 0 && identifier == (handle >> 16))
                result = datum;
        }
    }
    return result;
}

void __tls_set_g_contrail_allocator(void *object)
{
    data_set_new_base_address((s_data_array **)&g_particle_emitter_gpu_data, (s_data_array *)object);
}

void __tls_set_g_contrail_system_allocator(void *object)
{
    data_set_new_base_address(&tracking_data, (s_data_array *)object);
}

// @address 0x2b4c38 ?frame_advance@c_contrail_system@@QAAXM@Z
void c_contrail_system::frame_advance(float delta_time)
{
    bool should_frame_advance = false;
    for (long location_index = first_location; location_index != -1;) {
        c_contrail_location *location = c_contrail_location::get(location_index);
        location->frame_advance(delta_time);
        should_frame_advance = should_frame_advance || (location->flags & 1) != 0;
        location_index = location->sibling;
    }
    set_flag(4, should_frame_advance);
    set_flag(8, should_frame_advance);
    set_flag(16, true);
}


// @address 0x45fd80 ?allocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_particle_emitter_gpu_allocator@@YAXPAX@Z@@UAAPAXIPBD@Z
template<> void *t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_particle_emitter_gpu_allocator>::allocate(unsigned int size, const char *name)
{
    long member_index = restricted_memory_register_member(&g_restricted_regions[2], name, "", size, 0,
        __tls_set_g_contrail_allocator, 0, 0);
    data_set_new_base_address((s_data_array **)&g_particle_emitter_gpu_data,
        (s_data_array *)restricted_region_get_member_address(2, member_index));
    m_member_index = member_index;
    m_thread_id = get_current_thread_index();
    return restricted_region_get_member_address(2, member_index);
}
// @address 0x45fe20 ?deallocate@?$t_restricted_allocation_manager@$01$0A@$0A@$1?__tls_set_g_particle_emitter_gpu_allocator@@YAXPAX@Z@@UAAXPAX@Z
template<> void t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_particle_emitter_gpu_allocator>::deallocate(void *address)
{
    g_particle_emitter_gpu_data = 0;
    restricted_region_free_member(2, m_member_index);
}
// @address 0x7be978 g_contrail_gpu_vertex_buffer
// @address 0x7be960 g_contrail_gpu_row_allocator
// @address 0x7be96c g_contrail_gpu_emitter_allocator

// @address 0x461210 contrail_gpu_initialize
extern "C" void contrail_gpu_initialize(void)
{
    g_contrail_gpu_data = (s_data_array *)data_new((char *)"c_contrail_gpu", 160, 16, 0, (c_allocation_base *)&g_contrail_gpu_allocator);
    g_contrail_gpu_data = (s_data_array *)data_new((char *)"c_contrail_gpu::s_row", 160, 20, 0, (c_allocation_base *)&g_contrail_gpu_row_allocator);
    int size = rasterizer_vertex_get_stride_from_declaration(
        &g_rasterizer_vertex_buffer_declarations[g_contrail_gpu_vertex_buffer.format]);
    int count = g_contrail_gpu_vertex_buffer.element_count;
    size *= g_contrail_gpu_vertex_buffer.element_size;
    size *= count;
    g_contrail_gpu_buffer_address = g_contrail_gpu_emitter_allocator.reserve_memory("c_particle_emitter_gpu",
        "x_gamestate_storage", (size + 127) & 0xffffff80, 7);
    contrail_gpu_refresh_vertex_buffers(&c_contrail_gpu::x_queued_buffer_system);
    return;
}
// @address 0x14bb18 contrail_update_system_instances
// @address 0x8c4428 k_contrail_default_dirty_mask
extern "C" {
unsigned long k_contrail_default_dirty_mask;
}

extern "C" void contrail_update_system_instances(s_effect_contrail_profile *profile, float delta_time)
{
    s_object_14 states;
    states.pad30 = visibility_projections_and_volumes_zero;
    states.definition = 0;
    states.location = 0;
    states.source = 0;
    states.valid = 512;
    states.dirty = k_contrail_default_dirty_mask;
    contrail_states_set_definition((char *)&states, (char *)profile);
    long location_index = profile->location_index;
    if (location_index != -1) {
        do {
            s_effect_contrail_location *location = datum_get<s_effect_contrail_location>(g_particle_instance_location_data, location_index);
            if (location != states.location) {
                states.location = location;
                contrail_states_update_values((char *)&states, 0);
            }
            location_index = location->first_instance_index;
            if (location_index != -1) {
                do {
                    s_particle_instance *instance = datum_get<s_particle_instance>((s_data_array *)g_particle_instance_data, location_index);
                    contrail_evaluate_instance_properties(instance, delta_time, &states);
                    location_index = instance->next;
                } while (location_index != -1);
            }
            location_index = location->next_index;
        } while (location_index != -1);
    }
    profile->flags = (unsigned short)(profile->flags | 8);
    return;
}


static __forceinline void contrails_profile_delete(long index)
{
    s_effect_contrail_profile *profile = datum_get<s_effect_contrail_profile>(g_particle_instance_owner_data, index);
    long location_index = profile->location_index;
    profile->location_index = -1;
    if (location_index != -1)
        particle_delete_location_chain(location_index);
    ::datum_delete(g_particle_instance_owner_data, index);
}
// @address 0x14b6e8 contrail_owners_frame_advance_all
extern "C" void contrail_owners_frame_advance_all(float delta_time)
{
    c_data_iterator<s_effect_contrail_profile> iterator;
    if (!(delta_time <= visibility_projections_and_volumes_zero)) {
        iterator.begin(g_particle_instance_owner_data);
        while (iterator.next())
            effect_update_contrail_profile(iterator.get_datum(), delta_time);
    }
    iterator.begin(g_particle_instance_owner_data);
    while (iterator.next()) {
        if (!(iterator.get_datum()->flags & 1)) {
            if (iterator.get_index() != -1)
                contrails_profile_delete(iterator.get_index());
        } else {
            unsigned char active = (iterator.get_datum()->flags >> 1) & 1;
            if (active)
                contrail_update_system_instances(iterator.get_datum(), delta_time);
        }
    }
}

static __forceinline const c_contrail_definition *contrails_profile_definition_get(const c_contrail *contrail)
{
    const c_contrail_location *location = contrails_profile_location_get(contrail->location_index);
    const char *system_data = g_contrail_system_data->data;
    const c_contrail_system *system = (const c_contrail_system *)(system_data + (unsigned short)location->system_index * sizeof(c_contrail_system));
    const s_contrail_system_definition *definition =
        (const s_contrail_system_definition *)((void *)tag_get(0, system->definition_index));
    return &definition->contrails[contrail->definition_index];
}
// @rdata 0x8202490c
static const float k_contrail_profile_epsilon = 0.0001f;

// @address 0x2b5990 contrail_create_profiles
extern "C" void contrail_create_profiles(c_contrail *contrail, unsigned long queue_context, c_contrail_states *states, bool temporary,
    const real_point3d *direction, float delta_distance)
{
    float end = contrail->distance + delta_distance;
    float current = contrail->distance;
    const c_contrail_definition *definition = contrails_profile_definition_get(contrail);
    if ((bool)((contrail->flags >> 1) & 1) && (bool)((definition->flags >> 5) & 1)) {
        float first = definition->first_profile_distance;
        if (first > current + k_contrail_profile_epsilon && first < end - k_contrail_profile_epsilon) {
            contrail->create_profile(queue_context, states, false, direction, first - current);
            current = first;
        }
        float second = definition->first_profile_distance + definition->profile_distance;
        if (second > current + k_contrail_profile_epsilon && second < end - k_contrail_profile_epsilon) {
            contrail->create_profile(queue_context, states, false, direction, second - current);
            current = second;
        }
    }
    contrail->create_profile(queue_context, states, temporary, direction, end - current);
}

// match: the canonical noalias declaration changes the accepted pulse schedule.

// @rdata 0x820221fc
static const float k_contrails_pulse_one = 1.0f;
// @address 0x2b5b08 ?pulse@c_contrail@@QAAXM_NPAVc_contrail_states@@@Z
void c_contrail::pulse(float delta_time, bool force, c_contrail_states *states)
{
    const c_contrail_location *location = contrails_profile_location_get(location_index);
    const char *system_data = g_contrail_system_data->data;
    long parent_system_index = location->system_index;
    long local_definition_index = definition_index;
    // direction is normalized as a vector, then passed on as the profile start point
    union {
        real_vector3d vector;
        real_point3d point;
    } direction;
    direction.vector.i = location->matrix.position.x-position.x;
    float location_z = location->matrix.position.z;
    float location_y = location->matrix.position.y;
    direction.vector.j = location_y-position.y;
    direction.vector.k = location_z-position.z;
    const c_contrail_system *system = (const c_contrail_system *)(system_data + (unsigned short)parent_system_index * sizeof(c_contrail_system));
    const s_contrail_system_definition *system_definition =
        (const s_contrail_system_definition *)((void *)tag_get(0, system->definition_index));
    const c_contrail_definition *definition = &system_definition->contrails[local_definition_index];
    float length = normalize3d(&direction.vector);
    if ((bool)((flags >> 1) & 1) && length <= k_contrail_profile_epsilon)
        return;
    float remaining_distance = length;
    unsigned long type = c_contrail_system::get(contrails_profile_location_get(location_index)->system_index)->type;
    if (this != states->contrail) {
        states->contrail = this;
        states->flags &= ~0x600u;
        states->update_states(0x600);
    }
    emission_rate = definition->emission_rate.evaluate(states);
    age += emission_rate * delta_time;
    float one = 1.0f;
    if (!(age < one)) {
        float profile_distance = remaining_distance / age;
        do {
            contrail_create_profiles(this, type, states, false, &direction.point, profile_distance);
            age -= one;
            remaining_distance -= profile_distance;
        } while (age >= one);
    }
    if ((bool)((flags >> 1) & 1) && remaining_distance <= k_contrail_profile_epsilon)
        return;
    contrail_create_profiles(this, type, states, !force, &direction.point, remaining_distance);
}

__forceinline void c_contrail::submit() const
{
    const c_contrail_system *system = c_contrail_system::get(c_contrail_location::get(location_index)->system_index);
    const s_contrail_system_definition *definition =
        (const s_contrail_system_definition *)((void *)tag_get(0, system->definition_index));
    const c_contrail_definition *contrail_definition = &definition->contrails[definition_index];
    render_objects_add_transparent_element(&c_contrail_location::get(location_index)->matrix.position, 0, 0.0f,
        (e_transparent_sort_layer)contrail_definition->sort_layer, render_callback, this, -1, 0.0f);
}

static __forceinline const c_contrail *contrails_contrail_get(long index)
{
    return datum_get<c_contrail>(g_contrail_data_array, index);
}

// @address 0x2b5200 ?submit@c_contrail_location@@QAAXXZ
void c_contrail_location::submit()
{
    long index = contrail_index;
    while (index != -1)
    {
        const c_contrail *contrail = contrails_contrail_get(index);
        contrail->submit();
        index = contrail->get_next_sibling_index();
    }
}

// @address 0x744474 k_contrail_profile_default_tint
extern "C" {
const real_argb_color k_contrail_profile_default_tint = { 0.0f, 1.0f, 1.0f, 1.0f };
}
// @address 0x2b5630 ?initialize_profile@c_contrail@@AAAXPAVc_contrail_profile@@PAVc_contrail_states@@PBTreal_point3d@@M@Z
void c_contrail::initialize_profile(c_contrail_profile *profile, c_contrail_states *states, const real_point3d *direction, float distance)
{
    unsigned long state_flags = states->flags;

    const c_contrail_location *location = datum_get<c_contrail_location>(g_contrail_location_data, location_index);
    const c_contrail_system *system = datum_get<c_contrail_system>(g_contrail_system_data, location->system_index);
    const s_contrail_system_definition *system_definition =
        (const s_contrail_system_definition *)((void *)tag_get(0, system->definition_index));
    const c_contrail_definition *definition = &system_definition->contrails[definition_index];

    states->profile = profile;
    states->flags = state_flags & 0xfffffffeu & 0xffffffc3u;
    states->update_states(0x3d);

    float lifespan = definition->lifespan.evaluate(states);
    profile_lifespan = lifespan;
    profile->lifespan = lifespan;

    real_point3d offset;
    offset.x = direction->x * distance + position.x;
    offset.y = direction->y * distance + position.y;
    offset.z = direction->z * distance + position.z;
    profile->position = offset;

    if ((bool)((flags >> 1) & 1))
        profile->cumulative_length = this->distance + distance;

    real_argb_color sampled_tint;
    const real_argb_color *tint;
    if ((bool)((definition->flags >> 0) & 1)) {
        long lightprobe_index = system->lightprobe_slot_index;
        sampled_tint = effect_get_lightmap_tint(lightprobe_index);
        tint = &sampled_tint;
    } else {
        tint = &k_contrail_profile_default_tint;
    }
    profile->color = *tint;

    if ((bool)((definition->flags >> 2) & 1))
        profile->scale = system->pulse_time;
    else
        profile->scale = 1.0f;

    profile->velocity = *global_zero_vector3d;
}

t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_system_allocator> g_contrail_system_allocator;
t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_location_allocator> g_contrail_location_allocator;
t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0), &__tls_set_g_contrail_allocator> g_contrail_allocator;
t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_contrail_profile_allocator> g_contrail_profile_allocator;
t_restricted_allocation_manager<2, static_cast<void (*)(void *)>(0), static_cast<void (*)(void *)>(0),
    &__tls_set_g_particle_emitter_gpu_allocator> g_particle_emitter_gpu_allocator;


// @address 0x119a438 g_contrail_system_creation_enabled
bool g_contrail_system_creation_enabled[3];

// @address 0x119a43c g_contrail_location_creation_enabled
bool g_contrail_location_creation_enabled[3];

// @address 0x119a440 g_contrail_creation_enabled
bool g_contrail_creation_enabled[3];

// @address 0x119a443 g_contrail_profile_creation_enabled
bool g_contrail_profile_creation_enabled;

// @address 0x11df788 g_contrail_system_data
__declspec(thread) s_data_array *g_contrail_system_data;
// @address 0x11df7f0 g_contrail_location_data
__declspec(thread) s_data_array *g_contrail_location_data;
// @address 0x11df810 g_contrail_data_array
__declspec(thread) s_data_array *g_contrail_data_array;

// @address 0x11df7d0 g_particle_emitter_gpu_data
__declspec(thread) s_data_array *g_particle_emitter_gpu_data;

// @address 0x11df854 g_contrail_profile_data
__declspec(thread) s_data_array *g_contrail_profile_data;
