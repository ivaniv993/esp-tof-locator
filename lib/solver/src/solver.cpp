#include "solver.h"

#include <math.h>

namespace solver {

namespace {

// Relative determinant threshold for "the beacons are (nearly) collinear".
constexpr double kDegenerate = 1e-9;
constexpr double kStepDoneM = 1e-4;
constexpr double kStepGoodEnoughM = 1e-2;

struct Point {
  long id;
  double x, y;
  double h;  // horizontal distance
};

bool solve2x2(double a, double b, double c, double r0, double r1, double* x0, double* x1) {
  // [a b; b c] [x0 x1]^T = [r0 r1]^T
  const double det = a * c - b * b;
  const double scale = (a + c) * (a + c);
  if (!(scale > 0.0) || det <= kDegenerate * scale) return false;
  *x0 = (c * r0 - b * r1) / det;
  *x1 = (a * r1 - b * r0) / det;
  return true;
}

double pointHdop(const Point* p, size_t n, double x, double y) {
  double a = 0, b = 0, c = 0;
  for (size_t i = 0; i < n; ++i) {
    const double dx = x - p[i].x, dy = y - p[i].y;
    const double d = sqrt(dx * dx + dy * dy);
    if (d < 1e-9) continue;
    const double ux = dx / d, uy = dy / d;
    a += ux * ux;
    b += ux * uy;
    c += uy * uy;
  }
  const double det = a * c - b * b;
  if (det <= kDegenerate * (a + c) * (a + c) || det <= 0.0) return INFINITY;
  return sqrt((a + c) / det);
}

Fix solvePoints(const Point* p, size_t n, const Options& opt) {
  Fix fix;
  fix.used = n;
  if (n < 3) {
    fix.err = "need 3 beacons";
    return fix;
  }

  // 2. Linearised initial guess.
  double a = 0, b = 0, c = 0, r0 = 0, r1 = 0;
  for (size_t i = 1; i < n; ++i) {
    const double ax = 2.0 * (p[i].x - p[0].x);
    const double ay = 2.0 * (p[i].y - p[0].y);
    const double rhs = p[0].h * p[0].h - p[i].h * p[i].h + p[i].x * p[i].x - p[0].x * p[0].x +
                       p[i].y * p[i].y - p[0].y * p[0].y;
    a += ax * ax;
    b += ax * ay;
    c += ay * ay;
    r0 += ax * rhs;
    r1 += ay * rhs;
  }
  double x = 0, y = 0;
  if (!solve2x2(a, b, c, r0, r1, &x, &y)) {
    fix.err = "geometry";
    return fix;
  }

  // 3. Gauss-Newton.
  double step = INFINITY;
  int it = 0;
  for (; it < opt.maxIterations && step > kStepDoneM; ++it) {
    double ja = 0, jb = 0, jc = 0, g0 = 0, g1 = 0;
    for (size_t i = 0; i < n; ++i) {
      const double dx = x - p[i].x, dy = y - p[i].y;
      const double d = sqrt(dx * dx + dy * dy);
      if (d < 1e-6) continue;  // on top of a beacon: gradient undefined
      const double ux = dx / d, uy = dy / d;
      const double res = d - p[i].h;
      ja += ux * ux;
      jb += ux * uy;
      jc += uy * uy;
      g0 += ux * res;
      g1 += uy * res;
    }
    double sx = 0, sy = 0;
    if (!solve2x2(ja, jb, jc, -g0, -g1, &sx, &sy)) break;  // keep the current estimate
    x += sx;
    y += sy;
    step = sqrt(sx * sx + sy * sy);
  }
  fix.iterations = it;
  if (!isfinite(x) || !isfinite(y)) {
    fix.err = "no convergence";
    return fix;
  }
  if (step > kStepGoodEnoughM && step != INFINITY) {
    fix.err = "no convergence";
    return fix;
  }

  // 4. Quality.
  double sum = 0;
  for (size_t i = 0; i < n; ++i) {
    const double dx = x - p[i].x, dy = y - p[i].y;
    const double res = sqrt(dx * dx + dy * dy) - p[i].h;
    sum += res * res;
  }
  fix.ok = true;
  fix.x = x;
  fix.y = y;
  fix.rms = sqrt(sum / n);
  fix.hdop = pointHdop(p, n, x, y);
  return fix;
}

}  // namespace

double hdop(const Anchor* anchors, size_t count, double x, double y) {
  Point p[kMaxAnchors];
  if (count > kMaxAnchors) count = kMaxAnchors;
  for (size_t i = 0; i < count; ++i) p[i] = {anchors[i].id, anchors[i].x, anchors[i].y, 0.0};
  return pointHdop(p, count, x, y);
}

Fix solve(const Anchor* anchors, size_t count, const Options& options) {
  if (count > kMaxAnchors) count = kMaxAnchors;

  // 1. Slant -> horizontal distance.
  Point p[kMaxAnchors];
  for (size_t i = 0; i < count; ++i) {
    const double d = anchors[i].range > 0.0 ? anchors[i].range : 0.0;
    const double dz = anchors[i].z - options.tagZ;
    const double h2 = d * d - dz * dz;
    p[i] = {anchors[i].id, anchors[i].x, anchors[i].y, h2 > 0.0 ? sqrt(h2) : 0.0};
  }

  Fix fix = solvePoints(p, count, options);

  // 5. Drop one bad distance if that explains the residual.
  if (options.rejectOutlier && count >= 4 && fix.ok && fix.rms > options.maxRms) {
    Fix best;
    long bestId = 0;
    for (size_t k = 0; k < count; ++k) {
      Point sub[kMaxAnchors];
      size_t m = 0;
      for (size_t i = 0; i < count; ++i) {
        if (i != k) sub[m++] = p[i];
      }
      const Fix f = solvePoints(sub, m, options);
      if (f.ok && (!best.ok || f.rms < best.rms)) {
        best = f;
        bestId = p[k].id;
      }
    }
    if (best.ok && best.rms <= options.maxRms) {
      best.excluded = bestId;
      return best;
    }
  }
  return fix;
}

}  // namespace solver
