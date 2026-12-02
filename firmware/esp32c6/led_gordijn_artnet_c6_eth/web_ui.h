#pragma once

#include <pgmspace.h>

static const char WEB_UI_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="cs">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hello Fairy Art-Net Noda (ESP32-C6-ETH)</title>
<style>
:root{--bg:#0f131a;--card:#171d27;--bd:#283244;--tx:#e8edf5;--mut:#95a3b8;--ac:#38bdf8;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;}
*{box-sizing:border-box}
body{margin:0;padding:16px;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--tx);line-height:1.45}
.wrap{max-width:980px;margin:0 auto;display:grid;gap:14px}
h1{font-size:1.35rem;margin:0 0 2px}
.sub{color:var(--mut);font-size:.9rem}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(290px,1fr));gap:14px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:14px}
.card h2{margin:0 0 10px;font-size:1.05rem;color:var(--ac)}
.kv{display:grid;grid-template-columns:145px 1fr;gap:4px 8px;font-size:.9rem}
.kv b{color:var(--mut);font-weight:500}
.pill{display:inline-block;padding:2px 8px;border-radius:999px;font-size:.78rem;font-weight:600;background:#243044}
.ok{background:rgba(34,197,94,.18);color:var(--ok)}
.warn{background:rgba(245,158,11,.18);color:var(--warn)}
.err{background:rgba(239,68,68,.18);color:var(--err)}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:8px}
label{display:flex;flex-direction:column;gap:4px;font-size:.84rem;color:var(--mut);flex:1 1 155px}
input,select{background:#0d1117;color:var(--tx);border:1px solid var(--bd);border-radius:6px;padding:7px 9px;font-size:.92rem;width:100%}
button{background:#1e293b;color:var(--tx);border:1px solid var(--bd);border-radius:7px;padding:8px 12px;font-size:.9rem;cursor:pointer;font-weight:600}
button:hover{border-color:var(--ac)}
button.primary{background:#0284c7;border-color:#0284c7;color:#fff}
button.danger{background:#7f1d1d;border-color:#991b1b;color:#fecaca}
.msg{margin-top:8px;font-size:.86rem;min-height:1.2em;color:var(--ok)}
.msg.fail{color:var(--err)}
code{background:#0d1117;padding:1px 5px;border-radius:4px;font-size:.86rem}
</style>
</head>
<body>
<div class="wrap">
  <div>
    <h1>Hello Fairy Art-Net 4 Noda</h1>
    <div class="sub">Prokyber ESP32-C6-BUG + ESP32-BUG-ETH (W5500 PoE) • RMT 40 MHz na <code>GPIO18</code></div>
  </div>

  <div class="grid">
    <div class="card">
      <h2>Síť &amp; Ethernet</h2>
      <div class="kv">
        <b>Link:</b><span id="sLink">—</span>
        <b>IP adresa:</b><span id="sIp">—</span>
        <b>Maska / GW:</b><span id="sNet">—</span>
        <b>MAC adresa:</b><span id="sMac">—</span>
        <b>Režim IP:</b><span id="sDhcp">—</span>
      </div>
    </div>

    <div class="card">
      <h2>Art-Net 4 &amp; RMT Výstup</h2>
      <div class="kv">
        <b>Aktivní zdroj:</b><span id="sOp">—</span>
        <b>Art-Net FPS:</b><span id="sFps">—</span>
        <b>DMX pakety:</b><span id="sDmx">—</span>
        <b>Univerza [0/1/2]:</b><span id="sUni">—</span>
        <b>Poslední DMX:</b><span id="sAge">—</span>
        <b>RMT / Heap:</b><span id="sRmt">—</span>
      </div>
    </div>
  </div>

  <div class="card">
    <h2>Režim výstupu &amp; Rigging testy</h2>
    <div class="row">
      <button class="primary" onclick="setMode('artnet')">Art-Net Live (DMX)</button>
      <button onclick="setPattern(21)">Blackout</button>
      <button onclick="setPattern(20)">Červená</button>
      <button onclick="setPattern(22)">Zelená</button>
      <button onclick="setPattern(23)">Modrá</button>
      <button onclick="setPattern(5)">RGB Pruhy</button>
      <button onclick="setPattern(6)">Kruh</button>
      <button onclick="setPattern(7)">RGB Gradient</button>
      <button onclick="setPattern(8)">Duha</button>
      <button onclick="setPattern(9)">Srdce</button>
      <button onclick="setPattern(15)">Šachovnice</button>
      <button onclick="setPattern(18)">Oheň</button>
      <button onclick="setPattern(19)">Jiskry</button>
    </div>
    <div class="row" style="margin-top:12px">
      <label>Testovací vzor
        <select id="tPattern">
          <option value="21">21 - Blackout</option>
          <option value="20">20 - Solid Red</option>
          <option value="22">22 - Solid Green</option>
          <option value="23">23 - Solid Blue</option>
          <option value="5">5 - RGB pruhy</option>
          <option value="6">6 - Červený kruh</option>
          <option value="7">7 - RGB gradient</option>
          <option value="8">8 - Pohyblivá duha</option>
          <option value="9">9 - Pulzující srdce</option>
          <option value="10">10 - Mrkající smajlík</option>
          <option value="11">11 - Zlatá hvězda</option>
          <option value="12">12 - Kruhy</option>
          <option value="13">13 - Kometa</option>
          <option value="14">14 - Déšť</option>
          <option value="15">15 - Šachovnice</option>
          <option value="16">16 - Barevné vlny</option>
          <option value="17">17 - Scanner</option>
          <option value="18">18 - Oheň</option>
          <option value="19">19 - Jiskry</option>
        </select>
      </label>
      <label>Testovací jas (1–31)
        <input id="tBright" type="number" min="1" max="31" value="31">
      </label>
      <label>Rychlost kroku (100–1000 ms)
        <input id="tSpeed" type="number" min="100" max="1000" value="200">
      </label>
      <div style="align-self:flex-end">
        <button onclick="setMode('test')">Spustit vybraný test</button>
      </div>
    </div>
    <div class="msg" id="mMode"></div>
  </div>

  <div class="card">
    <h2>Konfigurace Art-Net &amp; Sítě (NVS)</h2>
    <form id="cfgForm" onsubmit="saveConfig(event)">
      <div class="row">
        <label>Art-Net Net (0–127)
          <input id="cNet" type="number" min="0" max="127" required>
        </label>
        <label>Art-Net Sub-Net (0–15)
          <input id="cSubnet" type="number" min="0" max="15" required>
        </label>
        <label>Start Universe (0–15)
          <input id="cUni" type="number" min="0" max="15" required>
        </label>
        <label>Kanálů na univerzum
          <select id="cChUni">
            <option value="510">510 (170 RGB px / uni)</option>
            <option value="512">512 (pakované RGB)</option>
          </select>
        </label>
      </div>
      <div class="row">
        <label>Mapování 400 px
          <select id="cMap">
            <option value="0">2D Matice (řádky zleva→fyzicky)</option>
            <option value="1">Raw drát (0..399 přímo)</option>
            <option value="2">2D Serpentine (cik-cak→fyzicky)</option>
          </select>
        </label>
        <label>Max. amplituda RGB (1–31)
          <input id="cMaxLvl" type="number" min="1" max="31" required>
        </label>
        <label>Při výpadku DMX
          <select id="cLossBeh">
            <option value="0">Držet poslední snímek</option>
            <option value="1">Blackout po timeoutu</option>
          </select>
        </label>
        <label>Timeout výpadku (ms)
          <input id="cLossMs" type="number" min="500" max="60000" required>
        </label>
      </div>
      <div class="row">
        <label>ShortName (ArtPoll, max 17 znaků)
          <input id="cShort" type="text" maxlength="17" required>
        </label>
        <label>Režim Ethernet IP
          <select id="cDhcp">
            <option value="1">DHCP + Static Fallback</option>
            <option value="0">Pevná statická IP</option>
          </select>
        </label>
        <label>Fallback timeout (ms)
          <input id="cDhcpMs" type="number" min="2000" max="60000" required>
        </label>
      </div>
      <div class="row">
        <label>Statická / Fallback IP
          <input id="cIp" type="text" required placeholder="2.0.0.100">
        </label>
        <label>Maska sítě
          <input id="cMask" type="text" required placeholder="255.0.0.0">
        </label>
        <label>Výchozí brána (GW)
          <input id="cGw" type="text" required placeholder="2.0.0.1">
        </label>
      </div>
      <div class="row" style="margin-top:12px">
        <button type="submit" class="primary">Uložit do NVS</button>
        <button type="button" onclick="postAction('/api/reboot','Restartuji...')">Restartovat</button>
        <button type="button" class="danger" onclick="if(confirm('Obnovit tovární nastavení?')) postAction('/api/reset','Obnovuji tovární nastavení...')">Tovární reset</button>
      </div>
      <div class="msg" id="mCfg"></div>
    </form>
  </div>
</div>

<script>
let cfgLoaded=false;
const $=id=>document.getElementById(id);
function showMsg(id,txt,fail){const el=$(id);el.textContent=txt;el.className='msg'+(fail?' fail':'');}
function pill(txt,cls){return '<span class="pill '+cls+'">'+txt+'</span>';}

async function refresh(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    const s=await r.json();
    $('sLink').innerHTML=s.ethConnected?pill('UP '+s.ethSpeed+'M '+(s.ethFullDuplex?'FD':'HD'),'ok'):pill('DOWN','err');
    $('sIp').textContent=s.ip||'0.0.0.0';
    $('sNet').textContent=(s.mask||'-')+' / '+(s.gw||'-');
    $('sMac').textContent=s.mac||'-';
    $('sDhcp').textContent=s.dhcpActive?(s.dhcpFallbackApplied?'DHCP → Fallback':'DHCP'):'Statická IP';
    $('sOp').innerHTML=s.opMode==='artnet'?pill('Art-Net Live','ok'):pill('Test #'+s.testPattern,'warn');
    $('sFps').textContent=s.artnetFps+' fps';
    $('sDmx').textContent=s.dmxPacketsRx+' (Poll '+s.pollRx+', Sync '+s.syncRx+')';
    $('sUni').textContent=s.uniPackets.join(' / ');
    $('sAge').textContent=s.dmxPacketsRx?(s.lastDmxAgeMs+' ms'):'čeká na DMX';
    $('sRmt').textContent=(s.rmtFaulted?'FAULT':(s.rmtRunning?'RUN':'STOP'))+' | cyc '+s.cycles+' | '+s.heap+' B';

    if(!cfgLoaded && s.config){
      const c=s.config;
      $('cNet').value=c.net;
      $('cSubnet').value=c.subnet;
      $('cUni').value=c.startUni;
      $('cChUni').value=String(c.chPerUni);
      $('cMap').value=String(c.mapping);
      $('cMaxLvl').value=c.maxLevel;
      $('cLossBeh').value=String(c.lossBehavior);
      $('cLossMs').value=c.lossTimeoutMs;
      $('cShort').value=c.shortName;
      $('cDhcp').value=c.useDhcp?'1':'0';
      $('cDhcpMs').value=c.dhcpFallbackMs;
      $('cIp').value=c.staticIp;
      $('cMask').value=c.staticMask;
      $('cGw').value=c.staticGw;
      $('tPattern').value=String(s.testPattern>=5?s.testPattern:9);
      $('tBright').value=s.testBrightness;
      $('tSpeed').value=s.testSpeed;
      cfgLoaded=true;
    }
  }catch(e){}
}

async function setMode(op){
  const body=new URLSearchParams({
    op:op,
    pattern:$('tPattern').value,
    brightness:$('tBright').value,
    speed:$('tSpeed').value
  });
  try{
    const r=await fetch('/api/mode',{method:'POST',body});
    const j=await r.json();
    showMsg('mMode',j.ok?(op==='artnet'?'Přepnuto na Art-Net Live':'Testovací vzor aktivní'):(j.error||'Chyba'),!j.ok);
    refresh();
  }catch(e){showMsg('mMode','Chyba komunikace',true);}
}
function setPattern(p){$('tPattern').value=String(p);setMode('test');}

async function saveConfig(ev){
  ev.preventDefault();
  const body=new URLSearchParams({
    net:$('cNet').value,
    subnet:$('cSubnet').value,
    startUni:$('cUni').value,
    chPerUni:$('cChUni').value,
    mapping:$('cMap').value,
    maxLevel:$('cMaxLvl').value,
    lossBehavior:$('cLossBeh').value,
    lossTimeoutMs:$('cLossMs').value,
    shortName:$('cShort').value,
    useDhcp:$('cDhcp').value,
    dhcpFallbackMs:$('cDhcpMs').value,
    staticIp:$('cIp').value,
    staticMask:$('cMask').value,
    staticGw:$('cGw').value
  });
  try{
    const r=await fetch('/api/config',{method:'POST',body});
    const j=await r.json();
    showMsg('mCfg',j.ok?(j.rebooting?'Uloženo, restartuji síťové rozhraní...':'Konfigurace uložena do NVS.'):(j.error||'Chyba'),!j.ok);
    cfgLoaded=false;
    if(j.rebooting) setTimeout(()=>location.reload(),3500);
    else refresh();
  }catch(e){showMsg('mCfg','Chyba ukládání',true);}
}

async function postAction(url,okText){
  try{
    await fetch(url,{method:'POST'});
    showMsg('mCfg',okText,false);
    setTimeout(()=>location.reload(),3500);
  }catch(e){showMsg('mCfg','Chyba komunikace',true);}
}

refresh();
setInterval(refresh,1000);
</script>
</body>
</html>
)rawliteral";
