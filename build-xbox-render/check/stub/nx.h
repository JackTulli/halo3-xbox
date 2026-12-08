#ifndef STUB_NX_H
#define STUB_NX_H
extern unsigned long *nx_gpu_put;
unsigned long *nx_gpu_reserve(unsigned long dwords);
void nx_gpu_end(unsigned long *end);
void *nx_physical_alloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect);
#endif
