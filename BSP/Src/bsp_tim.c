
/*******************************************************
 Copyright (C), HangZhou Jianjia Co.,Ltd.
 File name:         bsp_tim.c
 Author: PAN        Version: V1.0       Date:2026/09/18
 Description:       TIM2定时器（0.5ms中断）
                    移植自IAR原版bsp_timer.c的TIM2中断（原版arr=1000,psc=35,0.5ms）：
                      - LED节奏（25ms节拍）：无使能=100ms快闪；15V档=250ms翻一次；12V档=1s翻一次
                      - ADC采样（2.5ms周期）：PC1一阶IIR滤波（15/20旧值+5/20新值）
                      - 阈值判断：滤波值>4000→0(断) >2000→1(15V档) >900→2(12V档)

                    帧命令执行不在中断中（本工程约定：bsp_usart置标志，app_task主循环执行）

 Function List:     Sys_Delay()                      毫秒延时
                    TIM2_IT_Start()                  启动TIM2中断
                    HAL_TIM_PeriodElapsedCallback()  定时中断回调
 History:
*******************************************************/

#include "bsp_tim.h"
#include "bsp_gpio.h"
#include "bsp_adc.h"

extern uint8_t CTL_SWITCH;    // 当前动力档位，app_task.c定义
extern uint8_t CTL_SWITCH_EN; // 动力输出使能，app_task.c定义

volatile uint8_t cmd_flash = 0; // 收到上位机指令的闪烁请求：待翻转拍数，0=空闲，bsp_usart.c置2

void Sys_Delay(uint16_t time_ms)
{
    HAL_Delay(time_ms);
}

void TIM2_IT_Start(void)
{
    HAL_TIM_Base_Start_IT(&htim2);
}

// TIM2溢出中断（2khz），LED节奏指示 + ADC采样判档
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    static uint16_t time_3state = 0;
    static uint8_t timer_cnt = 0;
    static uint8_t led_cnt[3] = {0, 0, 0}; /* LED节奏计数：[0]=12V档 [1]=15V档 [2]=未使能/档位0 */
    static uint16_t adc_voltage = 0;      /* IIR滤波后的ADC值 */
    static uint8_t CTL_RANGE_last = 0xFF; /* 上一次采样的档位 */
    static uint8_t CTL_RANGE_cnt = 0;

    if (htim->Instance == TIM2)
    {
        /* LED节奏：25ms节拍 */
        time_3state++;
        if (time_3state >= LED_TICK_CNT)
        {
            time_3state = 0;
            if (cmd_flash > 0) /* 收到上位机指令：优先闪烁，暂停档位节奏 */
            {
                cmd_flash--;
                LED1_Toggle(); /* 两拍：亮25ms + 灭25ms */
            }
            else  //没收到上位机指令 常态--prz
            {
                if (CTL_SWITCH_EN)// 使能输出：档位节奏
                {
                    if (CTL_SWITCH == 2) /* 12V档：亮300ms/灭300ms 闪2下(0~47拍)，再灭1s(48~87拍) */
                    {
                        // led_cnt[0]++;
                        // if (led_cnt[0] >= 88)
                        // {
                        //     led_cnt[0] = 0; /* 88 x 25ms = 2200ms */
                        // }

                        // if (led_cnt[0] < 48 && led_cnt[0] % 24 < 12) //前一半时间
                        // {
                        //     LED1_ON();
                        // }
                        // else
                        // {
                        //     LED1_OFF();
                        // }
                        LED1_ON();//改成常亮

                    }
                    else if (CTL_SWITCH == 1) /* 15V档：亮300ms/灭300ms 闪3下(0~71拍)，再灭1s(72~111拍) */
                    {
                        // led_cnt[1]++;
                        // if (led_cnt[1] >= 112)
                        // {
                        //     led_cnt[1] = 0; /* 112 x 25ms = 2800ms */
                        // }

                        // if (led_cnt[1] < 72 && led_cnt[1] % 24 < 12) //前一半时间
                        // {
                        //     LED1_ON();
                        // }
                        // else
                        // {
                        //     LED1_OFF();
                        // }
                        LED1_ON();//改成常亮
                    } 
                    else /* 使能但档位0：正常1s闪一下 但是很快CTL_SWITCH_EN被禁用 但是很快CTL_SWITCH_EN被禁用基本上进不来 -prz*/  
                    {
                        led_cnt[2]++;
                        if (led_cnt[2] >= 40) /* 40 x 25ms = 1000ms翻转 */
                        {
                            led_cnt[2] = 0;
                            LED1_Toggle();
                        }
                    }
                }
                else  //无挡位使能
                {
                    led_cnt[2]++;
                    if (CTL_SWITCH == 1 || CTL_SWITCH == 2)  //插了12V/15V但没发使能：快闪250ms
                    {
                        if (led_cnt[2] >= 10)
                        {
                            led_cnt[2] = 0;
                            LED1_Toggle();
                        }
                    }
                    else  //没插或档位0：慢闪1s
                    {
                        if (led_cnt[2] >= 40)
                        {
                            led_cnt[2] = 0;
                            LED1_Toggle();
                        }
                    }
                }
                
            }
       
        }

        /* ADC采样与阈值判断：5ms周期 */
        // 标志位 等待主循环去执行通断电
        timer_cnt++;
        if (timer_cnt >= ADC_SCHEDULE_CNT)
        {
            timer_cnt = 0;
            uint16_t adc_tmp = Get_Adc();
            uint8_t CTL_RANGE;

            adc_voltage = adc_voltage * 12 / 20 + adc_tmp * 8 / 20; //一阶IIR滤波

            if (adc_voltage > 4000)
                CTL_RANGE = 0;          /* 拔出 */
            else if (adc_voltage > 2000)
                CTL_RANGE = 1;          /* 15V */
            else if (adc_voltage > 750)
                CTL_RANGE = 2;          /* 12V */
            else
                CTL_RANGE = 0;          /* 欠压，断开 */

            /* 同一档连续4次（4 x 5ms）才写入，过渡和单次干扰不改档 */
            if (CTL_RANGE != CTL_RANGE_last)
            {
                CTL_RANGE_last = CTL_RANGE;
                CTL_RANGE_cnt = 1;
            }
            else if (CTL_RANGE_cnt < 7)
            {
                CTL_RANGE_cnt++;
                if (CTL_RANGE_cnt >= 7)
                    CTL_SWITCH = CTL_RANGE;
            }

        }
    }
}
