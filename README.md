# studious-octo-spork

> **无人车** — 青软（QST）智能小车课程实验代码与笔记  
> 仓库地址：<https://github.com/TDT-cloud/studious-octo-spork>

---

## 仓库说明

本仓库按实验日期整理 QST 无人车相关代码，包含 **STM32F103 底盘控制** 与 **Hi3861 物联网模块** 两部分实验。源码以 `.md` 文件存档，使用时复制到对应工程目录并改回 `.c` / `.h` 即可编译。

---

## 目录结构

```text
studious-octo-spork/
├── README.md                              # 项目说明（本文件，放在仓库根目录）
├── 8.25.md                                # 08.25 实验：WS2812 灯带改动记录
├── Linux_command.md                       # Linux 命令行快捷键笔记
└── 8.26/                                  # 08.26 实验（与 8.25.md 同级）
    ├── Hi3861/                            # Hi3861 / OpenHarmony 实验
    │   ├── 1.0_Hello_Wolrd.c.md           # 实验 1.0：RTOS 双线程 Hello World
    │   └── 3.0_SG90_Mutex.c.md            # 实验 3.0：SG90 舵机 + 互斥锁
    └── STEM32/                            # STM32 电机驱动实验
        ├── main.c.md                      # 主程序
        ├── motor.c.md                     # 电机 PWM 驱动实现
        └── motor.h.md                     # 电机驱动头文件
```

---

## 实验一览

| 日期 | 文件 / 目录 | 平台 | 实验内容 |
|------|-------------|------|----------|
| 08.25 | [`8.25.md`](8.25.md) | STM32 | WS2812 前后灯跑马灯 + 串口触发 |
| 08.26 | [`8.26/Hi3861/`](8.26/Hi3861/) | Hi3861 | RTOS 多线程、SG90 舵机、互斥锁 |
| 08.26 | [`8.26/STEM32/`](8.26/STEM32/) | STM32 | 双轮直流电机 PWM 差速驱动 |
| — | [`Linux_command.md`](Linux_command.md) | — | Linux 终端常用快捷键 |

---

## 08.25 — WS2812 炫彩灯（STM32）

**文件：** [`8.25.md`](8.25.md)

涉及三个文件的改动：`main.c`、`colorful_led.h`、`colorful_led.c`。

### 改动摘要

| 序号 | 文件 | 改动内容 |
|------|------|----------|
| 1 | `main.c` | 串口收到数据后依次调用 `L_runingled()`、`R_runingled()`，并清除 `USART_RX_STA` 与 `count` |
| 2 | `colorful_led.h` | 新增 `R_runingled()` 函数声明 |
| 3 | `colorful_led.c` | `L_runingled()` 去掉 `while(1)`，改为只跑一轮；新增完整 `R_runingled()` 后灯跑马灯 |

### 硬件与触发

- 前灯数据线：`PC13`（`DIL`）
- 后灯数据线：`PC14`（`DIR`）
- 串口波特率：**115200**
- 触发方式：串口发送 **`HELLO`**（匹配 `H***O` 协议）

### 现象

收到串口指令后，前车灯与后车灯各执行一次跑马灯效果（正流光 → 反流光 → 回响灯），然后返回主循环等待下一次触发。

---

## 08.26 — Hi3861 实验

### 1.0 Hello World（双线程）

**文件：** [`8.26/Hi3861/1.0_Hello_Wolrd.c.md`](8.26/Hi3861/1.0_Hello_Wolrd.c.md)

基于 CMSIS-RTOS2 创建两个同优先级（25）任务：

| 任务 | 输出 | 周期 |
|------|------|------|
| `thread1` | `Hello World!` | 每 1 秒 |
| `thread2` | `Hello QST!` | 启动延迟 1 秒后，每 3 秒 |

入口：`APP_FEATURE_INIT(Hello_World)`

---

### 3.0 SG90 舵机 + 互斥锁

**文件：** [`8.26/Hi3861/3.0_SG90_Mutex.c.md`](8.26/Hi3861/3.0_SG90_Mutex.c.md)

SG90 舵机信号线接 **GPIO2**，通过软件延时产生 20 ms 周期 PWM 脉冲。

**角度与脉宽：**

| 函数 | 高电平 (μs) | 角度 |
|------|-------------|------|
| `engine_run_0()` | 500 | 0° |
| `engine_run_45()` | 1000 | 45° |
| `engine_run_90()` | 1500 | 90° |
| `engine_run_135()` | 2000 | 135° |
| `engine_run_180()` | 2500 | 180° |

每个角度发送 **30 次**脉冲（较原版 10 次更稳定）。

**三任务分工：**

| 任务 | 优先级 | 行为 |
|------|--------|------|
| `thread1` | 26 | 持锁 → 舵机 90° → 延时 5 s → 释放锁 |
| `thread2` | 25 | 读取 `flag` 并串口打印，不控舵机 |
| `thread3` | 24 | 持锁 → 舵机 180° → 延时 3 s → 释放锁 |

入口：`APP_FEATURE_INIT(SG90)`

---

## 08.26 — STM32 电机驱动

**文件：** [`8.26/STEM32/`](8.26/STEM32/)

### 引脚定义（motor.h）

| 功能 | 引脚 | 宏定义 |
|------|------|--------|
| 电机 A 方向 | PB14 | `AIN` |
| 电机 B 方向 | PB13 | `BIN` |
| 电机 A PWM | PB7 / TIM4_CH2 | `PWMA` |
| 电机 B PWM | PB6 / TIM4_CH1 | `PWMB` |

### 主程序逻辑（main.c）

1. 系统时钟 72 MHz，串口 115200
2. `Motor_Init()` + `PWM_Init(7199, 9)` → PWM 频率约 **1 kHz**
3. 主循环调用 `Set_Pwm(-3000, 2500)` 做左右轮差速测试

### Set_Pwm 说明

- 参数为左右轮速度，**正值正转、负值反转**，绝对值范围 0～7199
- 示例 `Set_Pwm(-3000, 2500)`：左轮反转、右轮正转，用于测试转向

---

## Linux_command.md

**文件：** [`Linux_command.md`](Linux_command.md)

OpenHarmony / 嵌入式开发环境中常用的 Linux 命令行笔记，包括：

- 路径符号与目录跳转
- 光标移动、编辑删除快捷键
- 历史命令、进程控制
- Tab 补全与实用组合场景

---

## 硬件平台

| 模块 | 芯片 | 系统 / 工具 |
|------|------|-------------|
| 底盘主控 | STM32F103 | Keil MDK，72 MHz |
| 物联网模块 | Hi3861 | OpenHarmony LiteOS，CMSIS-RTOS2 |
| 舵机 | SG90 | GPIO2 软件 PWM |
| 灯带 | WS2812 × 2 | PC13（前）、PC14（后） |

---

## 使用方式

1. 克隆仓库：

   ```bash
   git clone https://github.com/TDT-cloud/studious-octo-spork.git
   ```

2. 将需要的 `.md` 源码复制到 QST 官方工程对应目录，改扩展名为 `.c` / `.h`

3. 编译烧录：
   - STM32 → Keil 编译，SWD 下载，串口 **115200** 查看日志
   - Hi3861 → DevEco Device Tool 编译烧录

---

## 提交记录

| 日期 | 说明 |
|------|------|
| 2026-08-25 | 上传 `8.25.md`、`Linux_command.md` 等 |
| 2026-08-26 | 上传 `8.26/` 目录（Hi3861 + STEM32 实验代码） |

---

## 作者

[TDT-cloud](https://github.com/TDT-cloud)



未完待续......
