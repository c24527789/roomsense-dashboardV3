const capacity = Number(document.body.dataset.capacity);
const source = document.getElementById('source');
if (document.body.dataset.simulate === '1') source.value = 'simulation';
const el = id => document.getElementById(id);
const fmt = (value, decimals = 1) => value == null ? '—' : Number(value).toFixed(decimals);
let generation = 0;
let busy = false;

function showStatus(label, kind, message, warning = false) {
  el('status').textContent = label;
  el('status').className = 'status ' + kind;
  el('notice').textContent = message;
  el('notice').className = 'notice' + (warning ? ' warning' : '');
}

function showReading(reading) {
  el('occupancy').textContent = reading ? reading.occupancy : '—';
  el('temperature').textContent = fmt(reading?.temperature);
  el('humidity').textContent = fmt(reading?.humidity);
  el('lights').textContent = reading?.lights == null ? 'Not monitored' : reading.lights ? 'On' : 'Off';
  const count = reading?.occupancy;
  el('capacity-bar').style.width = count == null ? '0%' : Math.min(count / capacity * 100, 100) + '%';
  el('capacity-bar').classList.toggle('full', count != null && count >= capacity);
  el('capacity-text').textContent = count == null ? 'No reading' : count > capacity ? 'Capacity exceeded' : count === capacity ? 'Room at capacity' : `${capacity - count} places available`;
  el('updated').textContent = 'Last reading: ' + (reading ? new Date(reading.timestamp).toLocaleString() : '—');
}

// Draw an SVG line chart locally. Missing measurements leave gaps.
function chart(id, rows, field, color, bounds = null) {
  const container = el(id);
  const values = rows.map(r => r[field]);
  const valid = values.filter(v => typeof v === 'number' && Number.isFinite(v));
  container.replaceChildren();
  if (!valid.length) {
    const p = document.createElement('p'); p.className = 'empty-chart'; p.textContent = 'No measurements yet'; container.append(p); return;
  }
  const width = 320, height = 180, left = 40, right = 12, top = 14, bottom = 32;
  const low = bounds ? Math.min(bounds[0], ...valid) : Math.floor(Math.min(...valid) - 1);
  const high = bounds ? Math.max(bounds[1], ...valid) : Math.ceil(Math.max(...valid) + 1);
  const y = v => top + (high - v) / (high - low) * (height - top - bottom);
  const times = rows.map(r => Date.parse(r.timestamp));
  const start = times[0], end = times.at(-1);
  const x = i => left + (end > start ? (times[i] - start) / (end - start) : i / Math.max(rows.length - 1, 1)) * (width - left - right);
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', `0 0 ${width} ${height}`);
  svg.setAttribute('role', 'img'); svg.setAttribute('aria-label', `${field} over recent readings`);
  function add(tag, attrs, text) {
    const node = document.createElementNS(ns, tag);
    Object.entries(attrs).forEach(([k,v]) => node.setAttribute(k, v));
    if (text !== undefined) node.textContent = text;
    svg.append(node);
  }
  for (let i = 0; i <= 4; i++) {
    const v = low + (high - low) * i / 4;
    add('line', {x1:left, x2:width-right, y1:y(v), y2:y(v), stroke:'#e2e9ef'});
    add('text', {x:left-7, y:y(v)+4, 'text-anchor':'end', fill:'#607389', 'font-size':10}, Number(v.toFixed(1)));
  }
  let segment = [];
  function flush() {
    if (segment.length > 1) add('polyline', {points:segment.join(' '), fill:'none', stroke:color, 'stroke-width':2.5, 'stroke-linejoin':'round'});
    segment = [];
  }
  values.forEach((v,i) => {
    if (v == null) { flush(); return; }
    segment.push(`${x(i)},${y(v)}`);
    add('circle', {cx:x(i), cy:y(v), r:2.4, fill:color});
  });
  flush();
  const clock = t => new Date(t).toLocaleTimeString([], {hour:'2-digit', minute:'2-digit'});
  add('text', {x:left, y:height-9, fill:'#607389', 'font-size':10}, clock(rows[0].timestamp));
  if (rows.length > 1) add('text', {x:width-right, y:height-9, fill:'#607389', 'font-size':10, 'text-anchor':'end'}, clock(rows.at(-1).timestamp));
  container.append(svg);
}

function showHistory(rows) {
  chart('occupancy-chart', rows, 'occupancy', '#087f81', [0, capacity]);
  chart('temperature-chart', rows, 'temperature', '#cf7130');
  chart('humidity-chart', rows, 'humidity', '#4275b6', [0, 100]);
  const body = el('events'); body.replaceChildren();
  if (!rows.length) {
    const tr = body.insertRow(); const td = tr.insertCell(); td.colSpan = 5; td.textContent = 'No readings yet.'; return;
  }
  rows.slice(-10).reverse().forEach(r => {
    const tr = body.insertRow();
    [new Date(r.timestamp).toLocaleString(), r.event || '—', r.occupancy, fmt(r.temperature), fmt(r.humidity)].forEach(value => {
      tr.insertCell().textContent = value;
    });
  });
}

async function refresh(force = false) {
  if (busy && !force) return;
  busy = true;
  const current = ++generation;
  const chosen = source.value;
  try {
    const response = await fetch(`/api/sensors/history?source=${chosen}&limit=60`, {cache:'no-store'});
    if (!response.ok) throw new Error('HTTP ' + response.status);
    const rows = await response.json();
    if (current !== generation) return;
    const reading = rows.at(-1);
    showReading(reading); showHistory(rows);
    if (!reading) {
      showStatus('Waiting', '', chosen === 'device' ? 'Waiting for the first Arduino reading.' : 'No simulation readings. Enable simulation in settings if needed.');
    } else {
      const age = Math.max(0, (Date.now() - Date.parse(reading.timestamp))/1000);
      if (age > 75) showStatus('Stale data', 'stale', 'No recent reading. Check the Arduino, Wi-Fi and Flask server.', true);
      else if (chosen === 'simulation') showStatus('Simulation', 'stale', 'Showing simulated readings, not physical measurements.', true);
      else if (reading.occupancy >= capacity) showStatus('Receiving data', 'live', reading.occupancy > capacity ? 'Warning: room capacity exceeded.' : 'Room is at maximum capacity.', true);
      else showStatus('Receiving data', 'live', 'Receiving Arduino sensor readings.');
    }
  } catch (error) {
    if (current !== generation) return;
    showStatus('Disconnected', 'offline', 'Cannot retrieve readings. Displayed values may be outdated.', true);
  } finally { if (current === generation) busy = false; }
}
function changeSource() {
  el('download').href = el('powerbi-link').href = `/api/sensors/export.csv?source=${source.value}`;
  showReading(null); showHistory([]);
  showStatus('Loading', '', 'Retrieving selected data source…');
  refresh(true);
}
source.addEventListener('change', changeSource);
changeSource();
setInterval(refresh, 5000);
