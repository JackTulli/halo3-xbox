/*
XBOX_MEMORY.H

The console's memory plan (port/xbox/PLAN.md). Halo 3 keeps almost everything
in one physical pool (tu/blamlibxbox/physical_memory_map.cpp) and reaches it
through the 360's window: address = 0xA0000000 | pool address
(physical_memory_map_types.h). Every map's tag data is prelinked to the top
of that window: it ends at 0xBFC00000 (cache_file_header_verify checks
tag_memory_base + total_tags_size against g_cache_tag_memory_end), and the
tags hold absolute pointers to themselves everywhere, Havok objects and
shader microcode included.

So the console keeps the 360's addresses, as upstream's PC build does with
its file mapping: the pool is a contiguous block of real memory, placed
wherever the kernel has room, and mapped with page tables of the console
layer's own at the top of the window, [XBOX_WINDOW_END - size, XBOX_WINDOW_END)
(port/xbox/src/nx_kernel.c reserve_pool). The game's shell is told pool
addresses (XBOX_GAME_POOL_END - size .. XBOX_GAME_POOL_END) whose window
addresses those are (port/xbox/override/tu/blamlibxbox/shell_xenon.cpp).
Retail maps then load as they are; the GPU is given the block's real
physical addresses (xbox_pool_physical_address).
*/

#ifndef XBOX_MEMORY_H
#define XBOX_MEMORY_H

/* the 360's window: the pool's top end, where every map's tags end */
#define XBOX_WINDOW_BASE 0xA0000000UL
#define XBOX_WINDOW_END 0xBFC00000UL
#define XBOX_GAME_POOL_END (XBOX_WINDOW_END - XBOX_WINDOW_BASE)
/* the memory left to everything else: the CPU heap, thread stacks, pbkit's
frame buffers and push buffer, USB and network buffers, sound, and what the
game takes outside its pool (vertex and index buffers, its own textures).
Measured on the ninth test disc: the GPU's buffers 5.4 MB, the game's
vertex buffers and textures 2 MB by the first frame, thread stacks 1.3 MB;
10 MB was all gone before the menu loaded. With 16 MB left out, 8 MB was
still free when the game carved its pool, which then was too small: 12 MB. */
#define XBOX_POOL_FREE_MARGIN 0x00C00000UL
/* the same on a console of 64 MB with its cuts (xbox_memory_small, port/xbox/src/nx_kernel.c): two frame buffers
instead of three and the text screen as the depth buffer are 2.4 MB less to leave out, and the tags' conversion
keeps its tables in the pool. 10.375 MB: with the main menu up on the rig about 9.5 MB of it are in use
(port/xbox/SMALL_CONSOLE.md). */
#define XBOX_POOL_FREE_MARGIN_SMALL 0x00A60000UL
/* and what the game touches again of its zeroed data given back at start-up (nx_demand.c): 4.8 MB of its 7.2 MB in a
fight on Last Resort, and some more (HALO3_XBOX_DEMAND_KB); the kernel has over 1 MB free beside it. The rest is the
pager's: 1.2 MB more frames there when this was 6 MB, and in the emulator's fight 3 to 18 of about 38 seconds spent
reading, where it was 20 to 28. */
#define XBOX_DEMAND_AGAIN 0x00580000UL
/* the same on a console of 128 MB (build 99) */
#define XBOX_DEMAND_AGAIN_LARGE 0x00800000UL
/* The pool of a console of 64 MB without that growth: what the converted maps are fitted to, to the last 64 KB (Last
Resort's textures and meshes). The growth is the pager's, and the rest is never less than this: a program 36 KB larger
made it 64 KB less (build 100, before its release), and Last Resort did not fit. */
#define XBOX_POOL_SMALL_BASE 0x02180000UL
/* smaller than this and the game cannot start */
#define XBOX_POOL_MINIMUM 0x01000000UL
/* the game's stages round to 64 KB; the pool's size is tried in 1 MB steps */
#define XBOX_POOL_GRANULE 0x00010000UL
#define XBOX_POOL_STEP 0x00100000UL
/* the low 64 MB the GPU's DMA windows span (pbkit's MAXRAM) */
#define XBOX_PHYSICAL_HIGHEST 0x03FFAFFFUL

#endif
