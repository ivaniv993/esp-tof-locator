#include <math.h>
#include <unity.h>

#include "solver.h"

void setUp() {}
void tearDown() {}

namespace {

// Square of 4 beacons, 20 m side.
const double kSquare[4][2] = {{0.0, 0.0}, {20.0, 0.0}, {20.0, 20.0}, {0.0, 20.0}};

size_t anchorsFor(double tx, double ty, solver::Anchor* out, size_t count = 4, const double* noise = nullptr,
                  double beaconZ = 0.0, double tagZ = 0.0) {
  for (size_t i = 0; i < count; ++i) {
    out[i].id = static_cast<long>(i + 1);
    out[i].x = kSquare[i][0];
    out[i].y = kSquare[i][1];
    out[i].z = beaconZ;
    const double dx = tx - out[i].x, dy = ty - out[i].y, dz = beaconZ - tagZ;
    out[i].range = sqrt(dx * dx + dy * dy + dz * dz) + (noise != nullptr ? noise[i] : 0.0);
  }
  return count;
}

}  // namespace

void test_exact_ranges_give_exact_position() {
  solver::Anchor a[4];
  const double points[][2] = {{5.0, 7.0}, {10.0, 10.0}, {19.0, 1.0}, {-8.0, 25.0}, {0.5, 0.5}};
  for (const auto& p : points) {
    anchorsFor(p[0], p[1], a);
    const solver::Fix f = solver::solve(a, 4, solver::Options());
    TEST_ASSERT_TRUE(f.ok);
    TEST_ASSERT_DOUBLE_WITHIN(1e-3, p[0], f.x);
    TEST_ASSERT_DOUBLE_WITHIN(1e-3, p[1], f.y);
    TEST_ASSERT_DOUBLE_WITHIN(1e-3, 0.0, f.rms);
    TEST_ASSERT_EQUAL_UINT(4, f.used);
    TEST_ASSERT_EQUAL(0, f.excluded);
  }
}

void test_three_beacons_are_enough() {
  solver::Anchor a[3];
  anchorsFor(6.0, 13.0, a, 3);
  const solver::Fix f = solver::solve(a, 3, solver::Options());
  TEST_ASSERT_TRUE(f.ok);
  TEST_ASSERT_DOUBLE_WITHIN(1e-3, 6.0, f.x);
  TEST_ASSERT_DOUBLE_WITHIN(1e-3, 13.0, f.y);
}

void test_too_few_and_collinear() {
  solver::Anchor a[4];
  anchorsFor(5.0, 5.0, a);
  TEST_ASSERT_EQUAL_STRING("need 3 beacons", solver::solve(a, 2, solver::Options()).err);
  TEST_ASSERT_FALSE(solver::solve(a, 0, solver::Options()).ok);

  // all beacons on one line
  solver::Anchor line[3];
  for (int i = 0; i < 3; ++i) {
    line[i].id = i + 1;
    line[i].x = 10.0 * i;
    line[i].y = 0.0;
    line[i].range = 5.0;
  }
  const solver::Fix f = solver::solve(line, 3, solver::Options());
  TEST_ASSERT_FALSE(f.ok);
  TEST_ASSERT_EQUAL_STRING("geometry", f.err);

  // positions never entered (all at 0,0)
  solver::Anchor same[4] = {};
  for (int i = 0; i < 4; ++i) same[i].range = 3.0;
  TEST_ASSERT_EQUAL_STRING("geometry", solver::solve(same, 4, solver::Options()).err);
}

void test_noise_gives_small_error_and_rms() {
  solver::Anchor a[4];
  const double noise[] = {0.3, -0.2, 0.25, -0.35};
  anchorsFor(8.0, 12.0, a, 4, noise);
  const solver::Fix f = solver::solve(a, 4, solver::Options());
  TEST_ASSERT_TRUE(f.ok);
  TEST_ASSERT_DOUBLE_WITHIN(0.6, 8.0, f.x);
  TEST_ASSERT_DOUBLE_WITHIN(0.6, 12.0, f.y);
  TEST_ASSERT_TRUE(f.rms > 0.0 && f.rms < 0.4);
  TEST_ASSERT_EQUAL(0, f.excluded);
}

void test_one_nlos_beacon_is_dropped() {
  solver::Anchor a[4];
  const double noise[] = {0.05, 6.0, -0.05, 0.02};  // beacon 2 behind a wall: much longer
  anchorsFor(7.0, 9.0, a, 4, noise);
  solver::Options opt;
  opt.maxRms = 1.0;
  const solver::Fix f = solver::solve(a, 4, opt);
  TEST_ASSERT_TRUE(f.ok);
  TEST_ASSERT_EQUAL(2, f.excluded);
  TEST_ASSERT_EQUAL_UINT(3, f.used);
  TEST_ASSERT_DOUBLE_WITHIN(0.2, 7.0, f.x);
  TEST_ASSERT_DOUBLE_WITHIN(0.2, 9.0, f.y);

  opt.rejectOutlier = false;
  const solver::Fix kept = solver::solve(a, 4, opt);
  TEST_ASSERT_EQUAL(0, kept.excluded);
  TEST_ASSERT_TRUE(kept.rms > 1.0);
}

void test_height_difference_is_removed() {
  solver::Anchor a[4];
  anchorsFor(12.0, 4.0, a, 4, nullptr, 11.0, 1.0);  // beacons on 10 m masts
  solver::Options opt;
  opt.tagZ = 1.0;
  const solver::Fix f = solver::solve(a, 4, opt);
  TEST_ASSERT_TRUE(f.ok);
  TEST_ASSERT_DOUBLE_WITHIN(1e-3, 12.0, f.x);
  TEST_ASSERT_DOUBLE_WITHIN(1e-3, 4.0, f.y);

  opt.tagZ = 11.0;  // ignoring the height difference: slant ranges taken as horizontal
  opt.rejectOutlier = false;
  const solver::Fix biased = solver::solve(a, 4, opt);
  TEST_ASSERT_TRUE(fabs(biased.x - 12.0) + fabs(biased.y - 4.0) > 0.5 || biased.rms > 0.5);
}

void test_hdop_reflects_geometry() {
  solver::Anchor a[4];
  anchorsFor(10.0, 10.0, a);
  const double centre = solver::hdop(a, 4, 10.0, 10.0);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 1.0, centre);  // 4 beacons at right angles
  const double outside = solver::hdop(a, 4, 200.0, 10.0);
  TEST_ASSERT_TRUE(outside > 5.0 * centre);
  const solver::Fix f = solver::solve(a, 4, solver::Options());
  TEST_ASSERT_DOUBLE_WITHIN(1e-3, centre, f.hdop);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_exact_ranges_give_exact_position);
  RUN_TEST(test_three_beacons_are_enough);
  RUN_TEST(test_too_few_and_collinear);
  RUN_TEST(test_noise_gives_small_error_and_rms);
  RUN_TEST(test_one_nlos_beacon_is_dropped);
  RUN_TEST(test_height_difference_is_removed);
  RUN_TEST(test_hdop_reflects_geometry);
  return UNITY_END();
}
