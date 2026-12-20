// "Beacon coordinates" panel of the config page: the beacon table of the tag
// in latitude/longitude, filled by hand or from the phone's GNSS (averaged),
// and written to the tag with the console commands
//   set olat / set olon / set height / beacon N geo LAT LON Z / beacon N on|off / save
//
// The list is kept in localStorage, so it survives a reload and can be
// prepared before the tag is plugged in.

import { fromEnu, toEnu } from "./geo.js";
import { averageGnss, gnssAvailable, MAX_ACCURACY_M } from "./gnss.js";
import { createRunner } from "./tag-link.js";

const STORAGE_KEY = "tof-beacon-geo-v1";
const MAX_BEACONS = 8;

const $ = (id) => document.getElementById(id);

function loadState() {
  try {
    const s = JSON.parse(localStorage.getItem(STORAGE_KEY));
    if (s && Array.isArray(s.beacons)) return { tagHeight: 1.5, offOthers: true, ...s };
  } catch {
    // ignore a broken entry
  }
  return { beacons: [], tagHeight: 1.5, offOthers: true };
}

function parseNumber(text) {
  const v = Number(String(text).trim().replace(",", "."));
  return Number.isFinite(v) ? v : NaN;
}

// Origin of the local frame: the middle of the beacons, so that the flat
// ENU frame is centred on the site.
function centroid(beacons) {
  const lat = beacons.reduce((s, b) => s + b.lat, 0) / beacons.length;
  const lon = beacons.reduce((s, b) => s + b.lon, 0) / beacons.length;
  return { lat: Number(lat.toFixed(7)), lon: Number(lon.toFixed(7)) };
}

export function initBeaconGeo({ serial, sendCommand }) {
  const ui = {
    number: $("bg-number"),
    lat: $("bg-lat"),
    lon: $("bg-lon"),
    z: $("bg-z"),
    gps: $("bg-gps"),
    gpsStop: $("bg-gps-stop"),
    duration: $("bg-duration"),
    gpsStatus: $("bg-gps-status"),
    add: $("bg-add"),
    rows: $("bg-rows"),
    tagHeight: $("bg-tag-height"),
    offOthers: $("bg-off-others"),
    write: $("bg-write"),
    read: $("bg-read"),
    status: $("bg-status"),
    distances: $("bg-distances"),
    noGps: $("bg-no-gps"),
  };

  const state = loadState();
  let busy = false;
  let tagXY = {}; // beacon number -> { x, y, z } as last read from the tag

  const save = () => localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
  const setStatus = (text, error = false) => {
    ui.status.textContent = text;
    ui.status.classList.toggle("err", error);
  };

  // ------------------------------------------------------------ table ----

  function render() {
    state.beacons.sort((a, b) => a.n - b.n);
    ui.rows.replaceChildren();
    for (const b of state.beacons) {
      const tr = document.createElement("tr");
      const xy = tagXY[b.n];
      const cells = [
        `B${b.n}`,
        b.lat.toFixed(7),
        b.lon.toFixed(7),
        b.z.toFixed(2),
        xy ? `${xy.x.toFixed(2)}, ${xy.y.toFixed(2)}` : "—",
        b.source ?? "",
      ];
      for (const text of cells) {
        const td = document.createElement("td");
        td.textContent = text;
        tr.appendChild(td);
      }
      const td = document.createElement("td");
      const edit = document.createElement("button");
      edit.className = "secondary small";
      edit.textContent = "Змінити";
      edit.addEventListener("click", () => {
        ui.number.value = String(b.n);
        ui.lat.value = b.lat.toFixed(7);
        ui.lon.value = b.lon.toFixed(7);
        ui.z.value = String(b.z);
      });
      const del = document.createElement("button");
      del.className = "secondary small";
      del.textContent = "Видалити";
      del.addEventListener("click", () => {
        state.beacons = state.beacons.filter((x) => x.n !== b.n);
        save();
        render();
      });
      td.append(edit, " ", del);
      tr.appendChild(td);
      ui.rows.appendChild(tr);
    }
    renderDistances();
    updateButtons();
  }

  // Distances between the beacons, to check against a tape or a map.
  function renderDistances() {
    const bs = state.beacons;
    if (bs.length < 2) {
      ui.distances.textContent = "";
      return;
    }
    const origin = centroid(bs);
    const pts = bs.map((b) => ({ ...toEnu(origin, b.lat, b.lon), id: b.n }));
    const parts = [];
    for (let i = 0; i < pts.length; i += 1) {
      for (let j = i + 1; j < pts.length; j += 1) {
        const d = Math.hypot(pts[i].e - pts[j].e, pts[i].n - pts[j].n);
        parts.push(`B${pts[i].id}–B${pts[j].id} ${d.toFixed(1)} м`);
      }
    }
    ui.distances.textContent = `Відстані між маяками: ${parts.join(", ")}`;
  }

  function updateButtons() {
    const connected = serial.connected;
    ui.write.disabled = !connected || busy || state.beacons.length === 0;
    ui.read.disabled = !connected || busy;
  }

  ui.add.addEventListener("click", () => {
    const n = Number(ui.number.value);
    const lat = parseNumber(ui.lat.value);
    const lon = parseNumber(ui.lon.value);
    const z = parseNumber(ui.z.value);
    if (!(lat >= -90 && lat <= 90) || !(lon >= -180 && lon <= 180) || lat === 0 || lon === 0) {
      setStatus("Перевірте широту й довготу: градуси з крапкою, напр. 50.4501234", true);
      return;
    }
    if (!(z > -100 && z < 100)) {
      setStatus("Висота антени над землею, м (напр. 1.8)", true);
      return;
    }
    const source = ui.lat.dataset.source ?? "вручну";
    state.beacons = state.beacons.filter((b) => b.n !== n);
    state.beacons.push({ n, lat, lon, z, source });
    delete ui.lat.dataset.source;
    save();
    render();
    setStatus(`B${n} у списку. Щоб тег його використовував: «Записати в тег».`);
    if (n < MAX_BEACONS) ui.number.value = String(n + 1);
  });

  for (const input of [ui.lat, ui.lon]) {
    input.addEventListener("input", () => delete ui.lat.dataset.source);
  }

  ui.tagHeight.value = String(state.tagHeight);
  ui.offOthers.checked = state.offOthers;
  ui.tagHeight.addEventListener("change", () => {
    const v = parseNumber(ui.tagHeight.value);
    if (Number.isFinite(v)) state.tagHeight = v;
    save();
  });
  ui.offOthers.addEventListener("change", () => {
    state.offOthers = ui.offOthers.checked;
    save();
  });

  // ------------------------------------------------- phone GNSS average ----

  let averaging = null;

  function stopGps(message) {
    averaging = null;
    ui.gps.disabled = false;
    ui.gpsStop.disabled = true;
    if (message) ui.gpsStatus.textContent = message;
  }

  ui.gps.addEventListener("click", async () => {
    if (!gnssAvailable()) {
      ui.gpsStatus.textContent = "Геолокація недоступна: потрібна сторінка через https.";
      return;
    }
    ui.gps.disabled = true;
    ui.gpsStop.disabled = false;
    ui.gpsStatus.textContent = "Чекаю на GPS… Тримайте телефон над місцем антени маяка.";
    const job = averageGnss({
      seconds: Number(ui.duration.value),
      onProgress: ({ count, rejected, last, left }) => {
        ui.gpsStatus.textContent =
          `Усереднення: ${count} відліків, відкинуто ${rejected}` +
          (last ? `, зараз ±${last.acc.toFixed(1)} м` : "") +
          `, лишилось ${left} с`;
      },
    });
    averaging = job;
    let r;
    try {
      r = await job.promise;
    } catch (err) {
      stopGps(`Помилка геолокації: ${err.message}. Дозвольте сайту доступ до місця розташування.`);
      return;
    }
    if (averaging !== job) return; // cancelled with «Стоп»
    if (!r) {
      stopGps(`Жодного відліку точніше ±${MAX_ACCURACY_M} м. Вийдіть на відкрите місце.`);
      return;
    }
    ui.lat.value = r.lat.toFixed(7);
    ui.lon.value = r.lon.toFixed(7);
    ui.lat.dataset.source = `GPS ${r.count} відл., ±${r.acc.toFixed(1)} м`;
    stopGps(
      `Готово: ${r.count} відліків (відкинуто ${r.rejected}), телефон оцінює точність ±${r.acc.toFixed(1)} м, ` +
        `розкид ${r.spread.toFixed(1)} м. Перевірте номер маяка й натисніть «Додати в список».`,
    );
  });

  ui.gpsStop.addEventListener("click", () => {
    const job = averaging;
    stopGps("Зупинено, координати не змінено.");
    job?.cancel();
  });

  // ------------------------------------------------- talking to the tag ----

  const run = createRunner(serial, sendCommand);

  // `beacon` prints one {"type":"beacon"} line per beacon before its reply.
  async function readTable() {
    const rows = {};
    const onLine = (event) => {
      const { json } = event.detail;
      if (json && json.type === "beacon") rows[json.n] = json;
    };
    serial.addEventListener("line", onLine);
    try {
      await run("beacon");
    } finally {
      serial.removeEventListener("line", onLine);
    }
    return rows;
  }

  async function guarded(task) {
    busy = true;
    updateButtons();
    try {
      await task();
    } catch (error) {
      setStatus(`Зупинено: ${error.message}`, true);
    } finally {
      busy = false;
      updateButtons();
    }
  }

  ui.write.addEventListener("click", () =>
    guarded(async () => {
      const bs = state.beacons;
      if (bs.length < 3) {
        setStatus("Для позиції потрібно щонайменше 3 маяки; записую те, що є.", true);
      }
      const info = await run("info");
      if (info.role && info.role !== "tag") throw new Error("під'єднано не тег, а маяк");
      const origin = centroid(bs);
      setStatus("Записую…");
      await run(`set olat ${origin.lat.toFixed(7)}`);
      await run(`set olon ${origin.lon.toFixed(7)}`);
      await run(`set height ${state.tagHeight}`);
      const listed = new Set(bs.map((b) => b.n));
      for (const b of bs) {
        await run(`beacon ${b.n} geo ${b.lat.toFixed(7)} ${b.lon.toFixed(7)} ${b.z}`);
        await run(`beacon ${b.n} on`);
      }
      if (state.offOthers) {
        for (let n = 1; n <= MAX_BEACONS; n += 1) {
          if (!listed.has(n)) await run(`beacon ${n} off`);
        }
      }
      await run("save");
      const table = await readTable();
      tagXY = {};
      let worst = 0;
      for (const b of bs) {
        const t = table[b.n];
        if (!t) continue;
        tagXY[b.n] = { x: t.x, y: t.y, z: t.z };
        const want = toEnu(origin, b.lat, b.lon);
        worst = Math.max(worst, Math.hypot(t.x - want.e, t.y - want.n));
      }
      render();
      if (worst > 0.05) throw new Error(`тег показує інші x/y, ніж очікувалось (різниця ${worst.toFixed(2)} м)`);
      setStatus(
        `Записано й збережено. Маяків: ${bs.length}, початок ${origin.lat.toFixed(7)}, ${origin.lon.toFixed(7)}, ` +
          `висота антени тега ${state.tagHeight} м.`,
      );
    }),
  );

  ui.read.addEventListener("click", () =>
    guarded(async () => {
      const info = await run("info");
      if (info.role && info.role !== "tag") throw new Error("під'єднано не тег, а маяк");
      const olat = (await run("get olat")).olat;
      const olon = (await run("get olon")).olon;
      const height = (await run("get height")).height;
      if (!olat && !olon) throw new Error("у тегу не задано olat/olon: координати маяків є лише в метрах");
      const table = await readTable();
      const origin = { lat: olat, lon: olon };
      state.beacons = [];
      tagXY = {};
      for (const t of Object.values(table)) {
        if (!t.on) continue;
        const g = fromEnu(origin, t.x, t.y);
        state.beacons.push({ n: t.n, lat: g.lat, lon: g.lon, z: t.z, source: "з тега" });
        tagXY[t.n] = { x: t.x, y: t.y, z: t.z };
      }
      if (typeof height === "number") {
        state.tagHeight = height;
        ui.tagHeight.value = String(height);
      }
      save();
      render();
      setStatus(`Прочитано з тега. Увімкнених маяків: ${state.beacons.length}.`);
    }),
  );

  serial.addEventListener("connect", updateButtons);
  serial.addEventListener("disconnect", () => {
    tagXY = {};
    render();
  });

  if (!gnssAvailable()) ui.noGps.classList.remove("hidden");
  ui.gpsStop.disabled = true;
  render();
}
