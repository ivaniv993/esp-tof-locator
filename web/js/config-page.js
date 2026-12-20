// Config page: connection handling, device panel and console log.

import { initBeaconGeo } from "./beacon-geo.js";
import { SerialConsole } from "./serial-console.js";
import { initTestSession } from "./test-session.js";

const MAX_LOG_ROWS = 2000;
const HISTORY_SIZE = 50;

const serial = new SerialConsole();
const $ = (id) => document.getElementById(id);

const ui = {
  connect: $("connect"),
  disconnect: $("disconnect"),
  status: $("status"),
  log: $("log"),
  form: $("command-form"),
  input: $("command"),
  send: $("send"),
  clear: $("clear"),
  quick: document.querySelectorAll("[data-command]"),
  device: {
    role: $("dev-role"),
    version: $("dev-version"),
    mac: $("dev-mac"),
    psram: $("dev-psram"),
    uptime: $("dev-uptime"),
    reset: $("dev-reset"),
  },
};

const history = [];
let historyIndex = -1;

// ---------------------------------------------------------------- log ----

function appendRow(node) {
  const atBottom = ui.log.scrollTop + ui.log.clientHeight >= ui.log.scrollHeight - 4;
  ui.log.appendChild(node);
  while (ui.log.childElementCount > MAX_LOG_ROWS) ui.log.firstElementChild.remove();
  if (atBottom) ui.log.scrollTop = ui.log.scrollHeight;
}

function textRow(text, className) {
  const row = document.createElement("div");
  row.className = `row ${className ?? ""}`;
  row.textContent = text;
  return row;
}

function jsonRow(obj) {
  const row = document.createElement("div");
  const failed = obj.ok === false || obj.type === "error";
  row.className = `row ${failed ? "err" : ""}`;

  const badge = document.createElement("span");
  badge.className = "badge";
  badge.textContent = obj.cmd !== undefined && obj.type === "reply" ? obj.cmd || "?" : obj.type ?? "json";
  row.appendChild(badge);

  for (const [key, value] of Object.entries(obj)) {
    if (key === "type" || (key === "cmd" && obj.type === "reply")) continue;
    const k = document.createElement("span");
    k.className = "k";
    k.textContent = ` ${key}=`;
    row.appendChild(k);
    row.appendChild(document.createTextNode(typeof value === "string" ? value : JSON.stringify(value)));
  }
  return row;
}

// ------------------------------------------------------- device panel ----

function formatUptime(ms) {
  const s = Math.floor(ms / 1000);
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  return `${h} год ${m} хв ${s % 60} с`;
}

function updateDevice(obj) {
  const d = ui.device;
  if (obj.role) d.role.textContent = obj.role === "beacon" ? "маяк" : obj.role === "tag" ? "тег" : obj.role;
  if (obj.version) d.version.textContent = obj.version;
  if (obj.mac) d.mac.textContent = obj.mac;
  if (typeof obj.psram === "number") d.psram.textContent = obj.psram > 0 ? `${(obj.psram / 1048576).toFixed(1)} МБ` : "немає";
  if (typeof obj.uptime_ms === "number") d.uptime.textContent = formatUptime(obj.uptime_ms);
  if (obj.reset) d.reset.textContent = obj.reset;
}

function clearDevice() {
  for (const el of Object.values(ui.device)) el.textContent = "—";
}

// --------------------------------------------------------- connection ----

function setConnected(connected) {
  ui.connect.disabled = connected;
  ui.disconnect.disabled = !connected;
  ui.input.disabled = !connected;
  ui.send.disabled = !connected;
  for (const b of ui.quick) b.disabled = !connected;
  ui.status.textContent = connected ? "під'єднано" : "не під'єднано";
  ui.status.classList.toggle("connected", connected);
}

async function sendCommand(text) {
  const command = text.trim();
  if (!command) return;
  appendRow(textRow(`> ${command}`, "tx"));
  try {
    await serial.send(command);
  } catch (error) {
    appendRow(textRow(`помилка надсилання: ${error.message}`, "err"));
  }
}

serial.addEventListener("line", (event) => {
  const { text, json } = event.detail;
  if (json) {
    appendRow(jsonRow(json));
    if (json.type === "boot" || (json.type === "reply" && (json.cmd === "info" || json.cmd === "version"))) {
      updateDevice(json);
    }
  } else {
    appendRow(textRow(text));
  }
});

serial.addEventListener("connect", async () => {
  setConnected(true);
  appendRow(textRow("— порт відкрито —"));
  await sendCommand("info");
});

serial.addEventListener("disconnect", () => {
  setConnected(false);
  clearDevice();
  appendRow(textRow("— порт закрито —"));
});

ui.connect.addEventListener("click", async () => {
  try {
    await serial.connect();
  } catch (error) {
    if (error.name !== "NotFoundError") {
      // NotFoundError = the user closed the port picker
      appendRow(textRow(`не вдалося відкрити порт: ${error.message}`, "err"));
    }
  }
});

ui.disconnect.addEventListener("click", () => serial.disconnect());

ui.form.addEventListener("submit", async (event) => {
  event.preventDefault();
  const text = ui.input.value;
  if (!text.trim()) return;
  history.unshift(text);
  history.length = Math.min(history.length, HISTORY_SIZE);
  historyIndex = -1;
  ui.input.value = "";
  await sendCommand(text);
});

ui.input.addEventListener("keydown", (event) => {
  if (event.key === "ArrowUp" && historyIndex + 1 < history.length) {
    historyIndex += 1;
  } else if (event.key === "ArrowDown" && historyIndex >= 0) {
    historyIndex -= 1;
  } else {
    return;
  }
  event.preventDefault();
  ui.input.value = historyIndex >= 0 ? history[historyIndex] : "";
});

ui.clear.addEventListener("click", () => ui.log.replaceChildren());

for (const button of ui.quick) {
  button.addEventListener("click", () => sendCommand(button.dataset.command));
}

setConnected(false);
initBeaconGeo({ serial, sendCommand });
initTestSession({ serial, sendCommand });
if (!SerialConsole.supported()) {
  $("unsupported").classList.remove("hidden");
  ui.connect.disabled = true;
}
