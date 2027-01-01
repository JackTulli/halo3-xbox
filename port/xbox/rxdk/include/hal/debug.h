#ifndef HALO3_RXDK_HAL_DEBUG_H
#define HALO3_RXDK_HAL_DEBUG_H

#ifdef __cplusplus
extern "C" {
#endif

void debugClearScreen(void);
void debugPrint(const char *fmt, ...);
/* the lines at the bottom of the screen the text leaves alone, and its font: the glyphs of 32 to 126, 8x16, a row a byte,
the lowest bit on the left (NULL: the small built-in one). What is on the screen is drawn again */
void debugLayout(int bottom, const unsigned char (*font)[16]);

#ifdef __cplusplus
}
#endif

#endif
