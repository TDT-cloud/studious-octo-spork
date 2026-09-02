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
 * 0.0 桌边巡航（约 60×60cm）：
 *   红外优先级最高 → 遇边立刻持续停车 → 刹稳后再慢速倒车 → 右转 → 确认安全 → 再直行。
 *   总运行 30s。
 */

#define PIN_TCRT_L       WIFI_IOT_IO_NAME_GPIO_13
#define PIN_TCRT_R       WIFI_IOT_IO_NAME_GPIO_14

#define RUN_TOTAL_US      (30U * 1000U * 1000U)
#define POLL_US           (500U)                /* 0.5ms，前进环用 hi_udelay */
#define STOP_HOLD_US      (400U * 1000U)
#define BACK_MAX_US       (1500U * 1000U)
#define BACK_EXTRA_US     (400U * 1000U)
#define WAIT_DESK_MAX_US  (2000U * 1000U)
#define TURN_US           (750U * 1000U)        /* 原地右转时长，偏大减小、不够再加大 */
#define STOP_GAP_US       (100U * 1000U)

/* 前进/倒车同速；DRIVE_TRIM 使左轮略快 */
#define DRIVE_SPD         65
#define DRIVE_TRIM        6                     /* 左 65 / 右 59 */
#define SWAP_LR           1
#define TURN_SPD          90                    /* 原地转：左正右反，速度翻倍 */

#define EDGE_IS_BLACK     0
#define SAFE_CONFIRM_CNT  3

uint8_t uart_sendbuf[20];
static unsigned long g_t0;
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

static void GetDriveSpeeds(int *left, int *right)
{
    *left = DRIVE_SPD;
    *right = DRIVE_SPD - DRIVE_TRIM;
    if (*right < 40) {
        *right = 40;
    }
}

static void car_forward(void)
{
    int left;
    int right;

    GetDriveSpeeds(&left, &right);
    stm32motor_control(left, right);
}

static void car_back(void)
{
    int left;
    int right;

    GetDriveSpeeds(&left, &right);
    stm32motor_control(-left, -right);
}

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
    g_safe_hit = 0;
}

static int OnDeskStable(void)
{
    if (ReadCliffRaw()) {
        g_safe_hit = 0;
    } else {
        g_safe_hit++;
    }
    return (g_safe_hit >= SAFE_CONFIRM_CNT);
}

/* 遇边后持续停车，绝不倒车 */
static void StopHoldAtEdge(void)
{
    unsigned long t0 = hi_get_us();

    while (!TimeUp() && (hi_get_us() - t0) < STOP_HOLD_US) {
        car_stop();
        hi_udelay(POLL_US);
    }
    printf("[0.0] hold done\r\n");
}

/* 刹稳后倒车到安全，再短距多退；结束后必须转弯 */
static void BackOffEdge(void)
{
    unsigned long t0 = hi_get_us();
    unsigned long extra0;

    EdgeStateReset();
    printf("[0.0] slow back until safe\r\n");
    car_back();

    while (!TimeUp()) {
        if (OnDeskStable()) {
            break;
        }
        if ((hi_get_us() - t0) >= BACK_MAX_US) {
            printf("[0.0] back timeout\r\n");
            break;
        }
        usleep(POLL_US * 2);
        car_back();
    }

    car_stop();
    SleepUntil(STOP_GAP_US);

    printf("[0.0] slow back extra\r\n");
    extra0 = hi_get_us();
    car_back();
    while (!TimeUp() && (hi_get_us() - extra0) < BACK_EXTRA_US) {
        if (ReadCliffRaw()) {
            printf("[0.0] back extra abort\r\n");
            break;
        }
        usleep(POLL_US * 2);
        car_back();
    }
    car_stop();
    SleepUntil(STOP_GAP_US);
    printf("[0.0] back done -> turn next\r\n");
}

/* 原地右转：左轮正转、右轮反转，持续 TURN_US */
static void TurnRight90(void)
{
    EdgeStateReset();
    printf("[0.0] spin right in-place\r\n");
    car_spin_right();
    SleepUntil(TURN_US);
    car_stop();
    SleepUntil(STOP_GAP_US);
    printf("[0.0] turn done\r\n");
}

static void ForwardUntilEdge(void)
{
    EdgeStateReset();
    printf("[0.0] forward\r\n");
    car_forward();

    while (!TimeUp()) {
        if (ReadCliffRaw()) {
            car_stop();
            car_stop();
            printf("[0.0] edge! STOP HOLD\r\n");
            StopHoldAtEdge();
            return;
        }
        car_forward();
        if (ReadCliffRaw()) {
            car_stop();
            car_stop();
            printf("[0.0] edge! STOP HOLD\r\n");
            StopHoldAtEdge();
            return;
        }
        hi_udelay(POLL_US);
    }
}


static int WaitUntilOnDesk(void)
{
    unsigned long t0 = hi_get_us();

    EdgeStateReset();
    car_stop();
    printf("[0.0] wait on desk\r\n");

    while (!TimeUp()) {
        if (OnDeskStable()) {
            printf("[0.0] on desk ok\r\n");
            return 1;
        }
        if ((hi_get_us() - t0) >= WAIT_DESK_MAX_US) {
            printf("[0.0] wait desk timeout\r\n");
            return 0;
        }
        car_stop();
        usleep(POLL_US);
    }
    return 0;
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

static void DeskEdgeTask(void)
{
    usleep(500 * 1000);
    g_t0 = hi_get_us();
    printf("[0.0] desk 60x60 start, run %u s\r\n", (unsigned)(RUN_TOTAL_US / 1000000U));

    if (!WaitUntilOnDesk()) {
        printf("[0.0] not on desk, stop\r\n");
        while (1) {
            car_stop();
            usleep(500 * 1000);
        }
    }

    /*
     * 固定顺序，不可跳过转弯：
     *   前进 → 遇边停 → 倒车 → 右转 → 确认安全 → 再前进
     */
    while (!TimeUp()) {
        ForwardUntilEdge();
        if (TimeUp()) {
            break;
        }

        BackOffEdge();
        if (TimeUp()) {
            break;
        }

        TurnRight90();
        WaitUntilOnDesk();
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
