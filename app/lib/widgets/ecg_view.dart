// Vẽ sóng ECG (đã lọc) trên lưới kiểu giấy ECG: ô nhỏ 0.04 s, ô lớn 0.2 s.
import 'package:flutter/material.dart';

import '../protocol.dart';

class EcgView extends StatelessWidget {
  final List<double> y; // tín hiệu đã lọc
  final double seconds; // độ rộng cửa sổ hiển thị
  final bool follow; // true: hiện đoạn cuối (sóng chạy); false: từ đầu
  final int offset; // mẫu bắt đầu khi follow = false
  final double height;
  const EcgView({super.key, required this.y, this.seconds = 5, this.follow = true, this.offset = 0, this.height = 180});

  @override
  Widget build(BuildContext context) {
    final dark = Theme.of(context).brightness == Brightness.dark;
    return SizedBox(
      height: height,
      width: double.infinity,
      child: ClipRRect(
        borderRadius: BorderRadius.circular(8),
        child: CustomPaint(painter: _EcgPainter(y, seconds, follow, offset, dark)),
      ),
    );
  }
}

class _EcgPainter extends CustomPainter {
  final List<double> y;
  final double seconds;
  final bool follow;
  final int offset;
  final bool dark;
  _EcgPainter(this.y, this.seconds, this.follow, this.offset, this.dark);

  @override
  void paint(Canvas c, Size s) {
    c.drawRect(Offset.zero & s, Paint()..color = dark ? const Color(0xFF1E1416) : const Color(0xFFFFF7F7));
    final small = Paint()
      ..color = (dark ? Colors.red.shade900 : Colors.red.shade100)
      ..strokeWidth = 0.5;
    final big = Paint()
      ..color = (dark ? Colors.red.shade700 : Colors.red.shade200)
      ..strokeWidth = 1;
    final pxPerS = s.width / seconds;
    for (int i = 0; i * 0.04 <= seconds; i++) {
      final x = i * 0.04 * pxPerS;
      c.drawLine(Offset(x, 0), Offset(x, s.height), i % 5 == 0 ? big : small);
    }
    for (int i = 0; i * 0.04 * pxPerS <= s.height; i++) {
      final yy = s.height - i * 0.04 * pxPerS;
      c.drawLine(Offset(0, yy), Offset(s.width, yy), i % 5 == 0 ? big : small);
    }
    final n = (seconds * kFs).round();
    if (y.length < 2) return;
    final a = follow ? (y.length - n).clamp(0, y.length) : offset.clamp(0, y.length);
    final b = (a + n).clamp(0, y.length);
    if (b - a < 2) return;
    var mn = y[a], mx = y[a];
    for (int i = a; i < b; i++) {
      if (y[i] < mn) mn = y[i];
      if (y[i] > mx) mx = y[i];
    }
    final span = (mx - mn) < 1e-6 ? 1.0 : mx - mn;
    final path = Path();
    for (int i = a; i < b; i++) {
      final x = (i - a) / kFs * pxPerS;
      final v = s.height - 8 - (y[i] - mn) / span * (s.height - 16);
      if (i == a) {
        path.moveTo(x, v);
      } else {
        path.lineTo(x, v);
      }
    }
    c.drawPath(
        path,
        Paint()
          ..color = dark ? Colors.white : Colors.black
          ..strokeWidth = 1.4
          ..style = PaintingStyle.stroke);
  }

  @override
  bool shouldRepaint(covariant _EcgPainter o) => true;
}
