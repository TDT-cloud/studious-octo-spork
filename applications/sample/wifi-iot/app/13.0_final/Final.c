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
 * 13.0 黑胶带循迹 + 岔路
 *
 * 跟线：左右 TCRT 差速纠偏。
 * 岔路：双红外同时压黑并持续一段时间，视为路口。
 *       第 1 个路口强制向左，第 2 个强制向右。之后只跟线。
 * 终点：不处理。
 */

#define PIN_TCRT_L        WIFI_IOT_IO_NAME_GPIO_13
#define PIN_TCRT_R        WIFI_IOT_IO_NAME_GPIO_14

#define LINE_BLACK        WIFI_IOT_GPIO_VALUE1

#define BASE_SPD          130
#define START_SPD         150
#define TURN_OUT_SPD      150
#define TURN_IN_SPD       15
#define MOTOR_SPD_MAX     150
#define SWAP_LR           1

#define START_BOOST_MS    250
#define FORK_ARM_MS       800
#define FORK_HOLD_MS      80
#define FORK_TURN_MIN_MS  180
#define FORK_TURN_MAX_MS  450
#define FORK1_IN_SPD      (-80)
#define FORK1_OUT_SPD     150
#define FORK1_TURN_MIN_MS 450
#define FORK1_TURN_MAX_MS 850
#define FORK_IGNORE_MS    700
#define SAMPLE_MS         20
#define OS_TICK_MS        10
#define TASK_STACK        (1024 * 4)
#define TASK_PRIO         25

typedef enum {
    DIR_STRAIGHT = 0,
    DIR_LEFT,
    DIR_RIGHT,
} FollowDir;

uint8_t uart_sendbuf[20];
static osMutexId_t g_uartMtx;
static FollowDir g_lastDir = DIR_STRAIGHT;
static unsigned int g_forkCount;

static void DelayMs(unsigned int ms)
{
    unsigned int ticks = (ms + OS_TICK_MS - 1) / OS_TICK_MS;
    osDelay(ticks == 0 ? 1 : ticks);
}

static void stm32motor_control(int motorA, int motorB)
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
    if (motorA > MOTOR_SPD_MAX) {
        motorA = MOTOR_SPD_MAX;
    }
    if (motorB > MOTOR_SPD_MAX) {
        motorB = MOTOR_SPD_MAX;
    }

    uart_sendbuf[0] = 0xFC;
    uart_sendbuf[1] = A_dir;
    uart_sendbuf[2] = (uint8_t)motorA;
    uart_sendbuf[3] = B_dir;
    uart_sendbuf[4] = (uint8_t)motorB;
    uart_sendbuf[5] = 0xFD;

    if (g_uartMtx) {
        osMutexAcquire(g_uartMtx, osWaitForever);
    }
    UartWrite(WIFI_IOT_UART_IDX_2, (unsigned char *)uart_sendbuf, 6);
    if (g_uartMtx) {
        osMutexRelease(g_uartMtx);
    }
}

static void CarForwardStart(void)
{
    stm32motor_control(START_SPD, START_SPD);
}

static void CarForward(void)
{
    stm32motor_control(BASE_SPD, BASE_SPD);
}

static void CarTurnLeft(void)
{
    stm32motor_control(TURN_IN_SPD, TURN_OUT_SPD);
}

static void CarTurnRight(void)
{
    stm32motor_control(TURN_OUT_SPD, TURN_IN_SPD);
}

/* 第 1 岔口大角度左转：内侧反转，接近原地拧 */
static void CarForkLeft(void)
{
    stm32motor_control(FORK1_IN_SPD, FORK1_OUT_SPD);
}

static void ApplyForkTurn(FollowDir dir)
{
    if (g_forkCount == 1) {
        CarForkLeft();
        return;
    }
    if (dir == DIR_LEFT) {
        CarTurnLeft();
    } else {
        CarTurnRight();
    }
}

static unsigned int ForkTurnMinMs(void)
{
    return (g_forkCount == 1) ? FORK1_TURN_MIN_MS : FORK_TURN_MIN_MS;
}

static unsigned int ForkTurnMaxMs(void)
{
    return (g_forkCount == 1) ? FORK1_TURN_MAX_MS : FORK_TURN_MAX_MS;
}

typedef struct {
    int leftBlack;
    int rightBlack;
} LineState;

static LineState ReadLine(void)
{
    LineState s;
    WifiIotGpioValue left;
    WifiIotGpioValue right;

    GpioGetInputVal(PIN_TCRT_L, &left);
    GpioGetInputVal(PIN_TCRT_R, &right);
    s.leftBlack = (left == LINE_BLACK);
    s.rightBlack = (right == LINE_BLACK);
    return s;
}

static void ApplyFollow(const LineState *s)
{
    if (s->leftBlack && s->rightBlack) {
        CarForward();
        g_lastDir = DIR_STRAIGHT;
        return;
    }

    if (s->leftBlack && !s->rightBlack) {
        CarTurnLeft();
        g_lastDir = DIR_LEFT;
        return;
    }

    if (!s->leftBlack && s->rightBlack) {
        CarTurnRight();
        g_lastDir = DIR_RIGHT;
        return;
    }

    CarForward();
}

static FollowDir NextForkDir(void)
{
    if (g_forkCount == 0) {
        return DIR_LEFT;
    }
    return DIR_RIGHT;
}

static int ForkOnChosenBranch(const LineState *s, FollowDir dir)
{
    if (dir == DIR_LEFT) {
        return s->leftBlack && !s->rightBlack;
    }
    return s->rightBlack && !s->leftBlack;
}

static void DriveTask(void *arg)
{
    LineState last = { 0, 0 };
    unsigned int reportMs = 0;
    unsigned int runMs = 0;
    unsigned int bothBlackMs = 0;
    unsigned int forkTurnMs = 0;
    unsigned int forkIgnoreMs = 0;
    FollowDir forkDir = DIR_LEFT;

    (void)arg;
    DelayMs(400);
    printf("[13.0] follow+fork start=%d cruise=%d L then R\r\n",
           START_SPD, BASE_SPD);

    CarForwardStart();

    while (1) {
        LineState s = ReadLine();

        if (s.leftBlack != last.leftBlack || s.rightBlack != last.rightBlack) {
            printf("[13.0] ir L=%d R=%d fork=%u\r\n",
                   s.leftBlack, s.rightBlack, g_forkCount);
        }
        last = s;

        runMs += SAMPLE_MS;
        if (forkIgnoreMs > SAMPLE_MS) {
            forkIgnoreMs -= SAMPLE_MS;
        } else {
            forkIgnoreMs = 0;
        }

        if (runMs < START_BOOST_MS) {
            CarForwardStart();
            DelayMs(SAMPLE_MS);
            continue;
        }

        if (forkTurnMs > 0) {
            ApplyForkTurn(forkDir);
            forkTurnMs += SAMPLE_MS;
            if ((forkTurnMs >= ForkTurnMinMs() && ForkOnChosenBranch(&s, forkDir)) ||
                forkTurnMs >= ForkTurnMaxMs()) {
                printf("[13.0] fork %u settle %s t=%u\r\n",
                       g_forkCount,
                       (forkDir == DIR_LEFT) ? "L" : "R",
                       forkTurnMs);
                forkTurnMs = 0;
            }
            reportMs += SAMPLE_MS;
            DelayMs(SAMPLE_MS);
            continue;
        }

        if (g_forkCount < 2 && forkIgnoreMs == 0 && runMs >= FORK_ARM_MS) {
            if (s.leftBlack && s.rightBlack) {
                bothBlackMs += SAMPLE_MS;
                if (bothBlackMs >= FORK_HOLD_MS) {
                    forkDir = NextForkDir();
                    g_forkCount++;
                    bothBlackMs = 0;
                    forkTurnMs = SAMPLE_MS;
                    forkIgnoreMs = ForkTurnMaxMs() + FORK_IGNORE_MS;
                    printf("[13.0] === FORK %u go %s ===\r\n",
                           g_forkCount,
                           (forkDir == DIR_LEFT) ? "L" : "R");
                    ApplyForkTurn(forkDir);
                    DelayMs(SAMPLE_MS);
                    continue;
                }
            } else {
                bothBlackMs = 0;
            }
        } else {
            bothBlackMs = 0;
        }

        ApplyFollow(&s);

        reportMs += SAMPLE_MS;
        if (reportMs >= 1000) {
            reportMs = 0;
            printf("[13.0] run L=%d R=%d last=%d fork=%u\r\n",
                   s.leftBlack, s.rightBlack, (int)g_lastDir, g_forkCount);
        }

        DelayMs(SAMPLE_MS);
    }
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

    {
        WifiIotUartAttribute uart_attr2 = {
            .baudRate = 115200,
            .dataBits = 8,
            .stopBits = 1,
            .parity = 0,
        };
        UartInit(WIFI_IOT_UART_IDX_2, &uart_attr2, NULL);
    }
}

static void Final(void)
{
    osThreadAttr_t attr;

    g_uartMtx = osMutexNew(NULL);
    HwInit();

    attr.name = "DriveTask";
    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = TASK_STACK;
    attr.priority = TASK_PRIO;

    if (osThreadNew((osThreadFunc_t)DriveTask, NULL, &attr) == NULL) {
        printf("Failed DriveTask\n");
    }
    printf("[13.0] follow + fork1=L fork2=R, no end stop\r\n");
}
APP_FEATURE_INIT(Final);
