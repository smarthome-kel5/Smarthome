#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>
#include <time.h>
#include <esp_timer.h>

// ===============================
// KONFIGURASI WIFI & WEB
// ===============================
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YPUR_WIFI_PASSWORD";
const char* HOSTNAME  = "YOUR_HOSTNAME";

// Ganti kredensial ini sebelum digunakan.
const char* WEB_USER = "YOUR_WEB_USER";
const char* WEB_PASS = "YOUR_WEB_PASSWORD";

const long GMT_OFFSET_SEC = 7 * 3600; // WIB

// ===============================
// PIN
// ===============================
#define SS_PIN      5
#define RST_PIN     22
#define SCK_PIN     18
#define MISO_PIN    19
#define MOSI_PIN    23
#define SERVO_PIN   13
#define BUZZER_PIN  27
#define LED_PIN     26

const int DOOR_CLOSED_ANGLE = 0;
const int DOOR_OPEN_ANGLE   = 90;
const unsigned long RFID_DOOR_OPEN_MS = 2000;
const unsigned long WEB_DOOR_OPEN_MS  = 5000;

MFRC522 rfid(SS_PIN, RST_PIN);
Servo servo;
WebServer server(80);

// ===============================
// STATE
// ===============================
bool doorOpen = false;
bool houseLightOn = false;
bool rfidOk = false;
bool netStarted = false;
unsigned long doorCloseAt = 0;
unsigned long lastWifiTry = 0;
unsigned long lastScan = 0;
unsigned long lastRfidCheck = 0;
int totalScan = 0;

// Buzzer non-blocking: durasi bergantian nyala, jeda, nyala
unsigned int beepStep[3];
int beepCount = 0;
int beepIndex = 0;
unsigned long beepNextAt = 0;

struct LogEntry {
  time_t ts;
  unsigned long upMs;
  char uid[32];
  char type[24];
  bool ok;
};

const int LOG_SIZE = 30;
LogEntry logs[LOG_SIZE];
int logHead = 0;
int logCount = 0;

// ===============================
// HALAMAN WEB
// ===============================
const char APP_CSS[] PROGMEM = R"CSS(
:root{color-scheme:dark;--bg:#0a1122;--panel:#121d36;--line:#24365c;--text:#eaf2ff;--muted:#9db0d0;--blue:#60a5fa;--cyan:#22d3ee;--green:#34d399;--red:#fb7185}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:15px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
nav{position:fixed;inset:0 auto 0 0;width:224px;padding:22px 12px;background:#0d1730;border-right:1px solid var(--line);z-index:2}
nav b{display:block;font-size:1.15rem;padding:0 12px 20px}
nav a{display:flex;align-items:center;gap:12px;min-height:46px;padding:8px 12px;border-radius:10px;color:var(--muted);text-decoration:none}
nav a[aria-current]{background:#1b2d54;color:var(--cyan)}
svg{width:21px;height:21px;fill:none;stroke:currentColor;stroke-width:2;flex:none}
main{margin-left:224px;padding:28px;max-width:1200px}
header{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:10px;margin-bottom:20px}
h1{font-size:1.6rem;margin:0}h2{font-size:1rem;margin:0 0 12px;display:flex;gap:10px;align-items:center}h2 svg{color:var(--cyan)}
.muted{color:var(--muted);font-size:.85rem}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,280px),1fr));gap:14px;margin-bottom:14px}
.card{background:var(--panel);border:1px solid var(--line);border-radius:16px;padding:18px;min-width:0;margin-bottom:14px}
.grid .card{margin:0}
dl{margin:0}dl div{display:flex;justify-content:space-between;gap:12px;padding:9px 0;border-top:1px solid var(--line)}
dt{color:var(--muted)}dd{margin:0;text-align:right;overflow-wrap:anywhere;font-weight:600}
.hero{display:flex;gap:28px;align-items:center}
.frame{width:96px;height:140px;border:4px solid var(--line);border-bottom-width:8px;border-radius:8px 8px 0 0;perspective:400px;background:#04202b;flex:none}
.leaf{height:100%;background:#1d4ed8;transform-origin:left;transition:transform .5s;position:relative}
.leaf::after{content:"";position:absolute;right:10px;top:50%;width:9px;height:9px;border-radius:50%;background:var(--cyan)}
.open .leaf{transform:rotateY(-68deg)}
.big{font-size:2rem;font-weight:750;margin:0}
.ok{color:var(--green)}.bad{color:var(--red)}.info{color:var(--cyan)}
.tag{display:inline-block;padding:2px 9px;border-radius:6px;border:1px solid currentColor;font-size:.8rem;font-weight:700}
.row{display:flex;flex-wrap:wrap;gap:10px;margin-top:14px}
button,input,select{font:inherit;min-height:44px;border-radius:10px;border:1px solid var(--line);background:#1b2d54;color:var(--text);padding:9px 14px}
button{cursor:pointer;font-weight:650}button:hover{filter:brightness(1.2)}button:active{transform:scale(.97)}
button:disabled{opacity:.5;cursor:not-allowed}
button.go{background:var(--green);border-color:var(--green);color:#04251a}
button.danger{background:var(--red);border-color:var(--red);color:#35060f}
:focus-visible{outline:3px solid var(--cyan);outline-offset:2px}
label{display:grid;gap:4px;font-size:.85rem;color:var(--muted);flex:1 1 180px}
table{width:100%;border-collapse:collapse;font-size:.88rem}
th,td{text-align:left;padding:10px 8px;border-bottom:1px solid var(--line);overflow-wrap:anywhere}th{color:var(--muted)}
#toast{position:fixed;right:16px;top:16px;max-width:calc(100% - 32px);padding:12px 16px;border-radius:10px;background:#1b2d54;border:1px solid var(--cyan);z-index:3}
#toast:empty{display:none}#toast.bad{border-color:var(--red)}
@media(max-width:760px){
nav{inset:auto 0 0 0;width:auto;display:flex;padding:6px 6px calc(6px + env(safe-area-inset-bottom));border:0;border-top:1px solid var(--line)}
nav b{display:none}nav a{flex:1;flex-direction:column;gap:2px;font-size:.72rem;justify-content:center;text-align:center}
main{margin:0;padding:18px 12px 96px}.hero{gap:18px}.big{font-size:1.6rem}
thead{display:none}tr{display:block;padding:8px 0;border-bottom:1px solid var(--line)}
td{display:flex;justify-content:space-between;gap:12px;border:0;padding:4px 0;text-align:right}td::before{content:attr(data-l);color:var(--muted)}
td[colspan]{display:block;text-align:center}td[colspan]::before{content:none}
}
@media(prefers-reduced-motion:reduce){*{transition:none!important}}
)CSS";

const char APP_JS[] PROGMEM = R"JS(
const $=id=>document.getElementById(id);
const page=document.body.dataset.p;
const icons={home:'M3 11l9-8 9 8M5 10v10h14V10',card:'M3 5h18v14H3zM3 10h18M7 15h4',gear:'M4 7h10M18 7h2M4 17h2M10 17h10M14 4v6M6 14v6',bulb:'M9 18h6M10 21h4M8 14a6 6 0 1 1 8 0c-1 1-1 2-1 4H9c0-2 0-3-1-4',wifi:'M2 9q10-9 20 0M5 13q7-6 14 0M9 17q3-3 6 0M12 20v1'};
const icon=n=>'<svg viewBox="0 0 24 24" aria-hidden="true"><path d="'+icons[n]+'"/></svg>';
document.querySelector('nav').innerHTML='<b>Smart Home</b>'+[['/','home','Dashboard'],['/rfid','card','RFID Access & History'],['/settings','gear','Device Control & Settings']].map(a=>'<a href="'+a[0]+'"'+(location.pathname===a[0]?' aria-current="page"':'')+'>'+icon(a[1])+'<span>'+a[2]+'</span></a>').join('');
document.querySelectorAll('[data-i]').forEach(e=>e.insertAdjacentHTML('afterbegin',icon(e.dataset.i)));

let state=null,logs=null,logKey='',epoch=0,busy=false,toastTimer;
function set(id,text,cls){const e=$(id);if(!e)return;e.textContent=text;if(cls!==undefined)e.className=cls;}
function toast(msg,bad){clearTimeout(toastTimer);set('toast',msg,bad?'bad':'');toastTimer=setTimeout(()=>set('toast',''),3500);}
async function api(url,opt){
  const c=new AbortController(),t=setTimeout(()=>c.abort(),5000);
  try{
    const r=await fetch(url,Object.assign({cache:'no-store',signal:c.signal},opt));
    if(!r.ok)throw new Error('HTTP '+r.status);
    return await r.json();
  }finally{clearTimeout(t);}
}
const duration=s=>Math.floor(s/86400)+' hari '+new Date(s%86400*1000).toISOString().slice(11,19);
const badge=ok=>{const s=document.createElement('span');s.className='tag '+(ok?'ok':'bad');s.textContent=ok?'✓ Diterima':'✕ Ditolak';return s;};
function clock(){if(epoch)set('clock',new Date((epoch+25200)*1000).toLocaleString('id-ID',{timeZone:'UTC',dateStyle:'full',timeStyle:'medium'})+' WIB');}
setInterval(()=>{if(epoch){epoch++;clock();}},1000);

function buttons(){
  document.querySelectorAll('[data-cmd]').forEach(b=>{
    const c=b.dataset.cmd;
    b.disabled=busy||!state||(c==='light?state=on'&&state.light)||(c==='light?state=off'&&!state.light)||(c==='door?state=close'&&!state.door);
  });
}
function render(){
  const d=state;
  set('conn','● ESP32 terhubung','ok');
  epoch=d.synced?d.epoch:0;if(epoch)clock();else set('clock','Waktu belum tersinkron (NTP)');
  set('door',d.door?'Terbuka':'Tertutup','big '+(d.door?'info':'ok'));
  if($('frame'))$('frame').className='frame'+(d.door?' open':'');
  set('doorNote',d.door?'Menutup otomatis dalam '+d.doorRemaining+' detik':'Menunggu kartu atau perintah');
  set('light',d.light?'ON':'OFF',d.light?'big info':'big');
  set('wifi',d.wifi?'Terhubung':'Terputus',d.wifi?'ok':'bad');
  set('rssi',d.rssi+' dBm');set('total',d.total);
  set('servo',(d.servo?'Aktif, ':'Tidak aktif, ')+d.angle+'°');
  set('rfid',d.rfid?'Siap':'Tidak terdeteksi',d.rfid?'ok':'bad');
  set('buzzer',d.buzzer?'Berbunyi':'Diam');
  set('uptime',duration(d.uptime));
  buttons();
}
function cell(tr,label,value){const td=document.createElement('td');td.dataset.l=label;td.append(value);tr.append(td);}
function table(){
  const body=$('rows');if(!body)return;
  let list=logs||[];
  if(page==='rfid'){
    const q=$('q').value.trim().toUpperCase(),f=$('f').value;
    list=list.filter(l=>l.uid.includes(q)&&(!f||String(l.ok)===f));
  }else list=list.slice(0,5);
  body.replaceChildren();
  if(!list.length){
    const td=body.insertRow().insertCell();td.colSpan=4;
    td.textContent=!logs?'Memuat riwayat...':logs.length?'Tidak ada data yang cocok. Ubah pencarian atau filter.':'Belum ada pemindaian. Tempelkan kartu pada pembaca.';
  }
  list.forEach(l=>{const tr=body.insertRow();cell(tr,'Waktu',l.t);cell(tr,'UID',l.uid);cell(tr,'Jenis',l.type);cell(tr,'Hasil',badge(l.ok));});
}
async function loadLogs(){
  try{
    logs=(await api('/api/logs')).logs;table();
    const l=logs[0];
    if(l){set('lastUid',l.uid);set('lastType',l.type);set('lastTime',l.t);if($('lastOk'))$('lastOk').replaceChildren(badge(l.ok));}
    return true;
  }catch(e){toast('Gagal memuat riwayat. Coba tekan refresh.',true);return false;}
}
async function loadDevice(manual){
  try{
    const d=await api('/api/device');
    Object.keys(d).forEach(k=>set('d_'+k,d[k]));
    if(manual)toast('Informasi perangkat diperbarui');
  }catch(e){toast('Gagal memuat informasi perangkat',true);}
}
async function refresh(){
  try{
    state=await api('/api/status');render();
    const key=String(state.total);
    if($('rows')&&(logs===null||key!==logKey)&&await loadLogs())logKey=key;
  }catch(e){
    state=null;epoch=0;buttons();
    set('conn','● ESP32 tidak terjangkau. Periksa WiFi atau muat ulang untuk login.','bad');
  }
}
async function poll(){await refresh();setTimeout(poll,2000);}
document.addEventListener('click',async e=>{
  const b=e.target.closest('button');if(!b)return;
  if(b.id==='reload'){if(await loadLogs())toast('Riwayat diperbarui');return;}
  if(b.id==='reinfo'){loadDevice(true);return;}
  const c=b.dataset.cmd;if(!c||busy)return;
  if(c==='door?state=open'&&!confirm('Buka pintu sekarang? Pastikan area pintu aman.'))return;
  busy=true;buttons();
  try{
    await api('/api/'+c,{method:'POST',headers:{'X-Smart-Home':'1'}});
    toast('Perintah berhasil dijalankan');await refresh();
  }catch(err){toast('Perintah gagal. Periksa koneksi ESP32.',true);}
  busy=false;buttons();
});
if($('q')){$('q').addEventListener('input',table);$('f').addEventListener('change',table);}
if(page==='settings')loadDevice();
table();poll();
)JS";

const char DASH_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Dashboard | Smart Home</title><link rel="stylesheet" href="/app.css?v=2"></head>
<body data-p="dash"><nav aria-label="Navigasi utama"></nav><main>
<header><div><h1>Dashboard</h1><div class="muted" id="clock">Memuat waktu...</div></div><div id="conn" role="status">Menghubungkan...</div></header>
<div class="grid">
<section class="card hero"><div class="frame" id="frame" aria-hidden="true"><div class="leaf"></div></div>
<div><h2>Pintu</h2><p class="big" id="door">-</p><div class="muted" id="doorNote">Memuat...</div>
<div class="row"><button class="danger" data-cmd="door?state=open" disabled>Buka pintu darurat</button></div></div></section>
<section class="card"><h2 data-i="bulb">Lampu rumah</h2><p class="big" id="light">-</p>
<div class="row"><button class="go" data-cmd="light?state=on" disabled>Nyalakan</button><button data-cmd="light?state=off" disabled>Matikan</button></div></section>
<section class="card"><h2 data-i="wifi">Perangkat</h2><dl>
<div><dt>WiFi</dt><dd id="wifi">-</dd></div><div><dt>Sinyal</dt><dd id="rssi">-</dd></div>
<div><dt>Servo</dt><dd id="servo">-</dd></div><div><dt>Pembaca RFID</dt><dd id="rfid">-</dd></div>
<div><dt>Total pemindaian</dt><dd id="total">-</dd></div></dl></section>
</div>
<section class="card"><h2 data-i="card">Aktivitas terakhir</h2><table><thead><tr><th>Waktu</th><th>UID</th><th>Jenis</th><th>Hasil</th></tr></thead><tbody id="rows"></tbody></table></section>
</main><div id="toast" role="status"></div><script src="/app.js?v=2"></script></body></html>)HTML";

const char RFID_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>RFID Access & History | Smart Home</title><link rel="stylesheet" href="/app.css?v=2"></head>
<body data-p="rfid"><nav aria-label="Navigasi utama"></nav><main>
<header><div><h1>RFID Access & History</h1><div class="muted" id="clock">Memuat waktu...</div></div><div id="conn" role="status">Menghubungkan...</div></header>
<div class="grid">
<section class="card"><h2 data-i="card">Kartu terakhir</h2><dl>
<div><dt>UID</dt><dd id="lastUid">Belum ada</dd></div><div><dt>Jenis kartu</dt><dd id="lastType">-</dd></div>
<div><dt>Hasil akses</dt><dd id="lastOk">-</dd></div><div><dt>Tanggal dan waktu</dt><dd id="lastTime">-</dd></div></dl></section>
<section class="card"><h2 data-i="wifi">Pembaca</h2><dl>
<div><dt>Status MFRC522</dt><dd id="rfid">-</dd></div><div><dt>Total pemindaian</dt><dd id="total">-</dd></div>
<div><dt>Kartu diterima</dt><dd>MIFARE 1KB</dd></div></dl></section>
</div>
<section class="card"><h2>Riwayat (maksimal 30)</h2>
<div class="row" style="margin:0 0 12px;align-items:end">
<label>Cari UID<input id="q" type="search" placeholder="Contoh: A1:B2" autocomplete="off"></label>
<label>Status akses<select id="f"><option value="">Semua</option><option value="true">Diterima</option><option value="false">Ditolak</option></select></label>
<button id="reload" type="button">Refresh riwayat</button></div>
<table><thead><tr><th>Waktu</th><th>UID</th><th>Jenis</th><th>Hasil</th></tr></thead><tbody id="rows"></tbody></table></section>
</main><div id="toast" role="status"></div><script src="/app.js?v=2"></script></body></html>)HTML";

const char SET_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Device Control & Settings | Smart Home</title><link rel="stylesheet" href="/app.css?v=2"></head>
<body data-p="settings"><nav aria-label="Navigasi utama"></nav><main>
<header><div><h1>Device Control & Settings</h1><div class="muted" id="clock">Memuat waktu...</div></div><div id="conn" role="status">Menghubungkan...</div></header>
<div class="grid">
<section class="card"><h2 data-i="bulb">Lampu rumah</h2><p class="big" id="light">-</p>
<div class="row"><button class="go" data-cmd="light?state=on" disabled>Nyalakan</button><button data-cmd="light?state=off" disabled>Matikan</button></div></section>
<section class="card"><h2 data-i="home">Pintu servo</h2><p class="big" id="door">-</p><div class="muted" id="doorNote">Memuat...</div>
<div class="row"><button class="danger" data-cmd="door?state=open" disabled>Buka pintu</button><button data-cmd="door?state=close" disabled>Tutup sekarang</button></div>
<p class="muted">Buka otomatis: kartu RFID 2 detik, web 5 detik. Posisi berdasarkan perintah ke servo, bukan sensor pintu.</p></section>
<section class="card"><h2 data-i="gear">Status aktuator</h2><dl>
<div><dt>Servo</dt><dd id="servo">-</dd></div><div><dt>Buzzer</dt><dd id="buzzer">-</dd></div>
<div><dt>Uptime</dt><dd id="uptime">-</dd></div><div><dt>RSSI</dt><dd id="rssi">-</dd></div></dl></section>
<section class="card"><h2 data-i="wifi">Jaringan</h2><dl>
<div><dt>SSID</dt><dd id="d_ssid">-</dd></div><div><dt>IP Address</dt><dd id="d_ip">-</dd></div>
<div><dt>Hostname mDNS</dt><dd id="d_host">-</dd></div><div><dt>MAC</dt><dd id="d_mac">-</dd></div>
<div><dt>Heap bebas (byte)</dt><dd id="d_heap">-</dd></div></dl></section>
<section class="card"><h2 data-i="card">Perangkat RFID</h2><dl>
<div><dt>Modul</dt><dd>MFRC522 (SPI)</dd></div><div><dt>Versi chip</dt><dd id="d_version">-</dd></div>
<div><dt>Status</dt><dd id="rfid">-</dd></div></dl></section>
<section class="card"><h2 data-i="gear">Pin GPIO</h2><dl>
<div><dt>RC522 SS / RST</dt><dd>5 / 22</dd></div><div><dt>SCK / MISO / MOSI</dt><dd>18 / 19 / 23</dd></div>
<div><dt>Servo</dt><dd>13</dd></div><div><dt>Buzzer</dt><dd>27</dd></div><div><dt>LED</dt><dd>26</dd></div></dl></section>
</div>
<button id="reinfo" type="button">Refresh informasi perangkat</button>
</main><div id="toast" role="status"></div><script src="/app.js?v=2"></script></body></html>)HTML";

// ===============================
// BUZZER (tanpa delay)
// ===============================
void startBeep(unsigned int on1, unsigned int off = 0, unsigned int on2 = 0) {
  beepStep[0] = on1;
  beepStep[1] = off;
  beepStep[2] = on2;
  beepCount = on2 ? 3 : 1;
  beepIndex = 0;
  beepNextAt = millis() + on1;
  digitalWrite(BUZZER_PIN, HIGH);
}

void updateBuzzer() {
  if (beepIndex >= beepCount || (long)(millis() - beepNextAt) < 0) return;
  beepIndex++;
  if (beepIndex >= beepCount) {
    digitalWrite(BUZZER_PIN, LOW);
    return;
  }
  digitalWrite(BUZZER_PIN, beepIndex % 2 == 0 ? HIGH : LOW);
  beepNextAt = millis() + beepStep[beepIndex];
}

void beepValid()   { startBeep(120, 100, 120); }
void beepInvalid() { startBeep(800); }

// ===============================
// RIWAYAT
// ===============================
void addLog(const String &uid, const String &type, bool ok) {
  LogEntry &e = logs[logHead];
  e.ts = time(nullptr);
  e.upMs = millis();
  e.ok = ok;
  strlcpy(e.uid, uid.c_str(), sizeof(e.uid));
  strlcpy(e.type, type.c_str(), sizeof(e.type));

  logHead = (logHead + 1) % LOG_SIZE;
  if (logCount < LOG_SIZE) logCount++;
  totalScan++;
}

void formatTime(const LogEntry &e, char *out, size_t size) {
  if (e.ts > 1700000000) {
    struct tm t;
    localtime_r(&e.ts, &t);
    strftime(out, size, "%d/%m/%Y %H:%M:%S", &t);
  } else {
    snprintf(out, size, "uptime %lus", e.upMs / 1000);
  }
}

// Escape karakter khusus agar JSON selalu valid
void jsonEscape(const char *in, char *out, size_t size) {
  size_t n = 0;
  for (; *in && n + 7 < size; in++) {
    unsigned char c = *in;
    if (c == '"' || c == '\\') {
      out[n++] = '\\';
      out[n++] = c;
    } else if (c < 0x20 || c > 0x7E) {
      n += snprintf(out + n, size - n, "\\u%04x", c);
    } else {
      out[n++] = c;
    }
  }
  out[n] = 0;
}

// ===============================
// PINTU
// ===============================
void openDoor(unsigned long durationMs) {
  servo.write(DOOR_OPEN_ANGLE);
  doorOpen = true;
  doorCloseAt = millis() + durationMs;
}

void closeDoor() {
  servo.write(DOOR_CLOSED_ANGLE);
  doorOpen = false;
  Serial.println("Servo -> posisi tertutup");
}

// ===============================
// AUTENTIKASI & WEB HANDLER
// ===============================
bool requireAuth() {
  if (!server.authenticate(WEB_USER, WEB_PASS)) {
    server.requestAuthentication(BASIC_AUTH, "Smart Home");
    return false;
  }
  return true;
}

// Perintah POST wajib membawa header khusus, sehingga situs lain
// tidak bisa memanfaatkan login yang tersimpan di browser (CSRF).
bool requireCommand() {
  if (!requireAuth()) return false;
  if (!server.hasHeader("X-Smart-Home")) {
    server.send(403, "text/plain", "Header X-Smart-Home diperlukan");
    return false;
  }
  return true;
}

void sendAsset(const char *mime, PGM_P content, const char *cache) {
  if (!requireAuth()) return;
  server.sendHeader("Cache-Control", cache);
  server.send_P(200, mime, content);
}

void sendJson(const char *json) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleStatus() {
  if (!requireAuth()) return;

  unsigned long remaining = 0;
  if (doorOpen && (long)(doorCloseAt - millis()) > 0) {
    remaining = (doorCloseAt - millis() + 999) / 1000;
  }
  time_t now = time(nullptr);
  bool wifi = WiFi.status() == WL_CONNECTED;

  char json[360];
  snprintf(json, sizeof(json),
    "{\"door\":%s,\"doorRemaining\":%lu,\"light\":%s,\"wifi\":%s,\"rssi\":%d,"
    "\"total\":%d,\"servo\":%s,\"angle\":%d,\"rfid\":%s,\"buzzer\":%s,"
    "\"uptime\":%lu,\"epoch\":%lu,\"synced\":%s}",
    doorOpen ? "true" : "false", remaining,
    houseLightOn ? "true" : "false",
    wifi ? "true" : "false", (int)WiFi.RSSI(), totalScan,
    servo.attached() ? "true" : "false",
    doorOpen ? DOOR_OPEN_ANGLE : DOOR_CLOSED_ANGLE,
    rfidOk ? "true" : "false",
    digitalRead(BUZZER_PIN) || beepIndex < beepCount ? "true" : "false",
    (unsigned long)(esp_timer_get_time() / 1000000ULL),
    (unsigned long)now, now > 1700000000 ? "true" : "false");
  sendJson(json);
}

// Riwayat dikirim per baris agar hemat RAM
void handleLogs() {
  if (!requireAuth()) return;

  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");
  server.sendContent("{\"logs\":[");

  for (int i = 0; i < logCount; i++) {
    const LogEntry &e = logs[(logHead - 1 - i + LOG_SIZE) % LOG_SIZE];
    char when[32], uid[96], type[96], row[280];
    formatTime(e, when, sizeof(when));
    jsonEscape(e.uid, uid, sizeof(uid));
    jsonEscape(e.type, type, sizeof(type));
    snprintf(row, sizeof(row), "%s{\"t\":\"%s\",\"uid\":\"%s\",\"type\":\"%s\",\"ok\":%s}",
             i ? "," : "", when, uid, type, e.ok ? "true" : "false");
    server.sendContent(row);
  }

  server.sendContent("]}");
  server.sendContent("");
}

void handleDevice() {
  if (!requireAuth()) return;

  char ssid[200];
  jsonEscape(WiFi.SSID().c_str(), ssid, sizeof(ssid));
  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);

  char json[480];
  snprintf(json, sizeof(json),
    "{\"ssid\":\"%s\",\"ip\":\"%s\",\"host\":\"%s.local\",\"mac\":\"%s\","
    "\"heap\":%lu,\"version\":\"0x%02X\"}",
    ssid, WiFi.localIP().toString().c_str(), HOSTNAME,
    WiFi.macAddress().c_str(), (unsigned long)ESP.getFreeHeap(), version);
  sendJson(json);
}

void handleLight() {
  if (!requireCommand()) return;

  String state = server.arg("state");
  if (state == "on") {
    houseLightOn = true;
  } else if (state == "off") {
    houseLightOn = false;
  } else {
    server.send(400, "text/plain", "State harus on atau off");
    return;
  }
  digitalWrite(LED_PIN, houseLightOn ? HIGH : LOW);
  sendJson(houseLightOn ? "{\"light\":true}" : "{\"light\":false}");
}

void handleDoor() {
  if (!requireCommand()) return;

  String state = server.arg("state");
  if (state == "open") {
    openDoor(WEB_DOOR_OPEN_MS);
    Serial.println("PERINTAH WEB: pintu dibuka (mode darurat)");
  } else if (state == "close") {
    closeDoor();
  } else {
    server.send(400, "text/plain", "State harus open atau close");
    return;
  }
  sendJson(doorOpen ? "{\"door\":true}" : "{\"door\":false}");
}

// ===============================
// WIFI
// ===============================
void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Menghubungkan WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
}

// Dijalankan saat WiFi pertama kali tersambung, termasuk bila
// sambungan baru berhasil setelah setup() selesai.
void startNetworkServices() {
  if (netStarted || WiFi.status() != WL_CONNECTED) return;
  configTime(GMT_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com");
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.println("Akses: http://smarthome.local");
  }
  Serial.println("Dashboard: http://" + WiFi.localIP().toString());
  netStarted = true;
}

void checkRfidReader() {
  byte v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  rfidOk = (v != 0x00 && v != 0xFF);
}

// ===============================
// SETUP
// ===============================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== ESP32 SMART HOME ===");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(100);
  checkRfidReader();

  servo.setPeriodHertz(50);
  servo.attach(SERVO_PIN, 500, 2400);
  servo.write(DOOR_CLOSED_ANGLE);

  connectWifi();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi gagal, RFID tetap berjalan; web belum dapat diakses.");
  }
  startNetworkServices();

  server.on("/", HTTP_GET, []() { sendAsset("text/html; charset=utf-8", DASH_HTML, "no-store"); });
  server.on("/rfid", HTTP_GET, []() { sendAsset("text/html; charset=utf-8", RFID_HTML, "no-store"); });
  server.on("/settings", HTTP_GET, []() { sendAsset("text/html; charset=utf-8", SET_HTML, "no-store"); });
  server.on("/app.css", HTTP_GET, []() { sendAsset("text/css", APP_CSS, "private, max-age=600"); });
  server.on("/app.js", HTTP_GET, []() { sendAsset("application/javascript; charset=utf-8", APP_JS, "private, max-age=600"); });
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/logs", HTTP_GET, handleLogs);
  server.on("/api/device", HTTP_GET, handleDevice);
  server.on("/api/light", HTTP_POST, handleLight);
  server.on("/api/door", HTTP_POST, handleDoor);
  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });

  const char *headers[] = {"X-Smart-Home"};
  server.collectHeaders(headers, 1);
  server.begin();

  Serial.println("Web server siap.");
  Serial.println("RC522 siap. Tempelkan kartu MIFARE 1KB.");
  startBeep(100);
}

// ===============================
// LOOP
// ===============================
void loop() {
  server.handleClient();
  updateBuzzer();
  startNetworkServices();

  static unsigned long lastIpPrint = 0;
  if (WiFi.status() == WL_CONNECTED && millis() - lastIpPrint > 10000) {
    lastIpPrint = millis();
    Serial.println("Dashboard: http://" + WiFi.localIP().toString());
  }

  // Sambung ulang WiFi otomatis
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 10000) {
    lastWifiTry = millis();
    WiFi.reconnect();
  }

  // Tutup pintu otomatis tanpa menghentikan web server
  if (doorOpen && (long)(millis() - doorCloseAt) >= 0) {
    closeDoor();
  }

  if (millis() - lastRfidCheck > 5000) {
    lastRfidCheck = millis();
    checkRfidReader();
  }

  // Cek kartu RFID
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  if (millis() - lastScan < 800) {
    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
    return;
  }
  lastScan = millis();

  MFRC522::PICC_Type type = rfid.PICC_GetType(rfid.uid.sak);
  String typeName = String(rfid.PICC_GetTypeName(type));

  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (i) uid += ":";
    if (rfid.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(rfid.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();

  Serial.println();
  Serial.println("KARTU TERDETEKSI!");
  Serial.println("UID: " + uid);
  Serial.println("Tipe kartu: " + typeName);

  if (type == MFRC522::PICC_TYPE_MIFARE_1K) {
    Serial.println("MIFARE 1KB TERDETEKSI!");
    openDoor(RFID_DOOR_OPEN_MS);
    houseLightOn = true;
    digitalWrite(LED_PIN, HIGH);
    addLog(uid, typeName, true);
    beepValid();
  } else {
    Serial.println("Kartu bukan MIFARE 1KB.");
    addLog(uid, typeName, false);
    beepInvalid();
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();

  Serial.println("Silakan tempelkan kartu lagi.");
}
