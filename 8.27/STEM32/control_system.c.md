\#include "control\_system.h"



int L\_coder, R\_coder;

int Motor\_A, Motor\_B;

int OverflowTime = 100;

extern volatile uint32\_t millis;  

volatile uint32\_t seconds = 0;



// =========================================================

// 增量式PI/PID控制 - 电机A（左轮）

// =========================================================

int Incremental\_PI\_A(int Encoders\_A, int Target\_A)

{

&#x20;   float Velocity\_KP = 7.0, Velocity\_KI = 0.016, Velocity\_KD = 0.003;

&#x20;   static int Pwm\_A = 0;

&#x20;   static int Integral\_A = 0;

&#x20;   static float Error\_prev\_A = 0;

&#x20;   float MaxIntegral = 0.0, MinIntegral = 0.0;

&#x20;   float Error\_A = (float)(Target\_A - Encoders\_A);



&#x20;   // ★ 关键修改：当目标速度为0时，彻底清零PID状态，防止输出锁死

&#x20;   if (Target\_A == 0) {

&#x20;       Pwm\_A = 0;

&#x20;       Integral\_A = 0;

&#x20;       Error\_prev\_A = 0;

&#x20;       return 0;

&#x20;   }



&#x20;   Integral\_A += Error\_A;

&#x20;   MaxIntegral = (float)(7199 / Velocity\_KI);

&#x20;   MinIntegral = -(float)(7199 / Velocity\_KI);

&#x20;   if (Integral\_A > MaxIntegral) Integral\_A = MaxIntegral;

&#x20;   else if (Integral\_A < MinIntegral) Integral\_A = MinIntegral;



&#x20;   Pwm\_A += Velocity\_KP \* Error\_A + Velocity\_KI \* Integral\_A + Velocity\_KD \* (Error\_A - Error\_prev\_A);

&#x09;

&#x20;   if (Pwm\_A > 7199) Pwm\_A = 7199;

&#x20;   else if (Pwm\_A < -7199) Pwm\_A = -7199;



&#x20;   Error\_prev\_A = Error\_A;

&#x20;   return Pwm\_A;

}



// =========================================================

// 增量式PI/PID控制 - 电机B（右轮）

// =========================================================

int Incremental\_PI\_B(int Encoders\_B, int Target\_B)

{

&#x20;   float Velocity\_KP = 7.0, Velocity\_KI = 0.016, Velocity\_KD = 0.003;

&#x20;   static int Pwm\_B = 0;

&#x20;   static int Integral\_B = 0;

&#x20;   static float Error\_prev\_B = 0;

&#x20;   float MaxIntegral = 0.0, MinIntegral = 0.0;

&#x20;   float Error\_B = (float)(Target\_B - Encoders\_B);



&#x20;   // ★ 关键修改：当目标速度为0时，彻底清零PID状态，防止输出锁死

&#x20;   if (Target\_B == 0) {

&#x20;       Pwm\_B = 0;

&#x20;       Integral\_B = 0;

&#x20;       Error\_prev\_B = 0;

&#x20;       return 0;

&#x20;   }



&#x20;   Integral\_B += Error\_B;

&#x20;   MaxIntegral = (float)(7199 / Velocity\_KI);

&#x20;   MinIntegral = -(float)(7199 / Velocity\_KI);

&#x20;   if (Integral\_B > MaxIntegral) Integral\_B = MaxIntegral;

&#x20;   else if (Integral\_B < MinIntegral) Integral\_B = MinIntegral;



&#x20;   Pwm\_B += Velocity\_KP \* Error\_B + Velocity\_KI \* Integral\_B + Velocity\_KD \* (Error\_B - Error\_prev\_B);



&#x20;   if (Pwm\_B > 7199) Pwm\_B = 7199;

&#x20;   else if (Pwm\_B < -7199) Pwm\_B = -7199;



&#x20;   Error\_prev\_B = Error\_B;

&#x20;   return Pwm\_B;

}



// 速度转换：rad/s 转为 编码器脉冲/100ms

int Rs\_To\_CPR(float rads)

{

&#x20;   int CRP = 0;

&#x20;   CRP = rads \* ((700 \* 4) / (1000 / OverflowTime));

&#x20;   return CRP;

}



// =========================================================

// 主控制循环

// =========================================================

void System\_Control(void)

{

&#x20;   static uint32\_t last\_print\_time = 0;  

&#x20;   

&#x20;   static int run\_state = 0;             

&#x20;   static long R\_accumulate = 0;         

&#x20;   static uint32\_t wait\_start\_time = 0;



&#x20;   int TageA = 0, TageB = 0;

&#x20;   long abs\_acc;

&#x20;   L\_coder = Read\_Encoder(2);

&#x20;   R\_coder = Read\_Encoder(3);



&#x20;   R\_accumulate += R\_coder;



&#x20;   // ★ 取绝对值，不管编码器方向是正还是负

&#x20;   abs\_acc = (R\_accumulate < 0) ? -R\_accumulate : R\_accumulate;



&#x20;   switch (run\_state)

&#x20;   {

&#x20;       case 0:  // 前进

&#x20;           TageA = Rs\_To\_CPR(1.0);

&#x20;           TageB = Rs\_To\_CPR(1.0);

&#x20;           if (abs\_acc >= 19721)       // ★ 绝对值判断

&#x20;           {

&#x20;               run\_state = 1;

&#x20;               R\_accumulate = 0;             

&#x20;               wait\_start\_time = millis;

&#x20;           }

&#x20;           break;



&#x20;       case 1:  // 等待1秒

&#x20;           TageA = 0;

&#x20;           TageB = 0;

&#x20;           if (millis - wait\_start\_time >= 1000)

&#x20;           {

&#x20;               run\_state = 2;

&#x20;               R\_accumulate = 0;             

&#x20;           }

&#x20;           break;



&#x20;       case 2:  // 后退

&#x20;           TageA = -Rs\_To\_CPR(1.0);

&#x20;           TageB = -Rs\_To\_CPR(1.0);

&#x20;           if (abs\_acc >= 19721)       // ★ 绝对值判断

&#x20;           {

&#x20;               run\_state = 3;

&#x20;               R\_accumulate = 0;

&#x20;           }

&#x20;           break;



&#x20;       case 3:  // 完成，停止

&#x20;           TageA = 0;

&#x20;           TageB = 0;

&#x20;           break;

&#x20;   }



&#x20;   Motor\_A = Incremental\_PI\_A(L\_coder, TageA);

&#x20;   Motor\_B = Incremental\_PI\_B(R\_coder, TageB);

&#x20;   Set\_Pwm(Motor\_A, Motor\_B);



&#x20;   if (millis - last\_print\_time >= 100) 

&#x20;   {

&#x20;       last\_print\_time = millis;

&#x20;       printf("state:%d R\_acc:%ld abs:%ld TageA:%d TageB:%d PWM\_A:%d PWM\_B:%d\\r\\n",

&#x20;              run\_state, R\_accumulate, abs\_acc, TageA, TageB, Motor\_A, Motor\_B);

&#x20;   }

}

