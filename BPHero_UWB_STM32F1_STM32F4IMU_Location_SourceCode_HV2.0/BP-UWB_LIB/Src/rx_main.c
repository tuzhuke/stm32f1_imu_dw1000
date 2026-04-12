/* Includes ------------------------------------------------------------------*/
#include <stdio.h>
#include "deca_device_api.h"
#include "deca_regs.h"
#include "deca_sleep.h"
#include "port.h"
#ifdef LCD_ENABLE
#include "lcd_oled.h"
#endif
#include "frame_header.h"
#include "bp_filter.h"
#include "common_header.h"
#include "bphero_uwb.h"
#include "dwm1000_timestamp.h"
#include "kalman.h"

//static void Handle_TimeStamp(void);
/*******************************************************************************************************************/
//TWR过程中用到的6个时间戳，RX TX NODE一共用到6个，这里用static定义，放置和tx_main.c冲突
//！！！TWR 定位原理说明，请参见51uwb.cn视频讲解！！！
//视频1 ： https://www.bilibili.com/video/BV1jt4y1y7v8/
//视频2 ： https://www.bilibili.com/video/BV1GT4y1J7Ky/
static uint64 poll_rx_ts;
static uint64 resp_tx_ts;
static uint64 final_rx_ts;

//static uint64 poll_tx_ts;
//static uint64 resp_rx_ts;
//static uint64 final_tx_ts;
/*******************************************************************************************************************/

static srd_msg_dsss *msg_f ;
static double tof;
static double distance_temp = 0;
static double distance[256] = {0};
extern dwt_config_t config;
/*******************************************************************************
* 函数名  : Simple_Rx_Callback
* 描述    : RX 节点DW1000 中断回调函数
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 当节点DW1000收到信息后会触发中断调用到这个函数
*******************************************************************************/
void Simple_Rx_Callback()
{
    uint32 status_reg = 0,i=0;
    //计算距离的中间变量
    uint32 poll_tx_ts, resp_rx_ts, final_tx_ts;
    uint32 poll_rx_ts_32, resp_tx_ts_32, final_rx_ts_32;
    double Ra, Rb, Da, Db;
    int64 tof_dtu;
    //清空接收buffer
    for (i = 0 ; i < FRAME_LEN_MAX; i++ )
    {
        rx_buffer[i] = '\0';
    }
    //通过帧过滤功能，配置UWB不接收任何数据，相当于关闭接收
    dwt_enableframefilter(DWT_FF_NOTYPE_EN);//disable recevie
    //读取UWB状态寄存器
    status_reg = dwt_read32bitreg(SYS_STATUS_ID);
    //判断是否有完整数据接收完毕
    if (status_reg & SYS_STATUS_RXFCG)
    {
        //读取接收到的数据长度
        frame_len = dwt_read32bitreg(RX_FINFO_ID) & RX_FINFO_RXFL_MASK_1023;
        //如果数据长度小于最大值，认为是合理的
        if (frame_len <= FRAME_LEN_MAX)
        {
            //读取接收到的数据
            dwt_readrxdata(rx_buffer, frame_len, 0);
            //将数据强制转换成约定格式
            msg_f = (srd_msg_dsss*)rx_buffer;
            //提取发送该数据的短地址，并赋值到将要发送信息的目标地址
            //哪里来的信息，后面回复给谁
            msg_f_send.destAddr[0] = msg_f->sourceAddr[0];
            msg_f_send.destAddr[1] = msg_f->sourceAddr[1];
            //提取sequence Num
            msg_f_send.seqNum = msg_f->seqNum;
            //因为我们TWR交互只用到第一个数据，所以这里只判断第一个数据就可以
            switch(msg_f->messageData[0])
            {
            case 'P'://字符P是rx节点tx节点POLL信息
                //保存接收到这个信息的时间戳
                msg_f_send.messageData[0]='A';//Poll ack message
                //将上次测距信息打包发送
                int temp = (int)(distance[msg_f_send.destAddr[0]]*100);//convert m to cm
                msg_f_send.messageData[1]=temp/100;
                msg_f_send.messageData[2]=temp%100;
                //将要发送的数据写入到UWB寄存器内
                dwt_writetxdata(14, (uint8 *)&msg_f_send, 0) ; // write the frame data
                //告知UWB发送数据偏移为0
                dwt_writetxfctrl(14, 0);
                //启动立即发送
                dwt_starttx(DWT_START_TX_IMMEDIATE);
                //等待发送完成
                //MUST WAIT!!!!!
                while (!(dwt_read32bitreg(SYS_STATUS_ID) & SYS_STATUS_TXFRS))
                { };
                dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_TXFRS);//清除发送完成标志
                poll_rx_ts = get_rx_timestamp_u64();//读取接收到该信息的时间戳
                break;

            case 'F'://字符F是rx节点tx节点Final信息
                //保存发送A信息的时间戳
                resp_tx_ts = get_tx_timestamp_u64();
                //保存接收‘F'信息的时间戳
                final_rx_ts = get_rx_timestamp_u64();
                //提取数据包载荷中时间戳信息
                final_msg_get_ts(&msg_f->messageData[FINAL_MSG_POLL_TX_TS_IDX], &poll_tx_ts);
                final_msg_get_ts(&msg_f->messageData[FINAL_MSG_RESP_RX_TS_IDX], &resp_rx_ts);
                final_msg_get_ts(&msg_f->messageData[FINAL_MSG_FINAL_TX_TS_IDX], &final_tx_ts);
                //根据TWR算法计算距离，这个部分可以参考51uwb.cn的视频讲解说明
                poll_rx_ts_32 = (uint32)poll_rx_ts;
                resp_tx_ts_32 = (uint32)resp_tx_ts;
                final_rx_ts_32 = (uint32)final_rx_ts;
                Ra = (double)(resp_rx_ts - poll_tx_ts);
                Rb = (double)(final_rx_ts_32 - resp_tx_ts_32);
                Da = (double)(final_tx_ts - resp_rx_ts);
                Db = (double)(resp_tx_ts_32 - poll_rx_ts_32);
                tof_dtu = (int64)((Ra * Rb - Da * Db) / (Ra + Rb + Da + Db));

                tof = tof_dtu * DWT_TIME_UNITS;
                distance_temp = tof * SPEED_OF_LIGHT;
                //距离减去矫正系数
                //官方提供的校正参考，可以根据实际情况略微修改
                //如果测得距离和实际距离有较大差异，但是测得距离较稳定，首先考虑天线延时校正
                //天线延时校正参考视频https://www.bilibili.com/video/bv1154y1q7Qp
                distance[msg_f_send.destAddr[0]] = distance_temp - dwt_getrangebias(config.chan,(float)distance_temp, config.prf);
                //对距离信息进行kalman滤波处理
                distance[msg_f_send.destAddr[0]] = KalManById(msg_f_send.destAddr[0], (float)distance[msg_f_send.destAddr[0]]);
                break;
            //标签发送的三个距离信息-->只有地址为0x0001的基站才会收到这个信息
            case 'M':
                //将收到的距离信息通过串口发送给电脑上位机
                //这里发送长度为16字节，如果自己更改通信协议，记得修改这个长度
//										USART_puts(&msg_f->messageData[1],16);
                HAL_UART_Transmit(&UWB_USART, (uint8_t *)&msg_f->messageData[1], 18, 0xFFFF);
                break;
           //标签发送的跟随小车控制信息-->只有地址为0x0001的基站才会收到这个信息
            case 'C':
                //将收到的距离信息通过串口发送给小车的主控
                //这里发送长度为1字节，如果自己更改通信协议，记得修改这个长度
								//	USART_puts(&msg_f->messageData[1],16);
                HAL_UART_Transmit(&UWB_USART, (uint8_t *)&msg_f->messageData[1], 1, 0xFFFF);
                break;
            default:
                break;
            }
        }
        dwt_write32bitreg(SYS_STATUS_ID, (SYS_STATUS_RXFCG | SYS_STATUS_ALL_RX_ERR));//清理接收标识
        dwt_enableframefilter(DWT_FF_DATA_EN);//使能帧过滤功能
        dwt_setrxtimeout(0);//设定timeout，值为0表示一直等待接收不会timeout
        dwt_rxenable(0);//开启DW1000接收器
    }
    else
    {
        dwt_write32bitreg(SYS_STATUS_ID, (SYS_STATUS_RXFCG | SYS_STATUS_ALL_RX_ERR));//清理接收标识
        dwt_enableframefilter(DWT_FF_DATA_EN);//使能帧过滤功能
        dwt_setrxtimeout(0);//设定timeout，值为0表示一直等待接收不会timeout
        dwt_rxenable(0);//开启DW1000接收器
    }
}


#ifdef RX_NODE
#include "tim.h"
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if(htim==(&UWB_htim))
    {
        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_0);
    }
}
#endif

#include "main.h"
/*******************************************************************************
* 函数名  : rx_main
* 描述    : 基站主函数
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 1主要通过液晶显示信息
						2注册回调函数
						3使用定时器周期性发送信息
*******************************************************************************/
int rx_main(void)
{
#ifdef LCD_ENABLE
    OLED_ShowString(0,0,"   51UWB Node");
    OLED_ShowString(0,2,"  www.51uwb.cn");
    OLED_ShowString(0,4,"    Rx Node ");
#endif
    dwt_setrxtimeout(0);
    //启动接收
    //Step1:启动帧过滤功能 --> 只接收数据包，更多帧过滤功能相关内容可以参考51uwb.cn
    dwt_enableframefilter(DWT_FF_DATA_EN);
    //Step2:设定接收延时，timeout参数为0表示一直处于接收状态
    dwt_setrxtimeout(0);
    //Step3:立马启动接收，这个函数里的参数可以设置延时接收，可以优化，让接收机过段时间启动，减少能量损耗
    dwt_rxenable(0);
    //为每个标签地址分别初始化独立滤波器，避免多标签共享历史状态
    KalMan_Init();
    while (1)
    {
    }
    return true;
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t* file, uint32_t line)
{
    /* User can add his own implementation to report the file name and line number,
       ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */

    /* Infinite loop */
    while (1)
    {
    }
}
#endif
/******************* (C) COPYRIGHT 2011 51uwb.cn *****END OF FILE****/

