// Offline parameter search for the 26 x 26 pixelate grid. Test full cells,
// including blank corners, so a parameter list can serve many font pages.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
using namespace std;
constexpr int K = 13, T = 9, M = 1441;
struct Point {
  double x, y, r, dx, dy, dr;
  bool active;
};
vector<Point> points[M];

int main(int argc, char **argv) {
  if (argc < 4)
    return 2;
  int side = stoi(argv[1]), goal = stoi(argv[2]), rounds = stoi(argv[3]);
  if ((side != 2048 && side != 4096) || goal <= 0 || rounds <= 0)
    return 2;
  const double guard = .004;
  ifstream f("build/glyph-atlas/polar/rotation.bin", ios::binary);
  auto coord = [&]() {
    unsigned char b[4];
    if (!f.read((char *)b, 4))
      throw runtime_error("Missing polar_rotation.cjs output");
    return (b[0] * 65536 + b[1] * 256 + b[2] + .5) / 4194304. - 1;
  };
  for (int w = 0; w < M; w++) {
    // The binary probe pads each quadrant to 16². Its coordinates
    // are encoded relative to the centre of the unit square.
    auto &pts = points[w];
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        double dx = coord(), dy = coord(), u = (x + .5) / K, v = (y + .5) / K;
        double r = hypot(u, v),
               a = (w - 720) * acos(-1) / 180 * (1 - r) * (1 - r);
        if (r >= 1)
          continue;
        pts.push_back({u * cos(a) - v * sin(a), u * sin(a) + v * cos(a), log(r),
                       dx, dy, log(hypot(dx, dy) / r), x < T && y < T});
      }
    stable_sort(pts.begin(), pts.end(), [](Point a, Point b) {
      if (a.active != b.active)
        return a.active;
      return a.r < b.r;
    });
  }
  // Quarter-turn symmetry makes one address represent four texels.
  // Bit 0 reserves a blank, bit 1 reserves a potentially inked sample.
  // Two blanks may coincide. Ink must never be read by another slot.
  vector<uint8_t> used(side * side / 4);
  constexpr int MaxKeys = K * K * 2 * 4;
  int keys[MaxKeys], regions[MaxKeys], total = 0;
  auto test = [&](int w, int e) {
    int n = 0, region = 0;
    for (auto p : points[w]) {
      double t = e / 10000., radius = side * .5 * exp(p.r * t);
      auto add = [&](double x, double y) {
        int lx = int(x - guard), ly = int(y - guard), hx = int(x + guard),
            hy = int(y + guard);
        for (int i = lx; i <= hx; i++)
          for (int j = ly; j <= hy; j++) {
            int a = i, b = j;
            if (a < side / 2) {
              a = side - 1 - i;
              b = side - 1 - j;
            }
            if (b < side / 2) {
              int c = a;
              a = side - 1 - b;
              b = c;
            }
            int id = (a - side / 2) * (side / 2) + (b - side / 2);
            if (used[id] & (p.active ? 3 : 2))
              return false;
            keys[n] = id;
            regions[n++] = region;
          }
        return true;
      };
      if (!add(side * .5 + radius * p.x, side * .5 + radius * p.y))
        return false;
      // Apply the measured radius correction in log space.
      double sw = radius * exp(p.dr * t);
      if (!add(side * .5 + sw * p.dx, side * .5 + sw * p.dy))
        return false;
      region++;
    }
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++)
        if (keys[i] == keys[j] && regions[i] != regions[j])
          return false;
    for (int i = 0; i < n; i++)
      used[keys[i]] |= regions[i] < T * T ? 2 : 1;
    return true;
  };
  mt19937 rng(12345);
  constexpr int Eyes = 9800;
  vector<int> ids(M * Eyes);
  iota(ids.begin(), ids.end(), 0);
  shuffle(ids.begin(), ids.end(), rng);
  rounds = min(rounds, int(ids.size()));
  for (int i = 0; i < rounds && total < goal; i++) {
    int w = ids[i] % M, e = int(ids[i] / M) - 5400;
    if (test(w, e)) {
      cout << w - 720 << " " << e / 100. << "\n";
      total++;
    }
    if ((i + 1) % 1000000 == 0 || i == 99999 || i == 9999 || i == 999 ||
        total == goal)
      cerr << side << " " << i + 1 << " " << total << endl;
  }
  cerr << "found " << total << endl;
  return total == goal ? 0 : 1;
}
