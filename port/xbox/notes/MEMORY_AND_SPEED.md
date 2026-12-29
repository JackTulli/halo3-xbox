# The game's own work: builds 98 to 110

What the game's code does with less processor time than it did, for whoever changes it next. A line in `halo3-xbox.txt`
turns each part off. The figures in the sections are from the emulator (xemu), against the build before. What the program and
the maps need in memory, and the renderer, are in [SMALL_CONSOLE.md](../SMALL_CONSOLE.md).

All of it together, in the campaign on 64 MB, in the emulator, standing at the same places with the builds before and after:
a tick of the game takes 14.1 ms instead of 20.0 in The Covenant and 13.6 instead of 23.4 in The Ark.

## Work whose result nothing read (build 100)

- `render_cameras.cpp`: the display's curved shape was solved again for every widget; the last four are kept.
- `light_volumes.cpp`, `matrix_math.cpp`: the visibility test stops at the first plane that rules an object out; the
  matrix product by an orientation is in SSE. Compared over six million products: no bit different.

## The campaign's big fights (build 102) - `nx_pace.c`, `objects.cpp`, `actors.cpp`, `hkPoweredChainSolverUtil.cpp`

A frame costs its game steps (30 a second) and one drawing. At 15 frames a second nearly all the time goes into the steps,
so that is where most of this is. It works in campaign levels only, and a line in `halo3-xbox.txt` turns each part off.

- Vehicles farther than about 40 m move their wings, wheels and turrets in small steps (`HALO3_XBOX_VEHICLE_POSES=0`: every
  step). Hands far off are not fitted to the weapon at every step (`HALO3_XBOX_FAR_HANDS=0`).
- Pilots and drivers farther than about 40 m, and scripted people farther than 60 m, decide every second step
  (`HALO3_XBOX_AI_DRIVERS=1`, `HALO3_XBOX_AI_SCRIPTED=0`).
- Limp and carried bodies: Halo lets one joint motor past its strength go at a time and factors the whole chain again for
  each. Now all of them go at once, with one look a pass (`HALO3_XBOX_CHAIN_PASSES=0`: Halo's way). Their 6x6 matrices
  are worked out in SSE, with the same bits.
- The governor (`HALO3_XBOX_GOVERNOR=0`: off): while the game stays under about 22 frames a second, first people farther away
  think less often, then the distances above shrink, then small plants, props and detailed models give way nearer to the
  viewer, by up to 30%. It goes back when the game is fast again, and does nothing in cinematics.

Measured in the emulator, at the same place in the same fight, against build 101: a step takes 6 to 32% less, a whole frame
5 to 24% less. Nothing has been measured on a console.

## Theater, and the first person (build 104) - `saved_film.cpp`, `first_person_weapons.cpp`

- Theater is out. Every match started from a lobby recorded a film: each step of the game was encoded and written to the
  hard disk, for a menu this port could not play back. The recorder, its buffers and the menu entries are gone.
- The first person's node matrices are built only for the step of the game the next picture shows (`nx_ticks_left`): when
  several steps run between two pictures the ones between were thrown away.
