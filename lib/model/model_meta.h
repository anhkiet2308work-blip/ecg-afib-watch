/* TU DONG SINH boi ml/train.py - KHONG SUA TAY */
#pragma once
#define AFIB_N_CLASSES 4
#define AFIB_N_FEATURES 12
#define AFIB_CLASS_N 0
#define AFIB_CLASS_AF 1
#define AFIB_CLASS_OTHER 2
#define AFIB_CLASS_NOISE 3
#define AFIB_AF_THRESHOLD 0.20f   /* nguong xac suat AF (Se AF >= 90% tren OOF) */
#define AFIB_QUALITY_GATE_MASK 0x2Fu /* co chat luong -> 'Do lai' */
