using System; using System.IO; using System.IO.Compression; using System.Linq; using System.Collections.Generic; using System.Threading; using System.Threading.Tasks;

// PVRTC1 4 bpp encoder with alpha, for square power-of-two images.
public static class Pvr4Enc {
  static readonly float[] RV = { 0, .375f, .625f, 1 };
  static float Cl(double v) { return (float)(v < 0 ? 0 : v > 255 ? 255 : v); }
  public static void Init(byte[] s, int W, int H, int bx, int by, float[] A, float[] B, int o) {
    var m = new double[4]; var c = new double[16]; int n = 0;
    for (int y = by * 4 - 1; y < by * 4 + 5; y++) for (int x = bx * 4 - 1; x < bx * 4 + 5; x++) {
      int i = 4 * (((y + H) % H) * W + (x + W) % W); n++;
      for (int j = 0; j < 4; j++) { m[j] += s[i + j]; for (int k = 0; k < 4; k++) c[4 * j + k] += s[i + j] * s[i + k]; } }
    for (int j = 0; j < 4; j++) m[j] /= n;
    for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) c[4 * j + k] = c[4 * j + k] / n - m[j] * m[k];
    var v = new[] { .5, .5, .5, .5 };
    for (int t = 0; t < 8; t++) { var u = new double[4]; double l = 0; for (int j = 0; j < 4; j++) { for (int k = 0; k < 4; k++) u[j] += c[4 * j + k] * v[k]; l += u[j] * u[j]; } l = Math.Sqrt(l); if (l < 1e-6) break; for (int j = 0; j < 4; j++) v[j] = u[j] / l; }
    double lo = 1e9, hi = -1e9;
    for (int y = by * 4; y < by * 4 + 4; y++) for (int x = bx * 4; x < bx * 4 + 4; x++) { int i = 4 * (y * W + x); double t = 0; for (int k = 0; k < 4; k++) t += (s[i + k] - m[k]) * v[k]; if (t < lo) lo = t; if (t > hi) hi = t; }
    for (int k = 0; k < 4; k++) { A[o + k] = Cl(m[k] + v[k] * lo); B[o + k] = Cl(m[k] + v[k] * hi); } }
  static void Up(float[] c, int nx, int ny, int x, int y, float[] r, int o) {
    int X = x - 2, Y = y - 2, bx = X >= 0 ? X / 4 : -1, by = Y >= 0 ? Y / 4 : -1; float fx = (X - bx * 4) / 4f, fy = (Y - by * 4) / 4f;
    int x0 = (bx + nx) % nx, x1 = (bx + 1) % nx, y0 = (by + ny) % ny, y1 = (by + 1) % ny, a = 4 * (y0 * nx + x0), b = 4 * (y0 * nx + x1), d = 4 * (y1 * nx + x0), e = 4 * (y1 * nx + x1);
    for (int k = 0; k < 4; k++) r[o + k] = (c[a + k] * (1 - fx) + c[b + k] * fx) * (1 - fy) + (c[d + k] * (1 - fx) + c[e + k] * fx) * fy; }
  // Colour matters less where the picture is transparent.
  [ThreadStatic] public static float Cut; public static float Wt(byte a) { return 1 - Cut * (1 - a / 255f); }
  public static void Modulate(byte[] s, int W, int H, int nx, int ny, float[] A, float[] B, float[] ua, float[] ub, byte[] q) {
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      int i = 4 * (y * W + x); Up(A, nx, ny, x, y, ua, i); Up(B, nx, ny, x, y, ub, i); double num = 0, den = 0; float w = Wt(s[i + 3]);
      for (int k = 0; k < 4; k++) { double d = ub[i + k] - ua[i + k], g = k == 3 ? 1 : w; num += g * d * (s[i + k] - ua[i + k]); den += g * d * d; }
      double t = den < 1e-3 ? 0 : num / den; q[i / 4] = (byte)(t < .1875 ? 0 : t < .5 ? 1 : t < .8125 ? 2 : 3); } }
  public static void Fit(byte[] s, int W, int H, int nx, int ny, float[] A, float[] B, float[] ua, float[] ub, byte[] q) {
    var res = new float[4 * W * H]; for (int i = 0; i < W * H; i++) for (int k = 0; k < 4; k++) res[4 * i + k] = s[4 * i + k] - (ua[4 * i + k] * (1 - RV[q[i]]) + ub[4 * i + k] * RV[q[i]]);
    for (int pass = 0; pass < 2; pass++) for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) {
      int cx = bx * 4 + 2, cy = by * 4 + 2; var aa = new[] { 1e-3, 1e-3 }; var ab = new double[2]; var bb = new[] { 1e-3, 1e-3 }; var ra = new double[4]; var rb = new double[4];
      for (int dy = -3; dy < 4; dy++) for (int dx = -3; dx < 4; dx++) { int i = ((cy + dy + H) % H) * W + (cx + dx + W) % W; double g = (1 - Math.Abs(dx) / 4.0) * (1 - Math.Abs(dy) / 4.0), pa = g * (1 - RV[q[i]]), pb = g * RV[q[i]]; float w = Wt(s[4 * i + 3]);
        for (int z = 0; z < 2; z++) { double f = z == 1 ? 1 : w; aa[z] += f * pa * pa; ab[z] += f * pa * pb; bb[z] += f * pb * pb; }
        for (int k = 0; k < 4; k++) { double f = k == 3 ? 1 : w; ra[k] += f * pa * res[4 * i + k]; rb[k] += f * pb * res[4 * i + k]; } }
      int o = 4 * (by * nx + bx); var da = new double[4]; var db = new double[4];
      for (int k = 0; k < 4; k++) { int z = k == 3 ? 1 : 0; double det = aa[z] * bb[z] - ab[z] * ab[z]; if (det < 1e-4) continue; float na = Cl(A[o + k] + (ra[k] * bb[z] - rb[k] * ab[z]) / det), nb = Cl(B[o + k] + (rb[k] * aa[z] - ra[k] * ab[z]) / det); da[k] = na - A[o + k]; db[k] = nb - B[o + k]; A[o + k] = na; B[o + k] = nb; }
      for (int dy = -3; dy < 4; dy++) for (int dx = -3; dx < 4; dx++) { int i = ((cy + dy + H) % H) * W + (cx + dx + W) % W; double g = (1 - Math.Abs(dx) / 4.0) * (1 - Math.Abs(dy) / 4.0); float t = RV[q[i]]; for (int k = 0; k < 4; k++) res[4 * i + k] -= (float)(g * ((1 - t) * da[k] + t * db[k])); } } }
  static int Q(float v, int max) { int r = (int)(v * max / 255f + .5f); return r < 0 ? 0 : r > max ? max : r; }
  // Quantises one end colour in place and returns its 16 bits (bit 0 left clear for A).
  static uint End(float[] c, int o, bool isA) {
    int r, g, b;
    if (c[o + 3] >= 246) { r = Q(c[o], 31); g = Q(c[o + 1], 31); b = isA ? Q(c[o + 2], 15) : Q(c[o + 2], 31); int b5 = isA ? (b << 1) | (b >> 3) : b; c[o] = r * 255f / 31; c[o + 1] = g * 255f / 31; c[o + 2] = b5 * 255f / 31; c[o + 3] = 255; return (uint)(0x8000 | (r << 10) | (g << 5) | (isA ? b << 1 : b)); }
    int a = Q(c[o + 3] * 15 / 14, 7); r = Q(c[o], 15); g = Q(c[o + 1], 15); b = isA ? Q(c[o + 2], 7) : Q(c[o + 2], 15); int B5 = isA ? (b << 2) | (b >> 1) : (b << 1) | (b >> 3);
    c[o] = ((r << 1) | (r >> 3)) * 255f / 31; c[o + 1] = ((g << 1) | (g >> 3)) * 255f / 31; c[o + 2] = B5 * 255f / 31; c[o + 3] = a * 34f; return (uint)((a << 12) | (r << 8) | (g << 4) | (isA ? b << 1 : b)); }
  public static byte[] Encode(byte[] s, int W, int H, int rounds) {
    int nx = W / 4, ny = H / 4, N = nx * ny; var A = new float[4 * N]; var B = new float[4 * N]; for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) Init(s, W, H, bx, by, A, B, 4 * (by * nx + bx));
    var ua = new float[4 * W * H]; var ub = new float[4 * W * H]; var q = new byte[W * H];
    for (int r = 0; r < rounds; r++) { Modulate(s, W, H, nx, ny, A, B, ua, ub, q); Fit(s, W, H, nx, ny, A, B, ua, ub, q); }
    var c = new uint[N]; for (int n = 0; n < N; n++) c[n] = End(A, 4 * n, true) | (End(B, 4 * n, false) << 16);
    Modulate(s, W, H, nx, ny, A, B, ua, ub, q); var d = new byte[8 * N];
    for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) { uint m = 0; int sh = 0; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++, sh += 2) m |= (uint)q[(by * 4 + y) * W + bx * 4 + x] << sh; int o = 8 * Pvr.Twiddle(bx, by, nx, ny); BitConverter.GetBytes(m).CopyTo(d, o); BitConverter.GetBytes(c[by * nx + bx]).CopyTo(d, o + 4); }
    return d; }
}

// Joint rounding of the end colours: the tint counts more than the brightness, also on average over the area.
// Stone keeps its shine in the transparency, so the colour weighs the same everywhere (Cut = 0); see Levels.Cutout.
public static class Pvr4Fin {
  public static float L = 3, M = 6; static readonly float[] RV = { 0, .375f, .625f, 1 };
  static float[] Lev(int bits) { int n = 1 << bits; var r = new float[n]; for (int i = 0; i < n; i++) { int v = bits == 5 ? i : bits == 4 ? (i << 1) | (i >> 3) : (i << 2) | (i >> 1); r[i] = v * 255f / 31; } return r; }
  static readonly float[] L5 = Lev(5), L4 = Lev(4), L3 = Lev(3), LA = Enumerable.Range(0, 8).Select(i => i * 34f).ToArray();
  static int Near(float[] t, float v) { int b = 0; for (int i = 1; i < t.Length; i++) if (Math.Abs(t[i] - v) < Math.Abs(t[b] - v)) b = i; return b; }
  static void Mod(byte[] s, int W, int H, float[] ua, float[] ub, byte[] q) { for (int i = 0; i < W * H; i++) { float w = Pvr4Enc.Wt(s[4 * i + 3]), be = 1e30f; int bj = 0; for (int j = 0; j < 4; j++) { float t = RV[j]; int o = 4 * i; float r = ua[o] + (ub[o] - ua[o]) * t - s[o], g = ua[o + 1] + (ub[o + 1] - ua[o + 1]) * t - s[o + 1], b = ua[o + 2] + (ub[o + 2] - ua[o + 2]) * t - s[o + 2], a = ua[o + 3] + (ub[o + 3] - ua[o + 3]) * t - s[o + 3], m = (r + g + b) / 3; r -= m; g -= m; b -= m; float e = w * (3 * m * m + L * (r * r + g * g + b * b)) + a * a; if (e < be) { be = e; bj = j; } } q[i] = (byte)bj; } }
  public static byte[] Encode(byte[] s, int W, int H, int rounds, int fine) {
    int nx = W / 4, ny = H / 4, N = nx * ny; var E = new[] { new float[4 * N], new float[4 * N] }; for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) Pvr4Enc.Init(s, W, H, bx, by, E[0], E[1], 4 * (by * nx + bx));
    var ua = new float[4 * W * H]; var ub = new float[4 * W * H]; var q = new byte[W * H]; for (int r = 0; r < rounds; r++) { Pvr4Enc.Modulate(s, W, H, nx, ny, E[0], E[1], ua, ub, q); Pvr4Enc.Fit(s, W, H, nx, ny, E[0], E[1], ua, ub, q); }
    var K = new[] { new int[4 * N], new int[4 * N] }; var op = new[] { new bool[N], new bool[N] };
    for (int z = 0; z < 2; z++) for (int n = 0; n < N; n++) { var c = E[z]; int o = 4 * n; bool O = op[z][n] = c[o + 3] >= 246; for (int k = 0; k < 4; k++) { var t = Tab(z, O, k); int v = t == null ? 0 : Near(t, c[o + k]); K[z][o + k] = v; c[o + k] = t == null ? 255 : t[v]; } }
    Pvr4Enc.Modulate(s, W, H, nx, ny, E[0], E[1], ua, ub, q); Mod(s, W, H, ua, ub, q); var res = new float[4 * W * H]; var wt = new float[256]; for (int i = 0; i < 256; i++) wt[i] = Pvr4Enc.Wt((byte)i);
    for (int f = 0; f < fine; f++) { for (int i = 0; i < W * H; i++) for (int k = 0; k < 4; k++) res[4 * i + k] = ua[4 * i + k] * (1 - RV[q[i]]) + ub[4 * i + k] * RV[q[i]] - s[4 * i + k];
      var pi = new float[49]; var ix = new int[49]; var sr = new double[4]; var R = new double[3];
      for (int pass = 0; pass < 2; pass++) for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) for (int z = 0; z < 2; z++) { int n = by * nx + bx, o = 4 * n; bool O = op[z][n]; double sp = 1e-6, sa = 1e-6, P = 0, G = 0; Array.Clear(sr, 0, 4); Array.Clear(R, 0, 3); int cn = 0;
        for (int dy = -3; dy < 4; dy++) for (int dx = -3; dx < 4; dx++) { int i = ((by * 4 + 2 + dy + H) % H) * W + (bx * 4 + 2 + dx + W) % W; float g = (1 - Math.Abs(dx) / 4f) * (1 - Math.Abs(dy) / 4f), t = RV[q[i]], p = g * (z == 0 ? 1 - t : t), w = wt[s[4 * i + 3]]; ix[cn] = 4 * i; pi[cn++] = p; sp += w * p * p; sa += p * p; P += w * g * p; G += w * g; for (int k = 0; k < 3; k++) { double r = res[4 * i + k]; sr[k] += w * p * r; R[k] += w * g * r; } sr[3] += p * res[4 * i + 3]; }
        if (sa < .01) continue; double sm = (sr[0] + sr[1] + sr[2]) / 3, rm = (R[0] + R[1] + R[2]) / 3; double be = -1e-3; int b0 = 0, b1 = 0, b2 = 0; var T0 = Tab(z, O, 0); var T2 = Tab(z, O, 2); int k0 = K[z][o], k1 = K[z][o + 1], k2 = K[z][o + 2]; double qa = L * sp + M * P * P / G;
        for (int a0 = -1; a0 < 2; a0++) { if (k0 + a0 < 0 || k0 + a0 >= T0.Length) continue; double d0 = T0[k0 + a0] - T0[k0]; for (int a1 = -1; a1 < 2; a1++) { if (k1 + a1 < 0 || k1 + a1 >= T0.Length) continue; double d1 = T0[k1 + a1] - T0[k1]; for (int a2 = -1; a2 < 2; a2++) { if (k2 + a2 < 0 || k2 + a2 >= T2.Length) continue; double d2 = T2[k2 + a2] - T2[k2], dm = (d0 + d1 + d2) / 3, x = d0 - dm, y = d1 - dm, v = d2 - dm;
          double er = 3 * (2 * dm * sm + dm * dm * sp) + 2 * L * (x * (sr[0] - sm) + y * (sr[1] - sm) + v * (sr[2] - sm)) + 2 * M * P / G * (x * (R[0] - rm) + y * (R[1] - rm) + v * (R[2] - rm)) + qa * (x * x + y * y + v * v); if (er < be) { be = er; b0 = a0; b1 = a1; b2 = a2; } } } }
        int b3 = 0; if (!O) { double ba = -1e-3; for (int a3 = -1; a3 < 2; a3 += 2) { int k = K[z][o + 3] + a3; if (k < 0 || k > 7) continue; double d = a3 * 34.0, er = 2 * d * sr[3] + d * d * sa; if (er < ba) { ba = er; b3 = a3; } } }
        if (b0 == 0 && b1 == 0 && b2 == 0 && b3 == 0) continue; var bb = new[] { b0, b1, b2, b3 }; for (int k = 0; k < 4; k++) if (bb[k] != 0) { var t = Tab(z, O, k); int v = K[z][o + k] += bb[k]; float d = t[v] - E[z][o + k]; E[z][o + k] = t[v]; for (int i = 0; i < 49; i++) res[ix[i] + k] += pi[i] * d; } }
      Pvr4Enc.Modulate(s, W, H, nx, ny, E[0], E[1], ua, ub, q); Mod(s, W, H, ua, ub, q); }
    var d8 = new byte[8 * N]; for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) { uint m = 0; int sh = 0; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++, sh += 2) m |= (uint)q[(by * 4 + y) * W + bx * 4 + x] << sh; int n = by * nx + bx, o = 8 * Pvr.Twiddle(bx, by, nx, ny); BitConverter.GetBytes(m).CopyTo(d8, o); BitConverter.GetBytes(Pack(0, op[0][n], K[0], 4 * n) | (Pack(1, op[1][n], K[1], 4 * n) << 16)).CopyTo(d8, o + 4); }
    return d8; }
  static float[] Tab(int z, bool O, int k) { return k == 3 ? (O ? null : LA) : k == 2 && z == 0 ? (O ? L4 : L3) : O ? L5 : L4; }
  static uint Pack(int z, bool O, int[] K, int o) { uint b = (uint)(z == 0 ? K[o + 2] << 1 : K[o + 2]); return O ? (uint)(0x8000 | (K[o] << 10) | (K[o + 1] << 5)) | b : (uint)((K[o + 3] << 12) | (K[o] << 8) | (K[o + 1] << 4)) | b; }
}

// DXT1 (opaque) and DXT5 (alpha), any size.
public static class Dxt {
  static int P565(double[] c) { return ((int)(Cl(c[0]) * 31 / 255 + .5) << 11) | ((int)(Cl(c[1]) * 63 / 255 + .5) << 5) | (int)(Cl(c[2]) * 31 / 255 + .5); }
  static double Cl(double v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
  static void U565(int c, int[] r, int o) { int a = c >> 11, b = (c >> 5) & 63, d = c & 31; r[o] = (a << 3) | (a >> 2); r[o + 1] = (b << 2) | (b >> 4); r[o + 2] = (d << 3) | (d >> 2); }
  static void Pal(int c0, int c1, int[] p) { U565(c0, p, 0); U565(c1, p, 3); for (int k = 0; k < 3; k++) { p[6 + k] = (2 * p[k] + p[3 + k]) / 3; p[9 + k] = (p[k] + 2 * p[3 + k]) / 3; } }
  static double Try(byte[] b, double[] e0, double[] e1, int[] p, out int c0, out int c1, out uint idx) {
    c0 = P565(e0); c1 = P565(e1); if (c0 < c1) { int t = c0; c0 = c1; c1 = t; } Pal(c0, c1, p); idx = 0; double err = 0;
    for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0, be = 1e18; int bj = 0; for (int j = 0; j < (c0 == c1 ? 1 : 4); j++) { double e = 0; for (int k = 0; k < 3; k++) { double d = p[3 * j + k] - b[4 * i + k]; e += d * d; } if (e < be) { be = e; bj = j; } } err += w * be; idx |= (uint)bj << (2 * i); }
    return err; }
  static readonly double[] TW = { 1, 0, 2 / 3.0, 1 / 3.0 };
  static void Color(byte[] b, byte[] d, int o) {
    var m = new double[3]; var c = new double[9]; double n = 0;
    for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0; n += w; for (int j = 0; j < 3; j++) { m[j] += w * b[4 * i + j]; for (int k = 0; k < 3; k++) c[3 * j + k] += w * b[4 * i + j] * b[4 * i + k]; } }
    for (int j = 0; j < 3; j++) m[j] /= n; for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) c[3 * j + k] = c[3 * j + k] / n - m[j] * m[k];
    var v = new[] { .58, .58, .58 }; for (int t = 0; t < 8; t++) { var u = new double[3]; double l = 0; for (int j = 0; j < 3; j++) { for (int k = 0; k < 3; k++) u[j] += c[3 * j + k] * v[k]; l += u[j] * u[j]; } l = Math.Sqrt(l); if (l < 1e-6) break; for (int j = 0; j < 3; j++) v[j] = u[j] / l; }
    double lo = 1e9, hi = -1e9; for (int i = 0; i < 16; i++) { double t = 0; for (int k = 0; k < 3; k++) t += (b[4 * i + k] - m[k]) * v[k]; if (t < lo) lo = t; if (t > hi) hi = t; }
    var e0 = new double[3]; var e1 = new double[3]; for (int k = 0; k < 3; k++) { e0[k] = m[k] + v[k] * hi; e1[k] = m[k] + v[k] * lo; }
    var p = new int[12]; int c0, c1; uint ix; double best = Try(b, e0, e1, p, out c0, out c1, out ix);
    for (int r = 0; r < 3 && c0 != c1; r++) { double aa = 1e-6, ab = 0, bb = 1e-6; var ra = new double[3]; var rb = new double[3]; for (int i = 0; i < 16; i++) { double w = .05 + b[4 * i + 3] / 255.0, x = TW[(ix >> (2 * i)) & 3], y = 1 - x; aa += w * x * x; ab += w * x * y; bb += w * y * y; for (int k = 0; k < 3; k++) { ra[k] += w * x * b[4 * i + k]; rb[k] += w * y * b[4 * i + k]; } }
      double det = aa * bb - ab * ab; if (det < 1e-4) break; for (int k = 0; k < 3; k++) { e0[k] = (ra[k] * bb - rb[k] * ab) / det; e1[k] = (rb[k] * aa - ra[k] * ab) / det; } int n0, n1; uint ni; double e = Try(b, e0, e1, p, out n0, out n1, out ni); if (e >= best) break; best = e; c0 = n0; c1 = n1; ix = ni; }
    d[o] = (byte)c0; d[o + 1] = (byte)(c0 >> 8); d[o + 2] = (byte)c1; d[o + 3] = (byte)(c1 >> 8); BitConverter.GetBytes(ix).CopyTo(d, o + 4); }
  static void Alpha(byte[] b, byte[] d, int o) { int lo = 255, hi = 0; for (int i = 0; i < 16; i++) { int a = b[4 * i + 3]; if (a < lo) lo = a; if (a > hi) hi = a; } d[o] = (byte)hi; d[o + 1] = (byte)lo; if (hi == lo) return; ulong bits = 0;
    for (int i = 0; i < 16; i++) { int t = ((b[4 * i + 3] - lo) * 14 + (hi - lo)) / (2 * (hi - lo)); int ix = t == 7 ? 0 : t == 0 ? 1 : 8 - t; bits |= (ulong)ix << (3 * i); } for (int k = 0; k < 6; k++) d[o + 2 + k] = (byte)(bits >> (8 * k)); }
  public static byte[] Encode(byte[] s, int W, int H, bool alpha) { int nx = (W + 3) / 4, ny = (H + 3) / 4, z = alpha ? 16 : 8; var d = new byte[nx * ny * z]; var b = new byte[64];
    for (int by = 0; by < ny; by++) for (int bx = 0; bx < nx; bx++) { for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) Buffer.BlockCopy(s, 4 * (Math.Min(by * 4 + y, H - 1) * W + Math.Min(bx * 4 + x, W - 1)), b, 4 * (4 * y + x), 4); int o = z * (by * nx + bx); if (alpha) Alpha(b, d, o); else for (int i = 0; i < 16; i++) b[4 * i + 3] = 255; Color(b, d, o + z - 8); } return d; }
  public static byte[] Decode(byte[] d, int W, int H, bool alpha) { var r = new byte[4 * W * H]; int nx = (W + 3) / 4, z = alpha ? 16 : 8; var p = new int[12];
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int o = z * ((y / 4) * nx + x / 4), i = (y & 3) * 4 + (x & 3), a = 255; if (alpha) { int a0 = d[o], a1 = d[o + 1]; ulong bits = 0; for (int k = 0; k < 6; k++) bits |= (ulong)d[o + 2 + k] << (8 * k); int t = (int)(bits >> (3 * i)) & 7; a = t == 0 ? a0 : t == 1 ? a1 : a0 > a1 ? ((8 - t) * a0 + (t - 1) * a1) / 7 : a0; o += 8; }
      Pal(d[o] | (d[o + 1] << 8), d[o + 2] | (d[o + 3] << 8), p); int j = (int)(BitConverter.ToUInt32(d, o + 4) >> (2 * i)) & 3, q = 4 * (y * W + x); for (int k = 0; k < 3; k++) r[q + k] = (byte)p[3 * j + k]; r[q + 3] = (byte)a; } return r; }
}


// Infinity Blade 2: converts the textures, read straight from
// the .tfc files inside the APK (never modified). Output: textures.bin and
// textures.tbl, the same files as for the first game (formats: 1 PVRTC 2 bpp,
// 2 PVRTC 4 bpp, 3 DXT1, 4 DXT5), found by the loader from a hash of the
// original bytes.
public static class Levels {
  public class Lev { public int W, H, Fl, Count, Disk; public long Off; }
  public class Tx { public string Pkg, Path, Fmt, Tfc; public List<Lev> L = new List<Lev>(); }
  public class Item { public string Name; public int W, H, Block, Fmt, Bad, MeasuredAt, Src, Dst; public double Rgb, Alpha; }
  public static List<Item> Report = new List<Item>(); public static List<string> Notes = new List<string>(); public static int Done, Count, Skipped; public static long Pixels;
  static object gate = new object(); static Dictionary<ulong, long[]> table = new Dictionary<ulong, long[]>(); static HashSet<ulong> busy = new HashSet<ulong>(); static FileStream side; static string cache;
  public static Dictionary<string, long> Base = new Dictionary<string, long>(); static string apk;
  public static ulong Hash(byte[] b) { int n = b.Length; ulong h = 14695981039346656037UL ^ (ulong)n; int k = n & ~7; for (int i = 0; i < k; i += 8) { h ^= BitConverter.ToUInt64(b, i); h *= 1099511628211UL; h ^= h >> 29; } return h; }
  public static List<Tx> Load(string tsv, string[] pkgs) { var r = new List<Tx>(); foreach (var line in File.ReadLines(tsv).Skip(1)) { var c = line.Split('\t'); string p = System.IO.Path.GetFileNameWithoutExtension(c[0]); if (pkgs != null && !pkgs.Contains(p, StringComparer.OrdinalIgnoreCase)) continue;
      var t = new Tx { Pkg = p, Path = c[1], Fmt = c[3], Tfc = c[5] }; foreach (var l in c[10].Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries)) { var q = l.Split(':'); var d = q[0].Split('x'); t.L.Add(new Lev { W = int.Parse(d[0]), H = int.Parse(d[1]), Fl = int.Parse(q[1]), Count = int.Parse(q[2]), Disk = int.Parse(q[3]), Off = long.Parse(q[4]) }); } r.Add(t); } return r; }
  static byte[] Inflate(byte[] b) { int bs = BitConverter.ToInt32(b, 4), ut = BitConverter.ToInt32(b, 12); if (BitConverter.ToUInt32(b, 0) != 0x9E2A83C1u) throw new Exception("no chunk mark"); int nb = (ut + bs - 1) / bs, ip = 16 + 8 * nb, op = 0; var d = new byte[ut]; for (int i = 0; i < nb; i++) { int cs = BitConverter.ToInt32(b, 16 + 8 * i), us = BitConverter.ToInt32(b, 20 + 8 * i); using (var ds = new DeflateStream(new MemoryStream(b, ip + 2, cs - 2), CompressionMode.Decompress)) { int g = 0; while (g < us) { int k = ds.Read(d, op + g, us - g); if (k <= 0) throw new Exception("short data"); g += k; } } ip += cs; op += us; } return d; }
  public static byte[] Data(FileStream f, Tx t, Lev l) { if (l.Fl != 3 || l.Disk <= 0 || !Base.ContainsKey(t.Tfc)) return null; var b = new byte[l.Disk]; f.Seek(Base[t.Tfc] + l.Off, SeekOrigin.Begin); int g = 0; while (g < b.Length) { int k = f.Read(b, g, b.Length - g); if (k <= 0) throw new Exception("end of file"); g += k; } b = Inflate(b); if (b.Length != l.Count) throw new Exception("size " + b.Length + " for " + l.Count); return b; }
  // The block size is not written anywhere: it follows from the size of the data.
  public static int Block(Lev l) { foreach (int bs in new[] { 8, 6, 5, 4 }) { long n = 16L * ((l.W + bs - 1) / bs) * ((l.H + bs - 1) / bs); if (n == l.Count) return bs; } return 0; }
  public static FileStream Open(string a) { apk = a; return new FileStream(a, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16); }
  // Transparency means two things here: shine (stone, metal, helmets) or a shape cut out of the picture. Nothing in the
  // pixels tells them apart, so the cut-outs that lost their outline are named: there, colour nobody sees weighs little.
  static readonly System.Text.RegularExpressions.Regex Cuts = new System.Text.RegularExpressions.Regex(@"^(IB2_Env_Skybox\..*(T_Castle|T_CastleVine|T_Dam|T_MountainRangeMap|MountainRangeTerrace|T_MountainRangeOPTMZ|MountainRangeOPTMZOpening)|IB2_DamBase\.Materials\.T_Dam_MidGround_Mtns|IB2_Asia_Architecture\.Materials\.T_BuildingCardsCold_D|IB2_Asia\.Materials\.(RainDrop|Rain01|T_Asia_light_D)|IB2_PropsOrganic\.Materials\.(T_Grass_Light|T_DeadBush_InLight)|IB2_PropsInterior\.Textures\.T_CandlesFlame_D|IB2_ClashTest\.T_Lightning_D|EngineMaterials\.OrientParticle|B_FX_Env\.(Fire\.(T_LavaGlobs_4X6|T_Fire_subUV_6X6)|Water\.(Water_Splash_sub01|Water_splash_12a)))$");
  public static float Cutout(string path) { return Cuts.IsMatch(path) ? .9f : path == "IB2_Nest.Textures.T_Grass_Opaque" || path == "IB2_DamBase.Materials.T_DamCastle_D" ? .75f : 0; } // the last two: role unknown, half way
  static byte[] Enc(int f, byte[] px, int w, int h) { return f == 1 ? PvrEnc.Encode2Fin(px, w, h, 3, 3) : f == 2 ? Pvr4Fin.Encode(px, w, h, 3, 3) : Dxt.Encode(px, w, h, f == 4); }
  public static byte[] Dec(int f, byte[] d, int w, int h) { return f == 1 ? Pvr.Decode(d, w, h, 2) : f == 2 ? Pvr.Decode(d, w, h, 4) : Dxt.Decode(d, w, h, f == 4); }
  static bool Fits(int f, int w, int h) { return f == 1 ? w >= 16 && h >= 16 : f == 2 ? w >= 8 && h >= 8 : w >= 4 && h >= 4; }
  // As for the first game: 2 bits per pixel stay 2 when opaque, 4 with transparency; what the game keeps finer goes to DXT.
  public static bool Fine; // trial: DXT5 (twice the size) instead of PVRTC 4 bits for what has transparency
  public static int Choose(int bs, int W, int H, bool alpha) { if (W != H || (W & (W - 1)) != 0 || bs != 8) return alpha ? 4 : 3; return alpha ? (Fine ? 4 : 2) : 1; }
  static void One(FileStream f, Tx t) {
    int a = 0; while (a < t.L.Count && (t.L[a].Fl != 3 || t.L[a].Disk <= 0)) a++; if (a == t.L.Count) { Interlocked.Increment(ref Skipped); lock (gate) Notes.Add(t.Pkg + " " + t.Path + ": no level in a .tfc file"); return; }
    int s = a; while (s + 1 < t.L.Count && t.L[s].W > 512) s++; int bs = Block(t.L[s]); if (bs == 0) { Interlocked.Increment(ref Skipped); lock (gate) Notes.Add(t.Pkg + " " + t.Path + ": not ASTC, " + t.L[s].W + "x" + t.L[s].H + " " + t.L[s].Count + " bytes"); return; }
    var ref0 = Astc.Decode(Data(f, t, t.L[s]), t.L[s].W, t.L[s].H, bs, bs); bool alpha = false; for (int k = 3; k < ref0.Length; k += 4) if (ref0[k] < 250) { alpha = true; break; }
    int fm = Choose(bs, t.L[a].W, t.L[a].H, alpha); float cut = fm == 2 ? Cutout(t.Path) : 0; Pvr4Enc.Cut = cut;
    for (int i = a; i < t.L.Count; i++) { var l = t.L[i]; if (!Fits(fm, l.W, l.H)) break; var src = Data(f, t, l); if (src == null) continue; ulong hs = Hash(src); while (true) { lock (busy) if (busy.Add(hs)) break; Thread.Sleep(5); }
      try { string file = System.IO.Path.Combine(cache, hs.ToString("x16") + "." + fm + (cut > 0 ? "c" : fm <= 2 ? "b" : "")); byte[] enc; if (File.Exists(file)) enc = File.ReadAllBytes(file); else { var px = Astc.Decode(src, l.W, l.H, bs, bs); enc = Enc(fm, px, l.W, l.H); if (l.W >= 1024) GC.Collect(); Interlocked.Add(ref Pixels, l.W * l.H); File.WriteAllBytes(file + ".tmp", enc); File.Move(file + ".tmp", file); }
        lock (gate) if (!table.ContainsKey(hs)) { if (side.Position + enc.Length > uint.MaxValue - 1) throw new Exception("textures.bin over 4 GB"); table[hs] = new long[] { fm, side.Position, enc.Length }; side.Write(enc, 0, enc.Length); }
        if (i == s) { var back = Dec(fm, enc, l.W, l.H); lock (gate) Report.Add(new Item { Name = t.Pkg + "." + t.Path, W = t.L[a].W, H = t.L[a].H, Block = bs, Fmt = fm, MeasuredAt = l.W, Src = src.Length, Dst = enc.Length, Rgb = Img.Psnr(ref0, back, 0), Alpha = Img.Psnr(ref0, back, 3) }); }
      } finally { lock (busy) busy.Remove(hs); } } }
  public static void Run(string a, string tsv, string[] pkgs, string outDir, string cacheDir, int threads) { apk = a; cache = cacheDir; Directory.CreateDirectory(cache); Directory.CreateDirectory(outDir); var all = Load(tsv, pkgs).OrderByDescending(t => t.L.Count > 0 ? t.L[0].W : 0).ToList(); Count = all.Count; side = File.Create(System.IO.Path.Combine(outDir, "textures.bin")); int next = -1;
    Task.WaitAll(Enumerable.Range(0, threads).Select(_ => Task.Factory.StartNew(() => { using (var f = Open(a)) { int i; while ((i = Interlocked.Increment(ref next)) < all.Count) { try { One(f, all[i]); } catch (Exception e) { lock (gate) Notes.Add("ERROR " + all[i].Pkg + " " + all[i].Path + ": " + e.Message); } Interlocked.Increment(ref Done); } } }, TaskCreationOptions.LongRunning)).ToArray()); side.Close();
    using (var w = new BinaryWriter(File.Create(System.IO.Path.Combine(outDir, "textures.tbl")))) { w.Write(0x58455442u); w.Write(table.Count); foreach (var e in table.OrderBy(e => e.Key)) { w.Write(e.Key); w.Write((uint)e.Value[1]); w.Write((uint)e.Value[2] | ((uint)e.Value[0] << 28)); } } }
}