#pragma once

// Geodetic coordinates (WGS84 latitude/longitude/height) <-> local ENU
// metres (x east, y north, z up) around an origin, through ECEF. Exact for
// any distance, but the local frame is only "flat" near the origin, which is
// all this project needs (a site of some hundred metres).
//
// Hardware-independent.

namespace geo {

struct Origin {
  double lat = 0.0;  // degrees
  double lon = 0.0;  // degrees
  double alt = 0.0;  // metres above the ellipsoid
};

struct Enu {
  double e = 0.0;
  double n = 0.0;
  double u = 0.0;
};

struct Geodetic {
  double lat = 0.0;
  double lon = 0.0;
  double alt = 0.0;
};

Enu toEnu(const Origin& origin, const Geodetic& point);
Geodetic fromEnu(const Origin& origin, const Enu& local);

}  // namespace geo
