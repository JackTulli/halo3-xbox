// 64 MB program (c64_no_forge_film.py): no saved films (Theater)
// blamlibxbox/saved_film.obj: from the records 0x84c68 0x8eb38 0xa4288 0xa6230 0xa62f8 0xa6420 0xa6508 0x130d90 0x141c88 0x141ca0 0x141ce8 0x19faa0 0x1ad1d8 0x1e0a50 0x1e0ce8 0x1e0dc0 0x1e0ef0 0x1e1010 0x1e10c0 0x1e1160 0x1e11f0 0x1e1290 0x1e1378 0x1e1450 0x1e14b8 0x1e15f0 0x1e16f0 0x1e1750 0x1e1848 0x1e1948 0x1e1a58 0x1e1bf0 0x1e1e68 0x1e1ec0 0x1e1fe0 0x1e2528 0x1e26b8 0x1e2728 0x1e2780 0x1e2908 0x1e2a68 0x1e2da0 0x1e2e00 0x1e3058 0x1e3248 0x1e32f0 0x1e5b00 0x1ee928 0x210d18 0x210d60 0x210e28 0x210e78 0x2110c8 0x2111a8 0x211288 0x211300 0x228c40 0x27e328 0x27e3b0 0x27e448 0x27e590 0x27e688 0x27e768 0x27eb80 0x27ec20 0x27ed00 0x27ee38 0x27f118 0x27f178 0x27f2b0 0x27f458 0x27f4d0 0x27f5a0 0x27f650 0x27f6c0 0x27f8c0 0x27f938 0x27fe30 0x27ff48 0x27ffd0 0x280308 0x280418 0x2805c8 0x280698 0x280770 0x280878 0x2814f8 0x281610 0x281700 0x281890 0x2818e8 0x2819a8 0x281a78 0x281b00 0x283c38 0x2afe68 0x707a78 0x7083f8 0x708448 0x70bee8
// @address 0x8c29c0 g_saved_film_playback
// @address 0x1142940 g_window_manager
// @address 0x39540 k_saved_film_sound_gain
// @address 0x4c4bb8 ??_Gc_saved_film_load_in_progress_screen_message@@UAAPAXI@Z
// @address 0x4c4bb8 ??_Ec_saved_film_load_in_progress_screen_message@@UAAPAXI@Z

// @flags /TP /O1



enum memory_stage;

struct utf8;
// @address 0x1e32f0 ?print@?$c_static_string@$0IA@@@QAAPBDPBDZZ
// @address 0x2113d0 ?append_print@?$c_static_string@$0EAA@@@QAAPADPBDZZ
// @address 0x82308 ?print@?$c_static_string@$0BAA@@@QAAPBDPBDZZ
// @address 0x82370 _vsnprintf
// @address 0xa67d8 ?ready_to_write@c_async_double_buffer@@QAA_NXZ
// @address 0x1ee9b0 ?ready_to_read@c_async_double_buffer@@QAA_NXZ
// @address 0x1eeb60 ?initialize_internal@c_async_double_buffer@@AAAXXZ
// @address 0xac748 ?object_try_and_get_and_verify_type@@YAPAXJK@Z
// @address 0x1b7880 ?game_options_verify@@YA_NPBUgame_options@@PADJ@Z
// @address 0x3ad410 ??0s_blf_chunk_content_header@@QAA@XZ
// @address 0x228c40 ??0s_blffile_saved_game_file@@QAA@XZ
// @address 0x1ee278 ?close_file@c_async_double_buffer@@QAA_NXZ
// @address 0x1ee750 ?set_position@c_async_double_buffer@@QAA_NJ@Z
// @address 0x27ee38 ?write_finish@c_saved_film@@AAA_NXZ
// @address 0x847d0 ?internal_critical_section_leave@@YAXJ@Z
// @address 0x1ad2d8 ??0c_main_crash_report_path@@QAA@XZ
// @address 0x19f3b0 ??0c_thread_globals_lock@@QAA@XZ
// @address 0x19f408 ??1c_thread_globals_lock@@QAA@XZ
// @address 0x1ae418 ?find_files_start@@YAXPAUs_find_file_data@@KPBUs_file_reference@@PBD@Z
// @address 0x1ae008 ?file_close@@YA_NPAUs_file_reference@@@Z
// @address 0x1b7030 ?in_use@c_controller_interface@@QBA_NXZ
// @address 0x3c3100 ?reset@c_http_buffer_downloader@@QAAXXZ
// @address 0x8f7e8 ?get_data@c_http_buffer_downloader@@QAAXXZ
// @address 0x80608 GetTickCount
// @address 0x20e770 ?overlapped_task_block_until_finished@@YAXPAVc_overlapped_task@@@Z
// @address 0x3b4e98 ?network_life_cycle_session_get_map@@YA_NPAW4e_campaign_id@@PAW4e_map_id@@@Z
// @address 0x846a8 ?internal_critical_section_enter@@YAXJ@Z
// @address 0x8dbd0 ?get_screen_by_name@c_window_manager@@QAAPAVc_gui_screen_widget@@W4e_window_index@@J@Z
// @address 0x46f190 ?get_alpha_is_internal_beta@@YA_NXZ
// @address 0x807a0 ?game_is_cooperative@@YA_NXZ
// @address 0x1ae500 ?find_files_next@@YA_NPAUs_find_file_data@@PAUs_file_reference@@PAUs_file_last_modification_date@@@Z
// @address 0x1ae4a0 ?find_files_end@@YAXPAUs_find_file_data@@@Z
// @address 0x1ad9e0 ?file_rename@@YA_NPAUs_file_reference@@PBD@Z
// @address 0x1aed20 ?file_reference_get_name@@YAPADPBUs_file_reference@@KPADJ@Z
// @address 0x1aec40 ?file_reference_create_from_path@@YAPAUs_file_reference@@PAU1@PBD_N@Z
// @address 0x1ad930 ?file_exists@@YA_NPBUs_file_reference@@@Z
// @address 0x3ad388 ??0s_blf_chunk_author@@QAA@XZ
// @address 0x1efca8 ?append@?$c_static_string@$0BAA@@@QAAPBDPBD@Z
// @address 0x1c21d0 ?fast_checksum_buffer@@YAKKPBXJ@Z
// @address 0x1ad6d0 ?file_delete@@YA_NPAUs_file_reference@@@Z
// @address 0x1edef8 ?allocate_storage@c_async_double_buffer@@QAA_NPAVc_allocation_base@@J@Z
// @address 0x1edff0 ?release_storage@c_async_double_buffer@@QAAXPAVc_allocation_base@@@Z
// @address 0x1e0dc0 ?saved_film_close@@YAXXZ
// @address 0x1e14b8 ?saved_film_get_current_tick@@YAJXZ
// @address 0x1aee60 ?file_create_parent_directories_if_not_present@@YA_NPBUs_file_reference@@@Z


struct simulation_update;


#include "camera/observer_globals_types.h"
#include "math/real_math_constants.h"
#include "saved_games/saved_film_work_types.h"
#include "tag_files/files_windows_types.h"
#include "saved_games/content_catalogue_enumeration.h"
#include "memory/physical_memory_map.h"
#include "memory/tls_data_arrays.h"
#include "multithreading/thread_tls.h"
#include "memory/gameplay_tls_globals.h"
#include "game/game_time_types.h"
#include <stdio.h>
#include "game/game_types.h"
#include "game/game_globals_storage.h"
#include "shell/shell.h"
#include "memory/data_types.h"
#include "main/levels_globals.h"
#include "multithreading/synchronization.h"
#include "interface/user_interface_memory.h"
#include "saved_games/saved_film_storage.h"
#include "memory/physical_memory_allocation.h"
#include "objects/objects.h"
#include "sound/game_sound.h"
#include "cseries/async_xoverlapped.h"
#include "game/game.h"
#include "game/game_engine_variant.h"
#include "game/players.h"
#include "interface/gui_screens/scoreboard/gui_screen_scoreboard.h"
#include "interface/user_interface.h"
#include "networking/online/online_xenon.h"
#include "networking/tools/network_blf.h"
#include "networking/tools/blf_chunk_author_types.h"
#include "saved_games/game_state.h"
#include "saved_games/game_state_procs.h"
#include "saved_games/saved_film.h"
#include "saved_games/saved_film_constants.h"
#include "simulation/simulation.h"
#include "simulation/simulation_encoding.h"
#include "sound/looping_sound_manager.h"
#include "sound/sound_classes.h"
#include "tag_files/files.h"
#include "tag_files/files_windows.h"
#include "text/font_cache.h"
#include "text/unicode.h"
#include "cache/cache_file_globals.h"
#include "camera/director.h"
#include "cseries/async_helpers.h"
#include "cutscene/cinematics.h"
#include "simulation/simulation_world_types.h"
#include "scenario/scenario_tag.h"
#include "multithreading/synchronized_value.h"
#include "multithreading/synchronization_types.h"
#include "interface/user_interface_shared_globals.h"
#include "interface/user_interface_messages.h"
#include "game/game_options.h"
#include "game/game_globals.h"
#include "interface/user_interface_clock.h"
#include "main/levels.h"
#include "networking/logic/network_session_interface.h"
#include "networking/session/network_session_interface_types.h"
#include "saved_games/content_catalogue.h"
#include "saved_games/saved_game_files.h"
#include "memory/crc.h"
#include "simulation/simulation_world.h"
#include "interface/c_window_manager.h"
#include "cseries/async_xoverlapped_types.h"
#include "interface/controller_types.h"
#include "interface/user_interface_error_manager.h"
#include "sound/game_sound_definitions.h"
#include "tag_files/file_reference.h"
#include "interface/c_controller.h"
#include "math/real_math_types.h"
#include "cseries/async_buffer_disposition_types.h"
#include "main/levels_map_datum_types.h"
#include "saved_games/saved_film_update_types.h"
#include "cseries/async_buffer_file_access_types.h"
#include "interface/c_gui_widget.h"
#include "multithreading/threads.h"
#include "networking/logic/storage/network_http_buffer_downloader.h"
#include "networking/network_utilities.h"
#include "game/player_mapping_types.h"
#include "units/unit_types.h"
#include "networking/tools/blf_header_types.h"
#include "networking/logic/storage/network_http_buffer_url.h"
#include "saved_games/saved_game_item_metadata_packed.h"
#include "sound/sound_class_definitions.h"
#include "saved_games/content_item_types.h"
#include "main/main_render_resources.h"
#include "cseries/crt_xdk.h"
#include <stdarg.h>
#include <string.h>
#include "memory/data_array_functions.h"
#include "saved_games/iterator_types.h"
#include "saved_games/saved_film_stream_compressor.h"
#include "cache/tag_resource_paging_task.h"
#include <new>
// match: 0x19faa0: preserve existing optimization scope for relocated inline definitions
#pragma optimize("t", on)
#include "main/thread_globals_lock.h"
#include "main/game_preferences_types.h"
#include "main/main_crash_report.h"
#include "saved_games/saved_film_globals.h"
#include "memory/static_arrays.h"
#include <ppcintrinsics.h>
#include "cseries/async_double_buffer.h"
#include "saved_games/saved_film_recording_types.h"
#include "saved_games/saved_film_recording_state.h"
#include "memory/datum_index.h"
#include "saved_games/saved_film_runtime_api.h"
#include "memory/tls_globals.h"
#include "saved_games/saved_film_slot_types.h"
#include "camera/saved_film_director_internals.h"
#include "memory/game_state_globals.h"
#include "interface/c_gui_screen_widget.h"
#include "saved_games/content_catalogue_types.h"
#include "interface/controller_inline.h"
#include "interface/virtual_keyboard_task.h"
#include "networking/tools/http_stream.h"
#include "saved_games/saved_film_playback.h"
#include "memory/bitstream.h"
#include "simulation/simulation_update_types.h"
#include "game/game_state_accessors.h"
#include "game/game_time_inline.h"
#include "cseries/cseries.h"
#include "cseries/pointer_utilities.h"
#include "networking/tools/blf_end_of_file_types.h"
#include "camera/camera_mode_types.h"
#include "camera/debug_director_internals.h"
#include "camera/camera_types.h"
#include "simulation/simulation_globals.h"
#include "multithreading/compiler_barrier.h"
#include "saved_games/saved_game_files_metadata.h"
#include "networking/tools/network_debug_dump.h"
#include "saved_games/saved_film_file_name.h"
#include "scenario/scenario.h"
#include <time.h>
#include "saved_games/game_state_runtime.h"
#include "game/game_engine_string_types.h"
#include "interface/user_interface_message_globals.h"
#include "networking/online/online_guide_xenon_services.h"
#include "sound/sound_class_control.h"
#include "sound/sound_classes_types.h"
#include "game/game_variant.h"
#include "game/map_variant.h"
#include "saved_games/game_state_header_types.h"
#include "main/main_idle.h"
#include "main/main_halt.h"

#ifdef HALO3_64BIT
#include "saved_games/game_state_constants.h"
#include <stdlib.h>

static const long k_saved_film_snapshot_header_size = 0x10000;
static const long k_saved_film_snapshot_prefix_size = k_saved_film_snapshot_header_size + sizeof(unsigned long);

#ifdef __ELF__
// This Linux build uses the Microsoft ABI for game code and SysV for libdl/libz.
extern "C" __attribute__((sysv_abi)) void *dlopen(const char *, int);
extern "C" __attribute__((sysv_abi)) void *dlsym(void *, const char *);
extern "C" __attribute__((sysv_abi)) int dlclose(void *);

static bool saved_film_compress_snapshot(s_game_state_compressed_buffer &state, const void *data,
                                        long data_size, void **output, unsigned long *output_size)
{
    if (data_size != k_game_state_file_size || state.compressed_size <= k_saved_film_snapshot_prefix_size)
        return false;

    const int rtld_now = 2;
    void *library = dlopen("libz.so.1", rtld_now);
    if (!library)
        return false;

    // zlib's uLong is 64 bits on the Linux host.
    typedef int (__attribute__((sysv_abi)) *compress2_proc)(
        unsigned char *, unsigned long long *, const unsigned char *, unsigned long long, int);
    compress2_proc compress = reinterpret_cast<compress2_proc>(dlsym(library, "compress2"));
    unsigned char *buffer = reinterpret_cast<unsigned char *>(state.compressed_buffer);
    unsigned long long compressed_size = state.compressed_size - k_saved_film_snapshot_prefix_size;
    bool result = compress &&
        compress(buffer + k_saved_film_snapshot_prefix_size, &compressed_size,
                 static_cast<const unsigned char *>(data), data_size, 1) == 0;
    dlclose(library);
    if (result)
    {
        // Match game_state_compress_buffer's header copy and uncompressed-length prefix.
        memcpy(buffer, data, k_saved_film_snapshot_header_size);
        unsigned long uncompressed_size = data_size;
        memcpy(buffer + k_saved_film_snapshot_header_size, &uncompressed_size, sizeof(uncompressed_size));
        *output = buffer;
        *output_size = k_saved_film_snapshot_prefix_size + compressed_size;
    }
    return result;
}
#endif

static bool saved_film_load_compressed_snapshot(s_game_state_compressed_buffer &state)
{
    if (state.extra <= k_saved_film_snapshot_prefix_size)
        return false;

    unsigned long uncompressed_size;
    const char *buffer = reinterpret_cast<const char *>(state.compressed_buffer);
    memcpy(&uncompressed_size, buffer + k_saved_film_snapshot_header_size, sizeof(uncompressed_size));
    if (uncompressed_size != k_game_state_file_size)
        return false;

    // The port's inflate shim buffers the input and output and grows the output by doubling.
    // Allow both output allocations to coexist during growth inside the fixed memory pool.
    const long scratch_size = 0x1800000;
    void *scratch = malloc(scratch_size);
    if (!scratch)
        return false;

    s_game_state_compressed_buffer snapshot = state;
    snapshot.buffer = scratch;
    snapshot.buffer_size = scratch_size;
    bool loaded = game_state_load_from_compressed_buffer(&snapshot, 1, 1, 0) != 0;
    free(scratch);
    return loaded;
}
#endif

// match: 0x130d90: restore the initial optimization scope after relocated declarations
#pragma optimize("", on)

// @address 0x3cf40 ??_7c_physical_memory_allocation@@6B@
// @address 0x75ddc0 ?g_saved_film_storage_allocator@@3Vc_physical_memory_allocation@@A
c_physical_memory_allocation g_saved_film_storage_allocator = c_physical_memory_allocation((memory_stage)1);

enum e_saved_film_game_state_load_source
{
    _saved_film_game_state_load_source_core_load = 0,
    k_number_of_saved_film_game_state_load_sources
};

// match: 0x2814f8: preserve intrinsic zero-initialization of game-state metadata
#pragma intrinsic(memset)
struct s_saved_film_game_state_metadata
{
    unsigned long checksum;
    long zone_set_index;
    __forceinline s_saved_film_game_state_metadata() { memset(this, 0, sizeof(*this)); }
};

struct s_saved_film_game_state_header
{
    long size;
    s_saved_film_game_state_metadata metadata;
};

struct s_saved_film_screenshot_header
{
    __forceinline s_saved_film_screenshot_header() {}
    s_blffile_saved_game_file file;
    s_blf_header screenshot;
    long data_size;
};

struct s_saved_film_screenshot_chunk
{
    s_blf_header header;
    long eof_offset;
    unsigned char flags;
};

struct s_saved_film_chunk_header
{
    long size;
    struct { unsigned long checksum; long zone_set_index; } metadata;
};

typedef char saved_film_screenshot_header_size[(sizeof(s_saved_film_screenshot_header) == 0x148) ? 1 : -1];
typedef char saved_film_screenshot_chunk_flags_offset[(offsetof(s_saved_film_screenshot_chunk, flags) == 0x10) ? 1 : -1];

// match: 0x130d90: speed form keeps the plain add (size form fuses addic.)
#pragma optimize("t", on)
// @address 0x130d90 saved_film_get_marker_count
extern "C" int saved_film_get_marker_count(const s_saved_film_work_entry *entries)
{
    int count = 0;
    const char *row = (const char *)entries + 44;
    unsigned int remaining = 4;
    do {
        if (row[-21] != 0 && row[-24] != 0)
            count++;
        if (row[3] != 0 && row[0] != 0)
            count++;
        if (row[27] != 0 && row[24] != 0)
            count++;
        if (row[51] != 0 && row[48] != 0)
            count++;
        row += 96;
    } while (--remaining != 0);
    return count;
}

// @address 0x141c88 ?is_receiver_null@c_tag_resource_paging_secondary_task@@UAAHXZ
int c_tag_resource_paging_secondary_task::is_receiver_null()
{
    return context.decoder == 0;
}

// @address 0x141ca0 ?process@c_tag_resource_paging_secondary_task@@UAAPAUs_saved_film_stream_compressor@@XZ
s_saved_film_stream_compressor *c_tag_resource_paging_secondary_task::process()
{
    initialize_context(&context);
    return context.decoder;
}

// @address 0x2af740 ?initialize@s_saved_film_stream_compressor@@UAA_N_J@Z
// @address 0x2af7d8 ?compress@s_saved_film_stream_compressor@@UAA_N_JPAX@Z
// @address 0x2af918 ?finish@s_saved_film_stream_compressor@@UAA_NPAX@Z


// match: 0x141ce8: speed form keeps the explicit compare (size form folds clrrwi.)
#pragma optimize("t", on)
// @address 0x141ce8 ?initialize_context@c_tag_resource_paging_secondary_task@@UAAXPAX@Z
void c_tag_resource_paging_secondary_task::initialize_context(void *context)
{
    s_tag_resource_paging_owner *owner = static_cast<s_tag_resource_paging_owner *>(context);
    void *storage = align_pointer(owner->storage, 3);
    owner->decoder = new (storage) s_saved_film_stream_compressor;
}

// @address 0x19faa0 saved_film_play
extern "C" long saved_film_play(void)
{
    long result = 0;
    bool skip = g_thread_system_initialized.peek() == 0 || get_current_thread_index() == 3;
    if (!skip) {
        c_thread_globals_lock lock;
        result = thread_global_preferences->primary_file.data.xbox_live_private_privacy_setting;
        if (get_alpha_is_internal_beta())
            result = 0;
    }
    return result;
}


extern template const char *c_static_string<260>::print(const char *format, ...);


// match: 0x1ad1d8: intrinsic strlen expands inline (out-of-line call differs)
#pragma intrinsic(strlen)
// @address 0x1ad1d8 saved_film_delete_crash_reports
extern "C" void saved_film_delete_crash_reports(void)
{
    c_main_crash_report_path crash_report_path;
    if (strlen(crash_report_path.m_folder.get_string()) != 0) {
        s_file_reference directory;
        c_static_string<260> path;
        path.print("%s%s", crash_report_path.m_root.get_string(), crash_report_path.m_folder.get_string());
        file_reference_create_from_path(&directory, path.get_string(), true);
        if (file_exists(&directory)) {
            s_find_file_data find_file_data;
            s_file_reference file;
            find_files_start(&find_file_data, 0, &directory, "*.*");
            while (find_files_next(&find_file_data, &file, 0))
                file_delete(&file);
            find_files_end(&find_file_data);
            file_delete(&directory);
        }
    }
}


// @address 0x7833d0 ?g_saved_film_allocator@@3Vc_physical_memory_allocation@@A
c_physical_memory_allocation g_saved_film_allocator = c_physical_memory_allocation((memory_stage)4);

__forceinline bool c_saved_film::allocate_storage()
{
    return m_async_buffer.allocate_storage(&g_saved_film_storage_allocator, 0x10000);
}


extern "C" {


// @address 0x94e3ac g_saved_film_playback_tick
c_interlocked_long g_saved_film_playback_tick;
// @address 0x94e3b0 g_saved_film_timer_globals
s_saved_film_timer_globals g_saved_film_timer_globals;
}

#ifdef HALO3_64BIT
bool saved_film_is_recording_to_file(const s_file_reference *file)
{
    const c_saved_film &film = g_saved_film_timer_globals.film;
    return film.get_mode() == 1 &&
        file->location == film.m_file_reference.location &&
        csstricmp(file->path, film.m_file_reference.path) == 0;
}
#endif


// @address 0x7833d8 g_saved_film_recording_globals
s_saved_film_recording_globals g_saved_film_recording_globals;


// each slot's async buffer, viewed from the slot's state pointer

// 0x1e0dc0
void saved_film_close(void)
{
    g_saved_film_recording_globals.async_buffer.close_file();
    g_saved_film_recording_globals.film.close();
    saved_film_reset_recording_state();
    g_saved_film_work_globals.buffer = 0;
}

// @address 0x1e0a50 saved_film_initialize
extern "C" void saved_film_initialize(void)
{
    s_file_reference reference;

    // (64 MB program: the film's 64 KB buffer is not allocated: nothing is recorded or played)
    g_saved_film_timer_globals.film.initialize();
    g_saved_film_timer_globals.initialized = false;
    g_saved_film_timer_globals.unknown_10201 = true;
    g_saved_film_timer_globals.unknown_10251 = false;
    g_saved_film_timer_globals.ignore_version = false;
    g_saved_film_timer_globals.game_state_load_pending = false;
    g_saved_film_timer_globals.game_state_stream_position = -1;
    g_saved_film_timer_globals.dispose_in_progress = false;
    g_saved_film_timer_globals.scoreboard_message_shown = false;
    saved_film_reset_playback_state();
    if (file_reference_create_from_path(&reference, k_saved_game_autosave_directory, true) && !file_exists(&reference))
        file_create_parent_directories_if_not_present(&reference);
    g_saved_film_timer_globals.delete_on_level_load = true;
    g_saved_film_work_globals.buffer = 0;
    saved_film_reset_work_globals();
    saved_film_reset_recording_state();
}

// @address 0x1e10c0 saved_film_can_record
bool saved_film_can_record(const s_game_options *options)
{
    return false;
}


// @address 0x1e1160 saved_film_dispose
extern "C" void saved_film_dispose(void)
{
    if (!g_saved_film_timer_globals.dispose_in_progress) {
        g_saved_film_timer_globals.dispose_in_progress = true;
        g_saved_film_timer_globals.film.close();
        saved_film_reset_playback_state();
        g_saved_film_timer_globals.game_state_load_pending = false;
        g_saved_film_timer_globals.game_state_stream_position = -1;
        g_saved_film_timer_globals.dispose_in_progress = false;
    }
}


// 0x1e1450

// @address 0x1e1450 saved_film_can_load
extern "C" bool saved_film_can_load(long controller_index, const char *name)
{
    return false;
}


// 0x1e11f0

// @address 0x1e11f0 saved_film_set_playback_game_speed
extern "C" bool saved_film_set_playback_game_speed(float speed)
{
    return false;
}

// 0x1e14b8
long saved_film_get_current_tick(void)
{
    return g_saved_film_timer_globals.film.get_current_tick();
}

// @address 0x1e15f0 saved_film_try_and_get_timer_elapsed
bool saved_film_try_and_get_timer_elapsed(float *elapsed_seconds)
{
    bool result = false;
    if (game_in_progress() && game_is_cooperative() && g_saved_film_timer_globals.timer_active)
    {
        result = true;
        if (elapsed_seconds)
        {
            unsigned long now = GetTickCount();
            *elapsed_seconds = (float)(now - g_saved_film_timer_globals.timer_start) * k_real_one_thousandth_storage;
        }
    }
    return result;
}

// @address 0x1e16f0 saved_film_set_pending_seek
extern "C" void saved_film_set_pending_seek(int mode)
{
    // (64 MB program: no films)
}

// @address 0x1e1848 saved_film_handle_save_with_profile_name
extern "C" void saved_film_handle_save_with_profile_name(long controller_index)
{
    // (64 MB program: no films)
}

// @address 0x1e1a58 saved_film_handle_resume_without_save
extern "C" void saved_film_handle_resume_without_save(void)
{
    // (64 MB program: no films)
}


// @address 0x1e1e68 saved_film_get_save_state
extern "C" int saved_film_get_save_state(void)
{
    int result = 0;
    if (saved_film_is_recording())
        result = g_saved_film_recording_globals.state;
    return result;
}


// @address 0x1e1ec0 ?saved_film_get_target_tick@@YAHXZ
int saved_film_get_target_tick(void)
{
    return game_in_progress() && game_is_cooperative() ? g_saved_film_timer_globals.timer_target : -1;
}


// @address 0x1e1fe0 saved_film_get_player_views
void saved_film_get_player_views(void *output)
{
    s_saved_film_snippet_camera *out = static_cast<s_saved_film_snippet_camera *>(output);
    memset(out, 0, sizeof(*out) * 4);
    for (int i = 0; i < 4; i++) {
        bool valid = false;
        if (i != -1)
            valid = player_mapping_globals->player_indices[i] != -1;
        if (valid) {
            c_observer_director *p = (c_observer_director *)&tls_director_globals()->directors[i];
            if (p->get_type() == 1) {
                p = (c_observer_director *)&tls_director_globals()->directors[i];
                {
                    s_saved_film_snippet_camera *o = &out[i];
                    o->camera_result = g_observer_globals->blocks[i].camera_result;
                    o->mode = p->get_camera()->get_type();
                    o->camera_index = p->m_camera_mode;
                    o->player.absolute_index = (unsigned short)p->watched_player_index;
                    o->player.valid = 1;
                }
            }
        }
    }
}

// match: 0x1e26b8: intrinsic memcpy expands inline (out-of-line call differs)
#pragma intrinsic(memset, memcpy)




// @address 0x1e1378 ?saved_film_notify_game_state_load@@YAXXZ
void saved_film_notify_game_state_load(void)
{
    // (64 MB program: no films)
}

// @address 0x1e2528 saved_film_try_and_get_game_state
extern "C" bool saved_film_try_and_get_game_state(void)
{
    if (!g_saved_film_timer_globals.request_pending)
    {
        g_saved_film_timer_globals.request_pending = true;
        g_saved_film_timer_globals.requested_state = 14;
    }
    return false;
}

// @address 0x1e26b8 saved_film_set_replay_metadata
extern "C" void saved_film_set_replay_metadata(int flags, const s_film_replay_metadata *metadata)
{
    g_saved_film_timer_globals.replay_flags = flags;
    memset(&g_saved_film_timer_globals.replay_metadata, 0, sizeof(s_film_replay_metadata));
    if ((unsigned int)(flags & 1) != 0)
        memcpy(&g_saved_film_timer_globals.replay_metadata, metadata, sizeof(s_film_replay_metadata));
}
// match: 0x210e78: opaque memcpy calls; intrinsic knowledge reschedules call setup
#pragma function(memset, memcpy)

// @address 0x1e2728 saved_film_can_skip
extern "C" bool saved_film_can_skip(int mode)
{
    return false;
}


// @address 0x1e2908 saved_film_update_playback_speed
extern "C" void saved_film_update_playback_speed(long tick)
{
    // (64 MB program: no films)
}

// @address 0x1e2a68 saved_film_has_pending_seek
bool saved_film_has_pending_seek(void)
{
    bool result = false;
    long now = g_saved_film_playback_tick;
    if (!g_saved_film_timer_globals.timer_active && ::simulation_in_progress())
    {
        if ((g_saved_film_timer_globals.timer_limit != -1 && g_saved_film_timer_globals.timer_limit <= now) || g_saved_film_timer_globals.timer_pending != 0)
            result = true;
        else if (g_saved_film_timer_globals.timer_other != -1)
            result = true;
    }
    return result;
}

// @address 0x1e2da0 saved_film_set_playback_rate
extern "C" void saved_film_set_playback_rate(float value, unsigned char flag)
{
    g_saved_film_timer_globals.playback_speed = value > 0.0f ? (value < 3.0f ? value : 3.0f) : 0.0f;
    g_saved_film_timer_globals.playback_flag = flag;
}

// match: 0x1e2e00: intrinsic memset for the playback-state reset
#pragma intrinsic(memset)
// @address 0x1e2e00 saved_film_reset_playback_state
extern "C" void saved_film_reset_playback_state(void)
{
    g_saved_film_timer_globals.replay_flags = 0;
    memset(&g_saved_film_timer_globals.replay_metadata, 0, sizeof(g_saved_film_timer_globals.replay_metadata));
    g_saved_film_timer_globals.playback_speed = 1.0f;
    g_saved_film_timer_globals.timer_active = false;
    g_saved_film_timer_globals.sound_fade_complete = false;
    g_saved_film_timer_globals.playback_flag = 0;
    g_saved_film_timer_globals.timer_pending = 0;
    g_saved_film_timer_globals.timer_other = -1;
    g_saved_film_timer_globals.timer_target = -1;
    g_saved_film_timer_globals.timer_limit = -1;
    g_saved_film_timer_globals.playback_sub_flag = 0;
    g_saved_film_timer_globals.authored_camera_users.clear();
    g_saved_film_playback_tick.set(0);
    g_saved_film_timer_globals.request_pending = false;
    g_saved_film_timer_globals.requested_state = 0;
}



// @address 0x84c68 saved_film_is_update_pending
extern "C" unsigned long saved_film_is_update_pending(void)
{
    unsigned long result = 0;
    if (game_in_progress() && game_is_cooperative())
    {
        if (saved_film_has_pending_seek())
            result = 1;
        if (g_saved_film_timer_globals.game_state_load_pending)
            return 1;
    }
    return result;
}

// @address 0xa4288 saved_film_is_recording
extern "C" bool saved_film_is_recording(void)
{
    game_globals_storage *game = game_globals;
    bool result = false;
    if (game_in_progress() && game->options.game_playback == 1 && g_saved_film_timer_globals.film.get_mode() == 0 && !g_saved_film_timer_globals.timer_active)
        result = true;
    return result;
}


template<long k_maximum_count>
const char *c_static_string<k_maximum_count>::print(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(m_string, k_maximum_count - 1, format, args);
    m_string[k_maximum_count - 1] = 0;
    return m_string;
}
// (64 MB program: simulation.cpp's extern template)
template const char *c_static_string<128>::print(const char *format, ...);


static __forceinline bool mode_is_not_1(const c_interlocked_long *crashed = g_thread_crashed)
{
  bool result;
  switch (crashed[3].peek()) {
  case 1:
    result = false;
    break;
  default:
    result = true;
    break;
  }
  return result;
}
// @address 0x1ee928 ?get_position@c_async_double_buffer@@QAAJXZ
long c_async_double_buffer::get_position()
{
  long result = -1;
  if (mode_is_not_1() && (ready_to_write() || ready_to_read()))
    result = requested_position;
  return result;
}

// @address 0x1e0ef0 saved_film_initialize_from_name
bool saved_film_initialize_from_name(long controller_index, const char *name)
{
    return false;
}



// @address 0x1e1948 saved_film_handle_keyboard_save
extern "C" void saved_film_handle_keyboard_save(e_controller_index controller_index)
{
    // (64 MB program: no films)
}


// @address 0x210d60 saved_film_new_playback
extern "C" void saved_film_new_playback(e_map_memory_configuration configuration)
{
    // (64 MB program: no films)
}

// @address 0x210d18 saved_film_reset_active_playback
extern "C" void saved_film_reset_active_playback(void)
{
    // (64 MB program: no films)
}


// @address 0x210e28 saved_film_dispose_playback
extern "C" void saved_film_dispose_playback(void)
{
    // (64 MB program: no films)
}


// @address 0x210e78 saved_film_initialize_upload
extern "C" int saved_film_initialize_upload(
    s_saved_film_playback *playback, e_controller_index controller_index, long content_item_index, const s_file_reference *source)
{
    return 0;
}


// @address 0x2110c8 saved_film_reset_playback_upload
extern "C" void saved_film_reset_playback_upload(s_saved_film_playback *playback)
{
    // (64 MB program: no films)
}


s_blffile_saved_game_file::s_blffile_saved_game_file()
{
}


// @address 0x27e328 ??0c_saved_film@@QAA@XZ
c_saved_film::c_saved_film() :
    m_async_buffer(2)
{
    initialize();
}

// @address 0x27e3b0 ??0s_blf_saved_film@@QAA@XZ
s_blf_saved_film::s_blf_saved_film()
{
}

// @address 0x27eb80 ?initialize@c_saved_film@@QAAXXZ


// writes size bytes through the async buffer and advances the storage position by what it accepted

void c_saved_film::initialize()
{
    m_mode = -1;
    m_storage_size = 0;
    m_storage_position = 0;
    m_storage_used = 0;
    m_async_buffer.initialize_internal();
    memset(&m_file_reference, 0, sizeof(m_file_reference));
    m_cached_controller_index = -1;
    m_error_occurred = false;
    m_fatal_error_occurred = false;
}


// @address 0x2814f8 saved_film_encode_game_state
extern "C" bool saved_film_encode_game_state(long zone_set_index, const void *data, long data_size)
{
    return false;
}






// @address 0x27ed00 ?close@c_saved_film@@QAA_NXZ
bool c_saved_film::close()
{
    bool success = m_mode == 0;
    m_async_buffer.close_file();
    initialize();
    return success;
}



// 0x27ee38




// @address 0x7833b0 ?g_saved_film_memory_allocator@@3Vc_physical_memory_allocation@@A
c_physical_memory_allocation g_saved_film_memory_allocator = c_physical_memory_allocation((memory_stage)4);


static __forceinline bool saved_film_read_header_chunk(
    const char *buffer, const char *current, bool swap, long *chunk_size, const char **chunk_buffer, bool *eof)
{
    return network_blf_read_for_known_chunk(current, (buffer - current) + 0x10000, swap, 'flmh', 10, chunk_size, chunk_buffer, 0, 0, eof);
}

// @address 0x27f2b0 saved_film_parse_options_from_buffer
extern "C" bool saved_film_parse_options_from_buffer(const char *buffer, game_options *options, long *length_in_ticks, long *snippet_start_tick, bool *valid)
{
    const char *current = 0;
    bool result = false;
    long chunk_size = 0;
    bool byte_swap;
    if (network_blf_verify_start_of_file(buffer, 0x10000, &byte_swap, &chunk_size) && chunk_size > 0)
    {
        bool swap = byte_swap;
        const char *chunk_buffer = 0;
        bool eof = false;
        current = buffer + chunk_size;
        while (saved_film_read_header_chunk(buffer, current, swap, &chunk_size, &chunk_buffer, &eof))
        {
            if (eof || chunk_size <= 0)
                break;
            if (!swap && chunk_buffer)
            {
                const s_blf_chunk_saved_film_header *header = (const s_blf_chunk_saved_film_header *)(chunk_buffer - sizeof(s_blf_header));
                bool options_valid = true;
                bool success = true;
                memcpy(options, &header->options, sizeof(header->options));
                game_options_validate_variants(options);
                if (!game_options_verify(options, 0, 0))
                {
                    options_valid = false;
                    success = false;
                }
                result = success;
                *length_in_ticks = header->length_in_ticks;
                *snippet_start_tick = header->snippet_start_tick;
                if (valid)
                    *valid = options_valid;
                break;
            }
            current = chunk_size + current;
        }
    }
    return result;
}

// @address 0x27f458 ??0s_saved_film_async_state@@QAA@XZ
s_saved_film_async_state::s_saved_film_async_state() :
    async_buffer(1)
{
}


// @address 0x27f5a0 saved_film_try_and_get_slot
extern "C" long *saved_film_try_and_get_slot(s_saved_film_slot_globals *globals, long index)
{
    return 0;
}

// @address 0x27f650 saved_film_test_slot_available
extern "C" bool saved_film_test_slot_available(void)
{
    return false;
}

// @address 0x27f8c0 saved_film_get_async_buffer
extern "C" c_async_double_buffer *saved_film_get_async_buffer(void)
{
    return 0;
}


// @address 0x1e0ce8 saved_film_initialize_history_storage
extern "C" void saved_film_initialize_history_storage(e_map_memory_configuration configuration)
{
    // (64 MB program: no films)
}


// @address 0x27f6c0 saved_film_update_state_checkpoint
extern "C" void saved_film_update_state_checkpoint(void)
{
    // (64 MB program: no films)
}


// @address 0x27fe30 saved_film_find_seek_entry
extern "C" int saved_film_find_seek_entry(int mode)
{
    return -1;
}

static __forceinline void saved_film_reset_work_entries()
{
    for (long index = 0; index < 16; index++)
    {
        s_saved_film_work_entry *entry = &g_saved_film_work_globals.entries[index];
        for (long word = 0; word < 6; word++)
            entry->words[word] = 0;
        entry->words[0] = -1;
        entry->words[2] = -1;
        entry->words[3] = -1;
    }
}

__forceinline s_saved_film_work_globals::s_saved_film_work_globals()
{
    saved_film_reset_work_entries();
}

extern "C" {
s_saved_film_slot_globals g_saved_film_slots;
s_saved_film_work_globals g_saved_film_work_globals;
}

// @address 0x27ff48 saved_film_reset_work_globals
extern "C" void saved_film_reset_work_globals(void)
{
    saved_film_reset_work_entries();
    g_saved_film_work_globals.playback_length = 0;
    g_saved_film_work_globals.tick_start = GetTickCount();
    g_saved_film_work_globals.recording_pending = false;
}

static __forceinline int saved_film_work_entry_find_free(s_saved_film_work_entry *entries)
{
    for (int i = 0; i < 16; ++i)
    {
        if (!entries[i].active)
            return i;
    }
    return -1;
}

static __forceinline int saved_film_work_entry_count_unflagged(s_saved_film_work_entry *entries)
{
    int count = 0;
    for (int i = 0; i < 16; ++i)
{
    const s_saved_film_work_entry &entry = entries[i];
    {
        if (entry.active && !entry.flags[0])
            count++;
}
    }
    return count;
}

static __forceinline void saved_film_work_entry_reset(s_saved_film_work_entry *entry)
{
    for (long word = 0; word < 6; word++)
        entry->words[word] = 0;
    entry->words[0] = -1;
    entry->words[2] = -1;
    entry->words[3] = -1;
}


// @address 0x27ffd0 saved_film_new_work_entry
extern "C" s_saved_film_work_entry *saved_film_new_work_entry(s_saved_film_work_entry *entries, bool flag)
{
    int index = -1;
    if (flag || saved_film_work_entry_count_unflagged(entries) != 6)
        index = saved_film_work_entry_find_free(entries);
    if (index == -1)
        index = saved_film_find_evictable_work_entry(entries);
    s_saved_film_work_entry *entry = &entries[index];
    saved_film_work_entry_reset(entry);
    entries[index].buffer_offset = index * 0x7f0000;
    entries[index].flags[0] = flag;
    entries[index].flags[1] = 1;
    entries[index].flags[2] = 1;
    return entry;
}

// @address 0x280308 saved_film_find_next_work_entry
extern "C" int saved_film_find_next_work_entry(s_saved_film_work_entry *entries, int threshold)
{
    int result = -1;
    int best = 0;
    for (int i = 0; i < 16; ++i)
    {
        s_saved_film_work_entry const &entry = entries[i];
        if (entry.active)
        {
            int value = entry.value;
            if (value > threshold && (result == -1 || value - threshold < best - threshold))
            {
                result = i;
                best = value;
            }
        }
    }
    return result;
}

// @address 0x280418 saved_film_find_evictable_work_entry
extern "C" int saved_film_find_evictable_work_entry(s_saved_film_work_entry *entries)
{
    // match: 0x280418: retain the value-field cursor and reference to preserve native c2 loop anchoring.
    char *row = reinterpret_cast<char *>(&entries[1].value);
    int best = -1;
    int best_value = 0;
    int i = 0;
    do {
        s_saved_film_work_entry *record = (s_saved_film_work_entry *)(row - offsetof(s_saved_film_work_entry, value));
        const long &value = record[0].value;
        if (record[-1].active != 0 && record[-1].flags[0] == 0 && (best == -1 || record[-1].value < best_value)) {
            best_value = record[-1].value;
            best = i;
        }
        if (record[0].active != 0 && record[0].flags[0] == 0 && (best == -1 || value < best_value)) {
            best_value = value;
            best = i + 1;
        }
        if (record[1].active != 0 && record[1].flags[0] == 0 && (best == -1 || record[1].value < best_value)) {
            best_value = record[1].value;
            best = i + 2;
        }
        if (record[2].active != 0 && record[2].flags[0] == 0 && (best == -1 || record[2].value < best_value)) {
            best_value = record[2].value;
            best = i + 3;
        }
        i += 4;
        row += sizeof(s_saved_film_work_entry) * 4;
    } while (i < 16);

    s_saved_film_work_entry *best_record = entries + best;
    // match: 0x280418: retain the byte cursor and zero-offset value load to preserve the native loop anchor.
    row = (char *)entries + 28;
    unsigned int count = 4;
    do {
        if (row[-5] != 0 && ((s_saved_film_work_entry *)(row - sizeof(s_saved_film_work_entry) -
                                                                        offsetof(s_saved_film_work_entry, value)))
                                    ->value < best_record->value)
        {
            row[-7] = 0;
        }
        if (row[19] != 0 && *(long *)row < best_record->value) {
            row[17] = 0;
        }
        if (row[43] != 0 && ((s_saved_film_work_entry *)(row + sizeof(s_saved_film_work_entry) -
                                                                        offsetof(s_saved_film_work_entry, value)))
                                    ->value < best_record->value)
        {
            row[41] = 0;
        }
        if (row[67] != 0 && ((s_saved_film_work_entry *)(row + sizeof(s_saved_film_work_entry) * 2 -
                                                                        offsetof(s_saved_film_work_entry, value)))
                                    ->value < best_record->value)
        {
            row[65] = 0;
        }
        --count;
        row += sizeof(s_saved_film_work_entry) * 4;
    } while (count != 0);

    return best;
}


// @address 0x281610 saved_film_reset_recording_state
extern "C" void saved_film_reset_recording_state(void)
{
    memset(g_saved_film_recording_globals.buffer, 0, sizeof(g_saved_film_recording_globals.buffer));
    g_saved_film_recording_globals.first_tick = -1;
    g_saved_film_recording_globals.last_tick = -1;
    g_saved_film_recording_globals.slot_index_a = -1;
    g_saved_film_recording_globals.slot_index_b = -1;
    g_saved_film_recording_globals.slot_index_c = -1;
    g_saved_film_recording_globals.completion_a.set(0);
    g_saved_film_recording_globals.completion_b.set(0);
    g_saved_film_recording_globals.state = 0;
    g_saved_film_recording_globals.film_name.m_string[0] = 0;
    saved_film_handle_pending_screen_update();
    saved_film_reset_overlapped_task();
}





// @address 0x1e1750 saved_film_handle_start_recording
extern "C" void saved_film_handle_start_recording(void)
{
    // (64 MB program: no films)
}

// @address 0x280698 saved_film_set_snippet_start_tick
extern "C" bool saved_film_set_snippet_start_tick(void)
{
    return false;
}

// @address 0x280770 saved_film_reset_cameras_to_authored
extern "C" bool saved_film_reset_cameras_to_authored(void)
{
    return false;
}

// @address 0x281700 saved_film_get_replay_metadata
// 0x281700
extern "C" void saved_film_get_replay_metadata(s_film_replay_metadata *film_replay_metadata)
{
    s_user_globals *players = player_mapping_globals;
    long player_index = -1;
    long slot = 0;
    do
    {
        if (players->player_indices[slot] != -1)
        {
            player_index = slot;
            break;
        }
        slot = slot + 1;
    } while (slot < 4);

    for (long word_index = 0; word_index < 9; word_index = word_index + 1)
        film_replay_metadata->words[word_index] = 0;
    film_replay_metadata->type = 0;

    if (player_index != -1)
    {
        if (tls_director_globals()->directors[player_index].get_director()->get_type() == 1)
        {
            c_director *controller = tls_director_globals()->directors[player_index].get_director();
            e_camera_mode view_state = controller->get_camera()->get_type();
            long target = controller->get_camera()->get_target();

            long unit_player = -1;
            if (target != -1)
            {
                unit_datum *unit = (unit_datum *)object_try_and_get_and_verify_type(target, 0x1003);
                if (unit != 0)
                {
                    unit_player = unit->unit.player_index;
                    if (unit_player != -1)
                        unit_player = (unsigned short)unit_player;
                }
            }
            film_replay_metadata->player_index = unit_player;

            if (view_state == _camera_mode_first_person)
            {
                film_replay_metadata->type = 1;
                return;
            }

            s_observer_result *camera = &g_observer_globals->blocks[player_index].camera_result;
            film_replay_metadata->type = 2;
            film_replay_metadata->forward = camera->forward;
            film_replay_metadata->position = camera->position;
            if (view_state == _camera_mode_flying)
                film_replay_metadata->following = (bool)(controller->m_camera.m_flags & 1);
        }
    }
}

// @address 0x281890 saved_film_reset_overlapped_task
extern "C" void saved_film_reset_overlapped_task(void)
{
    if (g_saved_film_recording_globals.overlapped_task != 0) {
        overlapped_task_block_until_finished(g_saved_film_recording_globals.overlapped_task);
        g_saved_film_recording_globals.overlapped_task = 0;
    }
}

// @address 0x281a78 saved_film_handle_pending_screen_update
extern "C" void saved_film_handle_pending_screen_update(void)
{
    if (g_saved_film_recording_globals.pending_screen_update != 0) {
        c_gui_screen_widget *screen = g_window_manager.get_screen_by_name(static_cast<e_window_index>(4), 0x100b4);
        if (screen != 0)
            screen->transition_out_with_transition_type(0, _screen_transition_normal);
        g_saved_film_recording_globals.pending_screen_update = 0;
    }
}
// @address 0x283c38 content_catalogue_get_first_item_index
extern "C" int content_catalogue_get_first_item_index(const c_content_catalogue *content_catalogue)
{
    int result = -1;
    internal_critical_section_enter(21);
    if (content_catalogue_has_storage_device(content_catalogue) && content_catalogue_enumeration_is_complete(content_catalogue))
        result = ::data_next_index(content_catalogue->m_data, -1);
    // match: volatile pointer cast preserves memory access order
    _InterlockedDecrement(&g_synch_globals.critical_sections[21].lock_count.value);
    RtlLeaveCriticalSection(&g_synch_globals.critical_sections[21].critical_section);
    return result;
}


// @address 0x1e3058 saved_film_initialize_timer
extern "C" void saved_film_initialize_timer(void)
{
    if (!g_saved_film_timer_globals.timer_active)
    {
        g_saved_film_timer_globals.timer_active = true;
        g_saved_film_timer_globals.timer_start = GetTickCount();
        if (game_is_film_playback_active())
        {
            if (game_in_progress())
                simulation_world_update_views_with_message(simulation_globals_get()->world, 1, -1, -1);
        }
    }
}




// @address 0xa62f8 saved_film_update_storage
bool saved_film_update_storage(c_saved_film *film, const simulation_update *update)
{
    return false;
}

// @address 0xa6230 saved_film_update_recording
void saved_film_update_recording(const simulation_update *update)
{
    if (simulation_globals_get()->recording_film)
    {
        saved_film_dispose();
        simulation_globals_get()->recording_film = false;
    }
}



// @address 0x27e590 ?read_simulation_update@c_saved_film@@QAA_NPBUs_saved_film_update@@PAUsimulation_update@@@Z
bool c_saved_film::read_simulation_update(const s_saved_film_update *update_header, simulation_update *update)
{
    return false;
}

// @address 0x4834a0 ??0c_load_in_progress_screen_message@@QAA@JW4e_controller_index@@W4e_window_index@@JJJJ@Z
// @address 0x484e90 ?user_interface_malloc_tracked@@YAPAXIPBDJ@Z
class c_gui_widget;


// @address 0x211300 saved_film_update_playback_download
extern "C" void saved_film_update_playback_download(s_saved_film_playback *unused)
{
    // (64 MB program: no films)
}


// @address 0x2afe68 saved_film_encode_screenshot_header
extern "C" void saved_film_encode_screenshot_header(char *p0, long p1, e_controller_index p2, long p3, const wchar_t *p4,
                                                    const wchar_t *p5, __int64 p6, long flags)
{
    // (64 MB program: no films)
}





// @address 0x1e1290 saved_film_set_player_remap
extern "C" void saved_film_set_player_remap(bool value)
{
    if (g_saved_film_timer_globals.player_remap_enabled != value) {
        g_saved_film_timer_globals.player_remap_enabled = value;
        if (simulation_starting_up() && game_is_cooperative()) {
            s_user_globals *globals = player_mapping_globals;
            for (long input_user_index = 0; input_user_index < 4; input_user_index++) {
                long player_index = globals->player_indices[input_user_index];
                if (player_index != -1) {
                    players_set_user_unit(input_user_index, -1);
                    globals = player_mapping_globals;
                    globals->player_masks.masks[datum_index_to_absolute_index(player_index)] &= ~(1 << input_user_index);
                    globals->player_indices[input_user_index] = -1;
                    globals->local_player_count--;
                }
            }
            if (game_is_cooperative())
                players_remap_cooperative_users(1);
        }
    }
}



// @address 0x1e1010 saved_film_try_and_get_update_header
extern "C" bool saved_film_try_and_get_update_header(long *output)
{
    return false;
}



// @address 0x27e768 saved_film_new_recording
extern "C" bool saved_film_new_recording(c_saved_film *film, const char *file_path, const s_game_options *options, e_controller_index controller_index)
{
    return false;
}


extern "C" void saved_film_handle_game_state_load()
{
    saved_film_dispose();
}
// The string lookups stay at the call sites: passing a buffer through an inline helper stops the four 1024-wchar locals sharing two stack slots.


// @rdata 0x8202a1a4
static const float k_saved_film_fade_seconds = 4.0f;



// @address 0x8eb38 saved_film_update
extern "C" void saved_film_update(void)
{
    gui_screen_scoreboard_update_coop_message();
}

struct s_map_variant_validation;


// @address 0x27f938 saved_film_load_game_state
extern "C" bool saved_film_load_game_state(long index)
{
    return false;
}

