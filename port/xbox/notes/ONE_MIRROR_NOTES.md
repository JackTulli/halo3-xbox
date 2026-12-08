# One mirror for the shared game state (not in the build)

`game_state.one-mirror.cpp.txt` in this folder is tu/blamlibxbox/game_state.cpp with the shared region's second
mirror left out (the buffer 4 MB shorter: 0xff0000 - 0x400000, section 5 and its add_mirror not made).

Tried 2026-11-30 on the rig:

- the page cache gains the 4 MB (main menu: 45.4 -> 49.5 MB);
- the main menu's frame goes from about 35 ms to 75-140 ms;
- no better when c_restricted_memory::mirror_contents waits for the mirror's lock (`section->lock()`) instead of
  trying it (`try_and_lock()`): 250 ms and more.

Why, as far as it was followed: the port's render thread (port/probe/tu/graphicslibxbox/rasterizer_main.cpp)
sleeps on a wake event for up to 66 ms and is woken by the main thread's publish
(rasterizer_main_wake_render_thread; the main thread in turn waits for the render thread to claim the mirror,
rasterizer_main_wait_for_mirror_claim). With one mirror a publish can only happen between the render thread's
frames, and the two waits then fall into step badly. (The Xbox 360's own header spins in
wait_for_available_mirror; the port's header, port/probe/include/cache/restricted_memory.h, is the one compiled.)

To do it properly the hand-off itself has to change: publish, wake, the render thread draws and signals its
frame's end, the main thread publishes again at once. Not a constant. Worth 4 MB of the pool.
