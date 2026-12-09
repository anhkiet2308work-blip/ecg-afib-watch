// Kiểm tra phần không cần Bluetooth: giải mã gói BLE + bộ lọc
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:ecg_watch/ecg_filter.dart';
import 'package:ecg_watch/protocol.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('Giải mã gói kết quả 76 byte (khớp BleResultPacket trong firmware)', () {
    final b = ByteData(76);
    b.setUint8(0, 1);
    b.setUint8(1, 1); // AF
    b.setUint16(2, 58, Endian.little);
    b.setUint32(4, 0, Endian.little);
    for (int i = 0; i < 4; i++) {
      b.setFloat32(8 + 4 * i, [0.0, 0.99, 0.01, 0.0][i], Endian.little);
    }
    b.setFloat32(24, 116.2, Endian.little); // HR
    b.setUint32(72, 784, Endian.little);
    final r = WatchResult.parse(b.buffer.asUint8List())!;
    expect(r.label, 1);
    expect(r.nR, 58);
    expect(r.pAf, closeTo(0.99, 1e-6));
    expect(r.hr, closeTo(116.2, 1e-4));
    expect(r.tModelUs, 784);
    expect(kLabelText[r.label], 'Nghi rung nhĩ – nên đi khám');
  });

  test('Bộ lọc: chặn DC và nhiễu 50 Hz', () {
    final f = EcgFilter();
    // 1500 mV DC + 50 Hz biên độ 100 -> sau 5 s phải gần 0
    double maxAbs = 0;
    for (int i = 0; i < 300 * 8; i++) {
      final x = 1500 + 100 * math.sin(2 * math.pi * 50 * i / 300);
      final y = f.step(x);
      if (i > 300 * 5 && y.abs() > maxAbs) maxAbs = y.abs();
    }
    expect(maxAbs, lessThan(5));
  });

  test('Không có chữ "chẩn đoán" trong nhãn', () {
    for (final s in [...kLabelText, ...kLabelShort]) {
      expect(s.toLowerCase().contains('chẩn đoán'), isFalse);
    }
  });
}
