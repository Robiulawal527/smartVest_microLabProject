#pragma once
#include <pgmspace.h>

static const char WEB_UI_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>HealthVest OS · Dashboard</title>
<style>
:root{
  --bg:#060b16;--bg2:#0b1324;--card:rgba(17,27,48,.82);--card2:rgba(25,38,66,.9);
  --line:rgba(100,145,215,.18);--txt:#eef4ff;--mut:#8ca2c8;
  --cyan:#22e4ff;--coral:#ff5c7c;--mint:#2ee59d;--amber:#ffc845;
  --sky:#4da3ff;--violet:#b77dff;--lime:#9dff4d;--org:#ff9248;--pink:#ff79c6;
  --r:16px;--sh:0 10px 28px rgba(0,0,0,.38);
}
*{box-sizing:border-box;margin:0;padding:0}
body{
  font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;
  background:radial-gradient(900px 500px at 10% -10%,rgba(34,228,255,.12),transparent 60%),
             radial-gradient(700px 420px at 95% 0%,rgba(183,125,255,.13),transparent 60%),
             linear-gradient(180deg,var(--bg),var(--bg2) 60%,#050912);
  color:var(--txt);min-height:100vh;padding-bottom:44px;
}
.top{
  position:sticky;top:0;z-index:20;backdrop-filter:blur(14px);
  background:rgba(8,14,28,.82);border-bottom:1px solid var(--line);
  padding:12px 16px;display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap;
}
.brand{display:flex;align-items:center;gap:10px}
.logo{
  width:38px;height:38px;border-radius:12px;display:grid;place-items:center;
  background:linear-gradient(135deg,var(--cyan),var(--violet));
  box-shadow:0 0 22px rgba(34,228,255,.32);font-size:19px;font-weight:900;color:#06101f;
}
.brand h1{font-size:17px;letter-spacing:.2px;line-height:1.1}
.brand small{color:var(--mut);font-size:11px;display:flex;align-items:center;gap:6px;margin-top:2px}
.dot{width:8px;height:8px;border-radius:50%;background:var(--mint);box-shadow:0 0 10px var(--mint);display:inline-block}
.dot.off{background:var(--coral);box-shadow:0 0 10px var(--coral)}
.dot.warn{background:var(--amber);box-shadow:0 0 10px var(--amber)}
.pills{display:flex;gap:6px;flex-wrap:wrap;align-items:center}
.pill{
  font-size:11px;font-weight:700;padding:4px 9px;border-radius:999px;
  border:1px solid var(--line);background:rgba(20,32,58,.9);color:var(--txt);white-space:nowrap;
}
.pill.ok{color:#052014;background:var(--mint);border-color:transparent}
.pill.bad{color:#fff;background:#d93654;border-color:transparent}
.pill.warn{color:#1f1500;background:var(--amber);border-color:transparent}
.pill.info{color:#031824;background:var(--cyan);border-color:transparent}
.pill.vio{color:#19082b;background:var(--violet);border-color:transparent}

.wrap{max-width:1160px;margin:0 auto;padding:14px}
.alert{
  display:none;margin-bottom:14px;border-radius:var(--r);padding:16px 18px;
  align-items:center;justify-content:space-between;gap:14px;flex-wrap:wrap;
  box-shadow:0 12px 34px rgba(0,0,0,.5);animation:pulse .7s infinite alternate;
}
.alert.show{display:flex}
.alert.fall{background:linear-gradient(135deg,#9f102c,#d92b45);border:2px solid var(--amber)}
.alert.ring{background:linear-gradient(135deg,#7a0c31,#c02247);border:2px solid var(--amber)}
.alert.out{background:linear-gradient(135deg,#0c2f7a,#1859c9);border:2px solid var(--cyan)}
.alert.act{background:linear-gradient(135deg,#065c3b,#0fa36c);border:2px solid var(--lime);animation:none}
@keyframes pulse{from{filter:brightness(1)}to{filter:brightness(1.16)}}
.alert h2{font-size:19px;letter-spacing:.3px}
.alert p{font-size:13px;opacity:.92;margin-top:2px}
.count{font-size:38px;font-weight:900;min-width:56px;text-align:center;color:var(--amber);text-shadow:0 0 18px rgba(255,200,69,.6)}

/* Fixed TOP Fall Warning Banner & Fixed BOTTOM Calling Dock */
.topWarn{
  position:fixed;top:0;left:0;right:0;z-index:1000;display:none;flex-direction:column;
  background:linear-gradient(135deg,#8b0a24,#d92b45);border-bottom:3px solid var(--amber);
  box-shadow:0 12px 36px rgba(0,0,0,.65);animation:pulse .65s infinite alternate;
}
.topWarn.show{display:flex}
.topWarn .in{
  max-width:1160px;width:100%;margin:0 auto;padding:12px 16px;
  display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap;
}
.topWarn .wcnt{
  font-size:34px;font-weight:900;min-width:56px;height:56px;border-radius:14px;
  display:flex;align-items:center;justify-content:center;
  background:rgba(0,0,0,.32);border:2px solid var(--amber);color:var(--amber);
  text-shadow:0 0 14px rgba(255,200,69,.65);
}
.topWarn h2{font-size:19px;letter-spacing:.35px;color:#fff;margin:0}
.topWarn p{font-size:13px;color:rgba(255,255,255,.92);margin-top:2px}
.topWarn .tapCancel{
  border:none;border-radius:14px;padding:13px 22px;font-size:15px;font-weight:900;cursor:pointer;
  color:#031c11;background:linear-gradient(135deg,#3ef5a3,#00d68f);
  box-shadow:0 8px 24px rgba(0,214,143,.45);letter-spacing:.4px;transition:transform .12s;
}
.topWarn .tapCancel:active{transform:scale(.96)}
.wbar{height:5px;width:100%;background:rgba(0,0,0,.35);overflow:hidden}
.wbar>i{display:block;height:100%;width:100%;background:linear-gradient(90deg,var(--amber),#fff3b0);transition:width .15s linear}

.botCall{
  position:fixed;bottom:0;left:0;right:0;z-index:1000;display:none;flex-direction:column;
  box-shadow:0 -12px 36px rgba(0,0,0,.65);
}
.botCall.show{display:flex}
.botCall.pre{background:linear-gradient(135deg,#092458,#1446a8);border-top:3px solid var(--cyan)}
.botCall.out{background:linear-gradient(135deg,#0c2f7a,#1859c9);border-top:3px solid var(--cyan);animation:pulse .85s infinite alternate}
.botCall.ring{background:linear-gradient(135deg,#7a0c31,#c02247);border-top:3px solid var(--amber);animation:pulse .65s infinite alternate}
.botCall.act{background:linear-gradient(135deg,#065c3b,#0fa36c);border-top:3px solid var(--lime)}
.botCall .in{
  max-width:1160px;width:100%;margin:0 auto;padding:12px 16px;
  display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap;
}
.botCall .cico{
  font-size:26px;min-width:50px;height:50px;border-radius:14px;
  display:flex;align-items:center;justify-content:center;
  background:rgba(255,255,255,.12);border:1.5px solid rgba(255,255,255,.28);
}
.botCall h2{font-size:18px;letter-spacing:.3px;color:#fff;margin:0}
.botCall p{font-size:13px;color:rgba(255,255,255,.92);margin-top:2px}
.cbar{height:6px;width:100%;background:rgba(0,0,0,.35);overflow:hidden}
.cbar>i{display:block;height:100%;width:0;background:linear-gradient(90deg,var(--cyan),var(--lime));transition:width .15s linear}
body.has-top-warn{padding-top:96px}
body.has-bot-call{padding-bottom:100px}

.tabs{display:flex;gap:8px;overflow-x:auto;padding-bottom:6px;margin-bottom:12px}
.tab{
  padding:9px 15px;border-radius:12px;border:1px solid var(--line);cursor:pointer;
  background:var(--card);color:var(--mut);font-weight:700;font-size:13px;white-space:nowrap;
  transition:.18s;
}
.tab.active{
  color:#04121f;background:linear-gradient(135deg,var(--cyan),var(--sky));
  border-color:transparent;box-shadow:0 6px 18px rgba(34,228,255,.25);
}
.pane{display:none}.pane.active{display:block}

.grid{display:grid;gap:12px}
.g4{grid-template-columns:repeat(auto-fit,minmax(160px,1fr))}
.g3{grid-template-columns:repeat(auto-fit,minmax(230px,1fr))}
.g2{grid-template-columns:repeat(auto-fit,minmax(290px,1fr))}

.card{
  background:var(--card);border:1px solid var(--line);border-radius:var(--r);
  padding:14px;box-shadow:var(--sh);position:relative;overflow:hidden;
}
.card::before{
  content:"";position:absolute;top:0;left:0;right:0;height:3px;
  background:var(--ac,var(--cyan));opacity:.92;
}
.clbl{font-size:11px;font-weight:700;letter-spacing:.7px;text-transform:uppercase;color:var(--mut);display:flex;justify-content:space-between;align-items:center}
.kval{font-size:31px;font-weight:800;margin:8px 0 4px;line-height:1;letter-spacing:-.5px}
.ksub{font-size:12px;color:var(--mut)}
.meter{height:6px;border-radius:999px;background:rgba(255,255,255,.08);margin-top:10px;overflow:hidden}
.meter>i{display:block;height:100%;border-radius:999px;background:var(--ac,var(--cyan));transition:width .35s}

.chartBox{height:165px;width:100%;margin-top:8px}
canvas{width:100%;height:100%;display:block;border-radius:10px;background:rgba(6,11,22,.65)}

.btns{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
.btn{
  border:1px solid var(--line);background:var(--card2);color:var(--txt);
  padding:9px 13px;border-radius:11px;font-weight:700;font-size:12px;cursor:pointer;
  transition:.15s;display:inline-flex;align-items:center;gap:6px;
}
.btn:hover{transform:translateY(-1px);filter:brightness(1.12)}
.btn:active{transform:translateY(0)}
.btn.pri{background:linear-gradient(135deg,var(--cyan),var(--sky));color:#04121f;border-color:transparent}
.btn.ok{background:linear-gradient(135deg,var(--mint),#10b981);color:#041d13;border-color:transparent}
.btn.sos{background:linear-gradient(135deg,#ff4d6d,#d91b41);color:#fff;border-color:transparent}
.btn.warn{background:linear-gradient(135deg,var(--amber),var(--org));color:#211200;border-color:transparent}
.btn.vio{background:linear-gradient(135deg,var(--violet),var(--pink));color:#1a072d;border-color:transparent}

.field{margin-bottom:11px}
.field label{display:flex;justify-content:space-between;font-size:12px;font-weight:700;color:#cfe0ff;margin-bottom:5px}
.field label span{color:var(--cyan)}
input[type=text],input[type=password],input[type=number],select{
  width:100%;padding:9px 11px;border-radius:10px;border:1px solid var(--line);
  background:rgba(6,11,22,.82);color:var(--txt);font-size:13px;outline:none;
}
input:focus,select:focus{border-color:var(--cyan);box-shadow:0 0 0 2px rgba(34,228,255,.18)}
input[type=range]{width:100%;accent-color:var(--cyan);cursor:pointer}
.sw{display:flex;align-items:center;justify-content:space-between;padding:8px 0;border-bottom:1px solid rgba(255,255,255,.06);font-size:13px}
.sw:last-child{border-bottom:none}
.sw input{width:40px;height:21px;accent-color:var(--mint);cursor:pointer}

.tbl{width:100%;border-collapse:collapse;font-size:12px;margin-top:6px}
.tbl th,.tbl td{padding:7px 8px;border-bottom:1px solid rgba(255,255,255,.07);text-align:left}
.tbl th{color:var(--mut);font-size:11px;text-transform:uppercase;letter-spacing:.5px}
.log{max-height:280px;overflow:auto;font-family:ui-monospace,Consolas,monospace;font-size:11.5px;background:rgba(5,9,18,.78);border-radius:10px;padding:8px;border:1px solid var(--line)}
.log div{padding:4px 6px;border-bottom:1px solid rgba(255,255,255,.05);display:flex;gap:8px}
.log b{color:var(--cyan);min-width:58px}
.log .sev2{color:var(--coral)}.log .sev1{color:var(--amber)}.log .sev0{color:#d5e4ff}

.toast{
  position:fixed;bottom:16px;left:50%;transform:translateX(-50%) translateY(90px);
  background:rgba(15,24,44,.95);border:1px solid var(--cyan);color:var(--txt);
  padding:10px 18px;border-radius:999px;font-size:13px;font-weight:700;
  box-shadow:0 10px 30px rgba(0,0,0,.5);transition:.25s;z-index:50;pointer-events:none;
}
.toast.show{transform:translateX(-50%) translateY(0)}
.sec{margin-top:12px}
.axisrow{display:grid;grid-template-columns:28px 1fr 56px;gap:8px;align-items:center;font-size:12px;margin-top:7px}
.abar{height:10px;background:rgba(255,255,255,.07);border-radius:99px;position:relative;overflow:hidden}
.abar>i{position:absolute;top:0;bottom:0;border-radius:99px;background:var(--cyan)}
</style>
</head>
<body>
<header class="top">
  <div class="brand">
    <div class="logo">♥</div>
    <div>
      <h1 id="hdrName">HealthVest OS</h1>
      <small><span class="dot" id="liveDot"></span><span id="hdrSub">Connecting...</span></small>
    </div>
  </div>
  <div class="pills">
    <span class="pill" id="pSim">SIM</span>
    <span class="pill" id="pData">DATA</span>
    <span class="pill" id="pGps">GPS</span>
    <span class="pill" id="pFall">FALL ARM</span>
    <span class="pill" id="pUp">0s</span>
  </div>
</header>

<div class="topWarn" id="fallTopBar">
  <div class="in">
    <div style="display:flex;align-items:center;gap:12px">
      <div class="wcnt" id="fwCnt">3</div>
      <div>
        <h2 id="fwTitle">⚠ FALL WARNING DETECTED!</h2>
        <p id="fwDesc">Alarm active — tap Cancel or press device button before calling starts.</p>
      </div>
    </div>
    <button class="tapCancel" onclick="act('cancel_fall')">🛑 TAP TO CANCEL</button>
  </div>
  <div class="wbar"><i id="fwBar"></i></div>
</div>

<div class="botCall" id="callBottomBar">
  <div class="cbar"><i id="bcBar"></i></div>
  <div class="in">
    <div style="display:flex;align-items:center;gap:12px">
      <div class="cico" id="bcIco">📞</div>
      <div>
        <h2 id="bcTitle">CALLING...</h2>
        <p id="bcDesc">--</p>
      </div>
    </div>
    <div class="btns" style="margin:0" id="bcBtns"></div>
  </div>
</div>

<div class="wrap">
  <div class="alert" id="alertBox">
    <div style="display:flex;align-items:center;gap:12px">
      <div class="count" id="alertCnt">!</div>
      <div>
        <h2 id="alertTitle">ALERT</h2>
        <p id="alertDesc">--</p>
      </div>
    </div>
    <div class="btns" style="margin:0" id="alertBtns"></div>
  </div>

  <nav class="tabs">
    <button class="tab active" data-t="dash">Live Monitor</button>
    <button class="tab" data-t="fall">Fall &amp; Vest</button>
    <button class="tab" data-t="call">Calls &amp; Alerts</button>
    <button class="tab" data-t="sys">Network &amp; System</button>
    <button class="tab" data-t="logs">Events &amp; Pinout</button>
  </nav>

  <!-- TAB 1: LIVE MONITOR -->
  <section class="pane active" id="t-dash">
    <div class="grid g4">
      <div class="card" style="--ac:var(--cyan)">
        <div class="clbl">SpO2 Oxygen <span class="pill" id="bSpo2">--</span></div>
        <div class="kval" id="vSpo2" style="color:var(--cyan)">--%</div>
        <div class="ksub" id="sMax">Pulse sensor</div>
        <div class="meter"><i id="mSpo2" style="width:0%"></i></div>
      </div>
      <div class="card" style="--ac:var(--coral)">
        <div class="clbl">Heart Rate <span class="pill" id="bHr">--</span></div>
        <div class="kval" id="vHr" style="color:var(--coral)">-- <small style="font-size:14px">BPM</small></div>
        <div class="ksub" id="sFinger">No finger</div>
        <div class="meter"><i id="mHr" style="width:0%;background:var(--coral)"></i></div>
      </div>
      <div class="card" style="--ac:var(--amber)">
        <div class="clbl">Body Temp <span class="pill" id="bTemp">--</span></div>
        <div class="kval" id="vTemp" style="color:var(--amber)">--°C</div>
        <div class="ksub" id="sTempF">--°F</div>
        <div class="meter"><i id="mTemp" style="width:0%;background:var(--amber)"></i></div>
      </div>
      <div class="card" style="--ac:var(--sky)">
        <div class="clbl">Chest Posture <span class="pill" id="bPost">--</span></div>
        <div class="kval" id="vTilt" style="color:var(--sky)">--°</div>
        <div class="ksub" id="sAmag">|A| = -- g</div>
        <div class="meter"><i id="mTilt" style="width:0%;background:var(--sky)"></i></div>
      </div>
      <div class="card" style="--ac:var(--mint)">
        <div class="clbl">GPS Location <span class="pill" id="bGps">WAIT</span></div>
        <div class="kval" id="vSats" style="color:var(--mint)">0 <small style="font-size:14px">sats</small></div>
        <div class="ksub" id="sCoord">No fix yet</div>
        <div class="meter"><i id="mGps" style="width:0%;background:var(--mint)"></i></div>
      </div>
      <div class="card" style="--ac:var(--violet)">
        <div class="clbl">Cell &amp; Data <span class="pill" id="bGsm">--</span></div>
        <div class="kval" id="vCsq" style="color:var(--violet)">-- <small style="font-size:14px">csq</small></div>
        <div class="ksub" id="sNet">No IP</div>
        <div class="meter"><i id="mCsq" style="width:0%;background:var(--violet)"></i></div>
      </div>
    </div>

    <div class="card sec" style="--ac:var(--rose)">
      <div class="clbl" style="margin-bottom:8px">
        <span>Live Cardiac Monitor <small style="color:var(--mut);font-weight:500">Real-time MAX30102 · Low-latency</small></span>
        <span style="display:flex;gap:6px;align-items:center">
          <button class="pill" id="bWaveMode" style="cursor:pointer;border:1px solid rgba(255,60,80,.45);background:rgba(255,31,45,.16);color:#ff6b7a" onclick="toggleWaveMode()">ECG STYLE</button>
          <span class="pill" id="bRhythm">WAITING</span>
        </span>
      </div>
      <div style="display:flex;align-items:center;gap:12px;flex-wrap:wrap">
        <div id="hrBadge" style="min-width:86px;height:86px;border-radius:50%;background:linear-gradient(145deg,#ff1f2d,#b80d22);display:flex;flex-direction:column;align-items:center;justify-content:center;box-shadow:0 0 26px rgba(255,31,45,.38);flex-shrink:0;position:relative;transition:transform .08s ease">
          <div id="hrBadgeVal" style="font-size:28px;font-weight:800;line-height:1;color:#fff">--</div>
          <div style="font-size:10px;font-weight:700;letter-spacing:.1em;color:rgba(255,255,255,.9)">BPM</div>
          <div id="hrBadgeSub" style="position:absolute;top:-5px;right:-5px;width:24px;height:24px;border-radius:50%;background:#0b0c10;border:2px solid #ff3b4e;color:#ff3b4e;display:flex;align-items:center;justify-content:center;font-size:12px;font-weight:900">♥</div>
        </div>
        <div style="flex:1;min-width:220px;height:160px;position:relative;border-radius:12px;overflow:hidden;border:1px solid rgba(255,40,60,.25);background:#0c0d10">
          <canvas id="cPpg" style="width:100%;height:100%;display:block"></canvas>
        </div>
      </div>
      <div class="ksub" id="ppgMeta" style="margin-top:6px">Place finger firmly on MAX30102 — fast heartbeat lock (&lt;1s), zero-noise ECG-style pulse trace synced to real beats.</div>
    </div>

    <div class="grid g2 sec">
      <div class="card" style="--ac:var(--cyan)">
        <div class="clbl">Vitals Graph (SpO2 Cyan · HR Coral) <span id="gCnt">60s</span></div>
        <div class="chartBox"><canvas id="cVitals"></canvas></div>
      </div>
      <div class="card" style="--ac:var(--sky)">
        <div class="clbl">Fall &amp; Posture Graph (|A| Gold · Tilt Sky) <span>Live</span></div>
        <div class="chartBox"><canvas id="cMotion"></canvas></div>
      </div>
    </div>

    <div class="grid g2 sec">
      <div class="card" style="--ac:var(--violet)">
        <div class="clbl">Gyro Fall Graph (|G| °/s · 125°/s line) <span>Live</span></div>
        <div class="chartBox"><canvas id="cGyro"></canvas></div>
      </div>
      <div class="card" style="--ac:var(--amber)">
        <div class="clbl">Temperature Trend (°C) <span id="vTempRange">Live</span></div>
        <div class="chartBox"><canvas id="cTemp"></canvas></div>
      </div>
    </div>

    <div class="card sec" style="--ac:var(--pink)">
        <div class="clbl">Live 3-Axis Chest Accelerometer <span id="vGyro">Gyro: --</span></div>
        <div class="axisrow"><b style="color:var(--cyan)">AX</b><div class="abar"><i id="barAx"></i></div><span id="txtAx" style="text-align:right">0.00g</span></div>
        <div class="axisrow"><b style="color:var(--mint)">AY</b><div class="abar"><i id="barAy" style="background:var(--mint)"></i></div><span id="txtAy" style="text-align:right">0.00g</span></div>
        <div class="axisrow"><b style="color:var(--org)">AZ</b><div class="abar"><i id="barAz" style="background:var(--org)"></i></div><span id="txtAz" style="text-align:right">0.00g</span></div>
        <div class="ksub" style="margin-top:14px;display:flex;justify-content:space-between;flex-wrap:wrap;gap:6px">
          <span id="sFalls">Falls: 0</span>
          <span id="sPwr">GSM PWR: --</span>
          <span id="sRing">Ring: IDLE</span>
        </div>
        <div class="ksub" style="margin-top:6px" id="sLastFall">Last alert: None</div>
    </div>

    <div class="card sec" style="--ac:var(--mint)">
      <div class="clbl">Quick Controls &amp; Remote Watch Screen</div>
      <div class="btns">
        <button class="btn sos" onclick="act('call')">📞 Call SOS</button>
        <button class="btn ok" onclick="act('answer')">✓ Answer</button>
        <button class="btn warn" onclick="act('hangup')">✕ Hang Up</button>
        <button class="btn vio" onclick="act('test_fall')">⚠ Test Fall (3s)</button>
        <button class="btn pri" onclick="act('cancel_fall')">🛑 Cancel Alert</button>
        <button class="btn" onclick="act('calibrate_upright')">🧍 Calibrate Upright</button>
        <button class="btn" onclick="act('zero_imu')">◎ Zero IMU</button>
        <button class="btn" onclick="act('buzzer')">🔔 Test Buzzer</button>
        <button class="btn" onclick="act('temp_read')">🌡 Read Temp</button>
        <button class="btn" onclick="act('gsm_sync')">📶 Sync GSM/Data</button>
        <button class="btn" onclick="act('gps_probe')">🛰 Probe GPS</button>
        <button class="btn" onclick="act('tft_reset')">🖥 Reset Display</button>
        <button class="btn" onclick="act('rescan')">↻ Rescan All</button>
      </div>
      <div class="clbl" style="margin-top:14px">Jump Watch Screen</div>
      <div class="btns">
        <button class="btn" onclick="setPage(0)">1 Vitals</button>
        <button class="btn" onclick="setPage(1)">2 Motion</button>
        <button class="btn" onclick="setPage(2)">3 GPS</button>
        <button class="btn" onclick="setPage(3)">4 Cell &amp; Data</button>
        <button class="btn" onclick="setPage(4)">5 System</button>
        <button class="btn" onclick="setPage(5)">6 Pinout</button>
      </div>
    </div>
  </section>

  <!-- TAB 2: FALL & VEST -->
  <section class="pane" id="t-fall">
    <div class="grid g2">
      <div class="card" style="--ac:var(--coral)">
        <div class="clbl">Chest-Vest Fall Detection</div>
        <div class="sw"><span>Enable Fall Detection</span><input type="checkbox" id="c_fallEn"></div>
        <div class="sw"><span>Human Slow-Fall Guard (chest slip/slump)</span><input type="checkbox" id="c_slowEn"></div>
        <div class="sw"><span>Require Chest Tilt / Lying Check</span><input type="checkbox" id="c_fallTiltReq"></div>
        <div class="sw"><span>Slow Lie-Down Tilt Only (optional)</span><input type="checkbox" id="c_sustEn"></div>
        <div class="sw"><span>Safe Test Mode (beep only, no call)</span><input type="checkbox" id="c_fallTestNoCall"></div>
        <div class="field" style="margin-top:10px">
          <label>Slow-Fall Gyro Threshold <span id="l_slowG">55°/s</span></label>
          <input type="range" id="c_slowG" min="30" max="120" step="5" oninput="l_slowG.textContent=this.value+'°/s'">
        </div>
        <div class="field">
          <label>Slow Tilt Hold Time <span id="l_sust">2.5s</span></label>
          <input type="range" id="c_sustSec" min="0.8" max="6.0" step="0.1" oninput="l_sust.textContent=(+this.value).toFixed(1)+'s'">
        </div>
        <div class="field">
          <label>Free-Fall Threshold <span id="l_ff">0.82g</span></label>
          <input type="range" id="c_ff" min="0.25" max="0.92" step="0.02" oninput="l_ff.textContent=(+this.value).toFixed(2)+'g'">
        </div>
        <div class="field">
          <label>Impact Spike Threshold <span id="l_imp">1.38g</span></label>
          <input type="range" id="c_imp" min="1.15" max="4.50" step="0.05" oninput="l_imp.textContent=(+this.value).toFixed(2)+'g'">
        </div>
        <div class="field">
          <label>Post-Fall Tilt Angle (triggers &gt; angle) <span id="l_tilt">40°</span></label>
          <input type="range" id="c_tilt" min="25" max="80" step="1" oninput="l_tilt.textContent=this.value+'°'">
        </div>
        <div class="field">
          <label>Beep Countdown Before Auto-Call <span id="l_cnt">3s</span></label>
          <input type="range" id="c_cnt" min="2" max="15" step="1" oninput="l_cnt.textContent=this.value+'s'">
        </div>
        <div class="field">
          <label>Alert Cooldown <span id="l_cd">15s</span></label>
          <input type="range" id="c_cd" min="5" max="60" step="5" oninput="l_cd.textContent=this.value+'s'">
        </div>
        <div class="btns">
          <button class="btn pri" onclick="saveCfg()">💾 Save Fall Settings</button>
          <button class="btn ok" onclick="act('calibrate_upright')">🧍 Save Upright Ref</button>
          <button class="btn vio" onclick="act('test_fall')">⚠ Test 3s Fall</button>
        </div>
      </div>

      <div class="card" style="--ac:var(--sky)">
        <div class="clbl">How Chest-Vest Detection Works</div>
        <p class="ksub" style="line-height:1.65;margin-top:8px">
          1. Put the vest on while standing or sitting normally.<br>
          2. Tap <b style="color:var(--mint)">Save Upright Ref</b> — records the chest gravity vector.<br>
          3. The ESP32 monitors motion at <b style="color:var(--cyan)">100 Hz</b> on Core 1 (zero drop during WiFi/GSM checks).<br>
          4. A fall requires: <b style="color:var(--amber)">Free-fall dip</b> → <b style="color:var(--coral)">Hard impact</b> (or very hard direct impact) → optional <b style="color:var(--sky)">lying/tilted posture</b>.<br>
          5. Immediately sounds an urgent <b style="color:var(--amber)">3-second alarm beep</b> on the vest. Pressing the button cancels. No press calls your SOS number automatically!
        </p>
        <div class="card sec" style="--ac:var(--mint);background:rgba(6,11,22,.6)">
          <div class="clbl">Live Upright Reference</div>
          <div class="ksub" style="margin-top:6px" id="refInfo">Not calibrated yet</div>
        </div>
      </div>
    </div>
  </section>

  <!-- TAB 3: CALLS & ALERTS -->
  <section class="pane" id="t-call">
    <div class="grid g2">
      <div class="card" style="--ac:var(--pink)">
        <div class="clbl">Emergency Call &amp; Wearer</div>
        <div class="field" style="margin-top:8px">
          <label>Wearer Name</label>
          <input type="text" id="c_name" maxlength="20" placeholder="Grandpa">
        </div>
        <div class="field">
          <label>SOS Phone Number (auto-called on fall or 2s hold)</label>
          <input type="text" id="c_sos" maxlength="20" placeholder="+8801XXXXXXXXX">
        </div>
        <div class="field">
          <label>Button Hold Time for Manual Call <span id="l_ch">2.0s</span></label>
          <input type="range" id="c_callHold" min="1500" max="4000" step="100" oninput="l_ch.textContent=(this.value/1000).toFixed(1)+'s'">
        </div>
        <div class="sw"><span>Auto-SMS with GPS on SOS Fall</span><input type="checkbox" id="c_autoSms"></div>
        <div class="sw"><span>Enable Buzzer Sounds</span><input type="checkbox" id="c_buzEn"></div>
        <div class="sw"><span>Enable Navigation Click Sounds</span><input type="checkbox" id="c_navSnd"></div>
        <div class="btns">
          <button class="btn pri" onclick="saveCfg()">💾 Save Call Settings</button>
          <button class="btn sos" onclick="act('call')">📞 Test Call</button>
        </div>
      </div>

      <div class="card" style="--ac:var(--violet)">
        <div class="clbl">SIM800L Audio Boost &amp; Vitals Alerts</div>
        <div class="field" style="margin-top:8px">
          <label>Speaker Volume (AT+CLVL) <span id="l_spk">100</span></label>
          <input type="range" id="c_spk" min="10" max="100" step="5" oninput="l_spk.textContent=this.value">
        </div>
        <div class="field">
          <label>Mic Gain (AT+CMIC) <span id="l_mic">15</span></label>
          <input type="range" id="c_mic" min="0" max="15" step="1" oninput="l_mic.textContent=this.value">
        </div>
        <div class="field">
          <label>Audio Channel (AT+CHFA)</label>
          <select id="c_chfa">
            <option value="0">0 · Normal Receiver (SPKP/SPKN)</option>
            <option value="2">2 · Handsfree / Loudspeaker</option>
          </select>
        </div>
        <div class="sw"><span>Enable Temp / SpO2 / HR Alerts</span><input type="checkbox" id="c_vitAlert"></div>
        <div class="field" style="margin-top:6px">
          <label>Spike-Filter Alert Delay <b id="l_vd">6s</b></label>
          <input type="range" id="c_vitDelay" min="2" max="30" step="1" oninput="l_vd.textContent=this.value+'s'">
        </div>
        <div class="grid g2" style="gap:8px;margin-top:6px">
          <div class="field"><label>Low SpO2 (%)</label><input type="number" id="c_spLo" min="70" max="98"></div>
          <div class="field"><label>High Temp (°C)</label><input type="number" id="c_tHi" min="35" max="42" step="0.1"></div>
          <div class="field"><label>Low HR (BPM)</label><input type="number" id="c_hrLo" min="30" max="80"></div>
          <div class="field"><label>High HR (BPM)</label><input type="number" id="c_hrHi" min="90" max="200"></div>
        </div>
        <div class="btns">
          <button class="btn pri" onclick="saveCfg()">💾 Save &amp; Apply Audio</button>
          <button class="btn vio" onclick="act('audio')">🔊 Boost Audio Now</button>
        </div>
      </div>

      <div class="card" style="--ac:var(--cyan);grid-column:1 / -1">
        <div class="clbl">Telegram Bot &amp; Alerts Channel <span class="pill" id="bTg">NO TOKEN</span></div>
        <div class="grid g2" style="gap:10px;margin-top:8px">
          <div>
            <div class="sw"><span>Send Fall Alerts &amp; Location to Telegram</span><input type="checkbox" id="c_tgEn"></div>
            <div class="sw"><span>Enable Interactive Bot Commands (/start, buttons)</span><input type="checkbox" id="c_tgPoll"></div>
            <div class="field" style="margin-top:8px">
              <label>Bot Token (from @BotFather) <a href="javascript:void(0)" style="color:var(--cyan)" onclick="c_tgTok.type=c_tgTok.type==='password'?'text':'password'">Show/Hide</a></label>
              <input type="password" id="c_tgTok" maxlength="54" placeholder="123456789:ABCdef...">
            </div>
          </div>
          <div>
            <div class="field">
              <label>Channel / Chat ID (e.g. -1001234567890)</label>
              <input type="text" id="c_tgChat" maxlength="22" placeholder="-1001234567890">
            </div>
            <div class="field">
              <label>Transport Mode</label>
              <input type="text" id="c_tgRel" maxlength="82" placeholder="Direct SIM800L TLS 1.2 (no relay needed)" readonly>
            </div>
            <div class="ksub" id="tgMeta">Sent: 0 · Failed: 0</div>
          </div>
        </div>
        <div class="btns">
          <button class="btn pri" onclick="saveCfg()">💾 Save Telegram</button>
          <button class="btn ok" onclick="act('tg_test')">📨 Send Test Alert</button>
          <button class="btn vio" onclick="act('tg_stats')">📊 Send Stats Now</button>
        </div>
      </div>
    </div>
  </section>

  <!-- TAB 4: NETWORK & SYSTEM -->
  <section class="pane" id="t-sys">
    <div class="grid g2">
      <div class="card" style="--ac:var(--sky)">
        <div class="clbl">WiFi AP &amp; Mobile Data</div>
        <div class="field" style="margin-top:8px">
          <label>WiFi AP Name (takes effect after reboot)</label>
          <input type="text" id="c_ssid" maxlength="24">
        </div>
        <div class="field">
          <label>WiFi AP Password (min 8 chars)</label>
          <input type="text" id="c_pass" maxlength="24">
        </div>
        <div class="field">
          <label>GPRS APN (auto = detect carrier)</label>
          <input type="text" id="c_apn" maxlength="24" placeholder="auto">
        </div>
        <div class="clbl" style="margin-top:12px">Telegram Transport <span class="pill ok" id="bSta">SIM800L TLS 1.2</span></div>
        <div class="ksub" style="margin:6px 0 8px">Wi-Fi is strictly <b>AP-only</b> for this dashboard setup. Telegram runs 100% over SIM800L 2G GPRS using ESP32 native TLS 1.2 (no Wi-Fi uplink or relay needed).</div>
        <input type="hidden" id="c_staSsid"><input type="hidden" id="c_staPass">
        <div class="btns">
          <button class="btn pri" onclick="saveCfg()">💾 Save Network</button>
          <button class="btn ok" onclick="act('gsm_sync')">📶 Sync Data Now</button>
          <button class="btn warn" onclick="if(confirm('Reboot ESP32?'))act('reboot')">↻ Reboot</button>
          <button class="btn sos" onclick="if(confirm('Reset all settings to defaults?'))act('factory_reset')">⚠ Defaults</button>
        </div>
      </div>

      <div class="card" style="--ac:var(--mint)">
        <div class="clbl">Hardware Diagnostics &amp; Recovery Counters</div>
        <table class="tbl">
          <tbody id="sysTbl"></tbody>
        </table>
        <div class="btns">
          <button class="btn" onclick="exportCsv()">⬇ Export Telemetry CSV</button>
          <button class="btn" onclick="act('tft_reset')">🖥 Recover Display</button>
          <button class="btn" onclick="act('rescan')">↻ Full Sensor Scan</button>
        </div>
      </div>
    </div>
  </section>

  <!-- TAB 5: EVENTS & PINOUT -->
  <section class="pane" id="t-logs">
    <div class="grid g2">
      <div class="card" style="--ac:var(--amber)">
        <div class="clbl">Live Event Log <button class="btn" style="padding:3px 9px;font-size:11px" onclick="act('clear_log')">Clear</button></div>
        <div class="log" id="logBox" style="margin-top:8px"></div>
      </div>
      <div class="card" style="--ac:var(--pink)">
        <div class="clbl">Complete ESP32 Wiring / Pinout</div>
        <table class="tbl">
          <thead><tr><th>Component</th><th>ESP32 Pin(s)</th><th>Bus / Note</th></tr></thead>
          <tbody>
            <tr><td>1.8" ST7735 TFT</td><td>CS 32 · RST 33 · DC 25</td><td>HSPI ctrl</td></tr>
            <tr><td>1.8" ST7735 TFT</td><td>MOSI 26 · SCK 27 · BL 14</td><td>10 MHz SPI</td></tr>
            <tr><td>MAX30102 SpO2/HR</td><td>SDA 23 · SCL 22</td><td>I2C 0x57</td></tr>
            <tr><td>MPU-6050 IMU</td><td>SDA 23 · SCL 22</td><td>I2C 0x68/69 (±8g)</td></tr>
            <tr><td>DS18B20 Temp</td><td>D21</td><td>1-Wire (3.3V)</td></tr>
            <tr><td>NEO-6M GPS</td><td>RX 19 · TX 18</td><td>UART1 9600</td></tr>
            <tr><td>SIM800L GSM</td><td>RX 16 · TX 17</td><td>UART2 9600</td></tr>
            <tr><td>SIM800L RING</td><td>D5</td><td>Active LOW</td></tr>
            <tr><td>Button</td><td>D13 → GND</td><td>INPUT_PULLUP</td></tr>
            <tr><td>Buzzer</td><td>D4</td><td>Piezo / PWM</td></tr>
          </tbody>
        </table>
      </div>
    </div>
  </section>
</div>

<div class="toast" id="toast"></div>

<script>
const $=id=>document.getElementById(id);
let cfgLoaded=false, lastHist={hr:[],spo2:[],temp:[],amag:[],tilt:[],gyro:[]};

document.querySelectorAll('.tab').forEach(b=>b.onclick=()=>{
  document.querySelectorAll('.tab').forEach(x=>x.classList.remove('active'));
  document.querySelectorAll('.pane').forEach(x=>x.classList.remove('active'));
  b.classList.add('active');
  $('t-'+b.dataset.t).classList.add('active');
  drawCharts();
});

function toast(m){const t=$('toast');t.textContent=m;t.classList.add('show');clearTimeout(t._tm);t._tm=setTimeout(()=>t.classList.remove('show'),2100);}
function setPill(el,txt,cls){el.textContent=txt;el.className='pill'+(cls?' '+cls:'');}
function fmtUp(s){const h=Math.floor(s/3600),m=Math.floor((s%3600)/60),r=s%60;return (h?h+'h ':'')+(m?m+'m ':'')+r+'s';}

async function act(name,extra={}){
  try{
    const r=await fetch('/api/action',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:name,...extra})});
    const j=await r.json();
    toast(j.msg||('Done: '+name));
    poll();
  }catch(e){toast('Request failed');}
}
function setPage(p){act('page',{page:p});}

async function saveCfg(){
  const body={
    wearer:$('c_name').value,sos:$('c_sos').value,
    fallEn:$('c_fallEn').checked,slowEn:$('c_slowEn').checked,slowG:+($('c_slowG').value),fallTiltReq:$('c_fallTiltReq').checked,fallTestNoCall:$('c_fallTestNoCall').checked,
    sustEn:$('c_sustEn').checked,sustSec:+($('c_sustSec').value),
    ff:+($('c_ff').value),imp:+($('c_imp').value),tilt:+($('c_tilt').value),
    fallSec:+($('c_cnt').value),fallCd:+($('c_cd').value),
    callHold:+($('c_callHold').value),autoSms:$('c_autoSms').checked,
    buzEn:$('c_buzEn').checked,navSnd:$('c_navSnd').checked,
    spk:+($('c_spk').value),mic:+($('c_mic').value),chfa:+($('c_chfa').value),
    vitAlert:$('c_vitAlert').checked,vitDelay:+($('c_vitDelay').value),spLo:+($('c_spLo').value),tHi:+($('c_tHi').value),
    hrLo:+($('c_hrLo').value),hrHi:+($('c_hrHi').value),
    ssid:$('c_ssid').value,pass:$('c_pass').value,apn:$('c_apn').value,
    tgEn:$('c_tgEn').checked,tgPoll:$('c_tgPoll').checked,
    tgToken:$('c_tgTok').value,tgChatId:$('c_tgChat').value,tgRelay:$('c_tgRel').value,
    staSsid:$('c_staSsid').value,staPass:$('c_staPass').value
  };
  try{
    const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
    const j=await r.json();
    toast(j.msg||'Settings saved!');
  }catch(e){toast('Save failed');}
}

function loadCfgForm(c){
  $('c_name').value=c.wearer||'';$('c_sos').value=c.sos||'';
  $('c_fallEn').checked=!!c.fallEn;$('c_slowEn').checked=c.slowEn!==false;$('c_slowG').value=c.slowG||55;$('l_slowG').textContent=(c.slowG||55)+'°/s';$('c_fallTiltReq').checked=!!c.fallTiltReq;$('c_fallTestNoCall').checked=!!c.fallTestNoCall;
  $('c_sustEn').checked=!!c.sustEn;$('c_sustSec').value=c.sustSec||1.5;$('l_sust').textContent=(+(c.sustSec||1.5)).toFixed(1)+'s';
  $('c_ff').value=c.ff;$('l_ff').textContent=(+c.ff).toFixed(2)+'g';
  $('c_imp').value=c.imp;$('l_imp').textContent=(+c.imp).toFixed(2)+'g';
  $('c_tilt').value=c.tilt;$('l_tilt').textContent=c.tilt+'°';
  $('c_cnt').value=c.fallSec;$('l_cnt').textContent=c.fallSec+'s';
  $('c_cd').value=c.fallCd;$('l_cd').textContent=c.fallCd+'s';
  $('c_callHold').value=c.callHold;$('l_ch').textContent=(c.callHold/1000).toFixed(1)+'s';
  $('c_autoSms').checked=!!c.autoSms;$('c_buzEn').checked=!!c.buzEn;$('c_navSnd').checked=!!c.navSnd;
  $('c_spk').value=c.spk;$('l_spk').textContent=c.spk;
  $('c_mic').value=c.mic;$('l_mic').textContent=c.mic;
  $('c_chfa').value=String(c.chfa||0);
  $('c_vitAlert').checked=!!c.vitAlert;$('c_vitDelay').value=c.vitDelay||6;$('l_vd').textContent=(c.vitDelay||6)+'s';$('c_spLo').value=c.spLo;$('c_tHi').value=c.tHi;
  $('c_hrLo').value=c.hrLo;$('c_hrHi').value=c.hrHi;
  $('c_ssid').value=c.ssid||'';$('c_pass').value=c.pass||'';$('c_apn').value=c.apn||'auto';
  $('c_tgEn').checked=!!c.tgEn;$('c_tgPoll').checked=c.tgPoll!==false;
  $('c_tgTok').value=c.tgToken||'';$('c_tgChat').value=c.tgChatId||'';$('c_tgRel').value=c.tgRelay||'';
  $('c_staSsid').value=c.staSsid||'';$('c_staPass').value=c.staPass||'';
  cfgLoaded=true;
}

function setAxis(idBar,idTxt,val){
  const clamped=Math.max(-2,Math.min(2,val));
  const pct=Math.abs(clamped)/2*50;
  const el=$(idBar);
  if(clamped>=0){el.style.left='50%';el.style.width=pct+'%';}
  else{el.style.left=(50-pct)+'%';el.style.width=pct+'%';}
  $(idTxt).textContent=(val>=0?'+':'')+val.toFixed(2)+'g';
}

function drawSeries(cid,seriesList,yMin,yMax,thresh){
  const cv=$(cid);if(!cv||!cv.clientWidth)return;
  const dpr=window.devicePixelRatio||1;
  const w=cv.clientWidth,h=cv.clientHeight;
  if(cv.width!==Math.floor(w*dpr)||cv.height!==Math.floor(h*dpr)){cv.width=w*dpr;cv.height=h*dpr;}
  const ctx=cv.getContext('2d');ctx.setTransform(dpr,0,0,dpr,0,0);
  ctx.clearRect(0,0,w,h);
  // Subtle grid
  ctx.strokeStyle='rgba(140,162,200,.12)';ctx.lineWidth=1;
  for(let i=0;i<=4;i++){const y=10+(h-20)*i/4;ctx.beginPath();ctx.moveTo(0,y);ctx.lineTo(w,y);ctx.stroke();}
  if(thresh!==undefined){
    const ty=10+(h-20)*(1-(thresh-yMin)/(yMax-yMin));
    if(ty>=0&&ty<=h){ctx.strokeStyle='rgba(255,92,124,.55)';ctx.setLineDash([4,4]);ctx.beginPath();ctx.moveTo(0,ty);ctx.lineTo(w,ty);ctx.stroke();ctx.setLineDash([]);}
  }
  seriesList.forEach(s=>{
    const arr=s.data||[];if(arr.length<2)return;
    ctx.strokeStyle=s.col;ctx.lineWidth=2.1;ctx.beginPath();
    let started=false;
    for(let i=0;i<arr.length;i++){
      const v=arr[i];if(v===null||isNaN(v))continue;
      const x=(i/(arr.length-1))*w;
      const y=10+(h-20)*(1-Math.max(0,Math.min(1,(v-s.min)/(s.max-s.min))));
      if(!started){ctx.moveTo(x,y);started=true;}else ctx.lineTo(x,y);
    }
    ctx.stroke();
  });
}

function drawCharts(){
  const imp=+$('c_imp').value||2.4;
  drawSeries('cVitals',[
    {data:lastHist.spo2,min:70,max:100,col:'#22e4ff'},
    {data:lastHist.hr,min:40,max:160,col:'#ff5c7c'}
  ],40,160);
  drawSeries('cMotion',[
    {data:lastHist.amag,min:0,max:5,col:'#ffc845'},
    {data:lastHist.tilt,min:0,max:120,col:'#4da3ff'}
  ],0,5,imp);
  drawSeries('cGyro',[
    {data:lastHist.gyro,min:0,max:360,col:'#b77dff'}
  ],0,360,125);
  drawSeries('cTemp',[
    {data:lastHist.temp,min:18,max:42,col:'#ff9248'}
  ],18,42);
}

function exportCsv(){
  let csv='idx,spo2,hr_bpm,temp_c,amag_g,tilt_deg,gyro_dps\n';
  const n=lastHist.amag.length;
  for(let i=0;i<n;i++){
    csv+=`${i},${lastHist.spo2[i]??''},${lastHist.hr[i]??''},${lastHist.temp[i]??''},${lastHist.amag[i]??''},${lastHist.tilt[i]??''},${lastHist.gyro[i]??''}\n`;
  }
  const a=document.createElement('a');a.href='data:text/csv;charset=utf-8,'+encodeURIComponent(csv);
  a.download='healthvest_telemetry.csv';a.click();
}

let fallAnim={active:false,startMs:0,durMs:3000,left:0,test:false};
function tickFallBars(){
  if(!fallAnim.active)return;
  const el=Math.max(0,performance.now()-fallAnim.startMs);
  const pct=Math.min(100,(el/fallAnim.durMs)*100);
  $('fwBar').style.width=Math.max(0,100-pct).toFixed(1)+'%';
  $('bcBar').style.width=pct.toFixed(1)+'%';
  requestAnimationFrame(tickFallBars);
}
function renderAlert(s){
  const top=$('fallTopBar'),bot=$('callBottomBar'),btns=$('bcBtns'),box=$('alertBox');
  box.className='alert';
  btns.innerHTML='';
  const dur=Math.max(1,(s.cfg&&s.cfg.fallSec)?s.cfg.fallSec:3)*1000;
  if(s.call===4){
    const rsn=(s.lastFall||'').split(' @')[0]||'Fall trigger';
    top.className='topWarn show';
    $('fwCnt').textContent=s.fallLeft;
    $('fwTitle').textContent='⚠ FALL WARNING — '+rsn;
    $('fwDesc').textContent='Beeping alarm active · Tap to cancel within '+s.fallLeft+'s to stop auto-call.';
    bot.className='botCall show pre';
    $('bcIco').textContent='📞';
    $('bcTitle').textContent=(s.cfg.fallTestNoCall?'TEST MODE (NO CALL) — ':'CALLING IN '+s.fallLeft+'s · ')+(s.cfg.sos||'SOS');
    $('bcDesc').textContent=s.cfg.fallTestNoCall?'Countdown running — safe test mode will not dial.':('Auto-calling '+(s.cfg.sos||'SOS')+' after '+((s.cfg&&s.cfg.fallSec)||3)+'s countdown...');
    btns.innerHTML='<button class="btn sos" onclick="act(\'call\')">Call Now</button>';
    document.body.classList.add('has-top-warn','has-bot-call');
    if(!fallAnim.active||s.fallLeft>fallAnim.left){
      fallAnim={active:true,startMs:performance.now()-(dur-s.fallLeft*1000),durMs:dur,left:s.fallLeft,test:!!s.cfg.fallTestNoCall};
      if(s.fallLeft===Math.round(dur/1000))fallAnim.startMs=performance.now();
      requestAnimationFrame(tickFallBars);
    }else{
      fallAnim.left=s.fallLeft;fallAnim.durMs=dur;
    }
  }else{
    fallAnim.active=false;
    top.className='topWarn';
    document.body.classList.remove('has-top-warn');
    if(s.call===1){
      bot.className='botCall show ring';
      $('bcIco').textContent='📲';
      $('bcTitle').textContent='INCOMING CALL';
      $('bcDesc').textContent=s.caller||'Unknown Caller';
      $('bcBar').style.width='100%';
      btns.innerHTML='<button class="btn ok" onclick="act(\'answer\')">Answer</button><button class="btn sos" onclick="act(\'hangup\')">Reject</button>';
      document.body.classList.add('has-bot-call');
    }else if(s.call===2){
      bot.className='botCall show out';
      $('bcIco').textContent='↗';
      $('bcTitle').textContent='CALLING '+(s.caller||s.cfg.sos);
      $('bcDesc').textContent=(s.callStat||'Dialing...')+' · '+s.callSec+'s';
      $('bcBar').style.width='100%';
      btns.innerHTML='<button class="btn sos" onclick="act(\'hangup\')">End Call</button>';
      document.body.classList.add('has-bot-call');
    }else if(s.call===3){
      bot.className='botCall show act';
      $('bcIco').textContent='●';
      $('bcTitle').textContent='CALL CONNECTED';
      $('bcDesc').textContent=(s.caller||'Voice active')+' · '+s.callSec+'s';
      $('bcBar').style.width='100%';
      btns.innerHTML='<button class="btn sos" onclick="act(\'hangup\')">End Call</button>';
      document.body.classList.add('has-bot-call');
    }else{
      bot.className='botCall';
      $('bcBar').style.width='0%';
      document.body.classList.remove('has-bot-call');
      // Show spike-filtered Temp / SpO2 / HR alert banner when idle!
      const ab=$('alertBtns');
      if(s.vitMask>0){
        box.className='alert show';
        $('alertCnt').textContent='!';
        $('alertTitle').textContent='⚠ VITALS ALERT — '+s.vitMsg;
        $('alertDesc').textContent='Sustained >= '+((s.cfg&&s.cfg.vitDelay)||6)+'s (spike-filtered) · Buzzer & Telegram notified.';
        ab.innerHTML='<button class="btn warn" onclick="act(\'vit_mute\')">Silence 60s</button>';
      }else if(s.vitPend>0){
        box.className='alert show act';
        $('alertCnt').textContent=s.vitPendSec||0;
        $('alertTitle').textContent='Filtering possible vital spike...';
        const nm=[];if(s.vitPend&1)nm.push('SpO2');if(s.vitPend&2)nm.push('HR');if(s.vitPend&4)nm.push('Temp');
        $('alertDesc').textContent='Checking '+nm.join(' + ')+' ('+(s.vitPendSec||0)+'/'+((s.cfg&&s.cfg.vitDelay)||6)+'s) — ignoring sudden short glitches.';
        ab.innerHTML='';
      }else{
        box.className='alert';
        ab.innerHTML='';
      }
    }
  }
}

async function poll(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    const s=await r.json();
    $('liveDot').className='dot';
    $('hdrName').textContent=(s.cfg.wearer?s.cfg.wearer+' · ':'')+'HealthVest OS';
    $('hdrSub').textContent='AP '+s.ipAp+' · '+s.clients+' client'+(s.clients===1?'':'s')+' · Page '+(s.page+1)+'/6';
    setPill($('pSim'),s.sim||'SIM',s.sim==='READY'?'ok':(s.gsm?'warn':'bad'));
    setPill($('pData'),s.dataNote||'OFF',s.dataUp?'ok':'warn');
    setPill($('pGps'),s.gpsFix?'GPS LIVE':(s.gpsLast?'GPS LAST':(s.gps?'GPS UBX':'GPS WAIT')),s.gpsFix?'ok':(s.gpsLast?'warn':(s.gps?'warn':'bad')));
    setPill($('pFall'),s.posture==='FALL'?'FALL DETECT!':(s.posture==='LAYING'?'LAYING BED':(s.cfg.fallEn?(s.fallCount?'FALLS:'+s.fallCount:'FALL ON'):'FALL OFF')),s.posture==='FALL'?'bad':(s.posture==='LAYING'?'vio':(s.cfg.fallEn?'info':'')));
    $('pUp').textContent=fmtUp(s.up);

    if(!cfgLoaded)loadCfgForm(s.cfg);
    renderAlert(s);

    // KPIs
    $('vSpo2').textContent=s.spo2Valid?Math.round(s.spo2)+'%':'--%';
    $('mSpo2').style.width=s.spo2Valid?Math.max(4,Math.min(100,(s.spo2-70)*3.33))+'%':'0%';
    setPill($('bSpo2'),s.max?(s.spo2Valid?'LIVE':'WAIT'):'OFF',s.max?(s.spo2Valid?'ok':'warn'):'bad');

    $('vHr').innerHTML=(s.hrValid?Math.round(s.hr):'--')+' <small style="font-size:14px">BPM</small>';
    $('mHr').style.width=s.hrValid?Math.max(4,Math.min(100,(s.hr-30)*0.75))+'%':'0%';
    $('sFinger').textContent=s.max?(s.finger?'Finger locked':'Place finger'):'Sensor offline';
    setPill($('bHr'),s.hrValid?'LOCKED':(s.finger?'SCAN':'IDLE'),s.hrValid?'ok':(s.finger?'warn':''));

    $('vTemp').textContent=s.ds&&s.temp!==null?s.temp.toFixed(2)+'°C':'--°C';
    $('sTempF').textContent=s.ds&&s.temp!==null?(s.temp*1.8+32).toFixed(1)+'°F':'No reading';
    $('mTemp').style.width=s.ds&&s.temp!==null?Math.max(4,Math.min(100,(s.temp-15)*3.7))+'%':'0%';
    setPill($('bTemp'),s.ds?'OK':'OFF',s.ds?'ok':'bad');

    $('vTilt').textContent=s.mpu?Math.round(s.tilt)+'°':'--°';
    $('sAmag').textContent=!s.mpu?'IMU offline':(s.posture==='FALL'?'⚠ FALL DETECTED!':(s.posture==='LAYING'?'Laying down / Bed (no alarm)':('|A| = '+s.amag.toFixed(2)+'g · Peak '+s.peakG.toFixed(2)+'g')));
    $('mTilt').style.width=s.mpu?Math.min(100,s.tilt/90*100)+'%':'0%';
    setPill($('bPost'),s.posture==='FALL'?'FALL DETECT':(s.posture==='LAYING'?'LAYING BED':(s.posture||'--')),s.posture==='FALL'?'bad':(s.posture==='LAYING'?'vio':(s.posture==='LEAN'?'warn':(s.mpu?'ok':'bad'))));

    const ageTxt=s.lastAgeSec>=0?(s.lastAgeSec<60?(s.lastAgeSec+'s ago'):(s.lastAgeSec<3600?(Math.floor(s.lastAgeSec/60)+'m ago'):(Math.floor(s.lastAgeSec/3600)+'h ago'))):'saved';
    $('vSats').innerHTML=s.sats+' <small style="font-size:14px">sats</small>';
    if(s.gpsFix){
      $('sCoord').innerHTML=`<a href="https://maps.google.com/?q=${s.lat.toFixed(6)},${s.lon.toFixed(6)}" target="_blank" style="color:var(--mint)">${s.lat.toFixed(5)}, ${s.lon.toFixed(5)}</a> · LIVE`;
    } else if(s.gpsLast){
      $('sCoord').innerHTML=`<a href="https://maps.google.com/?q=${s.lastLat.toFixed(6)},${s.lastLon.toFixed(6)}" target="_blank" style="color:var(--amber)">${s.lastLat.toFixed(5)}, ${s.lastLon.toFixed(5)}</a> · LAST (${ageTxt})`;
    } else {
      $('sCoord').textContent='Bytes: '+s.gpsBytes+' · HDOP '+(s.hdop||0).toFixed(1);
    }
    $('mGps').style.width=Math.min(100,s.sats/12*100)+'%';
    setPill($('bGps'),s.gpsFix?'LIVE':(s.gpsLast?'LAST FIX':(s.gps?'UBX':'WAIT')),s.gpsFix?'ok':(s.gpsLast?'warn':(s.gps?'warn':'bad')));

    $('vCsq').innerHTML=(s.csq>=0?s.csq:'--')+' <small style="font-size:14px">/31</small>';
    $('sNet').textContent=(s.op||s.reg||'--')+(s.dataIp?' · '+s.dataIp:'');
    $('mCsq').style.width=s.csq>=0?Math.min(100,s.csq/31*100)+'%':'0%';
    setPill($('bGsm'),s.dataUp?'ONLINE':(s.reg||'OFF'),s.dataUp?'ok':(s.gsm?'warn':'bad'));

    setAxis('barAx','txtAx',s.ax||0);setAxis('barAy','txtAy',s.ay||0);setAxis('barAz','txtAz',s.az||0);
    $('vGyro').textContent=`Gyro: ${(s.gx||0).toFixed(0)}/${(s.gy||0).toFixed(0)}/${(s.gz||0).toFixed(0)}°/s`;
    $('sFalls').textContent='Falls: '+s.fallCount;
    $('sPwr').textContent='GSM PWR: '+(s.battMv?(s.battMv/1000).toFixed(2)+'V':'--');
    $('sRing').textContent='Ring: '+(s.riLow?'LOW!':'IDLE');
    $('sLastFall').textContent='Last alert: '+(s.lastFall||'None');
    const ts=s.tgStat||'OFF';
    setPill($('bTg'),ts,(ts==='WIFI OK'||ts==='GSM OK'||ts==='ONLINE OK')?'ok':(ts.includes('606')||ts.includes('ERR')||ts.includes('FAIL')||ts.includes('TIMEOUT')?'bad':(ts==='NO TOKEN'?'':'warn')));
    $('tgMeta').textContent='Via: '+(s.tgVia||'SIM TLS1.2')+' · Sent: '+(s.tgSent||0)+' · Failed: '+(s.tgFail||0)+' · '+ts;
    setPill($('bSta'),'AP-ONLY · SIM TLS1.2','ok');
    $('refInfo').textContent=s.refCal?`Calibrated vector: (${s.refX.toFixed(2)}, ${s.refY.toFixed(2)}, ${s.refZ.toFixed(2)})`:'Not calibrated yet — stand upright and tap Save Upright Ref.';

    // Diagnostics table
    const rows=[
      ['Wearer / AP', (s.cfg.wearer||'--')+' / '+s.cfg.ssid],
      ['Uptime / Reset', fmtUp(s.up)+' / rst='+s.rst],
      ['Free Heap / CPU', Math.round(s.heap/1024)+' KB / 240 MHz Dual-Core'],
      ['Sensors OK', `MAX:${s.max?1:0} MPU:${s.mpu?1:0} DS:${s.ds?1:0} GPS:${s.gps?1:0} GSM:${s.gsm?1:0}`],
      ['DS18B20 ROM', s.dsRom||'--'],
      ['SIM / Operator / APN', `${s.sim} / ${s.op||'--'} / ${s.apn||'--'}`],
      ['GPRS IP', s.dataIp||'Not assigned'],
      ['Auto-Recoveries', `I2C:${s.i2cRec} TFT:${s.tftRec} GSM:${s.gsmRec}`],
      ['Free-Fall / PeakG', `${s.peakG.toFixed(2)}g max observed`],
      ['Watch Button', `Presses: ${s.btnCnt} · Page ${s.page+1}/6`],
    ];
    $('sysTbl').innerHTML=rows.map(x=>`<tr><td style="color:var(--mut)">${x[0]}</td><td style="font-weight:700">${x[1]}</td></tr>`).join('');

    // Log
    $('logBox').innerHTML=(s.logs||[]).slice().reverse().map(l=>`<div><b>${fmtUp(l.t)}</b><span class="sev${l.s}">${l.m}</span></div>`).join('')||'<div><span style="color:var(--mut)">No events yet</span></div>';
  }catch(e){
    $('liveDot').className='dot off';
    $('hdrSub').textContent='Reconnecting...';
  }
}

async function pollHist(){
  try{
    const r=await fetch('/api/history',{cache:'no-store'});
    lastHist=await r.json();
    drawCharts();
  }catch(e){}
}

// ===== REAL-TIME CRIMSON MEDICAL CARDIAC MONITOR (60 FPS, dotted grid, glowing red lead dot, zero noise) =====
const PPG_BUF_LEN=220; // 4.4 seconds @ 50 Hz
let ppgBuf=new Float32Array(PPG_BUF_LEN).fill(0);
let ppgRawBuf=new Float32Array(PPG_BUF_LEN).fill(200);
let ppgBeats=new Uint8Array(PPG_BUF_LEN);
let ppgQueue=[];
let ppgSeqLast=0,ppgBeatSeqLast=0,ppgCursor=0,ppgReg=true,ppgFinger=false,ppgBpm=0,ppgJit=0,ppgAccMs=0,ppgLastT=performance.now();
let waveMode='ecg'; // 'ecg' = crisp zero-noise P-QRS-T synced to real beats | 'raw' = optical PPG
let qrsPhase=-1,heartScale=1.0,webBeatPending=false,scrollPx=0,lastLiveV=380;

// Realistic Lead-II hospital ECG profile (balanced rounded R peak + organic live baseline micro-ripple!)
const QRS_SHAPE=[
  0.00, 0.03, 0.09, 0.16, 0.21, 0.20, 0.13, 0.05, 0.00, // rounded P wave
  0.00,-0.06,-0.16, 0.18, 0.72, 0.98, 1.00, 0.76, 0.20,-0.40,-0.22, 0.00, // balanced Q-R-S (uniform stroke weight!)
  0.00, 0.02, 0.07, 0.15, 0.24, 0.30, 0.30, 0.24, 0.15, 0.06, 0.01, 0.00  // rounded T wave
];
let beatAmpScale=1.0;

function toggleWaveMode(){
  waveMode=(waveMode==='ecg')?'raw':'ecg';
  const b=$('bWaveMode');
  b.textContent=(waveMode==='ecg')?'ECG STYLE':'RAW PPG';
  b.style.color=(waveMode==='ecg')?'#ff6b7a':'#22e4ff';
}

function drawHeart(ctx,x,y,sz,col){
  ctx.save();ctx.translate(x,y);ctx.fillStyle=col;ctx.beginPath();
  ctx.moveTo(0,sz*0.48);
  ctx.bezierCurveTo(-sz*1.08,-sz*0.18,-sz*0.76,-sz*1.12,0,-sz*0.44);
  ctx.bezierCurveTo(sz*0.76,-sz*1.12,sz*1.08,-sz*0.18,0,sz*0.48);
  ctx.fill();ctx.restore();
}

function renderPpg(now){
  const dt=Math.min(60,now-ppgLastT);ppgLastT=now;ppgAccMs+=dt;
  heartScale=1.0+(heartScale-1.0)*0.86;
  // Continuous RIGHT-TO-LEFT scrolling clock (never pauses or freezes between polls!)
  while(ppgAccMs>=18){
    ppgAccMs-=18;
    let item=null;
    if(ppgQueue.length>0){
      item=ppgQueue.shift();
      lastLiveV=item.v;
    }else if(qrsPhase>=0){
      item={v:lastLiveV,b:false};
    }else{
      break; // wait briefly if truly caught up & idle (or keep scrolling smoothly on baseline)
    }
    if((item.b||webBeatPending)&&ppgFinger){webBeatPending=false;qrsPhase=0;beatAmpScale=0.90+Math.min(0.18,(item.v/1000)*0.18);heartScale=1.30;const bd=$('hrBadge');if(bd)bd.style.transform='scale(1.06)';setTimeout(()=>{if(bd)bd.style.transform='scale(1)';},90);}
    const liveRipple=ppgFinger?(((item.v-380)/600)*0.095):0;
    let ev=liveRipple;
    if(ppgFinger&&qrsPhase>=0){
      ev=QRS_SHAPE[qrsPhase]*beatAmpScale+liveRipple*0.45;
      qrsPhase++;
      if(qrsPhase>=QRS_SHAPE.length)qrsPhase=-1;
    }
    // Shift entire waveform LEFT by 1 sample; push newest live point at RIGHT edge!
    ppgBuf.copyWithin(0,1);
    ppgRawBuf.copyWithin(0,1);
    ppgBeats.copyWithin(0,1);
    ppgBuf[PPG_BUF_LEN-1]=ev;
    ppgRawBuf[PPG_BUF_LEN-1]=item.v;
    ppgBeats[PPG_BUF_LEN-1]=item.b?1:0;
    scrollPx=(scrollPx+1)%25;
  }
  // Keep gentle continuous baseline roll even if poll packet arrives slightly late
  if(ppgQueue.length===0&&ppgAccMs>=36){
    ppgAccMs-=36;
    const drift=ppgFinger?(((lastLiveV-380)/600)*0.095):0;
    ppgBuf.copyWithin(0,1);ppgRawBuf.copyWithin(0,1);ppgBeats.copyWithin(0,1);
    ppgBuf[PPG_BUF_LEN-1]=drift;ppgRawBuf[PPG_BUF_LEN-1]=lastLiveV;ppgBeats[PPG_BUF_LEN-1]=0;
    scrollPx=(scrollPx+1)%25;
  }
  const c=$('cPpg');if(!c){requestAnimationFrame(renderPpg);return;}
  const dpr=window.devicePixelRatio||1,w=c.clientWidth,h=c.clientHeight;
  if(!w||!h){requestAnimationFrame(renderPpg);return;}
  if(c.width!==Math.round(w*dpr)||c.height!==Math.round(h*dpr)){c.width=Math.round(w*dpr);c.height=Math.round(h*dpr);}
  const ctx=c.getContext('2d');
  ctx.setTransform(dpr,0,0,dpr,0,0);

  // Deep dark charcoal hospital monitor background
  ctx.fillStyle='#0c0d10';ctx.fillRect(0,0,w,h);

  // Scrolling dotted medical graph paper (moves right-to-left seamlessly with the pulse!)
  const gxOff=scrollPx*(w/PPG_BUF_LEN);
  ctx.fillStyle='rgba(255,255,255,0.16)';
  for(let x=-gxOff;x<w;x+=5){
    if(x<0)continue;
    for(let y=0;y<h;y+=25)ctx.fillRect(x,y,1,1);
  }
  for(let y=0;y<h;y+=5){
    for(let x=-gxOff;x<w;x+=25)if(x>=0)ctx.fillRect(x,y,1,1);
  }
  ctx.fillStyle='rgba(255,255,255,0.06)';
  for(let x=-gxOff;x<w;x+=5){
    if(x<0)continue;
    for(let y=0;y<h;y+=5)if(y%25!==0)ctx.fillRect(x,y,1,1);
  }

  const isEcg=(waveMode==='ecg');
  const strokeCol=ppgFinger?(isEcg?'#ff1e2e':'#1dd3b0'):'#4b5563';
  const baseY=isEcg?(h*0.64):(h*0.84);
  const ampY=isEcg?(h*0.50):(h*0.68);
  const rightPad=14; // keep glowing live head dot slightly inside right edge
  const toX=i=>(i/(PPG_BUF_LEN-1))*(w-rightPad);
  const toY=i=>isEcg?(baseY-ppgBuf[i]*ampY):(baseY-(ppgRawBuf[i]/1000)*ampY);

  // Single seamless continuous trace scrolling RIGHT -> LEFT (zero erase gap, zero wraparound!)
  ctx.beginPath();
  ctx.moveTo(toX(0),toY(0));
  for(let i=1;i<PPG_BUF_LEN;i++){
    const px=toX(i-1),py=toY(i-1),cx=toX(i),cy=toY(i);
    ctx.quadraticCurveTo(px,py,(px+cx)*0.5,(py+cy)*0.5);
  }
  ctx.lineTo(toX(PPG_BUF_LEN-1),toY(PPG_BUF_LEN-1));
  ctx.strokeStyle=strokeCol;
  ctx.lineWidth=2.2;ctx.lineJoin='round';ctx.lineCap='round';
  ctx.shadowColor=strokeCol;ctx.shadowBlur=ppgFinger?8:0;
  ctx.stroke();
  ctx.shadowBlur=0;

  // Radiant glowing crimson halo + bright dot pinned to the LIVE RIGHT edge!
  const hx=toX(PPG_BUF_LEN-1),hy=toY(PPG_BUF_LEN-1);
  if(ppgFinger){
    const bloom=ctx.createRadialGradient(hx,hy,2,hx,hy,38);
    bloom.addColorStop(0,isEcg?'rgba(255,30,46,0.55)':'rgba(29,211,176,0.45)');
    bloom.addColorStop(0.35,isEcg?'rgba(255,20,38,0.18)':'rgba(29,211,176,0.14)');
    bloom.addColorStop(1,'rgba(12,13,16,0)');
    ctx.fillStyle=bloom;ctx.beginPath();ctx.arc(hx,hy,38,0,Math.PI*2);ctx.fill();
  }
  ctx.beginPath();ctx.arc(hx,hy,4.5,0,Math.PI*2);
  ctx.fillStyle=ppgFinger?strokeCol:'#64748b';ctx.shadowColor=strokeCol;ctx.shadowBlur=ppgFinger?14:0;ctx.fill();
  ctx.shadowBlur=0;

  // Big pulsing crimson heart in top-right corner (beats in exact sync with real MAX30102 pulse!)
  drawHeart(ctx,w-24,22,12*heartScale,ppgFinger?'#e6222e':'#374151');

  requestAnimationFrame(renderPpg);
}

async function pollPpg(){
  try{
    const r=await fetch('/api/ppg?since='+ppgSeqLast,{cache:'no-store'});
    const d=await r.json();
    ppgFinger=!!d.finger;ppgReg=!!d.reg;ppgBpm=d.bpm||0;ppgJit=d.jit||0;
    if(d.seq<ppgSeqLast)ppgSeqLast=0;
    if(typeof d.bs==='number'){
      if(ppgBeatSeqLast>0&&d.bs>ppgBeatSeqLast&&ppgFinger)webBeatPending=true;
      ppgBeatSeqLast=d.bs;
    }
    const bset=new Set(d.b||[]);
    const arr=d.s||[];
    for(let i=0;i<arr.length;i++)ppgQueue.push({v:arr[i],b:bset.has(i)});
    if(ppgQueue.length>80)ppgQueue.splice(0,ppgQueue.length-45);
    ppgSeqLast=d.seq||ppgSeqLast;

    // Fast-update main KPI cards immediately (don't wait for 1000ms /api/status!)
    if(ppgFinger&&d.bpm>0){$('vHr').innerHTML=d.bpm+' <small style="font-size:14px">BPM</small>';}
    if(ppgFinger&&d.spo2>0){$('vSpo2').innerHTML=d.spo2+'<small style="font-size:18px">%</small>';}

    const badge=$('hrBadge'),ico=$('hrBadgeSub'),val=$('hrBadgeVal'),pill=$('bRhythm'),meta=$('ppgMeta');
    if(!d.ok){
      val.textContent='--';setPill(pill,'SENSOR OFF','bad');
      badge.style.background='linear-gradient(145deg,#334155,#1e293b)';badge.style.boxShadow='none';
    }else if(!ppgFinger){
      val.textContent='--';setPill(pill,'NO FINGER','');
      badge.style.background='linear-gradient(145deg,#334155,#1e293b)';badge.style.boxShadow='none';
      ico.textContent='♥';ico.style.color='#64748b';ico.style.borderColor='#475569';
      meta.textContent='Place finger firmly on MAX30102 — fast heartbeat lock (<1s), zero-noise ECG-style pulse trace synced to real beats.';
    }else{
      val.textContent=ppgBpm>0?ppgBpm:'..';
      if(ppgReg){
        badge.style.background='linear-gradient(145deg,#ff1f2d,#b80d22)';badge.style.boxShadow='0 0 26px rgba(255,31,45,.42)';
        ico.textContent='✓';ico.style.color='#2ee59d';ico.style.borderColor='#2ee59d';
        setPill(pill,'REGULAR','ok');
      }else{
        badge.style.background='linear-gradient(145deg,#ff3b5c,#be123c)';badge.style.boxShadow='0 0 28px rgba(255,59,92,.48)';
        ico.textContent='×';ico.style.color='#ff5c7c';ico.style.borderColor='#ff5c7c';
        setPill(pill,'IRREGULAR','bad');
      }
      meta.textContent=`${waveMode==='ecg'?'ECG-style (real-beat synced)':'Raw 50 Hz Optical PPG'} · Jitter: ${ppgJit} ms · SpO2: ${d.spo2>0?d.spo2+'%':'locking...'} · 90ms live feed`;
    }
  }catch(e){}
}

poll();pollHist();pollPpg();
setInterval(poll,1000);
setInterval(pollHist,2000);
setInterval(pollPpg,95);
requestAnimationFrame(renderPpg);
window.addEventListener('resize',drawCharts);
</script>
</body>
</html>)rawliteral";
