#!/bin/bash
# port/xbox/render/check/run.sh: builds and runs mesh_check.c, a check of the mesh path's arithmetic on the build
# machine (no GPU, no console, no emulator). Run from anywhere, on the machine that has the build image:
#   port/xbox/render/check/run.sh
# It compiles the real xr_mesh.c and xr_test.c for the host inside localhost/halo3-xbox-build, with "long" made 32
# bits as on the console (so the system's own headers are replaced by a few stubs written below), and writes its
# objects to build-xbox-render/check, never into the project's build folders.
repository=$(cd "$(dirname "$0")/../../../.." && pwd)
docker run --rm -v "$repository":/src -w /src localhost/halo3-xbox-build bash -c '
set -e
out=/src/build-xbox-render/check
render=/src/port/xbox/render
rm -rf $out && mkdir -p $out/stub/xboxkrnl
cd $out
cat > stub/string.h <<EOF
#ifndef STUB_STRING_H
#define STUB_STRING_H
typedef __typeof__(sizeof(0)) size_t;
#define NULL ((void *)0)
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
#endif
EOF
cat > stub/stdio.h <<EOF
#ifndef STUB_STDIO_H
#define STUB_STDIO_H
#include <string.h>
int printf(const char *, ...);
int snprintf(char *, size_t, const char *, ...);
#endif
EOF
cat > stub/nx.h <<EOF
#ifndef STUB_NX_H
#define STUB_NX_H
extern unsigned long *nx_gpu_put;
unsigned long *nx_gpu_reserve(unsigned long dwords);
void nx_gpu_end(unsigned long *end);
void *nx_physical_alloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect);
#endif
EOF
echo "#define PAGE_READWRITE 4" > stub/windows.h
: > stub/xboxkrnl/xboxkrnl.h
# (the host C library prints a long as 64 bits: the check prints its 32-bit ones as plain integers)
sed -e "s/%lu/%u/g" -e "s/%ld/%d/g" $render/check/mesh_check.c > mesh_check_host.c
FLAGS="-O1 -Dlong=int -nostdinc -fno-builtin -Istub -I$render -Wall -Wno-unused-parameter -Wno-format"
clang $FLAGS -c $render/xr_mesh.c -o xr_mesh.o
clang $FLAGS -Dxr_mesh_draw=check_mesh_draw -c $render/xr_test.c -o xr_test.o
clang $FLAGS -c mesh_check_host.c -o mesh_check.o
clang mesh_check.o xr_mesh.o xr_test.o -lm -o mesh_check
chmod -R a+rw $out
./mesh_check
'
status=$?
echo "exit $status"
exit $status
