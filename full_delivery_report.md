# STM32 + DW1000 + IMU + Qt Host Full Delivery Report

## 1. Delivery scope

Based on the current `IMU定位.md` requirements, this pass completed:

- Firmware code review
- Qt host code review
- Direct fixes for confirmed issues
- Warning and risk summary
- Firmware and host flow walkthrough
- Optimization recommendations

## 2. Direct fixes completed

### 2.1 Firmware side

#### A. Multi-tag Kalman state conflict fix

Files:

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`

Change:

- The old Kalman implementation used one shared global state
- It is now split into per-tag independent filter contexts
- The RX side now uses `KalManById(tag_id, value)`

Result:

- Multi-tag distance history is isolated correctly
- Backward compatibility with the old single-filter API is preserved

#### B. Tag-side ACK distance index fix

File:

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/tx_main.c`

Change:

- Fixed the anchor-address-to-`Final_Distance[]` index expression
- Added bounds protection

Risk before fix:

- The original expression had operator-precedence ambiguity
- It could write the wrong array slot when scaling to multiple anchors or different addresses

#### C. `printf(str)` safety fix

Files:

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F1_UWB/Core/Src/main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F4_UWB_PA/Core/Src/main.c`

Change:

- Replaced `printf(str)` with `printf("%s", str)`

Result:

- Removes format-string risk
- Helps eliminate one class of compiler safety warnings

### 2.2 Qt host side

#### A. Anchor config loading fix

File:

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

Change:

- The old `loadConfigFile()` ignored the actual XML content and always used default anchor coordinates
- It now really reads:
  - Anchor ID
  - Label
  - XYZ coordinates
  - Tag range corrections

Result:

- Saved anchor config now persists across restarts
- Runtime settings are no longer overwritten by defaults every time

#### B. Multi-tag state isolation on the host side

Files:

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.h`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

Change:

- The host originally stored these as shared global state:
  - Recent ranges
  - IMU motion flag
  - Last known position
- They are now stored per tag:
  - `latestRange[4]`
  - `imuMoved`
  - `last_x / last_y / last_z`

Result:

- Multiple tags no longer overwrite each other's host-side positioning inputs and history

#### C. 4-anchor result acceptance fix

File:

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`

Change:

- The old logic only treated `TRIL_3SPHERES` as a successful position result
- A valid `TRIL_4SPHERES` result was incorrectly handled as failure
- The logic now accepts any non-negative return code

Result:

- 4-anchor positioning now reaches the display and statistics pipeline correctly

#### D. Host logging and TCP stability fixes

Files:

- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/SerialConnection.cpp`

Change:

- Avoid log writes when `_file` is not open
- Removed the `deleteLater()` + `delete` double-free pattern on the TCP socket

Result:

- Lower crash risk during runtime

## 3. Code review conclusion

### 3.1 Firmware review

#### Low-level drivers

- DW1000 init flow is basically complete
- Slow-SPI init then fast-SPI switch is correct
- Interrupt configuration is reasonable, but error recovery still depends heavily on upper-layer restart logic
- IMU currently only provides motion detection, not attitude, velocity, or displacement estimation

#### Protocol layer

- The DS-TWR main flow is complete
- Reusing the previous distance inside ACK improves communication efficiency
- Tag-to-base station packet forwarding works
- Parsing still depends on fixed offsets and fixed lengths, with limited versioning and validation

#### Algorithm layer

- This project is not yet a true UWB + IMU fusion positioning system
- IMU currently contributes only a motion/no-motion flag
- The embedded Kalman bug has been fixed
- Host trilateration works, but the overall design is still closer to "UWB positioning with IMU-based gating"

#### Architecture layer

- `rx_main()` and `tx_main()` each contain an internal infinite loop, so the outer `main()` loop is structurally redundant
- Key logic is concentrated in a few large functions, which will become harder to maintain for multi-tag and multi-mode extension
- There are still many shared globals across modules

### 3.2 Qt host review

#### Communication

- Both serial and TCP modes are present
- Raw protocol parsing works, but high-frequency debug output is still too heavy
- More robust frame-length validation and resynchronization would improve stability

#### Data processing

- 3-anchor and 4-anchor positioning are both supported
- Automatic anchor positioning is present
- Several shared-state bugs existed and have now been fixed

#### UI

- Basic view structure is good
- Dock widgets, map view, and settings flow are clear
- The code still uses old-style `SIGNAL/SLOT` syntax heavily, which is less maintainable on newer Qt versions

#### Persistence

- View config persistence mostly works
- Anchor config loading was broken and has now been fixed

## 4. Warning and risk list

### 4.1 Confirmed and fixed

- `kalman.c` missing `matrix.h` caused implicit declarations
- Shared Kalman state caused multi-tag conflicts
- `printf(str)` format-string risk
- `tx_main.c` ACK distance index expression was unsafe
- `RTLSClient.cpp` rejected valid 4-anchor solutions
- `RTLSClient.cpp` shared state broke multi-tag host processing
- `RTLSClient.cpp` could write logs through a null file pointer
- `SerialConnection.cpp` had a TCP socket double-free risk
- `RTLSClient.cpp` anchor config loading was effectively bypassed

### 4.2 Found but not changed in this pass

- `dwt_dumpregisters()` is still enabled in the startup path and will slow startup plus spam serial output
- `openLogFile(QString userfilename)` still ignores its parameter
- The Qt project still uses many Qt4-style connections
- `raw_data_process()` still has excessive debug output for production use
- IMU still provides only motion detection, not real fusion inputs

## 5. Optimization recommendations

### 5.1 Firmware recommendations

#### UWB accuracy

- Add persistent antenna-delay calibration parameters
- Support per-anchor bias correction
- Add outlier rejection before filtering

#### IMU integration

- Start with "motion detection + static hold" instead of jumping straight into a full EKF
- A practical upgrade path would be:
  1. Motion detection + static constraint
  2. UWB + constant-velocity Kalman
  3. Acceleration integration + ZUPT correction
  4. Attitude-assisted loose coupling

#### Architecture

- Split TWR state machine, distance cache, and packet packing into smaller modules
- Reduce cross-file globals
- Introduce a unified context structure for multi-tag handling

### 5.2 Qt host recommendations

#### Communication stability

- Add a ring buffer and full frame-length checking to serial parsing
- Merge serial and TCP into one shared frame decode path
- Add invalid-frame counters and resync logic

#### Performance and UI

- Reduce high-frequency `qDebug()` usage
- Decouple display refresh from logging
- Add down-sampling or layered rendering for large trajectory histories

#### Features

- Add a dedicated multi-tag panel
- Add CSV export for trajectories
- Add a visual parameter editor for anchors and tags

## 6. Flow walkthrough

### 6.1 Firmware flow

#### F103 base station

1. `main()` initializes HAL, GPIO, SPI, TIM, and USART
2. `BPhero_UWB_Message_Init()` prepares the frame header
3. `BPhero_UWB_Init()` initializes DW1000
4. Control enters `rx_main()`
5. Frame filtering and receiver are enabled
6. Interrupt callback `Simple_Rx_Callback()` handles:
   - `P`: send ACK and include previous distance
   - `F`: finish DS-TWR timestamp math, compute range, apply range bias correction, then Kalman
   - `M`: forward tag data to the host over UART

#### F401 tag + IMU

1. `main()` initializes HAL, UWB, OLED, and IMU
2. `mpu9250_enable_detection()` enables motion detection
3. Control enters `tx_main()`
4. Timer interrupt periodically calls `TAG_SendOut_Messge()`
5. The tag ranges against anchors one by one
6. After ACK reception, `Tx_Simple_Rx_Callback()` continues the DS-TWR exchange
7. The tag periodically sends anchor ranges plus IMU motion status to base station `0x0001`

### 6.2 Qt host flow

1. `MainWindow` creates the connection widget and graphics view
2. `ConnectionWidget` manages serial and TCP connection
3. `SerialConnection` receives raw bytes
4. `RTLSClient::raw_data_process()` runs protocol-state parsing
5. `ProcessData()` extracts tag ranges and IMU motion flag
6. `processTagRangeReport()` stores per-tag per-anchor range data
7. `trilaterateTag()` calls `GetLocation()` for 3-anchor or 4-anchor solve
8. `updateTagStatistics()` updates filtering, statistics, and R95
9. The UI is updated through `tagPos`, `tagStats`, and `anchPos`

## 7. Gap to a real fusion system

One important clarification:

- This codebase is not yet a strict UWB + IMU fused positioning system
- The more accurate description is:
  - UWB provides ranging
  - IMU provides motion detection status
  - The host uses that status as a gate for position updates

If you want real fusion later, a practical staged target would be:

- V1: stabilize current design
- V2: UWB + IMU static constraint
- V3: constant-velocity Kalman
- V4: attitude-assisted loose coupling

## 8. Local verification status

Completed:

- Source-level review
- Call-chain inspection
- Multi-tag state isolation fixes
- Direct logic bug fixes

Not completed:

- Full Keil / ARM build
- Board-level integration test
- Full Qt build and runtime validation

Reason:

- No usable ARM / Keil toolchain was available in the current environment
- No ready-to-run Qt build environment was available in the current environment

## 9. Output files

Generated report files:

- `work_report.md`
- `full_delivery_report.md`

Code files modified in this delivery:

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/tx_main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F1_UWB/Core/Src/main.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/STM32F4_UWB_PA/Core/Src/main.c`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.h`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/RTLSClient.cpp`
- `BpHero-UWB_IMU_OpenSourceCode_V1.0/network/SerialConnection.cpp`
