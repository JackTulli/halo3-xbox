// 64 MB program (c64_no_forge_film.py): no Forge
// blamlibxbox/game_engine_sandbox.obj: from the records 0xa15c0 0x1d0ec8 0x1d18f0 0x1d25e0 0x1d41d0 0x26d048 0x26d0d8 0x26d188 0x26d250 0x26d2f8 0x26d358 0x26d3f8 0x26d5e0 0x26d710 0x26d7e8 0x26d880 0x26da98 0x26dba8 0x26dca0 0x26de28 0x26de88 0x26e160 0x26e270 0x26e350 0x26e638 0x26e9e0 0x26ec98 0x26eeb8 0x26f008 0x26f448 0x26f530 0x26f958 0x26f968 0x26fb80 0x26fc58 0x26fc70 0x26fd60 0x26fe18 0x26fe50 0x2700c8 0x270680 0x270f60 0x271120 0x271458 0x2714e8 0x2716b8 0x271890 0x271910 0x271c30 0x271de8 0x271e30 0x271ed8 0x2721b8 0x272230 0x2722b0 0x2723a0 0x272528 0x272608 0x272768 0x2728d0 0x272c50 0x272cc0 0x2731d8 0x273298 0x428ad0 0x4313c8
// @address 0x1142940 g_window_manager
// @flags /TP /O2 /Oc
#include "math/real_math_constants.h"
#include "physics/collision_test_vector.h"
#include "memory/tls_globals.h"
#include "simulation/simulation_queue_event_types.h"
#include "math/matrix_math.h"
#include <new>
#include "memory/data_types.h"
#include "math/real_math_types.h"
#include "math/real_math.h"
#include "math/matrix_math_types.h"
#include "cseries/cseries.h"
#include "cseries/cseries_wrapped.h"
#include "game/player_types.h"
#include "shell/shell.h"
#include "objects/object_iterator.h"
#include "objects/object_types.h"
#include "objects/object_placement.h"
#include "units/unit_types.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/players.h"
#include "objects/objects.h"
#include "simulation/game_interface/simulation_game_action.h"
#include "units/units.h"
#include "game/game_engine_sandbox.h"
#include "game/game_engine_util.h"
#include "game/game_engine_current_entry.h"
#include "networking/logic/network_life_cycle.h"
#include "objects/damage_owner.h"
#include "physics/havok.h"
#include "simulation/simulation_encoding.h"
#include "simulation/simulation_entity_types.h"
#include "units/bipeds.h"
#include "ai/behavior.h"
#include "game/game_engine_candy_monitor.h"
#include "interface/user_interface_controller.h"
#include "motor/action_system.h"
#include "objects/damage.h"
#include "objects/object_early_movers.h"
#include "physics/breakable_surfaces.h"
#include "physics/character_physics_globals.h"
#include "scenario/scenario_map_variant.h"
#include "scenario/scenario_soft_ceilings.h"
#include "tag_files/tag_types.h"
#include "objects/object_reference_types.h"
#include "interface/c_gui_screen_widget.h"
#include "scenario/scenario_trigger_volumes.h"
#include "game/game_engine_teleporters.h"
#include "game/game_engine_vip.h"
#include "objects/object_datum.h"
#include "game/game_engine_default.h"
#include "interface/c_window_manager.h"
#include "game/game_engine_event_data.h"
#include "cache/cache_files.h"
#include "camera/observer.h"
#include "input/input_abstraction.h"
#include "interface/user_interface_window_manager.h"
#include "physics/havok_component.h"
#include "physics/havok_component_class.h"
#include "game/player_mapping_types.h"
#include "input/input_abstraction_types.h"
#include "game/map_variant.h"
#include "objects/object_definitions.h"
#include "models/model_types.h"
#include "game/game_globals.h"
#include "game/game_engine_settings_definitions.h"
#include "game/multiplayer_runtime_globals.h"
#include "game/game_engine_sandbox_variant.h"
#include "game/game_globals_storage.h"
#include "game/game_engine_interface_state_types.h"
#include "game/game_engine_sandbox_globals.h"
#include "game/game_time_types.h"
#include "physics/physics_constants_tls.h"
#include "math/real_math_globals.h"
#include "cseries/global_real_argb_colors.h"
#include "camera/saved_film_director_storage.h"
#include "physics/havok_group_types.h"
#include <ppcintrinsics.h>
#include "game/game_engine_scoring_globals.h"
#include "game/game_engine_list.h"
#include "game/game_engine_sandbox_engine.h"
#include "game/game_engine_sandbox_dependencies.h"
#include "game/game_engine_kill_handler.h"
#include "objects/multiplayer_object_types.h"
#include "game/game_engine_sandbox_state_types.h"
#include "physics/havok_utilities.h"
#include "game/game_engine_end_condition.h"
#include "cseries/read_write_barrier.h"
#include "game/player_in_game_iterator.h"
#include "game/map_variant_object_properties_types.h"
#include "game/multiplayer_constants.h"
#include "scenario/scenario.h"
#include "game/player_machine.h"
#include "simulation/game_interface/simulation_game_engine_player_types.h"
#include "camera/camera_types.h"
#include "camera/director_notification_types.h"
#include "math/matrix_math_noalias.h"
#include "physics/collision_types.h"
#include "tag_files/tag_index.h"
#include "effects/effect_creation.h"
#include "memory/datum_index.h"
#include "memory/datum_index_inlines.h"
#include "objects/object_header.h"
#include "game/player_access.h"
#include "physics/havok_component_datum_access.h"

struct s_sandbox_player_event {
  union {
    struct {
      long event_type;
      short player_index;
      long variant_object_index;
      real_point3d player_position;
      real_vector3d player_forward;
      real_vector3d player_up;
      real_point3d position;
      real_vector3d forward;
      real_vector3d up;
      float time;
      long edited_object_id;
      unsigned char minimum_count;
      unsigned char maximum_count;
      bool flags;
      unsigned short game_engine_flags;
      unsigned char placement_flags;
      unsigned char team_designator;
      unsigned char spare_clips;
      unsigned char spawn_rate;
      char teleporter_channel;
      char boundary_shape;
      float boundary_width;
      float boundary_box_length;
      float boundary_positive_height;
      float boundary_negative_height;
    };
    unsigned __int64 words[15];
  };
};

union u_sandbox_datum_event_scratch {
  unsigned long datum_storage[sizeof(s_variant_object_datum) / sizeof(unsigned long)];
  s_sandbox_player_event event;
  unsigned __int64 force_size[16];
};


enum e_player_editor_request_type { _player_editor_request_type_0 = 0 };

struct s_variant_multiplayer_object_properties_definition;
class c_teleporter_area;
// @address 0xa15c0 ?game_engine_is_object_being_edited@@YA_NJPAJ@Z
// @address 0x1d0ec8 game_engine_sandbox_compute_budget_total
// @address 0x1d18f0 game_engine_sandbox_update_variant_object_properties
// @address 0x26d188 game_engine_sandbox_is_player_in_edit_mode
// @address 0x26d250 ?get_player_who_is_editing_object@@YAJJ@Z
// @address 0x26d710 game_engine_sandbox_is_object_tracked
// @address 0x26d7e8 game_engine_sandbox_is_active
// @address 0x26de28 game_engine_sandbox_toggle_player_mode
// @address 0x26e160 game_engine_sandbox_is_object_fixed
// @address 0x26f958 ?dispose_from_old_map@c_sandbox_engine@@UBAXXZ
// @address 0x26fc58 ?game_starting@c_sandbox_engine@@UBAXXZ
// @address 0x271890 ?apply_game_engine_traits_for_player@c_sandbox_engine@@UBAXJPAVc_player_traits@@@Z
// @address 0x271e30 ?player_killed_player@c_sandbox_engine@@UBAXJJJ_NV?$c_flags@W4e_game_engine_kill_flags@@J$0BI@@@J@Z
// @address 0x271de8 ?adjust_object_gravity@c_sandbox_engine@@UBAXJPATreal_vector3d@@@Z
// @address 0x2721b8 game_engine_sandbox_get_object_radius
// @address 0x272230 game_engine_sandbox_is_object_soft_ceiling_limited
// @address 0x272528 game_engine_sandbox_track_object
// @address 0x2723a0 ?sandbox_update_object_position@@YAX_NJPBTreal_point3d@@PBTreal_vector3d@@2@Z
// @address 0x271ed8 ?player_hump@c_sandbox_engine@@UBAXJ@Z
// @address 0x26eeb8 ?player_delete_object@c_sandbox_engine@@SAXJJ@Z
// @address 0x26dca0 game_engine_sandbox_set_variant_object_properties
// @address 0x26de88 game_engine_sandbox_spawn_object_for_player
// @address 0x8b0e8 user_interface_controller_get_rumble_enabled
// @address 0x8b370 player_get_user_from_controller
// @address 0x8dbd0 ?get_screen_by_name@c_window_manager@@QAAPAVc_gui_screen_widget@@W4e_window_index@@J@Z
// @address 0x26fc70 ?player_added@c_sandbox_engine@@UBAXJ@Z
// @address 0x26f448 ?handle_deleted_object@c_sandbox_engine@@UBAXJ@Z
// @address 0x1d20b8 ?get_variant_object_datum@c_map_variant@@QBA_NJPAUs_variant_object_datum@@@Z
// @address 0x1d2758 ?set_variant_object_datum@c_map_variant@@QAAXJPBUs_variant_object_datum@@_N@Z
// @address 0xe2b70 ?object_set_velocities@@YAXJPBTreal_vector3d@@0@Z
// @address 0x9a080 ?object_get_origin@@YAPATreal_point3d@@JPAT1@@Z
// @address 0x250040 ?game_engine_get_game_object_definition_index@@YAJJ@Z
// @address 0x807a0 ?game_is_cooperative@@YA_NXZ
// @address 0xa0a10 ?current_game_engine@@YAPBVc_game_engine@@XZ
// @address 0xac748 ?object_try_and_get_and_verify_type@@YAPAXJK@Z
// @address 0x266a50 ?set@c_player_traits@@QAAXPBV1@_N@Z
// @address 0x3a97c0 ?simulation_action_game_engine_globals_update@@YAXK@Z
// @address 0x208758 ?game_engine_end_round_with_winner@@YAXJ_NW4e_game_engine_end_condition@@@Z
// @address 0x3ac700 ?simulation_request_player_event@@YAXPBUs_player_editor_request_event_data@@@Z
// @address 0x3aee70 ?simulation_encoding_get_world_bounds@@YAXPATreal_rectangle3d@@@Z
// @address 0x9cb80 ?object_get_velocities@@YAXJPATreal_vector3d@@0@Z
// @address 0x9a6a8 ?unit_get_camera_position@@YAXJPATreal_point3d@@@Z




bool game_engine_is_object_being_edited(long object_index, long * result_index)
{
    return false;
}


static __forceinline unsigned char game_engine_sandbox_placement_is_active(unsigned short flags)
{
  return (flags >> 1) & 1;
}

static __forceinline long game_engine_sandbox_object_root(long object_index, s_object_header *headers)
{
  long root_index = -1;
  while (object_index != -1) {
    root_index = object_index;
    object_index = ((object_datum *)headers[datum_index_to_absolute_index(object_index)].datum)->parent_object_index;
  }
  return root_index;
}

// 0x1d18f0


// 0x26d188
bool game_engine_sandbox_is_player_in_edit_mode(unsigned long player_index)
{
    return false;
}





// 0x26de28
void game_engine_sandbox_toggle_player_mode(unsigned long player_index)
{
    // (64 MB program: no films)
}

// @address 0x8c426c g_sandbox_editor_variant
c_game_engine_sandbox_variant *g_sandbox_editor_variant;


int game_engine_sandbox_update_variant_object_properties(c_map_variant *variant, long object_index)
{
  int result = 0;
  s_object_header *headers = ((s_object_header *)object_header_data->data);
  object_datum *object = (object_datum *)headers[datum_index_to_absolute_index(object_index)].datum;
  long type = object->type;
  bool eligible = type == 6 || type == 10 || type == 1 || type == 2 || type == 3;
  if (eligible) {
    long start_index = variant->object_type_start[type];
    if (start_index != -1) {
      long placement_index = object->scenario_datum_index + start_index;
      s_variant_object_datum *placement = &variant->objects[placement_index];
      if (game_engine_sandbox_placement_is_active(placement->flags)) {
        if (game_engine_sandbox_object_root(object_index, headers) == object_index)
          ::object_set_position_direct(object_index, &placement->position,
              &placement->forward, &placement->up, 0, false);
        ((c_map_variant const *)variant)->apply_multiplayer_properties/*0x1d4480*/(placement_index, object_index);
        result = true;
      }
    }
  }
  return result;
}

// @address 0x744f7c g_sandbox_default_edit_distance
float g_sandbox_default_edit_distance = 5.0f;

void game_engine_sandbox_start_editing_object(long player_index, long variant_object_index)
{
    // (64 MB program: no films)
}
// @address 0x26d5e0 ?game_engine_sandbox_stop_editing_object@@YAXJM_N@Z
void game_engine_sandbox_stop_editing_object(long variant_object_index, float time, bool force_attached)
{
    // (64 MB program: no films)
}

// 0x26d710
unsigned char game_engine_sandbox_is_object_tracked(long object_index)
{
    return false;
}

// 0x26d7e8
extern "C" bool game_engine_sandbox_is_active(void)
{
    return false;
}


static __forceinline bool game_engine_sandbox_havok_rigid_body_is_movable(const c_havok_component *component, long index)
{
  unsigned char motion_type = component->m_rigid_bodies[index].m_rigid_body->m_motion.m_type;
  return !(motion_type == 7 || motion_type == 6);
}

static __forceinline bool game_engine_sandbox_havok_component_is_flag7(const c_havok_component *component)
{
  return (unsigned char)((component->m_flags >> 7) & 1);
}

// 0x26e160
bool game_engine_sandbox_is_object_fixed(long object_index)
{
  object_datum *object = object_get(object_index);
  bool result = false;
  if (((1 << object->type) & 0x1cdf) && (unsigned char)((object->physics_flags >> 7) & 1) && object->havok_component_index != -1) {
    c_havok_component *component = havok_component_get(object->havok_component_index);
    bool all_fixed = true;
    for (long index = 0; index < component->m_rigid_bodies.getSize(); index++)
      all_fixed = all_fixed && game_engine_sandbox_havok_rigid_body_is_movable(component, index) &&
          !game_engine_sandbox_havok_component_is_flag7(component);
    if (!all_fixed)
      result = true;
  }
  else {
    result = true;
  }
  return result;
}

void c_sandbox_engine::dispose_from_old_map(void) const
{
    c_game_engine::dispose_from_old_map();
}


void c_sandbox_engine::game_starting(void) const
{
    c_game_engine::game_starting();
}

void c_sandbox_engine::player_added(long player_index) const
{
    c_game_engine::player_added(player_index);
}

void c_sandbox_engine::apply_game_engine_traits_for_player(long player_index, c_player_traits *traits) const
{
    c_game_engine::apply_game_engine_traits_for_player(player_index, traits);
}


// 0x271de8
void c_sandbox_engine::adjust_object_gravity(long object_index, real_vector3d *gravity) const
{
    c_game_engine::adjust_object_gravity(object_index, gravity);
}


void c_sandbox_engine::handle_deleted_object(long object_index) const
{
    c_game_engine::handle_deleted_object(object_index);
}

typedef char sandbox_event_size[(sizeof(s_sandbox_player_event) == 0x78) ? 1 : -1];

// Delete the edited object, or request deletion when predicted.
void c_sandbox_engine::player_delete_object(long player_index, long object_index)
{
    // (64 MB program: no films)
}

// Transition the sandbox screens for the selected player.

void c_sandbox_engine::player_hump(long user_index) const
{
    c_game_engine::player_hump(user_index);
}

// 0x272230






// tag instance table: global_tag_instances, 8 bytes per entry, the data pointer at +4
extern "C" {

}

// 0x26d358
// @address 0x26d358 game_engine_sandbox_set_object_connected
void game_engine_sandbox_set_object_connected(unsigned long object_index, long is_connected)
{
  object_datum *object = object_get(object_index);
  unsigned long index = ((const s_object_definition *)global_tag_instances[(unsigned short)object->definition_index].definition)->model.index;
  if (index != 0xffffffff &&
      ((const s_model_definition *)global_tag_instances[datum_index_to_absolute_index(index)].definition)->physics_model_index != -1 &&
#if !defined(_XBOX) || defined(__clang__)
      (object_set_movable(object_index, static_cast<unsigned char>(is_connected)), object->havok_component_index == -1))
#else
      // Xbox enters this call with object_index and is_connected still in r3 and r4.
      (object_set_movable(), object->havok_component_index == -1))
#endif
  {
    ::havok_component_aquire(object_index, 1, 1);
    object_set_movable(object_index, is_connected);
  }
}

// 0x272c50

// @address 0x272cc0 game_engine_sandbox_spawn_monitor_for_player
extern "C" bool game_engine_sandbox_spawn_monitor_for_player(long player_index)
{
    return false;
}
// 0x1d0ec8: the quota price cap, unless the game mode is 4


extern "C" {
}


// 0x271458: clear the state block, call its initialize slot, then set the sentinel fields

typedef char sandbox_update_size[(sizeof(game_engine_sandbox_update_data) == 0x88) ? 1 : -1];
typedef char sandbox_update_owners_offset[(offsetof(game_engine_sandbox_update_data, owners) == 0x38) ? 1 : -1];
// @address 0x271458 ?build_simulation_baseline@c_sandbox_engine@@UBAXJPAX@Z
void c_sandbox_engine::build_simulation_baseline(long unused, void *state) const
{
    c_game_engine::build_simulation_baseline(unused, state);
}

// 0x2721b8: the larger of the object's own radius and its extra's radius, floored at the constant




// @address 0x428ad0 ?get_type@c_sandbox_engine@@UBAJXZ
long c_sandbox_engine::get_type(void) const
{
  return _game_engine_type_sandbox;
}

// @address 0x5bec98 ?player_activated@c_sandbox_engine@@UBAXJ@Z
void c_sandbox_engine::player_activated(long player_index) const
{
    c_game_engine::player_activated(player_index);
}

// @address 0x2ea090 ?score_header_string@c_sandbox_engine@@UBAXPAV?$c_static_wchar_string@$0BAA@@@@Z
void c_sandbox_engine::score_header_string(c_static_wchar_string<256> *string) const
{
    c_game_engine::score_header_string(string);
}

// @address 0x4313c8 ?get_simulation_entity_type@c_sandbox_engine@@UBA?AW4e_simulation_entity_type@@XZ
e_simulation_entity_type c_sandbox_engine::get_simulation_entity_type(void) const
{
  return _simulation_entity_type_sandbox_engine_globals;
}

// @address 0x40728 ??_7c_sandbox_engine@@6B@
// @address 0x783378 ?internal_sandbox_engine@@3Vc_sandbox_engine@@A
c_sandbox_engine internal_sandbox_engine;

// Update the object's variant transform and gravity velocity, then notify the simulation.



// 0x272528



void game_engine_sandbox_adjust_quota_counts(int quota_index, int delta)
{
    // (64 MB program: no films)
}


// @address 0x26dba8 game_engine_sandbox_end_round_with_value
extern "C" void game_engine_sandbox_end_round_with_value(int player_index, int value)
{
    // (64 MB program: no films)
}


// @address 0x26d880 ?game_engine_sandbox_update_budget_quotas@@YAXJJJJ@Z
void game_engine_sandbox_update_budget_quotas(long player_index, long definition_index, long maximum_count, long minimum_count)
{
    // (64 MB program: no films)
}


// @address 0x271e30 ?player_killed_player@c_sandbox_engine@@UBAXJJJ_NV?$c_flags@W4e_game_engine_kill_flags@@J$0BI@@@J@Z
void c_sandbox_engine::player_killed_player(long killer, long dead_unit, long victim, bool betrayal,
    c_flags<e_game_engine_kill_flags, long, 24> flags, long streak) const
{
    // (64 MB program: no films)
}

struct s_variant_multiplayer_object_properties_definition;

// 0x26dca0: authoritative property sync, or a placement request event when predicted
extern "C" void game_engine_sandbox_set_variant_object_properties(short player_index, long variant_index, const int *properties)
{
    // (64 MB program: no films)
}

// @address 0x2731d8 game_engine_sandbox_find_player_original_unit
extern "C" int game_engine_sandbox_find_player_original_unit(int p0)
{
    int result = -1;
    c_object_iterator<unit_datum> iterator;
    iterator.begin(1, 0);
    while (iterator.next()) {
        unit_datum *object = iterator.get_datum();
        if (object->unit.player_index == -1 &&
            object->unit.controller_player_index == p0 &&
            object->unit.time_of_death == -1) {
            result = iterator.get_index();
            break;
        }
    }
    return result;
}


// @address 0x26da98 game_engine_sandbox_request_properties_change
void game_engine_sandbox_request_properties_change(long player_index, long variant_object_index, const int *properties)
{
    // (64 MB program: no films)
}

// @address 0x26e270 ?prepare_for_new_state@c_sandbox_engine@@UBAXJ@Z

void c_sandbox_engine::prepare_for_new_state(long phase) const
{
    c_game_engine::prepare_for_new_state(phase);
}


// match: noalias declaration preserves caller live registers



// @address 0x744f88 g_sandbox_edit_effect_index
long g_sandbox_edit_effect_index = -1;


struct vip_s_implicit_geometry_shape;


// @address 0x2714e8 ?build_simulation_update@c_sandbox_engine@@UBAXPAKJPAX@Z
void c_sandbox_engine::build_simulation_update(unsigned long *flags, long state_data_size, void *state_data) const
{
    if (flags)
        *flags = 0;
}


// @address 0x2716b8 ?apply_simulation_update@c_sandbox_engine@@UBA_NKJPBX@Z
bool c_sandbox_engine::apply_simulation_update(unsigned long flags, long state_data_size, const void *state_data) const
{
    return false;
}





// @address 0x26f968 ?initialize_for_new_map@c_sandbox_engine@@UBA_NXZ
bool c_sandbox_engine::initialize_for_new_map() const
{
    return c_game_engine::initialize_for_new_map();
}


// @address 0x271120 ?update@c_sandbox_engine@@UBAXXZ
void c_sandbox_engine::update(void) const
{
    c_game_engine::update();
}


// @address 0x26e9e0 ?player_unlock_object@c_sandbox_engine@@SAXJM_N@Z
void c_sandbox_engine::player_unlock_object(long player_index, float time, bool force_attached)
{
    // (64 MB program: no films)
}

// @address 0x26fd60 ?player_just_spawned@c_sandbox_engine@@UBAXJ@Z
void c_sandbox_engine::player_just_spawned(long player_index) const
{
    c_game_engine::player_just_spawned(player_index);
}
// @address 0x26fe18 ?player_left@c_sandbox_engine@@UBAXJ@Z
void c_sandbox_engine::player_left(long player_index) const
{
    c_game_engine::player_left(player_index);
}






// @address 0x271910 ?promote_to_simulation_authority@c_sandbox_engine@@UBAXXZ
void c_sandbox_engine::promote_to_simulation_authority(void) const
{
    c_game_engine::promote_to_simulation_authority();
}

// @address 0x271c30 ?get_hud_interface_state@c_sandbox_engine@@UBAXJPAUgame_engine_interface_state@@@Z
void c_sandbox_engine::get_hud_interface_state(long player_index, struct game_engine_interface_state *state) const
{
    c_game_engine::get_hud_interface_state(player_index, state);
}






// @address 0x26fb80 ?initialize_for_new_round@c_sandbox_engine@@UBA_NXZ
bool c_sandbox_engine::initialize_for_new_round(void) const
{
    return c_game_engine::initialize_for_new_round();
}

// 0x26de88: spawn an object of the given definition for a player at a point (authoritative), or ask the host to (predicted)


extern "C" void game_engine_sandbox_spawn_object_for_player(long definition_index, long player_index, const real_point3d *point)
{
    // (64 MB program: no films)
}


// --- 0x26f530: consume a simulation player-editor request event ---


// @address 0x26f530 ?handle_incoming_simulation_event@c_sandbox_engine@@UBA_NW4e_simulation_event_type@@PBX@Z
bool c_sandbox_engine::handle_incoming_simulation_event(e_simulation_event_type event_type, const void *payload) const
{
    return c_game_engine::handle_incoming_simulation_event(event_type, payload);
}

// 0x2700c8: sandbox editor input: the edit button grabs/drops, the two manipulation buttons nudge the edited object, the
// delete button asks the simulation to delete the held or edited object
typedef char sandbox_editor_event_properties_offset[(offsetof(game_engine_sandbox_editor_action, properties) == 0x28) ? 1 : -1];
typedef char sandbox_editor_action_position_offset[(offsetof(game_engine_sandbox_editor_action, position) == 0x18) ? 1 : -1];

// @address 0x270f60 ?player_update@c_sandbox_engine@@UBAXJ@Z
void c_sandbox_engine::player_update(long player_index) const
{
    c_game_engine::player_update(player_index);
}


// @rdata 0x820397e8
static const float game_engine_sandbox_maximum_speed = 7.0f;







