#include <stdio.h>
#include <unistd.h>
#include "ohos_init.h"
#include "wifiiot_gpio.h"
#include "wifiiot_gpio_ex.h"
#include <stdlib.h>
#include <memory.h>
#include "cmsis_os2.h"
#include "hi_io.h"
#include "hi_time.h"

#define GPIOL 13
#define GPIOR 14

uint32_t exec1; //时间变量
osTimerId_t id1; //创建时间ID
uint32_t timerDelay_1; //创建延时时间
uint32_t exec2; 
osTimerId_t id2; 
uint32_t timerDelay_2; 
osStatus_t status; //创建返回参数

// 获取红外传感器输出的电平高低
void get_tcrt5000_value(void) {
    WifiIotGpioValue id_status; // 声明变量id_status

    GpioGetInputVal(GPIOL, &id_status); // 获取GPIO13引脚的输入电平值
    // 如果GPIO13输入电平值是低电平,串口打印 "left black",说明左边的红外传感器识别到了黑色(此时传感器灯熄灭)
    if (id_status == WIFI_IOT_GPIO_VALUE0) {
        printf("left black\r\n");
    }
    else
    {
        printf("left white\r\n");
    }

    GpioGetInputVal(GPIOR, &id_status); // 获取GPIO14引脚的输入电平值
    // 如果GPIO14输入电平值是低电平,串口打印 "right black",说明右边的红外传感器识别到了黑色(此时传感器灯熄灭)
    if (id_status == WIFI_IOT_GPIO_VALUE0) {
        printf("right black\r\n");
    }
    else
    {
        printf("right white\r\n");
    }
}

/***** 定时器1 回调函数 *****/
void Timer1_Callback(void *arg) // 定时器超时后会回调这个函数
{
    (void)arg;
    printf("hello QST\r\n");//3秒打印一次
}

void Timer2_Callback(void *arg) {
    (void)arg;
    get_tcrt5000_value(); // 扫描红外传感器
}

/*****任务一*****/
static void TCRTTask(void) {
    printf("start test tcrt5000\r\n");

    // 创建定时器1（3秒打印"hello QST"）
    exec1 = 1U;
    id1 = osTimerNew(Timer1_Callback, osTimerPeriodic, &exec1, NULL);
    if (id1 == NULL) {
        printf("Timer1 creation failed\r\n");
        return;
    }
    timerDelay_1 = 300U; // 3秒（1U=10ms，300U=3000ms=3s）
    if (osTimerStart(id1, timerDelay_1) != osOK) {
        printf("Timer1 start failed\r\n");
    } else {
        printf("Timer1 (3s print) started successfully!\n");
    }

    // 创建定时器2（2秒扫描红外）
    exec2 = 1U;
    id2 = osTimerNew(Timer2_Callback, osTimerPeriodic, &exec2, NULL);
    if (id2 == NULL) {
        printf("Timer2 creation failed\r\n");
        return;
    }
    timerDelay_2 = 200U; // 2秒（200U=2000ms=2s）
    if (osTimerStart(id2, timerDelay_2) != osOK) {
        printf("Timer2 start failed\r\n");
    } else {
        printf("Timer2 (2s scan) started successfully!\n");
    }
}

void TCRT(void)
{
    GpioInit(); //初始化GPIO
    //GPIO功能复用为普通GPIO功能
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_13, WIFI_IOT_IO_FUNC_GPIO_13_GPIO);
    IoSetFunc(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_IO_FUNC_GPIO_14_GPIO);
    //设置GPIO功能为输入
    GpioSetDir(WIFI_IOT_IO_NAME_GPIO_13, WIFI_IOT_GPIO_DIR_IN);
    GpioSetDir(WIFI_IOT_IO_NAME_GPIO_14, WIFI_IOT_GPIO_DIR_IN);

    osThreadAttr_t attr;
    attr.name = "TCRTTask";
    attr.attr_bits = 0U;
    attr.cb_mem = NULL;
    attr.cb_size = 0U;
    attr.stack_mem = NULL;
    attr.stack_size = 10240;
    attr.priority = 25;

    if (osThreadNew((osThreadFunc_t)TCRTTask, NULL, &attr) == NULL) {
        printf(" Falied to create RobotCarTestTask!\n");
    }
}

APP_FEATURE_INIT(TCRT);//启动！