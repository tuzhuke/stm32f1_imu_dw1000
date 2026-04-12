#ifndef _KALMAN_H
#define _KALMAN_H

#include <stdint.h>

#define   N           500
#define   SEED        1567

//===========================================================================================================//
//==  注意需要:  A_COLUMN==X_ROW   C_COLUMN==X_ROW
//==             可能需要改变中间变量的大小
//===========================================================================================================//
#define   SYS_ORDER   2

#define   A_ROW       2
#define   A_COLUMN    2
#define   A_LENGTH    4
#define   A_VALUE     {1, -0.01f, 0, 1}

#define   B_ROW       1
#define   B_COLUMN    2
#define   B_LENGTH    2
#define   B_VALUE     {0.01f, 0}

#define   C_ROW       1
#define   C_COLUMN    2
#define   C_LENGTH    2
#define   C_VALUE     {1, 0}

#define   I_ROW       2
#define   I_COLUMN    2
#define   I_LENGTH    4
#define   I_VALUE     {1, 0, 0, 1}

#define   K_ROW       2
#define   K_COLUMN    1
#define   K_LENGTH    2
#define   K_VALUE     {0, 0}

#define   P_ROW       2
#define   P_COLUMN    2
#define   P_LENGTH    4
#define   P_VALUE     {10, 0, 0, 10}

#define   Q_ROW       2
#define   Q_COLUMN    2
#define   Q_LENGTH    4
#define   Q_VALUE     {0.01f, 0, 0, 0}

#define   R_ROW       1
#define   R_COLUMN    1
#define   R_LENGTH    1
#define   R_VALUE     {0.4f}

#define   X_ROW       2
#define   X_COLUMN    1
#define   X_LENGTH    2
#define   X_VALUE     {1, 1}

#define   Y_ROW       1
#define   Y_COLUMN    1
#define   Y_LENGTH    1
#define   Y_VALUE     {0}

extern float         I[I_LENGTH];
extern float         A[A_LENGTH];
extern float         B[B_LENGTH];
extern float         Q[Q_LENGTH];
extern float         C[C_LENGTH];
extern float         R[R_LENGTH];
extern float         Temp2[X_LENGTH];
extern float         Temp4[P_LENGTH];

typedef struct
{
    float Y[Y_LENGTH];
    float X[X_LENGTH];
    float P[P_LENGTH];
    float K[K_LENGTH];
    float Temp1[1];
    float Temp2_Work[X_LENGTH];
    float Temp22[X_LENGTH];
    float Temp4_Work[P_LENGTH];
    float XNowOpt[X_LENGTH];
    float XPreOpt[X_LENGTH];
    float PNowOpt[P_LENGTH];
    float PPreOpt[P_LENGTH];
    uint8_t initialized;
} KalManFilterState;

extern float   KalMan(float input);
extern void    KalMan_Init(void);
extern float   KalManById(uint8_t filter_id, float input);
extern void    KalMan_Reset(uint8_t filter_id);

#endif
