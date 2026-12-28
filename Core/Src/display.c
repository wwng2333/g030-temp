#include "display.h"
#include "main.h"

/* U4、U5 按电路连接编码。bit0 到 bit7 对应 QA 到 QH，即 A、E、D、DP、C、G、B、F。
 * 字形表下标为数字 0～9，置 1 表示要点亮的段。例如 1 仅点亮 B 和 C。 */
enum { A=1, E=2, D=4, DP=8, C=16, G=32, B=64, F=128 };
static const uint8_t digits[] = {
  A|B|C|D|E|F, B|C, A|B|D|E|G, A|B|C|D|G, B|C|F|G,
  A|C|D|F|G, A|C|D|E|F|G, A|B|C, A|B|C|D|E|F|G, A|B|C|D|F|G
};

typedef struct {
  GPIO_TypeDef *data_port;
  uint16_t data, latch, clock; /* 依次为 SER、RCLK、SRCLK 引脚掩码，后两者均在 GPIOA。 */
} ShiftRegister;

/* 三片 74HC595 各用一组信号。U4 管温度段选，U5 管湿度段选，U6 共用位选。 */
static const ShiftRegister segments[2] = {
  {GPIOB, GPIO_PIN_2, GPIO_PIN_8, GPIO_PIN_9},
  {GPIOA, GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2}
};
static const ShiftRegister select_reg = {GPIOA, GPIO_PIN_3, GPIO_PIN_4, GPIO_PIN_5};
/* 扫描顺序为温度左中右、湿度左中右，U6 分别使用 QA、QE、QF 和 QB、QC、QD。
 * QG 接 SIG_TEST，保持低电平。QH 未使用。 */
static const uint8_t selects[] = {1, 16, 32, 2, 4, 8};
/* 共阴时位选低有效、段选高有效，共阳时相反。与全灭掩码异或即可切换极性。 */
#define DIG_OFF (DISPLAY_COMMON_ANODE ? 0U : 0x3FU)
#define SEG_OFF (DISPLAY_COMMON_ANODE ? 0xFFU : 0U)

/* 主循环写 pending 和 brightness，中断在每帧开始时取副本。
 * volatile 保证读取共享变量，六个字节的一致性由 publish 的临界区保证。 */
static volatile uint8_t pending[6];
static volatile uint32_t brightness = 100U;
#define SLOT_US 1000U

void Display_SetBrightness(uint32_t percent)
{
  brightness = percent > 100U ? 100U : percent;
}

/* 从 bit7 开始发送。每个 SRCLK 上升沿移入一位，最先发送的位最终到 QH。
 * 8 位移完再给 RCLK 上升沿，一次更新输出，避免移位过程显示在数码管上。 */
static void shift(const ShiftRegister *reg, uint8_t value)
{
  for (unsigned mask = 0x80; mask; mask >>= 1) {
    /* BSRR 低 16 位写 1 置高，高 16 位写 1 清低。BRR 写 1 也可清低。
     * 只操作目标引脚。NOP 为数据建立和时钟高电平留出时间。 */
    reg->data_port->BSRR = (value & mask) ? reg->data : ((uint32_t)reg->data << 16);
    __NOP(); __NOP();
    GPIOA->BSRR = reg->clock;
    __NOP(); __NOP(); __NOP();
    GPIOA->BRR = reg->clock;
  }
  __NOP(); __NOP();
  GPIOA->BSRR = reg->latch;
  __NOP(); __NOP(); __NOP();
  GPIOA->BRR = reg->latch;
}

/* 将十分之一单位的输入转为三位段码。负号占一位，DP 附在中间一位。
 * 253 显示 25.3，-35 显示 -3.5，-126 舍入为 -13，1000 显示 100。
 * 无法容纳的结果显示三个横杠，避免访问超出范围的数字表下标。 */
static void format(uint8_t *out, int32_t x)
{
  unsigned magnitude = (unsigned)(x < 0 ? -x : x);
  unsigned decimal = magnitude < (x < 0 ? 100U : 1000U);
  unsigned n = decimal ? magnitude : (magnitude + 5U) / 10U;
  if (n > (x < 0 ? 99U : 999U)) {
    out[0] = out[1] = out[2] = G;
    return;
  }
  out[0] = x < 0 ? G : (n >= 100 ? digits[n / 100] : 0);
  out[1] = digits[n / 10 % 10] | (decimal ? DP : 0);
  out[2] = digits[n % 10];
}

/* 先在局部数组排好六位，再短暂屏蔽中断复制到待显示区，避免半帧更新。
 * 恢复原 PRIMASK，防止调用前已关闭的中断被误开启。 */
static void publish(const uint8_t *frame)
{
  uint32_t saved = __get_PRIMASK();
  __disable_irq();
  for (unsigned i = 0; i < 6; ++i) pending[i] = frame[i];
  __set_PRIMASK(saved);
}

void Display_Write(int16_t temperature10, uint16_t humidity10)
{
  uint8_t frame[6];
  format(frame, temperature10);
  format(frame + 3, humidity10);
  publish(frame);
}

void Display_Error(void)
{
  /* 只点亮中间的 G 段，六位均显示横杠。 */
  static const uint8_t error[] = {G,G,G,G,G,G};
  publish(error);
}

void Display_Init(void)
{
  /* 先关所有位，再清两组段选，最后准备首帧并启动定时器。 */
  shift(&select_reg, DIG_OFF);
  shift(&segments[0], SEG_OFF);
  shift(&segments[1], SEG_OFF);
  Display_Error();

  /* 当前 APB 分频为 1，TIM3 时钟等于 PCLK1。64 MHz 下 PSC=63，计数步长为 1 μs。
   * ARR=999，计数 0～999 后溢出，每 1 ms 换一位，六位一帧约 166.7 Hz。
   * CH1 只产生比较事件，实际位选由 U6 输出，无需配置定时器复用引脚。 */
  __HAL_RCC_TIM3_CLK_ENABLE();
  __HAL_RCC_TIM3_FORCE_RESET();
  __HAL_RCC_TIM3_RELEASE_RESET();
  TIM3->PSC = HAL_RCC_GetPCLK1Freq() / 1000000U - 1U;
  TIM3->ARR = SLOT_US - 1U;
  TIM3->CCR1 = SLOT_US;
  /* 产生更新事件装载预分频值，再清标志，避免初始化触发多余中断。 */
  TIM3->EGR = TIM_EGR_UG;
  TIM3->SR = 0;
  TIM3->DIER = TIM_DIER_UIE | TIM_DIER_CC1IE;
  HAL_NVIC_SetPriority(TIM3_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(TIM3_IRQn);
  TIM3->CR1 = TIM_CR1_CEN;
}

void Display_TimerIRQ(void)
{
  static uint8_t frame[6], pos;
  static uint32_t duty;
  uint32_t flags = TIM3->SR;
  if (flags & TIM_SR_UIF) {
    /* 更新事件优先。先把比较点移出本周期计数范围，再写 0 清除更新和比较标志。
     * 先关上一位，再改段码，避免新字形短暂出现在上一位。 */
    TIM3->CCR1 = SLOT_US;
    TIM3->SR = ~(TIM_SR_UIF | TIM_SR_CC1IF);
    shift(&select_reg, DIG_OFF);
    /* 只在第 0 位取新数据，同一帧的六位共用同一组读数与亮度。 */
    if (pos == 0) {
      duty = brightness;
      for (unsigned i = 0; i < 6; ++i) frame[i] = pending[i];
    }
    /* 0% 保持全灭。pos / 3 选择段驱动，随后只开启当前位。
     * 100% 保持到下次换位，其余亮度由比较中断提前关断。 */
    if (duty != 0U) {
      shift(&segments[pos / 3], frame[pos] ^ SEG_OFF);
      shift(&select_reg, selects[pos] ^ DIG_OFF);
      if (duty < 100U) {
        /* 锁存位选后读取 CNT，按本周期剩余时间计算关断点。
         * 例如已用 20 μs，50% 时比较点为 20 + 980 × 50 / 100 = 510 μs。
         * 实际导通时间还受中断响应和移位耗时影响。 */
        uint32_t start = TIM3->CNT;
        uint32_t end = start + (SLOT_US - start) * duty / 100U;
        TIM3->CCR1 = end;
        if (TIM3->CNT >= end || (TIM3->SR & TIM_SR_UIF)) {
          shift(&select_reg, DIG_OFF); /* 已错过比较点或已经溢出，立即消隐。 */
        }
      }
    }
    if (++pos == 6) pos = 0;
  } else if (flags & TIM_SR_CC1IF) {
    /* 比较事件只关闭位选；推进扫描位置由更新事件负责。 */
    TIM3->SR = ~TIM_SR_CC1IF;
    shift(&select_reg, DIG_OFF);
  }
}
