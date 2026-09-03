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
 * 0.2 地面避障 + 黑胶带围栏
 *
 * 上午超声避障（主流程，DriveTask 串行状态机）：
 *   摆头扫左/中/右 → ≤WALL_STOP_CM → 停 → 倒 → 转 → 确认清空 → 再直行
 *
 * 黑胶带 + 超声避障（框内框外同一套逻辑）
 *   前进 → 压黑线/遇墙 → 停 → 短退或小退 → 转 → 再走
 * 线程：SensorTask(红外1ms + 超声200ms) / ServoTask / DriveTask
 */

#define PIN_TRIG          WIFI_IOT_IO_NAME_GPIO_7
#define PIN_ECHO          WIFI_IOT_IO_NAME_GPIO_8
#define PIN_SG90          WIFI_IOT_IO_NAME_GPIO_2
#define PIN_TCRT_L        WIFI_IOT_IO_NAME_GPIO_13
#define PIN_TCRT_R        WIFI_IOT_IO_NAME_GPIO_14
#define HCSR_TIMEOUT_US   30000U

/* ---------- 超声避障（上午参数） ---------- */
#define WALL_STOP_CM      20.0f
#define WALL_SAFE_CM      30.0f
#define SAFE_CONFIRM_CNT  3

#define RUN_TOTAL_US      (30U * 1000U * 1000U)
#define POLL_US           (20U * 1000U)
#define STOP_HOLD_US      (400U * 1000U)
#define BACK_US           (700U * 1000U)
#define WAIT_CLEAR_MAX_US (2000U * 1000U)
#define TURN_US           (450U * 1000U)
#define STOP_GAP_US       (150U * 1000U)

#define DRIVE_SPD         127                   /* 原速减半 */
#define DRIVE_TRIM        11                    /* 纠偏同比缩小 */
#define SWAP_LR           1
#define TURN_SPD          127
#define MOTOR_SPD_MAX     255

#define SERVO_LEFT        45
#define SERVO_CENTER      90
#define SERVO_RIGHT       135
#define SERVO_PULSES      15
#define SERVO_HOLD_US     (500U * 1000U)

/*
 * 黑胶带（统一规则）：上电白地校准 → 任一侧黑连续 BLACK_CONFIRM_CNT ms → 停车
 */
#define BLACK_IS_LOW         1
#define BLACK_CONFIRM_CNT    1
#define BLACK_RELEASE_CNT    3
#define IR_BOOT_WHITE_CNT    50
#define IR_POLL_US           (1000U)
#define ULTRA_POLL_US        (200U * 1000U)
#define FWD_POLL_US          (2U * 1000U)       /* 2ms 直接读红外 */
#define BLACK_BACK_US        (150U * 1000U)
#define BLACK_BACK_MIN_US    (50U * 1000U)
#define BLACK_TURN_US        (280U * 1000U)
#define WALL_FWD_CONFIRM     2

#define PRIO_SENSOR        29
#define PRIO_DRIVE         27
#define PRIO_SERVO         24

#define HIT_NONE           0
#define HIT_WALL           1
#define HIT_BLACK          2

uint8_t uart_sendbuf[20];

static unsigned long g_t0;
static osMutexId_t g_stateMtx;
static osMutexId_t g_uartMtx;

typedef struct {
    float distCm;
    uint8_t servoAngle;
    int servoBusy;
    int scanEnable;
    int tapeHit;
    int wallNear;
    int fenceArmed;
    int leftBlack;
    int rightBlack;
    int escaping;
    int done;
} SharedState;

static SharedState g_st;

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

static void StateLock(void)
{
    if (g_stateMtx) {
        osMutexAcquire(g_stateMtx, osWaitForever);
    }
}

static void StateUnlock(void)
{
    if (g_stateMtx) {
        osMutexRelease(g_stateMtx);
    }
}

/* ---------- 电机 ---------- */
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

    if (g_uartMtx) {
        osMutexAcquire(g_uartMtx, osWaitForever);
    }
    UartWrite(WIFI_IOT_UART_IDX_2, (unsigned char *)uart_sendbuf, 6);
    if (g_uartMtx) {
        osMutexRelease(g_uartMtx);
    }
}

static void GetDriveSpeeds(int spd, int *left, int *right)
{
    *right = spd;
    *left = spd - DRIVE_TRIM;
    if (*left < 40) {
        *left = 40;
    }
}

static void car_forward_spd(int spd)
{
    int left;
    int right;

    GetDriveSpeeds(spd, &left, &right);
    stm32motor_control(left, right);
}

static void car_forward(void)
{
    car_forward_spd(DRIVE_SPD);
}

static void car_back_spd(int spd)
{
    int left;
    int right;

    GetDriveSpeeds(spd, &left, &right);
    stm32motor_control(-left, -right);
}

static void car_back(void)
{
    car_back_spd(DRIVE_SPD);
}

static void car_spin_right(void)
{
    stm32motor_control(TURN_SPD, -TURN_SPD);
}

static void car_stop(void)
{
    stm32motor_control(0, 0);
}

/* ---------- SG90 ---------- */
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
    }

    StateLock();
    g_st.servoAngle = angle;
    StateUnlock();
}

static void ServoCenter(void)
{
    ServoGoto(SERVO_CENTER);
}

/* ---------- HC-SR04 ---------- */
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
    return time * 0.034f / 2;
}

/* ---------- 红外黑线 ---------- */
static int IsBlackLevel(WifiIotGpioValue v)
{
#if BLACK_IS_LOW
    return (v == WIFI_IOT_GPIO_VALUE0);
#else
    return (v == WIFI_IOT_GPIO_VALUE1);
#endif
}

static int IsBlackPair(int lb, int rb)
{
    return lb && rb;
}

static int IsWhitePair(int lb, int rb)
{
    return !lb && !rb;
}

static int ReadBlackSensors(int *lb, int *rb)
{
    WifiIotGpioValue left;
    WifiIotGpioValue right;

    GpioGetInputVal(PIN_TCRT_L, &left);
    GpioGetInputVal(PIN_TCRT_R, &right);
    *lb = IsBlackLevel(left);
    *rb = IsBlackLevel(right);
    return IsBlackPair(*lb, *rb);
}

static int IsTapeRaw(int lb, int rb)
{
    return (lb || rb);
}

static int TapeGpioHit(void)
{
    WifiIotGpioValue l;
    WifiIotGpioValue r;

    GpioGetInputVal(PIN_TCRT_L, &l);
    GpioGetInputVal(PIN_TCRT_R, &r);

#if BLACK_IS_LOW
    /* TCRT5000 标准：低电平=压黑线 */
    return (l == WIFI_IOT_GPIO_VALUE0 || r == WIFI_IOT_GPIO_VALUE0);
#else
    return (l == WIFI_IOT_GPIO_VALUE1 || r == WIFI_IOT_GPIO_VALUE1);
#endif
}

static int TapeHitLive(void)
{
    int hit;

    StateLock();
    hit = g_st.tapeHit;
    StateUnlock();
    return hit;
}

static int WallNearLive(void)
{
    int near;

    StateLock();
    near = g_st.wallNear;
    StateUnlock();
    return near;
}

static int WallNearCenter(void)
{
    float d;
    uint8_t ang;

    StateLock();
    d = g_st.distCm;
    ang = g_st.servoAngle;
    StateUnlock();

    /* 仅正前方测距判墙，避免摆头扫到地面误触发 */
    if (ang != SERVO_CENTER) {
        return 0;
    }
    return (d >= 0.0f && d <= WALL_STOP_CM);
}

/* ==================== 传感线程：红外 1ms + 超声 200ms ==================== */

static void PollInfrared(int *armed, int *tape_hit,
                         int *confirm, int *release, int *boot_white)
{
    int lb;
    int rb;

    ReadBlackSensors(&lb, &rb);

    if (IsWhitePair(lb, rb)) {
        (*boot_white)++;
        if (*boot_white >= IR_BOOT_WHITE_CNT) {
            *armed = 1;
        }
    }

    if (TapeGpioHit() || IsTapeRaw(lb, rb)) {
        *release = 0;
        if (*confirm < BLACK_CONFIRM_CNT) {
            (*confirm)++;
        }
        if (*confirm >= BLACK_CONFIRM_CNT) {
            *tape_hit = 1;
        }
    } else {
        *confirm = 0;
        (*release)++;
        if (*release >= BLACK_RELEASE_CNT) {
            *tape_hit = 0;
        }
    }

    StateLock();
    g_st.leftBlack = lb;
    g_st.rightBlack = rb;
    g_st.tapeHit = *tape_hit;
    g_st.fenceArmed = *armed;
    StateUnlock();
}

static void PollUltrasonic(unsigned long *last_print)
{
    int busy;
    float d;
    uint8_t ang;
    const char *dir;

    StateLock();
    busy = g_st.servoBusy;
    ang = g_st.servoAngle;
    StateUnlock();

    if (busy) {
        return;
    }

    d = ReadDistanceCm();

    StateLock();
    g_st.distCm = d;
    if (ang == SERVO_CENTER && d >= 0.0f && d <= WALL_STOP_CM) {
        g_st.wallNear = 1;
    } else if (d > WALL_STOP_CM || d < 0.0f) {
        g_st.wallNear = 0;
    }
    StateUnlock();

    if ((hi_get_us() - *last_print) >= (500U * 1000U)) {
        *last_print = hi_get_us();
        if (ang == SERVO_LEFT) {
            dir = "L";
        } else if (ang == SERVO_RIGHT) {
            dir = "R";
        } else {
            dir = "C";
        }
        if (d < 0) {
            printf("[0.2] ultra %s timeout\r\n", dir);
        } else {
            printf("[0.2] ultra %s d=%.1f cm\r\n", dir, d);
        }
    }
}

static void SensorTask(void *arg)
{
    int confirm = 0;
    int release = 0;
    int boot_white = 0;
    int armed = 0;
    int tape_hit = 0;
    unsigned long last_ir_print = 0;
    unsigned long last_ultra = 0;
    unsigned long last_ultra_print = 0;

    (void)arg;
    while (1) {
        int done;
        unsigned long now;

        StateLock();
        done = g_st.done;
        StateUnlock();

        if (done) {
            while (1) {
                usleep(500 * 1000);
            }
        }

        PollInfrared(&armed, &tape_hit, &confirm, &release, &boot_white);

        if ((hi_get_us() - last_ir_print) >= (500U * 1000U)) {
            int lb;
            int rb;
            StateLock();
            lb = g_st.leftBlack;
            rb = g_st.rightBlack;
            StateUnlock();
            last_ir_print = hi_get_us();
            printf("[0.2] ir L%d R%d arm%d hit%d\r\n", lb, rb, armed, tape_hit);
        }

        now = hi_get_us();
        if ((now - last_ultra) >= ULTRA_POLL_US) {
            PollUltrasonic(&last_ultra_print);
            last_ultra = now;
        }

        usleep(IR_POLL_US);
    }
}

static void ServoTask(void *arg)
{
    static const uint8_t scan_angles[] = {
        SERVO_CENTER, SERVO_LEFT, SERVO_CENTER, SERVO_RIGHT
    };
    unsigned int step = 0;

    (void)arg;
    ServoCenter();

    while (1) {
        int enable;
        int done;

        StateLock();
        enable = g_st.scanEnable;
        done = g_st.done;
        StateUnlock();

        if (done) {
            ServoCenter();
            while (1) {
                usleep(500 * 1000);
            }
        }

        if (!enable) {
            StateLock();
            g_st.servoBusy = 1;
            StateUnlock();
            ServoCenter();
            StateLock();
            g_st.servoBusy = 0;
            StateUnlock();
            usleep(50 * 1000);
            continue;
        }

        {
            uint8_t ang = scan_angles[step % 4];
            unsigned long hold0;

            step++;
            StateLock();
            g_st.servoBusy = 1;
            StateUnlock();
            ServoGoto(ang);
            StateLock();
            g_st.servoBusy = 0;
            StateUnlock();

            hold0 = hi_get_us();
            while ((hi_get_us() - hold0) < SERVO_HOLD_US) {
                StateLock();
                enable = g_st.scanEnable;
                done = g_st.done;
                StateUnlock();
                if (!enable || done) {
                    break;
                }
                usleep(20 * 1000);
            }
        }
    }
}

/* ==================== 运动 ==================== */

static void SetEscaping(int on)
{
    StateLock();
    g_st.escaping = on;
    g_st.scanEnable = on ? 0 : 1;
    StateUnlock();
}

static int WallClearStable(int *safe_hit)
{
    float d;

    StateLock();
    d = g_st.distCm;
    StateUnlock();

    if (d < 0 || d <= WALL_SAFE_CM) {
        *safe_hit = 0;
    } else {
        (*safe_hit)++;
    }
    return (*safe_hit >= SAFE_CONFIRM_CNT);
}

static void StopHold(void)
{
    unsigned long t0 = hi_get_us();

    while ((hi_get_us() - t0) < STOP_HOLD_US) {
        car_stop();
        usleep(POLL_US);
    }
}

static void BackFor(unsigned long us, void (*back_fn)(void))
{
    unsigned long t0 = hi_get_us();

    printf("[0.2] BACK %u ms\r\n", (unsigned)(us / 1000U));
    while ((hi_get_us() - t0) < us) {
        back_fn();
        usleep(20 * 1000);
    }
    car_stop();
    SleepUntil(STOP_GAP_US);
}

static void TurnFor(unsigned long us)
{
    unsigned long t0 = hi_get_us();

    while ((hi_get_us() - t0) < us) {
        car_spin_right();
        usleep(20 * 1000);
    }
    car_stop();
    SleepUntil(STOP_GAP_US);
}

/* 上午超声避障整段 */
static void AvoidWall(void)
{
    printf("[0.2] === WALL avoid ===\r\n");
    car_stop();
    StopHold();
    ServoCenter();
    BackFor(BACK_US, car_back);
    TurnFor(TURN_US);
    printf("[0.2] === WALL done ===\r\n");
}

static int WaitUntilWallClear(void)
{
    unsigned long t0 = hi_get_us();
    int safe_hit = 0;

    ServoCenter();
    car_stop();
    printf("[0.2] wait wall clear\r\n");

    while (!TimeUp()) {
        if (WallClearStable(&safe_hit)) {
            printf("[0.2] clear ok\r\n");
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

/* 黑胶带：短退 + 小转 */
static void AvoidBlackTape(void)
{
    unsigned long t0;

    printf("[0.2] === TAPE avoid ===\r\n");
    car_stop();
    StopHold();

    StateLock();
    g_st.tapeHit = 0;
    StateUnlock();

    t0 = hi_get_us();
    while ((hi_get_us() - t0) < BLACK_BACK_US) {
        if (!TapeGpioHit() && (hi_get_us() - t0) > BLACK_BACK_MIN_US) {
            printf("[0.2] tape back clear\r\n");
            break;
        }
        car_back();
        usleep(10 * 1000);
    }
    car_stop();
    SleepUntil(STOP_GAP_US);

    printf("[0.2] tape turn\r\n");
    TurnFor(BLACK_TURN_US);
    printf("[0.2] === TAPE done ===\r\n");
}
static int ForwardUntilHit(void)
{
    float d;
    unsigned long last_print = 0;
    int wall_confirm = 0;
    int lb;
    int rb;

    printf("[0.2] forward spd=%d\r\n", DRIVE_SPD);
    car_forward();
    ServoCenter();

    while (!TimeUp()) {
        /* 驱动直接读 GPIO，不依赖 armed / 线程延迟 */
        if (TapeGpioHit() || TapeHitLive()) {
            car_stop();
            car_stop();
            ReadBlackSensors(&lb, &rb);
            printf("[0.2] tape STOP gpio L%d R%d\r\n", lb, rb);
            return HIT_BLACK;
        }

        if (WallNearLive() || WallNearCenter()) {
            wall_confirm++;
            if (wall_confirm >= WALL_FWD_CONFIRM) {
                car_stop();
                printf("[0.2] wall STOP\r\n");
                StateLock();
                g_st.wallNear = 0;
                StateUnlock();
                return HIT_WALL;
            }
        } else {
            wall_confirm = 0;
        }
        car_forward();

        if ((hi_get_us() - last_print) >= (250U * 1000U)) {
            last_print = hi_get_us();
            StateLock();
            d = g_st.distCm;
            StateUnlock();
            if (d < 0) {
                printf("[0.2] dist timeout\r\n");
            } else {
                printf("[0.2] dist=%.1f cm\r\n", d);
            }
        }

        usleep(FWD_POLL_US);
    }

    ServoCenter();
    return HIT_NONE;
}
static void DriveTask(void *arg)
{
    (void)arg;
    usleep(300 * 1000);
    g_t0 = hi_get_us();

    StateLock();
    g_st.scanEnable = 1;
    g_st.distCm = -1.0f;
    g_st.fenceArmed = 1;
    StateUnlock();

    ServoCenter();
    printf("[0.2] start spd=%d, tape=gpio direct\r\n", DRIVE_SPD);

    while (!TimeUp()) {
        int hit;

        SetEscaping(0);
        hit = ForwardUntilHit();

        if (hit == HIT_NONE) {
            break;
        }

        SetEscaping(1);

        if (hit == HIT_BLACK) {
            AvoidBlackTape();
            StateLock();
            g_st.tapeHit = 0;
            StateUnlock();
        } else if (hit == HIT_WALL) {            AvoidWall();
            if (!TimeUp()) {
                WaitUntilWallClear();
            }
        }

        SetEscaping(0);
    }

    car_stop();
    ServoCenter();
    StateLock();
    g_st.done = 1;
    g_st.scanEnable = 0;
    StateUnlock();
    printf("[0.2] done\r\n");

    while (1) {
        car_stop();
        usleep(500 * 1000);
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
}

static void WallAvoid(void)
{
    osThreadAttr_t attr;

    g_stateMtx = osMutexNew(NULL);
    g_uartMtx = osMutexNew(NULL);

    g_st.distCm = -1.0f;
    g_st.servoAngle = SERVO_CENTER;
    g_st.scanEnable = 0;
    g_st.servoBusy = 0;
    g_st.tapeHit = 0;
    g_st.wallNear = 0;
    g_st.fenceArmed = 0;
    g_st.escaping = 0;
    g_st.done = 0;

    HwInit();

    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = 1024 * 4;

    attr.name = "SensorTask";
    attr.priority = PRIO_SENSOR;
    attr.stack_size = 1024 * 5;
    if (osThreadNew((osThreadFunc_t)SensorTask, NULL, &attr) == NULL) {
        printf("Failed SensorTask\n");
    }

    attr.name = "DriveTask";
    attr.priority = PRIO_DRIVE;
    attr.stack_size = 1024 * 6;
    if (osThreadNew((osThreadFunc_t)DriveTask, NULL, &attr) == NULL) {
        printf("Failed DriveTask\n");
    }

    attr.name = "ServoTask";
    attr.priority = PRIO_SERVO;
    attr.stack_size = 1024 * 4;
    if (osThreadNew((osThreadFunc_t)ServoTask, NULL, &attr) == NULL) {
        printf("Failed ServoTask\n");
    }

    printf("[0.2] Sensor(1ms IR+200ms ultra)>Drive>Servo\r\n");
}
APP_FEATURE_INIT(WallAvoid);
