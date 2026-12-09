// Nhịp tim PPG theo dõi nền (đồng hồ tự đo mỗi 10 phút khi ngủ)
import 'package:flutter/material.dart';
import 'package:share_plus/share_plus.dart';

import '../history.dart';
import '../watch.dart';
import 'history_screen.dart';

class HrScreen extends StatelessWidget {
  const HrScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final h = HistoryStore.I, w = WatchBle.I;
    return ListenableBuilder(
      listenable: Listenable.merge([h, w]),
      builder: (context, _) {
        final pts = h.ppg.where((p) => p.ok && p.hr > 0).toList();
        final recent = pts.length > 144 ? pts.sublist(pts.length - 144) : pts;
        final alerts = h.ppg.where((p) => p.alert).toList().reversed.toList();
        final stage = w.status['stage']?.toString() ?? '';
        final detail = w.status['detail']?.toString() ?? '';
        final ppgPct = ((w.status['pct'] as num?) ?? 0).toDouble().clamp(0, 100) / 100;
        final ppgRunning = w.connected && stage == 'ppg';
        final ppgLeft = int.tryParse(detail.split(' ').first);
        final noTouch = detail.contains('notouch');
        return ListView(padding: const EdgeInsets.all(16), children: [
          Card(
            child: Padding(
              padding: const EdgeInsets.all(16),
              child: Row(children: [
                const Icon(Icons.favorite, color: Colors.red, size: 36),
                const SizedBox(width: 12),
                Expanded(
                  child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                    Text(w.liveHr != null ? '${w.liveHr} bpm' : '— bpm', style: Theme.of(context).textTheme.headlineSmall),
                    const Text('Nhịp tim gần nhất (PPG hoặc ECG)', style: TextStyle(fontSize: 12)),
                  ]),
                ),
                FilledButton.tonal(
                  onPressed: w.connected && !ppgRunning
                      ? () async {
                          try {
                            await w.ppgNow();
                          } catch (e) {
                            if (context.mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('$e')));
                          }
                        }
                      : null,
                  child: Text(ppgRunning ? 'Đang đo...' : 'Đo PPG ngay'),
                ),
              ]),
            ),
          ),
          if (ppgRunning)
            Card(
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                  Text(ppgLeft != null ? 'Đang đo PPG… còn $ppgLeft s' : 'Đang đo PPG…',
                      style: Theme.of(context).textTheme.titleMedium),
                  const SizedBox(height: 8),
                  LinearProgressIndicator(value: ppgPct, minHeight: 8),
                  const SizedBox(height: 8),
                  Text(noTouch ? 'Chưa thấy tay – đeo đồng hồ sát cổ tay' : 'Giữ yên tay, đừng nói chuyện',
                      style: TextStyle(fontSize: 12, color: noTouch ? Colors.orange : null)),
                ]),
              ),
            ),
          if (w.connected && stage == 'ppg_done')
            Card(
              child: ListTile(
                leading: const Icon(Icons.check_circle_outline),
                title: Text('Kết quả PPG: ${detail == 'khong thay tay' ? 'không thấy tay' : detail == 'khong do duoc' ? 'không đo được' : detail}'),
              ),
            ),
          const SizedBox(height: 12),
          Row(children: [
            Text('Theo dõi nền (${recent.length} lần gần nhất)', style: Theme.of(context).textTheme.titleMedium),
            const Spacer(),
            IconButton(
                tooltip: 'Đồng bộ', onPressed: w.connected ? () => syncFromWatch(context) : null, icon: const Icon(Icons.sync)),
            IconButton(
              tooltip: 'Xuất CSV',
              onPressed: h.ppg.isEmpty
                  ? null
                  : () async {
                      final f = await h.exportPpgCsv();
                      await SharePlus.instance.share(ShareParams(files: [XFile(f.path)], text: 'Nhịp tim PPG'));
                    },
              icon: const Icon(Icons.ios_share),
            ),
          ]),
          SizedBox(
            height: 200,
            child: recent.length < 2
                ? const Center(child: Text('Chưa có dữ liệu. Đeo đồng hồ, để đồng hồ ngủ, rồi đồng bộ.'))
                : CustomPaint(painter: _HrPainter(recent, Theme.of(context).colorScheme.primary), size: Size.infinite),
          ),
          const SizedBox(height: 4),
          const Text('Vùng đỏ: > 120 bpm (ngưỡng cảnh báo). Điểm đỏ: lần đo có cảnh báo (nhịp nhanh hoặc không đều).',
              style: TextStyle(fontSize: 12)),
          const SizedBox(height: 16),
          Text('Cảnh báo nhịp bất thường (${alerts.length})', style: Theme.of(context).textTheme.titleMedium),
          if (alerts.isEmpty) const Padding(padding: EdgeInsets.all(8), child: Text('Không có')),
          for (final a in alerts.take(30))
            ListTile(
              dense: true,
              leading: const Icon(Icons.warning_amber, color: Colors.red),
              title: Text('${a.hr} bpm · CV ${a.cv.toStringAsFixed(2)}'),
              subtitle: Text(HistoryStore.fmtTime(a.time)),
            ),
          const SizedBox(height: 8),
          const Text('Cảnh báo PPG chỉ là gợi ý để đo ECG, không phải kết luận y khoa.',
              style: TextStyle(fontSize: 12, color: Colors.grey)),
        ]);
      },
    );
  }
}

class _HrPainter extends CustomPainter {
  final List<PpgPoint> p;
  final Color color;
  _HrPainter(this.p, this.color);

  @override
  void paint(Canvas c, Size s) {
    const lo = 40.0, hi = 180.0;
    double yOf(num v) => s.height - (v.clamp(lo, hi) - lo) / (hi - lo) * s.height;
    c.drawRect(Rect.fromLTRB(0, 0, s.width, yOf(120)), Paint()..color = Colors.red.withValues(alpha: 0.08));
    final grid = Paint()
      ..color = Colors.grey.withValues(alpha: 0.3)
      ..strokeWidth = 0.5;
    final tp = TextPainter(textDirection: TextDirection.ltr);
    for (final v in [60, 90, 120, 150]) {
      c.drawLine(Offset(0, yOf(v)), Offset(s.width, yOf(v)), grid);
      tp.text = TextSpan(text: '$v', style: const TextStyle(fontSize: 10, color: Colors.grey));
      tp.layout();
      tp.paint(c, Offset(2, yOf(v) - 12));
    }
    final path = Path();
    for (int i = 0; i < p.length; i++) {
      final x = i / (p.length - 1) * s.width, y = yOf(p[i].hr);
      i == 0 ? path.moveTo(x, y) : path.lineTo(x, y);
    }
    c.drawPath(
        path,
        Paint()
          ..color = color
          ..strokeWidth = 2
          ..style = PaintingStyle.stroke);
    for (int i = 0; i < p.length; i++) {
      if (p[i].alert) c.drawCircle(Offset(i / (p.length - 1) * s.width, yOf(p[i].hr)), 4, Paint()..color = Colors.red);
    }
  }

  @override
  bool shouldRepaint(covariant _HrPainter o) => true;
}
