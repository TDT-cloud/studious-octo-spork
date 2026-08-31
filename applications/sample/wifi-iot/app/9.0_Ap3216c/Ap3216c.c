#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ohos_init.h"
#include "cmsis_os2.h"
#include "wifiiot_errno.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"
#include "wifiiot_uart.h"
#include "hal_bsp_ap3216c.h"
#include "hal_bsp_ssd1306.h"

/* 光照阈值：低于此值判定为"天黑"，高于等于为"天亮" */
#define ALS_DARK_THRESHOLD  100

/* LED 引脚：GPIO11/GPIO12/GPIO14，可根据实际硬件调整 */
#define LED_COUNT  3
static const WifiIotIoName g_ledGpios[LED_COUNT] = {
    WIFI_IOT_IO_NAME_GPIO_11,
    WIFI_IOT_IO_NAME_GPIO_12,
    WIFI_IOT_IO_NAME_GPIO_14,
};

static void UartInitConfig(void)
{
    WifiIotUartAttribute uartAttr = {
        .baudRate = 9600,
        .dataBits = 8,
        .stopBits = 1,
        .parity = 0,
    };

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_0, WIFI_IOT_IO_FUNC_GPIO_0_UART1_TXD);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_1, WIFI_IOT_IO_FUNC_GPIO_1_UART1_RXD);
    if (UartInit(WIFI_IOT_UART_IDX_1, &uartAttr, NULL) != WIFI_IOT_SUCCESS) {
        printf("UART init failed!\n");
    }
}

static void LedInit(void)
{
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_11, WIFI_IOT_IO_FUNC_GPIO_11_GPIO);
    GpioSetDir(WIFI_IOT_IO_NAME_GPIO_11, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(WIFI_IOT_IO_NAME_GPIO_11, 0);

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_12, WIFI_IOT_IO_FUNC_GPIO_12_GPIO);
    GpioSetDir(WIFI_IOT_IO_NAME_GPIO_12, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(WIFI_IOT_IO_NAME_GPIO_12, 0);

    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
    GpioSetDir(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetOutputVal(WIFI_IOT_IO_NAME_GPIO_14, 0);
}

static void LedSetAll(WifiIotGpioValue val)
{
    for (int i = 0; i < LED_COUNT; i++) {
        GpioSetOutputVal(g_ledGpios[i], val);
    }
}

void Task1(void)
{
    uint16_t ir = 0;
    uint16_t als = 0;
    uint16_t ps = 0;
    uint8_t displayBuff[24] = {0};
    char uartBuff[80] = {0};
    int isDark = 0;
    int lastDark = -1;

    GpioInit();
    UartInitConfig();
    LedInit();

    AP3216C_Init();
    SSD1306_Init();
    SSD1306_CLS();
    SSD1306_ShowStr(0, 0, (uint8_t *)"  Light Ctrl  ", 16);

    printf("AP3216C Light Control Start!\r\n");

    while (1) {
        AP3216C_ReadData(&ir, &als, &ps);
        isDark = (als < ALS_DARK_THRESHOLD) ? 1 : 0;

        /* 天黑开灯，天亮关灯 */
        LedSetAll(isDark ? 1 : 0);

        /* OLED 显示光照强度与状态 */
        memset(displayBuff, 0, sizeof(displayBuff));
        sprintf((char *)displayBuff, "ALS: %d", als);
        SSD1306_ShowStr(0, 2, displayBuff, 16);

        memset(displayBuff, 0, sizeof(displayBuff));
        if (isDark) {
            SSD1306_ShowStr(0, 4, (uint8_t *)"Status: DARK ", 16);
        } else {
            SSD1306_ShowStr(0, 4, (uint8_t *)"Status: BRIGHT", 16);
        }

        /* 串口每秒上报光照数据 */
        memset(uartBuff, 0, sizeof(uartBuff));
        sprintf(uartBuff, "ALS=%d, IR=%d, PS=%d, %s\r\n",
                als, ir, ps, isDark ? "DARK, LED ON" : "BRIGHT, LED OFF");
        UartWrite(WIFI_IOT_UART_IDX_1, (unsigned char *)uartBuff, strlen(uartBuff));
        if (isDark != lastDark) {
            printf("%s", uartBuff);
            lastDark = isDark;
        }

        sleep(1);
    }
}

static void i2c_ap3216c_demo(void)
{
    osThreadAttr_t options;
    options.name = "thread_1";
    options.attr_bits = 0;
    options.cb_mem = NULL;
    options.cb_size = 0;
    options.stack_mem = NULL;
    options.stack_size = 2048;
    options.priority = osPriorityNormal;

    if (osThreadNew((osThreadFunc_t)Task1, NULL, &options) != NULL) {
        printf("Create Task1 OK!\r\n");
    }
}

APP_FEATURE_INIT(i2c_ap3216c_demo);
