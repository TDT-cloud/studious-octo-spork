\#include "stm32f10x.h"

\#include "sys.h"

\#include "motor.h"   

int main(void)

{

&#x20;   RCC->CSR |= 1<<24;                          // 清除

&#x20;   Stm32\_Clock\_Init(9);                        // 外部时钟8Mhz 9倍频  8\*9= 72mhz倍频72mhz

&#x20;   MY\_NVIC\_PriorityGroupConfig(2);             // ======中断优先级分组

&#x20;   uart\_init(115200);                          // ======串口初始化为115200

&#x20;   JTAG\_Set(JTAG\_SWD\_DISABLE);                 // ======关闭JTAG接口

&#x20;   JTAG\_Set(SWD\_ENABLE);                       // ======打开SWD接口 可以利用主板的SWD接口调试

&#x09;  Motor\_Init();

&#x20;   PWM\_Init(7199, 9);                          // ======定时器初始化 频率1000

&#x20;   colorful\_led\_Init();                        // ======炫彩灯初始化

&#x20;   printf("QST青软\\r\\n");

&#x20;   /\*\*主要程序\*\*/



&#x20;   while(1)

&#x20;   {

&#x20;       Set\_Pwm(-3000, 2500);                    // 设置左右轮速度

&#x20;       delay\_ms(100);

&#x20;   }

}

