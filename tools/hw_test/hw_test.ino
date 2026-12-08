// =====================================================================
//  hw_test.ino – Firmware TEST PHẦN CỨNG đồng hồ ECG/AFib (ESP32-S3 SuperMini)
//  Menu qua Serial 115200. Mỗi test kết thúc bằng dòng "#DONE <lệnh>".
//  Lệnh: i o m e b u k a s h  (gõ h để xem trợ giúp)
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "config.h"

// ---------------------------------------------------------------------
//  Lưu kết quả từng test để in bảng tổng
// ---------------------------------------------------------------------
enum TestState : uint8_t { T_NOT_RUN, T_PASS, T_FAIL, T_CONFIRM };
static const char *stateName(TestState s) {
  switch (s) {
    case T_PASS:    return "PASS";
    case T_FAIL:    return "FAIL";
    case T_CONFIRM: return "CAN XAC NHAN";
    default:        return "chua chay";
  }
}

struct TestResult {
  const char *name;
  TestState state;
  char value[96];
  char hint[160];
};

enum { R_I2C, R_OLED, R_MAX, R_ECG, R_BAT, R_USB, R_BTN, R_COUNT };
static TestResult results[R_COUNT] = {
  {"I2C scan  (i)", T_NOT_RUN, "", ""},
  {"OLED      (o)", T_NOT_RUN, "", ""},
  {"MAX30102  (m)", T_NOT_RUN, "", ""},
  {"AD8232    (e)", T_NOT_RUN, "", ""},
  {"Pin       (b)", T_NOT_RUN, "", ""},
  {"USB det   (u)", T_NOT_RUN, "", ""},
  {"Nut bam   (k)", T_NOT_RUN, "", ""},
};

static void setResult(int idx, TestState st, const char *value, const char *hint = "") {
  results[idx].state = st;
  snprintf(results[idx].value, sizeof(results[idx].value), "%s", value);
  snprintf(results[idx].hint, sizeof(results[idx].hint), "%s", hint);
  Serial.printf("# KET QUA %s: %s | %s\n", results[idx].name, stateName(st), value);
  if (hint[0]) Serial.printf("#   goi y: %s\n", hint);
}

// Cho phép huỷ test dài bằng cách gõ 'q'
static bool abortRequested() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'q' || c == 'Q') return true;
  }
  return false;
}

// ---------------------------------------------------------------------
//  I2C
// ---------------------------------------------------------------------
static bool wireStarted = false;
static Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);

static void i2cBegin() {
  if (wireStarted) return;
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);
  Wire.setTimeOut(50);
  wireStarted = true;
}

static void i2cEnd() {
  if (wireStarted) Wire.end();
  wireStarted = false;
}

static bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// ---------------------------------------------------------------------
//  TEST i: quét I2C
// ---------------------------------------------------------------------
static void testI2C() {
  Serial.println("\n=== TEST I2C (SDA=GPIO8, SCL=GPIO9, 100 kHz) ===");
  i2cEnd();

  // 1) Kiểm tra bus lúc rảnh: bật pull-up nội, nếu vẫn LOW => có gì đó kéo xuống
  pinMode(PIN_I2C_SDA, INPUT_PULLUP);
  pinMode(PIN_I2C_SCL, INPUT_PULLUP);
  delay(5);
  int sda = digitalRead(PIN_I2C_SDA), scl = digitalRead(PIN_I2C_SCL);
  Serial.printf("# Muc ranh (pull-up noi): SDA=%d SCL=%d\n", sda, scl);

  // Nếu SDA kẹt LOW mà SCL HIGH: thử 9 xung SCL để giải phóng slave đang treo
  if (sda == LOW && scl == HIGH) {
    Serial.println("# SDA bi giu LOW -> thu 9 xung SCL de giai phong bus...");
    pinMode(PIN_I2C_SCL, OUTPUT_OPEN_DRAIN);
    for (int k = 0; k < 9; k++) {
      digitalWrite(PIN_I2C_SCL, LOW);  delayMicroseconds(10);
      digitalWrite(PIN_I2C_SCL, HIGH); delayMicroseconds(10);
    }
    pinMode(PIN_I2C_SCL, INPUT_PULLUP);
    delay(2);
    sda = digitalRead(PIN_I2C_SDA);
    scl = digitalRead(PIN_I2C_SCL);
    Serial.printf("# Sau khoi phuc: SDA=%d SCL=%d\n", sda, scl);
  }

  if (sda == LOW || scl == LOW) {
    char v[96];
    snprintf(v, sizeof(v), "bus I2C KET/CHAP: SDA=%d SCL=%d luc ranh", sda, scl);
    setResult(R_I2C, T_FAIL, v,
              "Day dang LOW bi chap GND hoac module treo. Kiem tra moi han GPIO8/9, "
              "chap SDA/SCL voi GND, rut tung module ra de tim thu pham.");
    Serial.println("#DONE i");
    return;
  }

  // 2) Kiểm tra có pull-up NGOÀI không: bật pull-down nội (~45k), pull-up ngoài (vài k) vẫn thắng
  pinMode(PIN_I2C_SDA, INPUT_PULLDOWN);
  pinMode(PIN_I2C_SCL, INPUT_PULLDOWN);
  delay(5);
  int sdaPU = digitalRead(PIN_I2C_SDA), sclPU = digitalRead(PIN_I2C_SCL);
  bool extPullup = (sdaPU == HIGH && sclPU == HIGH);
  Serial.printf("# Pull-up ngoai: SDA=%s SCL=%s\n", sdaPU ? "co" : "KHONG", sclPU ? "co" : "KHONG");

  // 3) Quét địa chỉ
  i2cBegin();
  bool hasOled = false, hasMax = false;
  int found = 0;
  char list[96] = "";
  for (uint8_t a = 1; a < 127; a++) {
    if (i2cPresent(a)) {
      found++;
      Serial.printf("# Tim thay thiet bi tai 0x%02X\n", a);
      char tmp[8];
      snprintf(tmp, sizeof(tmp), "0x%02X ", a);
      strncat(list, tmp, sizeof(list) - strlen(list) - 1);
      if (a == ADDR_OLED) hasOled = true;
      if (a == ADDR_MAX30102) hasMax = true;
    }
  }
  if (found == 0) strcpy(list, "(khong co)");

  char v[96];
  snprintf(v, sizeof(v), "thay: %s| pull-up ngoai: %s", list, extPullup ? "co" : "KHONG");
  if (hasOled && hasMax) {
    setResult(R_I2C, T_PASS, v);
  } else {
    char hint[160];
    if (!hasOled && !hasMax)
      snprintf(hint, sizeof(hint), "Thieu CA 0x3C va 0x57: kiem tra SDA/SCL bi dao, nguon 3.3V/GND cho module, %s",
               extPullup ? "moi han GPIO8/9." : "THIEU pull-up (lap jumper pull-up 3.3V tren MAX30102).");
    else if (!hasOled)
      snprintf(hint, sizeof(hint), "Thieu OLED 0x3C: kiem tra nguon VCC/GND OLED, dia chi OLED (0x3D?), day SDA/SCL toi OLED.");
    else
      snprintf(hint, sizeof(hint), "Thieu MAX30102 0x57: kiem tra jumper pull-up 3.3V, nguon VIN, moi han SDA/SCL tren module MAX.");
    setResult(R_I2C, T_FAIL, v, hint);
  }
  Serial.println("#DONE i");
}

// ---------------------------------------------------------------------
//  TEST o: OLED – vẽ khung + "ECG OK" + đếm giây
// ---------------------------------------------------------------------
static void testOled() {
  Serial.println("\n=== TEST OLED SSD1306 (0x3C) ===");
  i2cBegin();
  if (!i2cPresent(ADDR_OLED)) {
    setResult(R_OLED, T_FAIL, "khong phan hoi tai 0x3C", "Chay lenh i truoc; kiem tra nguon & day OLED.");
    Serial.println("#DONE o");
    return;
  }
  // periphBegin=false: không để thư viện gọi lại Wire.begin() với chân mặc định
  if (!display.begin(SSD1306_SWITCHCAPVCC, ADDR_OLED, false, false)) {
    setResult(R_OLED, T_FAIL, "display.begin() loi (thieu RAM?)", "");
    Serial.println("#DONE o");
    return;
  }
  Serial.printf("# Dang hien thi %d s tren OLED: khung + 'ECG OK' + dem giay. Go q de dung.\n", OLED_TEST_MS / 1000);
  uint32_t t0 = millis();
  int lastSec = -1;
  while (millis() - t0 < OLED_TEST_MS) {
    int sec = (millis() - t0) / 1000;
    if (sec != lastSec) {
      lastSec = sec;
      display.clearDisplay();
      display.drawRect(0, 0, OLED_W, OLED_H, SSD1306_WHITE);
      display.setTextColor(SSD1306_WHITE);
      display.setTextSize(2);
      display.setCursor(28, 12);
      display.print("ECG OK");
      display.setTextSize(1);
      display.setCursor(30, 42);
      display.printf("Giay: %d", sec);
      display.display();
      Serial.printf("# OLED giay %d\n", sec);
    }
    if (abortRequested()) break;
    delay(10);
  }
  setResult(R_OLED, T_CONFIRM, "da ve khung + ECG OK + dem giay",
            "Neu man hinh den: kiem tra VCC/GND, OLED co the la 128x32 hoac SH1106 (khong phai SSD1306).");
  Serial.println("#DONE o");
}

// ---------------------------------------------------------------------
//  TEST m: MAX30102 – đọc thanh ghi trực tiếp (không dùng thư viện)
// ---------------------------------------------------------------------
static bool maxWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ADDR_MAX30102);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool maxRead(uint8_t reg, uint8_t *val) {
  Wire.beginTransmission(ADDR_MAX30102);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)ADDR_MAX30102, (uint8_t)1) != 1) return false;
  *val = Wire.read();
  return true;
}

// Đọc 1 mẫu (RED + IR, mỗi kênh 3 byte, 18 bit) từ FIFO
static bool maxReadSample(uint32_t *red, uint32_t *ir) {
  Wire.beginTransmission(ADDR_MAX30102);
  Wire.write(0x07);  // FIFO_DATA
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)ADDR_MAX30102, (uint8_t)6) != 6) return false;
  uint8_t b[6];
  for (int k = 0; k < 6; k++) b[k] = Wire.read();
  *red = (((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | b[2]) & 0x3FFFF;
  *ir  = (((uint32_t)b[3] << 16) | ((uint32_t)b[4] << 8) | b[5]) & 0x3FFFF;
  return true;
}

static void testMax() {
  Serial.println("\n=== TEST MAX30102 (0x57) ===");
  i2cBegin();
  uint8_t id = 0, rev = 0;
  if (!maxRead(0xFF, &id)) {
    setResult(R_MAX, T_FAIL, "khong phan hoi tai 0x57",
              "Kiem tra jumper pull-up 3.3V, nguon VIN, SDA/SCL bi dao.");
    Serial.println("#DONE m");
    return;
  }
  maxRead(0xFE, &rev);
  Serial.printf("# PART_ID=0x%02X (can 0x15), REV_ID=0x%02X\n", id, rev);
  if (id != MAX30102_PART_ID) {
    char v[96];
    snprintf(v, sizeof(v), "PART_ID sai: 0x%02X", id);
    setResult(R_MAX, T_FAIL, v, "Co the la chip khac/gia (MAX30100 khong co reg 0xFF=0x15).");
    Serial.println("#DONE m");
    return;
  }

  // Reset mềm rồi cấu hình: chế độ SpO2 (RED+IR), 100 sps, trung bình 4 => 25 mẫu/s ra FIFO
  maxWrite(0x09, 0x40);
  uint32_t t = millis();
  uint8_t mode = 0x40;
  while ((mode & 0x40) && millis() - t < 100) { maxRead(0x09, &mode); delay(1); }
  uint8_t dummy;
  maxRead(0x00, &dummy); maxRead(0x01, &dummy);   // xoá cờ ngắt
  maxWrite(0x02, 0x40);   // INT_ENABLE_1: PPG_RDY
  maxWrite(0x03, 0x00);
  maxWrite(0x08, 0x50);   // FIFO_CONFIG: SMP_AVE=4, rollover bật
  maxWrite(0x0A, 0x27);   // SPO2_CONFIG: range 4096nA, 100 sps, PW 411us (18 bit)
  maxWrite(0x0C, 0x24);   // LED1 (đỏ) ~7 mA
  maxWrite(0x0D, 0x24);   // LED2 (IR) ~7 mA
  maxWrite(0x04, 0x00); maxWrite(0x05, 0x00); maxWrite(0x06, 0x00);  // reset con trỏ FIFO
  maxWrite(0x09, 0x03);   // MODE: SpO2 (RED + IR)

  pinMode(PIN_MAX_INT, INPUT_PULLUP);
  Serial.printf("# Doc RED/IR trong %d s - DAT NGON TAY len cam bien. Dinh dang Plotter: red:<>,ir:<>\n",
                MAX_TEST_MS / 1000);

  uint32_t irMin = 0xFFFFFFFF, irMax = 0, redMin = 0xFFFFFFFF, redMax = 0, n = 0, intLow = 0;
  uint32_t t0 = millis(), lastPoll = 0;
  bool i2cErr = false;
  while (millis() - t0 < MAX_TEST_MS) {
    bool intActive = digitalRead(PIN_MAX_INT) == LOW;
    if (intActive || millis() - lastPoll > 100) {
      lastPoll = millis();
      if (intActive) { intLow++; maxRead(0x00, &dummy); }  // đọc status => nhả chân INT
      uint8_t wr = 0, rd = 0;
      if (!maxRead(0x04, &wr) || !maxRead(0x06, &rd)) { i2cErr = true; break; }
      uint8_t cnt = (wr - rd) & 0x1F;
      for (uint8_t k = 0; k < cnt; k++) {
        uint32_t red, ir;
        if (!maxReadSample(&red, &ir)) { i2cErr = true; break; }
        n++;
        if (ir < irMin) irMin = ir;
        if (ir > irMax) irMax = ir;
        if (red < redMin) redMin = red;
        if (red > redMax) redMax = red;
        Serial.printf("red:%lu,ir:%lu\n", (unsigned long)red, (unsigned long)ir);
      }
    }
    if (i2cErr || abortRequested()) break;
    delay(2);
  }
  maxWrite(0x09, 0x80);   // SHDN: tắt LED, tiết kiệm điện
  maxRead(0x00, &dummy);

  float sps = n * 1000.0f / (millis() - t0);
  char v[96];
  snprintf(v, sizeof(v), "ID 0x15 | %lu mau (%.1f sps) | IR %lu..%lu | INT %s",
           (unsigned long)n, sps, (unsigned long)(n ? irMin : 0), (unsigned long)irMax, intLow ? "OK" : "khong thay");
  Serial.printf("# RED %lu..%lu\n", (unsigned long)(n ? redMin : 0), (unsigned long)redMax);
  if (i2cErr || n == 0) {
    setResult(R_MAX, T_FAIL, v, "Doc FIFO loi/khong co mau: bus I2C chap chon, nguon module yeu.");
  } else {
    char hint[160];
    snprintf(hint, sizeof(hint), "%s%s",
             irMax > MAX_FINGER_IR ? "Co ngon tay (IR max > 50000). " : "IR chua vuot 50000: dat ngon tay roi chay lai m. ",
             intLow ? "" : "Chan INT (GPIO7) khong xuong LOW: kiem tra moi han INT.");
    setResult(R_MAX, T_CONFIRM, v, hint);
  }
  Serial.println("#DONE m");
}

// ---------------------------------------------------------------------
//  TEST e: AD8232 – lấy mẫu 300 Hz bằng timer phần cứng
//  ISR chỉ báo (notify) cho task; analogRead làm trong task (không làm trong ISR).
// ---------------------------------------------------------------------
static const uint32_t ECG_N = (uint32_t)ECG_FS_HZ * ECG_TEST_MS / 1000;
static uint16_t ecgBuf[ECG_N];
static hw_timer_t *ecgTimer = nullptr;
static volatile TaskHandle_t ecgTaskHandle = nullptr;

static void IRAM_ATTR onEcgTimer() {
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(ecgTaskHandle, &woken);
  if (woken) portYIELD_FROM_ISR();
}

static void testEcg() {
  Serial.println("\n=== TEST AD8232 (OUT=GPIO4, LO+=12, LO-=13, SDN=6) ===");
  pinMode(PIN_LO_PLUS, INPUT);
  pinMode(PIN_LO_MINUS, INPUT);
  pinMode(PIN_ECG_SDN, OUTPUT);
  digitalWrite(PIN_ECG_SDN, HIGH);          // bật AD8232
  analogSetPinAttenuation(PIN_ECG_OUT, ADC_11db);
  delay(ECG_SETTLE_MS);
  Serial.printf("# LO+=%d LO-=%d (0 = dien cuc tiep xuc tot)\n",
                digitalRead(PIN_LO_PLUS), digitalRead(PIN_LO_MINUS));
  Serial.printf("# Lay mau %d Hz trong %d s. Dinh dang Plotter: ecg:<mV>. Go q de dung.\n",
                ECG_FS_HZ, ECG_TEST_MS / 1000);

  ecgTaskHandle = xTaskGetCurrentTaskHandle();
  ulTaskNotifyTake(pdTRUE, 0);              // xoá thông báo cũ
  ecgTimer = timerBegin(1000000);           // timer 1 MHz
  timerAttachInterrupt(ecgTimer, &onEcgTimer);
  timerAlarm(ecgTimer, 1000000 / ECG_FS_HZ, true, 0);

  uint32_t n = 0, missed = 0, loCount = 0, timeouts = 0;
  uint16_t loPlusSec[10] = {0}, loMinusSec[10] = {0};
  uint32_t tFirst = 0, tLast = 0;
  bool aborted = false;
  while (n < ECG_N) {
    uint32_t pending = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    if (pending == 0) { if (++timeouts > 5) break; continue; }
    if (pending > 1) missed += pending - 1;  // lỡ nhịp lấy mẫu
    uint32_t now = micros();
    uint16_t mv = analogReadMilliVolts(PIN_ECG_OUT);
    int lp = digitalRead(PIN_LO_PLUS), lm = digitalRead(PIN_LO_MINUS);
    bool lo = lp || lm;
    if (n == 0) tFirst = now;
    tLast = now;
    // Thống kê lead-off theo từng giây để biết điện cực nào hở
    uint32_t sec = n / ECG_FS_HZ;
    if (sec < 10) { loPlusSec[sec] += lp; loMinusSec[sec] += lm; }
    ecgBuf[n++] = mv;
    if (lo) loCount++;
    Serial.printf("ecg:%u\n", mv);
    if ((n & 31) == 0 && abortRequested()) { aborted = true; break; }
  }
  timerEnd(ecgTimer);
  ecgTimer = nullptr;
  int loPlusEnd = digitalRead(PIN_LO_PLUS), loMinusEnd = digitalRead(PIN_LO_MINUS);
  digitalWrite(PIN_ECG_SDN, LOW);           // tắt AD8232 sau test

  if (n < 10) {
    setResult(R_ECG, T_FAIL, "timer khong chay / khong lay duoc mau", "");
    Serial.println("#DONE e");
    return;
  }

  // ----- Thống kê -----
  uint32_t mn = 0xFFFF, mx = 0;
  uint64_t sum = 0;
  for (uint32_t k = 0; k < n; k++) {
    if (ecgBuf[k] < mn) mn = ecgBuf[k];
    if (ecgBuf[k] > mx) mx = ecgBuf[k];
    sum += ecgBuf[k];
  }
  float mean = (float)sum / n;
  float fs = (n - 1) * 1e6f / (float)(tLast - tFirst);
  float fsErr = fabsf(fs - ECG_FS_HZ) * 100.0f / ECG_FS_HZ;
  float loPct = loCount * 100.0f / n;

  // Đếm đỉnh R thô: chọn cực tính có độ lệch lớn hơn, ngưỡng 60%, chống lặp 250 ms
  float devPos = mx - mean, devNeg = mean - mn;
  bool positive = devPos >= devNeg;
  float thr = 0.6f * (positive ? devPos : devNeg);
  uint32_t refractory = ECG_FS_HZ / 4, lastPeak = 0, peaks = 0;
  bool above = false;
  for (uint32_t k = 0; k < n; k++) {
    float d = positive ? (ecgBuf[k] - mean) : (mean - ecgBuf[k]);
    if (!above && d > thr && (peaks == 0 || k - lastPeak > refractory)) {
      above = true; peaks++; lastPeak = k;
    } else if (above && d < thr * 0.5f) {
      above = false;
    }
  }
  float durS = (tLast - tFirst) / 1e6f;
  float bpm = durS > 0 ? peaks * 60.0f / durS : 0;

  Serial.printf("# So mau=%lu | lo nhip=%lu | timeout=%lu | fs do duoc=%.2f Hz (sai %.3f%%)\n",
                (unsigned long)n, (unsigned long)missed, (unsigned long)timeouts, fs, fsErr);
  Serial.printf("# min=%lu mV max=%lu mV TB=%.0f mV dinh-dinh=%lu mV\n",
                (unsigned long)mn, (unsigned long)mx, mean, (unsigned long)(mx - mn));
  Serial.printf("# Lead-off: %.1f%% mau | LO+=%d LO-=%d luc ket thuc\n", loPct, loPlusEnd, loMinusEnd);
  Serial.println("# Theo tung giay (so mau /300 co LO=1):  giay | LO+ | LO- | ray tren(>3100mV)");
  for (uint32_t s = 0; s < 10 && s * ECG_FS_HZ < n; s++) {
    uint32_t rail = 0;
    for (uint32_t k = s * ECG_FS_HZ; k < (s + 1) * ECG_FS_HZ && k < n; k++) if (ecgBuf[k] > 3100) rail++;
    Serial.printf("#   %2lu | %3u | %3u | %3lu\n", (unsigned long)s, loPlusSec[s], loMinusSec[s], (unsigned long)rail);
  }
  Serial.printf("# Dinh R (uoc luong, cuc tinh %s): %lu dinh -> ~%.0f bpm\n",
                positive ? "duong" : "am", (unsigned long)peaks, bpm);

  char v[96];
  snprintf(v, sizeof(v), "fs=%.2fHz(sai %.2f%%) %lu..%lumV TB%.0f LO %.0f%% ~%.0fbpm",
           fs, fsErr, (unsigned long)mn, (unsigned long)mx, mean, loPct, bpm);
  bool saturated = (mn < ECG_RAIL_LOW_MV) || (mx > ECG_RAIL_HIGH_MV);

  if (aborted) {
    setResult(R_ECG, T_FAIL, v, "Bi huy giua chung (q).");
  } else if (fsErr >= 1.0f || missed > 0) {
    setResult(R_ECG, T_FAIL, v, "Tan so lay mau sai/lo nhip: Serial bi nghen? Thu lai voi cua so Serial dang mo.");
  } else if (loPct > 5.0f) {
    setResult(R_ECG, T_FAIL, v,
              "Dien cuc ho (LO=1): dan du 3 dien cuc (RA, LA, RL), kiem tra day/jack dien cuc, moi han LO+/LO- (GPIO12/13).");
  } else if (saturated) {
    setResult(R_ECG, T_FAIL, v,
              "Tin hieu cham ray (bao hoa): dien cuc tiep xuc kem hoac nhieu 50Hz; ngoi yen, rut sac laptop, thu lai.");
  } else if (mx - mn < ECG_MIN_P2P_MV) {
    setResult(R_ECG, T_FAIL, v,
              "Tin hieu phang: kiem tra SDN (GPIO6) co len HIGH, nguon 3.3V cho AD8232, moi han OUTPUT->GPIO4.");
  } else {
    setResult(R_ECG, T_CONFIRM, v, "Tu dong dat. Can xem do thi xac nhan song R ro rang.");
  }
  Serial.println("#DONE e");
}

// ---------------------------------------------------------------------
//  TEST b: điện áp pin
// ---------------------------------------------------------------------
static void testBattery() {
  Serial.println("\n=== TEST PIN (GPIO5, phan ap 1/2) ===");
  analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
  analogReadMilliVolts(PIN_BAT_ADC);  // bỏ mẫu đầu
  uint32_t sum = 0;
  for (int k = 0; k < BAT_SAMPLES; k++) {
    sum += analogReadMilliVolts(PIN_BAT_ADC);
    delayMicroseconds(500);
  }
  float vPin = sum / (float)BAT_SAMPLES / 1000.0f;
  float vBat = vPin * BAT_DIVIDER;
  char v[96];
  snprintf(v, sizeof(v), "V_do=%.3f V -> V_pin=%.2f V", vPin, vBat);
  if (vBat < BAT_ABSENT_V) {
    setResult(R_BAT, T_FAIL, v, "Chua gan pin / cong tac OFF (hoac dut cau phan ap toi GPIO5).");
  } else if (vBat < BAT_MIN_OK_V) {
    setResult(R_BAT, T_FAIL, v, "Pin yeu (<3.3V) hoac sai ti le phan ap (kiem tra 2 dien tro 100k).");
  } else if (vBat > BAT_MAX_OK_V) {
    setResult(R_BAT, T_FAIL, v, "Qua 4.25V: sai dien tro phan ap, hoac lay ap truoc mach sac (5V).");
  } else {
    setResult(R_BAT, T_PASS, v);
  }
  Serial.println("#DONE b");
}

// ---------------------------------------------------------------------
//  TEST u: phát hiện USB (GPIO10)
// ---------------------------------------------------------------------
static void testUsb() {
  Serial.println("\n=== TEST PHAT HIEN USB (GPIO10) ===");
  pinMode(PIN_USB_DET, INPUT);
  delay(2);
  int highs = 0;
  for (int k = 0; k < 10; k++) { highs += digitalRead(PIN_USB_DET); delay(1); }
  uint32_t mv = analogReadMilliVolts(PIN_USB_DET);  // GPIO10 là ADC1_CH9
  pinMode(PIN_USB_DET, INPUT);                       // trả lại chế độ digital
  char v[96];
  snprintf(v, sizeof(v), "GPIO10=%s (%d/10 HIGH), ~%lu mV", highs >= 8 ? "HIGH" : "LOW", highs, (unsigned long)mv);
  // Đang test qua cáp USB nên phải thấy HIGH (~2.5 V)
  if (highs >= 8) setResult(R_USB, T_PASS, v);
  else setResult(R_USB, T_FAIL, v,
                 "Dang cam USB ma doc LOW: kiem tra dien tro 100k tu 5V(VBUS), moi han GPIO10, dien tro xuong GND.");
  Serial.println("#DONE u");
}

// ---------------------------------------------------------------------
//  TEST k: nút bấm GPIO11 – đếm số lần nhấn trong 10 s, chống dội 30 ms
// ---------------------------------------------------------------------
static void testButton() {
  Serial.println("\n=== TEST NUT BAM (GPIO11) ===");
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  delay(5);
  int stable = digitalRead(PIN_BUTTON), lastRaw = stable;
  if (stable == LOW) Serial.println("# CANH BAO: nut dang o muc LOW ngay khi bat dau (dang giu nut hoac bi chap GND?)");
  Serial.printf("# Hay NHAN nut nhieu lan trong %d s (nho so lan da nhan).\n", BTN_TEST_MS / 1000);
  uint32_t t0 = millis(), lastChange = millis(), presses = 0, lowMs = 0, lastTick = millis();
  int lastSecShown = -1;
  while (millis() - t0 < BTN_TEST_MS) {
    int raw = digitalRead(PIN_BUTTON);
    uint32_t now = millis();
    if (raw != lastRaw) { lastRaw = raw; lastChange = now; }
    if (now - lastChange >= BTN_DEBOUNCE_MS && raw != stable) {
      stable = raw;
      if (stable == LOW) {
        presses++;
        Serial.printf("# Nhan lan %lu (t=%.1f s)\n", (unsigned long)presses, (now - t0) / 1000.0f);
      }
    }
    if (stable == LOW) lowMs += now - lastTick;
    lastTick = now;
    int sec = (now - t0) / 1000;
    if (sec != lastSecShown && sec % 2 == 0) { lastSecShown = sec; Serial.printf("# ... con %d s\n", BTN_TEST_MS / 1000 - sec); }
    if (abortRequested()) break;
    delay(1);
  }
  char v[96];
  snprintf(v, sizeof(v), "dem duoc %lu lan nhan trong %d s", (unsigned long)presses, BTN_TEST_MS / 1000);
  if (presses == 0 && lowMs > BTN_TEST_MS * 9 / 10)
    setResult(R_BTN, T_FAIL, v, "GPIO11 luon LOW: nut bi chap GND / ket.");
  else if (presses == 0)
    setResult(R_BTN, T_FAIL, v, "Khong nhan duoc lan nao: kiem tra moi han nut, chan nut noi GPIO11 va GND.");
  else
    setResult(R_BTN, T_CONFIRM, v, "So sanh voi so lan ban thuc su nhan.");
  Serial.println("#DONE k");
}

// ---------------------------------------------------------------------
//  Bảng tổng & trợ giúp
// ---------------------------------------------------------------------
static void printSummary() {
  Serial.println("\n================== BANG TONG KET ==================");
  for (int k = 0; k < R_COUNT; k++) {
    Serial.printf("%-15s | %-12s | %s\n", results[k].name, stateName(results[k].state), results[k].value);
    if (results[k].state == T_FAIL && results[k].hint[0])
      Serial.printf("%-15s |              -> %s\n", "", results[k].hint);
  }
  Serial.println("===================================================");
}

static void printHelp() {
  Serial.println("\nLenh: i=quet I2C  o=OLED  m=MAX30102  e=AD8232 ECG  b=pin  u=USB det  k=nut bam");
  Serial.println("      a=chay i,m,b,u + bang tong   s=bang tong   h=tro giup   q=huy test dang chay");
}

static void printBanner() {
  Serial.println("\n#####################################################");
  Serial.println("#  ECG/AFib Watch - FIRMWARE TEST PHAN CUNG          #");
  Serial.println("#  ESP32-S3 SuperMini (4MB QIO flash, 2MB QSPI PSRAM)#");
  Serial.println("#####################################################");
  Serial.printf("Chip: %s rev %d, CPU %lu MHz, flash %lu MB, PSRAM %lu KB\n",
                ESP.getChipModel(), ESP.getChipRevision(), (unsigned long)ESP.getCpuFreqMHz(),
                (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)), (unsigned long)(ESP.getPsramSize() / 1024));
  Serial.println("Gan chan:");
  Serial.println("  GPIO4  AD8232 OUTPUT (ADC1)     GPIO5  Pin /2 (ADC1)");
  Serial.println("  GPIO12 AD8232 LO+               GPIO13 AD8232 LO-");
  Serial.println("  GPIO6  AD8232 SDN (LOW=tat)     GPIO7  MAX30102 INT");
  Serial.println("  GPIO8  I2C SDA                  GPIO9  I2C SCL");
  Serial.println("  GPIO10 Phat hien USB            GPIO11 Nut bam (pull-up)");
  printHelp();
  Serial.println("#READY");
}

// ---------------------------------------------------------------------
void setup() {
  // HWCDC: không chặn khi máy tính chưa mở cổng (tránh kẹt USB lúc vừa cấp điện)
  Serial.setTxTimeoutMs(0);
  Serial.begin(SERIAL_BAUD);

  // Trạng thái an toàn ban đầu
  pinMode(PIN_ECG_SDN, OUTPUT);
  digitalWrite(PIN_ECG_SDN, LOW);
  pinMode(PIN_LO_PLUS, INPUT);
  pinMode(PIN_LO_MINUS, INPUT);
  pinMode(PIN_MAX_INT, INPUT_PULLUP);
  pinMode(PIN_USB_DET, INPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  analogReadResolution(12);
#ifdef LED_BUILTIN
  pinMode(LED_BUILTIN, OUTPUT);
#endif
  printBanner();
}

void loop() {
  // Nhịp tim LED: báo firmware còn sống
  static uint32_t lastBlink = 0;
  static bool led = false;
  if (millis() - lastBlink > 500) {
    lastBlink = millis();
    led = !led;
#ifdef RGB_BUILTIN
    rgbLedWrite(RGB_BUILTIN, 0, led ? 40 : 0, 0);   // nháy XANH LÁ = firmware đang chạy
#endif
  }

  if (!Serial.available()) { delay(5); return; }
  char c = Serial.read();
  switch (c) {
    case 'i': testI2C(); break;
    case 'o': testOled(); break;
    case 'm': testMax(); break;
    case 'e': testEcg(); break;
    case 'b': testBattery(); break;
    case 'u': testUsb(); break;
    case 'k': testButton(); break;
    case 'a':
      testI2C(); testMax(); testBattery(); testUsb();
      printSummary();
      Serial.println("#DONE a");
      break;
    case 's': printSummary(); Serial.println("#DONE s"); break;
    case 'h': case '?': printHelp(); Serial.println("#DONE h"); break;
    case 'r': printBanner(); break;
    default: break;  // bỏ qua \r \n và ký tự lạ
  }
}
