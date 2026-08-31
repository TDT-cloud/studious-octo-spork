# studious-octo-spork

> **无人车** — 青软（QST）智能小车课程实验代码与笔记  
> 仓库地址：<https://github.com/TDT-cloud/studious-octo-spork>

---

## 仓库说明

本仓库按实验日期整理 QST 无人车相关代码，包含 **STM32F103 底盘控制** 与 **Hi3861 物联网模块** 两部分实验。早期实验以 `.md` 文件存档，使用时复制到对应工程目录并改回 `.c` / `.h` / `.gn`；自 `9.0_Ap3216c` 起也可直接放在 OpenHarmony 工程 `applications/sample/wifi-iot/app/` 下编译。

---

## 目录结构

```text
studious-octo-spork/
├── README.md                              # 项目说明（本文件，放在仓库根目录）
├── 8.25.md                                # 08.25 实验：WS2812 灯带改动记录
├── Linux_command.md                       # Linux 命令行快捷键笔记
├── 8.26/                                  # 08.26 实验
│   ├── Hi3861/                            # Hi3861 / OpenHarmony 实验
│   │   ├── 1.0_Hello_Wolrd.c.md           # 实验 1.0：RTOS 双线程 Hello World
│   │   └── 3.0_SG90_Mutex.c.md            # 实验 3.0：SG90 舵机 + 互斥锁
│   └── STEM32/                            # STM32 电机驱动实验
│       ├── main.c.md                      # 主程序
│       ├── motor.c.md                     # 电机 PWM 驱动实现
│       └── motor.h.md                     # 电机驱动头文件
├── 8.27/                                  # 08.27 实验
│   ├── Hi3861/                            # HC-SR04 超声波测距
│   │   ├── Hcsr04.c.md
│   │   ├── BUILD.gn(app目录下).md
│   │   └── BUILD.gn(与Hcsr04同级).md
│   └── STEM32/                            # 编码器 + PID 前进后退
│       ├── main.c.md
│       ├── encode.c.md
│       └── control_system.c.md
├── 8.28/                                  # 08.28 OpenHarmony 系统驱动实验
│   ├── OpenHarmony系统驱动实验-OLED显示字符串/
│   │   ├── I2c_Ssd1306.c.md
│   │   └── BUILD.gn.md
│   ├── OpenHarmony系统驱动实验-SHT20温湿度传感器采集/
│   │   └── 8.0_Sht20/
│   │       ├── Sht20.c.md
│   │       ├── BUILD.gn.md
│   │       ├── include/hal_bsp_sht20.h.md
│   │       └── src/hal_bsp_sht20.c.md
│   └── OpenHarmony系统驱动实验-UART实现信息收发/
│       ├── Uart.c.md
│       └── BUILD.gn.md
└── applications/sample/wifi-iot/app/      # Hi3861 可直接编译的工程代码
    ├── 2.0_TCRT_Timer/                    # 08.31：TCRT 红外对管双定时器
    ├── 9.0_Ap3216c/                       # 08.31：AP3216C 光照 + UART/OLED/灯控
    └── 10.0_Car_Multi/                    # 08.31：小车多线程总控
```

---

## 实验一览

| 日期 | 文件 / 目录 | 平台 | 实验内容 |
|------|-------------|------|----------|
| 08.25 | [`8.25.md`](8.25.md) | STM32 | WS2812 前后灯跑马灯 + 串口触发 |
| 08.26 | [`8.26/Hi3861/`](8.26/Hi3861/) | Hi3861 | RTOS 多线程、SG90 舵机、互斥锁 |
| 08.26 | [`8.26/STEM32/`](8.26/STEM32/) | STM32 | 双轮直流电机 PWM 差速驱动 |
| 08.27 | [`8.27/Hi3861/`](8.27/Hi3861/) | Hi3861 | HC-SR04 超声波测距 |
| 08.27 | [`8.27/STEM32/`](8.27/STEM32/) | STM32 | 编码器测速 + 增量式 PID 前进后退 |
| 08.28 | [`8.28/`](8.28/) | Hi3861 | OLED 显示、SHT20 温湿度、UART 收发 |
| 08.31 | [`2.0_TCRT_Timer/`](applications/sample/wifi-iot/app/2.0_TCRT_Timer/) | Hi3861 | TCRT5000 红外对管 + 双定时器 |
| 08.31 | [`9.0_Ap3216c/`](applications/sample/wifi-iot/app/9.0_Ap3216c/) | Hi3861 | AP3216C 光照采集 + UART/OLED/自动灯控 |
| 08.31 | [`10.0_Car_Multi/`](applications/sample/wifi-iot/app/10.0_Car_Multi/) | Hi3861 | 小车多线程总控；天黑经 UART 触发 WS2812 |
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

## 08.27 — Hi3861 HC-SR04 超声波测距

**文件：** [`8.27/Hi3861/`](8.27/Hi3861/)

| 文件 | 作用 |
|------|------|
| `Hcsr04.c.md` | 超声波测距任务 |
| `BUILD.gn(app目录下).md` | `app` 组件启用 `4.0_Hcsr04_Tick:Hcsr04` |
| `BUILD.gn(与Hcsr04同级).md` | 将 `Hcsr04.c` 编成静态库 |

### 引脚与超时

| 信号 | GPIO |
|------|------|
| Trig | GPIO7（输出） |
| Echo | GPIO8（输入） |

- 触发脉冲约 20 μs
- 超时 `TIMEOUT_US = 30000`（约 30 ms，对应最远约 5 m），超时打印接线/供电提示并返回 `-1`
- 距离公式：`distance = time * 0.034 / 2`（单位 cm）
- 任务周期：`osDelay(200)`

入口：`APP_FEATURE_INIT(Hcsr04)`

---

## 08.27 — STM32 编码器 + PID 前进后退

**文件：** [`8.27/STEM32/`](8.27/STEM32/)

在 08.26 电机 PWM 基础上加入编码器测速和增量式 PID，实现“前进 → 停 1 秒 → 后退 → 停止”。

### 编码器初始化（encode.c）

| 轮子 | 定时器 | 引脚 |
|------|--------|------|
| 左轮 | TIM2 编码器模式 | PA0、PA1 |
| 右轮 | TIM3 编码器模式 | PA6、PA7 |

`Read_Encoder()` 读取计数后清零，得到单位时间内的脉冲增量。

### 控制逻辑（control_system.c）

- 左右轮增量式 PID：`KP = 7.0`，`KI = 0.016`，`KD = 0.003`，PWM 限幅 ±7199
- 目标速度为 0 时清零积分与误差，避免停车后锁死
- `Rs_To_CPR()` 将 rad/s 转为编码器脉冲 / 100 ms
- 主循环状态机：

| 状态 | 行为 | 结束条件 |
|------|------|----------|
| 0 | 左右轮 1.0 rad/s 前进 | 右轮累计绝对值 ≥ 19721 |
| 1 | 停车等待 | 等待 1 秒 |
| 2 | 左右轮 1.0 rad/s 后退 | 右轮累计绝对值 ≥ 19721 |
| 3 | 停止 | 保持停车 |

主程序初始化编码器、PWM、灯带后，循环调用 `System_Control()`。

---

## 08.28 — OpenHarmony 系统驱动实验（Hi3861）

**目录：** [`8.28/`](8.28/)

当天三组实验均在 Hi3861 / OpenHarmony 上完成。

### OLED 显示字符串

**文件：** [`8.28/OpenHarmony系统驱动实验-OLED显示字符串/`](8.28/OpenHarmony系统驱动实验-OLED显示字符串/)

- 驱动：SSD1306（I2C）
- 上电后显示 `QST CAR` 与日期 `2025:10:08`
- 另起一行从 `16:00:00` 起每秒刷新时钟
- 入口：`APP_FEATURE_INIT(i2c_sdd1306_demo)`

### SHT20 温湿度传感器采集

**文件：** [`8.28/OpenHarmony系统驱动实验-SHT20温湿度传感器采集/`](8.28/OpenHarmony系统驱动实验-SHT20温湿度传感器采集/)

| 文件 | 作用 |
|------|------|
| `8.0_Sht20/Sht20.c.md` | 三线程 + 信号量，周期读取温湿度 |
| `8.0_Sht20/src/hal_bsp_sht20.c.md` | I2C 初始化、软复位、温湿度换算 |
| `8.0_Sht20/include/hal_bsp_sht20.h.md` | 从机地址与驱动接口 |
| `8.0_Sht20/BUILD.gn.md` | 静态库编译脚本 |

**硬件：**

- I2C0，从机地址 `0x80`，波特率 400 kbps
- GPIO_9 → I2C0_SCL，GPIO_10 → I2C0_SDA

**线程分工：**

| 任务 | 行为 |
|------|------|
| `thread1` | 周期释放两次 `sem1`，约 3 秒一轮 |
| `thread2` | 初始化 SHT20，拿到信号量后读取并打印温湿度 |
| `thread3` | 拿到信号量后打印同步日志 |

**换算：**

- 温度：`T = 175.72 * (raw / 65536.0) - 46.85`
- 湿度：`RH = 125 * (raw / 65536.0) - 6`

入口：`APP_FEATURE_INIT(i2c_sht20_demo)`

### UART 实现信息收发

**文件：** [`8.28/OpenHarmony系统驱动实验-UART实现信息收发/`](8.28/OpenHarmony系统驱动实验-UART实现信息收发/)

- UART1：GPIO_0 → TXD，GPIO_1 → RXD
- 参数：9600，8 数据位，1 停止位，无校验
- `UART_Task` 循环发送 `Hello, QST!`，并从消息队列取出接收内容
- `thread2` 读取 UART1 数据后写入消息队列
- `thread3` 每 3 秒打印运行日志
- 入口：`SYS_RUN(UART_ExampleEntry)`

---

## 08.31 — Hi3861 工程实验（当天提交）

当天在 OpenHarmony 工程 `applications/sample/wifi-iot/app/` 下新增 / 完善三组可编译实验。

### 2.0 TCRT 红外对管双定时器

**目录：** [`applications/sample/wifi-iot/app/2.0_TCRT_Timer/`](applications/sample/wifi-iot/app/2.0_TCRT_Timer/)

| 文件 | 作用 |
|------|------|
| `TCRT.c` | GPIO 输入 + 双周期定时器 |
| `BUILD.gn` | 静态库 `TCRT` |

**硬件：**

- 左红外：GPIO13（输入）
- 右红外：GPIO14（输入）
- 低电平判定为黑线（`left/right black`），高电平为白（`white`）

**定时器：**

| 定时器 | 周期 | 行为 |
|--------|------|------|
| Timer1 | 3 s | 打印 `hello QST` |
| Timer2 | 2 s | 调用 `get_tcrt5000_value()` 扫描左右红外 |

入口：`APP_FEATURE_INIT(TCRT)`

---

### 9.0 AP3216C 光照采集 + 自动灯控

**目录：** [`applications/sample/wifi-iot/app/9.0_Ap3216c/`](applications/sample/wifi-iot/app/9.0_Ap3216c/)

在 AP3216C 三合一传感器基础上整合 UART、OLED 与 GPIO 灯控，实现「天黑开灯、天亮关灯」。

| 文件 | 作用 |
|------|------|
| `Ap3216c.c` | 主逻辑：读 ALS、串口上报、OLED 显示、灯控 |
| `src/hal_bsp_ap3216c.c` | AP3216C I2C 驱动 |
| `src/hal_bsp_ssd1306.c` | OLED 驱动（与传感器共用 I2C0） |
| `BUILD.gn` | 静态库 `Ap3216c` |

| 模块 | 说明 |
|------|------|
| 传感器 | 每秒读取 IR / ALS / PS，以 ALS 作为光照判断 |
| 串口 | UART1，**9600**，输出 `ALS/IR/PS` 与灯状态 |
| OLED | 显示 `ALS` 数值与 `DARK` / `BRIGHT` |
| 灯控 | `ALS < 100` 时 GPIO11/12/14 全亮；`>= 100` 时全灭 |

- I2C0：GPIO9 SCL、GPIO10 SDA（AP3216C `0x3C` + OLED `0x78`）
- UART1：GPIO0 TX、GPIO1 RX，9600
- LED：GPIO11、GPIO12、GPIO14

入口：`APP_FEATURE_INIT(i2c_ap3216c_demo)`

---

### 10.0 小车多线程总控（天黑触发 WS2812）

**目录：** [`applications/sample/wifi-iot/app/10.0_Car_Multi/`](applications/sample/wifi-iot/app/10.0_Car_Multi/)

把巡线、超声波、温湿度、光感、OLED、板载灯与车身 WS2812 串到同一套多线程框架里。当前 `app/BUILD.gn` 默认启用的是本实验：`"10.0_Car_Multi:Car"`。

| 文件 | 作用 |
|------|------|
| `Car.c` | 多线程总控主逻辑 |
| `src/hal_bsp_*.c` | AP3216C / SHT20 / SSD1306 驱动 |
| `BUILD.gn` | 静态库 `Car` |

**引脚规划：**

| 引脚 | 功能 |
|------|------|
| GPIO2 | SG90 舵机 |
| GPIO7 / 8 | HC-SR04 Trig / Echo |
| GPIO9 / 10 | I2C0（OLED + SHT20 + AP3216C） |
| GPIO0 / 1 | UART1 **115200** → STM32（发 `HELLO` 点亮车身 WS2812） |
| GPIO13 | TCRT 左巡线 |
| GPIO11 / 12 / 14 | 板载 LED（GPIO14 与右巡线复用，开灯时右巡线不可靠） |

**线程：**

| 线程 | 职责 |
|------|------|
| `ThreadTcrt` | 读左右红外 |
| `ThreadHcsr04` | 超声波测距 |
| `ThreadSht20` | 温湿度 |
| `ThreadAp3216c` | 读 ALS；天黑亮板载灯，并向 STM32 发 `HELLO` 触发 WS2812 |
| `ThreadOled` | OLED 显示巡线 / ALS 等状态 |
| `ThreadUart` | 调试口 `printf` 汇总状态（避免往 UART1 狂发误触车灯） |

**灯控要点：**

- 阈值仍为 `ALS_DARK_THRESHOLD = 100`
- 天黑：板载 GPIO 灯闪烁；刚变天黑立即发一次 `HELLO`，持续天黑约每 3 s 再触发一轮跑马灯
- 天亮：板载灯灭
- 与 STM32 通信波特率须为 **115200**（对齐 08.25 炫彩灯协议）

入口：`APP_FEATURE_INIT(CarEntry)`（以源码中实际入口宏名为准）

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
| 灯带 | WS2812 × 2 | PC13（前）、PC14（后）；Hi3861 经 UART 发 `HELLO` 触发 |
| 超声波 | HC-SR04 | GPIO7 Trig、GPIO8 Echo |
| 编码器 | TIM2 / TIM3 | PA0/PA1、PA6/PA7 |
| 红外巡线 | TCRT5000 | GPIO13 / GPIO14 |
| OLED | SSD1306 | I2C0，地址 `0x78` |
| 温湿度 | SHT20 | I2C0，GPIO9 SCL、GPIO10 SDA |
| 三合一光感 | AP3216C | I2C0，地址 `0x3C`，读 ALS 控灯 |
| 串口 | UART1 | GPIO0 TX、GPIO1 RX；9.0 用 9600，10.0 对接 STM32 用 115200 |
| 灯控 GPIO | GPIO11 / 12 / 14 | 天黑亮、天亮灭 |

---

## 使用方式

1. 克隆仓库：

   ```bash
   git clone https://github.com/TDT-cloud/studious-octo-spork.git
   ```

2. 使用方式二选一：
   - `.md` 笔记：复制到 QST 官方工程对应目录，改扩展名为 `.c` / `.h` / `.gn`
   - `2.0` / `9.0` / `10.0`：已在 OpenHarmony 工程 `app/` 目录下，在 `app/BUILD.gn` 的 `features` 中只启用对应一项后编译

3. 编译烧录：
   - STM32 → Keil 编译，SWD 下载，串口 **115200** 查看日志
   - Hi3861 → `python3 build.py wifiiot` 或 DevEco Device Tool
     - 单独跑 9.0 看光照串口日志：波特率 **9600**
     - 跑 10.0 对接车身灯：Hi3861↔STM32 波特率 **115200**

---

## 提交记录

| 日期 | 说明 |
|------|------|
| 2026-08-25 | 上传 `8.25.md`、`Linux_command.md` 等 |
| 2026-08-26 | 上传 `8.26/` 目录（Hi3861 + STEM32 实验代码） |
| 2026-08-27 | 上传 `8.27/` 目录（HC-SR04 测距 + 编码器 PID 前进后退） |
| 2026-08-28 | 上传 `8.28/` 目录（OLED、SHT20、UART） |
| 2026-08-31 | 新增 `9.0_Ap3216c`（光照采集 + UART/OLED/自动灯控） |
| 2026-08-31 | 完成 `2.0_TCRT_Timer`（红外对管双定时器） |
| 2026-08-31 | 新增 `10.0_Car_Multi`（多线程总控；天黑经 UART 触发 WS2812） |

---

## 作者

[TDT-cloud](https://github.com/TDT-cloud)


未完待续......
