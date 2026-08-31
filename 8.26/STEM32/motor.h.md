\#ifndef \_\_MOTOR\_H

\#define \_\_MOTOR\_H



\#include "sys.h"



// 电机方向控制引脚（对应 PB14 和 PB13）

\#define AIN     PBout(14)

\#define BIN     PBout(13)



// PWM 比较寄存器（对应 TIM4 CH2 和 CH1）

\#define PWMA    TIM4->CCR2

\#define PWMB    TIM4->CCR1



// 函数声明

void Motor\_Init(void);

void PWM\_Init(u16 arr, u16 psc);

void Set\_Pwm(int moto1, int moto2);

u32 myabs(long int a);



\#endif

