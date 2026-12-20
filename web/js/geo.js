// WGS84 latitude/longitude <-> local ENU metres around an origin, through
// ECEF: the same formulas as lib/geo in the firmware, so that the page and
// the tag agree to the millimetre.

const A = 6378137.0;
const F = 1 / 298.257223563;
const E2 = F * (2 - F);
const DEG = Math.PI / 180;

function toEcef(latDeg, lonDeg, alt = 0) {
  const lat = latDeg * DEG;
  const lon = lonDeg * DEG;
  const s = Math.sin(lat);
  const n = A / Math.sqrt(1 - E2 * s * s);
  return [(n + alt) * Math.cos(lat) * Math.cos(lon), (n + alt) * Math.cos(lat) * Math.sin(lon), (n * (1 - E2) + alt) * s];
}

function fromEcef([x, y, z]) {
  const lon = Math.atan2(y, x);
  const r = Math.hypot(x, y);
  let lat = Math.atan2(z, r * (1 - E2));
  for (let i = 0; i < 6; i += 1) {
    const s = Math.sin(lat);
    const n = A / Math.sqrt(1 - E2 * s * s);
    const alt = r / Math.cos(lat) - n;
    lat = Math.atan2(z, r * (1 - (E2 * n) / (n + alt)));
  }
  return { lat: lat / DEG, lon: lon / DEG };
}

// Point (lat, lon) -> { e, n } metres east/north of the origin.
export function toEnu(origin, lat, lon) {
  const o = toEcef(origin.lat, origin.lon);
  const p = toEcef(lat, lon);
  const dx = p[0] - o[0];
  const dy = p[1] - o[1];
  const dz = p[2] - o[2];
  const sl = Math.sin(origin.lat * DEG);
  const cl = Math.cos(origin.lat * DEG);
  const so = Math.sin(origin.lon * DEG);
  const co = Math.cos(origin.lon * DEG);
  return { e: -so * dx + co * dy, n: -sl * co * dx - sl * so * dy + cl * dz };
}

// { e, n } metres around the origin -> { lat, lon }.
export function fromEnu(origin, e, n) {
  const o = toEcef(origin.lat, origin.lon);
  const sl = Math.sin(origin.lat * DEG);
  const cl = Math.cos(origin.lat * DEG);
  const so = Math.sin(origin.lon * DEG);
  const co = Math.cos(origin.lon * DEG);
  return fromEcef([o[0] - so * e - sl * co * n, o[1] + co * e - sl * so * n, o[2] + cl * n]);
}
