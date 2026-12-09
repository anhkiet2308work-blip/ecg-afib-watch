import 'package:flutter/material.dart';

import '../protocol.dart';

/// Thẻ kết quả. Chỉ ghi "Nghi rung nhĩ – nên đi khám", KHÔNG BAO GIỜ dùng chữ "chẩn đoán".
class ResultCard extends StatelessWidget {
  final int label;
  final double hr;
  final double pAf;
  final int nR;
  final SimInfo? sim;
  const ResultCard({super.key, required this.label, required this.hr, required this.pAf, required this.nR, this.sim});

  static Color color(int label) => switch (label) {
        0 => Colors.green,
        1 => Colors.red,
        2 => Colors.orange,
        _ => Colors.blueGrey,
      };

  static IconData icon(int label) => switch (label) {
        0 => Icons.check_circle,
        1 => Icons.warning_rounded,
        2 => Icons.info,
        _ => Icons.refresh,
      };

  @override
  Widget build(BuildContext context) {
    final c = color(label);
    return Card(
      color: c.withValues(alpha: 0.12),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          if (sim != null)
            Container(
              padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 2),
              margin: const EdgeInsets.only(bottom: 8),
              decoration: BoxDecoration(color: Colors.purple, borderRadius: BorderRadius.circular(4)),
              child: Text('GIẢ LẬP · ${sim!.record} · dữ liệu thật: ${sim!.name}',
                  style: const TextStyle(color: Colors.white, fontSize: 12)),
            ),
          Row(children: [
            Icon(icon(label), color: c, size: 36),
            const SizedBox(width: 12),
            Expanded(child: Text(kLabelText[label], style: Theme.of(context).textTheme.titleLarge?.copyWith(color: c))),
          ]),
          if (label != 3) ...[
            const SizedBox(height: 12),
            Text('Nhịp tim: ${hr.toStringAsFixed(0)} bpm · $nR nhịp trong 30 s'),
            const SizedBox(height: 8),
            Text('Khả năng rung nhĩ (theo mô hình): ${(pAf * 100).toStringAsFixed(0)}%'),
            const SizedBox(height: 4),
            LinearProgressIndicator(value: pAf.clamp(0, 1), color: Colors.red, minHeight: 6),
          ] else
            const Padding(
              padding: EdgeInsets.only(top: 8),
              child: Text('Tín hiệu chưa đủ tốt để phân tích. Ngồi yên, làm ẩm nhẹ da chỗ tiếp xúc rồi đo lại.'),
            ),
          if (label == 1)
            const Padding(
              padding: EdgeInsets.only(top: 12),
              child: Text('Đây không phải kết luận y khoa. Hãy đi khám bác sĩ tim mạch và mang theo báo cáo PDF.',
                  style: TextStyle(fontWeight: FontWeight.w600)),
            ),
        ]),
      ),
    );
  }
}
