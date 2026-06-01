# Smart Door Lock / 智能门禁系统

基于 **STM32F103C8T6** + **FreeRTOS** 的智能门禁系统，支持密码输入、OLED 显示、电磁锁控制和掉电密码存储。

## 硬件平台

- **MCU**: STM32F103C8T6 (72MHz, ARM Cortex-M3)
- **显示**: 0.96寸 OLED (I2C)
- **输入**: 4x4 矩阵键盘
- **存储**: W25Q128 (SPI Flash, 16MB)
- **执行**: 电磁锁 + 蜂鸣器 + LED

## 软件架构

```
├── Drivers/
│   ├── BSP/              # 板级驱动包
│   │   ├── beep/         # 蜂鸣器驱动
│   │   ├── key/          # 按键驱动
│   │   ├── keyboard/     # 4x4 矩阵键盘
│   │   ├── led/          # LED 驱动
│   │   ├── lock/         # 电磁锁驱动
│   │   ├── oled/         # OLED 显示驱动
│   │   ├── password/     # 密码管理模块
│   │   └── w25q128/      # W25Q128 Flash 驱动
│   ├── CMSIS/            # ARM CMSIS
│   ├── STM32F1xx_HAL_Driver/  # STM32 HAL 库
│   └── SYSTEM/           # 系统工具 (延时、串口)
├── Middlewares/
│   └── FreeRTOS/         # FreeRTOS 实时操作系统
├── Projects/
│   └── MDK-ARM/          # Keil MDK 工程文件
├── Users/
│   ├── main.c            # 主程序
│   ├── FreeRTOSConfig.h  # FreeRTOS 配置
│   └── stm32f1xx_it.c    # 中断服务函数
└── README.md
```

## 功能特性

- **密码开锁**: 通过矩阵键盘输入密码，验证通过后驱动电磁锁开锁
- **OLED 交互**: 实时显示输入状态和系统信息
- **密码掉电保存**: 密码存储在 W25Q128 Flash 中，断电不丢失
- **声光提示**: 蜂鸣器和 LED 提供操作反馈
- **FreeRTOS 多任务**: 键盘扫描、显示更新、密码验证等独立任务运行

## 开发环境

- **IDE**: Keil MDK 5
- **编译器**: ARM Compiler 5 / ARM Compiler 6
- **RTOS**: FreeRTOS (RVDS/ARM_CM3 移植)
- **库**: STM32F1xx HAL Driver

## 快速开始

1. 用 Keil MDK 打开 `Projects/MDK-ARM/stm32f103.uvprojx`
2. 编译工程
3. 通过 ST-Link / J-Link 烧录到 STM32F103C8T6
4. 系统启动后 OLED 显示界面，通过键盘操作

## 引脚连接

| 外设 | 引脚 |
|------|------|
| OLED SDA | PB7 |
| OLED SCL | PB6 |
| 键盘 ROW[4] | PA0-PA3 |
| 键盘 COL[4] | PA4-PA7 |
| 电磁锁 | PB5 |
| 蜂鸣器 | PB8 |
| LED | PC13 |
| W25Q128 CS | PA8 |
| W25Q128 SCK | PA5 |
| W25Q128 MOSI | PA7 |
| W25Q128 MISO | PA6 |

## 许可证

MIT License
