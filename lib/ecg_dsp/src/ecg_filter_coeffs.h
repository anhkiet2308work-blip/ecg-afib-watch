/* TU DONG SINH boi tools/make_filters.py - KHONG SUA TAY */
#pragma once
/* fs = 300 Hz; moi hang: b0, b1, b2, a1, a2 (a0 = 1) */

/* Butterworth thong dai 0.5-40 Hz, bac 2 */
#define ECG_BP_SOS_N 2
static const float ECG_BP_SOS[ECG_BP_SOS_N][5] = {
    {1.062558998e-01f, 2.125117997e-01f, 1.062558998e-01f, -8.916926890e-01f, 3.200598198e-01f},
    {1.000000000e+00f, -2.000000000e+00f, 1.000000000e+00f, -1.985196416e+00f, 9.853078295e-01f},
};

/* Notch 50 Hz, Q = 30 */
#define ECG_NOTCH_SOS_N 1
static const float ECG_NOTCH_SOS[ECG_NOTCH_SOS_N][5] = {
    {9.828443874e-01f, -9.828443874e-01f, 9.828443874e-01f, -9.828443874e-01f, 9.656887748e-01f},
};

/* Butterworth thong dai 5-15 Hz, bac 2 (Pan-Tompkins) */
#define ECG_QRS_SOS_N 2
static const float ECG_QRS_SOS[ECG_QRS_SOS_N][5] = {
    {9.525762376e-03f, 1.905152475e-02f, 9.525762376e-03f, -1.742931175e+00f, 8.127323504e-01f},
    {1.000000000e+00f, -2.000000000e+00f, 1.000000000e+00f, -1.901610949e+00f, 9.150062683e-01f},
};
