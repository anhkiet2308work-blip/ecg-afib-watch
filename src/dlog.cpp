// dlog.cpp – xem dlog.h
#include "dlog.h"
#include <LittleFS.h>
#include <esp_system.h>
#include <esp_log.h>
#include <esp_core_dump.h>
#include <time.h>
#include "config.h"

// Bộ đệm RAM đặt ở RTC_NOINIT (RAM RTC, không bị xoá khi reset mềm/panic/watchdog; .noinit thường bị ghi đè 1 phần – đã thử) -> sau crash vẫn
// cứu được các dòng chưa kịp xả xuống flash. Mất điện / ngủ sâu thì nội dung vô nghĩa -> bỏ.
#define DLOG_KEEP_MAGIC 0x444C4F47u
static RTC_NOINIT_ATTR char s_ram[DLOG_RAM_BYTES];
static RTC_NOINIT_ATTR size_t s_ram_n;
static RTC_NOINIT_ATTR uint32_t s_keep_magic;
static RTC_NOINIT_ATTR char s_crumb[32];       // "dấu vết": việc đang làm gần nhất (xem dlog_crumb)
static bool s_fs = false;
static uint32_t s_last_flush = 0;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_prev_vprintf = nullptr;

// Thêm 1 dòng vào bộ đệm RAM (an toàn từ mọi task, không đụng flash)
static void ram_append(const char *line, size_t n)
{
    portENTER_CRITICAL(&s_mux);
    if (s_ram_n + n > sizeof(s_ram)) {
        // đầy: bỏ nửa cũ của bộ đệm (vẫn giữ được phần mới nhất)
        size_t drop = sizeof(s_ram) / 2;
        memmove(s_ram, s_ram + drop, s_ram_n - drop);
        s_ram_n -= drop;
        if (n > sizeof(s_ram) - s_ram_n) n = sizeof(s_ram) - s_ram_n;
    }
    memcpy(s_ram + s_ram_n, line, n);
    s_ram_n += n;
    portEXIT_CRITICAL(&s_mux);
}

static size_t stamp(char *b, size_t len)
{
    time_t now = time(nullptr);
    if (now > 1700000000) {
        struct tm t; localtime_r(&now, &t);
        return strftime(b, len, "%m-%d %H:%M:%S ", &t);
    }
    return snprintf(b, len, "+%lu.%03lus ", (unsigned long)(millis() / 1000), (unsigned long)(millis() % 1000));
}

void dlog(const char *fmt, ...)
{
    char line[DLOG_LINE_MAX];
    size_t n = stamp(line, sizeof(line));
    va_list ap; va_start(ap, fmt);
    int k = vsnprintf(line + n, sizeof(line) - n - 1, fmt, ap);
    va_end(ap);
    if (k < 0) return;
    n += (size_t)k < sizeof(line) - n - 1 ? (size_t)k : sizeof(line) - n - 2;
    line[n++] = '\n';
    ram_append(line, n);
}

// Bắt log của ESP-IDF (log_e, ESP_LOGE...) – vẫn in ra Serial như cũ
static int idf_vprintf(const char *fmt, va_list ap)
{
    va_list ap2; va_copy(ap2, ap);
    char line[DLOG_LINE_MAX];
    size_t n = stamp(line, sizeof(line));
    memcpy(line + n, "[sys] ", 6); n += 6;
    int k = vsnprintf(line + n, sizeof(line) - n, fmt, ap2);
    va_end(ap2);
    if (k > 0) {
        n += (size_t)k < sizeof(line) - n ? (size_t)k : sizeof(line) - n - 1;
        if (line[n - 1] != '\n') {
            if (n < sizeof(line)) line[n++] = '\n';
            else line[n - 1] = '\n';
        }
        ram_append(line, n);
    }
    return s_prev_vprintf ? s_prev_vprintf(fmt, ap) : 0;
}

static const char *reset_text(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:   return "bat nguon";
        case ESP_RST_SW:        return "khoi dong lai (phan mem)";
        case ESP_RST_PANIC:     return "CRASH (panic)";
        case ESP_RST_INT_WDT:   return "CRASH (interrupt watchdog)";
        case ESP_RST_TASK_WDT:  return "CRASH (task watchdog)";
        case ESP_RST_WDT:       return "CRASH (watchdog)";
        case ESP_RST_DEEPSLEEP: return "thuc tu ngu sau";
        case ESP_RST_BROWNOUT:  return "SUT AP (brownout)";
        case ESP_RST_EXT:       return "nut RST";
        case ESP_RST_USB:       return "USB reset";
        default:                return "khac";
    }
}

// Nếu lần trước crash: ghi tóm tắt (task, PC, backtrace) rồi xoá core dump.
// Giải mã địa chỉ: xtensa-esp32s3-elf-addr2line -pfiaC -e firmware.elf <địa chỉ...> (xem docs/debug_logs.md)
static void log_coredump()
{
    if (esp_core_dump_image_check() != ESP_OK) return;
    static esp_core_dump_summary_t sum;
    if (esp_core_dump_get_summary(&sum) == ESP_OK) {
        char bt[200]; size_t n = 0;
        for (uint32_t i = 0; i < sum.exc_bt_info.depth && i < 16 && n < sizeof(bt) - 12; i++)
            n += snprintf(bt + n, sizeof(bt) - n, " 0x%08lx", (unsigned long)sum.exc_bt_info.bt[i]);
        bt[n] = 0;
        dlog("COREDUMP task=%s pc=0x%08lx cause=%lu bt:%s%s", sum.exc_task, (unsigned long)sum.exc_pc,
             (unsigned long)sum.ex_info.exc_cause, bt, sum.exc_bt_info.corrupted ? " (hong)" : "");
    } else {
        dlog("COREDUMP co nhung khong doc duoc tom tat");
    }
    esp_core_dump_image_erase();
}

void dlog_init()
{
    s_fs = LittleFS.begin(true, "/lfs", 5, "spiffs");   // lần đầu tự format
    s_prev_vprintf = esp_log_set_vprintf(idf_vprintf);
    esp_reset_reason_t rr = esp_reset_reason();
    bool crash = rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT ||
                 rr == ESP_RST_BROWNOUT;
    // Giữ lại bộ đệm chưa xả nếu reset mềm (crash, nút RST, reset phần mềm/USB) và bộ đệm còn hợp lệ
    bool keep = s_keep_magic == DLOG_KEEP_MAGIC && s_ram_n <= sizeof(s_ram) && rr != ESP_RST_POWERON &&
                rr != ESP_RST_DEEPSLEEP;
    if (!keep) { s_ram_n = 0; s_crumb[0] = 0; }
    else if (s_ram_n) { s_ram[s_ram_n - 1] = '\n'; }   // dòng dở dang (nếu có) kết thúc tại đây
    s_crumb[sizeof(s_crumb) - 1] = 0;
    char crumb[sizeof(s_crumb)];
    memcpy(crumb, s_crumb, sizeof(crumb));
    s_crumb[0] = 0;
    s_keep_magic = DLOG_KEEP_MAGIC;
    if (crash) dlog("CRASH dang lam: %s", (keep && crumb[0]) ? crumb : "?");
    if (rr != ESP_RST_DEEPSLEEP)    // thức dậy định kỳ thì không ghi dòng khởi động (đỡ rác log)
        dlog("BOOT fw=%s reset=%s heap=%lu psram=%lu fs=%d", FW_VERSION, reset_text(rr),
             (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getFreePsram(), s_fs);
    log_coredump();
    if (rr != ESP_RST_DEEPSLEEP && rr != ESP_RST_POWERON && rr != ESP_RST_SW && rr != ESP_RST_EXT &&
        rr != ESP_RST_USB)
        dlog_flush();   // reset bất thường: ghi ngay
}

void dlog_crumb(const char *what)
{
    strncpy(s_crumb, what, sizeof(s_crumb) - 1);
    s_crumb[sizeof(s_crumb) - 1] = 0;
}

void dlog_flush()
{
    s_last_flush = millis();
    if (!s_fs || s_ram_n == 0) return;
    static char tmp[DLOG_RAM_BYTES];
    portENTER_CRITICAL(&s_mux);
    size_t n = s_ram_n;
    memcpy(tmp, s_ram, n);
    s_ram_n = 0;
    portEXIT_CRITICAL(&s_mux);

    File f = LittleFS.open(DLOG_FILE, "a");
    if (!f) return;
    f.write((const uint8_t *)tmp, n);
    size_t sz = f.size();
    f.close();
    if (sz > DLOG_FILE_MAX) {         // xoay vòng: giữ 1 file cũ
        LittleFS.remove(DLOG_FILE_OLD);
        LittleFS.rename(DLOG_FILE, DLOG_FILE_OLD);
    }
}

void dlog_poll()
{
    if (s_ram_n && millis() - s_last_flush > DLOG_FLUSH_MS) dlog_flush();
}

void dlog_clear()
{
    portENTER_CRITICAL(&s_mux);
    s_ram_n = 0;
    portEXIT_CRITICAL(&s_mux);
    if (s_fs) { LittleFS.remove(DLOG_FILE); LittleFS.remove(DLOG_FILE_OLD); }
    dlog("LOG da xoa");
}

static void dump_file(const char *path, void (*sink)(const uint8_t *, size_t, void *), void *ctx)
{
    if (!LittleFS.exists(path)) return;
    File f = LittleFS.open(path, "r");
    if (!f) return;
    static uint8_t b[512];
    while (f.available()) {
        int n = f.read(b, sizeof(b));
        if (n <= 0) break;
        sink(b, n, ctx);
    }
    f.close();
}

void dlog_dump(void (*sink)(const uint8_t *, size_t, void *), void *ctx)
{
    dlog_flush();                     // để phần mới nhất cũng nằm trong file
    if (!s_fs) { sink((const uint8_t *)"(khong co LittleFS)\n", 20, ctx); return; }
    dump_file(DLOG_FILE_OLD, sink, ctx);
    dump_file(DLOG_FILE, sink, ctx);
}

size_t dlog_size()
{
    if (!s_fs) return 0;
    size_t s = 0;
    for (const char *p : {DLOG_FILE_OLD, DLOG_FILE}) {
        if (!LittleFS.exists(p)) continue;
        File f = LittleFS.open(p, "r");
        if (f) { s += f.size(); f.close(); }
    }
    return s + s_ram_n;
}
