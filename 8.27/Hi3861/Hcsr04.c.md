\#include <stdio.h>

\#include "ohos\_init.h"

\#include "cmsis\_os2.h"

\#include "wifiiot\_gpio.h"

\#include "wifiiot\_gpio\_ex.h"

\#include "wifiiot\_watchdog.h"

\#include "hi\_io.h"

\#include "hi\_time.h"



\#define GPIO\_TRIG 7

\#define GPIO\_ECHO 8

\#define TIMEOUT\_US 30000   /\* 约 30ms，对应最远约 5m \*/



static void hcsr\_gpio\_init(void)

{

&#x20;   GpioInit();

&#x20;   /\* Trig / Echo 都要设成普通 GPIO \*/

&#x20;   hi\_io\_set\_func(GPIO\_TRIG, HI\_IO\_FUNC\_GPIO\_7\_GPIO);

&#x20;   hi\_io\_set\_func(GPIO\_ECHO, HI\_IO\_FUNC\_GPIO\_8\_GPIO);

&#x20;   GpioSetDir(GPIO\_TRIG, WIFI\_IOT\_GPIO\_DIR\_OUT);

&#x20;   GpioSetDir(GPIO\_ECHO, WIFI\_IOT\_GPIO\_DIR\_IN);

&#x20;   GpioSetOutputVal(GPIO\_TRIG, WIFI\_IOT\_GPIO\_VALUE0);

}



static float GetDistance(void)

{

&#x20;   WifiIotGpioValue value = WIFI\_IOT\_GPIO\_VALUE0;

&#x20;   unsigned long start\_time = 0;

&#x20;   unsigned long time = 0;

&#x20;   unsigned long wait\_start = 0;

&#x20;   unsigned int flag = 0;



&#x20;   /\* 发 ≥10us 触发脉冲 \*/

&#x20;   GpioSetOutputVal(GPIO\_TRIG, WIFI\_IOT\_GPIO\_VALUE1);

&#x20;   hi\_udelay(20);

&#x20;   GpioSetOutputVal(GPIO\_TRIG, WIFI\_IOT\_GPIO\_VALUE0);



&#x20;   wait\_start = hi\_get\_us();

&#x20;   while (1) {

&#x20;       /\* 超时：避免模块没接/无回波时卡死 \*/

&#x20;       if ((hi\_get\_us() - wait\_start) > TIMEOUT\_US) {

&#x20;           printf("hcsr04 timeout (check wiring/power)\\r\\n");

&#x20;           return -1.0f;

&#x20;       }



&#x20;       GpioGetInputVal(GPIO\_ECHO, \&value);

&#x20;       if (value == WIFI\_IOT\_GPIO\_VALUE1 \&\& flag == 0) {

&#x20;           start\_time = hi\_get\_us();

&#x20;           flag = 1;

&#x20;       }

&#x20;       if (value == WIFI\_IOT\_GPIO\_VALUE0 \&\& flag == 1) {

&#x20;           time = hi\_get\_us() - start\_time;

&#x20;           break;

&#x20;       }

&#x20;   }



&#x20;   return time \* 0.034f / 2;

}



static void Hcsrtxt(void \*parame)

{

&#x20;   (void)parame;

&#x20;   printf("start test hcsr04\\r\\n");

&#x20;   hcsr\_gpio\_init();



&#x20;   while (1) {

&#x20;       float distance = GetDistance();

&#x20;       if (distance >= 0) {

&#x20;           printf("distance is %.1f (cm)\\r\\n", distance);

&#x20;       }

&#x20;       osDelay(200);

&#x20;   }

}



static void Hcsr04(void)

{

&#x20;   WatchDogDisable();

&#x20;   osThreadAttr\_t attr = {0};

&#x20;   attr.name = "Hcsr04";

&#x20;   attr.stack\_size = 10240;

&#x20;   attr.priority = osPriorityNormal;



&#x20;   if (osThreadNew((osThreadFunc\_t)Hcsrtxt, NULL, \&attr) == NULL) {

&#x20;       printf("Failed to create Task!\\n");

&#x20;   }

}



APP\_FEATURE\_INIT(Hcsr04);

