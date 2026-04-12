# STM32 + DW1000 + IMU + Qt 上位机完整交付报告

## 1. 交付范围

根据当前目录 `IMU定位.md` 的要求，本次已完成：

- 固件端代码评审
- Qt 上位机代码评审
- 已确认问题的直接修复
- 编译警告与风险点梳理
- 固件与上位机流程梳理
- 后续优化建议输出

## 2. 已完成的直接修复

### 2.1 固件端

#### A. 多标签 Kalman 状态冲突修复

涉及文件：

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`

修复说明：

- 原 Kalman 实现只有一份共享的全局状态
- 现已改为按标签地址维护独立滤波器上下文
- 基站接收侧改为 `KalManById(tag_id, value)` 调用

结果：

- 多标签测距历史不再互相污染
- 保持对旧单标签接口的兼容

#### B. 标签侧 ACK 距离写入索引修复

涉及文件：

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/tx_main.c`

修复说明：

- 修正基站地址转 `Final_Distance[]` 下标时的表达式优先级问题
- 增加数组越界保护

#### C. `printf(str)` 风险修复

涉及文件：

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F1_UWB/Core/Src/main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F4_UWB_PA/Core/Src/main.c`

修复说明：

- 将 `printf(str)` 改为 `printf("%s", str)`

效果：

- 避免格式串风险
- 降低一类编译安全告警

### 2.2 上位机端

#### A. 锚点配置真实加载修复

涉及文件：

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

修复说明：

- 原 `loadConfigFile()` 实际忽略 XML 内容，总是使用默认锚点坐标
- 现已真正读取：
  - 锚点 ID
  - 标签
  - XYZ 坐标
  - Tag range correction

效果：

- 保存后的锚点配置可真正持久生效
- 不会在每次启动时被默认值覆盖

#### B. 上位机多标签状态串扰修复

涉及文件：

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.h`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

修复说明：

- 原上位机把以下信息做成共享全局状态：
  - 最近距离
  - IMU 运动标志
  - 上次位置
- 现改为按标签独立保存：
  - `latestRange[4]`
  - `imuMoved`
  - `last_x / last_y / last_z`

效果：

- 多标签不会再互相覆盖定位输入与历史结果

#### C. 四基站定位结果误判修复

涉及文件：

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

修复说明：

- 原逻辑只把 `TRIL_3SPHERES` 当作成功
- `TRIL_4SPHERES` 有效解会被误判为失败
- 现在改为非负返回值都视作有效定位结果

效果：

- 四基站定位可以正常进入显示和统计流程

#### D. 日志空指针与 TCP 释放问题修复

涉及文件：

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/SerialConnection.cpp`

修复说明：

- 避免 `_file` 未打开时仍尝试写日志
- 去掉 TCP socket 上 `deleteLater()` 后再次 `delete` 的双重释放风险

## 3. 代码评审结论

### 3.1 固件端评审

#### 底层驱动

- DW1000 初始化流程完整度较高
- SPI 慢速初始化再切换高速的流程正确
- 中断源配置基本合理
- IMU 当前只做运动检测，没有真正输出姿态、速度、位移估计

#### 协议层

- DS-TWR 主流程完整
- ACK 中复用上一帧距离，通信效率较高
- 标签到基站 0x0001 的数据打包路径可工作
- 协议解析仍然较依赖固定偏移和固定长度

#### 算法层

- 当前工程还不属于严格意义上的 UWB + IMU 融合定位
- IMU 仅提供“是否移动”标志
- 固件侧 Kalman 共享状态问题已修复
- 上位机侧三边 / 四边定位可用，但整体更接近“UWB 定位 + IMU 门控”

#### 架构层

- `rx_main()` / `tx_main()` 内部无限循环，使外层 `main()` 包裹层结构冗余
- 关键业务集中在少数大函数里，后续扩展会增加维护成本
- 全局变量仍然偏多

### 3.2 上位机端评审

#### 通信模块

- 已支持串口与 TCP 双模式
- 原始协议解析可工作，但高频 `qDebug()` 输出偏重
- 建议增加更严格的长度校验与重同步机制

#### 数据处理模块

- 支持三边 / 四边定位
- 支持锚点自动定位
- 多标签共享状态问题已修复

#### UI 模块

- 图形视图、停靠窗、配置交互结构清晰
- 仍大量使用旧式 `SIGNAL/SLOT` 连接语法

#### 配置持久化

- 视图配置读写基本可用
- 锚点配置读取之前无效，现已修复

## 4. 已确认并处理的警告 / 风险

- `kalman.c` 缺少 `matrix.h` 导致矩阵函数隐式声明
- `kalman.c` 共享状态导致多标签冲突
- `printf(str)` 格式串风险
- `tx_main.c` ACK 距离数组索引表达式不安全
- `RTLSClient.cpp` 有效四锚点结果被误判失败
- `RTLSClient.cpp` 多标签共享全局状态
- `RTLSClient.cpp` 存在日志空指针写入风险
- `SerialConnection.cpp` 存在 TCP socket 双重释放风险
- `RTLSClient.cpp` 锚点配置加载被默认值覆盖

## 5. 流程梳理

### 5.1 固件流程

#### F103 基站

1. `main()` 初始化 HAL、GPIO、SPI、TIM、USART
2. 调用 `BPhero_UWB_Message_Init()` 初始化帧头
3. 调用 `BPhero_UWB_Init()` 初始化 DW1000
4. 进入 `rx_main()`
5. 开启帧过滤与接收
6. 在 `Simple_Rx_Callback()` 中处理：
   - `P`：回复 ACK，并携带上一帧距离
   - `F`：完成 DS-TWR 时间戳计算、距离校正与 Kalman
   - `M`：转发标签数据到上位机串口

#### F401 标签 + IMU

1. `main()` 初始化 HAL、UWB、OLED、IMU
2. 开启 MPU9250 运动检测
3. 进入 `tx_main()`
4. 由定时器周期触发测距
5. 标签依次与多个基站执行 DS-TWR
6. 周期性把距离信息与 IMU 运动状态发给 0x0001 基站

### 5.2 Qt 上位机流程

1. `MainWindow` 创建连接控件和图形显示
2. `ConnectionWidget` 管理串口 / TCP 连接
3. `SerialConnection` 接收原始字节流
4. `RTLSClient::raw_data_process()` 进行协议状态解析
5. `ProcessData()` 提取距离与 IMU 状态
6. `processTagRangeReport()` 记录标签到各锚点距离
7. `trilaterateTag()` 调用 `GetLocation()` 执行定位
8. `updateTagStatistics()` 更新滤波、统计和 R95
9. UI 通过 `tagPos / tagStats / anchPos` 刷新显示

## 6. 真实融合能力与当前实现的差距

需要明确：

- 当前工程还不是严格意义上的 UWB + IMU 融合定位系统
- 更准确的描述是：
  - UWB 提供距离
  - IMU 提供运动检测状态
  - 上位机根据运动状态对定位结果做门控处理

如果后续要做真正融合，建议升级路径为：

1. 先稳定现有方案
2. 增加静止约束
3. 升级为常速度状态 Kalman
4. 再考虑姿态参与的松耦合融合

## 7. 本地验证情况

已完成：

- 源码级审查
- 调用链检查
- 多标签状态隔离修复
- 主要显性逻辑问题修复

未完成：

- 完整 Keil / ARM 构建
- 板级联调
- Qt 工程完整构建运行验证

原因：

- 当前环境没有可直接使用的 ARM / Keil 编译链
- 当前环境没有现成可运行的 Qt 构建环境

## 8. 本次输出文件

本次新增 / 整理的报告文件：

- `work_report_zh_utf8.md`
- `full_delivery_report_zh_utf8.md`
- `work_report.md`
- `full_delivery_report.md`

本次实际修改的源码文件：

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/tx_main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F1_UWB/Core/Src/main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F4_UWB_PA/Core/Src/main.c`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.h`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/SerialConnection.cpp`
