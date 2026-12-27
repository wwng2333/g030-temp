#include "display.h"
#include "main.h"

/* U4/U5 outputs QA..QH = A E D DP C G B F. */
enum { A=1, E=2, D=4, DP=8, C=16, G=32, B=64, F=128 };
static const uint8_t digits[] = {
  A|B|C|D|E|F, B|C, A|B|D|E|G, A|B|C|D|G, B|C|F|G,
  A|C|D|F|G, A|C|D|E|F|G, A|B|C, A|B|C|D|E|F|G, A|B|C|D|F|G
};

typedef struct {
  GPIO_TypeDef *data_port;
  uint16_t data, latch, clock; /* All latch and shift clocks are on GPIOA. */
} ShiftRegister;

static const ShiftRegister segments[2] = {
  {GPIOB, GPIO_PIN_2, GPIO_PIN_8, GPIO_PIN_9},
  {GPIOA, GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2}
};
static const ShiftRegister select_reg = {GPIOA, GPIO_PIN_3, GPIO_PIN_4, GPIO_PIN_5};
/* U6 QA,QE,QF = LED1 DIG1..3, QB,QC,QD = LED2 DIG1..3. Keep SIG_TEST low. */
static const uint8_t selects[] = {1, 16, 32, 2, 4, 8};
#define DIG_OFF (DISPLAY_COMMON_ANODE ? 0U : 0x3FU)
#define SEG_OFF (DISPLAY_COMMON_ANODE ? 0xFFU : 0U)

static volatile uint8_t pending[6];
static volatile uint32_t brightness = 100U;
#define SLOT_US 1000U

void Display_SetBrightness(uint32_t percent)
{
  brightness = percent > 100U ? 100U : percent;
}

static void shift(const ShiftRegister *reg, uint8_t value)
{
  for (unsigned mask = 0x80; mask; mask >>= 1) {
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

/* Three positions. Drop the fraction only when the sign or hundreds need it. */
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
  static const uint8_t error[] = {G,G,G,G,G,G};
  publish(error);
}

void Display_Init(void)
{
  shift(&select_reg, DIG_OFF);
  shift(&segments[0], SEG_OFF);
  shift(&segments[1], SEG_OFF);
  Display_Error();

  /* TIM3 is dedicated to scanning. APB prescaler = 1, 1 tick = 1 us.
   * CH1 is an internal compare only, no GPIO alternate function needed. */
  __HAL_RCC_TIM3_CLK_ENABLE();
  __HAL_RCC_TIM3_FORCE_RESET();
  __HAL_RCC_TIM3_RELEASE_RESET();
  TIM3->PSC = HAL_RCC_GetPCLK1Freq() / 1000000U - 1U;
  TIM3->ARR = SLOT_US - 1U;
  TIM3->CCR1 = SLOT_US;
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
    /* Disarm the previous compare before preparing a new slot. */
    TIM3->CCR1 = SLOT_US;
    TIM3->SR = ~(TIM_SR_UIF | TIM_SR_CC1IF);
    shift(&select_reg, DIG_OFF);
    if (pos == 0) {
      duty = brightness;
      for (unsigned i = 0; i < 6; ++i) frame[i] = pending[i];
    }
    if (duty != 0U) {
      shift(&segments[pos / 3], frame[pos] ^ SEG_OFF);
      shift(&select_reg, selects[pos] ^ DIG_OFF);
      if (duty < 100U) {
        /* Measure from the actual latch edge, including at low duty. */
        uint32_t start = TIM3->CNT;
        uint32_t end = start + (SLOT_US - start) * duty / 100U;
        TIM3->CCR1 = end;
        if (TIM3->CNT >= end || (TIM3->SR & TIM_SR_UIF)) {
          shift(&select_reg, DIG_OFF); /* Late IRQ: never stretch a short pulse. */
        }
      }
    }
    if (++pos == 6) pos = 0;
  } else if (flags & TIM_SR_CC1IF) {
    TIM3->SR = ~TIM_SR_CC1IF;
    shift(&select_reg, DIG_OFF);
  }
}
