#ifdef ARDUINO

#include "ota_server.h"

#include <Arduino.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <string.h>

#include "json_line.h"
#include "ota_logic.h"

namespace ota {

namespace {

const char kPage[] = R"HTML(<!DOCTYPE html>
<html lang="uk"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Оновлення ToF Locator</title>
<style>body{font-family:system-ui,sans-serif;max-width:540px;margin:24px auto;padding:0 16px;line-height:1.5}
progress{width:100%;height:18px}button{font:inherit;padding:8px 16px}.err{color:#a32d2d}.ok{color:#3b6d11}
code{font-size:.95em}</style></head><body>
<h1>Оновлення прошивки</h1>
<p>Пристрій: <b>%ROLE%</b>, версія <code>%VERSION%</code>, MAC <code>%MAC%</code></p>
<p>Виберіть <code>firmware.bin</code> для ролі «%ROLE%» (сайт ivaniv993.github.io/esp-tof-locator, сторінка
«Прошивка»; файл треба завантажити заздалегідь, поки є інтернет).</p>
<p><input type="file" id="f" accept=".bin"> <button id="b">Завантажити</button></p>
<p><progress id="p" max="100" value="0"></progress></p>
<p id="s"></p>
<script>
const b=document.getElementById('b'),f=document.getElementById('f'),p=document.getElementById('p'),s=document.getElementById('s');
function say(t,c){s.textContent=t;s.className=c||'';}
b.onclick=function(){
  if(!f.files.length){say('Спершу виберіть файл.','err');return;}
  b.disabled=true;p.value=0;say('Завантаження...');
  const d=new FormData();d.append('firmware',f.files[0]);
  const x=new XMLHttpRequest();x.open('POST','/update');
  x.upload.onprogress=function(e){if(e.lengthComputable)p.value=Math.round(e.loaded*100/e.total);};
  x.onload=function(){let r={};try{r=JSON.parse(x.responseText);}catch(e){}
    if(r.ok){p.value=100;say('Готово. Пристрій перезапускається з новою прошивкою.','ok');}
    else{say('Помилка: '+(r.err||('HTTP '+x.status))+'. Можна спробувати ще раз.','err');b.disabled=false;}};
  x.onerror=function(){say('Зв\u02bcязок перервано. Можна спробувати ще раз.','err');b.disabled=false;};
  x.send(d);
};
</script></body></html>
)HTML";

WebServer server(80);
ServerConfig cfg;
Progress prog;
RoleCheck* check = nullptr;  // created in start(): needs the role names

void touch() { prog.lastActivityMs = millis(); }

void fail(const char* reason) {
  if (Update.isRunning()) Update.abort();
  prog.phase = Phase::Failed;
  prog.error = reason;
}

void handleRoot() {
  touch();
  String page(kPage);
  page.replace("%ROLE%", strcmp(cfg.ownRole, "beacon") == 0 ? "маяк" : "тег");
  page.replace("%VERSION%", cfg.version);
  page.replace("%MAC%", cfg.mac);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html; charset=utf-8", page);
}

// Called for every chunk of the multipart upload.
void handleUpload() {
  touch();
  HTTPUpload& up = server.upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      check->reset();
      prog.received = 0;
      prog.error = nullptr;
      prog.phase = Phase::Receiving;
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) fail(Update.errorString());
      break;
    case UPLOAD_FILE_WRITE:
      if (prog.phase != Phase::Receiving) break;
      check->feed(up.buf, up.currentSize);
      if (Update.write(up.buf, up.currentSize) != up.currentSize) {
        fail(Update.errorString());
        break;
      }
      prog.received += up.currentSize;
      break;
    case UPLOAD_FILE_END: {
      if (prog.phase != Phase::Receiving) break;
      const char* reason = check->verdict();
      if (reason != nullptr) {
        fail(reason);  // not activated: the running firmware stays
        break;
      }
      if (!Update.end(true)) {
        fail(Update.errorString());
        break;
      }
      prog.phase = Phase::Done;
      break;
    }
    case UPLOAD_FILE_ABORTED:
      fail("завантаження перервано");
      break;
  }
}

// Called once the upload request is complete.
void handleUploadDone() {
  touch();
  telemetry::JsonLineBuf<192> j;
  if (prog.phase == Phase::Done) {
    j.field("ok", true).field("bytes", static_cast<unsigned long>(prog.received));
  } else {
    j.field("ok", false).field("err", prog.error != nullptr ? prog.error : "файл не отримано");
  }
  server.sendHeader("Connection", "close");
  server.send(200, "application/json; charset=utf-8", j.finish());
}

void handleNotFound() {
  touch();
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

}  // namespace

bool start(const ServerConfig& config) {
  cfg = config;
  static RoleCheck roleCheck(config.ownRole, config.otherRole);
  check = &roleCheck;
  prog = Progress();
  touch();

  WiFi.persistent(false);  // keep the access point settings out of the NVS flash
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(cfg.ssid, cfg.password, 1, 0, 1)) return false;
  // A few metres are enough to update the board standing next to it.
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/update", HTTP_POST, handleUploadDone, handleUpload);
  server.onNotFound(handleNotFound);
  server.begin();
  return true;
}

void poll() { server.handleClient(); }

const Progress& progress() { return prog; }

}  // namespace ota

#endif  // ARDUINO
