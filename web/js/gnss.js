// The phone's GNSS position through the browser's Geolocation API (needs a
// secure context: https or localhost).

import { fromEnu, toEnu } from "./geo.js";

export const MAX_ACCURACY_M = 15; // fixes the phone rates worse than this are ignored

export function gnssAvailable() {
  return "geolocation" in navigator && window.isSecureContext;
}

// Calls onFix({ lat, lon, acc, time }) for every fix; returns a stop function.
export function watchGnss(onFix, onError) {
  const id = navigator.geolocation.watchPosition(
    (pos) => {
      const { latitude, longitude, accuracy } = pos.coords;
      onFix({ lat: latitude, lon: longitude, acc: Math.max(accuracy, 0.5), time: pos.timestamp });
    },
    (err) => onError?.(err),
    { enableHighAccuracy: true, maximumAge: 0, timeout: 30000 },
  );
  return () => navigator.geolocation.clearWatch(id);
}

// Averages the fixes of `seconds`, weighted by 1/accuracy². Resolves with
// { lat, lon, acc (median accuracy the phone reported), spread (RMS scatter,
// m), count, rejected }, or null if no fix was good enough; rejects on a
// geolocation error. onProgress({ count, rejected, last, left }) every second.
// cancel() (returned beside the promise) stops early and keeps what was
// collected.
export function averageGnss({ seconds, onProgress }) {
  const samples = [];
  let rejected = 0;
  let last = null;
  let stop = null;
  let timer = null;
  let finish = null;
  const started = Date.now();

  const promise = new Promise((resolve, reject) => {
    finish = () => {
      stop?.();
      clearInterval(timer);
      resolve(summarise(samples, rejected));
    };
    stop = watchGnss(
      (fix) => {
        last = fix;
        if (fix.acc > MAX_ACCURACY_M) rejected += 1;
        else samples.push(fix);
      },
      (err) => {
        stop?.();
        clearInterval(timer);
        reject(err);
      },
    );
    timer = setInterval(() => {
      const left = Math.max(0, seconds - Math.floor((Date.now() - started) / 1000));
      onProgress?.({ count: samples.length, rejected, last, left });
      if (left === 0) finish();
    }, 1000);
  });
  return { promise, cancel: () => finish() };
}

function summarise(samples, rejected) {
  if (samples.length === 0) return null;
  const ref = samples[0];
  let sw = 0;
  let se = 0;
  let sn = 0;
  const local = samples.map((s) => ({ ...toEnu(ref, s.lat, s.lon), w: 1 / (s.acc * s.acc) }));
  for (const p of local) {
    sw += p.w;
    se += p.w * p.e;
    sn += p.w * p.n;
  }
  const me = se / sw;
  const mn = sn / sw;
  const spread = Math.sqrt(local.reduce((s, p) => s + (p.e - me) ** 2 + (p.n - mn) ** 2, 0) / local.length);
  const accs = samples.map((s) => s.acc).sort((a, b) => a - b);
  const g = fromEnu(ref, me, mn);
  return { lat: g.lat, lon: g.lon, acc: accs[Math.floor(accs.length / 2)], spread, count: samples.length, rejected };
}
