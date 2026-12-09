import 'dart:io';

import 'package:flutter/material.dart';
import 'package:path_provider/path_provider.dart';
import 'package:share_plus/share_plus.dart';

import '../history.dart';
import '../watch.dart';

class SettingsScreen extends StatefulWidget {
  const SettingsScreen({super.key});
  @override
  State<SettingsScreen> createState() => _SettingsScreenState();
}

class _SettingsScreenState extends State<SettingsScreen> {
  final _ssid = TextEditingController();
  final _pass = TextEditingController();
  bool _showPass = false;
  String? _log;
  bool _logBusy = false;

  void _snack(String s) => ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(s)));

  Future<void> _try(Future<void> Function() f, [String? ok]) async {
    try {
      await f();
      if (ok != null && mounted) _snack(ok);
    } catch (e) {
      if (mounted) _snack('$e');
    }
  }

  static String _stageText(Map<String, dynamic> s) {
    final st = s['stage']?.toString() ?? '';
    final d = s['detail']?.toString() ?? '';
    return switch (st) {
      'wifi' => 'Đang vào WiFi $d...',
      'wifi_ok' => 'WiFi OK (IP $d)',
      'wifi_fail' => 'Không vào được WiFi "$d" – kiểm tra mật khẩu',
      'wifi_forgot' => 'Đã quên WiFi',
      'portal' => 'Đồng hồ đang phát WiFi "$d" – mật khẩu hiện trên màn hình đồng hồ, mở 192.168.4.1',
      'ota_check' => 'Đang kiểm tra bản cập nhật...',
      'ota_available' => 'Có bản mới $d',
      'ota_uptodate' => 'Đã là bản mới nhất ($d)',
      'ota_download' => 'Đang tải bản $d: ${s['pct']}%',
      'ota_done' => 'Cập nhật xong $d – đồng hồ khởi động lại',
      'ota_error' => 'Lỗi cập nhật: $d',
      'ppg' => 'Đang đo PPG: ${s['pct']}%',
      'ppg_done' => 'Đo PPG xong: $d',
      _ => st.isEmpty ? '' : '$st $d',
    };
  }

  @override
  Widget build(BuildContext context) {
    final w = WatchBle.I;
    return ListenableBuilder(
      listenable: w,
      builder: (context, _) {
        final st = _stageText(w.status);
        final pct = w.status['stage'] == 'ota_download' ? (w.status['pct'] as num?)?.toDouble() : null;
        return ListView(padding: const EdgeInsets.all(16), children: [
          if (!w.connected)
            const Card(
                child: ListTile(leading: Icon(Icons.info_outline), title: Text('Kết nối đồng hồ ở tab "Đồng hồ" trước'))),
          if (st.isNotEmpty)
            Card(
              child: Padding(
                padding: const EdgeInsets.all(12),
                child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                  Text(st),
                  if (pct != null) ...[const SizedBox(height: 6), LinearProgressIndicator(value: pct / 100)],
                ]),
              ),
            ),
          // ---------- WiFi ----------
          _Section('WiFi nhà (để cập nhật firmware)', [
            Text('Đồng hồ ${w.status['wifi'] == 1 ? 'đã lưu WiFi' : 'chưa lưu WiFi'}. Gửi qua Bluetooth có mã hoá – '
                'lần đầu điện thoại sẽ hỏi ghép đôi, chọn "Ghép nối".'),
            TextField(controller: _ssid, decoration: const InputDecoration(labelText: 'Tên WiFi (SSID)')),
            TextField(
              controller: _pass,
              obscureText: !_showPass,
              decoration: InputDecoration(
                labelText: 'Mật khẩu',
                suffixIcon: IconButton(
                    icon: Icon(_showPass ? Icons.visibility_off : Icons.visibility),
                    onPressed: () => setState(() => _showPass = !_showPass)),
              ),
            ),
            const SizedBox(height: 8),
            Wrap(spacing: 8, runSpacing: 8, children: [
              FilledButton(
                onPressed: w.connected
                    ? () => _try(() => w.setWifi(_ssid.text.trim(), _pass.text), 'Đã gửi – đồng hồ đang thử kết nối')
                    : null,
                child: const Text('Lưu WiFi'),
              ),
              OutlinedButton(
                  onPressed: w.connected ? () => _try(w.forgetWifi) : null, child: const Text('Quên WiFi')),
              OutlinedButton(
                onPressed: w.connected ? () => _try(w.openPortal) : null,
                child: const Text('Phát WiFi cài đặt'),
              ),
            ]),
            const Text('Không có app: giữ nút đồng hồ 5 giây ở màn hình chờ để phát WiFi cài đặt.',
                style: TextStyle(fontSize: 12)),
          ]),
          // ---------- OTA ----------
          _Section('Cập nhật firmware', [
            Text('Đang chạy: ${w.fw}. Đồng hồ tự tải từ GitHub Releases qua WiFi nhà; chỉ nhận bản có chữ ký '
                'của nhóm, lỗi thì tự quay về bản cũ. Cần pin ≥ 3.7 V hoặc cắm sạc.'),
            const SizedBox(height: 8),
            Wrap(spacing: 8, children: [
              OutlinedButton(
                  onPressed: w.connected ? () => _try(() => w.ota(install: false)) : null,
                  child: const Text('Kiểm tra')),
              FilledButton(
                onPressed: w.connected
                    ? () async {
                        final ok = await showDialog<bool>(
                            context: context,
                            builder: (c) => AlertDialog(
                                  title: const Text('Cập nhật firmware?'),
                                  content: const Text('Đồng hồ sẽ tải bản mới (~2 phút) rồi khởi động lại. '
                                      'Đừng tắt đồng hồ trong lúc cập nhật.'),
                                  actions: [
                                    TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Huỷ')),
                                    TextButton(onPressed: () => Navigator.pop(c, true), child: const Text('Cập nhật')),
                                  ],
                                ));
                        if (ok == true) await _try(() => w.ota(install: true));
                      }
                    : null,
                child: const Text('Cập nhật'),
              ),
            ]),
          ]),
          // ---------- Nhật ký ----------
          _Section('Nhật ký sửa lỗi', [
            const Text('Ghi lý do khởi động lại/treo, lỗi WiFi/OTA, kết quả đo... Gửi file này cho người sửa lỗi.'),
            const SizedBox(height: 8),
            Wrap(spacing: 8, runSpacing: 8, children: [
              FilledButton.icon(
                onPressed: !w.connected || _logBusy
                    ? null
                    : () async {
                        setState(() => _logBusy = true);
                        try {
                          final s = await w.fetchLog();
                          setState(() => _log = s);
                        } catch (e) {
                          _snack('Không tải được: $e');
                        } finally {
                          if (mounted) setState(() => _logBusy = false);
                        }
                      },
                icon: const Icon(Icons.download),
                label: Text(_logBusy ? 'Đang tải ${w.logBytes} B...' : 'Tải nhật ký'),
              ),
              OutlinedButton.icon(
                onPressed: _log == null
                    ? null
                    : () async {
                        final f = File('${(await getTemporaryDirectory()).path}/ecg_watch_log.txt');
                        await f.writeAsString('Firmware ${w.fw}\n$_log');
                        await SharePlus.instance
                            .share(ShareParams(files: [XFile(f.path)], text: 'Nhật ký đồng hồ ECG (fw ${w.fw})'));
                      },
                icon: const Icon(Icons.share),
                label: const Text('Chia sẻ'),
              ),
              OutlinedButton(
                onPressed: w.connected ? () => _try(w.clearLog, 'Đã xoá nhật ký trên đồng hồ') : null,
                child: const Text('Xoá nhật ký'),
              ),
            ]),
            if (_log != null)
              Container(
                margin: const EdgeInsets.only(top: 8),
                padding: const EdgeInsets.all(8),
                height: 260,
                decoration: BoxDecoration(
                    color: Theme.of(context).colorScheme.surfaceContainerHighest, borderRadius: BorderRadius.circular(6)),
                child: SingleChildScrollView(
                  reverse: true,
                  child: SelectableText(_log!.isEmpty ? '(trống)' : _log!,
                      style: const TextStyle(fontFamily: 'monospace', fontSize: 11)),
                ),
              ),
          ]),
          // ---------- Dữ liệu ----------
          _Section('Dữ liệu', [
            Wrap(spacing: 8, runSpacing: 8, children: [
              OutlinedButton(
                onPressed: () async {
                  final ok = await showDialog<bool>(
                      context: context,
                      builder: (c) => AlertDialog(
                              title: const Text('Xoá toàn bộ lịch sử trên điện thoại?'),
                              actions: [
                                TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Huỷ')),
                                TextButton(onPressed: () => Navigator.pop(c, true), child: const Text('Xoá')),
                              ]));
                  if (ok == true) await HistoryStore.I.clearAll();
                },
                child: const Text('Xoá lịch sử điện thoại'),
              ),
              OutlinedButton(
                onPressed: w.connected ? () => _try(w.clearWatchHistory, 'Đã xoá lịch sử trên đồng hồ') : null,
                child: const Text('Xoá lịch sử đồng hồ'),
              ),
              OutlinedButton(
                onPressed: () => w.disconnect(forget: true),
                child: const Text('Quên đồng hồ'),
              ),
            ]),
          ]),
          const SizedBox(height: 12),
          const Text(
              'Đồng hồ ECG phát hiện rung nhĩ – dự án nghiên cứu KHKT học sinh. KHÔNG phải thiết bị y tế; '
              'kết quả chỉ để tham khảo. Mô hình AI huấn luyện trên PhysioNet/CinC Challenge 2017.',
              style: TextStyle(fontSize: 12, color: Colors.grey)),
        ]);
      },
    );
  }
}

class _Section extends StatelessWidget {
  final String title;
  final List<Widget> children;
  const _Section(this.title, this.children);

  @override
  Widget build(BuildContext context) => Card(
        margin: const EdgeInsets.only(top: 12),
        child: Padding(
          padding: const EdgeInsets.all(16),
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 4, children: [
            Text(title, style: Theme.of(context).textTheme.titleMedium),
            ...children,
          ]),
        ),
      );
}
