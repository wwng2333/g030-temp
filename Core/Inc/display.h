#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

/* 0 = common cathode, 1 = common anode (both modules). */
#define DISPLAY_COMMON_ANODE 0

void Display_Init(void);
void Display_Write(int16_t temperature10, uint16_t humidity10);
void Display_Error(void);
/* Both displays, 0 = off, 100 = full scan duty. Applied next frame. */
void Display_SetBrightness(uint32_t percent);
void Display_TimerIRQ(void);

#endif
