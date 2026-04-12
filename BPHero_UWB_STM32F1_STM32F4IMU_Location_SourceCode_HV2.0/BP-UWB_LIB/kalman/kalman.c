#include "kalman.h"
#include "matrix.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define KALMAN_FILTER_MAX 256U

static KalManFilterState g_kalman_filters[KALMAN_FILTER_MAX];

float I[I_LENGTH] = I_VALUE;
float A[A_LENGTH] = A_VALUE;
float B[B_LENGTH] = B_VALUE;
float Q[Q_LENGTH] = Q_VALUE;
float C[C_LENGTH] = C_VALUE;
float R[R_LENGTH] = R_VALUE;
float Temp2[X_LENGTH] = X_VALUE;
float Temp4[P_LENGTH] = P_VALUE;

static void KalMan_InitState(KalManFilterState *state)
{
    memset(state, 0, sizeof(*state));
    memcpy(state->XPreOpt, Temp2, sizeof(state->XPreOpt));
    memcpy(state->PPreOpt, Temp4, sizeof(state->PPreOpt));
    state->initialized = 1U;
}

void KalMan_Init(void)
{
    uint16_t i;

    for (i = 0; i < KALMAN_FILTER_MAX; ++i)
    {
        KalMan_InitState(&g_kalman_filters[i]);
    }
}

void KalMan_Reset(uint8_t filter_id)
{
    KalMan_InitState(&g_kalman_filters[filter_id]);
}

float KalManById(uint8_t filter_id, float input)
{
    uint8_t i;
    KalManFilterState *state = &g_kalman_filters[filter_id];

    if (state->initialized == 0U)
    {
        KalMan_InitState(state);
    }

    state->Y[0] = input;

    MatrixMul(A, state->XPreOpt, state->X, A_ROW, X_ROW, X_COLUMN);

    MatrixCal1(A, state->PPreOpt, state->Temp4_Work, SYS_ORDER);
    MatrixAdd(state->Temp4_Work, Q, state->P, P_ROW, P_COLUMN);

    MatrixCal2(C, state->P, state->Temp1, C_ROW, C_COLUMN);
    MatrixAdd(state->Temp1, R, state->Temp1, R_ROW, R_COLUMN);
    Gauss_Jordan(state->Temp1, C_ROW);
    MatrixTrans(C, state->Temp2_Work, C_ROW, C_COLUMN);
    MatrixMul(state->P, state->Temp2_Work, state->Temp22, P_ROW, C_COLUMN, C_ROW);
    MatrixMul(state->Temp22, state->Temp1, state->K, P_ROW, C_ROW, C_ROW);

    MatrixMul(C, state->X, state->Temp1, C_ROW, X_ROW, X_COLUMN);
    MatrixMinus(state->Y, state->Temp1, state->Temp1, Y_ROW, Y_COLUMN);
    MatrixMul(state->K, state->Temp1, state->Temp2_Work, K_ROW, Y_ROW, Y_COLUMN);
    MatrixAdd(state->X, state->Temp2_Work, state->XNowOpt, X_ROW, X_COLUMN);

    MatrixMul(state->K, C, state->Temp4_Work, K_ROW, C_ROW, C_COLUMN);
    MatrixMinus(I, state->Temp4_Work, state->Temp4_Work, I_ROW, I_COLUMN);
    MatrixMul(state->Temp4_Work, state->P, state->PNowOpt, I_ROW, P_ROW, P_COLUMN);

    for (i = 0; i < X_LENGTH; ++i)
    {
        state->XPreOpt[i] = state->XNowOpt[i];
    }

    for (i = 0; i < P_LENGTH; ++i)
    {
        state->PPreOpt[i] = state->PNowOpt[i];
    }

    return state->XNowOpt[0];
}

float KalMan(float input)
{
    return KalManById(0U, input);
}

void Random(unsigned long Num, float *S, float mu, float sigma)
{
    unsigned long j;
    unsigned int Temp;
    float r;

    for (j = 0; j < Num; j++)
    {
        Temp = rand();
        r = (Temp + 0.00f) / 1073741823.00f;
        S[j] = sqrtf(-2.0f * logf(r)) * cosf(2.0f * 3.14159265f * (float)rand()) * sigma + mu;
    }
}

float Random1(float mu, float sigma)
{
    unsigned int Temp;
    float r;

    Temp = rand();
    r = (Temp + 0.00f) / 1073741823.00f;
    return sqrtf(-2.0f * logf(r)) * cosf(2.0f * 3.14159265f * (float)rand()) * sigma + mu;
}
