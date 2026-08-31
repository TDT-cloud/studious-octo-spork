\#include "encoder.h"

\#include "stm32f10x\_gpio.h"



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

函数功能：把TIM2初始化为编码器接口模式

入口参数：无

返回  值：无

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

void Encoder\_Init\_TIM2(void)

{

&#x20;   TIM\_TimeBaseInitTypeDef TIM\_TimeBaseStructure;

&#x20;   TIM\_ICInitTypeDef TIM\_ICInitStructure;

&#x20;   GPIO\_InitTypeDef GPIO\_InitStructure;

&#x20;   RCC\_APB1PeriphClockCmd(RCC\_APB1Periph\_TIM2, ENABLE); //使能定时器4的时钟

&#x20;   RCC\_APB2PeriphClockCmd(RCC\_APB2Periph\_GPIOA, ENABLE); //使能PB端口时钟



&#x20;   GPIO\_InitStructure.GPIO\_Pin = GPIO\_Pin\_0 | GPIO\_Pin\_1; //端口配置

&#x20;   GPIO\_InitStructure.GPIO\_Mode = GPIO\_Mode\_IN\_FLOATING; //浮空输入

&#x20;   GPIO\_Init(GPIOA, \&GPIO\_InitStructure);                 //根据设定参数初始化GPIOB



&#x20;   TIM\_TimeBaseStructInit(\&TIM\_TimeBaseStructure);

&#x20;   TIM\_TimeBaseStructure.TIM\_Prescaler = 0x0; // 预分频器

&#x20;   TIM\_TimeBaseStructure.TIM\_Period = ENCODER\_TIM\_PERIOD; //设定计数器自动重装值

&#x20;   TIM\_TimeBaseStructure.TIM\_ClockDivision = TIM\_CKD\_DIV1; //选择时钟分频：不分频

&#x20;   TIM\_TimeBaseStructure.TIM\_CounterMode = TIM\_CounterMode\_Up; ///TIM向上计数

&#x20;   TIM\_TimeBaseInit(TIM2, \&TIM\_TimeBaseStructure);

&#x20;   TIM\_EncoderInterfaceConfig(TIM2, TIM\_EncoderMode\_TI12, TIM\_ICPolarity\_Rising, TIM\_ICPolarity\_Rising); //使用编码器模式3

&#x20;   TIM\_ICStructInit(\&TIM\_ICInitStructure);

&#x20;   TIM\_ICInitStructure.TIM\_ICFilter = 10;

&#x20;   TIM\_ICInit(TIM2, \&TIM\_ICInitStructure);

&#x20;   TIM\_ClearFlag(TIM2, TIM\_FLAG\_Update); //清除TIM的更新标志位

&#x20;   TIM\_ITConfig(TIM2, TIM\_IT\_Update, ENABLE);

&#x20;   //Reset counter

&#x20;   TIM\_SetCounter(TIM2, 0);

&#x20;   TIM\_Cmd(TIM2, ENABLE);

}



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

函数功能：把TIM4初始化为编码器接口模式

入口参数：无

返回  值：无

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

void Encoder\_Init\_TIM3(void)

{

&#x20;   TIM\_TimeBaseInitTypeDef TIM\_TimeBaseStructure;

&#x20;   TIM\_ICInitTypeDef TIM\_ICInitStructure;

&#x20;   GPIO\_InitTypeDef GPIO\_InitStructure;

&#x20;   RCC\_APB1PeriphClockCmd(RCC\_APB1Periph\_TIM3, ENABLE); //使能定时器4的时钟

&#x20;   RCC\_APB2PeriphClockCmd(RCC\_APB2Periph\_GPIOA, ENABLE); //使能PB端口时钟



&#x20;   GPIO\_InitStructure.GPIO\_Pin = GPIO\_Pin\_6 | GPIO\_Pin\_7; //端口配置

&#x20;   GPIO\_InitStructure.GPIO\_Mode = GPIO\_Mode\_IN\_FLOATING; //浮空输入

&#x20;   GPIO\_Init(GPIOA, \&GPIO\_InitStructure);                 //根据设定参数初始化GPIOB



&#x20;   TIM\_TimeBaseStructInit(\&TIM\_TimeBaseStructure);

&#x20;   TIM\_TimeBaseStructure.TIM\_Prescaler = 0x0; // 预分频器

&#x20;   TIM\_TimeBaseStructure.TIM\_Period = ENCODER\_TIM\_PERIOD; //设定计数器自动重装值

&#x20;   TIM\_TimeBaseStructure.TIM\_ClockDivision = TIM\_CKD\_DIV1; //选择时钟分频：不分频

&#x20;   TIM\_TimeBaseStructure.TIM\_CounterMode = TIM\_CounterMode\_Up; ///TIM向上计数

&#x20;   TIM\_TimeBaseInit(TIM3, \&TIM\_TimeBaseStructure);

&#x20;   TIM\_EncoderInterfaceConfig(TIM3, TIM\_EncoderMode\_TI12, TIM\_ICPolarity\_Rising, TIM\_ICPolarity\_Rising); //使用编码器模式3

&#x20;   TIM\_ICStructInit(\&TIM\_ICInitStructure);

&#x20;   TIM\_ICInitStructure.TIM\_ICFilter = 10;

&#x20;   TIM\_ICInit(TIM3, \&TIM\_ICInitStructure);

&#x20;   TIM\_ClearFlag(TIM3, TIM\_FLAG\_Update); //清除TIM的更新标志位

&#x20;   TIM\_ITConfig(TIM3, TIM\_IT\_Update, ENABLE);

&#x20;   //Reset counter

&#x20;   TIM\_SetCounter(TIM3, 0);

&#x20;   TIM\_Cmd(TIM3, ENABLE);

}



/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*

函数功能：单位时间读取编码器计数

入口参数：定时器

返回  值：速度值

\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/

static long Encoder\_TIM\_A\_now;

static long Encoder\_TIM\_B\_now;



int Read\_Encoder(u8 TIMX)

{

&#x20;   int Encoder\_TIM;



&#x20;   switch(TIMX)

&#x20;   {

&#x20;       case 2:

&#x20;           TIM\_ClearITPendingBit(TIM2, TIM\_IT\_Update);

&#x20;           Encoder\_TIM\_A\_now = (short)TIM2 -> CNT;    //取两次之间的差值



&#x20;           Encoder\_TIM = Encoder\_TIM\_A\_now;

&#x20;           TIM\_SetCounter(TIM2, 0);

&#x20;           break;



&#x20;       case 3:

&#x20;           TIM\_ClearITPendingBit(TIM3, TIM\_IT\_Update);

&#x20;           Encoder\_TIM\_B\_now = (short)TIM3 -> CNT; //取两次之间的差值



&#x20;           Encoder\_TIM = Encoder\_TIM\_B\_now;

&#x20;           TIM\_SetCounter(TIM3, 0);

&#x20;           break;



&#x20;       default:

&#x20;           Encoder\_TIM = 0;

&#x20;   }



&#x20;   return Encoder\_TIM;

}

