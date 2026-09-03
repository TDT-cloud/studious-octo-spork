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
 * 0.2 地面超声波避障 + 舵机摆头：
 *   前进中 SG90 带动 HC-SR04 扫左/中/右，任一侧 ≤ WALL_STOP_CM →
 *   停车 → 倒车 → 右转 → 确认安全 → 再直行。
 *   总运行 30s。
 */

#define PIN_TRIG          WIFI_IOT_IO_NAME_GPIO_7
#define PIN_ECHO          WIFI_IOT_IO_NAME_GPIO_8
#define PIN_SG90          WIFI_IOT_IO_NAME_GPIO_2
#define HCSR_TIMEOUT_US   30000U

#define WALL_STOP_CM      20.0f
#define WALL_SAFE_CM      30.0f
#define SAFE_CONFIRM_CNT  3

#define RUN_TOTAL_US      (30U * 1000U * 1000U)
#define POLL_US           (20U * 1000U)
#define STOP_HOLD_US      (400U * 1000U)
#define BACK_US           (700U * 1000U)        /* 单次倒车固定时长，跑满，不提前结束 */
#define WAIT_CLEAR_MAX_US (2000U * 1000U)
#define TURN_US           (450U * 1000U)        /* 强制跑满 */
#define STOP_GAP_US       (150U * 1000U)

#define DRIVE_SPD         255
#define DRIVE_TRIM        50                    /* 左 205 / 右 255，微调残留左偏 */
#define SWAP_LR           1
#define TURN_SPD          255
#define MOTOR_SPD_MAX     255

/* 摆头：45 左 / 90 正前 / 135 右 */
#define SERVO_LEFT        45
#define SERVO_CENTER      90
#define SERVO_RIGHT       135
#define SERVO_PULSES      15                    /* 到位脉冲次数 */
#define SERVO_HOLD_US     (500U * 1000U)        /* 每个朝向停留，降低摆头频率 */


uint8_t uart_sendbuf[20];
static unsigned long g_t0;
static int g_safe_hit;
static float g_last_dist = -1.0f;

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

    UartWrite(WIFI_IOT_UART_IDX_2, (unsigned char *)uart_sendbuf, 6);
}

static void GetDriveSpeeds(int *left, int *right)
{
    /* 直行往左偏：右轮给满速、左轮略慢 */
    *right = DRIVE_SPD;
    *left = DRIVE_SPD - DRIVE_TRIM;
    if (*left < 40) {
        *left = 40;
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

/* ---------- SG90（GPIO2，来自 3.0） ---------- */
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
    int i;

    if (angle <= 0) {
        duty = 500;
    } else if (angle <= 45) {
        duty = 1000;
    } else if (angle <= 90) {
        duty = 1500;
    } else if (angle <= 135) {
        duty = 2000;
    } else {
        duty = 2500;
    }

    for (i = 0; i < SERVO_PULSES; i++) {
        ServoPulse(duty);
        car_forward();   /* 摆头期间保持前进指令 */
    }
}

static void ServoCenter(void)
{
    unsigned int duty = 1500;
    int i;

    for (i = 0; i < SERVO_PULSES; i++) {
        ServoPulse(duty);
        car_stop();   /* 回正时持续停车，避免还在前进 */
    }
}

/* ---------- HC-SR04（来自 4.0） ---------- */
static float ReadDistanceCm(void)
{
    WifiIotGpioValue value = WIFI_IOT_GPIO_VALUE0;
    unsigned long start_time = 0;
    unsigned long time = 0;
    unsigned long wait_start = 0;
    unsigned int flag = 0;

    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(20);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

    wait_start = hi_get_us();
    while (1) {
        if ((hi_get_us() - wait_start) > HCSR_TIMEOUT_US) {
            g_last_dist = -1.0f;
            return -1.0f;
        }
        GpioGetInputVal(PIN_ECHO, &value);
        if (value == WIFI_IOT_GPIO_VALUE1 && flag == 0) {
            start_time = hi_get_us();
            flag = 1;
        }
        if (value == WIFI_IOT_GPIO_VALUE0 && flag == 1) {
            time = hi_get_us() - start_time;
            break;
        }
    }

    g_last_dist = time * 0.034f / 2;
    return g_last_dist;
}

static void WallStateReset(void)
{
    g_safe_hit = 0;
}

/* 连续多次测距 > 安全距离，才认定前方清空 */
static int WallClearStable(void)
{
    float d = ReadDistanceCm();
    if (d < 0 || d <= WALL_SAFE_CM) {
        g_safe_hit = 0;
    } else {
        g_safe_hit++;
    }
    return (g_safe_hit >= SAFE_CONFIRM_CNT);
}

/* 遇障后持续停车 */
static void StopHoldAtWall(void)
{
    unsigned long t0 = hi_get_us();

    while ((hi_get_us() - t0) < STOP_HOLD_US) {
        car_stop();
        usleep(POLL_US);
    }
    printf("[0.2] hold done\r\n");
}

/* 倒车必须跑满 BACK_US（侧向遇障时正前很远，不能提前结束） */
static void BackOffWall(void)
{
    unsigned long t0 = hi_get_us();

    printf("[0.2] BACK begin %u ms\r\n", (unsigned)(BACK_US / 1000U));
    while ((hi_get_us() - t0) < BACK_US) {
        car_back();
        usleep(20 * 1000);
    }
    car_stop();
    SleepUntil(STOP_GAP_US);
    printf("[0.2] BACK end -> TURN next\r\n");
}

/* 右转必须跑满 TURN_US */
static void TurnRight90(void)
{
    unsigned long t0 = hi_get_us();

    printf("[0.2] TURN begin %u ms\r\n", (unsigned)(TURN_US / 1000U));
    while ((hi_get_us() - t0) < TURN_US) {
        car_spin_right();
        usleep(20 * 1000);
    }
    car_stop();
    SleepUntil(STOP_GAP_US);
    printf("[0.2] TURN end\r\n");
}

/* 遇障后固定整段：刹稳 → 回正 → 倒车 → 转弯（不可跳过） */
static void AvoidEscape(void)
{
    printf("[0.2] === AVOID sequence start ===\r\n");
    car_stop();
    StopHoldAtWall();
    ServoCenter();
    BackOffWall();
    TurnRight90();
    printf("[0.2] === AVOID sequence done ===\r\n");
}

/*
 * 前进 + 摆头。遇障只返回 1，倒车/转弯交给 AvoidEscape。
 */
static int ForwardUntilWall(void)
{
    static const uint8_t scan_angles[] = {
        SERVO_CENTER, SERVO_LEFT, SERVO_CENTER, SERVO_RIGHT
    };
    float d;
    unsigned int step = 0;
    const char *dir;

    WallStateReset();
    printf("[0.2] forward + servo scan\r\n");
    car_forward();
    ServoGoto(SERVO_CENTER);

    while (!TimeUp()) {
        uint8_t ang = scan_angles[step % 4];
        step++;

        ServoGoto(ang);
        d = ReadDistanceCm();

        if (ang == SERVO_LEFT) {
            dir = "L";
        } else if (ang == SERVO_RIGHT) {
            dir = "R";
        } else {
            dir = "C";
        }

        if (d < 0) {
            printf("[0.2] %s timeout\r\n", dir);
        } else {
            printf("[0.2] %s d=%.1f cm\r\n", dir, d);
        }

        if (d >= 0 && d <= WALL_STOP_CM) {
            car_stop();
            car_stop();
            printf("[0.2] wall %s! d=%.1fcm\r\n", dir, d);
            return 1;
        }

        {
            unsigned long hold0 = hi_get_us();
            while (!TimeUp() && (hi_get_us() - hold0) < SERVO_HOLD_US) {
                car_forward();
                d = ReadDistanceCm();
                if (d >= 0 && d <= WALL_STOP_CM) {
                    car_stop();
                    car_stop();
                    printf("[0.2] wall %s! d=%.1fcm\r\n", dir, d);
                    return 1;
                }
                usleep(50 * 1000);
            }
        }
    }
    ServoCenter();
    return 0;
}

static int WaitUntilWallClear(void)
{
    unsigned long t0 = hi_get_us();

    ServoCenter();
    WallStateReset();
    car_stop();
    printf("[0.2] wait wall clear\r\n");

    while (!TimeUp()) {
        if (WallClearStable()) {
            printf("[0.2] clear ok d=%.1fcm\r\n", g_last_dist);
            return 1;
        }
        if ((hi_get_us() - t0) >= WAIT_CLEAR_MAX_US) {
            printf("[0.2] wait clear timeout\r\n");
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

    /* SG90 */
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_2, WIFI_IOT_IO_FUNC_GPIO_2_GPIO);
    GpioSetDir(PIN_SG90, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(PIN_SG90, WIFI_IOT_GPIO_VALUE0);

    /* HC-SR04 Trig / Echo */
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_7, WIFI_IOT_IO_FUNC_GPIO_7_GPIO);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_8, WIFI_IOT_IO_FUNC_GPIO_8_GPIO);
    GpioSetDir(PIN_TRIG, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(PIN_ECHO, WIFI_IOT_GPIO_DIR_IN);
    GpioSetOutputVal(PIN_TRIG, WIFI_IOT_GPIO_VALUE0);

    /* UART2 → STM32 电机 */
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

static void WallAvoidTask(void)
{
    usleep(500 * 1000);
    ServoCenter();
    g_t0 = hi_get_us();
    printf("[0.2] wall avoid+scan start, stop<=%.0fcm safe>%.0fcm, run %u s\r\n",
           WALL_STOP_CM, WALL_SAFE_CM, (unsigned)(RUN_TOTAL_US / 1000000U));

    while (!TimeUp()) {
        if (!ForwardUntilWall()) {
            break;
        }
        /* 只要判定遇障，整段避障必须执行完 */
        AvoidEscape();
        if (TimeUp()) {
            break;
        }
        WaitUntilWallClear();
    }

    car_stop();
    ServoCenter();
    printf("[0.2] done, stop\r\n");
    while (1) {
        car_stop();
        usleep(500 * 1000);
    }
}

static void WallAvoid(void)
{
    osThreadAttr_t attr;

    HwInit();

    attr.name = "WallAvoidTask";
    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = 1024 * 4;
    attr.priority = 25;

    if (osThreadNew((osThreadFunc_t)WallAvoidTask, NULL, &attr) == NULL) {
        printf("Failed to create WallAvoidTask!\n");
    }
}

APP_FEATURE_INIT(WallAvoid);
