#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

/* 两组数码管共用极性配置。0 为共阴，1 为共阳，段选和位选同时切换。 */
#define DISPLAY_COMMON_ANODE 0

/* 在系统时钟和 GPIO 初始化后调用一次。驱动独占 TIM3，初始画面为横杠。 */
void Display_Init(void);

/* 接收 AHT30_Read 的十分之一单位结果。前 3 位显示温度，后 3 位显示湿度。 */
void Display_Write(int16_t temperature10, uint16_t humidity10);

/* 提交六个横杠，下一次 Display_Write 可恢复正常显示。 */
void Display_Error(void);

/* 两组亮度在下一帧同步更新。0 只熄屏，100 及以上用满每位可用的扫描时间。 */
void Display_SetBrightness(uint32_t percent);

/* 仅由 TIM3_IRQHandler 调用，主循环无需手动刷新。 */
void Display_TimerIRQ(void);

#endif
