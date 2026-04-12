# UWB + IMU 项目工作报告

## 本次已完成内容

本次优先处理了 `IMU定位.md` 中明确提出的核心问题：

- 修复多标签场景下 Kalman 滤波历史状态冲突
- 清理 `kalman.c` 中已有的隐式声明类告警来源
- 保持现有 DS-TWR 通信流程和串口输出协议不变

## 已实施修改

### 1. 多标签 Kalman 冲突修复

原问题：

- 原 `kalman.c` 使用单一全局滤波状态
- 任意标签测距值都会覆盖同一份历史数据
- 多标签轮询时会出现滤波串扰，导致距离输出异常

现方案：

- 为 `0x00` 到 `0xFF` 的标签地址分别维护独立滤波器上下文
- 新增 `KalManById(uint8_t filter_id, float input)` 接口
- `rx_main.c` 按标签短地址选择对应滤波器实例

效果：

- 不同标签的测距历史彼此隔离
- 保留原有 `KalMan(float)` 接口，兼容旧代码

### 2. 告警清理

原 `kalman.c` 调用了矩阵函数，但没有包含 `matrix.h`。历史构建日志中已出现以下隐式声明告警：

- `MatrixMul`
- `MatrixCal1`
- `MatrixAdd`
- `MatrixCal2`
- `Gauss_Jordan`
- `MatrixTrans`
- `MatrixMinus`

本次已完成：

- 显式包含 `matrix.h`
- 重构滤波实现
- 去除原实现中的未使用变量问题

## 修改文件

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`

## 结论

### 固件侧关键结论

1. 当前最直接影响多标签稳定性的缺陷，确实是 Kalman 共享状态设计。
2. 工程本身已经按地址缓存原始距离，缺的只是“滤波状态也按地址分桶”。
3. 当前修复不改变原始 DS-TWR 距离计算链路，只影响滤波阶段，因此风险较低。

### 建议下一步

1. 实测时至少准备 2 个标签交替上报，观察同一基站输出是否还存在串扰。
2. 如果后续要做真实 IMU 融合，建议升级为“距离 + 速度”的统一状态模型。
3. 若标签上下电频繁，可在离线超时后调用 `KalMan_Reset(tag_id)` 清空该标签历史状态。

## 本地验证情况

- 已完成源码级接口检查
- 已确认 `rx_main.c` 调用链切换为按标签独立滤波
- 当前环境没有可用的 ARM / Keil 编译器，未执行完整编译
