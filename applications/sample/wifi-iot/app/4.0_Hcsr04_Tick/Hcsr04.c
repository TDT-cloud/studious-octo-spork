#include <stdio.h>
#include "ohos_init.h"
#include "cmsis_os2.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"
#include "wifiiot_watchdog.h"
#include "hi_io.h"
#include "hi_time.h"

#define GPIO_TRIG 7
#define GPIO_ECHO 8
#define TIMEOUT_US 30000   /* 约 30ms，对应最远约 5m */

static void hcsr_gpio_init(void)
{
    GpioInit();
    /* Trig / Echo 都要设成普通 GPIO */
    hi_io_set_func(GPIO_TRIG, HI_IO_FUNC_GPIO_7_GPIO);
    hi_io_set_func(GPIO_ECHO, HI_IO_FUNC_GPIO_8_GPIO);
    GpioSetDir(GPIO_TRIG, WIFI_IOT_GPIO_DIR_OUT);
    GpioSetDir(GPIO_ECHO, WIFI_IOT_GPIO_DIR_IN);
    GpioSetOutputVal(GPIO_TRIG, WIFI_IOT_GPIO_VALUE0);
}

static float GetDistance(void)
{
    WifiIotGpioValue value = WIFI_IOT_GPIO_VALUE0;
    unsigned long start_time = 0;
    unsigned long time = 0;
    unsigned long wait_start = 0;
    unsigned int flag = 0;

    /* 发 ≥10us 触发脉冲 */
    GpioSetOutputVal(GPIO_TRIG, WIFI_IOT_GPIO_VALUE1);
    hi_udelay(20);
    GpioSetOutputVal(GPIO_TRIG, WIFI_IOT_GPIO_VALUE0);

    wait_start = hi_get_us();
    while (1) {
        /* 超时：避免模块没接/无回波时卡死 */
        if ((hi_get_us() - wait_start) > TIMEOUT_US) {
            printf("hcsr04 timeout (check wiring/power)\r\n");
            return -1.0f;
        }

        GpioGetInputVal(GPIO_ECHO, &value);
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

static void Hcsrtxt(void *parame)
{
    (void)parame;
    printf("start test hcsr04\r\n");
    hcsr_gpio_init();

    while (1) {
        float distance = GetDistance();
        if (distance >= 0) {
            printf("distance is %.1f (cm)\r\n", distance);
        }
        osDelay(200);
    }
}

static void Hcsr04(void)
{
    WatchDogDisable();
    osThreadAttr_t attr = {0};
    attr.name = "Hcsr04";
    attr.stack_size = 10240;
    attr.priority = osPriorityNormal;

    if (osThreadNew((osThreadFunc_t)Hcsrtxt, NULL, &attr) == NULL) {
        printf("Failed to create Task!\n");
    }
}

APP_FEATURE_INIT(Hcsr04);