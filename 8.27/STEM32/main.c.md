\#include "stm32f10x.h"

\#include "sys.h"





// 引入中断中自动累加的时间戳（单位：毫秒）

extern volatile uint32\_t millis;





int main(void)

{

&#x20; uint32\_t led\_last\_time = 0;  // 记录上次亮灯的时间

&#x20; uint8\_t led\_step = 0;        // 亮灯步骤（0, 1, 2, 3...）  



Stm32\_Clock\_Init(9);

&#x20;   MY\_NVIC\_PriorityGroupConfig(2);

&#x20;   uart\_init(115200);

&#x20;   JTAG\_Set(JTAG\_SWD\_DISABLE);

&#x20;   JTAG\_Set(SWD\_ENABLE);

&#x20;   Encoder\_Init\_TIM2();

&#x20;   Encoder\_Init\_TIM3();

&#x20;   PWM\_Init(7199, 9);

&#x20;   colorful\_led\_Init();



&#x20;   SysTick\_Config(72000000 / 1000);  // 每1ms触发一次中断



&#x20;   printf("QST青软\\r\\n");



&#x20;

&#x20;   while(1)

&#x20;   {

&#x20;       System\_Control();  // 调用控制系统

&#x20;   }

}

