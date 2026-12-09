// Kết nối BLE tới đồng hồ + toàn bộ lệnh. Một đối tượng dùng chung cho cả app (ChangeNotifier).
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/foundation.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'ecg_filter.dart';
import 'protocol.dart';

enum LinkState { idle, scanning, connecting, connected }

class WatchBle extends ChangeNotifier {
  WatchBle._();
  static final WatchBle I = WatchBle._();

  final _ble = FlutterReactiveBle();
  StreamSubscription? _scanSub, _connSub;
  final List<StreamSubscription> _subs = [];

  LinkState state = LinkState.idle;
  String? deviceId;
  String? error;
  int? battery;
  int? liveHr;
  Map<String, dynamic> status = {};

  // Đo / giả lập
  bool measuring = false;
  int? simIndex; // != null: đang giả lập
  final List<double> samples = []; // mẫu ECG thô nhận trong lần đo hiện tại
  final List<double> filtered = []; // cùng mẫu sau bộ lọc hiển thị
  EcgFilter _filt = EcgFilter();

  void _resetWave() {
    samples.clear();
    filtered.clear();
    _filt = EcgFilter();
  }
  WatchResult? lastResult;
  final _resultCtl = StreamController<WatchResult>.broadcast();
  Stream<WatchResult> get results => _resultCtl.stream;

  // Lịch sử / nhật ký
  Completer<(List<HistEcg>, List<HistPpg>)>? _histDone;
  final List<HistEcg> _hEcg = [];
  final List<HistPpg> _hPpg = [];
  Completer<String>? _logDone;
  final BytesBuilder _logBuf = BytesBuilder();
  int logBytes = 0;

  String get fw => (status['fw'] ?? '?').toString();
  bool get connected => state == LinkState.connected;

  QualifiedCharacteristic _q(Uuid svc, Uuid ch) =>
      QualifiedCharacteristic(serviceId: svc, characteristicId: ch, deviceId: deviceId!);

  // ---------- Quyền + quét + kết nối ----------
  Future<bool> _permissions() async {
    if (!Platform.isAndroid) return true;
    final r = await [Permission.bluetoothScan, Permission.bluetoothConnect, Permission.locationWhenInUse].request();
    final ok = (r[Permission.bluetoothScan]?.isGranted ?? false) && (r[Permission.bluetoothConnect]?.isGranted ?? false);
    // Android ≤ 11 cần quyền vị trí để quét BLE; Android 12+ thì không
    return ok || (r[Permission.locationWhenInUse]?.isGranted ?? false);
  }

  Future<void> connectAuto() async {
    final p = await SharedPreferences.getInstance();
    final last = p.getString('device_id');
    if (last != null) {
      _connect(last);
    } else {
      scan();
    }
  }

  Future<void> scan() async {
    error = null;
    if (!await _permissions()) {
      error = 'Chưa cấp quyền Bluetooth';
      notifyListeners();
      return;
    }
    if (_ble.status != BleStatus.ready && _ble.status != BleStatus.unknown) {
      error = _ble.status == BleStatus.poweredOff ? 'Hãy bật Bluetooth' : 'Bluetooth chưa sẵn sàng (${_ble.status.name})';
      notifyListeners();
      return;
    }
    await _scanSub?.cancel();
    state = LinkState.scanning;
    notifyListeners();
    _scanSub = _ble.scanForDevices(withServices: [], scanMode: ScanMode.lowLatency).listen((d) {
      if (d.name == kDeviceName || d.serviceUuids.contains(kSvc)) {
        _scanSub?.cancel();
        _connect(d.id);
      }
    }, onError: (e) {
      error = 'Lỗi quét: $e';
      state = LinkState.idle;
      notifyListeners();
    });
    // Hết 15 s không thấy
    Future.delayed(const Duration(seconds: 15), () {
      if (state == LinkState.scanning) {
        _scanSub?.cancel();
        state = LinkState.idle;
        error = 'Không thấy đồng hồ. Bấm nút trên đồng hồ để bật màn hình (BLE chỉ bật khi màn hình sáng).';
        notifyListeners();
      }
    });
  }

  void _connect(String id) {
    deviceId = id;
    state = LinkState.connecting;
    error = null;
    notifyListeners();
    _connSub?.cancel();
    _connSub = _ble.connectToDevice(id: id, connectionTimeout: const Duration(seconds: 10)).listen((u) async {
      if (u.connectionState == DeviceConnectionState.connected) {
        await _onConnected();
      } else if (u.connectionState == DeviceConnectionState.disconnected) {
        _onDisconnected(u.failure?.message);
      }
    }, onError: (e) => _onDisconnected('$e'));
  }

  Future<void> _onConnected() async {
    try {
      await _ble.discoverAllServices(deviceId!);
      try {
        await _ble.requestMtu(deviceId: deviceId!, mtu: 247);
      } catch (_) {}
      for (final s in _subs) {
        await s.cancel();
      }
      _subs.clear();
      _subs.add(_ble.subscribeToCharacteristic(_q(kSvc, kEcg)).listen(_onEcg, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kSvc, kResult)).listen(_onResult, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kSvc, kStatus)).listen(_onStatus, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kSvc, kHist)).listen(_onHist, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kSvc, kLog)).listen(_onLog, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kHrSvc, kHr)).listen((v) {
        if (v.length >= 2) {
          liveHr = v[1];
          notifyListeners();
        }
      }, onError: (_) {}));
      _subs.add(_ble.subscribeToCharacteristic(_q(kBatSvc, kBat)).listen((v) {
        if (v.isNotEmpty) {
          battery = v[0];
          notifyListeners();
        }
      }, onError: (_) {}));
      try {
        battery = (await _ble.readCharacteristic(_q(kBatSvc, kBat))).first;
        _onStatus(await _ble.readCharacteristic(_q(kSvc, kStatus)));
      } catch (_) {}
      state = LinkState.connected;
      (await SharedPreferences.getInstance()).setString('device_id', deviceId!);
      notifyListeners();
      await setTime();
    } catch (e) {
      _onDisconnected('Lỗi khi kết nối: $e');
    }
  }

  void _onDisconnected(String? why) {
    state = LinkState.idle;
    if (measuring) error = 'Mất kết nối trong lúc đo';
    measuring = false;
    if (why != null && why.isNotEmpty) error ??= why;
    _histDone?.completeError('Mất kết nối');
    _histDone = null;
    _logDone?.completeError('Mất kết nối');
    _logDone = null;
    notifyListeners();
  }

  Future<void> disconnect({bool forget = false}) async {
    await _scanSub?.cancel();
    await _connSub?.cancel();
    for (final s in _subs) {
      await s.cancel();
    }
    _subs.clear();
    if (forget) (await SharedPreferences.getInstance()).remove('device_id');
    state = LinkState.idle;
    notifyListeners();
  }

  // ---------- Nhận dữ liệu ----------
  void _onEcg(List<int> v) {
    if (v.length < 4) return;
    final b = ByteData.sublistView(Uint8List.fromList(v));
    final seq = b.getUint16(0, Endian.little);
    if (seq == 0 && samples.isNotEmpty && !measuring) _resetWave(); // lần đo mới bắt đầu từ nút trên đồng hồ
    for (int i = 2; i + 1 < v.length; i += 2) {
      final x = b.getInt16(i, Endian.little).toDouble();
      samples.add(x);
      filtered.add(_filt.step(x));
    }
    if (!measuring) measuring = true; // đo bắt đầu từ nút trên đồng hồ cũng hiện sóng
    notifyListeners();
  }

  void _onResult(List<int> v) {
    final r = WatchResult.parse(v);
    if (r == null) return;
    lastResult = r;
    measuring = false;
    _resultCtl.add(r);
    notifyListeners();
  }

  void _onStatus(List<int> v) {
    try {
      final m = jsonDecode(utf8.decode(v, allowMalformed: true));
      if (m is Map<String, dynamic>) status = {...status, ...m};
      notifyListeners();
    } catch (_) {}
  }

  void _onHist(List<int> v) {
    if (v.isEmpty) return;
    final b = ByteData.sublistView(Uint8List.fromList(v));
    switch (v[0]) {
      case 1:
        if (v.length >= 3 + 16) {
          _hEcg.add(HistEcg(b.getUint32(3, Endian.little), v[7], v[8], b.getUint16(9, Endian.little),
              b.getFloat32(11, Endian.little), b.getUint32(15, Endian.little)));
        }
      case 2:
        if (v.length >= 3 + 8) {
          _hPpg.add(HistPpg(b.getUint32(3, Endian.little), v[7], v[8], b.getUint16(9, Endian.little) / 1000.0));
        }
      case 0xFF:
        _histDone?.complete((List.of(_hEcg), List.of(_hPpg)));
        _histDone = null;
    }
  }

  void _onLog(List<int> v) {
    if (v.length < 2) return;
    if (v[0] == 0xFF && v[1] == 0xFF) {
      _logDone?.complete(utf8.decode(_logBuf.takeBytes(), allowMalformed: true));
      _logDone = null;
      return;
    }
    _logBuf.add(v.sublist(2));
    logBytes += v.length - 2;
    notifyListeners();
  }

  // ---------- Lệnh ----------
  Future<void> _cmd(List<int> data) async {
    if (!connected) throw 'Chưa kết nối đồng hồ';
    await _ble.writeCharacteristicWithResponse(_q(kSvc, kCmd), value: data);
  }

  Future<void> setTime() async {
    final t = localEpochNow();
    await _cmd([Cmd.setTime, t & 0xFF, (t >> 8) & 0xFF, (t >> 16) & 0xFF, (t >> 24) & 0xFF]);
  }

  Future<void> startMeasure() async {
    _resetWave();
    lastResult = null;
    simIndex = null;
    error = null;
    measuring = true;
    notifyListeners();
    await _cmd([Cmd.measure]);
  }

  Future<void> simulate(int i) async {
    _resetWave();
    lastResult = null;
    simIndex = i;
    error = null;
    measuring = true;
    notifyListeners();
    await _cmd([Cmd.simulate, i]);
  }

  Future<(List<HistEcg>, List<HistPpg>)> syncHistory() async {
    _hEcg.clear();
    _hPpg.clear();
    _histDone = Completer();
    await _cmd([Cmd.history]);
    return _histDone!.future.timeout(const Duration(seconds: 30));
  }

  Future<void> clearWatchHistory() => _cmd([Cmd.historyClear]);

  Future<String> fetchLog() async {
    _logBuf.clear();
    logBytes = 0;
    _logDone = Completer();
    await _cmd([Cmd.log]);
    return _logDone!.future.timeout(const Duration(seconds: 90));
  }

  Future<void> clearLog() => _cmd([Cmd.logClear]);
  Future<void> ppgNow() => _cmd([Cmd.ppgNow]);
  Future<void> openPortal() => _cmd([Cmd.portal]);
  Future<void> forgetWifi() => _cmd([Cmd.wifiForget]);
  Future<void> ota({required bool install}) => _cmd([Cmd.ota, install ? 1 : 0]);

  /// Gửi WiFi qua đặc tính bắt buộc mã hoá: lần đầu Android sẽ hiện hộp thoại ghép đôi.
  Future<void> setWifi(String ssid, String pass) async {
    final s = utf8.encode(ssid), p = utf8.encode(pass);
    if (s.isEmpty || s.length > 32) throw 'Tên WiFi 1–32 byte';
    if (p.length > 64 || (p.isNotEmpty && p.length < 8)) throw 'Mật khẩu để trống hoặc 8–64 ký tự';
    if (!connected) throw 'Chưa kết nối đồng hồ';
    await _ble.writeCharacteristicWithResponse(_q(kSvc, kWifi), value: [s.length, ...s, p.length, ...p]);
  }
}
