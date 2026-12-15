/*
NX_STRING.C

The block memory functions, a word at a time.

nxdk's C library (PDCLib) copies, fills, moves and compares memory one
byte per loop pass, and it was built without optimisation: some fifteen
instructions a byte, each byte a load and a store through the emulator's
software memory unit. The game, the graphics device, the mixer and nxdk's
own network and USB stacks all go through these, so they are defined
here, where the linker finds them before the library: the Pentium III's
string instructions move four bytes a step (rep movsl and rep stosl,
which its microcode runs at a word or more a cycle once the destination
is aligned), and memcmp compares four bytes at a time until they differ.

The direction flag is clear on entry, as the calling convention requires;
memmove sets it only inside the one block that copies backwards, and
clears it again there.
*/

#include <stddef.h>
#include <stdint.h>

typedef uint32_t __attribute__((__may_alias__, __aligned__(1))) unaligned_word;

void *memcpy(void *destination, const void *source, size_t size)
{
	void *to = destination;
	const void *from = source;

	/* a few bytes (most of the game's copies: vectors, small structures):
	plain moves, which cost less than the string instructions' start-up
	(the compiler makes no call of these loops: -fno-builtin) */
	if (size < 16)
	{
		unsigned char *d = destination;
		const unsigned char *s = source;

		for (; size >= 4; size -= 4, d += 4, s += 4)
			*(unaligned_word *)d = *(const unaligned_word *)s;
		for (; size; size--)
			*d++ = *s++;
		return destination;
	}
	/* A large block: 64 bytes a pass through four vector registers, the
	destination aligned. The game copies megabytes a frame (its render
	thread's copy of the game state), and an emulator runs the string
	instructions one element at a time: this is a tenth of the passes. Only
	in a thread's own context: the kernel does not keep the vector registers
	for interrupt and deferred-call code, which copies through here too (the
	interrupt level is the byte at 0x24 of the processor's record). */
	if (size >= 512)
	{
		unsigned char level;

		__asm__ __volatile__("movb %%fs:0x24, %0" : "=q"(level));
		if (level == 0)
		{
			size_t head = (0u - (uintptr_t)to) & 15, blocks;

			size -= head;
			__asm__ __volatile__("rep movsb" : "+D"(to), "+S"(from), "+c"(head) : : "memory");
			blocks = size >> 6;
			size &= 63;
			__asm__ __volatile__(
				"1:\n\t"
				"movups (%1), %%xmm0\n\t"
				"movups 16(%1), %%xmm1\n\t"
				"movups 32(%1), %%xmm2\n\t"
				"movups 48(%1), %%xmm3\n\t"
				"movaps %%xmm0, (%0)\n\t"
				"movaps %%xmm1, 16(%0)\n\t"
				"movaps %%xmm2, 32(%0)\n\t"
				"movaps %%xmm3, 48(%0)\n\t"
				"addl $64, %1\n\t"
				"addl $64, %0\n\t"
				"decl %2\n\t"
				"jnz 1b\n\t"
				: "+r"(to), "+r"(from), "+r"(blocks) : : "xmm0", "xmm1", "xmm2", "xmm3", "memory", "cc");
		}
	}
	if (size >= 16)
	{
		/* bytes up to an aligned destination, then words */
		size_t head = (0u - (uintptr_t)to) & 3;
		size_t words;

		size -= head;
		words = size >> 2;
		size &= 3;
		__asm__ __volatile__("rep movsb" : "+D"(to), "+S"(from), "+c"(head) : : "memory");
		__asm__ __volatile__("rep movsl" : "+D"(to), "+S"(from), "+c"(words) : : "memory");
	}
	__asm__ __volatile__("rep movsb" : "+D"(to), "+S"(from), "+c"(size) : : "memory");
	return destination;
}

void *memmove(void *destination, const void *source, size_t size)
{
	unsigned char *to = destination;
	const unsigned char *from = source;

	if (to == from || size == 0)
		return destination;
	if (to < from || to >= from + size)
		return memcpy(destination, source, size);
	/* the destination overlaps the source from above: backwards, the odd
	bytes at the end first, then words down to the start */
	{
		unsigned char *last_to = to + size - 1;
		const unsigned char *last_from = from + size - 1;
		size_t tail = size & 3;
		size_t words = size >> 2;

		__asm__ __volatile__(
			"std\n\t"
			"rep movsb\n\t"
			"subl $3, %%esi\n\t"
			"subl $3, %%edi\n\t"
			"movl %3, %%ecx\n\t"
			"rep movsl\n\t"
			"cld"
			: "+D"(last_to), "+S"(last_from), "+c"(tail)
			: "r"(words)
			: "memory", "cc");
	}
	return destination;
}

void *memset(void *destination, int value, size_t size)
{
	void *to = destination;
	uint32_t pattern = (uint32_t)(unsigned char)value * 0x01010101u;

	if (size < 16)
	{
		unsigned char *d = destination;

		for (; size >= 4; size -= 4, d += 4)
			*(unaligned_word *)d = pattern;
		for (; size; size--)
			*d++ = (unsigned char)pattern;
		return destination;
	}
	/* a large block: 64 bytes a pass, as memcpy's (and under its condition) */
	if (size >= 512)
	{
		unsigned char level;

		__asm__ __volatile__("movb %%fs:0x24, %0" : "=q"(level));
		if (level == 0)
		{
			size_t head = (0u - (uintptr_t)to) & 15, blocks;
			uint32_t four[4];

			four[0] = four[1] = four[2] = four[3] = pattern;
			size -= head;
			__asm__ __volatile__("rep stosb" : "+D"(to), "+c"(head) : "a"(pattern) : "memory");
			blocks = size >> 6;
			size &= 63;
			__asm__ __volatile__(
				"movups (%2), %%xmm0\n\t"
				"1:\n\t"
				"movaps %%xmm0, (%0)\n\t"
				"movaps %%xmm0, 16(%0)\n\t"
				"movaps %%xmm0, 32(%0)\n\t"
				"movaps %%xmm0, 48(%0)\n\t"
				"addl $64, %0\n\t"
				"decl %1\n\t"
				"jnz 1b\n\t"
				: "+r"(to), "+r"(blocks) : "r"(four), "m"(four) : "xmm0", "memory", "cc");
		}
	}
	if (size >= 16)
	{
		size_t head = (0u - (uintptr_t)to) & 3;
		size_t words;

		size -= head;
		words = size >> 2;
		size &= 3;
		__asm__ __volatile__("rep stosb" : "+D"(to), "+c"(head) : "a"(pattern) : "memory");
		__asm__ __volatile__("rep stosl" : "+D"(to), "+c"(words) : "a"(pattern) : "memory");
	}
	__asm__ __volatile__("rep stosb" : "+D"(to), "+c"(size) : "a"(pattern) : "memory");
	return destination;
}

int memcmp(const void *first, const void *second, size_t size)
{
	const unsigned char *a = first;
	const unsigned char *b = second;

	while (size >= 4 && *(const unaligned_word *)a == *(const unaligned_word *)b)
	{
		a += 4;
		b += 4;
		size -= 4;
	}
	for (; size; size--, a++, b++)
	{
		if (*a != *b)
			return *a - *b;
	}
	return 0;
}

/* strncpy: the string's bytes up to its end or the size, and zeros to the
size, as PDCLib's (which moves a byte per loop pass, the zeros too: the game
copies names into fixed buffers of a few hundred bytes every frame) */
char *strncpy(char *restrict destination, const char *restrict source, size_t size)
{
	size_t length = 0;

	while (length < size && source[length])
		length++;
	memcpy(destination, source, length);
	if (length < size)
		memset(destination + length, 0, size - length);
	return destination;
}

/* qsort: nxdk's (PDCLib's, after Raymond Gardner's), step for step, so that
elements that compare equal end in the same order as before; only its swap
of two elements, which PDCLib does a byte per loop pass, moves words when the
elements are whole words apart and aligned (the game's sorts are of indices,
pointers and structures of words). */
static void swap_elements(char *i, char *j, size_t size)
{
	if (!(((uintptr_t)i | (uintptr_t)j | size) & 3))
	{
		uint32_t *a = (uint32_t *)i, *b = (uint32_t *)j, t;

		for (size >>= 2; size; size--, a++, b++)
		{
			t = *a;
			*a = *b;
			*b = t;
		}
		return;
	}
	/* (PDCLib's loop: a zero size swaps one byte) */
	do
	{
		const char t = *i;

		*i++ = *j;
		*j++ = t;
	} while (--size);
}

void qsort(void *base, size_t nmemb, size_t size, int (*compar)(const void *, const void *))
{
	char *i, *j;
	const size_t thresh = 7 * size;
	char *base_ = (char *)base;
	char *limit = base_ + nmemb * size;
	/* (fast78) not zeroed: a pair is read (stackptr != stack) only after it was pushed */
	char *stack[64] __attribute__((uninitialized)), **stackptr = stack;

	for (;;)
	{
		if ((size_t)(limit - base_) > thresh)
		{
			i = base_ + size;
			j = limit - size;
			swap_elements((((size_t)(limit - base_) / size) / 2) * size + base_, base_, size);
			if (compar(i, j) > 0)
				swap_elements(i, j, size);
			if (compar(base_, j) > 0)
				swap_elements(base_, j, size);
			if (compar(i, base_) > 0)
				swap_elements(i, base_, size);
			for (;;)
			{
				/* (qsort_bounds.py) both scans bounded, as MSVC's are: an inconsistent comparison (the AI's prop sort
				answers "after" for equal weights, even for an element against itself) gives no sentinels */
				do
					i += size;
				while (i < limit && compar(i, base_) < 0);
				do
					j -= size;
				while (j > base_ && compar(j, base_) > 0);
				if (i > j)
					break;
				swap_elements(i, j, size);
			}
			swap_elements(base_, j, size);
			if (j - base_ > limit - i)
			{
				stackptr[0] = base_;
				stackptr[1] = j;
				stackptr += 2;
				base_ = i;
			}
			else
			{
				stackptr[0] = i;
				stackptr[1] = limit;
				stackptr += 2;
				limit = j;
			}
		}
		else
		{
			for (j = base_, i = j + size; i < limit; j = i, i += size)
			{
				for (; compar(j, j + size) > 0; j -= size)
				{
					swap_elements(j, j + size, size);
					if (j == base_)
						break;
				}
			}
			if (stackptr != stack)
			{
				stackptr -= 2;
				base_ = stackptr[0];
				limit = stackptr[1];
			}
			else
				break;
		}
	}
}
