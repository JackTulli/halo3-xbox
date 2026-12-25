// port/sdk/runtime/port_abi.h: x86_64 Linux calling-convention bridge between the game/SDK objects
// (compiled with --target=x86_64-pc-windows-msvc-elf, Win64 ms_abi) and the Linux host runtime/data/gpu objects
// (compiled with x86_64-linux-gnu, SysV AMD64 ABI). On i686 and Windows, both sides already share one ABI.
#ifndef PORT_ABI_H
#define PORT_ABI_H

#if defined(__x86_64__) && !defined(_WIN32)
#define PORT_MS_ABI __attribute__((ms_abi))
#define PORT_SYSV_ABI __attribute__((sysv_abi))
#else
#define PORT_MS_ABI
#define PORT_SYSV_ABI
#endif

// (build 102) The console has one processor. A busy wait of a thread above the lock holder's priority keeps the holder
// from ever running again: the game stopped for good in The Covenant (xex_crypt.c). So these waits sleep (nx_kernel.c).
#ifdef PORT_XBOX
#ifdef __cplusplus
extern "C" void nx_spin_wait(unsigned long every);
#else
extern void nx_spin_wait(unsigned long every);
#endif
#define __builtin_ia32_pause() nx_spin_wait(8)
#endif

#endif
