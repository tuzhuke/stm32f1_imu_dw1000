# UWB + IMU Project Work Report

## Completed in this pass

This pass focused on the most explicit issue called out in `IMU定位.md`:

- Fix Kalman filter conflicts in multi-tag scenarios
- Remove the existing implicit-declaration warning source in `kalman.c`
- Keep the current DS-TWR flow and serial protocol unchanged

## Implemented changes

### 1. Multi-tag Kalman conflict fix

Original issue:

- The old `kalman.c` used a single global filter state
- Any tag measurement overwrote the same history
- In round-robin multi-tag operation, filtered distance values interfered with each other

New approach:

- A separate Kalman filter context is now kept for each tag address from `0x00` to `0xFF`
- Added `KalManById(uint8_t filter_id, float input)`
- Updated `rx_main.c` to select the filter instance by tag short address

Result:

- Distance history is isolated per tag
- The legacy `KalMan(float)` API is still kept for compatibility

### 2. Warning cleanup

The original `kalman.c` called matrix helper functions without including `matrix.h`.
The historic build log already showed implicit declaration warnings for:

- `MatrixMul`
- `MatrixCal1`
- `MatrixAdd`
- `MatrixCal2`
- `Gauss_Jordan`
- `MatrixTrans`
- `MatrixMinus`

This pass fixed that by:

- Including `matrix.h`
- Refactoring the filter implementation
- Removing the previous unused local variable pattern

## Modified files

- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.h`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/kalman/kalman.c`
- `BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0/BP-UWB_LIB/Src/rx_main.c`

## Review conclusion

### Firmware-side key conclusion

1. The most direct multi-tag stability issue was indeed the shared-state Kalman design.
2. The project already stored raw distances per address in `distance[256]`; the missing piece was per-address filter state.
3. The current fix does not change the raw DS-TWR distance computation chain. It only changes the filter stage, so the risk is relatively controlled.

### Next recommendations

1. During real testing, use at least 2 tags alternating against the same base station and verify that filtered output no longer cross-couples.
2. If real IMU fusion is needed later, upgrade the current filter to a unified "range + velocity" state model.
3. If tags power-cycle frequently, call `KalMan_Reset(tag_id)` after tag offline timeout to clear stale filter history.

## Local verification status

- Source-level interface checks completed
- Verified that `rx_main.c` now uses per-tag filtering
- Full embedded build was not executed because no ARM/Keil compiler was available in the current environment

## Suggested next step

1. Rebuild the original Keil project and confirm there are no new warnings
2. Run a real test with 2 or more tags
3. If needed, continue with:
   - A better 1D alpha-beta or constant-velocity Kalman design for UWB distance
   - A real UWB + IMU fusion design
   - A Qt host application review and cleanup
