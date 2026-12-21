// Latitude/longitude typed or pasted on a phone, in the forms an iPhone (Maps,
// Compass) or Google Maps gives them:
//   50.4501234, 30.5234567
//   50.45012° N, 30.52346° E
//   50°27′0.4″ N  30°31′24.4″ E
//   50°27′0″ пн. ш., 30°31′24″ сх. д.
//   N 50 27.007 E 30 31.407   (degrees and decimal minutes need ° and ′)
//
// parseCoords(text) -> { lat, lon, stepM } or throws an Error with a reason
// in Ukrainian. stepM is the rounding step of the input in metres: 1″ is
// about 31 m, 5 decimals of a degree about 1 m.

const HEMI_WORDS = [
  [/ПН\.?\s*Ш\.?/g, " N "],
  [/ПД\.?\s*Ш\.?/g, " S "],
  [/СХ\.?\s*Д\.?/g, " E "],
  [/ЗХ\.?\s*Д\.?/g, " W "],
  [/ПН\.?/g, " N "],
  [/ПД\.?/g, " S "],
  [/СХ\.?/g, " E "],
  [/ЗХ\.?/g, " W "],
];

const METRES_PER_DEGREE = 111320;
const NOT_COORDS = "не схоже на координати; приклад: 50.4501234, 30.5234567";

function normalize(text) {
  let s = String(text).toUpperCase();
  for (const [re, to] of HEMI_WORDS) s = s.replace(re, to);
  return s
    .replace(/[º˚]/g, "°")
    .replace(/[′’‘`´]/g, "'")
    .replace(/[″“”]|''/g, '"')
    .replace(/[−–]/g, "-");
}

function decimals(numberText) {
  const m = /[.,](\d+)$/.exec(numberText);
  return m ? m[1].length : 0;
}

// One coordinate: degrees, optional minutes/seconds, optional hemisphere.
function newCoord() {
  return { deg: null, min: null, sec: null, hemi: null, step: Infinity, last: "" };
}

export function parseCoords(text) {
  const s = normalize(text);
  const token = /(-?\d+(?:[.,]\d+)?)\s*([°'"])?|([NSEW])/g;
  const coords = [];
  let current = null;
  let pendingHemi = null;
  let m;
  let consumed = 0;
  while ((m = token.exec(s)) !== null) {
    const between = s.slice(consumed, m.index);
    if (/[^\s,;°'"]/.test(between)) throw new Error(NOT_COORDS);
    consumed = token.lastIndex;
    if (m[3]) {
      // A hemisphere letter after a coordinate belongs to it, otherwise to the next one.
      if (current && current.hemi === null && current.last !== "hemi") {
        current.hemi = m[3];
        current.last = "hemi";
      } else {
        pendingHemi = m[3];
      }
      continue;
    }
    const numberText = m[1];
    const value = Number(numberText.replace(",", "."));
    const unit = m[2] ?? "";
    if (unit === "'" || unit === '"') {
      if (!current || current.last === "hemi") throw new Error("хвилини чи секунди без градусів");
      if (unit === "'") {
        if (current.min !== null || current.sec !== null) throw new Error("двічі хвилини в одній координаті");
        current.min = value;
        current.step = (Math.pow(10, -decimals(numberText)) / 60) * METRES_PER_DEGREE;
      } else {
        if (current.sec !== null) throw new Error("двічі секунди в одній координаті");
        current.sec = value;
        current.step = (Math.pow(10, -decimals(numberText)) / 3600) * METRES_PER_DEGREE;
      }
      current.last = unit;
      continue;
    }
    current = newCoord();
    current.deg = value;
    current.step = Math.pow(10, -decimals(numberText)) * METRES_PER_DEGREE;
    current.last = "deg";
    if (pendingHemi) {
      current.hemi = pendingHemi;
      pendingHemi = null;
    }
    coords.push(current);
  }
  if (/[^\s,;°'"]/.test(s.slice(consumed))) throw new Error(NOT_COORDS);
  if (coords.length !== 2) {
    throw new Error("потрібно дві координати: широта й довгота, напр. 50.4501234, 30.5234567");
  }

  const values = coords.map((c) => {
    if (c.min !== null && (c.min < 0 || c.min >= 60)) throw new Error("хвилини мають бути від 0 до 59");
    if (c.sec !== null && (c.sec < 0 || c.sec >= 60)) throw new Error("секунди мають бути від 0 до 59");
    if ((c.min !== null || c.sec !== null) && !Number.isInteger(c.deg) && c.deg !== Math.trunc(c.deg)) {
      throw new Error("дробові градуси разом із хвилинами");
    }
    const sign = c.deg < 0 || c.hemi === "S" || c.hemi === "W" ? -1 : 1;
    const v = Math.abs(c.deg) + (c.min ?? 0) / 60 + (c.sec ?? 0) / 3600;
    return { value: sign * v, hemi: c.hemi, step: c.step };
  });

  let [a, b] = values;
  const isLon = (h) => h === "E" || h === "W";
  const isLat = (h) => h === "N" || h === "S";
  if (isLon(a.hemi) || isLat(b.hemi)) [a, b] = [b, a];
  if (isLon(a.hemi) || isLat(b.hemi) || (a.hemi && a.hemi === b.hemi)) {
    throw new Error("одна координата має бути N/S (широта), друга E/W (довгота)");
  }
  const lat = a.value;
  const lon = b.value;
  if (!(lat >= -90 && lat <= 90)) throw new Error("широта має бути від -90 до 90");
  if (!(lon >= -180 && lon <= 180)) throw new Error("довгота має бути від -180 до 180");
  if (lat === 0 && lon === 0) throw new Error("0, 0 не схоже на справжні координати");
  return { lat, lon, stepM: Math.max(a.step, b.step * Math.cos((lat * Math.PI) / 180)) };
}

// "50.4501234, 30.5234567"
export function formatCoords(lat, lon) {
  return `${lat.toFixed(7)}, ${lon.toFixed(7)}`;
}
