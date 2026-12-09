// App Android cho đồng hồ ECG phát hiện rung nhĩ (dự án KHKT – KHÔNG phải thiết bị y tế)
import 'package:flutter/material.dart';

import 'history.dart';
import 'screens/history_screen.dart';
import 'screens/hr_screen.dart';
import 'screens/settings_screen.dart';
import 'screens/watch_screen.dart';
import 'watch.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  await HistoryStore.I.load();
  // Mỗi kết quả nhận từ đồng hồ (đo thật hoặc giả lập) -> lưu vào lịch sử điện thoại kèm sóng
  WatchBle.I.results.listen((r) => HistoryStore.I.addLive(r, List.of(WatchBle.I.samples), simIndex: WatchBle.I.simIndex));
  runApp(const EcgApp());
  WatchBle.I.connectAuto();
}

class EcgApp extends StatelessWidget {
  const EcgApp({super.key});

  @override
  Widget build(BuildContext context) {
    const seed = Color(0xFFC62828);
    return MaterialApp(
      title: 'Đồng hồ ECG',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(colorSchemeSeed: seed, useMaterial3: true),
      darkTheme: ThemeData(colorSchemeSeed: seed, brightness: Brightness.dark, useMaterial3: true),
      home: const HomePage(),
    );
  }
}

class HomePage extends StatefulWidget {
  const HomePage({super.key});
  @override
  State<HomePage> createState() => _HomePageState();
}

class _HomePageState extends State<HomePage> {
  int _tab = 0;
  static const _titles = ['Đồng hồ ECG', 'Lịch sử', 'Nhịp tim PPG', 'Cài đặt'];

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: Text(_titles[_tab])),
      body: IndexedStack(index: _tab, children: const [
        WatchScreen(),
        HistoryScreen(),
        HrScreen(),
        SettingsScreen(),
      ]),
      bottomNavigationBar: NavigationBar(
        selectedIndex: _tab,
        onDestinationSelected: (i) => setState(() => _tab = i),
        destinations: const [
          NavigationDestination(icon: Icon(Icons.watch_outlined), selectedIcon: Icon(Icons.watch), label: 'Đồng hồ'),
          NavigationDestination(icon: Icon(Icons.history), label: 'Lịch sử'),
          NavigationDestination(icon: Icon(Icons.favorite_border), selectedIcon: Icon(Icons.favorite), label: 'Nhịp tim'),
          NavigationDestination(icon: Icon(Icons.settings_outlined), selectedIcon: Icon(Icons.settings), label: 'Cài đặt'),
        ],
      ),
    );
  }
}
