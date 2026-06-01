# Smart Door Lock / 智能门禁系统

基于 **STM32F103C8T6** + **FreeRTOS** 的嵌入式智能门禁系统，具备密码锁控制、OLED 人机交互、W25Q128 掉电存储、声光报警等功能。全程采用 FreeRTOS 多任务并发架构，通过消息队列实现任务间通信。

---

## 目录

- [硬件平台](#硬件平台)
- [引脚连接](#引脚连接)
- [软件架构](#软件架构)
- [FreeRTOS 任务设计](#freertos-任务设计)
- [任务间通信机制](#任务间通信机制)
- [功能流程](#功能流程)
- [目录结构](#目录结构)
- [FreeRTOS 配置详情](#freertos-配置详情)
- [开发环境](#开发环境)
- [编译与烧录](#编译与烧录)
- [许可证](#许可证)

---

## 硬件平台

| 组件 | 型号 / 规格 | 说明 |
|------|------------|------|
| **MCU** | STM32F103C8T6 | ARM Cortex-M3, 主频 72MHz, 64KB Flash, 20KB SRAM |
| **显示** | 0.96寸 OLED | 分辨率 128x64, I2C 接口, 驱动 SSD1306 |
| **输入** | 4×4 矩阵键盘 | 含数字键 0-9、`*` 和 `#` 键 |
| **存储** | W25Q128 | SPI Flash, 16MB 容量, 用于密码掉电保存 |
| **执行** | 电磁锁 + 继电器 | 低电平触发开锁 |
| **提示** | 有源蜂鸣器 + LED | 蜂鸣器低电平触发, LED 低电平点亮 |

---

## 引脚连接

### OLED (I2C 软件模拟)

| OLED | MCU 引脚 |
|------|----------|
| SCL | **PB8** |
| SDA | **PB9** |

### 4×4 矩阵键盘 (中断扫描)

| 键盘 | MCU 引脚 | 说明 |
|------|----------|------|
| ROW1 | **PB0** | 行线, 外部中断 EXTI0, 下拉输入 |
| ROW2 | **PB1** | 行线, 外部中断 EXTI1, 下拉输入 |
| ROW3 | **PB2** | 行线, 外部中断 EXTI2, 下拉输入 |
| ROW4 | **PB10** | 行线, 外部中断 EXTI15_10, 下拉输入 |
| COL1 | **PB11** | 列线, 上拉输入 |
| COL2 | **PB12** | 列线, 上拉输入 |
| COL3 | **PB13** | 列线, 上拉输入 |

**按键映射**:

| ROW:COL | COL1 (PB11) | COL2 (PB12) | COL3 (PB13) |
|---------|-------------|-------------|-------------|
| **ROW1 (PB0)** | 1 | 2 | 3 |
| **ROW2 (PB1)** | 4 | 5 | 6 |
| **ROW3 (PB2)** | 7 | 8 | 9 |
| **ROW4 (PB10)** | * | 0 | # |

### W25Q128 (SPI1)

| W25Q128 | MCU 引脚 |
|---------|----------|
| CS | **PA4** |
| SCK | **PA5** |
| MISO | **PA6** |
| MOSI | **PA7** |

### 电磁锁 / 继电器

| 继电器 | MCU 引脚 | 说明 |
|--------|----------|------|
| IN | **PB7** | 推挽输出, 低电平吸合(开锁), 高电平断开 |

### 蜂鸣器 / LED / 串口

| 外设 | MCU 引脚 | 说明 |
|------|----------|------|
| 蜂鸣器 | **PC13** | 推挽输出, 低电平鸣响 |
| LED | **PC13** | 复用, 低电平点亮 |
| 串口1 TX | PA9 | 115200bps, 调试输出 |

---

## 软件架构

### 整体分层

```
┌─────────────────────────────────────────────┐
│                  应用层                       │
│   main.c  →  freertos_test()                │
│   (初始化硬件 + 创建任务 + 启动调度器)          │
├─────────────────────────────────────────────┤
│              FreeRTOS 中间件                  │
│   任务调度 │ 队列 │ 信号量 │ 事件组 │ 定时器    │
├─────────────────────────────────────────────┤
│              BSP 板级驱动层                   │
│  keyboard │ oled │ password │ w25q128 │ lock │ beep │ led │
├─────────────────────────────────────────────┤
│           HAL 硬件抽象层 + CMSIS              │
│   STM32F1xx HAL Driver │ ARM CMSIS          │
├─────────────────────────────────────────────┤
│              硬件层 (STM32F103C8T6)          │
└─────────────────────────────────────────────┘
```

---

## FreeRTOS 任务设计

系统共创建 **6 个任务** + **1 个软件定时器**：

### 任务列表

| 任务名 | 栈大小 | 优先级 | 功能描述 |
|--------|--------|--------|----------|
| `keyboard_task` | 128 words | 1 | 轮询矩阵键盘, 将按键值通过 `password_queue` 发送给密码任务 |
| `password_task` | 256 words | 1 | 核心业务逻辑: 密码比对、修改、存储, 根据结果发送消息给显示/蜂鸣器/锁任务 |
| `display_task` | 128 words | 1 | 从 `display_queue` 接收显示命令, 驱动 OLED 更新界面 (8 种界面) |
| `lock_task` | 128 words | 1 | 从 `lock_queue` 接收命令, 控制电磁锁开/关 |
| `beep_task` | 128 words | 1 | 从 `beep_queue` 接收命令, 控制蜂鸣器短鸣 / 长鸣 |
| `monitor_task` | 128 words | 2 | 监听 `system_event_group` 事件组, 串口输出监控日志 |
| **auto_lock_timer** | - | - | 软件定时器, 1 秒后自动关锁, 防止忘记锁门 |

### 任务间通信示意图

```
                   ┌─────────────┐
                   │  keyboard_task │  按键扫描
                   └──────┬──────┘
                          │ 按键值
                          ▼
                   ┌─────────────┐      ┌──────────────┐
                   │ password_task │ ───→ │ display_task  │  OLED 显示
                   │  (核心任务)    │      └──────────────┘
                   └──┬───┬───┬──┘
                      │   │   │
          ┌───────────┘   │   └─────────────┐
          ▼               ▼                  ▼
   ┌──────────┐   ┌──────────┐      ┌──────────────┐
   │ lock_task │   │ beep_task │      │ monitor_task  │
   │  电磁锁    │   │  蜂鸣器   │      │  串口监控日志  │
   └──────────┘   └──────────┘      └──────────────┘
```

### 系统状态机

```
         ┌──────────────────────────────────┐
         │           系统启动                 │
         └──────────────┬───────────────────┘
                        │
                        ▼
              ┌─────────────────┐
              │ 读取 W25Q128 密码 │
              └────────┬────────┘
                       │
          ┌────────────┴────────────┐
          │ 密码为空 / 0xFF         │ 密码已设置
          ▼                         ▼
   ┌─────────────┐           ┌─────────────┐
   │  SET_MODE    │           │  INPUT_MODE  │
   │  设置初始密码 │           │  输入密码开锁 │
   └──────┬──────┘           └──────┬──────┘
          │ 按 # 确认               │
          ▼                         ├── 按 # → 校验密码
   ┌─────────────┐                  │    ├── 正确 → 开锁 + 1 秒自动关锁
   │  INPUT_MODE  │                  │    └── 错误 3 次 → 长鸣报警 (2s)
   └─────────────┘                  │
                                    ├── 按 * → MODIFY_MODE
                                    │    └── 输入旧密码
                                    │         ├── 正确 → SET_MODE (输入新密码)
                                    │         └── 错误 → 返回 INPUT_MODE
                                    │
                                    └── 数字键 → OLED 回显字符
```

---

## 任务间通信机制

### 消息结构体

```c
typedef struct {
    uint8_t cmd;    // 命令码
    uint8_t data;   // 附带数据 (按键值等)
} system_msg_t;
```

### 通信资源

| 资源 | 类型 | 用途 |
|------|------|------|
| `password_queue` | 队列 (长度10) | 键盘 → 密码任务 (传递按键值) |
| `display_queue` | 队列 (长度10) | 密码任务 → 显示任务 (传递显示命令) |
| `beep_queue` | 队列 (长度10) | 密码任务 → 蜂鸣器任务 (传递鸣响命令) |
| `lock_queue` | 队列 (长度10) | 密码任务 → 锁任务 (传递开关命令) |
| `w25q128_mutex` | 互斥信号量 | 保护 W25Q128 SPI Flash 并发访问 |
| `system_event_group` | 事件标志组 | 密码正确/错误/报警事件, 供 monitor_task 监控 |

### OLED 显示命令

| 命令码 | 值 | 显示内容 |
|--------|-----|---------|
| `CMD_OLED_SHOW_INPUT` | 0 | 请输入密码 |
| `CMD_OLED_SHOW_RIGHT` | 1 | 密码正确 |
| `CMD_OLED_SHOW_WRONG` | 2 | 密码错误 |
| `CMD_OLED_SHOW_NEW` | 3 | 请输入新密码 |
| `CMD_OLED_SHOW_OLD` | 4 | 请输入旧密码 |
| `CMD_OLED_SHOW_CHAR` | 5 | 单个字符回显 |
| `CMD_OLED_SHOW_CHANGED` | 6 | 密码已修改 |
| `CMD_OLED_SHOW_SET` | 7 | 请设定密码 |

### 事件标志位

| 标志 | 位 | 触发条件 |
|------|-----|---------|
| `EVENT_PWD_CORRECT` | bit0 | 密码验证成功 |
| `EVENT_PWD_WRONG` | bit1 | 密码验证失败 |
| `EVENT_ALARM` | bit2 | 连续 3 次错误 |

---

## 目录结构

```
smart-door-lock/
├── Drivers/
│   ├── BSP/                      # 板级驱动包 (Board Support Package)
│   │   ├── beep/                 # 蜂鸣器驱动 (GPIO 推挽输出)
│   │   │   ├── beep.c
│   │   │   └── beep.h
│   │   ├── freertos_test/        # FreeRTOS 多任务创建入口
│   │   │   ├── freertos_test.c   # 6 个任务 + 队列/信号量/事件组/定时器创建
│   │   │   └── freertos_test.h
│   │   ├── key/                  # 按键驱动 (基础)
│   │   ├── keyboard/             # 4×4 矩阵键盘驱动 (中断扫描 + 键值映射)
│   │   │   ├── keyboard.c
│   │   │   └── keyboard.h
│   │   ├── led/                  # LED 驱动 (GPIO 推挽输出)
│   │   │   ├── led.c
│   │   │   └── led.h
│   │   ├── lock/                 # 电磁锁驱动 (继电器控制)
│   │   │   ├── lock.c
│   │   │   └── lock.h
│   │   ├── oled/                 # OLED 显示驱动 (软件 I2C, SSD1306)
│   │   │   ├── oled.c            # 初始化 / 字符 / 字符串 / 中文 / 位图
│   │   │   ├── oled.h
│   │   │   └── font.h            # ASCII 6×12 / 8×16 / 12×24 字库 + 中文点阵
│   │   ├── password/             # 密码管理模块 (核心业务逻辑)
│   │   │   ├── password.c        # 密码输入 / 保存 / 比对 / 行为处理
│   │   │   └── password.h
│   │   └── w25q128/              # W25Q128 SPI Flash 驱动
│   │       ├── w25q128.c         # SPI 初始化 / 读 ID / 页写 / 扇区擦除 / 读数据
│   │       └── w25q128.h
│   ├── CMSIS/                    # ARM CMSIS (Cortex-M3)
│   │   ├── Include/
│   │   │   ├── core_cm3.h        # Cortex-M3 核心外设访问
│   │   │   ├── cmsis_compiler.h  # 编译器适配
│   │   │   └── mpu_armv7.h       # MPU 支持
│   │   └── Device/ST/STM32F1xx/
│   │       ├── Include/          # 各型号 STM32F1 头文件
│   │       └── Source/Templates/ # 启动文件 (startup) + system_stm32f1xx.c
│   ├── STM32F1xx_HAL_Driver/    # STM32 HAL 库
│   │   ├── Inc/                  # HAL 头文件 (含 Legacy)
│   │   └── Src/                  # HAL 源文件 (含 Legacy)
│   └── SYSTEM/                   # 系统工具
│       ├── delay/                # 微秒/毫秒延时 (SysTick)
│       ├── sys/                  # 系统时钟配置 + 头文件封装
│       └── uart1/                # 串口1 初始化 + printf 重定向
├── Middlewares/
│   └── FreeRTOS/                 # FreeRTOS 源码
│       ├── include/              # FreeRTOS 头文件
│       ├── *.c                   # 核心源码 (tasks / queue / timers 等)
│       ├── portable/
│       │   ├── RVDS/ARM_CM3/     # Cortex-M3 移植层 (Keil)
│       │   └── MemMang/          # 内存管理 (heap_1 ~ heap_5)
│       └── croutine.c / event_groups.c / stream_buffer.c
├── Projects/
│   └── MDK-ARM/
│       ├── stm32f103.uvprojx     # Keil MDK 工程文件 (主工程)
│       ├── DebugConfig/          # 调试配置
│       └── 智能门禁知识图谱*.html  # 系统知识图谱 (文档)
├── Users/
│   ├── main.c                    # 主函数: HAL 初始化 → 外设初始化 → 启动调度器
│   ├── FreeRTOSConfig.h          # FreeRTOS 配置 (详见下方)
│   ├── stm32f1xx_hal_conf.h      # HAL 库模块裁剪配置
│   ├── stm32f1xx_it.c            # 中断服务函数
│   └── stm32f1xx_it.h
├── keilkill.bat                  # Keil 编译临时文件清理脚本
├── .gitignore
└── README.md
```

---

## FreeRTOS 配置详情

| 配置项 | 值 | 说明 |
|--------|-----|------|
| `configUSE_PREEMPTION` | **1** | 抢占式调度 |
| `configCPU_CLOCK_HZ` | **SystemCoreClock** (72MHz) | CPU 主频 |
| `configTICK_RATE_HZ` | **1000** | 系统节拍 1kHz (1ms) |
| `configMAX_PRIORITIES` | **32** | 最大优先级数 (0~31) |
| `configMINIMAL_STACK_SIZE` | **128 words** | 最小任务栈大小 |
| `configMAX_TASK_NAME_LEN` | **16** | 任务名最大字符数 |
| `configTOTAL_HEAP_SIZE` | **10KB** | FreeRTOS 堆总量 |
| `configUSE_MUTEXES` | **1** | 启用互斥信号量 |
| `configUSE_COUNTING_SEMAPHORES` | **1** | 启用计数信号量 |
| `configUSE_QUEUE_SETS` | **1** | 启用队列集 |
| `configUSE_TIMERS` | **1** | 启用软件定时器 |
| `configTIMER_TASK_PRIORITY` | **31** | 定时器任务最高优先级 |
| `configUSE_TASK_NOTIFICATIONS` | **1** | 启用任务通知 |
| `configSUPPORT_DYNAMIC_ALLOCATION` | **1** | 动态内存分配 |
| `configUSE_TIME_SLICING` | **1** | 启用时间片轮转 |
| `configKERNEL_INTERRUPT_PRIORITY` | **240** (15 << 4) | 内核中断优先级 |
| `configMAX_SYSCALL_INTERRUPT_PRIORITY` | **80** (5 << 4) | 系统调用最高优先级 |

> **中断管理**: 使用 4 位优先级 (Cortex-M3), 中断优先级 0~15。FreeRTOS 管理优先级 5~15 的中断, 优先级 0~4 不受 FreeRTOS 管控。

**系统调用函数 (已启用)**:
`vTaskPrioritySet`, `uxTaskPriorityGet`, `vTaskDelete`, `vTaskSuspend`, `vTaskDelay`, `vTaskDelayUntil`, `xTaskGetSchedulerState`, `xTaskGetCurrentTaskHandle`, `uxTaskGetStackHighWaterMark`, `eTaskGetState`, `xEventGroupSetBitFromISR`, `xTimerPendFunctionCall`, `xTaskAbortDelay`, `xTaskGetHandle`, `xTaskResumeFromISR`

---

## 开发环境

| 工具 | 版本 / 说明 |
|------|------------|
| **IDE** | Keil MDK 5 (μVision) |
| **编译器** | ARM Compiler 5 (armcc) 或 ARM Compiler 6 (armclang) |
| **RTOS** | FreeRTOS, 移植层: RVDS/ARM_CM3 |
| **HAL 库** | STM32F1xx HAL Driver |
| **下载器** | ST-Link v2 / J-Link |
| **串口调试** | PA9 TX, 115200bps, 8N1 |

---

## 编译与烧录

### 1. 打开工程

```
用 Keil μVision5 打开: Projects/MDK-ARM/stm32f103.uvprojx
```

### 2. 编译

- 点击 `Build (F7)` 编译工程
- 输出文件: `Output/stm32f103.hex`

### 3. 烧录

- 通过 ST-Link 或 J-Link 连接开发板
- 点击 `Download (F8)` 烧录程序

### 4. 串口调试

```bash
波特率: 115200
数据位: 8
停止位: 1
校验位: None
```

系统启动后串口输出 `hello world!` 和运行状态日志, 包括按键输入、密码验证结果等调试信息。

### 清理

```
运行: keilkill.bat
```

该脚本清除编译过程中的临时文件 (.o, .d, .crf, .lst 等)。

---

## 许可证

MIT License

Copyright (c) 2025

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
