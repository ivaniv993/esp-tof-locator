#include <math.h>
#include <unity.h>

#include "geo.h"

void setUp() {}
void tearDown() {}

namespace {

geo::Origin kyiv() {
  geo::Origin o;
  o.lat = 50.4501;
  o.lon = 30.5234;
  o.alt = 0.0;
  return o;
}

geo::Geodetic point(double lat, double lon, double alt = 0.0) {
  geo::Geodetic g;
  g.lat = lat;
  g.lon = lon;
  g.alt = alt;
  return g;
}

}  // namespace

void test_origin_maps_to_zero() {
  const geo::Origin o = kyiv();
  const geo::Enu e = geo::toEnu(o, point(o.lat, o.lon));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.0, e.e);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.0, e.n);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 0.0, e.u);
}

void test_small_offsets_match_local_scale() {
  const geo::Origin o = kyiv();
  // One arc-second north is ~30.9 m at this latitude (meridian radius of
  // curvature ~6 370 km); east scale shrinks with cos(latitude).
  const double sec = 1.0 / 3600.0;
  const geo::Enu north = geo::toEnu(o, point(o.lat + sec, o.lon));
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 30.90, north.n);
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.0, north.e);
  const geo::Enu east = geo::toEnu(o, point(o.lat, o.lon + sec));
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 19.73, east.e);  // N * cos(lat) * 1"
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.0, east.n);
  // a point on the ellipsoid 100 m away is ~0.8 mm below the tangent plane
  const geo::Enu far = geo::toEnu(o, point(o.lat + 100.0 / 111250.0, o.lon));
  TEST_ASSERT_DOUBLE_WITHIN(0.002, -0.0008, far.u);
}

void test_height_maps_to_up() {
  const geo::Origin o = kyiv();
  const geo::Enu e = geo::toEnu(o, point(o.lat, o.lon, 12.5));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 12.5, e.u);
}

void test_round_trip() {
  const geo::Origin o = kyiv();
  const double cases[][3] = {{120.0, -45.5, 3.0}, {-300.25, 800.0, 0.0}, {0.0, 0.0, -2.0}, {5000.0, 5000.0, 50.0}};
  for (const auto& c : cases) {
    geo::Enu local;
    local.e = c[0];
    local.n = c[1];
    local.u = c[2];
    const geo::Geodetic g = geo::fromEnu(o, local);
    const geo::Enu back = geo::toEnu(o, g);
    TEST_ASSERT_DOUBLE_WITHIN(1e-4, c[0], back.e);
    TEST_ASSERT_DOUBLE_WITHIN(1e-4, c[1], back.n);
    TEST_ASSERT_DOUBLE_WITHIN(1e-4, c[2], back.u);
  }
}

void test_southern_and_western_hemispheres() {
  geo::Origin o;
  o.lat = -33.8688;
  o.lon = -70.6483;
  geo::Enu local;
  local.e = -250.0;
  local.n = 75.0;
  const geo::Geodetic g = geo::fromEnu(o, local);
  TEST_ASSERT_TRUE(g.lon < o.lon);  // west
  TEST_ASSERT_TRUE(g.lat > o.lat);  // north
  const geo::Enu back = geo::toEnu(o, g);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, -250.0, back.e);
  TEST_ASSERT_DOUBLE_WITHIN(1e-4, 75.0, back.n);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_origin_maps_to_zero);
  RUN_TEST(test_small_offsets_match_local_scale);
  RUN_TEST(test_height_maps_to_up);
  RUN_TEST(test_round_trip);
  RUN_TEST(test_southern_and_western_hemispheres);
  return UNITY_END();
}
