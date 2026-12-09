// store.cpp – NVS qua Preferences. Lịch sử là vòng đệm lưu thành 1 blob (ghi cả blob mỗi lần thêm).
// Hao mòn flash: PPG 1.2 KB × 144 lần/ngày trên vùng NVS 20 KB -> hàng chục năm, chấp nhận được.
#include "store.h"
#include <Preferences.h>
#include "config.h"

static Preferences s_p;

// Vòng đệm trong RAM, đồng bộ với NVS
static HistEcg s_ecg[HIST_ECG_N];
static HistPpg s_ppg[HIST_PPG_N];
static uint16_t s_ecg_n = 0, s_ecg_head = 0;   // head = vị trí ghi tiếp theo
static uint16_t s_ppg_n = 0, s_ppg_head = 0;

void store_init()
{
    s_p.begin("ecgw", false);
    size_t got = s_p.isKey("ecg") ? s_p.getBytes("ecg", s_ecg, sizeof(s_ecg)) : 0;   // isKey: tránh log lỗi NVS
    if (got == sizeof(s_ecg)) {
        s_ecg_n = s_p.getUShort("ecg_n", 0);
        s_ecg_head = s_p.getUShort("ecg_h", 0);
    }
    got = s_p.isKey("ppg") ? s_p.getBytes("ppg", s_ppg, sizeof(s_ppg)) : 0;
    if (got == sizeof(s_ppg)) {
        s_ppg_n = s_p.getUShort("ppg_n", 0);
        s_ppg_head = s_p.getUShort("ppg_h", 0);
    }
    if (s_ecg_n > HIST_ECG_N || s_ecg_head >= HIST_ECG_N) s_ecg_n = s_ecg_head = 0;
    if (s_ppg_n > HIST_PPG_N || s_ppg_head >= HIST_PPG_N) s_ppg_n = s_ppg_head = 0;
}

bool store_wifi_get(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    if (!s_p.isKey("ssid")) return false;
    s_p.getString("ssid", ssid, ssid_len);
    s_p.getString("pass", pass, pass_len);
    return ssid[0] != 0;
}

void store_wifi_set(const char *ssid, const char *pass)
{
    s_p.putString("ssid", ssid);
    s_p.putString("pass", pass);
}

void store_wifi_clear() { s_p.remove("ssid"); s_p.remove("pass"); }

void store_add_ecg(const HistEcg &e)
{
    s_ecg[s_ecg_head] = e;
    s_ecg_head = (s_ecg_head + 1) % HIST_ECG_N;
    if (s_ecg_n < HIST_ECG_N) s_ecg_n++;
    s_p.putBytes("ecg", s_ecg, sizeof(s_ecg));
    s_p.putUShort("ecg_n", s_ecg_n);
    s_p.putUShort("ecg_h", s_ecg_head);
}

void store_add_ppg(const HistPpg &p)
{
    s_ppg[s_ppg_head] = p;
    s_ppg_head = (s_ppg_head + 1) % HIST_PPG_N;
    if (s_ppg_n < HIST_PPG_N) s_ppg_n++;
    s_p.putBytes("ppg", s_ppg, sizeof(s_ppg));
    s_p.putUShort("ppg_n", s_ppg_n);
    s_p.putUShort("ppg_h", s_ppg_head);
}

template <typename T>
static int ring_read(const T *ring, int cap, uint16_t n, uint16_t head, T *out, int max)
{
    int k = n < max ? n : max;
    int start = (head - k + cap) % cap;    // k bản ghi mới nhất, theo thứ tự cũ -> mới
    for (int i = 0; i < k; i++) out[i] = ring[(start + i) % cap];
    return k;
}

int store_get_ecg(HistEcg *out, int max) { return ring_read(s_ecg, HIST_ECG_N, s_ecg_n, s_ecg_head, out, max); }
int store_get_ppg(HistPpg *out, int max) { return ring_read(s_ppg, HIST_PPG_N, s_ppg_n, s_ppg_head, out, max); }

void store_clear_history()
{
    s_ecg_n = s_ecg_head = s_ppg_n = s_ppg_head = 0;
    s_p.remove("ecg"); s_p.remove("ecg_n"); s_p.remove("ecg_h");
    s_p.remove("ppg"); s_p.remove("ppg_n"); s_p.remove("ppg_h");
}
