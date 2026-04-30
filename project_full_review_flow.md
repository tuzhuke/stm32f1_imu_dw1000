# STM32 + DW1000 + MPU9250 DS-TWR 定位工程 Review 与流程说明

## 1. 工程范围

本文档基于当前工作区源码梳理，覆盖固件与上位机两部分：

- 固件工程：`BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0`
  - `STM32F1_UWB`：STM32F103 + DW1000/UWB。
  - `STM32F4_UWB_PA`：STM32F401 + DW1000/UWB + MPU9250。
  - `BP-UWB_LIB`：DW1000 驱动封装、DS-TWR 应用层、Kalman 滤波。
- 上位机工程：`BpHero-UWB_IMU_OpenSourceCode_V1.0`
  - Qt 串口/TCP 接收、UWB 距离解析、IMU 运动标志使用、三边/四边定位显示。

当前方案的核心链路是：

1. 标签按定时器周期依次向基站 `0x0001..0x000N` 发起 DS-TWR。
2. 基站收到 `P` 后返回 `A`，`A` 中携带该标签上一轮测距结果。
3. 标签收到 `A` 后延迟发送 `F`，基站用 `P/A/F` 时间戳计算距离并滤波。
4. 标签完成一轮基站轮询后，将缓存的多基站距离与 MPU9250 运动标志打成 `M` 包发给汇聚基站 `0x0001`。
5. 汇聚基站通过 UART 透传 `mri...` 数据给上位机。
6. 上位机解析距离、根据 IMU 标志做简单融合，并调用定位算法得到标签位置。

## 2. 关键源码索引

| 模块 | 文件 | 作用 |
|---|---|---|
| F1 入口 | `STM32F1_UWB/Core/Src/main.c` | HAL、时钟、GPIO/SPI/TIM/UART 初始化，进入 `rx_main()` 或 `tx_main()` |
| F4 入口 | `STM32F4_UWB_PA/Core/Src/main.c` | 在 F1 基础上增加 MPU9250 初始化与运动检测 |
| UWB 公共配置 | `BP-UWB_LIB/Src/bphero_uwb.h/.c` | 编译角色、短地址、基站数量、DW1000 初始化、PANID、天线延时、中断源 |
| 标签应用 | `BP-UWB_LIB/Src/tx_main.c` | 标签定时轮询基站、发送 `P/F/M`、缓存距离、打包 IMU 标志 |
| 基站应用 | `BP-UWB_LIB/Src/rx_main.c` | 基站常驻接收、应答 `A`、计算 DS-TWR 距离、UART 透传 |
| 帧定义 | `BP-UWB_LIB/Src/frame_header.h` | IEEE 802.15.4 短地址帧结构 `srd_msg_dsss` |
| 滤波 | `BP-UWB_LIB/kalman/kalman.c` | 按标签 ID 维护 256 路 Kalman 状态 |
| F4 GPIO/中断 | `STM32F4_UWB_PA/Core/Src/gpio.c` | UWB IRQ、MPU9250 IRQ 分发 |
| MPU9250 | `STM32F4_UWB_PA/Core/Src/mpu9250/imu.c`、`MPU9250.c` | 软件 I2C 初始化、WOM 运动检测配置 |
| 上位机解析 | `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp` | 串口数据缓存、`mri` 帧解析、距离处理、定位融合 |
| 上位机显示 | `BpHero-UWB_IMU_OpenSourceCode_V1.0/views/GraphicsWidget.cpp` | 标签、基站、距离和定位结果展示 |

## 3. 编译角色与运行角色

`bphero_uwb.h` 通过宏决定固件角色：

```c
//#define RX_NODE
#define TX_NODE
#define MAX_ANTHOR 3

#ifdef RX_NODE
#define SHORT_ADDR 0x0003
#endif

#ifdef TX_NODE
#define SHORT_ADDR 0x0005
#define IMU_ENABLE
#endif
```

含义：

- `RX_NODE`：基站，常驻接收，计算距离，汇聚基站还负责 UART 上报。
- `TX_NODE`：标签，周期性发起测距，并汇总发送距离与运动标志。
- `MAX_ANTHOR=3`：当前配置为 3 基站 2D 定位。
- 当前头文件默认打开的是 `TX_NODE`，因此构建基站固件前必须手动切换宏和短地址。

这类全局宏配置简单直接，但容易误编译。建议后续为 F1/F4、Anchor/Tag 分别建立独立 target 或独立配置头文件。

## 4. 固件启动流程

### 4.1 STM32F1 启动

`STM32F1_UWB/Core/Src/main.c`：

1. `HAL_Init()`。
2. `SystemClock_Config()`，配置 HSE/PLL。
3. 初始化 GPIO、SPI1、TIM1、USART1。
4. `dwt_dumpregisters()` 打印 DW1000 寄存器。
5. `BPhero_UWB_Message_Init()` 初始化发送帧模板。
6. `BPhero_UWB_Init()` 复位并配置 DW1000。
7. 根据 `RX_NODE/TX_NODE` 进入 `rx_main()` 或 `tx_main()`。

### 4.2 STM32F4 启动

`STM32F4_UWB_PA/Core/Src/main.c` 与 F1 基本一致，额外执行：

1. `mpu9250_init()`：初始化软件 I2C，并调用 `MPU9250_Init()`。
2. `mpu9250_enable_detection()`：配置 MPU9250 Wake-on-Motion。

运动检测与 MPU9250 原始数据读取在代码注释中被视为互斥，当前生产流程只启用运动检测，不持续读取加速度/陀螺仪/磁力计数据。

### 4.3 DW1000 初始化

`BPhero_UWB_Init()` 主要步骤：

1. GPIO 复位 DW1000。
2. 初始化低速 SPI，调用 `dwt_initialise(DWT_LOADUCODE)`。
3. 切换高速 SPI。
4. 设置 DW1000 工作参数：
   - Channel 2。
   - PRF 64M。
   - Preamble 1024。
   - Data rate 110K。
5. 设置 PANID、短地址、RX/TX 天线延时。
6. 打开 RX 成功、RX 错误、RX timeout 等中断。
7. 使能 PA。

## 5. UWB 协议与数据格式

### 5.1 空中帧类型

| `messageData[0]` | 方向 | 含义 |
|---|---|---|
| `P` | Tag -> Anchor | Poll，请求测距 |
| `A` | Anchor -> Tag | Ack，应答 Poll，并携带上一轮距离 |
| `F` | Tag -> Anchor | Final，携带 3 个标签侧时间戳 |
| `M` | Tag -> Anchor `0x0001` | 多基站距离 + 标签 ID + 帧号 + IMU 标志 |
| `C` | Tag -> Anchor `0x0001` | 小车控制信息，当前主流程未启用 |

### 5.2 DS-TWR 时间戳

标签侧：

- `poll_tx_ts`：发送 `P` 的时间戳。
- `resp_rx_ts`：收到 `A` 的时间戳。
- `final_tx_ts`：延迟发送 `F` 的计划时间戳。

基站侧：

- `poll_rx_ts`：收到 `P` 的时间戳。
- `resp_tx_ts`：发送 `A` 的时间戳。
- `final_rx_ts`：收到 `F` 的时间戳。

基站收到 `F` 后计算：

```text
Ra = resp_rx_ts - poll_tx_ts
Rb = final_rx_ts - resp_tx_ts
Da = final_tx_ts - resp_rx_ts
Db = resp_tx_ts - poll_rx_ts

tof_dtu = (Ra * Rb - Da * Db) / (Ra + Rb + Da + Db)
distance = tof_dtu * DWT_TIME_UNITS * SPEED_OF_LIGHT
distance = distance - dwt_getrangebias(...)
distance = KalManById(tag_id, distance)
```

### 5.3 汇总上报 `M` 包

标签在一轮测距后发送 `M` 包到 `0x0001`。基站透传 `messageData[1]` 起始的 18 字节到上位机。

当前 UART 载荷格式：

| 字节序列 | 含义 |
|---|---|
| `m r i` | 上位机帧头，表示 UWB + IMU |
| `0x02` | frame_type，标签距离报告 |
| `TAG_ID` | 标签短地址低字节 |
| `frame_l, frame_h` | 标签汇总帧号 |
| `d0_l, d0_h` | 到 Anchor 0/`0x0001` 的距离，单位 cm |
| `d1_l, d1_h` | 到 Anchor 1/`0x0002` 的距离，单位 cm |
| `d2_l, d2_h` | 到 Anchor 2/`0x0003` 的距离，单位 cm |
| `d3_l, d3_h` | 第四距离；3 基站配置下当前填的是 `d0` |
| `s` 或 `m` | MPU9250 运动标志，`s` 表示未运动，`m` 表示检测到运动 |
| `\n \r` | 结束符，当前上位机解析时基本忽略 |

## 6. 标签端执行流程

标签主函数 `tx_main()` 只做一次初始化：

1. 可选 OLED 显示。
2. 调用 `UWB_TIM_Init()`。
3. `HAL_TIM_Base_Start_IT(&UWB_htim)` 启动 TIM1 中断。
4. 进入空 `while(1)`。

后续主要由两个中断驱动：

- TIM1 周期中断：决定本次发送测距 `P`，还是发送汇总 `M`。
- DW1000 外部中断：收到基站 `A` 后发送 `F`，并从 `A` 中取上一轮距离。

### 6.1 TIM1 周期中断

`HAL_TIM_PeriodElapsedCallback()`：

1. 停止 TIM1。
2. 如果 `Tag_receive_poll == 0`：
   - `dwt_forcetrxoff()` 关闭当前收发。
   - 调用 `TAG_SendOut_Messge()`。
   - 恢复 ARR 为 `TIM_ReLoad`。
3. 如果 `Tag_receive_poll != 0`：
   - 认为发生冲突。
   - 用 `TIM_Delay_Step * ((SHORT_ADDR % 10) + 1)` 修改下一次启动延迟。
   - 清 `Tag_receive_poll`。
4. 重新启动 TIM1。

### 6.2 基站轮询与汇总

`TAG_SendOut_Messge()`：

1. 如果 `Dest_Address == 0x0000`：
   - 调用 `Send_Dis_To_Anthor()`。
   - 向 `0x0001` 汇总发送 `M` 包。
2. 否则：
   - 调用 `BPhero_Distance_Measure_Specail_ANTHOR()`。
   - 向当前基站发送 `P`。
3. `Dest_Address++`。
4. 到达 `DEST_END_ADDR + 1` 后归零，下一次发送汇总包。

在 `MAX_ANTHOR=3` 时，一个循环为：

```text
0x0001(P) -> 0x0002(P) -> 0x0003(P) -> 0x0000(M report) -> repeat
```

### 6.3 收到 `A` 后发送 `F`

`Tx_Simple_Rx_Callback()`：

1. 清空 RX buffer。
2. 读取 DW1000 `SYS_STATUS_ID`。
3. 如果收到完整帧：
   - 读取 RX data。
   - 将回复目标地址设置为收到帧的 source address。
   - 如果 `messageData[0] == 'A'`：
     - 记录 `resp_rx_ts`。
     - 设置延迟发送时间 `final_tx_time`。
     - 将 `poll_tx_ts/resp_rx_ts/final_tx_ts` 写入 `F` 包。
     - `dwt_starttx(DWT_START_TX_DELAYED)` 发送 `F`。
     - 从 `A` 包的 `messageData[1..2]` 取上一轮距离，写入 `Final_Distance[anchor_index]`。
4. 如果不是完整帧且不是 timeout，则置 `Tag_receive_poll = 1`，下次 TIM1 进入退避。

## 7. 基站端执行流程

基站主函数 `rx_main()`：

1. 可选 OLED 显示。
2. `dwt_enableframefilter(DWT_FF_DATA_EN)`。
3. `dwt_setrxtimeout(0)`，常驻接收。
4. `dwt_rxenable(0)`。
5. `KalMan_Init()` 初始化 256 路滤波器。
6. 进入空 `while(1)`。

后续由 DW1000 外部中断驱动 `Simple_Rx_Callback()`：

### 7.1 收到 `P`

1. 设置 `msg_f_send.messageData[0] = 'A'`。
2. 取该标签上一轮滤波距离：
   - `distance[msg_f_send.destAddr[0]] * 100`，单位 cm。
3. 将距离拆成两字节：
   - `messageData[1] = temp / 100`
   - `messageData[2] = temp % 100`
4. 立即发送 `A`。
5. 记录 `poll_rx_ts`。

注意：`A` 中携带的是上一轮距离，不是当前 `P/A/F` 交互刚算出的距离，因此标签缓存存在一个测距周期延迟。

### 7.2 收到 `F`

1. 记录 `resp_tx_ts`、`final_rx_ts`。
2. 从 `F` 中取标签侧三个时间戳。
3. 用 DS-TWR 公式计算 TOF 与距离。
4. 做 DW1000 range bias 修正。
5. 调用 `KalManById(tag_id, distance)`，按标签短地址低字节独立滤波。
6. 将结果写入 `distance[tag_id]`，供下一次 `A` 返回。

### 7.3 收到 `M`

基站将 `messageData[1]` 起始的 18 字节通过 `UWB_USART` 透传给上位机。

### 7.4 收到 `C`

基站将 `messageData[1]` 的 1 字节通过 `UWB_USART` 透传给小车主控。

## 8. MPU9250 运动检测流程

当前 MPU9250 只作为运动状态开关使用，不做惯导积分。

### 8.1 初始化

F4 `main.c` 中：

1. `mpu9250_init()`：
   - 初始化软件 I2C。
   - 调用 `MPU9250_Init()`，配置 MPU9250 常规量程。
2. `mpu9250_enable_detection()`：
   - 调用 `Enable_MPU9250_MovetionDetection()`。

### 8.2 WOM 配置

`Enable_MPU9250_MovetionDetection()` 主要写寄存器：

- `PWR_MGMT_1 = 0x01`。
- `PWR_MGMT_2 = 0x07`，关闭陀螺仪，仅保留加速度相关能力。
- `ACCEL_CONFIG_2 = 0x05`。
- `MOT_DETECT_CTRL = 0xC0`。
- `WOM_THR = 0x01`，运动阈值。
- `INT_ENABLE = 0x40`，打开 WOM 中断。
- `LP_ACCEL_ODR = 0x04`。
- `PWR_MGMT_1 = 0x20`，进入低功耗加速度运动检测。

### 8.3 中断与上报

理论流程：

1. MPU9250 检测到运动，拉高 `IMU_Pin`。
2. STM32F4 进入 `EXTI15_10_IRQHandler()`。
3. `HAL_GPIO_EXTI_Callback()` 将 `isMpu9250_moved = 1`。
4. 标签下一次发送 `M` 包：
   - `isMpu9250_moved == 0` 写入 `s`。
   - `isMpu9250_moved != 0` 写入 `m`。
   - 发送后清 `isMpu9250_moved = 0`。

当前代码需要注意：F4 的 GPIO 回调里使用 `__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_15)` 二次判断 pending bit。HAL 默认在调用 callback 前已经清 pending bit，因此这里很可能判断不到中断，详见 Review 风险 R1。

## 9. 上位机执行流程

### 9.1 初始化与连接

`RTLSClient`：

1. 由 `RTLSDisplayApplication` 创建。
2. 连接 `serialOpened()` 信号。
3. 串口打开后，`onConnected()` 获取 `QSerialPort`。
4. `readyRead()` 触发 `newData()`。
5. `newData()` 调用 `raw_data_process()`。

### 9.2 串口解析状态机

`raw_data_process()`：

1. 将串口数据写入 1024 字节环形缓存。
2. 状态机查找帧头：
   - `state 0`：等待 `m`。
   - `state 1`：等待 `r`。
   - `state 2`：
     - 如果收到 `i`，进入 UWB+IMU 模式，收 13 字节数据。
     - 否则按 only UWB 模式收 12 字节数据。
   - `state 3`：收满 13 字节后调用 `ProcessData()`。

### 9.3 标签距离处理

`ProcessData()` 中 `frame_type == 2`：

1. `TAG_ID = frame[1]`。
2. `lnum = frame[2] | frame[3] << 8`。
3. 读取 4 个距离，单位 cm。
4. 将 `latestRange[]` 更新为 mm。
5. `frame[12] == 's'`，设置 `imuMoved=false`。
6. `frame[12] == 'm'`，设置 `imuMoved=true`。
7. 分别调用 `processTagRangeReport(0..3, ...)`。
8. 调用 `trilaterateTag(TAG_ID, seq)`。

### 9.4 简单融合逻辑

`trilaterateTag()` 当前逻辑：

- 如果 `rp.imuMoved == false`：
  - 调用 `calculateTagLocation()`，用 UWB 距离计算新位置。
  - 成功后 emit `tagPos()`。
- 如果 `rp.imuMoved == true`：
  - 不计算新位置。
  - 直接复用 `last_x/last_y/last_z`。

这意味着“检测到运动”时上位机反而冻结位置，“未运动”时才用 UWB 更新位置。若设计目标是静止时保持位置、运动时用 UWB 刷新，这里语义是反的，详见 Review 风险 R2。

## 10. 总流程图

```mermaid
flowchart TB
    subgraph TAG["标签固件 STM32F4/F1 TX_NODE"]
        T0["main: HAL/Clock/GPIO/SPI/TIM/UART"]
        T1["BPhero_UWB_Message_Init"]
        T2["BPhero_UWB_Init: DW1000 config"]
        T3{"IMU_ENABLE?"}
        T4["mpu9250_init + WOM enable"]
        T5["tx_main: start TIM1 IT"]
        T6["TIM1 elapsed"]
        T7{"Tag_receive_poll == 0?"}
        T8["backoff: adjust ARR, clear collision"]
        T9{"Dest_Address == 0x0000?"}
        T10["Send M report to Anchor 0x0001"]
        T11["Send P to current Anchor"]
        T12["Enable RX timeout, wait A"]
        T13["DW1000 IRQ: received A"]
        T14["Build delayed F with timestamps"]
        T15["Cache previous distance from A"]
        T16["Advance Dest_Address"]
        T17["MPU9250 IRQ sets moved flag"]
    end

    subgraph ANCHOR["基站固件 RX_NODE"]
        A0["main: HAL/Clock/GPIO/SPI/TIM/UART"]
        A1["BPhero_UWB_Message_Init"]
        A2["BPhero_UWB_Init"]
        A3["rx_main: rxenable forever + KalMan_Init"]
        A4["DW1000 IRQ: Simple_Rx_Callback"]
        A5{"messageData[0]"}
        A6["P: send A + previous distance"]
        A7["F: calculate DS-TWR distance"]
        A8["range bias correction + KalManById"]
        A9["M: UART forward 18 bytes"]
        A10["C: UART forward 1 byte"]
        A11["Clear DW1000 flags, re-enable RX"]
    end

    subgraph PC["上位机 Qt"]
        P0["Serial readyRead"]
        P1["raw_data_process: find m/r/i"]
        P2["ProcessData frame_type 2"]
        P3["update latestRange + imuMoved"]
        P4["processTagRangeReport"]
        P5["trilaterateTag"]
        P6["emit tagRange/tagPos/tagStats"]
        P7["GraphicsWidget display"]
    end

    T0 --> T1 --> T2 --> T3
    T3 -- yes --> T4 --> T5
    T3 -- no --> T5
    T5 --> T6 --> T7
    T7 -- no --> T8 --> T6
    T7 -- yes --> T9
    T9 -- yes --> T10 --> T16 --> T6
    T9 -- no --> T11 --> T12
    T12 --> T13 --> T14 --> T15 --> T16 --> T6
    T17 --> T10

    A0 --> A1 --> A2 --> A3 --> A4 --> A5
    A5 -- P --> A6 --> A11 --> A4
    A5 -- F --> A7 --> A8 --> A11
    A5 -- M --> A9 --> A11
    A5 -- C --> A10 --> A11

    T11 -- "P" --> A5
    A6 -- "A + previous distance" --> T13
    T14 -- "F + timestamps" --> A5
    T10 -- "M: mri + ranges + s/m" --> A5
    A9 -- "UART" --> P0 --> P1 --> P2 --> P3 --> P4 --> P5 --> P6 --> P7
```

## 11. DS-TWR 时序图

```mermaid
sequenceDiagram
    participant Tag
    participant Anchor
    participant PC

    Tag->>Anchor: P Poll
    Anchor->>Anchor: record poll_rx_ts
    Anchor->>Tag: A Ack + previous distance
    Tag->>Tag: record resp_rx_ts, schedule final_tx_ts
    Tag->>Anchor: F Final + poll_tx_ts/resp_rx_ts/final_tx_ts
    Anchor->>Anchor: record final_rx_ts
    Anchor->>Anchor: calculate ToF, range bias, Kalman
    Anchor->>Anchor: update distance[tag_id]

    loop after all anchors polled
        Tag->>Anchor: M report to 0x0001
        Anchor->>PC: UART mri + ranges + IMU flag
        PC->>PC: parse, update range, locate/display
    end
```

## 12. 状态机

### 12.1 标签状态机

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> IDLE: tx_main starts TIM1
    IDLE --> BACKOFF: TIM1 and collision flag
    BACKOFF --> IDLE: ARR adjusted
    IDLE --> SEND_POLL: Dest_Address != 0
    SEND_POLL --> WAIT_ACK: P sent and RX enabled
    WAIT_ACK --> SEND_FINAL: valid A received
    WAIT_ACK --> IDLE: timeout/error
    SEND_FINAL --> IDLE: F sent, distance cached
    IDLE --> REPORT: Dest_Address == 0
    REPORT --> IDLE: M sent
```

### 12.2 基站状态机

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> RX_WAIT: rx_main enables receiver
    RX_WAIT --> ACK_POLL: receive P
    ACK_POLL --> RX_WAIT: A sent
    RX_WAIT --> CALC_RANGE: receive F
    CALC_RANGE --> RX_WAIT: distance updated
    RX_WAIT --> FORWARD_PC: receive M
    FORWARD_PC --> RX_WAIT: UART transmit done
    RX_WAIT --> FORWARD_CTRL: receive C
    FORWARD_CTRL --> RX_WAIT: UART transmit done
    RX_WAIT --> RECOVER: RX error/other frame
    RECOVER --> RX_WAIT: clear flags and rxenable
```

### 12.3 上位机解析状态机

```mermaid
stateDiagram-v2
    [*] --> WAIT_M
    WAIT_M --> WAIT_R: byte == 'm'
    WAIT_M --> WAIT_M: other byte
    WAIT_R --> WAIT_I_OR_DATA: byte == 'r'
    WAIT_R --> WAIT_M: other byte
    WAIT_I_OR_DATA --> RECV_IMU_FRAME: byte == 'i'
    WAIT_I_OR_DATA --> RECV_UWB_FRAME: byte != 'i'
    RECV_UWB_FRAME --> PROCESS: 12 data bytes
    RECV_IMU_FRAME --> PROCESS: 13 data bytes
    PROCESS --> WAIT_M: ProcessData()
```

## 13. Code Review 结论

### R1. F4 EXTI 回调二次读取 pending bit，可能导致 UWB 与 IMU 中断逻辑不执行

位置：`STM32F4_UWB_PA/Core/Src/gpio.c`

F4 的 `HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)` 内部使用：

```c
if(__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_0) != RESET) { ... }
if(__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_15) != RESET) { ... }
```

但 STM32 HAL 默认流程是在 `HAL_GPIO_EXTI_IRQHandler(GPIO_Pin)` 中先判断并清除 pending bit，再调用 callback。也就是说进入 callback 时 pending bit 通常已经清掉，再调用 `__HAL_GPIO_EXTI_GET_IT()` 大概率返回 RESET。

影响：

- F4 标签/基站的 DW1000 IRQ 可能不调用 `Tx_Simple_Rx_Callback()` 或 `Simple_Rx_Callback()`。
- MPU9250 运动中断可能不设置 `isMpu9250_moved`。

建议：

- 在 callback 中直接判断入参 `GPIO_Pin`：
  - `GPIO_Pin == UWB_Interrupt_Pin` 时处理 UWB。
  - `GPIO_Pin == IMU_Pin` 时处理 MPU9250。
- 中断函数中不要重复手工清 EXTI pending，交给 HAL handler。

严重级别：高。

### R2. 上位机 IMU 运动标志使用语义疑似反了

位置：`RTLSClient::trilaterateTag()`

当前逻辑：

- `imuMoved == false`：计算 UWB 新位置。
- `imuMoved == true`：复用上一帧位置。

如果 `m` 表示“检测到运动”，通常更合理的策略是：

- 静止时减少更新或保持位置。
- 运动时允许 UWB 重新定位，或结合 IMU 做预测。

当前实现会导致移动时位置冻结，静止时反而持续根据 UWB 抖动更新。

严重级别：高。

### R3. `MAX_ANTHOR=3` 时仍发送第四距离，上位机可能误判为 4 基站定位

位置：

- `tx_main.c`：`MAX_ANTHOR <= 3` 时第四距离填 `Final_Distance[0]`。
- `RTLSClient::ProcessData()`：无条件读取 `range[3]`。
- `RTLSClient::trilaterateTag()`：只要 `latestRange[3] != 0` 就设置 `count=4`。

影响：

- 3 基站配置下，第四距离是 A0 的重复值，不是真实 A3 距离。
- 上位机可能调用 4 Anchor 模式，使用默认/错误的 A3 坐标和重复距离，定位结果可能偏移或无解。

建议：

- 3 基站时第四距离填 `0` 或 `0xFFFF`，并在上位机显式过滤。
- 上位机不要用 `latestRange[3] != 0` 推断 4 基站，应由配置决定 `anchorCount`。

严重级别：高。

### R4. 多处阻塞操作运行在中断上下文

位置：

- `Tx_Simple_Rx_Callback()` 中等待 delayed TX 完成。
- `Simple_Rx_Callback()` 中等待 `A` 发送完成。
- `Simple_Rx_Callback()` 中 `HAL_UART_Transmit(..., 0xFFFF)`。
- F4 GPIO 回调中 `printf("moved!\r\n")`。

影响：

- 中断占用时间不可控。
- UART 阻塞可能拖住 UWB IRQ。
- delayed TX 失败或错过发送窗口时，`while` 可能卡死。

建议：

- IRQ 中只记录事件和必要时间戳，发送/透传放到主循环或任务队列。
- 检查 `dwt_starttx(DWT_START_TX_DELAYED)` 返回值，失败时清状态并重启 RX。
- UART 透传改 DMA 或环形缓冲。

严重级别：中高。

### R5. `isMpu9250_moved` 是中断与主流程共享变量，但未声明 `volatile`

位置：`tx_main.c` 与 `STM32F4_UWB_PA/Core/Src/gpio.c`

`isMpu9250_moved` 在 EXTI 中断中写，在发送 `M` 包时读并清零。未声明 `volatile`，也没有临界区保护。

影响：

- 编译优化下主流程可能读到缓存值。
- 读/清期间若刚好发生中断，运动事件可能丢失。

建议：

- 改为 `volatile uint8_t isMpu9250_moved`。
- 清零时使用短临界区，或采用计数器/事件位避免丢事件。

严重级别：中。

### R6. UWB 协议缺少长度、来源、序号和结束符校验

位置：

- 固件：`rx_main.c`、`tx_main.c`。
- 上位机：`RTLSClient::raw_data_process()`、`ProcessData()`。

现状：

- 固件只判断 `frame_len <= FRAME_LEN_MAX`，没有按 `P/A/F/M` 精确检查长度。
- 上位机只找 `m/r/i`，不校验 `\n\r`、校验和、长度字段。
- `M/C` 基本站透传。

影响：

- 噪声、错帧、串口丢字节后可能产生错误距离。
- 非预期节点也可能触发测距计算或上报。

建议：

- 给 UART 载荷增加长度和 CRC/checksum。
- 固件按帧类型检查最小长度和目标地址。
- 上位机校验结束符、frame_type、距离合法范围。

严重级别：中。

### R7. `0xFFFF` 无效距离未在上位机过滤

标签端距离无效时写 `0xFFFF`，上位机读取后乘以 10，变成约 655.35 m。当前上位机会继续参与 `processTagRangeReport()` 和定位。

建议：

- 上位机收到 `0xFFFF` 时标记该 anchor 本轮无效。
- 定位时只使用有效距离，少于 3 个有效距离直接跳过。

严重级别：中。

### R8. 编译配置集中在公共头文件，容易误烧录

`RX_NODE/TX_NODE`、`SHORT_ADDR`、`MAX_ANTHOR`、`IMU_ENABLE` 都在 `bphero_uwb.h`。同一份库被 F1/F4 共用，切换角色需要手动改源码。

建议：

- 使用 Keil target define 或单独的 `node_config.h`。
- 将 Tag、Anchor1、Anchor2、Anchor3、F4Tag 等配置拆为独立 target。
- 在启动串口打印当前 role、short address、anchor count。

严重级别：中。

### R9. DW1000 初始化失败后仍继续运行

`BPhero_UWB_Init()` 中 `dwt_initialise()` 返回错误时只打印失败信息，后续仍继续配置并进入主流程。

建议：

- 初始化失败后进入明确错误状态。
- LED 快闪或 UART 输出错误码。
- 禁止启动 `rx_main/tx_main`。

严重级别：中。

### R10. 启动阶段无条件 dump DW1000 寄存器，影响启动实时性

F1/F4 `main.c` 当前调用 `dwt_dumpregisters()`。该函数遍历大量寄存器并通过 `printf` 输出，适合调试，不适合发布固件。

建议：

- 使用 `#ifdef UWB_DEBUG_DUMP_REGS` 包起来。
- 默认关闭。

严重级别：低到中。

### R11. 源码注释存在编码损坏迹象

当前 `git diff` 中大量中文注释显示为乱码转换结果，说明文件编码在 UTF-8/GBK 之间发生过不一致处理。

影响：

- 代码可读性下降。
- 后续 diff 噪声大，容易掩盖真实逻辑改动。

建议：

- 统一源码编码为 UTF-8。
- 单独提交编码修复，不与逻辑修改混在一起。

严重级别：低到中。

## 14. 改进建议优先级

### P0：先保证链路可靠

1. 修复 F4 `HAL_GPIO_EXTI_Callback()`，改用 `GPIO_Pin` 分发。
2. 修复 3 基站上位机误判 4 基站的问题。
3. 明确 IMU 标志语义，修正 `trilaterateTag()` 的静止/运动逻辑。
4. `dwt_starttx(DWT_START_TX_DELAYED)` 增加失败处理，避免死等。

### P1：提高实时性与抗干扰

1. 将 UWB IRQ 中的阻塞 UART 和 printf 移出中断。
2. 给 `M` 包增加长度与校验。
3. 上位机过滤 `0xFFFF` 和超范围距离。
4. 共享变量加 `volatile` 或事件队列。

### P2：提高可维护性

1. 拆分角色配置，减少手改宏。
2. 将 `P/A/F/M/C` 抽为枚举和协议文档。
3. 将标签端隐式流程整理为显式状态机。
4. 统一文件编码，减少乱码注释和大面积无效 diff。

## 15. 推荐的目标流程

```mermaid
flowchart LR
    A["GPIO/TIM IRQ"] --> B["只记录事件: rx_done/timer_tick/imu_moved"]
    B --> C["主循环事件调度"]
    C --> D["UWB state machine"]
    C --> E["UART TX queue/DMA"]
    C --> F["IMU event latch"]
    D --> G["P/A/F/M protocol"]
    G --> H["validated packet + sequence"]
    H --> I["PC parser"]
    I --> J["range validity filter"]
    J --> K["motion-aware positioning"]
```

这条目标路线可以在不推翻现有 DS-TWR 交互的前提下，把“中断里干重活”和“协议缺校验”这两个主要不稳定因素拆掉。

