
let TS_KEY     = '';   // Read API Key from ThingSpeak
let TS_CHANNEL = '';   // Channel ID number
let tsConnected = false;
let tsTimer    = null;

let wData  = [];  // Water level history
let fData  = [];  // Flow rate history
let labels = [];  // Time labels for X axis
const MAX  = 20;  // Keep last 20 readings

function connectTS() {
  TS_KEY     = document.getElementById('tsKey').value.trim();
  TS_CHANNEL = document.getElementById('tsCh').value.trim();

  if (!TS_KEY || !TS_CHANNEL) {
    addLog('warn', 'Please enter both API Key and Channel ID!');
    return;
  }

  addLog('info', 'Connecting to ThingSpeak channel ' + TS_CHANNEL);
  fetchTS();  // Fetch immediately

  // Then fetch every 15 seconds (ThingSpeak limit)
  if (tsTimer) clearInterval(tsTimer);
  tsTimer = setInterval(fetchTS, 15000);
}

function fetchTS() {
  // This URL gets the LAST entry from your channel
  const url = `https://api.thingspeak.com/channels/${TS_CHANNEL}/feeds/last.json?api_key=${TS_KEY}`;

  fetch(url)
    .then(r => {
      if (!r.ok) throw new Error('HTTP ' + r.status);
      return r.json();  // Parse as JSON
    })
    .then(data => {
      tsConnected = true;
      document.getElementById('tsStatus').textContent = 'Connected';
      document.getElementById('tsStatus').style.color = '#00ff88';

      // ── Read ThingSpeak fields ──
      // These match what your Arduino/ESP sends
      const depth   = parseFloat(data.field1) || 0; // Water depth cm
      const pct     = parseFloat(data.field2) || 0; // Fill percent
      const flow    = parseFloat(data.field3) || 0; // Flow rate L/min
      const rain    = parseInt(data.field4)   || 0; // Rain: 0 or 1
      const alert   = parseInt(data.field5)   || 0; // Alert: 0,1,2,3
      const block   = parseInt(data.field6)   || 0; // Blockage: 0 or 1

      // Send to dashboard update function
      updateDash({ depth, pct, flow, rain: rain===1, alert, block: block===1 });
    })
    .catch(err => {
      addLog('crit', 'ThingSpeak error: ' + err.message);
      document.getElementById('tsStatus').textContent = 'Error!';
      document.getElementById('tsStatus').style.color = '#ff3333';
    });
}


let prevAlert = -1;

function updateDash({ depth, pct, flow, rain, alert, block }) {

  // Update Water card
  document.getElementById('cWater').textContent = depth.toFixed(1);
  document.getElementById('cPct').textContent   = pct.toFixed(0) + '% full';
  document.getElementById('fillBar').style.width = Math.min(pct, 100) + '%';

  // Update Flow card
  document.getElementById('cFlow').textContent      = flow.toFixed(2);
  document.getElementById('cFlowStatus').textContent = getFlowLabel(flow, block);

  // Update Rain card
  document.getElementById('cRainIcon').textContent  = rain ? '🌧️' : '☀️';
  document.getElementById('cRainLabel').textContent = rain ? 'Rain!' : 'No Rain';

  // Update Alert card
  const LABELS   = ['NORMAL', 'WARNING', 'CRITICAL', 'EMERGENCY'];
  const CLASSES  = ['badge-normal', 'badge-warning', 'badge-critical', 'badge-emergency'];
  const DESCS    = ['All clear', 'Monitor closely', 'Action needed!', 'Emergency!'];
  const badge    = document.getElementById('alertBadge');
  badge.textContent = LABELS[alert];
  badge.className   = CLASSES[alert];
  document.getElementById('alertDesc').textContent    = DESCS[alert];
  document.getElementById('blockageTxt').textContent  = block ? '⚠️ Blockage!' : 'No blockage';
  document.getElementById('blockageTxt').style.color  = block ? '#ff3333' : '#00ff88';

  // Glow cards based on alert
  ['cardWater','cardFlow','cardRain','cardAlert'].forEach(id => {
    const el = document.getElementById(id);
    el.className = 'card';
    if (alert === 1) el.classList.add('warn-glow');
    if (alert === 2) el.classList.add('crit-glow');
    if (alert === 3) el.classList.add('emrg-glow');
  });

  // Alert banner at top of page
  const bar = document.getElementById('alertBar');
  if (alert === 1) { bar.textContent = '⚠️ WARNING - Water level rising!'; bar.className = 'alert-bar warning'; }
  else if (alert === 2) { bar.textContent = '🔴 CRITICAL - ' + (block?'Blockage! ':'') + depth.toFixed(1) + 'cm! Take action!'; bar.className = 'alert-bar critical'; }
  else if (alert === 3) { bar.textContent = '🆘 EMERGENCY - OVERFLOW IMMINENT at ' + depth.toFixed(1) + 'cm!'; bar.className = 'alert-bar emergency'; }
  else { bar.className = 'alert-bar'; }  // Hidden when normal

  // Drain pipe visual
  document.getElementById('drainFill').style.height  = Math.min(pct,100) + '%';
  document.getElementById('drainFill').style.background = ['#0088ff','#ffaa00','#ff3300','#ff0044'][alert];
  document.getElementById('drainPct').textContent  = pct.toFixed(0) + '%';
  document.getElementById('dDepth').textContent    = depth.toFixed(1) + ' cm';
  document.getElementById('dFlow').textContent     = flow.toFixed(2) + ' L/m';
  document.getElementById('dRain').textContent     = rain ? 'Yes 🌧️' : 'No';
  document.getElementById('dAlert').textContent    = LABELS[alert];
  document.getElementById('dAlert').style.color    = ['#00ff88','#ffaa00','#ff3333','#ff0044'][alert];
  document.getElementById('blockWarn').style.display = block ? 'block' : 'none';

  // Footer time
  document.getElementById('fTime').textContent = new Date().toLocaleTimeString('en-IN',{hour12:false});

  // Add to charts
  const t = new Date().toLocaleTimeString('en-IN',{hour12:false});
  labels.push(t); wData.push(+depth.toFixed(2)); fData.push(+flow.toFixed(2));
  if (labels.length > MAX) { labels.shift(); wData.shift(); fData.shift(); }
  waterChart.data.labels = [...labels];
  waterChart.data.datasets[0].data = [...wData];
  flowChart.data.labels  = [...labels];
  flowChart.data.datasets[0].data  = [...fData];
  waterChart.update('none');
  flowChart.update('none');

  // Log if alert changed
  if (alert !== prevAlert) {
    const types = ['ok','warn','crit','crit'];
    addLog(types[alert], LABELS[alert] + ': Water=' + depth.toFixed(1) + 'cm' + (block?' | Blockage!':''));
    prevAlert = alert;
  }
}

// ── HELPER: Flow status text ──
function getFlowLabel(flow, block) {
  if (block)       return '⚠️ Blockage!';
  if (flow < 0.5) return 'Very low flow';
  if (flow < 2.0) return 'Low flow';
  return 'Normal ✓';
}

const waterChart = new Chart(
  document.getElementById('waterChart'),
  {
    type: 'line',
    data: { labels: [], datasets: [{ data: [], borderColor: '#00ccff', backgroundColor: 'rgba(0,200,255,0.08)', borderWidth: 2, fill: true, tension: 0.4, pointRadius: 3 }] },
    options: {
      responsive: true, maintainAspectRatio: false, animation: { duration: 500 },
      plugins: { legend: { display: false } },
      scales: {
        x: { ticks: { color: '#5a8aa8', font: { size: 10 }, maxTicksLimit: 7 }, grid: { color: 'rgba(30,58,90,0.5)' } },
        y: { min: 0, max: 100, ticks: { color: '#5a8aa8' }, grid: { color: 'rgba(30,58,90,0.5)' }, title: { display: true, text: 'cm', color: '#5a8aa8' } }
      }
    }
  }
);

const flowChart = new Chart(
  document.getElementById('flowChart'),
  {
    type: 'bar',
    data: { labels: [], datasets: [{ data: [], backgroundColor: (ctx) => ctx.raw < 0.5 ? '#ff3333' : ctx.raw < 2 ? '#ffaa00' : '#00ff88', borderRadius: 4 }] },
    options: {
      responsive: true, maintainAspectRatio: false, animation: { duration: 500 },
      plugins: { legend: { display: false } },
      scales: {
        x: { ticks: { color: '#5a8aa8', font: { size: 10 }, maxTicksLimit: 7 }, grid: { color: 'rgba(30,58,90,0.5)' } },
        y: { min: 0, ticks: { color: '#5a8aa8' }, grid: { color: 'rgba(30,58,90,0.5)' }, title: { display: true, text: 'L/min', color: '#5a8aa8' } }
      }
    }
  }
);


function addLog(type, msg) {
  const box = document.getElementById('logBox');
  const t   = new Date().toLocaleTimeString('en-IN',{hour12:false});
  const el  = document.createElement('div');
  el.className   = 'log-entry log-' + type;
  el.textContent = '[' + t + '] ' + msg;
  box.insertBefore(el, box.firstChild);  // Newest at top
  while (box.children.length > 40) box.removeChild(box.lastChild);
}

function clearLog() {
  document.getElementById('logBox').innerHTML = '';
  addLog('info', 'Log cleared.');
}

setInterval(() => {
  document.getElementById('clock').textContent =
    new Date().toLocaleTimeString('en-IN', { hour12: false });
}, 1000);

let tick = 0;
addLog('info', 'System started. Enter ThingSpeak keys to connect real data.');
addLog('warn', 'Running in DEMO mode with simulated sensor data.');

setInterval(() => {
  if (tsConnected) return;  // Stop demo if real data connected
  tick++;

  // Simulate realistic sensor data with math
  const depth = 20 + Math.sin(tick/10) * 18 + Math.random() * 4;
  const flow  = Math.max(0, 3.5 + Math.cos(tick/8) * 1.5 + (Math.random()-0.5));
  const pct   = (depth / 100) * 100;
  const rain  = tick % 40 < 10;   // Rain every 40 ticks
  const block = flow < 1.2 && depth > 25;
  let alert = 0;
  if (depth > 70) alert = 3;
  else if (depth > 50 || block) alert = 2;
  else if (depth > 30) alert = 1;

  updateDash({ depth, pct, flow, rain, alert, block });
}, 2000);