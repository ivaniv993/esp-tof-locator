#pragma once

#include <stddef.h>

// 2D multilateration: tag position (x, y) from measured distances to
// beacons with known positions.
//
//  1. Slant -> horizontal: h = sqrt(d^2 - (z_beacon - z_tag)^2).
//  2. Initial guess by linearised least squares (subtract the first circle
//     equation from the others, solve the 2x2 normal equations).
//  3. Gauss-Newton refinement of sum (|p - b_i| - h_i)^2.
//  4. Quality: RMS of the residuals and HDOP = sqrt(trace((H^T H)^-1)),
//     H = unit vectors from the beacons to the solution.
//  5. With 4+ beacons and RMS above maxRms, every leave-one-out solution is
//     tried and the best one is kept if it gets below maxRms (one bad
//     distance, typically non-line-of-sight, is dropped).
//
// Hardware-independent.

namespace solver {

constexpr size_t kMaxAnchors = 8;

struct Anchor {
  long id = 0;
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double range = 0.0;  // measured (slant) distance, m
};

struct Options {
  double tagZ = 0.0;
  double maxRms = 2.0;
  bool rejectOutlier = true;
  int maxIterations = 15;
};

struct Fix {
  bool ok = false;
  const char* err = nullptr;  // "need 3 beacons" / "geometry" / "no convergence"
  double x = 0.0;
  double y = 0.0;
  double rms = 0.0;           // residual RMS, m
  double hdop = 0.0;
  size_t used = 0;            // anchors in the solution
  long excluded = 0;          // id of the dropped anchor, 0 = none
  int iterations = 0;
};

Fix solve(const Anchor* anchors, size_t count, const Options& options);

// HDOP of the anchor geometry seen from (x, y); infinity if degenerate.
double hdop(const Anchor* anchors, size_t count, double x, double y);

}  // namespace solver
