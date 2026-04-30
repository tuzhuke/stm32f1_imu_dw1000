# 方案 Review 与完整流程说明

## 方案 Review

当前方案已经具备完整可运行主链路，且工程已验证可编译到 `0 Error(s), 0 Warning(s)`。从实现上看，标签端负责周期性发起测距并在一个轮询周期结束后汇总上报，基站端负责常驻接收、应答、测距计算、滤波以及上位机/控制口转发。整体结构清晰，主流程闭环完整。

### 优点

- TWR 主链路清晰，核心交互固定为 `P -> A -> F`，便于调试和定位问题。
- 标签端通过轮询 `Dest_Address` 顺序测多个基站，结构简单，易于扩展多基站场景。
- 基站端 `A` 帧直接回带上一轮测距结果，减少了一次额外下行消息。
- 基站端已按标签地址维护独立 Kalman 状态，避免多标签测距历史串扰。
- 标签端具备基础冲突退避逻辑，可在检测到干扰后延迟下一次发送。
- 标签汇总包 `M` 中已携带距离、标签 ID、帧号和 IMU 运动标志，满足上位机基本融合输入。

### 风险点

- 标签端虽然定义了 `TAG_INIT` 和 `TAG_POLL_SENT`，但目前没有真正形成显式状态机，控制逻辑主要分散在定时器回调和中断回调里，可维护性一般。
- 基站 `A` 帧返回的是“上一轮已知距离”，不是本轮刚计算出的距离，因此标签侧缓存距离天然存在 1 个测距周期延迟。
- 发送完成等待使用阻塞 `while`，而且发生在中断上下文内，实时性和系统扩展性存在风险。
- 标签最终只把 `M` 汇总包发往固定基站 `0x0001`，该节点成为单点汇聚。
- 基站对 `M` / `C` 主要是透传，缺少更强的协议长度检查、来源约束和异常保护。
- 当前碰撞恢复只区分“timeout”和“非 timeout 干扰”，策略较粗，复杂射频环境下可能恢复效率一般。

### 改进建议

- 将标签端改造成显式状态机，至少拆分为 `IDLE / SEND_POLL / WAIT_ACK / SEND_FINAL / REPORT / BACKOFF`。
- 将消息类型 `P/A/F/M/C` 抽成统一枚举或协议定义表，减少魔法字符。
- 中断回调只做最小化处理，把阻塞发送和计算尽量迁到主循环或任务上下文。
- 给 `M` / `C` 增加帧长度、标签源地址、帧号连续性等校验。
- 将汇聚基站地址从固定 `0x0001` 改成可配置项。
- 若后续上多标签并发，建议把碰撞恢复策略从固定退避升级为基于失败次数的动态退避。

## 流程图

```mermaid
flowchart LR
    subgraph TAG["Tag Module"]
        T0[Init UWB Timer Optional IMU]
        T1[Timer Tick]
        T2{Tag_receive_poll == 0?}
        T3{Dest_Address == 0x0000?}
        T4[Send M report to Anchor 0x0001]
        T5[Send P poll to current anchor]
        T6[Enable RX timeout and wait A]
        T7{Received valid A?}
        T8[Build delayed F final]
        T9[Update cached anchor distance from A payload]
        T10[Advance Dest_Address]
        T11[Collision backoff and clear Tag_receive_poll]
    end

    subgraph ANCHOR["Anchor Module"]
        A0[Init UWB RX mode and Kalman bank]
        A1[Continuous RX]
        A2{Frame received?}
        A3{messageData[0]}
        A4[On P send A immediately with last distance]
        A5[Record poll_rx_ts]
        A6[On F parse timestamps and compute TWR]
        A7[Apply bias correction and KalManById]
        A8[On M UART forward to PC]
        A9[On C UART forward to car controller]
        A10[Clear flags and re-enable RX]
        A11[RX error or timeout clear flags and re-enable RX]
    end

    T0 --> T1 --> T2
    T2 -- No --> T11 --> T1
    T2 -- Yes --> T3
    T3 -- Yes --> T4 --> T10 --> T1
    T3 -- No --> T5 --> T6 --> T7
    T7 -- Yes --> T8 --> T9 --> T10 --> T1
    T7 -- No or Timeout --> T10 --> T1

    A0 --> A1 --> A2
    A2 -- No or Error --> A11 --> A1
    A2 -- Yes --> A3
    A3 -- P --> A4 --> A5 --> A10 --> A1
    A3 -- F --> A6 --> A7 --> A10 --> A1
    A3 -- M --> A8 --> A10 --> A1
    A3 -- C --> A9 --> A10 --> A1

    T5 -- "P poll request" --> A3
    A4 -- "A ack plus previous distance" --> T7
    T8 -- "F timestamps poll_tx resp_rx final_tx" --> A3
    T4 -- "M aggregated distance report plus motion flag" --> A3
```

## 并行执行逻辑

- 标签和基站是两个长期并行执行的模块，不存在“先完成一方再启动另一方”的串行依赖。
- 基站初始化后进入持续接收态，长期等待任意标签发来的 `P`、`F`、`M`、`C`。
- 标签由定时器周期驱动，在每个发送窗口内决定是“向某个基站发起一次测距”还是“向汇聚基站发送一次汇总包”。
- 双方真正的同步点只有无线帧交互，其余逻辑都各自独立运行。
- 当标签检测到冲突时，不影响基站持续接收；标签只调整自己下一次发送时间。

## 角色交互时序

### 1. 测距请求

- 方向：`Tag -> Anchor`
- 交互内容：`P`
- 触发条件：标签定时器到期，且 `Dest_Address != 0x0000`，且当前没有冲突标志。

### 2. 基站应答

- 方向：`Anchor -> Tag`
- 交互内容：`A + 上一轮距离值`
- 触发条件：基站收到有效 `P` 帧。

### 3. 标签发送 Final

- 方向：`Tag -> Anchor`
- 交互内容：`F + poll_tx_ts + resp_rx_ts + final_tx_ts`
- 触发条件：标签收到有效 `A` 帧。

### 4. 基站完成测距计算

- 方向：基站本地处理
- 交互内容：根据 `F` 中时间戳完成 TWR 计算，并更新该标签对应距离缓存
- 触发条件：基站收到有效 `F` 帧。

### 5. 标签上送汇总结果

- 方向：`Tag -> Anchor(0x0001)`
- 交互内容：`M + 标签ID + 帧号 + 多基站距离 + 运动标志`
- 触发条件：标签完成一个轮询周期，`Dest_Address == 0x0000`。

### 6. 基站转发上位机或控制口

- 方向：`Anchor -> PC/UART` 或 `Anchor -> Car/UART`
- 交互内容：透传 `M` 数据或 `C` 控制数据
- 触发条件：基站收到 `M` 或 `C` 帧。

## 状态机

### 标签端状态机

#### 状态定义

- `TAG_BOOT`：初始化 UWB、定时器、可选 IMU。
- `TAG_IDLE`：等待下一次定时器触发。
- `TAG_SEND_POLL`：向当前目标基站发送 `P`。
- `TAG_WAIT_ACK`：打开接收窗口等待 `A`。
- `TAG_SEND_FINAL`：收到 `A` 后延时发送 `F`。
- `TAG_REPORT`：向 `0x0001` 发送 `M` 汇总包。
- `TAG_BACKOFF`：检测到冲突后进入退避。

#### 状态跳转

- `TAG_BOOT -> TAG_IDLE`
  - 条件：初始化完成。
- `TAG_IDLE -> TAG_BACKOFF`
  - 条件：定时器到期，且 `Tag_receive_poll != 0`。
- `TAG_IDLE -> TAG_REPORT`
  - 条件：定时器到期，且 `Dest_Address == 0x0000`。
- `TAG_IDLE -> TAG_SEND_POLL`
  - 条件：定时器到期，且 `Dest_Address != 0x0000`，且无冲突标志。
- `TAG_SEND_POLL -> TAG_WAIT_ACK`
  - 条件：`P` 帧发送完成，并启动接收窗口。
- `TAG_WAIT_ACK -> TAG_SEND_FINAL`
  - 条件：收到有效 `A`。
- `TAG_WAIT_ACK -> TAG_IDLE`
  - 条件：等待超时或收到无效应答。
- `TAG_SEND_FINAL -> TAG_IDLE`
  - 条件：`F` 发送完成，地址推进到下一站点。
- `TAG_REPORT -> TAG_IDLE`
  - 条件：`M` 汇总包发送完成。
- `TAG_BACKOFF -> TAG_IDLE`
  - 条件：退避时间装载完成并清除冲突标志。

#### 异常分支

- 接收阶段出现非 timeout 干扰：置位 `Tag_receive_poll`，下一个周期走退避。
- 本轮未收到 `A`：直接结束本次目标站点测距，进入下一轮地址推进。

### 基站端状态机

#### 状态定义

- `ANCHOR_BOOT`：初始化 UWB 接收参数和 Kalman 滤波器组。
- `ANCHOR_RX_WAIT`：常驻等待接收帧。
- `ANCHOR_ACK_POLL`：收到 `P` 后立即发送 `A`。
- `ANCHOR_CALC_RANGE`：收到 `F` 后完成距离计算和滤波。
- `ANCHOR_FORWARD_PC`：收到 `M` 后转发上位机。
- `ANCHOR_FORWARD_CTRL`：收到 `C` 后转发控制器。
- `ANCHOR_RECOVER`：清理状态位并重新打开接收。

#### 状态跳转

- `ANCHOR_BOOT -> ANCHOR_RX_WAIT`
  - 条件：初始化完成。
- `ANCHOR_RX_WAIT -> ANCHOR_ACK_POLL`
  - 条件：收到 `P`。
- `ANCHOR_RX_WAIT -> ANCHOR_CALC_RANGE`
  - 条件：收到 `F`。
- `ANCHOR_RX_WAIT -> ANCHOR_FORWARD_PC`
  - 条件：收到 `M`。
- `ANCHOR_RX_WAIT -> ANCHOR_FORWARD_CTRL`
  - 条件：收到 `C`。
- `ANCHOR_RX_WAIT -> ANCHOR_RECOVER`
  - 条件：接收错误、异常帧或其他错误状态。
- `ANCHOR_ACK_POLL -> ANCHOR_RECOVER`
  - 条件：`A` 发送完成。
- `ANCHOR_CALC_RANGE -> ANCHOR_RECOVER`
  - 条件：TWR 计算、偏置修正、Kalman 更新完成。
- `ANCHOR_FORWARD_PC -> ANCHOR_RECOVER`
  - 条件：UART 转发完成。
- `ANCHOR_FORWARD_CTRL -> ANCHOR_RECOVER`
  - 条件：控制数据转发完成。
- `ANCHOR_RECOVER -> ANCHOR_RX_WAIT`
  - 条件：完成标志清理、帧过滤配置和重新使能接收。

#### 异常分支

- 收到异常帧：不进入测距计算，直接清状态并恢复接收。
- 收到 `M/C` 但内容异常：当前实现仍按透传逻辑处理，建议后续增加协议校验。

### 状态机 Mermaid

```mermaid
stateDiagram-v2
    [*] --> TAG_BOOT
    TAG_BOOT --> TAG_IDLE
    TAG_IDLE --> TAG_BACKOFF: timer tick and Tag_receive_poll != 0
    TAG_IDLE --> TAG_REPORT: timer tick and Dest_Address == 0x0000
    TAG_IDLE --> TAG_SEND_POLL: timer tick and Dest_Address != 0x0000 and no collision
    TAG_SEND_POLL --> TAG_WAIT_ACK: P sent
    TAG_WAIT_ACK --> TAG_SEND_FINAL: valid A received
    TAG_WAIT_ACK --> TAG_IDLE: timeout or invalid A
    TAG_SEND_FINAL --> TAG_IDLE: F sent and address advanced
    TAG_REPORT --> TAG_IDLE: M sent
    TAG_BACKOFF --> TAG_IDLE: delay updated and collision flag cleared

    ---

    [*] --> ANCHOR_BOOT
    ANCHOR_BOOT --> ANCHOR_RX_WAIT
    ANCHOR_RX_WAIT --> ANCHOR_ACK_POLL: receive P
    ANCHOR_RX_WAIT --> ANCHOR_CALC_RANGE: receive F
    ANCHOR_RX_WAIT --> ANCHOR_FORWARD_PC: receive M
    ANCHOR_RX_WAIT --> ANCHOR_FORWARD_CTRL: receive C
    ANCHOR_RX_WAIT --> ANCHOR_RECOVER: RX error or invalid frame
    ANCHOR_ACK_POLL --> ANCHOR_RECOVER: A sent
    ANCHOR_CALC_RANGE --> ANCHOR_RECOVER: range updated
    ANCHOR_FORWARD_PC --> ANCHOR_RECOVER: UART forwarded
    ANCHOR_FORWARD_CTRL --> ANCHOR_RECOVER: UART forwarded
    ANCHOR_RECOVER --> ANCHOR_RX_WAIT: clear flags and rxenable
```
