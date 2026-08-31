\#include <stdio.h>

\#include <string.h>

\#include <unistd.h>

\#include "ohos\_init.h"

\#include "cmsis\_os2.h"

\#include "wifiiot\_errno.h"

\#include "wifiiot\_gpio.h"

\#include "wifiiot\_gpio\_ex.h"

\#include "wifiiot\_adc.h"

\#include "wifiiot\_uart.h"



// ========== 变量和宏必须放在这里（函数之前）==========

typedef struct {

&#x20;   char \*Buf;

&#x20;   uint8\_t Idx;

} MSGQUEUE\_OBJ\_t;



MSGQUEUE\_OBJ\_t msg;



typedef struct {

&#x20;   char \*Buf;

&#x20;   uint8\_t Idx;

} MSGQUEUE\_OBJ\_t\_rx;



MSGQUEUE\_OBJ\_t\_rx msg\_rx;



osMessageQueueId\_t mid\_MsgQueue;

osStatus\_t status;



\#define MSGQUEUE\_OBJECTS 16

\#define UART\_TASK\_STACK\_SIZE (1024 \* 16)

\#define UART\_TASK\_PRIO 25

\#define UART\_BUFF\_SIZE 1000



static const char \*data = "Hello, QST!\\r\\n";



// ========== 下面才是函数 ==========

static void UART\_Task(void)

{

&#x20;   uint32\_t ret;



&#x20;   GpioInit();

&#x20;   IoSetFunc(WIFI\_IOT\_IO\_NAME\_GPIO\_0, WIFI\_IOT\_IO\_FUNC\_GPIO\_0\_UART1\_TXD);

&#x20;   IoSetFunc(WIFI\_IOT\_IO\_NAME\_GPIO\_1, WIFI\_IOT\_IO\_FUNC\_GPIO\_1\_UART1\_RXD);



&#x20;   WifiIotUartAttribute uart\_attr = {

&#x20;       .baudRate = 9600,

&#x20;       .dataBits = 8,

&#x20;       .stopBits = 1,

&#x20;       .parity = 0,

&#x20;   };



&#x20;   ret = UartInit(WIFI\_IOT\_UART\_IDX\_1, \&uart\_attr, NULL);

&#x20;   if (ret != WIFI\_IOT\_SUCCESS) {

&#x20;       printf("Failed to init uart! Err code = %d\\n", ret);

&#x20;       return;

&#x20;   }

&#x20;   printf("UART Test Start\\n");

&#x20;   while (1) {

&#x20;       printf("\*\*\*\*\*\*\*\*\*\*\*\*\*UART\_example\*\*\*\*\*\*\*\*\*\*\*\*\*\*\\r\\n");

&#x20;       UartWrite(WIFI\_IOT\_UART\_IDX\_1, (unsigned char \*)data, strlen(data));

&#x20;       status = osMessageQueueGet(mid\_MsgQueue, \&msg\_rx, NULL, osWaitForever);

&#x20;       if (status == osOK) {

&#x20;           printf("Message Queue id:%d, Get msg\_rx:%s\\n", msg\_rx.Idx, msg\_rx.Buf);

&#x20;       }

&#x20;   }

}



void thread2(void)

{

&#x20;   uint8\_t rt;

&#x20;   uint8\_t uart\_buff\[UART\_BUFF\_SIZE] = {0};

&#x20;   uint8\_t \*uart\_buff\_ptr = uart\_buff;

&#x20;   sleep(1);

&#x20;   msg.Idx = 12U;

&#x20;   while (1) {

&#x20;       printf("任务2正在运行!\\n");

&#x20;       rt = UartRead(WIFI\_IOT\_UART\_IDX\_1, uart\_buff\_ptr, UART\_BUFF\_SIZE);

&#x20;       printf("Uart1 read data:%s\\n", uart\_buff\_ptr);

&#x20;       uart\_buff\_ptr\[rt] = '\\0';

&#x20;       msg.Buf = (char \*)uart\_buff\_ptr;

&#x20;       rt = osMessageQueuePut(mid\_MsgQueue, \&msg, 0U, 0U);

&#x20;       if (rt == 0) {

&#x20;           printf("Message Queue Send msg:%s\\n", msg.Buf);

&#x20;       } else {

&#x20;           printf("Message Queue Send msg failed\\n");

&#x20;       }

&#x20;       sleep(1);

&#x20;   }

}



void thread3(void)

{

&#x20;   while (1) {

&#x20;       printf("任务3正在运行!\\n");

&#x20;       sleep(3);

&#x20;   }

}



static void UART\_ExampleEntry(void)

{

&#x20;   mid\_MsgQueue = osMessageQueueNew(MSGQUEUE\_OBJECTS, 100, NULL);

&#x20;   if (mid\_MsgQueue == NULL) {

&#x20;       printf("Falied to create Message Queue!\\n");

&#x20;   }



&#x20;   osThreadAttr\_t attr;



&#x20;   attr.name = "UART\_Task";

&#x20;   attr.attr\_bits = 0U;

&#x20;   attr.cb\_mem = NULL;

&#x20;   attr.cb\_size = 0U;

&#x20;   attr.stack\_mem = NULL;

&#x20;   attr.stack\_size = UART\_TASK\_STACK\_SIZE;

&#x20;   attr.priority = UART\_TASK\_PRIO;



&#x20;   if (osThreadNew((osThreadFunc\_t)UART\_Task, NULL, \&attr) == NULL) {

&#x20;       printf("Falied to create UART\_Task!\\n");

&#x20;   }



&#x20;   attr.name = "thread2";

&#x20;   attr.stack\_size = UART\_TASK\_STACK\_SIZE;

&#x20;   attr.priority = 25;

&#x20;   if (osThreadNew((osThreadFunc\_t)thread2, NULL, \&attr) == NULL) {

&#x20;       printf("Falied to create thread2!\\n");

&#x20;   }



&#x20;   attr.name = "thread3";

&#x20;   attr.stack\_size = 1024;

&#x20;   attr.priority = 25;

&#x20;   if (osThreadNew((osThreadFunc\_t)thread3, NULL, \&attr) == NULL) {

&#x20;       printf("Falied to create thread3!\\n");

&#x20;   }

}



SYS\_RUN(UART\_ExampleEntry);

