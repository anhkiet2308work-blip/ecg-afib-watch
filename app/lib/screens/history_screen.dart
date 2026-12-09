import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:pdf/widgets.dart' as pw;
import 'package:share_plus/share_plus.dart';

import '../ecg_filter.dart';
import '../history.dart';
import '../protocol.dart';
import '../watch.dart';
import '../widgets/ecg_view.dart';
import '../widgets/result_card.dart';

Future<pw.Font> _pdfFont() async => pw.Font.ttf(await rootBundle.load('assets/fonts/BeVietnamPro-Regular.ttf'));

Future<void> syncFromWatch(BuildContext context) async {
  final m = ScaffoldMessenger.of(context);
  try {
    final (e, p) = await WatchBle.I.syncHistory();
    final n = await HistoryStore.I.mergeFromWatch(e, p);
    m.showSnackBar(SnackBar(content: Text('Đã đồng bộ: ${e.length} lần đo ECG, ${p.length} lần đo PPG ($n bản ghi mới)')));
  } catch (err) {
    m.showSnackBar(SnackBar(content: Text('Không đồng bộ được: $err')));
  }
}

class HistoryScreen extends StatelessWidget {
  const HistoryScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final h = HistoryStore.I;
    return ListenableBuilder(
      listenable: Listenable.merge([h, WatchBle.I]),
      builder: (context, _) => Column(children: [
        Padding(
          padding: const EdgeInsets.fromLTRB(16, 12, 16, 4),
          child: Row(children: [
            FilledButton.tonalIcon(
              onPressed: WatchBle.I.connected ? () => syncFromWatch(context) : null,
              icon: const Icon(Icons.sync),
              label: const Text('Đồng bộ từ đồng hồ'),
            ),
            const Spacer(),
            IconButton(
              tooltip: 'Xuất CSV',
              onPressed: h.items.isEmpty
                  ? null
                  : () async {
                      final f = await h.exportSummaryCsv();
                      await SharePlus.instance.share(ShareParams(files: [XFile(f.path)], text: 'Lịch sử đo ECG'));
                    },
              icon: const Icon(Icons.ios_share),
            ),
          ]),
        ),
        Expanded(
          child: h.items.isEmpty
              ? const Center(child: Text('Chưa có lần đo nào'))
              : ListView.separated(
                  itemCount: h.items.length,
                  separatorBuilder: (_, _) => const Divider(height: 1),
                  itemBuilder: (context, i) {
                    final m = h.items[i];
                    return ListTile(
                      leading: Icon(ResultCard.icon(m.label), color: ResultCard.color(m.label)),
                      title: Text(kLabelShort[m.label] + (m.source == 'sim' ? '  (giả lập)' : '')),
                      subtitle: Text('${HistoryStore.fmtTime(m.time)} · '
                          '${m.label == 3 ? '—' : '${m.hr.toStringAsFixed(0)} bpm'}'
                          '${m.source == 'watch' ? ' · từ đồng hồ' : ''}'),
                      trailing: m.hasWave ? const Icon(Icons.show_chart) : null,
                      onTap: () => Navigator.push(context, MaterialPageRoute(builder: (_) => MeasurementPage(m: m))),
                    );
                  },
                ),
        ),
      ]),
    );
  }
}

class MeasurementPage extends StatefulWidget {
  final Measurement m;
  const MeasurementPage({super.key, required this.m});
  @override
  State<MeasurementPage> createState() => _MeasurementPageState();
}

class _MeasurementPageState extends State<MeasurementPage> {
  List<double>? _y;
  int _offset = 0;

  @override
  void initState() {
    super.initState();
    HistoryStore.I.loadWave(widget.m.id).then((w) {
      if (w != null && mounted) setState(() => _y = EcgFilter.filterAll(w));
    });
  }

  Future<void> _share(Future<dynamic> Function() make, String text) async {
    try {
      final f = await make();
      await SharePlus.instance.share(ShareParams(files: [XFile(f.path)], text: text));
    } catch (e) {
      if (mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Lỗi: $e')));
    }
  }

  @override
  Widget build(BuildContext context) {
    final m = widget.m;
    final sim = m.simRecord == null ? null : kSims.where((s) => s.record == m.simRecord).firstOrNull;
    return Scaffold(
      appBar: AppBar(title: Text(HistoryStore.fmtTime(m.time)), actions: [
        IconButton(
          tooltip: 'Xoá',
          icon: const Icon(Icons.delete_outline),
          onPressed: () async {
            final ok = await showDialog<bool>(
                context: context,
                builder: (c) => AlertDialog(title: const Text('Xoá lần đo này?'), actions: [
                      TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Huỷ')),
                      TextButton(onPressed: () => Navigator.pop(c, true), child: const Text('Xoá')),
                    ]));
            if (ok == true) {
              await HistoryStore.I.delete(m);
              if (context.mounted) Navigator.pop(context);
            }
          },
        ),
      ]),
      body: ListView(padding: const EdgeInsets.all(16), children: [
        ResultCard(label: m.label, hr: m.hr, pAf: m.pAf, nR: m.nR, sim: sim),
        const SizedBox(height: 12),
        if (_y != null) ...[
          Text('Sóng ECG (đã lọc 0.5–40 Hz + chặn 50 Hz) · ${(_offset / kFs).toStringAsFixed(0)}–'
              '${(_offset / kFs + 10).toStringAsFixed(0)} s'),
          const SizedBox(height: 6),
          EcgView(y: _y!, seconds: 10, follow: false, offset: _offset, height: 200),
          Slider(
            value: _offset.toDouble(),
            min: 0,
            max: (_y!.length - 10 * kFs).clamp(0, 1 << 30).toDouble(),
            onChanged: (v) => setState(() => _offset = v.round()),
          ),
        ] else if (!m.hasWave)
          const Text('Bản ghi này đồng bộ từ đồng hồ (đo khi không có điện thoại) nên không có sóng ECG.'),
        if (m.features != null) ...[
          const SizedBox(height: 8),
          ExpansionTile(title: const Text('Đặc trưng nhịp tim (12)'), children: [
            for (int i = 0; i < m.features!.length && i < kFeatureNames.length; i++)
              ListTile(dense: true, title: Text(kFeatureNames[i]), trailing: Text(m.features![i].toStringAsFixed(3))),
          ]),
        ],
        const SizedBox(height: 12),
        Wrap(spacing: 8, runSpacing: 8, children: [
          FilledButton.icon(
            onPressed: () async => _share(() async => HistoryStore.I.exportPdf(m, font: await _pdfFont()), 'Báo cáo ECG'),
            icon: const Icon(Icons.picture_as_pdf),
            label: const Text('Báo cáo PDF'),
          ),
          if (m.hasWave)
            OutlinedButton.icon(
              onPressed: () => _share(() => HistoryStore.I.exportWaveCsv(m), 'Sóng ECG (CSV, 300 Hz)'),
              icon: const Icon(Icons.table_chart),
              label: const Text('Sóng CSV'),
            ),
        ]),
      ]),
    );
  }
}
