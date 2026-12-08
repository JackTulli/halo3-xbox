#ifndef RASTERIZER_GPU_ADDRESS_H
#define RASTERIZER_GPU_ADDRESS_H

#include <xtl.h>

// Xenon GPU address mappings: physical aperture and cached read-only CPU alias.
// The bodies are the XDK converters from d3d9gpu.h (via <xtl.h>); Bungie's
// read_lock calls GPU_CONVERT_CPU_TO_CPU_CACHED_READONLY_ADDRESS directly
// (March rasterizer\rasterizer_geometry.cpp:101 assert). The DWORD-domain
// parameter is carried through UINT_PTR, the XDK's own pointer-sized carrier,
// so no address arithmetic happens in integers here.
static __forceinline unsigned long rasterizer_gpu_cpu_to_physical(unsigned long address)
{
    return GPU_CONVERT_CPU_TO_GPU_ADDRESS((const void *)(UINT_PTR)address);
}
// The original Xbox (port/xbox/override): the Xbox 360's cached read-only view of physical memory is a second
// window at 0xC0000000, which on this console is the kernel's own address space (its page tables, its thread
// stacks). The pool has one window here, at the 360's 0xA0000000 addresses, and it is ordinary cached memory: a
// read goes through it.
static __forceinline const void *rasterizer_gpu_physical_to_cached_readonly(unsigned long address)
{
    return (const void *)(UINT_PTR)(address + GPU_CPU_VIRTUAL_ADDRESS);
}
static __forceinline const void *rasterizer_gpu_cpu_to_cached_readonly(unsigned long address)
{
    return rasterizer_gpu_physical_to_cached_readonly(rasterizer_gpu_cpu_to_physical(address));
}
#endif
