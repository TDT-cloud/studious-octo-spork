#include <stdio.h>
#include <unistd.h>
#include "wifiiot_uart.h"
#include "ohos_init.h"
#include "cmsis_os2.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"

/*
 * 正方形路径：直行 → 原地左转（约 90°）× 4 边 → 停车。
 * 转弯时 STM32 根据「左右轮方向相反」打转向灯（需配合下方 Keil 侧改动）。
 *
 * 边长/转角靠时间调：场地不同请改 FORWARD_US / TURN_US。
 */
#define FORWARD_US   (2000 * 1000)  /* 每边直行约 2s（速度减半后边长也约减半） */
#define TURN_US      (500 * 1000)   /* 转弯时间缩短，避免转成掉头；仍偏大再减小 */
#define FORWARD_SPD  50             /* 原 100 的一半 */
#define TURN_SPD     40             /* 原 80 的一半；原地转：左负右正 */

uint8_t uart_sendbuf[20];

void stm32motor_control(int motorA, int motorB)
{
    uint8_t A_dir = 0;
    uint8_t B_dir = 0;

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

void car_forward(void)
{
    stm32motor_control(FORWARD_SPD, FORWARD_SPD);
}

/* 原地左转：左轮反转、右轮正转 → STM32 打转向灯 */
void car_spin_left(void)
{
    stm32motor_control(-TURN_SPD, TURN_SPD);
}

void car_stop(void)
{
    stm32motor_control(0, 0);
}

/* 单任务：跑完一个正方形后停车等待 */
static void square_task(void)
{
    int edge;

    usleep(500 * 1000);  /* 上电稍等，等 STM32 就绪 */
    printf("[Square] start\r\n");

    for (edge = 0; edge < 4; edge++) {
        printf("[Square] edge %d forward\r\n", edge + 1);
        car_forward();
        usleep(FORWARD_US);

        printf("[Square] edge %d turn left\r\n", edge + 1);
        car_spin_left();
        usleep(TURN_US);
    }

    car_stop();
    printf("[Square] done, stop\r\n");

    while (1) {
        car_stop();  /* 周期性发停车，避免目标速度被干扰 */
        usleep(500 * 1000);
    }
}

static void correspondence(void)
{
    osThreadAttr_t attr;

    GpioInit();
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_11, WIFI_IOT_IO_FUNC_GPIO_11_UART2_TXD);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_12, WIFI_IOT_IO_FUNC_GPIO_12_UART2_RXD);

    WifiIotUartAttribute uart_attr2 = {
        .baudRate = 115200,
        .dataBits = 8,
        .stopBits = 1,
        .parity = 0,
    };
    UartInit(WIFI_IOT_UART_IDX_2, &uart_attr2, NULL);

    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = 1024 * 4;
    attr.name = "square_task";
    attr.priority = 25;
    if (osThreadNew((osThreadFunc_t)square_task, NULL, &attr) == NULL) {
        printf("Failed to create square_task!\n");
    }
}

APP_FEATURE_INIT(correspondence);
