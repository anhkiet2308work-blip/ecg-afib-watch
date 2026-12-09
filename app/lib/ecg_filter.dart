// Bộ lọc hiển thị – CÙNG hệ số với firmware (lib/ecg_dsp/src/ecg_filter_coeffs.h, fs = 300 Hz):
// Butterworth thông dải 0.5–40 Hz (2 biquad) + notch 50 Hz Q=30, dạng Direct Form II chuyển vị.
class _Biquad {
  final double b0, b1, b2, a1, a2;
  double z1 = 0, z2 = 0;
  _Biquad(this.b0, this.b1, this.b2, this.a1, this.a2);
  double step(double x) {
    final y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
}

class EcgFilter {
  final List<_Biquad> _s = [
    _Biquad(1.062558998e-01, 2.125117997e-01, 1.062558998e-01, -8.916926890e-01, 3.200598198e-01),
    _Biquad(1.0, -2.0, 1.0, -1.985196416e+00, 9.853078295e-01),
    _Biquad(9.828443874e-01, -9.828443874e-01, 9.828443874e-01, -9.828443874e-01, 9.656887748e-01),
  ];
  double? _x0;

  double step(double x) {
    _x0 ??= x; // trừ mức DC ban đầu để tránh quá độ
    var y = x - _x0!;
    for (final s in _s) {
      y = s.step(y);
    }
    return y;
  }

  static List<double> filterAll(List<double> x) {
    final f = EcgFilter();
    return [for (final v in x) f.step(v)];
  }
}
