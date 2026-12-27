# G030 温湿度计

**当前阶段 · 首次公开固件**　STM32G030K8T6 读取 AHT30，三片 74HC595 驱动两组三位共阴数码管。基础温湿度显示已在实板跑通。TIM3 调光版已通过编译，实际占空比和电流尚未测量。

LED1 显示摄氏温度，LED2 显示相对湿度。例如 `25.6` 和 `63.8` 分别表示 25.6 °C 和 63.8 %RH。位数不足时显示四舍五入后的整数，如 `-12` 或 `100`。上电等待首帧或读取失败时，两组均显示 `---`，下一次采样自动重试。

## 接线

**上电前请确认限流。** 参考电路中未见串联限流电阻。复刻时请按 LED 压降、段电流、位选总电流及 595 的单脚和整片额定值设计限流与驱动。降低占空比仍可能出现过大的峰值电流。

| 器件 | SER | RCLK 锁存 | SRCLK 移位 | QA → QH 输出顺序 |
| --- | --- | --- | --- | --- |
| U4 温度段选 | PB2 | PA8 | PA9 | A、E、D、DP、C、G、B、F |
| U5 湿度段选 | PA0 | PA1 | PA2 | A、E、D、DP、C、G、B、F |
| U6 位选 | PA3 | PA4 | PA5 | 温1、湿1、湿2、湿3、温2、温3、SIG_TEST、未接 |

- AHT30 使用 I²C1，PB8 接 SCL，PB9 接 SDA，7 位地址 `0x38`。原理图沿用 SHT40 网络名。GPIO 未打开内部上拉，请确认总线上有外部上拉。
- 参考电路使用 3 V 供电，三片 595 的 OE 接地、SRCLR 接高电平。SWDIO 为 PA13，SWCLK 为 PA14，调试器与目标板共地，建议引出 NRST。

## 编译与下载

1. 克隆仓库，安装 Keil µVision、Arm Compiler 6 和 STM32G0xx 设备包。验证环境为 Arm Compiler 6.24、`Keil.STM32G0xx_DFP` 2.1.0、STM32CubeG0 1.6.3。HAL 和 CMSIS 已随工程提供。
2. 打开 [Keil 工程](MDK-ARM/g030-temp.uvprojx)，选择 `g030-temp`，执行 Rebuild。输出在 `MDK-ARM/g030-temp/`，包含 `g030-temp.hex`。
3. 在 Options for Target → Debug 选择自己的探针，实板使用 CMSIS-DAP 和 SW 端口。确认 Flash Download 中选用 STM32G0xx 64 KB 算法，再下载并复位。探针设置保存在本机。

用 [CubeMX 配置](g030-temp.ioc) 重新生成代码后，确认 `aht30.c` 和 `display.c` 仍在编译组内。TIM3 由显示驱动直接配置，保持 APB 分频为 1，避免重复初始化或重复定义中断。

## 调节亮度和采样

在 [main.c](Core/Src/main.c) 更改启动设置，或在运行中调用亮度接口。两组同步，下一帧生效，超过 100 按 100 处理。

```c
Display_SetBrightness(50U);  // 0 熄屏，50 默认，100 全亮
```

[显示驱动](Core/Src/display.c) 每 1 ms 换一位，先消隐再换段，约 167 Hz 刷新一屏。TIM3 更新中断选位，CH1 比较中断关闭位选。50% 对应每位约 1/12 的整帧导通时间，实际值受移位和中断延迟影响。熄屏时采样和定时器仍运行。极性开关见 [display.h](Core/Inc/display.h)。

[AHT30 驱动](Core/Src/aht30.c) 上电等待由主程序完成，延时 150 ms。每 500 ms 发起一轮采样，发送 `AC 33 00` 后等待 80 ms，再检查忙位、校准状态与 CRC-8。温湿度各读取 20 位，按十分之一单位取整。显示末位代表显示分辨率，测量误差需另行标定。

## 更多记录

- [实板调试、下载报错与验证步骤](docs/progress.md)
- [功能范围和待验证项](docs/requirements.md) · [版本决策](docs/decisions/README.md) · [协作说明](AGENTS.md)
- 第三方许可见 [CMSIS](Drivers/CMSIS/LICENSE.txt)、[STM32G0 设备支持](Drivers/CMSIS/Device/ST/STM32G0xx/LICENSE.txt) 和 [HAL](Drivers/STM32G0xx_HAL_Driver/LICENSE.txt)。
