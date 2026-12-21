// The tag's field page (web/field.html), served by the tag over its Wi-Fi
// (lib/fieldweb): beacon coordinates typed or pasted on the phone, and a
// test session with reference points, for phones without Web Serial.
//
// The same console commands as the config page (beacon-geo.js,
// test-session.js), sent over HTTP (http-console.js). Everything typed is
// kept in localStorage, so a reload or a dropped Wi-Fi loses nothing.

import { formatCoords, parseCoords } from "./coords.js";
import { fromEnu, toEnu } from "./geo.js";
import { HttpConsole } from "./http-console.js";
import { createRunner } from "./tag-link.js";

const STORAGE_KEY = "tof-field-v1";
const MAX_BEACONS = 8;
const COARSE_STEP_M = 3;

const $ = (id) => document.getElementById(id);

function load() {
  const empty = { beacons: [], tagHeight: 1.5, offOthers: true, points: [], label: "P1" };
  try {
    const s = JSON.parse(localStorage.getItem(STORAGE_KEY));
    if (s && Array.isArray(s.beacons)) return { ...empty, ...s };
  } catch {
    // ignore a broken entry
  }
  return empty;
}

const state = load();
function save() {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
}

function parseNumber(text) {
  const v = Number(String(text).trim().replace(",", "."));
  return Number.isFinite(v) ? v : NaN;
}

function setStatus(el, text, error = false) {
  el.textContent = text;
  el.classList.toggle("err", error);
}

function centroid(beacons) {
  const lat = beacons.reduce((s, b) => s + b.lat, 0) / beacons.length;
  const lon = beacons.reduce((s, b) => s + b.lon, 0) / beacons.length;
  return { lat: Number(lat.toFixed(7)), lon: Number(lon.toFixed(7)) };
}

function stepNote(stepM) {
  return stepM > COARSE_STEP_M ? ` Увага: координати округлені приблизно до ${Math.round(stepM)} м.` : "";
}

const tag = new HttpConsole();
const run = createRunner(tag, (line) => tag.send(line).catch(() => {}));
let busy = false;

// ------------------------------------------------------------ link ----

const link = $("link");
tag.addEventListener("status", (e) => {
  link.textContent = e.detail.online ? "тег на зв'язку" : "немає зв'язку з тегом";
  link.classList.toggle("connected", e.detail.online);
  updateButtons();
});

// ------------------------------------------------------- live state ----

const now = { fix: $("now-fix"), ranges: $("now-ranges"), log: $("now-log") };
const ranges = {};

tag.addEventListener("line", (e) => {
  const j = e.detail.json;
  if (!j) return;
  if (j.type === "position") {
    if (!j.ok) now.fix.textContent = `немає (${j.err ?? "?"})`;
    else if (typeof j.lat === "number") {
      now.fix.textContent = `${formatCoords(j.lat, j.lon)} (hdop ${j.hdop}, rms ${j.rms} м)`;
    } else now.fix.textContent = `x ${j.x} м, y ${j.y} м (координати маяків не в градусах)`;
  } else if (j.type === "range") {
    ranges[j.beacon] = typeof j.m === "number" ? `${j.m.toFixed(2)} м` : "—";
    now.ranges.textContent = Object.entries(ranges)
      .map(([n, m]) => `B${n}: ${m}`)
      .join(", ");
  } else if (j.type === "session") {
    showLog(j.state === "start", j.file);
  }
});

let logActive = false;
function showLog(active, file) {
  logActive = active;
  now.log.textContent = active ? `іде, файл ${file ?? "?"}` : "не йде";
  updateButtons();
}

async function refreshLog() {
  try {
    const r = await run("log");
    showLog(r.active, r.file);
  } catch {
    // no card or no link: keep the last text
  }
}

// ------------------------------------------------- beacon coordinates ----

const fb = {
  number: $("fb-number"),
  coords: $("fb-coords"),
  z: $("fb-z"),
  add: $("fb-add"),
  parsed: $("fb-parsed"),
  rows: $("fb-rows"),
  tagHeight: $("fb-tag-height"),
  offOthers: $("fb-off-others"),
  write: $("fb-write"),
  read: $("fb-read"),
  status: $("fb-status"),
};

function renderBeacons() {
  fb.rows.replaceChildren();
  for (const b of [...state.beacons].sort((a, c) => a.n - c.n)) {
    const tr = document.createElement("tr");
    for (const text of [`B${b.n}`, b.lat.toFixed(7), b.lon.toFixed(7), String(b.z)]) {
      const td = document.createElement("td");
      td.textContent = text;
      tr.append(td);
    }
    const td = document.createElement("td");
    const del = document.createElement("button");
    del.className = "secondary small";
    del.textContent = "×";
    del.title = `Прибрати B${b.n}`;
    del.addEventListener("click", () => {
      state.beacons = state.beacons.filter((x) => x.n !== b.n);
      save();
      renderBeacons();
    });
    td.append(del);
    tr.append(td);
    fb.rows.append(tr);
  }
  updateButtons();
}

fb.coords.addEventListener("input", () => {
  if (fb.coords.value.trim() === "") return setStatus(fb.parsed, "");
  try {
    const c = parseCoords(fb.coords.value);
    setStatus(fb.parsed, `Широта ${c.lat.toFixed(7)}, довгота ${c.lon.toFixed(7)}.${stepNote(c.stepM)}`);
  } catch (error) {
    setStatus(fb.parsed, error.message, true);
  }
});

fb.add.addEventListener("click", () => {
  let c;
  try {
    c = parseCoords(fb.coords.value);
  } catch (error) {
    return setStatus(fb.parsed, error.message, true);
  }
  const z = parseNumber(fb.z.value);
  if (!(z > -100 && z < 100)) return setStatus(fb.parsed, "Висота антени над землею, м (напр. 1.8)", true);
  const n = Number(fb.number.value);
  state.beacons = state.beacons.filter((b) => b.n !== n);
  state.beacons.push({ n, lat: c.lat, lon: c.lon, z });
  save();
  renderBeacons();
  fb.coords.value = "";
  setStatus(fb.parsed, `B${n} у списку.${stepNote(c.stepM)} Щоб тег його використовував: «Записати в тег».`);
  if (n < MAX_BEACONS) fb.number.value = String(n + 1);
});

fb.tagHeight.value = String(state.tagHeight);
fb.offOthers.checked = state.offOthers;
fb.tagHeight.addEventListener("change", () => {
  const v = parseNumber(fb.tagHeight.value);
  if (Number.isFinite(v)) state.tagHeight = v;
  save();
});
fb.offOthers.addEventListener("change", () => {
  state.offOthers = fb.offOthers.checked;
  save();
});

// `beacon` prints one {"type":"beacon"} line per beacon before its reply.
async function readTable() {
  const rows = {};
  const onLine = (e) => {
    const j = e.detail.json;
    if (j && j.type === "beacon") rows[j.n] = j;
  };
  tag.addEventListener("line", onLine);
  try {
    await run("beacon");
  } finally {
    tag.removeEventListener("line", onLine);
  }
  return rows;
}

async function guarded(statusEl, task) {
  busy = true;
  updateButtons();
  try {
    await task();
  } catch (error) {
    setStatus(statusEl, `Зупинено: ${error.message}`, true);
  } finally {
    busy = false;
    updateButtons();
  }
}

fb.write.addEventListener("click", () =>
  guarded(fb.status, async () => {
    const bs = state.beacons;
    const origin = centroid(bs);
    setStatus(fb.status, "Записую…");
    await run(`set olat ${origin.lat.toFixed(7)}`);
    await run(`set olon ${origin.lon.toFixed(7)}`);
    await run(`set height ${state.tagHeight}`);
    const listed = new Set(bs.map((b) => b.n));
    for (const b of bs) {
      await run(`beacon ${b.n} geo ${b.lat.toFixed(7)} ${b.lon.toFixed(7)} ${b.z}`);
      await run(`beacon ${b.n} on`);
    }
    if (state.offOthers) {
      for (let n = 1; n <= MAX_BEACONS; n += 1) if (!listed.has(n)) await run(`beacon ${n} off`);
    }
    await run("save");
    const table = await readTable();
    let worst = 0;
    for (const b of bs) {
      const t = table[b.n];
      if (!t) continue;
      const want = toEnu(origin, b.lat, b.lon);
      worst = Math.max(worst, Math.hypot(t.x - want.e, t.y - want.n));
    }
    if (worst > 0.05) throw new Error(`тег показує інші x/y, ніж очікувалось (різниця ${worst.toFixed(2)} м)`);
    setStatus(
      fb.status,
      `Записано й збережено: маяків ${bs.length}${bs.length < 3 ? " (для позиції треба щонайменше 3)" : ""}, ` +
        `висота антени тега ${state.tagHeight} м.`,
    );
  }),
);

fb.read.addEventListener("click", () =>
  guarded(fb.status, async () => {
    const olat = (await run("get olat")).olat;
    const olon = (await run("get olon")).olon;
    const height = (await run("get height")).height;
    if (!olat && !olon) throw new Error("у тегу не задано olat/olon: координати маяків є лише в метрах");
    const table = await readTable();
    const origin = { lat: olat, lon: olon };
    state.beacons = [];
    for (const t of Object.values(table)) {
      if (!t.on) continue;
      const g = fromEnu(origin, t.x, t.y);
      state.beacons.push({ n: t.n, lat: g.lat, lon: g.lon, z: t.z });
    }
    if (typeof height === "number") {
      state.tagHeight = height;
      fb.tagHeight.value = String(height);
    }
    save();
    renderBeacons();
    setStatus(fb.status, `Прочитано з тега. Увімкнених маяків: ${state.beacons.length}.`);
  }),
);

// ------------------------------------------------------ test session ----

const fs = {
  start: $("fs-start"),
  stop: $("fs-stop"),
  csv: $("fs-csv"),
  label: $("fs-label"),
  coords: $("fs-coords"),
  acc: $("fs-acc"),
  point: $("fs-point"),
  status: $("fs-status"),
  rows: $("fs-rows"),
  stats: $("fs-stats"),
  clear: $("fs-clear"),
};

function renderPoints() {
  fs.rows.replaceChildren();
  for (const p of [...state.points].reverse()) {
    const tr = document.createElement("tr");
    const time = new Date(p.t).toLocaleTimeString("uk-UA");
    for (const text of [p.label, time, typeof p.err === "number" ? p.err.toFixed(2) : "немає позиції"]) {
      const td = document.createElement("td");
      td.textContent = text;
      tr.append(td);
    }
    fs.rows.append(tr);
  }
  const errs = state.points.map((p) => p.err).filter((e) => typeof e === "number");
  if (errs.length === 0) {
    fs.stats.textContent = "";
  } else {
    const mean = errs.reduce((s, e) => s + e, 0) / errs.length;
    const rms = Math.sqrt(errs.reduce((s, e) => s + e * e, 0) / errs.length);
    fs.stats.textContent =
      `Точок з позицією: ${errs.length}. Середня похибка ${mean.toFixed(2)} м, RMS ${rms.toFixed(2)} м, ` +
      `найбільша ${Math.max(...errs).toFixed(2)} м.`;
  }
  updateButtons();
}

function nextLabel(label) {
  const m = /^(.*?)(\d+)$/.exec(label);
  return m ? `${m[1]}${Number(m[2]) + 1}` : `${label}2`;
}

fs.label.value = state.label;
fs.label.addEventListener("change", () => {
  state.label = fs.label.value.trim();
  save();
});

fs.start.addEventListener("click", () =>
  guarded(fs.status, async () => {
    const r = await run(`log start ${Date.now()}`);
    showLog(true, r.file);
    setStatus(fs.status, `Запис іде у файл ${r.file ?? "?"} на картці тега.`);
  }),
);

fs.stop.addEventListener("click", () =>
  guarded(fs.status, async () => {
    await run("log stop");
    showLog(false);
    setStatus(fs.status, "Запис зупинено, файл на картці закрито.");
  }),
);

fs.point.addEventListener("click", () =>
  guarded(fs.status, async () => {
    const c = parseCoords(fs.coords.value);
    const acc = parseNumber(fs.acc.value);
    if (!(acc >= 0 && acc < 1000)) throw new Error("точність у метрах, напр. 5");
    const label = fs.label.value.trim().replace(/\s+/g, "_") || "P";
    if (label.length > 15) throw new Error("мітка до 15 символів");
    const r = await run(`ref ${c.lat.toFixed(8)} ${c.lon.toFixed(8)} ${acc} ${label}`);
    state.points.push({ t: Date.now(), label, lat: c.lat, lon: c.lon, acc, err: r.err_m });
    state.label = nextLabel(label);
    fs.label.value = state.label;
    fs.coords.value = "";
    save();
    renderPoints();
    setStatus(
      fs.status,
      (typeof r.err_m === "number"
        ? `${label}: тег помиляється на ${r.err_m.toFixed(2)} м.`
        : `${label} записано, але в тега зараз немає позиції.`) +
        (logActive ? "" : " Запис на картку не йде: точка є лише тут, на телефоні.") +
        stepNote(c.stepM),
    );
  }),
);

fs.csv.addEventListener("click", () => {
  const rows = [["time_iso", "label", "lat", "lon", "acc_m", "err_m"]];
  for (const p of state.points) {
    rows.push([new Date(p.t).toISOString(), p.label, p.lat.toFixed(8), p.lon.toFixed(8), p.acc, p.err ?? ""]);
  }
  const blob = new Blob([rows.map((r) => r.join(",")).join("\n") + "\n"], { type: "text/csv" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = `tof-field-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-")}.csv`;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
});

fs.clear.addEventListener("click", () => {
  if (state.points.length > 0 && !confirm(`Прибрати ${state.points.length} точок зі списку на телефоні?`)) return;
  state.points = [];
  state.label = "P1";
  fs.label.value = "P1";
  save();
  renderPoints();
});

// ------------------------------------------------------------ common ----

function updateButtons() {
  const online = tag.online && !busy;
  fb.write.disabled = !online || state.beacons.length === 0;
  fb.read.disabled = !online;
  fs.start.disabled = !online || logActive;
  fs.stop.disabled = !online || !logActive;
  fs.point.disabled = !online;
  fs.csv.disabled = state.points.length === 0;
}

renderBeacons();
renderPoints();
if (!HttpConsole.servedByTag() && !new URLSearchParams(location.search).has("dev")) {
  $("not-tag").classList.remove("hidden");
}
tag.connect();
tag.addEventListener("status", (e) => {
  if (e.detail.online) refreshLog();
});
