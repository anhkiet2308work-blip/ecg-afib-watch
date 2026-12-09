// =====================================================================
//  ecg_acq.cpp – lấy mẫu 300 Hz.
//  Vì sao timer + task (không dùng ADC continuous/DMA)? Xem docs/PLAN.md mục 1.
//  - ISR chỉ đánh thức task (vTaskNotifyGiveFromISR) -> ISR cực ngắn.
//  - Task ưu tiên cao đọc ADC (oneshot, hiệu chuẩn mV) 4 lần, lấy trung bình.
//  - Nếu task bị trễ hơn 1 chu kỳ, số thông báo dồn lại > 1 -> đếm "missed".
//  - Không cấp phát động trong vòng lấy mẫu.
// =====================================================================
#include "ecg_acq.h"
#include "ecg_dsp.h"

static_assert(ECG_FS_HZ_FW == ECG_FS_HZ, "Tan so firmware phai bang tan so DSP/dataset");

static hw_timer_t *s_timer = nullptr;
static TaskHandle_t s_task = nullptr;
static float *s_buf = nullptr;
static volatile EcgAcqStatus s_st;
static volatile bool s_run = false;
static uint32_t s_settle_left = 0;
static uint32_t s_t_first = 0, s_t_last = 0;
static uint32_t s_lo_run = 0;                 // số mẫu hở điện cực liên tục
static uint32_t s_settle_full = 0, s_settle_samples = 0;
// Giả lập: phát lại bản ghi có sẵn thay cho ADC (cùng nhịp timer 300 Hz)
static const int16_t *s_sim = nullptr;
static uint32_t s_sim_n = 0, s_sim_i = 0;

// Vòng đệm tín hiệu đã lọc cho màn hình (đọc từ task UI)
#define DISP_N 256
static float s_disp[DISP_N];
static volatile uint32_t s_disp_w = 0;
static ecg_filter_t s_disp_filt;
static bool s_disp_init = false;

static void IRAM_ATTR on_timer()
{
    BaseType_t woken = pdFALSE;
    if (s_task) vTaskNotifyGiveFromISR(s_task, &woken);
    if (woken) portYIELD_FROM_ISR();
}

bool ecg_lead_off()
{
    return digitalRead(PIN_LO_PLUS) == HIGH || digitalRead(PIN_LO_MINUS) == HIGH;
}

static void sample_task(void *)
{
    for (;;) {
        uint32_t pending = ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!s_run) continue;
        if (pending > 1) s_st.missed += pending - 1;

        float mv;
        bool lo;
        if (s_sim) {
            // Giả lập: lấy mẫu kế tiếp của bản ghi, không có hở điện cực
            mv = (float)s_sim[s_sim_i < s_sim_n ? s_sim_i : s_sim_n - 1];
            s_sim_i++;
            lo = false;
        } else {
            // Đọc ADC (trung bình ECG_OVERSAMPLE lần)
            uint32_t acc = 0;
            for (int i = 0; i < ECG_OVERSAMPLE; i++) acc += analogReadMilliVolts(PIN_ECG_OUT);
            mv = (float)acc / ECG_OVERSAMPLE;
            bool lp = digitalRead(PIN_LO_PLUS) == HIGH, lm = digitalRead(PIN_LO_MINUS) == HIGH;
            lo = lp || lm;
            if (s_st.phase == ACQ_RECORD) { if (lp) s_st.lo_plus++; if (lm) s_st.lo_minus++; }
        }
        s_st.lead_off_now = lo;
        s_lo_run = lo ? s_lo_run + 1 : 0;                       // đếm theo MẪU (không làm tròn ms mỗi mẫu)
        s_st.lead_off_run_ms = s_lo_run * 1000 / ECG_FS_HZ_FW;

        // Hiển thị: lọc giống hệt pipeline phân tích
        if (!s_disp_init) { ecg_filter_init(&s_disp_filt, mv); s_disp_init = true; }
        s_disp[s_disp_w % DISP_N] = ecg_filter_step(&s_disp_filt, mv);
        s_disp_w++;

        if (s_st.phase == ACQ_SETTLE) {
            // Chờ ngón tay: chỉ đếm ngược ổn định khi điện cực đang tiếp xúc. Hở > ECG_SETTLE_RESET_MS
            // -> đếm lại từ đầu (AD8232 cần ổn định lại sau mỗi lần chạm).
            s_st.settle_wait_ms = (++s_settle_samples) * 1000 / ECG_FS_HZ_FW;
            if (s_lo_run * 1000 / ECG_FS_HZ_FW >= ECG_SETTLE_RESET_MS) s_settle_left = s_settle_full;
            else if (!lo && s_settle_left > 0) s_settle_left--;
            s_st.settle_left_ms = s_settle_left * 1000 / ECG_FS_HZ_FW;
            if (s_settle_left == 0) {
                s_st.phase = ACQ_RECORD;
                s_lo_run = 0;                                   // bắt đầu ghi: xoá bộ đếm hở của pha chờ
                s_st.lead_off_run_ms = 0;
            }
            continue;
        }
        if (s_st.phase != ACQ_RECORD) continue;

        uint32_t now = micros();
        if (s_st.n == 0) s_t_first = now;
        s_t_last = now;
        s_buf[s_st.n] = mv;
        if (lo) s_st.lead_off++;
        if (!s_sim && (mv < ECG_RAIL_LOW_MV || mv > ECG_RAIL_HIGH_MV)) s_st.saturated++;
        s_st.n++;
        if (s_st.n >= ECG_N_SAMPLES) {
            s_st.fs_measured = (s_st.n - 1) * 1e6f / (float)(s_t_last - s_t_first);
            s_st.phase = ACQ_DONE;
            s_run = false;
        }
    }
}

void ecg_acq_init()
{
    pinMode(PIN_ECG_SDN, OUTPUT);
    digitalWrite(PIN_ECG_SDN, LOW);          // tắt AD8232 khi không đo (tiết kiệm pin)
    pinMode(PIN_LO_PLUS, INPUT);
    pinMode(PIN_LO_MINUS, INPUT);
    analogReadResolution(12);
    analogRead(PIN_ECG_OUT);                           // core 3.x: chân phải là kênh ADC trước khi đặt suy giảm
    analogSetPinAttenuation(PIN_ECG_OUT, ADC_11db);
    s_st.phase = ACQ_IDLE;
    if (!s_task)
        xTaskCreatePinnedToCore(sample_task, "ecg_smp", 4096, nullptr, ECG_SAMPLE_TASK_PRIO, &s_task,
                                ECG_SAMPLE_TASK_CORE);
}

static void timer_go()
{
    bool fresh = !s_timer;
    if (fresh) {
        s_timer = timerBegin(ECG_TIMER_HZ);          // core 3.x: timerBegin đã tự chạy timer
        timerAttachInterrupt(s_timer, &on_timer);
    }
    timerAlarm(s_timer, ECG_TIMER_TICKS, true, 0);
    timerRestart(s_timer);
    if (!fresh) timerStart(s_timer);                 // các lần sau: chạy lại sau timerStop()
}

void ecg_acq_start_sim(float *buf, const int16_t *sig, uint32_t n)
{
    s_buf = buf;
    s_sim = sig; s_sim_n = n; s_sim_i = 0;
    s_st.n = s_st.lead_off = s_st.saturated = s_st.missed = s_st.lead_off_run_ms = 0;
    s_st.lo_plus = s_st.lo_minus = s_st.settle_wait_ms = s_st.settle_left_ms = 0;
    s_lo_run = s_settle_samples = 0;
    s_st.fs_measured = 0;
    s_st.lead_off_now = false;
    s_settle_left = 0;
    s_disp_init = false;
    s_st.phase = ACQ_RECORD;                 // bản ghi đã ổn định sẵn -> ghi ngay, mẫu i vào buf[i]
    s_run = true;
    timer_go();                              // AD8232 vẫn tắt
}

bool ecg_acq_is_sim() { return s_sim != nullptr; }

void ecg_acq_start(float *buf)
{
    s_buf = buf;
    s_sim = nullptr;
    s_st.phase = ACQ_SETTLE;
    s_st.n = s_st.lead_off = s_st.saturated = s_st.missed = s_st.lead_off_run_ms = 0;
    s_st.lo_plus = s_st.lo_minus = s_st.settle_wait_ms = s_st.settle_left_ms = 0;
    s_lo_run = s_settle_samples = 0;
    s_st.fs_measured = 0;
    s_settle_full = (uint32_t)ECG_SETTLE_MS * ECG_FS_HZ_FW / 1000;
    s_settle_left = s_settle_full;
    s_disp_init = false;
    digitalWrite(PIN_ECG_SDN, HIGH);         // bật AD8232
    s_run = true;
    timer_go();
}

void ecg_acq_stop()
{
    s_run = false;
    if (s_timer) timerStop(s_timer);
    digitalWrite(PIN_ECG_SDN, LOW);
    if (s_st.phase != ACQ_DONE) s_st.phase = ACQ_IDLE;
}

EcgAcqStatus ecg_acq_status()
{
    EcgAcqStatus c;
    c.phase = s_st.phase; c.n = s_st.n; c.lead_off = s_st.lead_off; c.saturated = s_st.saturated;
    c.missed = s_st.missed; c.lead_off_run_ms = s_st.lead_off_run_ms; c.fs_measured = s_st.fs_measured;
    c.lead_off_now = s_st.lead_off_now;
    c.lo_plus = s_st.lo_plus; c.lo_minus = s_st.lo_minus;
    c.settle_wait_ms = s_st.settle_wait_ms; c.settle_left_ms = s_st.settle_left_ms;
    return c;
}

int ecg_acq_display(float *out, int max_n)
{
    uint32_t w = s_disp_w;
    int n = max_n < DISP_N ? max_n : DISP_N;
    if ((uint32_t)n > w) n = (int)w;
    for (int i = 0; i < n; i++) out[i] = s_disp[(w - n + i) % DISP_N];
    return n;
}
