'use strict';

// Drugi uredjaj se gleda sa ?uredjaj=<id>.
const DEVICE = new URLSearchParams(location.search).get('uredjaj') || 'radiona1';
const API = `/device/${encodeURIComponent(DEVICE)}`;

const REFRESH_MS = 5000;   // uredjaj meri na 5 s
const STALE_MS = 30000;    // posle ovoga se merenje ne smatra trenutnim

// Izricito, jer neki pregledaci (npr. Firefox sa zastitom privatnosti) prijavljuju UTC.
const ZONE = 'Europe/Belgrade';

const $ = (id) => document.getElementById(id);
const SVG_NS = 'http://www.w3.org/2000/svg';

let minutes = 60;
let requestId = 0;
let loading = false; // spor odgovor ne sme da se gomila sa sledecim
let limits = { warn: 35, alarm: 100 };
let lastOverview = null;
let hoverTime = null;

// ---------------------------------------------------------------- pomocne

const number = (v) => v.toLocaleString('sr-Latn', { minimumFractionDigits: 1, maximumFractionDigits: 1 });
const clock = (d, seconds) => d.toLocaleTimeString('sr-Latn', { timeZone: ZONE, hour: '2-digit', minute: '2-digit', second: seconds ? '2-digit' : undefined });
const day = (d) => d.toLocaleDateString('sr-Latn', { timeZone: ZONE, day: 'numeric', month: 'numeric' }).replaceAll(' ', '');
const dateTime = (d) => `${day(d)} ${clock(d, true)}`;

async function send(method, path, body) {
  const response = await fetch(API + path, {
    method,
    headers: body && { 'Content-Type': 'application/json' },
    body: body && JSON.stringify(body),
  });
  if (!response.ok) throw new Error(`${path}: HTTP ${response.status}`);
}

async function getJson(path) {
  const response = await fetch(API + path);
  if (!response.ok) throw new Error(`${path}: HTTP ${response.status}`);
  return response.json();
}

function fillRows(tbody, rows, emptyText) {
  tbody.replaceChildren();
  const columns = tbody.parentElement.tHead.rows[0].cells;

  if (rows.length === 0) {
    const cell = tbody.insertRow().insertCell();
    cell.colSpan = columns.length;
    cell.textContent = emptyText;
    return;
  }

  for (const values of rows) {
    const row = tbody.insertRow();
    values.forEach((value, i) => {
      const cell = row.insertCell();
      cell.textContent = value;
      cell.className = columns[i].className;
    });
  }
}

// ---------------------------------------------------------------- trenutno stanje

const LEVELS = {
  ok: ['✓', 'U redu'],
  warning: ['!', 'Upozorenje'],
  alarm: ['✕', 'ALARM – visok CO'],
  motion: ['✕', 'ALARM – pokret'],
  stale: ['?', 'Nema svežih merenja'],
  none: ['?', 'Još nema merenja'],
};

function levelOf(state) {
  if (!state.lastCo) return 'none';
  if (Date.now() - new Date(state.lastCo.time) > STALE_MS) return 'stale';
  if (state.alarmActive || state.lastCo.ppm >= state.alarmPpm) return 'alarm';
  if (state.motionAlarmActive) return 'motion';
  return state.lastCo.ppm >= state.warnPpm ? 'warning' : 'ok';
}

function showState(state) {
  limits = { warn: state.warnPpm, alarm: state.alarmPpm };

  const level = levelOf(state);
  const [icon, text] = LEVELS[level];
  $('now').dataset.level = level;
  $('level').dataset.icon = icon;
  if ($('level').textContent !== text) $('level').textContent = text;

  $('ppm').textContent = state.lastCo ? number(state.lastCo.ppm) : '–';
  $('measured').textContent = state.lastCo ? `Izmereno ${dateTime(new Date(state.lastCo.time))}` : 'Uređaj još nije poslao merenje.';

  showMode(state);
  showLimits(state);
  showMute(state);

  const connection = state.online == null ? 'nije se javio' : state.online ? 'na mreži' : 'van mreže';
  $('device').textContent = [`Uređaj ${DEVICE}: ${connection}`, state.online && state.ip, state.online && state.fw && `firmver ${state.fw}`]
    .filter(Boolean).join(' · ');

  document.title = level === 'alarm' || level === 'motion' ? 'ALARM – CO monitor' : 'CO monitor';
}

// ---------------------------------------------------------------- rezim rada

const MODE_NOTES = {
  radno: 'Pokret se samo beleži, bez zvuka.',
  cuvanje: 'Pokret uključuje zujalicu i alarm. Posle uključenja imaš 30 s da izađeš.',
};

const CONFIRM_WAIT_MS = 30000;
let requestedMode = null; // poslato uredjaju, a jos nije potvrdjeno
let requestedAt = 0;

function waitNote(state, since) {
  return state.online && Date.now() - since < CONFIRM_WAIT_MS
    ? 'Čeka se potvrda uređaja…'
    : 'Uređaj nije potvrdio promenu. Primeniće je kad se poveže.';
}

function showMode(state) {
  if (state.mode === requestedMode) requestedMode = null;

  let note = MODE_NOTES[state.mode] || 'Uređaj još nije javio režim.';
  if (requestedMode) {
    note = waitNote(state, requestedAt);
  }
  if ($('mode-note').textContent !== note) $('mode-note').textContent = note;

  for (const button of document.querySelectorAll('#modes button')) {
    button.setAttribute('aria-pressed', String(button.dataset.mode === state.mode));
  }
}

async function requestMode(mode) {
  const buttons = document.querySelectorAll('#modes button');
  buttons.forEach((b) => { b.disabled = true; });
  try {
    await send('PUT', '/rezim', { mode });
    requestedMode = mode;
    requestedAt = Date.now();
    $('mode-note').textContent = 'Čeka se potvrda uređaja…';
    setTimeout(refresh, 1000);
  } catch (error) {
    console.error(error);
    $('mode-note').textContent = 'Režim nije promenjen: server ili broker nije dostupan.';
  }
  buttons.forEach((b) => { b.disabled = false; });
}

for (const button of document.querySelectorAll('#modes button')) {
  button.addEventListener('click', () => requestMode(button.dataset.mode));
}

// ---------------------------------------------------------------- pragovi

let requestedLimits = null; // poslato uredjaju, a jos nije potvrdjeno
let limitsAt = 0;
let limitsEdited = false;   // osvezavanje ne sme da obrise ono sto se upravo kuca

function showLimits(state) {
  if (requestedLimits && requestedLimits.warnPpm === state.warnPpm && requestedLimits.alarmPpm === state.alarmPpm) requestedLimits = null;

  const note = requestedLimits ? waitNote(state, limitsAt) : `Sada važi: upozorenje ${state.warnPpm}, alarm ${state.alarmPpm} ppm.`;
  if ($('limits-note').textContent !== note) $('limits-note').textContent = note;

  if (!limitsEdited && !requestedLimits) {
    $('warn').value = state.warnPpm;
    $('alarm').value = state.alarmPpm;
  }
}

function checkLimits() {
  const wrong = $('warn').value !== '' && $('alarm').value !== '' && Number($('warn').value) >= Number($('alarm').value);
  $('alarm').setCustomValidity(wrong ? 'Prag alarma mora da bude veći od praga upozorenja.' : '');
}

$('limits').addEventListener('input', () => { limitsEdited = true; checkLimits(); });

$('limits').addEventListener('submit', async (e) => {
  e.preventDefault();
  const button = $('limits').querySelector('button');
  const wanted = { warnPpm: Number($('warn').value), alarmPpm: Number($('alarm').value) };
  button.disabled = true;
  try {
    await send('PUT', '/prag', wanted);
    requestedLimits = wanted;
    limitsAt = Date.now();
    limitsEdited = false;
    $('limits-note').textContent = 'Čeka se potvrda uređaja…';
    setTimeout(refresh, 1000);
  } catch (error) {
    console.error(error);
    $('limits-note').textContent = 'Pragovi nisu promenjeni: server ili broker nije dostupan.';
  }
  button.disabled = false;
});

// ---------------------------------------------------------------- utisavanje

function showMute(state) {
  const active = state.alarmActive || state.motionAlarmActive;
  if (!active) $('mute-note').textContent = '';
  $('mute-box').hidden = !active;
  $('mute').disabled = !state.online;
}

$('mute').addEventListener('click', async () => {
  $('mute').disabled = true;
  try {
    await send('POST', '/utisaj');
    // Uredjaj ne javlja da je utisan, pa se ne tvrdi vise od toga da je komanda poslata.
    $('mute-note').textContent = `Komanda poslata u ${clock(new Date(), true)}. Alarm i dalje traje, a zujalica se posle nekoliko minuta opet čuje.`;
  } catch (error) {
    console.error(error);
    $('mute-note').textContent = 'Zujalica nije utišana: uređaj, server ili broker nije dostupan.';
  }
  $('mute').disabled = false;
});

// ---------------------------------------------------------------- grafikon

function svg(parent, name, attributes, text) {
  const element = document.createElementNS(SVG_NS, name);
  for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
  if (text !== undefined) element.textContent = text;
  parent.append(element);
  return element;
}

function niceStep(max) {
  const raw = max / 4;
  const power = 10 ** Math.floor(Math.log10(raw));
  return [1, 2, 5, 10].map((m) => m * power).find((s) => s >= raw);
}

function drawChart() {
  const box = $('chart');
  const points = lastOverview.points;
  box.replaceChildren();

  if (points.length === 0) {
    const empty = document.createElement('p');
    empty.className = 'empty';
    empty.textContent = 'Nema merenja u ovom periodu.';
    box.append(empty);
    return;
  }

  const width = box.clientWidth, height = box.clientHeight;
  const left = 44, right = 12, top = 16, bottom = 28;
  const end = lastOverview.loaded, start = end - minutes * 60000;

  const peak = points.reduce((a, b) => (b.max > a.max ? b : a));
  const step = niceStep(Math.max(8, peak.max * 1.15));
  const yMax = Math.ceil(Math.max(8, peak.max * 1.15) / step) * step;

  const x = (t) => left + ((t - start) / (end - start)) * (width - left - right);
  const y = (v) => height - bottom - (v / yMax) * (height - top - bottom);

  const root = svg(box, 'svg', { viewBox: `0 0 ${width} ${height}`, 'aria-hidden': 'true' });

  for (let v = 0; v <= yMax; v += step) {
    svg(root, 'line', { x1: left, x2: width - right, y1: y(v), y2: y(v), stroke: v === 0 ? 'var(--axis)' : 'var(--grid)' });
    svg(root, 'text', { x: left - 8, y: y(v) + 4, 'text-anchor': 'end' }, v.toLocaleString('sr-Latn'));
  }

  const ticks = Math.max(2, Math.min(6, Math.floor((width - left) / 110)));
  for (let i = 0; i <= ticks; i++) {
    const t = start + ((end - start) * i) / ticks;
    const d = new Date(t);
    svg(root, 'text', { x: x(t), y: height - 8, 'text-anchor': i === 0 ? 'start' : i === ticks ? 'end' : 'middle' },
      minutes > 1440 ? day(d) : clock(d));
  }

  // Pragovi se crtaju samo kada staju; inace bi mala vrednost izgledala kao nula.
  for (const [name, value] of [['Upozorenje', limits.warn], ['Alarm', limits.alarm]]) {
    if (value > yMax) continue;
    svg(root, 'line', { x1: left, x2: width - right, y1: y(value), y2: y(value), stroke: 'var(--ink-2)', 'stroke-width': 1.5, 'stroke-dasharray': '6 4' });
    svg(root, 'text', { x: left + 6, y: y(value) - 6 }, `${name} ${value} ppm`);
  }

  // Prekid u merenju ostaje prekid na liniji.
  const parts = [];
  points.forEach((p, i) => {
    if (i === 0 || p.t - points[i - 1].t > lastOverview.bucketSeconds * 3000) parts.push([]);
    parts[parts.length - 1].push(p);
  });

  for (const part of parts) {
    const line = part.map((p, i) => `${i ? 'L' : 'M'}${x(p.t).toFixed(1)},${y(p.max).toFixed(1)}`).join('');
    const x1 = x(part[0].t), x2 = x(part[part.length - 1].t);
    if (part.length === 1) {
      svg(root, 'circle', { cx: x1, cy: y(part[0].max), r: 2, fill: 'var(--series)' });
      continue;
    }
    svg(root, 'path', { d: `${line}L${x2},${y(0)}L${x1},${y(0)}Z`, fill: 'var(--series)', 'fill-opacity': 0.1 });
    svg(root, 'path', { d: line, fill: 'none', stroke: 'var(--series)', 'stroke-width': 2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' });
  }

  const cursor = svg(root, 'g', { visibility: 'hidden' });
  const hair = svg(cursor, 'line', { y1: top, y2: height - bottom, stroke: 'var(--ink-2)' });
  const dot = svg(cursor, 'circle', { r: 5, fill: 'var(--series)', stroke: 'var(--surface)', 'stroke-width': 2 });

  const tooltip = document.createElement('div');
  tooltip.className = 'tooltip';
  tooltip.hidden = true;
  const value = document.createElement('strong');
  const detail = document.createElement('div');
  const when = document.createElement('div');
  detail.className = when.className = 'muted';
  tooltip.append(value, detail, when);
  box.append(tooltip);

  const showAt = (time) => {
    hoverTime = time;
    if (time === null) {
      tooltip.hidden = true;
      cursor.setAttribute('visibility', 'hidden');
      return;
    }
    const p = points.reduce((a, b) => (Math.abs(b.t - time) < Math.abs(a.t - time) ? b : a));
    const px = x(p.t);
    hair.setAttribute('x1', px);
    hair.setAttribute('x2', px);
    dot.setAttribute('cx', px);
    dot.setAttribute('cy', y(p.max));
    cursor.setAttribute('visibility', 'visible');
    value.textContent = `${number(p.max)} ppm`;
    detail.textContent = `prosek ${number(p.avg)} ppm`;
    when.textContent = dateTime(new Date(p.t));
    tooltip.hidden = false;
    const w = tooltip.offsetWidth;
    tooltip.style.left = `${px + 12 + w > width ? Math.max(0, px - 12 - w) : px + 12}px`;
  };

  box.onpointermove = (e) => showAt(start + ((e.clientX - box.getBoundingClientRect().left - left) / (width - left - right)) * (end - start));
  box.onpointerleave = () => showAt(null);
  box.onblur = () => showAt(null);
  box.onfocus = () => { if (box.matches(':focus-visible')) showAt(points[points.length - 1].t); };
  box.onkeydown = (e) => {
    const move = { ArrowLeft: -1, ArrowRight: 1 }[e.key];
    if (!move) return;
    e.preventDefault();
    const from = hoverTime ?? points[points.length - 1].t;
    const i = points.reduce((best, p, k) => (Math.abs(p.t - from) < Math.abs(points[best].t - from) ? k : best), 0);
    showAt(points[Math.min(points.length - 1, Math.max(0, i + move))].t);
  };

  if (hoverTime !== null) showAt(hoverTime);
}

// ---------------------------------------------------------------- period

function motionRows(events) {
  // Uredjaj salje pocetak i kraj pokreta kao dve poruke.
  const rows = [];
  let begin = null;
  for (const e of events) {
    const t = new Date(e.time);
    if (e.motion) {
      if (begin && begin.getTime() === t.getTime()) continue; // ista poruka primljena vise puta
      if (begin) rows.push([begin, null]);
      begin = t;
    } else if (begin) {
      rows.push([begin, t]);
      begin = null;
    }
  }
  if (begin) rows.push([begin, null]);
  return rows.reverse();
}

function showPeriod(overview, alarms, motions) {
  const points = overview.points.map((p) => ({ ...p, t: new Date(p.time).getTime() }));
  lastOverview = { ...overview, points, loaded: Date.now() };

  const has = points.length > 0;
  $('t-max').textContent = has ? `${number(Math.max(...points.map((p) => p.max)))} ppm` : '–';
  $('t-avg').textContent = has ? `${number(points.reduce((s, p) => s + p.avg, 0) / points.length)} ppm` : '–';
  $('t-alarms').textContent = alarms.filter((a) => a.active).length;

  const moves = motionRows(motions);
  $('t-motions').textContent = moves.length;

  const bucket = overview.bucketSeconds >= 120 ? `${Math.round(overview.bucketSeconds / 60)} min` : `${overview.bucketSeconds} s`;
  $('chart-note').textContent = `Najviša vrednost na svakih ${bucket}, u ppm. Prag upozorenja je ${limits.warn}, a alarma ${limits.alarm} ppm.`;

  drawChart();
  fillRows($('co-rows'), points.slice().reverse().map((p) => [dateTime(new Date(p.t)), number(p.max), number(p.avg)]), 'Nema merenja u ovom periodu.');
  fillRows($('alarm-rows'), alarms.map((a) => [dateTime(new Date(a.time)), a.source === 'co' ? 'Visok CO' : 'Pokret', a.active ? 'Uključen' : 'Isključen', a.ppm == null ? '–' : number(a.ppm)]), 'Nema alarma u ovom periodu.');
  fillRows($('motion-rows'), moves.map(([a, b]) => [dateTime(a), b ? `${Math.max(1, Math.round((b - a) / 1000))} s` : '–']), 'Nema pokreta u ovom periodu.');
}

// ---------------------------------------------------------------- dnevni pregled

const DAILY_REFRESH_MS = 60000; // cita merenja za 7 dana, pa ne ide na 5 s kao ostalo

function duration(seconds) {
  if (seconds < 60) return `${seconds} s`;
  const m = Math.round(seconds / 60);
  return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h ${m % 60} min`;
}

async function refreshDaily() {
  try {
    const { alarmPpm, days } = await getJson('/co/dnevno?days=7');
    $('above-head').textContent = `Iznad praga od ${alarmPpm} ppm`;
    // Datum je vec lokalni; podne po UTC-u je isti dan i u Beogradu.
    fillRows($('daily-rows'), days.map((d) => [day(new Date(`${d.date}T12:00:00Z`)), number(d.max), number(d.avg), duration(d.aboveSeconds)]), 'Nema merenja u poslednjih 7 dana.');
  } catch (error) {
    console.error(error); // o nedostupnom serveru javlja refresh()
  }
}

// ---------------------------------------------------------------- osvezavanje

async function refresh() {
  const id = ++requestId;
  const hours = minutes / 60;
  loading = true;

  try {
    const [state, overview, alarms, motions] = await Promise.all([
      getJson('/stanje'),
      getJson(`/co/pregled?minutes=${minutes}`),
      getJson(`/alarm?hours=${hours}`),
      getJson(`/pokret?hours=${hours}`),
    ]);
    if (id !== requestId) return; // u medjuvremenu je izabran drugi period

    showState(state);
    showPeriod(overview, alarms, motions);
    $('error').hidden = true;
  } catch (error) {
    if (id !== requestId) return;
    console.error(error);
    $('error').hidden = false;
    // Stara vrednost ne sme da izgleda kao trenutna.
    $('now').dataset.level = 'stale';
    $('level').dataset.icon = LEVELS.stale[0];
    $('level').textContent = LEVELS.stale[1];
  }
  loading = false;
  $('period').classList.remove('loading');
}

function selectPeriod(value) {
  minutes = value;
  for (const button of document.querySelectorAll('#periods button')) {
    button.setAttribute('aria-pressed', String(Number(button.dataset.minutes) === minutes));
  }
  $('period').classList.add('loading');
  refresh();
}

for (const button of document.querySelectorAll('#periods button')) {
  button.addEventListener('click', () => selectPeriod(Number(button.dataset.minutes)));
}

window.addEventListener('resize', () => { if (lastOverview) drawChart(); });

selectPeriod(60);
setInterval(() => { if (!loading) refresh(); }, REFRESH_MS);
refreshDaily();
setInterval(refreshDaily, DAILY_REFRESH_MS);
