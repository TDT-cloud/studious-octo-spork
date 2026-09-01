#include <stdio.h>
#include <unistd.h>
#include "ohos_init.h"
#include "cmsis_os2.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"
#include "wifiiot_uart.h"
#include "hi_io.h"
#include "hi_time.h"

/*
 * 0.0 桌边巡航：
 *   缓慢连续直行 → 红外遇边立刻停车 → 倒退一点 → 原地右转约 90° → 再直行 …
 *   总运行 30s 后停车。
 *
 * 传感器：TCRT5000 左右（GPIO13 / GPIO14），朝下判悬空。
 * 电机：UART2 → STM32（目标速度帧；PID 在 STM32 侧）。
 *
 * 判边：任一侧读到「黑」(低电平) 视为悬空。若桌面/悬空电平相反，改 EDGE_IS_BLACK。
 */

#define PIN_TCRT_L       WIFI_IOT_IO_NAME_GPIO_13
#define PIN_TCRT_R       WIFI_IOT_IO_NAME_GPIO_14

#define RUN_TOTAL_US     (30U * 1000U * 1000U) /* 总运行 30s */
#define POLL_US          (2U * 1000U)          /* 2ms 扫红外 */
#define BACK_MAX_US      (2500U * 1000U)       /* 后退直到离开桌边，最长 */
#define BACK_EXTRA_US    (2000U * 1000U)       /* 离开桌边后再多退 */
#define EMERGENCY_BACK_US (250U * 1000U)       /* 遇边先急退，防止冲出桌面 */
#define TURN_US          (350U * 1000U)        /* 右转约 90° */
#define STOP_GAP_US      (80U * 1000U)         /* 换向短停 */

/*
 * 朝下红外只有探头悬空才跳变，车速快会冲出一段才停住。
 * 前进降速 + 遇边立刻急退。左右接反用 SWAP_LR。
 */
#define FORWARD_SPD      40                    /* 降速，缩短制动距离 */
#define FORWARD_TRIM     20
#define SWAP_LR          1
#define BACK_SPD         70
#define EMERGENCY_BACK_SPD 100                 /* 急退速度 */
#define TURN_SPD         40

/* 0：高电平=悬空 */
#define EDGE_IS_BLACK    0

/* 回到桌面需连续确认；前进遇边用原始电平一次即停 */
#define SAFE_CONFIRM_CNT 2

uint8_t uart_sendbuf[20];
static unsigned long g_t0;
static int g_edge_hit;
static int g_safe_hit;

static int TimeUp(void)
{
    return (hi_get_us() - g_t0) >= RUN_TOTAL_US;
}

static void SleepUntil(unsigned long us)
{
    unsigned long start = hi_get_us();
    while ((hi_get_us() - start) < us) {
        if (TimeUp()) {
            return;
        }
        usleep(10 * 1000);
    }
}

void stm32motor_control(int motorA, int motorB)
{
    uint8_t A_dir = 0;
    uint8_t B_dir = 0;

#if SWAP_LR
    {
        int tmp = motorA;
        motorA = motorB;
        motorB = tmp;
    }
#endif

    if (motorA < 0) {
        A_dir = 1;
        motorA = -motorA;
    }
    if (motorB < 0) {
        B_dir = 1;
        motorB = -motorB;
    }
    if (motorA > 150) {
        motorA = 150;
    }
    if (motorB > 150) {
        motorB = 150;
    }

    uart_sendbuf[0] = 0xFC;
    uart_sendbuf[1] = A_dir;
    uart_sendbuf[2] = (uint8_t)motorA;
    uart_sendbuf[3] = B_dir;
    uart_sendbuf[4] = (uint8_t)motorB;
    uart_sendbuf[5] = 0xFD;

    UartWrite(WIFI_IOT_UART_IDX_2, (unsigned char *)uart_sendbuf, 6);
}

static void car_forward(void)
{
    int left = FORWARD_SPD;
    int right = FORWARD_SPD - FORWARD_TRIM;
    if (right < 5) {
        right = 5;
    }
    /* 左快、右慢，抑制往左偏 */
    stm32motor_control(left, right);
}

static void car_back(void)
{
    stm32motor_control(-BACK_SPD, -BACK_SPD);
}

/* 原地右转：左正右反 */
static void car_spin_right(void)
{
    stm32motor_control(TURN_SPD, -TURN_SPD);
}

static void car_stop(void)
{
    stm32motor_control(0, 0);
}

static int IsEdgeLevel(WifiIotGpioValue v)
{
#if EDGE_IS_BLACK
    return (v == WIFI_IOT_GPIO_VALUE0);
#else
    return (v == WIFI_IOT_GPIO_VALUE1);
#endif
}

static int ReadCliffRaw(void)
{
    WifiIotGpioValue left;
    WifiIotGpioValue right;

    GpioGetInputVal(PIN_TCRT_L, &left);
    GpioGetInputVal(PIN_TCRT_R, &right);
    return IsEdgeLevel(left) || IsEdgeLevel(right);
}

static void EdgeStateReset(void)
{
    g_edge_hit = 0;
    g_safe_hit = 0;
}

/* 后退时：连续确认已回到桌面 */
static int OnDeskStable(void)
{
    if (ReadCliffRaw()) {
        g_safe_hit = 0;
        g_edge_hit++;
    } else {
        g_safe_hit++;
        g_edge_hit = 0;
    }
    return (g_safe_hit >= SAFE_CONFIRM_CNT);
}

/* 后退直到两侧都回到桌面，再多退一点；超时则停 */
static void BackOffEdge(void)
{
    unsigned long t0 = hi_get_us();

    EdgeStateReset();
    printf("[0.0] back until safe\r\n");
    car_back();

    while (!TimeUp()) {
        if (OnDeskStable()) {
            printf("[0.0] back safe, extra\r\n");
            SleepUntil(BACK_EXTRA_US);
            break;
        }
        if ((hi_get_us() - t0) >= BACK_MAX_US) {
            printf("[0.0] back timeout\r\n");
            break;
        }
        usleep(POLL_US);
        car_back();
    }

    car_stop();
}

static void HwInit(void)
{
    GpioInit();

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_13, WIFI_IOT_IO_FUNC_GPIO_13_GPIO);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
    GpioSetDir(PIN_TCRT_L, WIFI_IOT_GPIO_DIR_IN);
    GpioSetDir(PIN_TCRT_R, WIFI_IOT_GPIO_DIR_IN);

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_11, WIFI_IOT_IO_FUNC_GPIO_11_UART2_TXD);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_12, WIFI_IOT_IO_FUNC_GPIO_12_UART2_RXD);

    WifiIotUartAttribute uart_attr2 = {
        .baudRate = 115200,
        .dataBits = 8,
        .stopBits = 1,
        .parity = 0,
    };
    UartInit(WIFI_IOT_UART_IDX_2, &uart_attr2, NULL);
}

static void car_emergency_back(void)
{
    stm32motor_control(-EMERGENCY_BACK_SPD, -EMERGENCY_BACK_SPD);
}

static void DeskEdgeTask(void)
{
    usleep(500 * 1000); /* 等 STM32 就绪 */
    g_t0 = hi_get_us();
    printf("[0.0] desk edge start, run %u s\r\n", (unsigned)(RUN_TOTAL_US / 1000000U));

    while (!TimeUp()) {
        printf("[0.0] forward\r\n");
        EdgeStateReset();
        car_forward();

        /* 原始电平一次悬空就停，尽快刹住 */
        while (!TimeUp()) {
            if (ReadCliffRaw()) {
                car_stop();
                car_stop();
                printf("[0.0] edge! emergency back\r\n");
                car_emergency_back();
                SleepUntil(EMERGENCY_BACK_US);
                car_stop();
                break;
            }
            usleep(POLL_US);
            car_forward();
        }

        if (TimeUp()) {
            break;
        }

        BackOffEdge();
        SleepUntil(STOP_GAP_US);
        if (TimeUp()) {
            break;
        }

        printf("[0.0] turn right\r\n");
        EdgeStateReset();
        car_spin_right();
        SleepUntil(TURN_US);
        car_stop();
        SleepUntil(STOP_GAP_US);
        EdgeStateReset();
    }

    car_stop();
    printf("[0.0] done, stop\r\n");
    while (1) {
        car_stop();
        usleep(500 * 1000);
    }
}

static void DeskEdge(void)
{
    osThreadAttr_t attr;

    HwInit();

    attr.name = "DeskEdgeTask";
    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = 1024 * 4;
    attr.priority = 25;

    if (osThreadNew((osThreadFunc_t)DeskEdgeTask, NULL, &attr) == NULL) {
        printf("Failed to create DeskEdgeTask!\n");
    }
}

APP_FEATURE_INIT(DeskEdge);
