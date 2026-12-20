// "Test session" panel of the config page.
//
// Start/stop a session on the tag (`log start <phone time>` / `log stop`:
// everything the tag reports goes to a file on its microSD card) and send
// reference points from the phone's GNSS (`ref lat lon acc label`): either one
// averaged point where the tag stands (P1, P2 ...) or, while walking, the
// phone's position every few seconds. The tag answers each `ref` with its
// distance to the last fix (`err`), shown here as it comes in.
//
// The page keeps its own copy of the session (fixes and reference points) in
// localStorage and exports it as CSV, so the data survives without a card.

import { averageGnss, gnssAvailable, MAX_ACCURACY_M, watchGnss } from "./gnss.js";
import { createRunner } from "./tag-link.js";

const STORAGE_KEY = "tof-test-session-v1";
const SAVE_EVERY_MS = 10000;
const WALK_PERIOD_MS = 2000;
const WALK_MAX_AGE_MS = 3000;
const STATUS_EVERY_MS = 5000;

const $ = (id) => document.getElementById(id);

function loadSession() {
  try {
    const s = JSON.parse(localStorage.getItem(STORAGE_KEY));
    if (s && Array.isArray(s.rows)) return s;
  } catch {
    // ignore a broken entry
  }
  return null;
}

function percentile(sorted, p) {
  if (sorted.length === 0) return NaN;
  const k = (sorted.length - 1) * p;
  const lo = Math.floor(k);
  const hi = Math.ceil(k);
  return sorted[lo] + (sorted[hi] - sorted[lo]) * (k - lo);
}

const fmt = (v, d) => (typeof v === "number" && Number.isFinite(v) ? v.toFixed(d) : "");

export function initTestSession({ serial, sendCommand }) {
  const ui = {
    start: $("ts-start"),
    stop: $("ts-stop"),
    state: $("ts-state"),
    label: $("ts-label"),
    duration: $("ts-duration"),
    point: $("ts-point"),
    walk: $("ts-walk"),
    gpsStatus: $("ts-gps-status"),
    fix: $("ts-fix"),
    phone: $("ts-phone"),
    err: $("ts-err"),
    stats: $("ts-stats"),
    csv: $("ts-csv"),
    saved: $("ts-saved"),
  };
  const run = createRunner(serial, sendCommand);

  let session = loadSession(); // { started, file, rows: [...] }
  let active = false;
  let pointJob = null;
  let stopWalk = null;
  let walkTimer = null;
  let latestPhone = null;
  let refBusy = false;
  let lastSave = 0;
  let statusTimer = null;

  // --------------------------------------------------------- display ----

  function updateButtons() {
    const connected = serial.connected;
    ui.start.disabled = !connected || active;
    ui.stop.disabled = !connected || !active;
    ui.point.disabled = !connected || !active || pointJob !== null || !gnssAvailable();
    ui.walk.disabled = !connected || !active || !gnssAvailable();
    ui.csv.disabled = !session || session.rows.length === 0;
  }

  function showStats() {
    const errs = (session?.rows ?? []).filter((r) => r.kind === "ref" && typeof r.err === "number").map((r) => r.err);
    if (errs.length === 0) {
      ui.stats.textContent = "Ще немає точок з похибкою.";
      return;
    }
    const sorted = [...errs].sort((a, b) => a - b);
    const mean = errs.reduce((s, v) => s + v, 0) / errs.length;
    const rms = Math.sqrt(errs.reduce((s, v) => s + v * v, 0) / errs.length);
    ui.stats.textContent =
      `Точок: ${errs.length}; похибка середня ${mean.toFixed(2)} м, RMS ${rms.toFixed(2)} м, ` +
      `CEP50 ${percentile(sorted, 0.5).toFixed(2)} м, R95 ${percentile(sorted, 0.95).toFixed(2)} м, ` +
      `макс ${sorted[sorted.length - 1].toFixed(2)} м.`;
  }

  function showSaved() {
    if (!session || session.rows.length === 0) {
      ui.saved.textContent = "";
    } else {
      const fixes = session.rows.filter((r) => r.kind === "fix").length;
      const refs = session.rows.length - fixes;
      const when = new Date(session.started).toLocaleString();
      ui.saved.textContent =
        `Копія на телефоні: сесія від ${when}${session.file ? `, на картці ${session.file}` : ""}; ` +
        `позицій тега ${fixes}, опорних точок ${refs}.`;
    }
    updateButtons();
  }

  function save(force = false) {
    if (!session) return;
    const now = Date.now();
    if (!force && now - lastSave < SAVE_EVERY_MS) return;
    lastSave = now;
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify(session));
    } catch {
      ui.saved.textContent = "Пам'ять браузера заповнена: завантажте CSV, щоб не втратити дані.";
    }
  }

  // ------------------------------------------------- events from the tag ----

  serial.addEventListener("line", (event) => {
    const { json } = event.detail;
    if (!json) return;
    if (json.type === "position") {
      if (json.ok && typeof json.lat === "number") {
        ui.fix.textContent =
          `${json.lat.toFixed(7)}, ${json.lon.toFixed(7)} (x ${fmt(json.x, 2)}, y ${fmt(json.y, 2)} м, ` +
          `hdop ${fmt(json.hdop, 1)}, маяків ${json.n})`;
      } else if (json.ok) {
        ui.fix.textContent = `x ${fmt(json.x, 2)}, y ${fmt(json.y, 2)} м (задайте координати маяків, щоб бачити шир/дов)`;
      } else {
        ui.fix.textContent = `немає позиції: ${json.err ?? ""}`;
      }
      if (active && json.ok) {
        session.rows.push({
          kind: "fix",
          time: Date.now(),
          lat: json.lat,
          lon: json.lon,
          x: json.x,
          y: json.y,
          hdop: json.hdop,
          rms: json.rms,
          n: json.n,
        });
        save();
      }
    } else if (json.type === "ref") {
      if (typeof json.err === "number") {
        ui.err.textContent = `${json.err.toFixed(2)} м${json.label ? ` (${json.label})` : ""}`;
      } else {
        ui.err.textContent = "тег ще не має позиції або не задано координати маяків";
      }
      if (active) {
        session.rows.push({
          kind: "ref",
          time: Date.now(),
          label: json.label ?? "",
          lat: json.lat,
          lon: json.lon,
          acc: json.acc,
          x: json.x,
          y: json.y,
          fixX: json.fix_x,
          fixY: json.fix_y,
          err: json.err,
        });
        save(true);
        showStats();
        showSaved();
      }
    }
  });

  async function refreshState() {
    if (!serial.connected) return;
    try {
      const r = await run("log");
      if (r.active) {
        ui.state.textContent = `Запис на картку: ${r.file}, рядків ${r.lines}, ${(r.bytes / 1024).toFixed(0)} КБ.`;
      } else if (active) {
        ui.state.textContent = `Запис на картку не йде${r.log_err ? `: ${r.log_err}` : ""}. Дані зберігаються лише на телефоні.`;
      }
    } catch {
      // the tag is busy or an older firmware without `log`: keep the last text
    }
  }

  // -------------------------------------------------------- session ----

  ui.start.addEventListener("click", async () => {
    if (session && session.rows.length > 0 && !confirmReplace()) return;
    const started = Date.now();
    session = { started, file: "", rows: [] };
    active = true;
    updateButtons();
    try {
      const info = await run("info");
      if (info.role && info.role !== "tag") throw new Error("під'єднано не тег, а маяк");
      const r = await run(`log start ${started}`);
      session.file = r.file;
      ui.state.textContent = `Сесію почато, запис на картку: ${r.file}.`;
    } catch (error) {
      ui.state.textContent = `Картка не пише (${error.message}). Сесія йде, дані зберігаються лише на телефоні.`;
    }
    save(true);
    showStats();
    showSaved();
    statusTimer = setInterval(refreshState, STATUS_EVERY_MS);
  });

  // A finished session is replaced only after its CSV was offered.
  function confirmReplace() {
    ui.saved.textContent = "Попередня сесія ще на телефоні: її CSV завантажено. Натисніть «Почати сесію» ще раз.";
    if (ui.start.dataset.confirmed === "1") {
      delete ui.start.dataset.confirmed;
      return true;
    }
    downloadCsv();
    ui.start.dataset.confirmed = "1";
    return false;
  }

  ui.stop.addEventListener("click", async () => {
    stopWalking();
    ui.gpsStatus.textContent = "";
    pointJob?.cancel();
    active = false;
    clearInterval(statusTimer);
    updateButtons();
    try {
      const r = await run("log stop");
      ui.state.textContent = r.file ? `Сесію завершено. Файл на картці: ${r.file} (${r.lines} рядків).` : "Сесію завершено.";
    } catch (error) {
      ui.state.textContent = `Сесію завершено на телефоні (${error.message}).`;
    }
    save(true);
    showSaved();
  });

  // ----------------------------------------------- reference points ----

  function nextLabel(label) {
    const m = /^(.*?)(\d+)$/.exec(label);
    return m ? `${m[1]}${Number(m[2]) + 1}` : label;
  }

  ui.point.addEventListener("click", async () => {
    const label = ui.label.value.trim().replace(/\s+/g, "_").slice(0, 15) || "P";
    stopWalking();
    ui.gpsStatus.textContent = `Точка ${label}: чекаю на GPS. Тримайте телефон біля антени тега.`;
    const job = averageGnss({
      seconds: Number(ui.duration.value),
      onProgress: ({ count, rejected, last, left }) => {
        ui.gpsStatus.textContent =
          `Точка ${label}: ${count} відліків, відкинуто ${rejected}` +
          (last ? `, зараз ±${last.acc.toFixed(1)} м` : "") +
          `, лишилось ${left} с`;
      },
    });
    pointJob = job;
    updateButtons();
    try {
      const r = await job.promise;
      if (!active) return;
      if (!r) {
        ui.gpsStatus.textContent = `Точка ${label}: жодного відліку точніше ±${MAX_ACCURACY_M} м.`;
        return;
      }
      await run(`ref ${r.lat.toFixed(8)} ${r.lon.toFixed(8)} ${r.acc.toFixed(1)} ${label}`);
      ui.gpsStatus.textContent =
        `Точку ${label} надіслано: ${r.count} відліків, телефон ±${r.acc.toFixed(1)} м, розкид ${r.spread.toFixed(1)} м.`;
      ui.label.value = nextLabel(label);
    } catch (error) {
      ui.gpsStatus.textContent = `Точка ${label}: ${error.message}`;
    } finally {
      pointJob = null;
      updateButtons();
    }
  });

  function stopWalking() {
    stopWalk?.();
    stopWalk = null;
    clearInterval(walkTimer);
    walkTimer = null;
    ui.walk.checked = false;
  }

  ui.walk.addEventListener("change", () => {
    if (!ui.walk.checked) {
      stopWalking();
      ui.gpsStatus.textContent = "Безперервна передача зупинена.";
      return;
    }
    latestPhone = null;
    stopWalk = watchGnss(
      (fix) => {
        latestPhone = fix;
        ui.phone.textContent = `${fix.lat.toFixed(7)}, ${fix.lon.toFixed(7)} ±${fix.acc.toFixed(1)} м`;
      },
      (err) => {
        stopWalking();
        ui.gpsStatus.textContent = `Помилка геолокації: ${err.message}`;
      },
    );
    ui.gpsStatus.textContent = `Позиція телефона йде в тег кожні ${WALK_PERIOD_MS / 1000} с. Несіть телефон поруч з тегом.`;
    walkTimer = setInterval(async () => {
      const fix = latestPhone;
      if (!active || refBusy || !fix || Date.now() - fix.time > WALK_MAX_AGE_MS || fix.acc > MAX_ACCURACY_M) return;
      refBusy = true;
      try {
        await run(`ref ${fix.lat.toFixed(8)} ${fix.lon.toFixed(8)} ${fix.acc.toFixed(1)} walk`);
      } catch {
        // one lost point is fine
      } finally {
        refBusy = false;
      }
    }, WALK_PERIOD_MS);
  });

  // ------------------------------------------------------------ CSV ----

  function downloadCsv() {
    if (!session || session.rows.length === 0) return;
    const head = ["time", "kind", "label", "lat", "lon", "acc_m", "x_m", "y_m", "fix_x_m", "fix_y_m", "err_m", "hdop", "rms_m", "beacons"];
    const lines = [head.join(",")];
    for (const r of session.rows) {
      lines.push(
        [
          new Date(r.time).toISOString(),
          r.kind,
          r.label ?? "",
          fmt(r.lat, 8),
          fmt(r.lon, 8),
          fmt(r.acc, 1),
          fmt(r.x, 3),
          fmt(r.y, 3),
          fmt(r.fixX, 3),
          fmt(r.fixY, 3),
          fmt(r.err, 3),
          fmt(r.hdop, 2),
          fmt(r.rms, 3),
          r.n ?? "",
        ].join(","),
      );
    }
    const blob = new Blob([`${lines.join("\n")}\n`], { type: "text/csv" });
    const a = document.createElement("a");
    const stamp = new Date(session.started).toISOString().slice(0, 19).replace(/[:T]/g, "-");
    a.href = URL.createObjectURL(blob);
    a.download = `tof-session-${stamp}.csv`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  }

  ui.csv.addEventListener("click", downloadCsv);

  serial.addEventListener("connect", updateButtons);
  serial.addEventListener("disconnect", () => {
    if (active) {
      ui.state.textContent = "Тег від'єднано. Картка пише далі; сесію завершить «Завершити» після повторного під'єднання.";
    }
    stopWalking();
    updateButtons();
  });

  if (!gnssAvailable()) ui.gpsStatus.textContent = "Геолокація недоступна (потрібен https).";
  showStats();
  showSaved();
}
