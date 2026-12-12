#include "geo.h"

#include <math.h>

namespace geo {

namespace {

constexpr double kA = 6378137.0;                 // WGS84 semi-major axis, m
constexpr double kF = 1.0 / 298.257223563;       // flattening
constexpr double kE2 = kF * (2.0 - kF);          // first eccentricity squared
constexpr double kDeg = 3.14159265358979323846 / 180.0;

struct Ecef {
  double x, y, z;
};

Ecef toEcef(double latDeg, double lonDeg, double alt) {
  const double lat = latDeg * kDeg;
  const double lon = lonDeg * kDeg;
  const double s = sin(lat);
  const double n = kA / sqrt(1.0 - kE2 * s * s);
  return {(n + alt) * cos(lat) * cos(lon), (n + alt) * cos(lat) * sin(lon), (n * (1.0 - kE2) + alt) * s};
}

Geodetic fromEcef(const Ecef& p) {
  // Iterative solution; converges to < 1 mm in a few steps near the surface.
  const double lon = atan2(p.y, p.x);
  const double r = sqrt(p.x * p.x + p.y * p.y);
  double lat = atan2(p.z, r * (1.0 - kE2));
  double alt = 0.0;
  for (int i = 0; i < 6; ++i) {
    const double s = sin(lat);
    const double n = kA / sqrt(1.0 - kE2 * s * s);
    alt = r / cos(lat) - n;
    lat = atan2(p.z, r * (1.0 - kE2 * n / (n + alt)));
  }
  Geodetic g;
  g.lat = lat / kDeg;
  g.lon = lon / kDeg;
  g.alt = alt;
  return g;
}

}  // namespace

Enu toEnu(const Origin& origin, const Geodetic& point) {
  const Ecef o = toEcef(origin.lat, origin.lon, origin.alt);
  const Ecef p = toEcef(point.lat, point.lon, point.alt);
  const double dx = p.x - o.x, dy = p.y - o.y, dz = p.z - o.z;
  const double lat = origin.lat * kDeg, lon = origin.lon * kDeg;
  const double sl = sin(lat), cl = cos(lat), so = sin(lon), co = cos(lon);
  Enu r;
  r.e = -so * dx + co * dy;
  r.n = -sl * co * dx - sl * so * dy + cl * dz;
  r.u = cl * co * dx + cl * so * dy + sl * dz;
  return r;
}

Geodetic fromEnu(const Origin& origin, const Enu& local) {
  const Ecef o = toEcef(origin.lat, origin.lon, origin.alt);
  const double lat = origin.lat * kDeg, lon = origin.lon * kDeg;
  const double sl = sin(lat), cl = cos(lat), so = sin(lon), co = cos(lon);
  const Ecef p = {o.x - so * local.e - sl * co * local.n + cl * co * local.u,
                  o.y + co * local.e - sl * so * local.n + cl * so * local.u,
                  o.z + cl * local.n + sl * local.u};
  return fromEcef(p);
}

}  // namespace geo
