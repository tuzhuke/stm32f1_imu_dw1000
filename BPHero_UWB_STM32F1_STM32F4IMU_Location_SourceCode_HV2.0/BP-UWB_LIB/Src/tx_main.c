/* Includes ------------------------------------------------------------------*/
#include <stdio.h>
#include "port.h"
#include "deca_device_api.h"
#include "deca_regs.h"
#include "port.h"
#include "frame_header.h"
#include "common_header.h"
#include "bphero_uwb.h"
#include "dwm1000_timestamp.h"
#include "kalman.h"
#include "tim.h"
#include "main.h"
#include "bphero_uwb.h"
#include <math.h>
#ifdef LCD_ENABLE
#include "lcd_oled.h"
#endif
static unsigned char distance_seqnum = 0;
static srd_msg_dsss *msg_f_recv ;
/******************************************************************************************************************/
//定义TAG 两种状态
#define TAG_INIT            0
#define TAG_POLL_SENT   		1
//设定TAG默认状态为INIT
char Tag_State = TAG_INIT;
/*******************************************************************************************************************/
//TWR过程中用到的6个时间戳，RX TX NODE一共用到6个，这里用static定义，防止和rx_main.c冲突
//！！！TWR 定位原理说明，请参见51uwb.cn视频讲解！！！
//视频1 ： https://www.bilibili.com/video/BV1jt4y1y7v8/
//视频2 ： https://www.bilibili.com/video/BV1GT4y1J7Ky/

//static uint64 poll_rx_ts;
//static uint64 resp_tx_ts;
//static uint64 final_rx_ts;

static uint64 poll_tx_ts;
static uint64 resp_rx_ts;
static uint64 final_tx_ts;
static void Send_Dis_To_Anthor(void);//函数声明，将三个距离信息发送给地址为0x0001的基站
//anthor range
#define SEPC_ADDRESS    0x0000   //特殊地址，当循环到这个地址时，将三个距离信息发送给0x0001基站
#define DEST_BEGIN_ADDR 0x0001   //测距基站起始地址
#define DEST_END_ADDR   DEST_BEGIN_ADDR + MAX_ANTHOR - 1 //anthro address 0x001 0x002 0x003 for 2D ,0x0001 0x0002 0x0003 0x0004 for 3D
uint16  Dest_Address =  DEST_BEGIN_ADDR; //目标基站地址，默认从开始(0x0001基站)执行

int Final_Distance[MAX_ANTHOR] = {0};//save all the distance from anthor and tag

char dist_str[20] = {0};//用来存放LCD液晶显示的字符串
unsigned long Tag_receive_poll = 0; //全局变量标记是否接收到错误帧干扰

/*******************************************************************************
* 函数名  : Tx_Simple_Rx_Callback
* 描述    : TX 节点DW1000 中断回调函数
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 当节点DW1000收到信息后会触发中断调用到这个函数
*******************************************************************************/
void Tx_Simple_Rx_Callback(void)
{
    uint32 status_reg = 0;
    uint32 final_tx_time;

    //每次进入接收中断函数，先清理缓存区域，准备接收数据
    for (uint32 i = 0 ; i < FRAME_LEN_MAX; i++ )
    {
        rx_buffer[i] = '\0';
    }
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
            msg_f_recv = (srd_msg_dsss*)rx_buffer;
            //提取发送该数据的短地址，并赋值到将要发送信息的目标地址
            //哪里来的信息，后面回复给谁
            msg_f_send.destAddr[0] = msg_f_recv->sourceAddr[0];
            msg_f_send.destAddr[1] = msg_f_recv->sourceAddr[1];
            //提取sequence Num
            msg_f_send.seqNum = msg_f_recv->seqNum;
            //因为我们TWR交互只用到第一个数据，所以这里只判断第一个数据就可以
            switch(msg_f_recv->messageData[0])
            {
            //基站发送的应答信息(基站收到标签发送的Poll信息后，会给标签回复Ack应答信息)
            case 'A'://Poll ack message
            {
                resp_rx_ts = get_rx_timestamp_u64();
                //使用delayed tx方式发送当前时间戳
                final_tx_time =   dwt_readsystimestamphi32()  + 0x17cdc00/60;//10ms/6
                //final_tx_time =   dwt_readsystimestamphi32()  + 0x17cdc00/90; fail!!
                dwt_setdelayedtrxtime(final_tx_time);
                final_tx_ts = (((uint64)(final_tx_time & 0xFFFFFFFE)) << 8);
                msg_f_send.messageData[0]='F';//Final message
                final_msg_set_ts(&msg_f_send.messageData[FINAL_MSG_POLL_TX_TS_IDX], poll_tx_ts); //POLL 信息时间戳
                final_msg_set_ts(&msg_f_send.messageData[FINAL_MSG_RESP_RX_TS_IDX], resp_rx_ts); //ACK  信息时间戳
                final_msg_set_ts(&msg_f_send.messageData[FINAL_MSG_FINAL_TX_TS_IDX], final_tx_ts);//定时信息时间戳
                //将所有时间戳进行打包写入到DW1000中
                dwt_writetxdata(25, (uint8 *)&msg_f_send, 0) ; // write the frame data
                dwt_writetxfctrl(25, 0);
                //启动发送-->不会立即完成，到定时器设定的时间才发送
                dwt_starttx(DWT_START_TX_DELAYED);

                //ACK 信息其它部分，包含了上次测距的距离信息
                //这样做的好处可以减少一条单独发送距离信息
                //第一次系统启动的时候，基站第一次回复ACK的时候还没有测距，此时的距离信息无效，后期回复的ACK信息包含了上次测距的距离信息
                {
                    const uint16 anchor_index = (uint16)(((msg_f_send.destAddr[1] << 8) | msg_f_send.destAddr[0]) - 1U);
                    if(anchor_index < MAX_ANTHOR)
                    {
                        Final_Distance[anchor_index] = (msg_f_recv->messageData[1] * 100 + msg_f_recv->messageData[2]);//cm
                    }
                }
                //等待定时信息发送完成
                while (!(dwt_read32bitreg(SYS_STATUS_ID) & SYS_STATUS_TXFRS))
                { };
                dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_TXFRS);//清除发送完成标志
            }
            break;

            default:
                break;
            }
        }
    }
    else
    {
        if(!(status_reg & SYS_STATUS_RXRFTO))//timeout以外都认为是数据帧干扰
            Tag_receive_poll = 1;//数据帧干扰
        //清理接收标识
        dwt_write32bitreg(SYS_STATUS_ID, (SYS_STATUS_RXFCG | SYS_STATUS_ALL_RX_ERR));
    }
}
/*******************************************************************************
* 函数名  : BPhero_Distance_Measure_Specail_ANTHOR
* 描述    : 标签启动TWR测距请求，基站地址为Dest_Address
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 发送Poll信息(P信息)给特定地址基站启动测距
*******************************************************************************/
void BPhero_Distance_Measure_Specail_ANTHOR(void)
{
    msg_f_send.destAddr[0] =(Dest_Address) &0xFF;
    msg_f_send.destAddr[1] =  ((Dest_Address)>>8) &0xFF;

    msg_f_send.seqNum = distance_seqnum;
    msg_f_send.messageData[0]='P';//Poll message
    //将要发送的数据写入到UWB寄存器内
    dwt_writetxdata(12,(uint8 *)&msg_f_send, 0) ;  // write the frame data
    dwt_writetxfctrl(12, 0);
    dwt_starttx(DWT_START_TX_IMMEDIATE);	//启动发送
    while (!(dwt_read32bitreg(SYS_STATUS_ID) & SYS_STATUS_TXFRS))	//等待发送完成
    { };
    dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_TXFRS);//清除发送完成标志
    poll_tx_ts = get_tx_timestamp_u64();//读取发送时间戳

    //清空接收缓存，待收到数据时使用
    for (int i = 0 ; i < FRAME_LEN_MAX; i++ )
    {
        rx_buffer[i] = '\0';
    }
    dwt_enableframefilter(DWT_FF_DATA_EN);
    //Step2:设定接收延时，如果发送完，接收节点没有回复，自动退出接收模块
    //如果不设置这个参数，uwb一致处于接收模式，接收模式是uwb工作状态中最费电的模式，尽量避免长时间无用等待
    dwt_setrxtimeout(RESP_RX_TIMEOUT_UUS*10);//设定接收延时函数
    dwt_rxenable(0);//启动接收机
    //sequence控制
    if(++distance_seqnum == 255)
        distance_seqnum = 0;
}


/*******************************************************************************
* 函数名  : TAG_SendOut_Messge
* 描述    : 标签周期性启动数据收发
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 1标签和基站测距
						2标签将距离信息发送给基站0x0001
*******************************************************************************/
void TAG_SendOut_Messge(void)
{
    if(Dest_Address == SEPC_ADDRESS)//SPEC_ADDRESS = 0，当归零后说明完成一个循环的测距，将一个循环里的距离发送给基站0x0001
    {
        Send_Dis_To_Anthor();
    }
    else
    {
				HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin); //Toggle LED

        BPhero_Distance_Measure_Specail_ANTHOR();//和特定地址基站进行测距(特定地址即Dest_Address)
    }
    Dest_Address++;
    if(Dest_Address == DEST_END_ADDR+1)//地址自增后归零
    {
        Dest_Address = SEPC_ADDRESS;
    }
}

/************************************************************************/
/************************************************************************/
/************************使用定时器周期性启动测距************************/
/********************************BEGIN***********************************/
/************************************************************************/
//目前时间控制频率不准确，需要实际调试测试，然后调整定时器的分频器
#define  MAX_FREQ_HZ 2     //刷新频率设定定位2HZ，需要与3个节点测试2次，共计需要6次,间隔大约166ms
#define  MAX_TX_Node 1    //标签个数设定，系统中最大标签个数
#define  TIM_ReLoad       (int)(100000/(MAX_FREQ_HZ*MAX_ANTHOR))//定时器reload 间隔，1发送节点2hz reload about 166ms
#define  TIM_Delay_Step   (int)((TIM_ReLoad)/MAX_TX_Node)     //多个tx节点，每个节点之间的delay
/*******************************************************************************
* 函数名  : HAL_TIM_PeriodElapsedCallback
* 描述    : 定时器3中断回调函数
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 定时器3初始化，通过reload 配置定时器周期
*******************************************************************************/
#ifdef TX_NODE
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if(htim->Instance == UWB_TIMTER)
    {
        HAL_TIM_Base_Stop(&UWB_htim);
        if( Tag_receive_poll ==  0)//没有发现数据冲突，正常发送数据
        {
            dwt_forcetrxoff();
            TAG_SendOut_Messge();
            if(Dest_Address == DEST_BEGIN_ADDR)
            {
                HAL_GPIO_TogglePin(LED_GPIO_Port,LED_Pin);
            }
            UWB_TIMTER->ARR = TIM_ReLoad;
        }
        else//发现数据冲突，随机进行微调delay,调整下次启动发送时间从而错开冲突
        {
            HAL_TIM_Base_Stop(&UWB_htim);
            UWB_TIMTER->ARR = TIM_Delay_Step*((SHORT_ADDR%10)+1);//random delay
            Tag_receive_poll = 0;
        }
        HAL_TIM_Base_Start(&UWB_htim);
    }
}
#endif
/************************使用定时器周期性启动测距************************/
/*********************************END***********************************/


/************************************************************************/
/************************************************************************/
/************************使用定LCD 显示调试距离信息***********************/
/*********************调试完毕关闭LCD显示提高刷新频率*********************/
/********************************BEGIN***********************************/
/************************************************************************/
/*******************************************************************************
* 函数名  : LCD_Display_Distance
* 描述    : 标签液晶显示距离信息
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 如果为了加速测距或者定位，请将液晶显示部分注释掉
*******************************************************************************/
static void LCD_Display_Distance(void)
{
#ifdef LCD_ENABLE
    char dist_str[16] = {0};
    if(Final_Distance[0]>0)//标签和基站0x0001 的距离
    {
        sprintf(dist_str, "an1:%3.2fm      ", (float)Final_Distance[0]/100);
        OLED_ShowString(0, 2,dist_str);
    }
    if(Final_Distance[1]>0)//标签和基站0x0002 的距离
    {
        sprintf(dist_str, "an2:%3.2fm      ", (float)Final_Distance[1]/100);
        OLED_ShowString(0, 4,dist_str);
    }
    if(Final_Distance[2]>0)//标签和基站0x0003 的距离
    {
        sprintf(dist_str, "an3:%3.2fm      ", (float)Final_Distance[2]/100);
        OLED_ShowString(0, 6,dist_str);
    }
#endif
}
/**********************************END***********************************/
/************************************************************************/

//**************************************************************//
//distance1 anthor0 <--> TAG  cm
//distance2 anthor1 <--> TAG  cm
//distance3 anthor2 <--> TAG  cm
//将三个距离信息发送给基站1--> 0x0001
//如果用其它无限模块通信，可以将这三个距离信息通过其它无线模块传输给电脑
//**************************************************************//
/*******************************************************************************
* 函数名  : Send_Dis_To_Anthor1
* 描述    : 标签将三个收到的三个距离信息打包发送到基站0(基站0的SHORT地址0x0001)
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 1将距离信息发送到0x0001地址的基站
						2通过液晶显示-->只能显示三个距离，液晶每行一个距离
*******************************************************************************/
char	isMpu9250_moved = 0;

static void Send_Dis_To_Anthor(void)
{
    static int framenum = 0 ;
	
	 LCD_Display_Distance();
	
		msg_f_send.destAddr[0] =(0x0001) &0xFF;
    msg_f_send.destAddr[1] =  ((0x0001)>>8) &0xFF;

    msg_f_send.seqNum = distance_seqnum;
	#if 0//compute angle for smartcar
	  msg_f_send.messageData[0]='C';
    float dis3_constans = DISTANCE3;
    float cos = 0;
    float angle = 0 ;
    float dis1 = (float)Final_Distance[0]/100; //m
    float dis2 = (float)Final_Distance[1]/100;  //m
    if(dis1 + dis3_constans < dis2 || dis2+dis3_constans < dis1)
    {
			#ifdef LCD_ENABLE
			OLED_ShowString(0, 6,"TEST1");
			
			#endif
			return;
    }
    cos = (dis1*dis1 + dis3_constans* dis3_constans - dis2*dis2)/(2*dis1*dis3_constans);
    angle  = acos(cos)*180/3.1415926;
		//printf("cos = %f, arccos = %f\r\n",cos,angle);
		 sprintf(dist_str, "angle: %3.2f", angle);
		if(angle == 0)
			return;
		#ifdef LCD_ENABLE
		 OLED_ShowString(0, 6,"              ");
		 OLED_ShowString(0, 6,dist_str);
		#endif
    if(dis1 > 1)
    {
        if(angle > 110)
        {
						//printf("turn right\r\n");
            //angle_msg[10] = 'R';
					  msg_f_send.messageData[1]='R';
        }
        else if(angle < 75)
        {
						//printf("turn left\r\n");
            //angle_msg[10] = 'L';
						msg_f_send.messageData[1]='L';
        }
        else
        {
						//printf("forward\r\n");
						//angle_msg[10] = 'F';
						msg_f_send.messageData[1]='F';
        }
    }
    else
    {
			//printf("stay here\r\n");
			//angle_msg[10] = 'S';
			msg_f_send.messageData[1]='S';
    }
		last_drect = msg_f_send.messageData[1];

		msg_f_send.messageData[2]='\r';
		msg_f_send.messageData[3]='\n';

    dwt_writetxdata(11 + 4,(uint8 *)&msg_f_send, 0) ;  // write the frame data
    dwt_writetxfctrl(11 + 4, 0);
#else
    //only send this message to anthor0:short address equal 0x0001

    msg_f_send.messageData[0]='M';
    {
        uint8 len = 0;
        uint8 LOCATION_INFO_START_IDX = 1;
        //数据格式参考下面链接说明或者用户手册
        //http://51uwb.cn/forum.php?mod=viewthread&tid=73
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 'm';
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 'r';
		msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 'i';

        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 0x02;
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = SHORT_ADDR;//TAG ID
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(framenum&0xFF);
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((framenum>>8)&0xFF);

        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((Final_Distance[0]>0?Final_Distance[0]:0xFFFF)&0xFF);
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(((Final_Distance[0]>0?Final_Distance[0]:0xFFFF) >>8)&0xFF);

        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((Final_Distance[1]>0?Final_Distance[1]:0xFFFF)&0xFF);
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(((Final_Distance[1]>0?Final_Distance[1]:0xFFFF) >>8)&0xFF);

        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((Final_Distance[2]>0?Final_Distance[2]:0xFFFF)&0xFF);
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(((Final_Distance[2]>0?Final_Distance[2]:0xFFFF) >>8)&0xFF);

        if(MAX_ANTHOR > 3)
        {
            msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((Final_Distance[MAX_ANTHOR-1]>0?Final_Distance[MAX_ANTHOR-1]:0xFFFF)&0xFF);
            msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(((Final_Distance[MAX_ANTHOR-1]>0?Final_Distance[MAX_ANTHOR-1]:0xFFFF) >>8)&0xFF);
        }
        else
        {
            msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)((Final_Distance[0]>0?Final_Distance[0]:0xFFFF)&0xFF);
            msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = (uint8)(((Final_Distance[0]>0?Final_Distance[0]:0xFFFF) >>8)&0xFF);
        }
		if(isMpu9250_moved == 0)
			msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 's';
		else
			msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = 'm';
		isMpu9250_moved = 0;

        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = '\n';
        msg_f_send.messageData[LOCATION_INFO_START_IDX + (len++)] = '\r';
    }

    dwt_writetxdata(11 + 19,(uint8 *)&msg_f_send, 0) ;  // write the frame data
    dwt_writetxfctrl(11 + 19, 0);
#endif
		
    dwt_starttx(DWT_START_TX_IMMEDIATE);
    while (!(dwt_read32bitreg(SYS_STATUS_ID) & SYS_STATUS_TXFRS))
    { };
    dwt_write32bitreg(SYS_STATUS_ID, SYS_STATUS_TXFRS);//清除发送完成标志

    framenum++;
    //通过液晶显示距离，每行一个距离
   
}
/*******************************************************************************
* 函数名  : tx_main
* 描述    : 标签主函数
* 输入    : 无
* 输出    : 无
* 返回值  : 无
* 说明    : 1主要通过液晶显示信息
						3使用定时器周期性发送信息
*******************************************************************************/
int tx_main(void)
{
#ifdef LCD_ENABLE
    OLED_ShowString(0,0,"   51UWB Node");
    OLED_ShowString(0,2, "    Tx Node");
    OLED_ShowString(0,6,"  www.51uwb.cn");
#endif
    //定时器周期性和基站测距,改变定时器周期可以改变测距/定位刷新频率
    UWB_TIM_Init();
    HAL_TIM_Base_Start_IT(&UWB_htim);
    while(1)
    {
    }
		return 0;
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

/******************* (C) COPYRIGHT 2021 www.51uwb.cn *****END OF FILE****/

