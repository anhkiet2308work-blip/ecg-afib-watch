import 'package:flutter/material.dart';

import '../protocol.dart';
import '../watch.dart';
import '../widgets/ecg_view.dart';
import '../widgets/result_card.dart';

class WatchScreen extends StatelessWidget {
  const WatchScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final w = WatchBle.I;
    return ListenableBuilder(
      listenable: w,
      builder: (context, _) => ListView(
        padding: const EdgeInsets.all(16),
        children: [
          _ConnectionCard(w: w),
          const SizedBox(height: 12),
          _MeasureCard(w: w),
          const SizedBox(height: 12),
          if (w.lastResult != null && !w.measuring) ...[
            ResultCard(
              label: w.lastResult!.label,
              hr: w.lastResult!.hr,
              pAf: w.lastResult!.pAf,
              nR: w.lastResult!.nR,
              sim: w.simIndex != null ? kSims[w.simIndex!] : null,
            ),
            const SizedBox(height: 12),
          ],
          _SimCard(w: w),
          const SizedBox(height: 16),
          const Text('Dự án nghiên cứu KHKT – KHÔNG phải thiết bị y tế. Kết quả chỉ để tham khảo.',
              textAlign: TextAlign.center, style: TextStyle(fontSize: 12, color: Colors.grey)),
        ],
      ),
    );
  }
}

class _ConnectionCard extends StatelessWidget {
  final WatchBle w;
  const _ConnectionCard({required this.w});

  @override
  Widget build(BuildContext context) {
    final busy = w.state == LinkState.scanning || w.state == LinkState.connecting;
    final text = switch (w.state) {
      LinkState.idle => 'Chưa kết nối',
      LinkState.scanning => 'Đang tìm đồng hồ...',
      LinkState.connecting => 'Đang kết nối...',
      LinkState.connected => 'Đã kết nối',
    };
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            Icon(w.connected ? Icons.watch : Icons.watch_off_outlined,
                color: w.connected ? Colors.green : Colors.grey, size: 32),
            const SizedBox(width: 12),
            Expanded(
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                Text(text, style: Theme.of(context).textTheme.titleMedium),
                if (w.connected)
                  Text('Pin ${w.battery ?? '?'}% · Firmware ${w.fw}${w.liveHr != null ? ' · ♥ ${w.liveHr} bpm' : ''}',
                      style: Theme.of(context).textTheme.bodySmall),
              ]),
            ),
            if (busy) const SizedBox(width: 24, height: 24, child: CircularProgressIndicator(strokeWidth: 2)),
          ]),
          if (w.error != null) ...[
            const SizedBox(height: 8),
            Text(w.error!, style: TextStyle(color: Theme.of(context).colorScheme.error)),
          ],
          const SizedBox(height: 8),
          Row(children: [
            if (!w.connected)
              FilledButton.icon(
                  onPressed: busy ? null : w.scan, icon: const Icon(Icons.bluetooth_searching), label: const Text('Tìm đồng hồ')),
            if (w.connected)
              OutlinedButton.icon(
                  onPressed: () => w.disconnect(), icon: const Icon(Icons.link_off), label: const Text('Ngắt kết nối')),
          ]),
          if (!w.connected)
            const Padding(
              padding: EdgeInsets.only(top: 8),
              child: Text('Mẹo: bấm nút trên đồng hồ cho sáng màn hình – Bluetooth chỉ bật khi màn hình sáng.',
                  style: TextStyle(fontSize: 12)),
            ),
        ]),
      ),
    );
  }
}

class _MeasureCard extends StatelessWidget {
  final WatchBle w;
  const _MeasureCard({required this.w});

  @override
  Widget build(BuildContext context) {
    final secs = w.samples.length / kFs;
    final left = (30 - secs).clamp(0, 30).ceil();
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            Text(w.simIndex != null && w.measuring ? 'GIẢ LẬP: ${kSims[w.simIndex!].name}' : 'Đo ECG 30 giây',
                style: Theme.of(context).textTheme.titleMedium),
            const Spacer(),
            if (w.measuring) Text(w.samples.isEmpty ? 'Ổn định...' : 'Còn $left s'),
          ]),
          const SizedBox(height: 8),
          if (w.measuring || w.filtered.isNotEmpty)
            EcgView(y: w.filtered, seconds: 5)
          else
            const Padding(
              padding: EdgeInsets.symmetric(vertical: 8),
              child: Text('Đeo đồng hồ tay trái (mặt lưng chạm da), bấm Đo rồi đặt ngón trỏ tay phải lên núm, '
                  'ngồi yên 33 giây. Đồng hồ phải chạy bằng pin (rút sạc).'),
            ),
          if (w.measuring) ...[
            const SizedBox(height: 8),
            LinearProgressIndicator(value: secs / 30),
          ],
          const SizedBox(height: 12),
          FilledButton.icon(
            onPressed: !w.connected || w.measuring ? null : () => _run(context, w.startMeasure),
            icon: const Icon(Icons.monitor_heart),
            label: const Text('Bắt đầu đo'),
          ),
        ]),
      ),
    );
  }
}

class _SimCard extends StatelessWidget {
  final WatchBle w;
  const _SimCard({required this.w});

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text('Giả lập tín hiệu (demo)', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 4),
          const Text('Đồng hồ phát lại bản ghi ECG thật (PhysioNet/CinC 2017) như đang đo, '
              'AI trên đồng hồ tự phân tích. Màn hình đồng hồ ghi "GIA LAP", không lưu vào lịch sử đồng hồ.',
              style: TextStyle(fontSize: 12)),
          const SizedBox(height: 8),
          Wrap(spacing: 8, runSpacing: 8, children: [
            for (int i = 0; i < kSims.length; i++)
              ActionChip(
                avatar: Icon(kSims[i].expected == 1 ? Icons.warning_amber : Icons.play_arrow, size: 18),
                label: Text('${kSims[i].name} (${kSims[i].record})'),
                onPressed: !w.connected || w.measuring ? null : () => _run(context, () => w.simulate(i)),
              ),
          ]),
        ]),
      ),
    );
  }
}

Future<void> _run(BuildContext context, Future<void> Function() f) async {
  try {
    await f();
  } catch (e) {
    if (context.mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('$e')));
  }
}
