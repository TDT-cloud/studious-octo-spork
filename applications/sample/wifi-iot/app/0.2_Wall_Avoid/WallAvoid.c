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
 * 0.2 超声避障 + 黑胶带围栏
 *
 * 对齐能跑通的单线程策略：
 *   - 黑边：高电平为边缘（与同事 IR_EDGE_VALUE=1 一致）
 *   - 直行舵机居中只测前方；遇障停住后再左右扫选方向
 *   - 黑边 / 超声同一状态机，避障转弯时持续看红外
 */

#define PIN_TRIG          WIFI_IOT_IO_NAME_GPIO_7
#define PIN_ECHO          WIFI_IOT_IO_NAME_GPIO_8
#define PIN_SG90          WIFI_IOT_IO_NAME_GPIO_2
#define PIN_TCRT_L        WIFI_IOT_IO_NAME_GPIO_13
#define PIN_TCRT_R        WIFI_IOT_IO_NAME_GPIO_14

#define HCSR_TIMEOUT_US   30000U
#define INVALID_DIST      (-1.0f)
#define WALL_STOP_CM      20.0f

/* 黑边 = 高电平（同事 IR_EDGE_VALUE = HI_GPIO_VALUE1） */
#define IR_EDGE_VALUE     WIFI_IOT_GPIO_VALUE1

#define SG90_PERIOD_US    20000U
#define SG90_LEFT_US      2400U
#define SG90_CENTER_US    1650U
#define SG90_RIGHT_US     900U
#define SG90_STEP_US      40U
#define SG90_SETTLE       6

#define START_SPD         150
#define CRUISE_SPD        130
#define BACK_SPD          150
#define TURN_SPD          130
#define TURN_FAST_SPD     150
#define TURN_SLOW_SPD     (-50)
#define MOTOR_SPD_MAX     150
#define SWAP_LR           1

#define SAMPLE_MS         50
#define BRAKE_MS          150
#define EDGE_BACK_MS      500
#define EDGE_TURN_MS      600
#define EDGE_SAFE_MS      200
#define START_BOOST_MS    50
#define WALL_BACK_MS      100
#define WALL_TURN_SLICE_MS 500
#define WALL_TURN_MAX_MS  900
#define SERVO_SETTLE_MS   80
#define RUN_TOTAL_US      (30U * 1000U * 1000U)

#define OS_TICK_MS        10
#define TASK_STACK        (1024 * 6)
#define TASK_PRIO         25

typedef enum {
    ST_FORWARD = 0,
    ST_BRAKE,
    ST_BACKWARD,
    ST_EDGE_TURN,
} CarState;

typedef enum {
    TURN_RIGHT = 0,
    TURN_LEFT,
} TurnDir;

uint8_t uart_sendbuf[20];

static unsigned long g_t0;
static osMutexId_t g_uartMtx;
static unsigned int g_servoDutyUs = SG90_CENTER_US;

static int TimeUp(void)
{
    return (hi_get_us() - g_t0) >= RUN_TOTAL_US;
}

static void DelayMs(unsigned int ms)
{
    unsigned int ticks = (ms + OS_TICK_MS - 1) / OS_TICK_MS;
    osDelay(ticks == 0 ? 1 : ticks);
}

/* ---------- 电机 ---------- */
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
    stm32motor_control(CRUISE_SPD, CRUISE_SPD);
}

static void CarBackward(void)
{
    stm32motor_control(-BACK_SPD, -BACK_SPD);
}

static void CarTurnLeft(void)
{
    stm32motor_control(-TURN_SPD, TURN_SPD);
}

static void CarTurnRight(void)
{
    stm32motor_control(TURN_SPD, -TURN_SPD);
}

static void CarObstacleTurnRight(void)
{
    stm32motor_control(TURN_FAST_SPD, TURN_SLOW_SPD);
}

static void CarStop(void)
{
    stm32motor_control(0, 0);
}

/* ---------- SG90：仅避障时摆头 ---------- */
static void ServoPulse(unsigned int dutyUs)
{
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(dutyUs);
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE0);
    hi_udelay(SG90_PERIOD_US - dutyUs);
}

static void ServoMoveTo(unsigned int targetDutyUs)
{
    int i;

    while (g_servoDutyUs != targetDutyUs) {
        if (g_servoDutyUs < targetDutyUs) {
            unsigned int next = g_servoDutyUs + SG90_STEP_US;
            g_servoDutyUs = (next > targetDutyUs) ? targetDutyUs : next;
        } else {
            unsigned int next = g_servoDutyUs - SG90_STEP_US;
            g_servoDutyUs = (next < targetDutyUs) ? targetDutyUs : next;
        }
        ServoPulse(g_servoDutyUs);
    }
    for (i = 0; i < SG90_SETTLE; i++) {
        ServoPulse(targetDutyUs);
    }
}

static void ServoCenter(void)
{
    ServoMoveTo(SG90_CENTER_US);
}

/* ---------- HC-SR04 ---------- */
static unsigned int WaitEcho(WifiIotGpioValue expect, unsigned int timeoutUs)
{
    WifiIotGpioValue value = WIFI_IOT_GPIO_VALUE0;
    unsigned int start = hi_get_us();

    while ((unsigned int)(hi_get_us() - start) < timeoutUs) {
        GpioGetInputVal(PIN_ECHO, &value);
        if (value == expect) {
            return hi_get_us();
        }
    }
    return 0;
}

static float ReadDistanceCm(void)
{
    unsigned int t0;
    unsigned int t1;
    unsigned int echo;

    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(20);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

    t0 = WaitEcho(WIFI_IOT_GPIO_VALUE1, HCSR_TIMEOUT_US);
    if (t0 == 0) {
        return INVALID_DIST;
    }
    t1 = WaitEcho(WIFI_IOT_GPIO_VALUE0, HCSR_TIMEOUT_US);
    if (t1 == 0 || t1 <= t0) {
        return INVALID_DIST;
    }
    echo = t1 - t0;
    return (float)echo * 0.034f / 2.0f;
}

/* ---------- 红外：高电平 = 黑边 ---------- */
typedef struct {
    WifiIotGpioValue left;
    WifiIotGpioValue right;
} IrState;

static IrState ReadIr(void)
{
    IrState s;

    GpioGetInputVal(PIN_TCRT_L, &s.left);
    GpioGetInputVal(PIN_TCRT_R, &s.right);
    return s;
}

static int IsEdge(const IrState *s)
{
    return (s->left == IR_EDGE_VALUE || s->right == IR_EDGE_VALUE);
}

static int IsSafe(const IrState *s)
{
    return (s->left != IR_EDGE_VALUE && s->right != IR_EDGE_VALUE);
}

static TurnDir EdgeTurnDir(const IrState *s)
{
    if (s->left == IR_EDGE_VALUE && s->right != IR_EDGE_VALUE) {
        return TURN_RIGHT;
    }
    if (s->right == IR_EDGE_VALUE && s->left != IR_EDGE_VALUE) {
        return TURN_LEFT;
    }
    return TURN_RIGHT;
}

/* ---------- 超声避障：停 → 扫左右 → 短退 → 转（转时看黑边） ---------- */
static void AvoidObstacle(void)
{
    unsigned int turnTime = 0;
    TurnDir dir = TURN_RIGHT;
    float leftD;
    float rightD;

    printf("[0.2] === WALL avoid ===\r\n");
    CarStop();
    DelayMs(100);

    ServoMoveTo(SG90_LEFT_US);
    DelayMs(SERVO_SETTLE_MS);
    leftD = ReadDistanceCm();

    ServoMoveTo(SG90_RIGHT_US);
    DelayMs(SERVO_SETTLE_MS);
    rightD = ReadDistanceCm();

    ServoCenter();
    DelayMs(SERVO_SETTLE_MS);

    if (leftD > rightD) {
        dir = TURN_LEFT;
    }
    printf("[0.2] scan L=%.1f R=%.1f turn=%s\r\n",
           leftD, rightD, (dir == TURN_LEFT) ? "L" : "R");

    CarBackward();
    DelayMs(WALL_BACK_MS);
    CarStop();
    DelayMs(60);

    while (turnTime < WALL_TURN_MAX_MS) {
        float d;
        IrState ir = ReadIr();

        if (IsEdge(&ir)) {
            CarStop();
            printf("[0.2] wall-turn aborted by tape L=%u R=%u\r\n",
                   (unsigned)ir.left, (unsigned)ir.right);
            return;
        }

        if (dir == TURN_LEFT) {
            CarTurnLeft();
        } else {
            CarObstacleTurnRight();
        }
        DelayMs(WALL_TURN_SLICE_MS);
        turnTime += WALL_TURN_SLICE_MS;

        CarStop();
        DelayMs(80);

        d = ReadDistanceCm();
        printf("[0.2] turn check d=%.1f\r\n", d);
        if (d > WALL_STOP_CM) {
            printf("[0.2] wall clear\r\n");
            break;
        }
    }

    CarStop();
    DelayMs(80);
    printf("[0.2] === WALL done ===\r\n");
}

/* ---------- 主状态机 ---------- */
static void DriveTask(void *arg)
{
    CarState state = ST_FORWARD;
    TurnDir turnDir = TURN_RIGHT;
    unsigned int elapsedMs = 0;
    unsigned int safeMs = 0;
    unsigned int forwardMs = 0;
    unsigned int reportMs = 0;
    IrState lastIr = { WIFI_IOT_GPIO_VALUE0, WIFI_IOT_GPIO_VALUE0 };

    (void)arg;
    DelayMs(300);
    g_t0 = hi_get_us();

    ServoCenter();
    printf("[0.2] start cruise=%d edge=HIGH sample=%dms\r\n", CRUISE_SPD, SAMPLE_MS);
    CarForwardStart();

    while (!TimeUp()) {
        IrState ir = ReadIr();
        float dist = INVALID_DIST;

        reportMs += SAMPLE_MS;

        if (ir.left != lastIr.left || ir.right != lastIr.right) {
            printf("[0.2] ir L=%u R=%u\r\n", (unsigned)ir.left, (unsigned)ir.right);
        }
        lastIr = ir;

        /* 直行时优先处理黑边 */
        if (IsEdge(&ir) && state == ST_FORWARD) {
            printf("[0.2] === TAPE hit, brake ===\r\n");
            CarStop();
            turnDir = EdgeTurnDir(&ir);
            state = ST_BRAKE;
            elapsedMs = 0;
            safeMs = 0;
        }

        if (state == ST_FORWARD) {
            dist = ReadDistanceCm();
        }

        if (reportMs >= 1000) {
            reportMs = 0;
            printf("[0.2] run ir L=%u R=%u d=%.1f st=%d\r\n",
                   (unsigned)ir.left, (unsigned)ir.right, dist, (int)state);
        }

        switch (state) {
            case ST_FORWARD:
                if (dist > 0.0f && dist <= WALL_STOP_CM) {
                    printf("[0.2] wall d=%.1f\r\n", dist);
                    AvoidObstacle();
                    /* 避障中若压到胶带已停车返回，交给下一轮红外处理 */
                    forwardMs = 0;
                    ir = ReadIr();
                    if (IsEdge(&ir)) {
                        CarStop();
                        turnDir = EdgeTurnDir(&ir);
                        state = ST_BRAKE;
                        elapsedMs = 0;
                        safeMs = 0;
                    }
                } else {
                    forwardMs += SAMPLE_MS;
                    if (forwardMs < START_BOOST_MS) {
                        CarForwardStart();
                    } else {
                        CarForward();
                    }
                }
                break;

            case ST_BRAKE:
                CarStop();
                elapsedMs += SAMPLE_MS;
                if (elapsedMs >= BRAKE_MS) {
                    printf("[0.2] tape back\r\n");
                    CarBackward();
                    state = ST_BACKWARD;
                    elapsedMs = 0;
                }
                break;

            case ST_BACKWARD:
                CarBackward();
                elapsedMs += SAMPLE_MS;
                if (elapsedMs >= EDGE_BACK_MS) {
                    printf("[0.2] tape turn %s\r\n",
                           (turnDir == TURN_LEFT) ? "L" : "R");
                    if (turnDir == TURN_LEFT) {
                        CarTurnLeft();
                    } else {
                        CarTurnRight();
                    }
                    state = ST_EDGE_TURN;
                    elapsedMs = 0;
                    safeMs = 0;
                }
                break;

            case ST_EDGE_TURN:
                if (turnDir == TURN_LEFT) {
                    CarTurnLeft();
                } else {
                    CarTurnRight();
                }
                elapsedMs += SAMPLE_MS;
                if (IsSafe(&ir)) {
                    safeMs += SAMPLE_MS;
                } else {
                    safeMs = 0;
                }
                if (elapsedMs >= EDGE_TURN_MS && safeMs >= EDGE_SAFE_MS) {
                    printf("[0.2] tape done, forward\r\n");
                    CarForwardStart();
                    state = ST_FORWARD;
                    elapsedMs = 0;
                    safeMs = 0;
                    forwardMs = 0;
                }
                break;

            default:
                CarStop();
                state = ST_FORWARD;
                elapsedMs = 0;
                safeMs = 0;
                forwardMs = 0;
                break;
        }

        DelayMs(SAMPLE_MS);
    }

    CarStop();
    ServoCenter();
    printf("[0.2] done\r\n");
    while (1) {
        CarStop();
        DelayMs(500);
    }
}

static void HwInit(void)
{
    GpioInit();

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_2, WIFI_IOT_IO_FUNC_GPIO_2_GPIO);
    GpioSetDir(PIN_SG90, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE0);

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_7, WIFI_IOT_IO_FUNC_GPIO_7_GPIO);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_8, WIFI_IOT_IO_FUNC_GPIO_8_GPIO);
    GpioSetDir(PIN_TRIG, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(PIN_ECHO, WIFI_IOT_GPIO_DIR_IN);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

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

    /* 舵机自检后回中 */
    ServoMoveTo(SG90_LEFT_US);
    ServoMoveTo(SG90_CENTER_US);
    ServoMoveTo(SG90_RIGHT_US);
    ServoCenter();
}

static void WallAvoid(void)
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
    printf("[0.2] single-thread: tape(HIGH)+wall(center)\r\n");
}
APP_FEATURE_INIT(WallAvoid);
