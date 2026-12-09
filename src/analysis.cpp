// analysis.cpp – ghép DSP + model + luật quyết định (giống hệt ml/train.py: system_predict)
#include "analysis.h"
#include "watch_logic.h"
#include "afib_model.h"   // sinh tự động bởi ml/train.py (emlearn)
#include "model_meta.h"

static_assert(AFIB_N_FEATURES == ECG_N_FEATURES, "So dac trung model va DSP phai khop");

void analysis_run(float *x, int n, float lead_off_frac, float sat_frac, float *work, AnalysisResult *out)
{
    uint32_t t0 = micros();
    ecg_analyze(x, n, lead_off_frac, sat_frac, x, work, &out->dsp);
    uint32_t t1 = micros();
    for (int i = 0; i < 4; i++) out->proba[i] = 0.0f;
    afib_model_predict_proba(out->dsp.features, ECG_N_FEATURES, out->proba, AFIB_N_CLASSES);
    uint32_t t2 = micros();
    out->label = wl_decide(out->proba, out->dsp.quality, AFIB_QUALITY_GATE_MASK, AFIB_AF_THRESHOLD);
    out->t_dsp_us = t1 - t0;
    out->t_model_us = t2 - t1;
}

const char *analysis_label_name(int label)
{
    switch (label) {
        case WL_LABEL_NORMAL: return "N";
        case WL_LABEL_AF:     return "A";
        case WL_LABEL_OTHER:  return "O";
        default:              return "RETRY";
    }
}
