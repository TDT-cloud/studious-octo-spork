/**
 * 10.0 小车多线程总控骨架
 *
 * 引脚规划（避免与旧实验硬冲突）：
 *   GPIO2       SG90 舵机
 *   GPIO7 / 8   HC-SR04 超声波 Trig / Echo
 *   GPIO9 / 10  I2C0（OLED + SHT20 + AP3216C）
 *   GPIO0 / 1   UART1 @115200 → STM32（发 HELLO 点亮车身 WS2812）
 *   GPIO13      TCRT5000 左巡线（右巡线 GPIO14 与 LED 共用，开灯时 R 读数不可靠）
 *   GPIO11/12/14 LED（与 9.0 一致，三路更亮）
 *
 * 启用方式：在 app/BUILD.gn 的 features 里改为：
 *   "10.0_Car_Multi:Car",
 * （当前未改根 BUILD.gn，需你手动打开）
 *
 * 6.0 暂缺，预留占位注释。
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "ohos_init.h"
#include "cmsis_os2.h"
#include "wifiiot_errno.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"
#include "wifiiot_uart.h"
#include "wifiiot_watchdog.h"
#include "hi_io.h"
#include "hi_time.h"

#include "hal_bsp_sht20.h"
#include "hal_bsp_ap3216c.h"
#include "hal_bsp_ssd1306.h"

/* ---------- 引脚 ---------- */
#define PIN_SG90        2
#define PIN_TRIG        7
#define PIN_ECHO        8
#define PIN_TCRT_L      13
#define PIN_TCRT_R      14
#define PIN_LED1        WIFI_IOT_IO_NAME_GPIO_11
#define PIN_LED2        WIFI_IOT_IO_NAME_GPIO_12
#define PIN_LED3        WIFI_IOT_IO_NAME_GPIO_14

#define HCSR_TIMEOUT_US 30000
#define ALS_DARK_THRESHOLD 100

/* ---------- 共享状态 ---------- */
typedef struct {
    int leftBlack;
    int rightBlack;
    float distanceCm;
    float temperature;
    float humidity;
    uint16_t ir;
    uint16_t als;
    uint16_t ps;
    uint8_t servoAngle; /* 0 / 45 / 90 / 135 / 180 */
    int isDark;
} CarState;

static CarState g_state;
static osMutexId_t g_stateMutex;
static osMutexId_t g_i2cMutex;
static osMutexId_t g_servoMutex;

static void StateLock(void)
{
    if (g_stateMutex) {
        osMutexAcquire(g_stateMutex, osWaitForever);
    }
}

static void StateUnlock(void)
{
    if (g_stateMutex) {
        osMutexRelease(g_stateMutex);
    }
}

static void I2cLock(void)
{
    if (g_i2cMutex) {
        osMutexAcquire(g_i2cMutex, osWaitForever);
    }
}

static void I2cUnlock(void)
{
    if (g_i2cMutex) {
        osMutexRelease(g_i2cMutex);
    }
}

/* ---------- 硬件初始化（只做一次） ---------- */
static void BoardInit(void)
{
    GpioInit();
    WatchDogDisable();

    /* 舵机 */
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_2, WIFI_IOT_IO_FUNC_GPIO_2_GPIO);
    GpioSetDir(PIN_SG90, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE0);

    /* 超声波 */
    hi_io_set_func(PIN_TRIG, HI_IO_FUNC_GPIO_7_GPIO);
    hi_io_set_func(PIN_ECHO, HI_IO_FUNC_GPIO_8_GPIO);
    GpioSetDir(PIN_TRIG, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(PIN_ECHO, WIFI_IOT_GPIO_DIR_IN);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

    /* 左巡线；右巡线脚 GPIO14 兼做 LED3，先按输入配好 */
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_13, WIFI_IOT_IO_FUNC_GPIO_13_GPIO);
    GpioSetDir(PIN_TCRT_L, WIFI_IOT_GPIO_DIR_IN);

    /* LED 三路（11/12/14），开机连闪 3 次便于辨认 */
    IoSetFunc(PIN_LED1, WIFI_IOT_IO_FUNC_GPIO_11_GPIO);
    IoSetFunc(PIN_LED2, WIFI_IOT_IO_FUNC_GPIO_12_GPIO);
    IoSetFunc(PIN_LED3, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
    GpioSetDir(PIN_LED1, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(PIN_LED2, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(PIN_LED3, WIFI_IOT_GPIO_DIR_OUT);
    for (int i = 0; i < 3; i++) {
        GpioSetOutputVal(PIN_LED1, 1);
        GpioSetOutputVal(PIN_LED2, 1);
        GpioSetOutputVal(PIN_LED3, 1);
        hi_udelay(150000);
        GpioSetOutputVal(PIN_LED1, 0);
        GpioSetOutputVal(PIN_LED2, 0);
        GpioSetOutputVal(PIN_LED3, 0);
        hi_udelay(100000);
    }

    /* UART1：对接 STM32 底盘，波特率须 115200（08.25 炫彩灯协议） */
    WifiIotUartAttribute uartAttr = {
        .baudRate = 115200,
        .dataBits = 8,
        .stopBits = 1,
        .parity = 0,
    };
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_0, WIFI_IOT_IO_FUNC_GPIO_0_UART1_TXD);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_1, WIFI_IOT_IO_FUNC_GPIO_1_UART1_RXD);
    if (UartInit(WIFI_IOT_UART_IDX_1, &uartAttr, NULL) != WIFI_IOT_SUCCESS) {
        printf("[Car] UART1 init failed\r\n");
    } else {
        /* 上电触发一次车身 WS2812（STM32 收到 HELLO 后跑马灯） */
        const char *hello = "HELLO";
        UartWrite(WIFI_IOT_UART_IDX_1, (unsigned char *)hello, strlen(hello));
        printf("[Car] UART HELLO sent (car WS2812)\r\n");
    }

    /* I2C 设备：各 Init 内部会配 GPIO9/10 并 I2cInit，只初始化一次顺序即可 */
    I2cLock();
    SHT20_Init();
    AP3216C_Init();
    SSD1306_Init();
    SSD1306_CLS();
    SSD1306_ShowStr(0, 0, (uint8_t *)"  QST CAR 10 ", 16);
    I2cUnlock();

    printf("[Car] BoardInit done\r\n");
}

/* ---------- 舵机（来自 3.0） ---------- */
static void ServoPulse(unsigned int dutyUs)
{
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(dutyUs);
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE0);
    hi_udelay(20000 - dutyUs);
}

static void ServoGoto(uint8_t angle)
{
    unsigned int duty = 1500;
    switch (angle) {
        case 0:   duty = 500;  break;
        case 45:  duty = 1000; break;
        case 90:  duty = 1500; break;
        case 135: duty = 2000; break;
        case 180: duty = 2500; break;
        default:  duty = 1500; break;
    }
    if (g_servoMutex) {
        osMutexAcquire(g_servoMutex, osWaitForever);
    }
    for (int i = 0; i < 20; i++) {
        ServoPulse(duty);
    }
    if (g_servoMutex) {
        osMutexRelease(g_servoMutex);
    }
    StateLock();
    g_state.servoAngle = angle;
    StateUnlock();
}

/* ---------- 超声波（来自 4.0） ---------- */
static float ReadDistanceCm(void)
{
    WifiIotGpioValue value = WIFI_IOT_GPIO_VALUE0;
    unsigned long startTime = 0;
    unsigned long time = 0;
    unsigned long waitStart = 0;
    unsigned int flag = 0;

    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(20);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

    waitStart = hi_get_us();
    while (1) {
        if ((hi_get_us() - waitStart) > HCSR_TIMEOUT_US) {
            return -1.0f;
        }
        GpioGetInputVal(PIN_ECHO, &value);
        if (value == WIFI_IOT_GPIO_VALUE1 && flag == 0) {
            startTime = hi_get_us();
            flag = 1;
        }
        if (value == WIFI_IOT_GPIO_VALUE0 && flag == 1) {
            time = hi_get_us() - startTime;
            break;
        }
    }
    return time * 0.034f / 2;
}

/* ==================== 业务线程 ==================== */

/* 2.0 巡线 */
static void ThreadTcrt(void *arg)
{
    (void)arg;
    WifiIotGpioValue v;
    while (1) {
        int left = 0;
        int right = 0;
        GpioGetInputVal(PIN_TCRT_L, &v);
        left = (v == WIFI_IOT_GPIO_VALUE0);

        /* GPIO14 兼 LED：读巡线前切回输入 */
        IoSetFunc(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
        GpioSetDir(PIN_TCRT_R, WIFI_IOT_GPIO_DIR_IN);
        GpioGetInputVal(PIN_TCRT_R, &v);
        right = (v == WIFI_IOT_GPIO_VALUE0);

        StateLock();
        g_state.leftBlack = left;
        g_state.rightBlack = right;
        StateUnlock();

        osDelay(10); /* 100ms */
    }
}

/* 4.0 超声波 */
static void ThreadHcsr04(void *arg)
{
    (void)arg;
    while (1) {
        float d = ReadDistanceCm();
        StateLock();
        g_state.distanceCm = d;
        StateUnlock();

        /* 近距离时把舵机摆到一侧示意避障（可按实车改） */
        if (d >= 0 && d < 15.0f) {
            ServoGoto(45);
        } else if (d >= 15.0f) {
            ServoGoto(90);
        }
        osDelay(20); /* 200ms */
    }
}

/* 8.0 温湿度 */
static void ThreadSht20(void *arg)
{
    (void)arg;
    float t = 0, h = 0;
    while (1) {
        I2cLock();
        SHT20_ReadData(&t, &h);
        I2cUnlock();

        StateLock();
        g_state.temperature = t;
        g_state.humidity = h;
        StateUnlock();
        osDelay(100); /* 1s */
    }
}

static void LedSetAll(WifiIotGpioValue val)
{
    /* 开灯前确保 14 为输出（可能被巡线读改过） */
    IoSetFunc(PIN_LED3, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
    GpioSetDir(PIN_LED3, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(PIN_LED1, val);
    GpioSetOutputVal(PIN_LED2, val);
    GpioSetOutputVal(PIN_LED3, val);
}

/* 通知 STM32 点亮车身 WS2812 前后灯（08.25：串口 HELLO） */
static void CarWs2812Trigger(void)
{
    const char *hello = "HELLO";
    UartWrite(WIFI_IOT_UART_IDX_1, (unsigned char *)hello, strlen(hello));
    printf("[Car] WS2812 trigger HELLO\r\n");
}

/* 9.0 光感：天黑触发车身炫彩灯 + 板载 GPIO 灯 */
static void ThreadAp3216c(void *arg)
{
    (void)arg;
    uint16_t ir = 0, als = 0, ps = 0;
    int blinkOn = 1;
    int lastDark = 0;
    int darkHold = 0;
    while (1) {
        I2cLock();
        AP3216C_ReadData(&ir, &als, &ps);
        I2cUnlock();

        int dark = (als < ALS_DARK_THRESHOLD) ? 1 : 0;
        if (dark) {
            LedSetAll(blinkOn ? WIFI_IOT_GPIO_VALUE1 : WIFI_IOT_GPIO_VALUE0);
            blinkOn = !blinkOn;
            /* 刚变天黑立刻触发；持续天黑每约 3s 再触发一轮跑马灯 */
            if (!lastDark || darkHold >= 15) {
                CarWs2812Trigger();
                darkHold = 0;
            } else {
                darkHold++;
            }
        } else {
            LedSetAll(WIFI_IOT_GPIO_VALUE0);
            blinkOn = 1;
            darkHold = 0;
        }
        lastDark = dark;

        StateLock();
        g_state.ir = ir;
        g_state.als = als;
        g_state.ps = ps;
        g_state.isDark = dark;
        StateUnlock();
        osDelay(20); /* 200ms */
    }
}

/* 7/9 OLED 刷新 */
static void ThreadOled(void *arg)
{
    (void)arg;
    uint8_t line[24];
    CarState snap;
    while (1) {
        StateLock();
        snap = g_state;
        StateUnlock();

        I2cLock();
        memset(line, 0, sizeof(line));
        if (snap.distanceCm >= 0) {
            sprintf((char *)line, "D:%.0fcm S:%d ", snap.distanceCm, snap.servoAngle);
        } else {
            sprintf((char *)line, "D:-- S:%d   ", snap.servoAngle);
        }
        SSD1306_ShowStr(0, 2, line, 16);

        memset(line, 0, sizeof(line));
        sprintf((char *)line, "T:%.1f H:%.0f ", snap.temperature, snap.humidity);
        SSD1306_ShowStr(0, 4, line, 16);

        memset(line, 0, sizeof(line));
        sprintf((char *)line, "L%dR%d ALS:%d", snap.leftBlack, snap.rightBlack, snap.als);
        SSD1306_ShowStr(0, 6, line, 16);
        I2cUnlock();

        osDelay(100); /* 1s */
    }
}

/* 状态只走 printf（调试口）；勿往 UART1 狂发，避免误触发 STM32 车灯 */
static void ThreadUart(void *arg)
{
    (void)arg;
    char buff[128];
    CarState snap;
    while (1) {
        StateLock();
        snap = g_state;
        StateUnlock();

        memset(buff, 0, sizeof(buff));
        sprintf(buff,
                "D=%.1f L=%d R=%d T=%.1f H=%.1f ALS=%d %s ANG=%d\r\n",
                snap.distanceCm, snap.leftBlack, snap.rightBlack,
                snap.temperature, snap.humidity, snap.als,
                snap.isDark ? "DARK" : "BRIGHT", snap.servoAngle);
        printf("%s", buff);
        osDelay(100); /* 1s */
    }
}

/*
 * 6.0 占位：实验目录尚未提供。
 * 补齐后在此增加 ThreadXxx，并在 CarEntry 里 osThreadNew。
 */
#if 0
static void ThreadExp60(void *arg)
{
    (void)arg;
    while (1) {
        osDelay(100);
    }
}
#endif

/* ---------- 入口 ---------- */
static void CarEntry(void)
{
    memset(&g_state, 0, sizeof(g_state));
    g_state.distanceCm = -1.0f;
    g_state.servoAngle = 90;

    g_stateMutex = osMutexNew(NULL);
    g_i2cMutex = osMutexNew(NULL);
    g_servoMutex = osMutexNew(NULL);

    BoardInit();
    ServoGoto(90);

    osThreadAttr_t attr = {0};
    attr.stack_size = 1024 * 4;
    attr.priority = 25;

    attr.name = "Tcrt";
    osThreadNew((osThreadFunc_t)ThreadTcrt, NULL, &attr);

    attr.name = "Hcsr04";
    attr.stack_size = 1024 * 6;
    attr.priority = 26;
    osThreadNew((osThreadFunc_t)ThreadHcsr04, NULL, &attr);

    attr.name = "Sht20";
    attr.stack_size = 1024 * 4;
    attr.priority = 24;
    osThreadNew((osThreadFunc_t)ThreadSht20, NULL, &attr);

    attr.name = "Ap3216c";
    osThreadNew((osThreadFunc_t)ThreadAp3216c, NULL, &attr);

    attr.name = "Oled";
    osThreadNew((osThreadFunc_t)ThreadOled, NULL, &attr);

    attr.name = "Uart";
    osThreadNew((osThreadFunc_t)ThreadUart, NULL, &attr);

    printf("[Car] all threads started\r\n");
}

APP_FEATURE_INIT(CarEntry);