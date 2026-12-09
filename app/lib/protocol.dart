// Giao thức BLE với đồng hồ – PHẢI khớp src/ble_srv.h (firmware 0.5.0)
import 'dart:typed_data';

import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';

const String kDeviceName = 'ECG-AFib-Watch';
final Uuid kSvc = Uuid.parse('8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kEcg = Uuid.parse('8d1c0002-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kResult = Uuid.parse('8d1c0003-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kCmd = Uuid.parse('8d1c0004-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kStatus = Uuid.parse('8d1c0005-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kHist = Uuid.parse('8d1c0006-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kWifi = Uuid.parse('8d1c0007-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kLog = Uuid.parse('8d1c0008-6b0e-4f4a-9a3c-2a6e5f7c1e01');
final Uuid kBatSvc = Uuid.parse('180f');
final Uuid kBat = Uuid.parse('2a19');
final Uuid kHrSvc = Uuid.parse('180d');
final Uuid kHr = Uuid.parse('2a37');

const int kFs = 300; // Hz
const int kNSamples = 9000; // 30 s

// Lệnh (byte đầu trên đặc tính 0004)
class Cmd {
  static const measure = 0x01;
  static const setTime = 0x04;
  static const portal = 0x05;
  static const ota = 0x07;
  static const history = 0x08;
  static const historyClear = 0x09;
  static const ppgNow = 0x0A;
  static const wifiForget = 0x0B;
  static const log = 0x0C;
  static const logClear = 0x0D;
  static const simulate = 0x0E;
}

/// Bản ghi giả lập có sẵn trong firmware – PHẢI khớp thứ tự src/sim_signals.cpp (tools/make_sim.py)
class SimInfo {
  final String name;
  final String record;
  final int expected;
  const SimInfo(this.name, this.record, this.expected);
}

const List<SimInfo> kSims = [
  SimInfo('Bình thường', 'A07916', 0),
  SimInfo('Rung nhĩ', 'A04697', 1),
  SimInfo('Rung nhĩ', 'A06676', 1),
  SimInfo('Nhịp khác', 'A05300', 2),
  SimInfo('Nhiễu', 'A00537', 3),
];

/// Nhãn kết quả. KHÔNG dùng chữ "chẩn đoán" – đây không phải thiết bị y tế.
const List<String> kLabelText = [
  'Bình thường',
  'Nghi rung nhĩ – nên đi khám',
  'Nhịp bất thường khác',
  'Đo lại – tín hiệu nhiễu',
];
const List<String> kLabelShort = ['Bình thường', 'Nghi rung nhĩ', 'Nhịp khác', 'Đo lại'];

const List<String> kFeatureNames = [
  'Nhịp tim (bpm)', 'RR trung bình (s)', 'SDNN (s)', 'RMSSD (s)', 'pNN50', 'CV',
  'Shannon', 'SampEn', 'MAD (s)', '|ΔRR|>15%', 'Số nhịp', 'SQI'
];

/// Gói kết quả 0003 (BleResultPacket, little-endian, 76 byte)
class WatchResult {
  final int label;
  final int nR;
  final int quality;
  final List<double> proba;
  final List<double> features;
  final int tModelUs;
  WatchResult(this.label, this.nR, this.quality, this.proba, this.features, this.tModelUs);

  double get hr => features[0];
  double get pAf => proba[1];

  static WatchResult? parse(List<int> raw) {
    if (raw.length < 76) return null;
    final b = ByteData.sublistView(Uint8List.fromList(raw));
    final proba = List<double>.generate(4, (i) => b.getFloat32(8 + 4 * i, Endian.little));
    final feats = List<double>.generate(12, (i) => b.getFloat32(24 + 4 * i, Endian.little));
    return WatchResult(b.getUint8(1), b.getUint16(2, Endian.little), b.getUint32(4, Endian.little), proba,
        feats, b.getUint32(72, Endian.little));
  }
}

/// Bản ghi lịch sử từ đồng hồ (0006)
class HistEcg {
  final int t, label, hr, nR, quality;
  final double pAf;
  HistEcg(this.t, this.label, this.hr, this.nR, this.pAf, this.quality);
}

class HistPpg {
  final int t, hr, flags;
  final double cv;
  HistPpg(this.t, this.hr, this.flags, this.cv);
  bool get ok => flags & 1 != 0;
  bool get finger => flags & 2 != 0;
  bool get alert => flags & 4 != 0;
}

/// Giờ trên đồng hồ là "giờ địa phương tính như UTC" (firmware không có múi giờ):
/// gửi epoch + độ lệch múi giờ, đọc về thì hiểu như giờ địa phương.
int localEpochNow() {
  final now = DateTime.now();
  return now.millisecondsSinceEpoch ~/ 1000 + now.timeZoneOffset.inSeconds;
}

DateTime? watchTimeToLocal(int t) {
  if (t < 1700000000) return null; // đồng hồ chưa đồng bộ giờ
  final u = DateTime.fromMillisecondsSinceEpoch(t * 1000, isUtc: true);
  return DateTime(u.year, u.month, u.day, u.hour, u.minute, u.second);
}
