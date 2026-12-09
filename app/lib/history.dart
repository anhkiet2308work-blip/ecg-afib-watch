// Lịch sử trên điện thoại: index JSON + mỗi lần đo có sóng lưu 1 file int16 (.i16, 300 Hz).
import 'dart:convert';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:path_provider/path_provider.dart';
import 'package:pdf/pdf.dart';
import 'package:pdf/widgets.dart' as pw;

import 'ecg_filter.dart';
import 'protocol.dart';

class Measurement {
  final String id;
  final DateTime? time; // null = đồng hồ chưa đồng bộ giờ
  final int label;
  final double hr;
  final double pAf;
  final int quality;
  final int nR;
  final String source; // 'phone' (đo khi có app), 'watch' (đồng bộ từ đồng hồ), 'sim' (giả lập)
  final String? simRecord;
  final List<double>? features;
  final bool hasWave;

  Measurement({
    required this.id,
    required this.time,
    required this.label,
    required this.hr,
    required this.pAf,
    required this.quality,
    required this.nR,
    required this.source,
    this.simRecord,
    this.features,
    this.hasWave = false,
  });

  Map<String, dynamic> toJson() => {
        'id': id,
        't': time?.toIso8601String(),
        'label': label,
        'hr': hr,
        'pAf': pAf,
        'q': quality,
        'nR': nR,
        'src': source,
        'sim': simRecord,
        'f': features,
        'wave': hasWave,
      };

  static Measurement fromJson(Map<String, dynamic> j) => Measurement(
        id: j['id'],
        time: j['t'] == null ? null : DateTime.parse(j['t']),
        label: j['label'],
        hr: (j['hr'] as num).toDouble(),
        pAf: (j['pAf'] as num).toDouble(),
        quality: j['q'],
        nR: j['nR'],
        source: j['src'],
        simRecord: j['sim'],
        features: (j['f'] as List?)?.map((e) => (e as num).toDouble()).toList(),
        hasWave: j['wave'] ?? false,
      );
}

class PpgPoint {
  final DateTime? time;
  final int watchT;
  final int hr;
  final double cv;
  final bool ok, alert;
  PpgPoint(this.time, this.watchT, this.hr, this.cv, this.ok, this.alert);
  Map<String, dynamic> toJson() => {'wt': watchT, 'hr': hr, 'cv': cv, 'ok': ok, 'a': alert};
  static PpgPoint fromJson(Map<String, dynamic> j) =>
      PpgPoint(watchTimeToLocal(j['wt']), j['wt'], j['hr'], (j['cv'] as num).toDouble(), j['ok'], j['a']);
}

class HistoryStore extends ChangeNotifier {
  HistoryStore._();
  static final HistoryStore I = HistoryStore._();

  List<Measurement> items = [];
  List<PpgPoint> ppg = [];
  late Directory _dir;

  Future<void> load() async {
    _dir = Directory('${(await getApplicationDocumentsDirectory()).path}/ecg');
    await _dir.create(recursive: true);
    final f = File('${_dir.path}/index.json');
    if (await f.exists()) {
      final j = jsonDecode(await f.readAsString());
      items = (j['items'] as List).map((e) => Measurement.fromJson(e)).toList();
      ppg = ((j['ppg'] ?? []) as List).map((e) => PpgPoint.fromJson(e)).toList();
    }
    notifyListeners();
  }

  Future<void> _save() async {
    final f = File('${_dir.path}/index.json');
    await f.writeAsString(jsonEncode({
      'items': items.map((e) => e.toJson()).toList(),
      'ppg': ppg.map((e) => e.toJson()).toList(),
    }));
    notifyListeners();
  }

  File waveFile(String id) => File('${_dir.path}/$id.i16');

  Future<List<double>?> loadWave(String id) async {
    final f = waveFile(id);
    if (!await f.exists()) return null;
    final b = await f.readAsBytes();
    final bd = ByteData.sublistView(b);
    return List<double>.generate(b.length ~/ 2, (i) => bd.getInt16(2 * i, Endian.little).toDouble());
  }

  /// Lưu 1 lần đo vừa nhận qua BLE (kèm sóng)
  Future<Measurement> addLive(WatchResult r, List<double> wave, {int? simIndex}) async {
    final now = DateTime.now();
    final id = 'm${now.millisecondsSinceEpoch}';
    final hasWave = wave.length >= kFs * 5;
    if (hasWave) {
      final bd = ByteData(wave.length * 2);
      for (int i = 0; i < wave.length; i++) {
        bd.setInt16(2 * i, wave[i].round().clamp(-32768, 32767), Endian.little);
      }
      await waveFile(id).writeAsBytes(bd.buffer.asUint8List());
    }
    final m = Measurement(
      id: id,
      time: now,
      label: r.label,
      hr: r.hr,
      pAf: r.pAf,
      quality: r.quality,
      nR: r.nR,
      source: simIndex != null ? 'sim' : 'phone',
      simRecord: simIndex != null ? kSims[simIndex].record : null,
      features: r.features,
      hasWave: hasWave,
    );
    items.insert(0, m);
    await _save();
    return m;
  }

  /// Gộp lịch sử đồng bộ từ đồng hồ (bỏ bản trùng). Trả về số bản ghi mới.
  Future<int> mergeFromWatch(List<HistEcg> e, List<HistPpg> p) async {
    int added = 0;
    for (final h in e) {
      final t = watchTimeToLocal(h.t);
      // Trùng nếu đã có bản đo cùng nhãn trong ±60 s (bản đo qua app đã có sóng)
      final dup = items.any((m) =>
          m.label == h.label &&
          m.source != 'sim' &&
          t != null &&
          m.time != null &&
          (m.time!.difference(t).inSeconds).abs() <= 60);
      if (dup) continue;
      items.add(Measurement(
          id: 'w${h.t}_${h.label}',
          time: t,
          label: h.label,
          hr: h.hr.toDouble(),
          pAf: h.pAf,
          quality: h.quality,
          nR: h.nR,
          source: 'watch'));
      added++;
    }
    // id trùng (đồng bộ 2 lần) -> giữ 1
    final seen = <String>{};
    items = items.where((m) => seen.add(m.id)).toList();
    items.sort((a, b) => (b.time ?? DateTime(2000)).compareTo(a.time ?? DateTime(2000)));

    final have = ppg.map((x) => x.watchT).toSet();
    for (final h in p) {
      if (have.add(h.t)) ppg.add(PpgPoint(watchTimeToLocal(h.t), h.t, h.hr, h.cv, h.ok, h.alert));
    }
    ppg.sort((a, b) => a.watchT.compareTo(b.watchT));
    await _save();
    return added;
  }

  Future<void> delete(Measurement m) async {
    items.removeWhere((x) => x.id == m.id);
    final f = waveFile(m.id);
    if (await f.exists()) await f.delete();
    await _save();
  }

  Future<void> clearAll() async {
    for (final m in items) {
      final f = waveFile(m.id);
      if (await f.exists()) await f.delete();
    }
    items = [];
    ppg = [];
    await _save();
  }

  // ---------- Xuất ----------
  static String fmtTime(DateTime? t) => t == null
      ? '(chưa có giờ)'
      : '${t.day.toString().padLeft(2, '0')}/${t.month.toString().padLeft(2, '0')}/${t.year} '
          '${t.hour.toString().padLeft(2, '0')}:${t.minute.toString().padLeft(2, '0')}';

  Future<File> exportSummaryCsv() async {
    final sb = StringBuffer('thoi_gian,nguon,ket_qua,nhip_tim_bpm,p_af,so_nhip_R,chat_luong,ban_ghi_gia_lap\n');
    for (final m in items) {
      sb.writeln('${m.time?.toIso8601String() ?? ''},${m.source},${kLabelShort[m.label]},'
          '${m.hr.toStringAsFixed(0)},${m.pAf.toStringAsFixed(3)},${m.nR},0x${m.quality.toRadixString(16)},${m.simRecord ?? ''}');
    }
    final f = File('${(await getTemporaryDirectory()).path}/ecg_lich_su.csv');
    await f.writeAsString(sb.toString());
    return f;
  }

  Future<File> exportPpgCsv() async {
    final sb = StringBuffer('thoi_gian,nhip_tim_bpm,cv,hop_le,canh_bao\n');
    for (final p in ppg) {
      sb.writeln('${p.time?.toIso8601String() ?? ''},${p.hr},${p.cv.toStringAsFixed(3)},${p.ok ? 1 : 0},${p.alert ? 1 : 0}');
    }
    final f = File('${(await getTemporaryDirectory()).path}/ppg_lich_su.csv');
    await f.writeAsString(sb.toString());
    return f;
  }

  Future<File> exportWaveCsv(Measurement m) async {
    final w = await loadWave(m.id) ?? [];
    final sb = StringBuffer('t_s,ecg_tho\n');
    for (int i = 0; i < w.length; i++) {
      sb.writeln('${(i / kFs).toStringAsFixed(4)},${w[i].toStringAsFixed(0)}');
    }
    final f = File('${(await getTemporaryDirectory()).path}/ecg_${m.id}.csv');
    await f.writeAsString(sb.toString());
    return f;
  }

  /// Báo cáo PDF 1 trang: thông tin + sóng ECG (3 dải × 10 s, lưới kiểu giấy ECG)
  Future<File> exportPdf(Measurement m, {pw.Font? font}) async {
    final w = await loadWave(m.id);
    final y = w == null ? null : EcgFilter.filterAll(w);
    final theme = font == null ? null : pw.ThemeData.withFont(base: font, bold: font);
    final doc = pw.Document(theme: theme);
    doc.addPage(pw.Page(
      pageFormat: PdfPageFormat.a4.landscape,
      margin: const pw.EdgeInsets.all(24),
      build: (ctx) => pw.Column(crossAxisAlignment: pw.CrossAxisAlignment.start, children: [
        pw.Text('Báo cáo đo ECG – Đồng hồ ECG (dự án KHKT)', style: const pw.TextStyle(fontSize: 16)),
        pw.SizedBox(height: 4),
        pw.Text('KHÔNG phải thiết bị y tế. Kết quả chỉ mang tính tham khảo, cần bác sĩ đánh giá.',
            style: const pw.TextStyle(fontSize: 9, color: PdfColors.red800)),
        pw.SizedBox(height: 8),
        pw.Text('Thời gian: ${fmtTime(m.time)}    Nguồn: ${m.source == 'sim' ? 'GIẢ LẬP (${m.simRecord})' : m.source}'),
        pw.Text('Kết quả: ${kLabelText[m.label]}    Nhịp tim: ${m.hr.toStringAsFixed(0)} bpm    '
            'P(AF): ${(m.pAf * 100).toStringAsFixed(0)}%    Số nhịp R: ${m.nR}'),
        pw.SizedBox(height: 10),
        if (y != null)
          for (int s = 0; s < 3; s++) ...[
            pw.Text('${s * 10}–${s * 10 + 10} s', style: const pw.TextStyle(fontSize: 8)),
            _pdfStrip(y, s * 10 * kFs, (s + 1) * 10 * kFs),
            pw.SizedBox(height: 6),
          ]
        else
          pw.Text('(Bản ghi này đồng bộ từ đồng hồ, không có sóng ECG)'),
      ]),
    ));
    final f = File('${(await getTemporaryDirectory()).path}/ecg_${m.id}.pdf');
    await f.writeAsBytes(await doc.save());
    return f;
  }

  static pw.Widget _pdfStrip(List<double> y, int a, int b) {
    b = b.clamp(0, y.length);
    if (a >= b) return pw.SizedBox(height: 120);
    final seg = y.sublist(a, b);
    var mn = seg.reduce((p, c) => p < c ? p : c), mx = seg.reduce((p, c) => p > c ? p : c);
    if (mx - mn < 1e-6) mx = mn + 1;
    return pw.Container(
      height: 120,
      child: pw.CustomPaint(
        size: const PdfPoint(770, 120),
        painter: (PdfGraphics g, PdfPoint size) {
          // lưới 0.2 s
          g.setStrokeColor(PdfColors.red100);
          g.setLineWidth(0.4);
          for (double x = 0; x <= size.x; x += size.x / 50) {
            g.drawLine(x, 0, x, size.y);
          }
          for (double yy = 0; yy <= size.y; yy += size.x / 50) {
            g.drawLine(0, yy, size.x, yy);
          }
          g.strokePath();
          g.setStrokeColor(PdfColors.black);
          g.setLineWidth(0.7);
          for (int i = 0; i < seg.length; i++) {
            final x = i / (10 * kFs) * size.x;
            final v = (seg[i] - mn) / (mx - mn) * (size.y - 8) + 4;
            if (i == 0) {
              g.moveTo(x, v);
            } else {
              g.lineTo(x, v);
            }
          }
          g.strokePath();
        },
      ),
    );
  }
}
