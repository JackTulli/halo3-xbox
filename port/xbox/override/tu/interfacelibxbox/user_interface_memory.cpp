// interfacelibxbox/user_interface_memory.obj: from the records 0x484d90 0x484da0 0x484da8 0x484e50 0x484e90 0x484f88
// @compiler xdk6130
// @flags /TP /O2 /Oc
#include <xtl.h>
#include "multithreading/synchronization.h"
#include "interface/user_interface_memory.h"
#include "interface/user_interface_memory_allocation.h"
#include "memory/memory_pool.h"
#include "memory/memory_pool_types.h"
#include "memory/physical_memory_allocation.h"
#include "multithreading/synchronization_types.h"
#include "interface/user_interface_memory_globals.h"
#include "memory/memory_pool_inline.h"
#include "cseries/crt_xdk.h"
extern "C" {

// @address 0x119a53d g_user_interface_memory_allocation_failed
bool g_user_interface_memory_allocation_failed;
// @rdata 0x8204e630..0x8204e640
// @address 0x4e630 k_user_interface_memory_pool_name
const char k_user_interface_memory_pool_name[] = "ui memory pool";
// @rdata-end
// @address 0x8c492c g_user_interface_memory_pool
s_memory_pool *g_user_interface_memory_pool;
// @address 0x8c4930 g_user_interface_memory_pool_size
unsigned int g_user_interface_memory_pool_size;
// @address 0x70d3a4 RtlLeaveCriticalSection
}

extern "C" void xbox_tags_log(const char *step, unsigned long a, unsigned long b);
extern "C" int xbox_memory_small(void);
extern "C" void xbox_pager_announce(const char *what, unsigned long size);
extern "C" void xr_game_own_memory(const void *base, unsigned long size);
// the least the pool has had free since it was made, for the console's memory lines (xbox_report_interface)
static unsigned long g_xbox_interface_least_free = 0xffffffff;

// @address 0x7c1b80 ?g_user_interface_memory_allocator@@3Vc_physical_memory_allocation@@A
c_physical_memory_allocation g_user_interface_memory_allocator = c_physical_memory_allocation((memory_stage)4);
namespace {
class c_user_interface_memory_scope
{
public:
    __forceinline c_user_interface_memory_scope() { internal_critical_section_enter(19); }
    __forceinline ~c_user_interface_memory_scope()
    {
        s_critical_section_handle *section = &g_synch_globals.critical_sections[19];
        _InterlockedDecrement(&section->lock_count.value);
        RtlLeaveCriticalSection(&section->critical_section);
    }
};
static __forceinline void user_interface_memory_allocation_failed(unsigned int size, const char *file, long line)
{
    static long reported;
    if (reported < 8) {
        reported++;
        xbox_tags_log("THE UI'S MEMORY POOL IS FULL: bytes asked, the pool's size", size, g_user_interface_memory_pool_size);
    }
    if (!g_user_interface_memory_allocation_failed)
        g_user_interface_memory_allocation_failed = true;
}
}
void *c_user_interface_allocation::allocate(unsigned int size, const char *name)
{
    return user_interface_malloc_tracked(size, 0, 0);
}
void c_user_interface_allocation::deallocate(void *pointer)
{
    user_interface_free(pointer);
}
// @address 0x484da8 user_interface_memory_initialize
extern "C" void user_interface_memory_initialize(e_map_memory_configuration configuration)
{
    bool use_small_pool;
    int pool_size;
    s_memory_pool *pool;
    // The original Xbox (port/xbox/override): 4 MB, not the Xbox 360's 13. The pool comes out of the same memory
    // as the map's resources, and the retail main menu's required resources alone are 42 MB. An allocation the
    // pool cannot make is said in the console's log (user_interface_memory_allocation_failed), which is how the
    // size is to be tuned.
    // (on a console of 64 MB, xbox_memory_small, port/xbox/src/nx_kernel.c: 2.5 MB for the menus and 1 MB in a game. The
    // lobbies hold 0.7 MB, the carnage report over them and a player's details over that 1.5 to 1.75, and the engine does
    // not survive a refusal. The Xbox 360's screens have 3, its 13 less the 10 of k_xbox_custom_bitmap_scratch_size; the
    // menu's map leaves no room for that)
    pool_size = !xbox_memory_small() ? 0x400000 : configuration == 1 ? 0x280000 : 0x100000;
    use_small_pool = (configuration == 4) || (configuration == 5) || (configuration == 6);
    if (use_small_pool) {
#ifdef HALO3_64BIT
        pool_size = 0x100000;
#else
        pool_size = 0x80000;
#endif
    }
    // The original Xbox (port/xbox/src/nx_pager.c): a game's interface pool (not the main menu's, whose screens use it
    // all the time) lives in the pager's block area, paged to the hard disk, where the pager has one
    // (HALO3_XBOX_PAGED_BLOCKS); a game touches little of it.
    if (configuration != 1)
        xbox_pager_announce("the interface pool", (unsigned long)pool_size);
    pool = memory_pool_new(k_user_interface_memory_pool_name, pool_size, 0, (unsigned int *)&g_user_interface_memory_allocator);
    xbox_pager_announce(0, 0);
#if defined(_XBOX) && !defined(__clang__)
    // match: 0x484da8: shared base register with g_user_interface_memory_pool_size (one lis/addi, stw -4 and 0 off it)
    ((s_memory_pool **)&g_user_interface_memory_pool_size)[-1] = pool;
#else
    g_user_interface_memory_pool = pool;
#endif
    g_user_interface_memory_pool_size = pool_size + sizeof(s_memory_pool);
    g_xbox_interface_least_free = pool_size;
    // The original Xbox (port/xbox/render/xr_bitmap.c): what is decoded into this pool is never a map's texture.
    xr_game_own_memory(pool, pool != 0 ? (unsigned long)g_user_interface_memory_pool_size : 0);
    if (pool != 0) {
        pool->reference_tracking_disabled = true;
        pool->allocation_from_anywhere = true;
    }
}
void user_interface_memory_dispose()
{
    if (g_user_interface_memory_pool) {
        xr_game_own_memory(0, 0);
        memory_pool_dispose(g_user_interface_memory_pool);
        g_user_interface_memory_pool = 0;
    }
}
// The original Xbox with 64 MB (xbox_memory_small): the 10 MB the shell asks for at each main-menu map
// (user_interface_initialize_for_new_map: g_gui_custom_bitmap_storage_data.buffer) is the Xbox 360 D3DX's scratch
// for decoding a picture file (gui_custom_bitmap_storage_decode_image lends it to the shell allocator hook while
// D3DXLoadSurfaceFromFileInMemory runs). The port's decoder (port/sdk/d3d/d3dx_image.cpp) takes its memory from the
// heap and never reads it, and the pool (1 MB there) cannot hold it: it is not asked for, and the storage keeps
// buffer 0, as after a refusal. Larger consoles are unchanged: their 4 MB pool refuses it.
static const unsigned int k_xbox_custom_bitmap_scratch_size = 0xa00000;
void *user_interface_malloc_tracked(unsigned int size, const char *file, long line)
{
    if (size == k_xbox_custom_bitmap_scratch_size && xbox_memory_small())
        return 0;
    c_user_interface_memory_scope lock;
    void *pointer;
    if (!memory_pool_block_allocate(g_user_interface_memory_pool, &pointer, size, file, line) &&
        !memory_pool_block_allocate(g_user_interface_memory_pool, &pointer, size, file, line)) {
        user_interface_memory_allocation_failed(size, file, line);
        pointer = 0;
    }
    else if (g_user_interface_memory_pool && (unsigned long)g_user_interface_memory_pool->free_size < g_xbox_interface_least_free)
    {
        // (the log says when the screens hold a quarter of a megabyte more than they ever did: the pool's size is tuned by it)
        static unsigned long said;
        g_xbox_interface_least_free = (unsigned long)g_user_interface_memory_pool->free_size;
        const unsigned long held = g_user_interface_memory_pool_size - g_xbox_interface_least_free;
        if (held >> 18 > said) {
            said = held >> 18;
            xbox_tags_log("the UI's memory pool: bytes held, its size", held, g_user_interface_memory_pool_size);
        }
    }
    return pointer;
}
void user_interface_free(const void *pointer)
{
    c_user_interface_memory_scope lock;
    void **reference = (void **)&pointer;
    memory_pool_block_free(g_user_interface_memory_pool, reference);
}

// The original Xbox: for the console's memory lines (port/xbox/src/nx_kernel.c xbox_game_memory_report)
extern "C" void xbox_report_interface(void)
{
    if (g_user_interface_memory_pool)
        xbox_tags_log("memory: the interface's pool: the least it has had free, its size", g_xbox_interface_least_free,
            g_user_interface_memory_pool_size);
}
