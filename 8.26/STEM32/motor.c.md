\#include "motor.h"



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

&#x20; 函数功能：初始化电机方向

&#x20; 入口参数：无

&#x20; 返回值：无

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

void Motor\_Init(void)

{

&#x20;   GPIO\_InitTypeDef GPIO\_InitStructure;

&#x20;   RCC\_APB2PeriphClockCmd(RCC\_APB2Periph\_GPIOB, ENABLE);     // 使能PB端口时钟

&#x20;   GPIO\_InitStructure.GPIO\_Pin = GPIO\_Pin\_14 | GPIO\_Pin\_13;   // 端口配置

&#x20;   GPIO\_InitStructure.GPIO\_Mode = GPIO\_Mode\_Out\_PP;           // 推挽输出

&#x20;   GPIO\_InitStructure.GPIO\_Speed = GPIO\_Speed\_50MHz;          // 50M

&#x20;   GPIO\_Init(GPIOB, \&GPIO\_InitStructure);                     // 根据设定参数初始化GPIOB

&#x20;   AIN = 0;

&#x20;   BIN = 0;

}



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

&#x20; 函数功能：初始化定时器pwm

&#x20; 入口参数：无

&#x20; 返回值：无

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

void PWM\_Init(u16 arr, u16 psc)

{

&#x20;   GPIO\_InitTypeDef GPIO\_InitStructure;

&#x20;   TIM\_TimeBaseInitTypeDef TIM\_TimeBaseStructure;

&#x20;   TIM\_OCInitTypeDef TIM\_OCInitStructure;



&#x20;   Motor\_Init();



&#x20;   RCC\_APB1PeriphClockCmd(RCC\_APB1Periph\_TIM4, ENABLE);       // 使能TIM4时钟

&#x20;   RCC\_APB2PeriphClockCmd(RCC\_APB2Periph\_GPIOB, ENABLE);      // 使能GPIOB外设时钟



&#x20;   // 设置该引脚为复用输出功能,输出TIM4 CH1 CH2的PWM脉冲波形

&#x20;   GPIO\_InitStructure.GPIO\_Pin = GPIO\_Pin\_6 | GPIO\_Pin\_7;     // TIM\_CH1 / TIM\_CH2

&#x20;   GPIO\_InitStructure.GPIO\_Mode = GPIO\_Mode\_AF\_PP;            // 复用推挽输出

&#x20;   GPIO\_InitStructure.GPIO\_Speed = GPIO\_Speed\_50MHz;

&#x20;   GPIO\_Init(GPIOB, \&GPIO\_InitStructure);



&#x20;   TIM\_TimeBaseStructure.TIM\_Period = arr;                    // 自动重装载寄存器值

&#x20;   TIM\_TimeBaseStructure.TIM\_Prescaler = psc;                 // 预分频值

&#x20;   TIM\_TimeBaseStructure.TIM\_ClockDivision = 0;               // 时钟分割

&#x20;   TIM\_TimeBaseStructure.TIM\_CounterMode = TIM\_CounterMode\_Up; // 向上计数模式

&#x20;   TIM\_TimeBaseInit(TIM4, \&TIM\_TimeBaseStructure);            // 初始化时间基数



&#x20;   TIM\_OCInitStructure.TIM\_OCMode = TIM\_OCMode\_PWM1;          // PWM模式1

&#x20;   TIM\_OCInitStructure.TIM\_OutputState = TIM\_OutputState\_Enable; // 比较输出使能

&#x20;   TIM\_OCInitStructure.TIM\_Pulse = 0;                         // 脉冲值

&#x20;   TIM\_OCInitStructure.TIM\_OCPolarity = TIM\_OCPolarity\_High;  // 输出极性高

&#x20;   TIM\_OC1Init(TIM4, \&TIM\_OCInitStructure);                   // 初始化CH1

&#x20;   TIM\_OC2Init(TIM4, \&TIM\_OCInitStructure);                   // 初始化CH2



&#x20;   TIM\_CtrlPWMOutputs(TIM4, ENABLE);                          // MOE 主输出使能



&#x20;   TIM\_OC1PreloadConfig(TIM4, TIM\_OCPreload\_Enable);          // CH1预装载使能

&#x20;   TIM\_OC2PreloadConfig(TIM4, TIM\_OCPreload\_Enable);          // CH2预装载使能



&#x20;   TIM\_ARRPreloadConfig(TIM4, ENABLE);                        // ARR预装载使能



&#x20;   TIM\_Cmd(TIM4, ENABLE);                                     // 使能TIM4

}



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

&#x20; 函数功能：绝对值函数

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

u32 myabs(long int a)

{

&#x20;   u32 temp;

&#x20;   if(a < 0)

&#x20;       temp = -a;

&#x20;   else

&#x20;       temp = a;

&#x20;   return temp;

}



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

&#x20; 函数功能：设置PWM占空比（设置左右轮速度）

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

void Set\_Pwm(int moto1, int moto2)

{

&#x20;   // XIN PWMX 在 motor.h 中有定义

&#x20;   if(moto2 >= 0) {

&#x20;       AIN = 0;

&#x20;       PWMA = myabs(moto2);

&#x20;   } else {

&#x20;       AIN = 1;

&#x20;       PWMA = 7199 - myabs(moto2);

&#x20;   }



&#x20;   if(moto1 >= 0) {

&#x20;       BIN = 0;

&#x20;       PWMB = myabs(moto1);

&#x20;   } else {

&#x20;       BIN = 1;

&#x20;       PWMB = 7199 - myabs(moto1);

&#x20;   }

}

