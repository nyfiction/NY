// Mug Synth's phone and iPad page (1.8.0): title and preset, moving pictures, a button per section that opens its controls, and
// a keyboard with the two wheels. Drawn in HTML (touch.css), so it needs no WebGPU; every value, text and reading comes from
// the synth itself (Source/Web/WebTouch.h). index.html loads this file before the engine, on touch screens only.
'use strict';
{
const $ = (s, r = document) => r.querySelector(s), $$ = (s, r = document) => [...r.querySelectorAll(s)];
const root = document.documentElement;
const esc = s => s.replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// ---------------------------------------------------------------------------------------------- the page
const title = '<span class="ttl"><span class="ny">NY</span><span class="sep"></span><span class="nm">Mug</span></span>';
const page = document.createElement('div');
page.id = 'touch';
page.innerHTML = `<div id="app">
  <div id="top">
    <div class="mark" role="button" tabindex="0" title="About Mug Synth">${title}</div>
    <div class="pre plate"><button id="prev" aria-label="Previous preset">&#9664;</button><button class="n" id="preset"><i></i><b></b></button><button id="next" aria-label="Next preset">&#9654;</button></div>
    <button class="save plate" id="save">SAVE</button><button class="save plate" id="full">FULL PANEL</button>
  </div>
  <div id="vis">
    <div class="well sc"><b>STEREO</b><canvas data-d="scope"></canvas></div>
    <div class="well"><b>FILTER</b><canvas data-d="envF"></canvas></div>
    <div class="well"><b>LOUDNESS</b><canvas data-d="envA"></canvas></div>
    <div class="well mt"><canvas data-d="meter"></canvas></div>
  </div>
  <div id="tiles"></div>
  <div id="sheet"><div class="sh"><button id="before" aria-label="Previous section">&#9664;</button><h2></h2><button id="after" aria-label="Next section">&#9654;</button><button class="x" id="shut" aria-label="Close">&times;</button></div><div id="body"></div></div>
  <div id="play">
    <div id="octs"><button class="plate" id="octDown">&#9664; OCT</button><span id="octName"></span><button class="plate" id="octUp">OCT &#9654;</button></div>
    <div id="wh"><div class="well" data-w="pitch"><u></u><s>PITCH</s></div><div class="well" data-w="mod"><u></u><s>MOD</s></div></div>
    <div id="keys"></div>
  </div>
</div>`;
document.body.insertBefore(page, document.getElementById('credits'));

// ---------------------------------------------------------------------------------------------- the synth
// LIVE: where each reading is in mugTouchLive's list (WebTouch.h, enum Live)
const LIVE = { stage: 0, level: 2, progress: 4, meters: 6, pressure: 12, wheel: 13, bend: 14, sounding: 15, cutoff: 16, lfo1: 17, lfo2: 18, marks: 19 };
let info = null, count = 0, at = {};            // parameters by id: at[id] = its number
let values = new Float32Array(0), live = new Float32Array(LIVE.marks);
const floats = (pointer, n) => new Float32Array(Module.wasmMemory.buffer, pointer, n).slice();   // a copy: the engine's memory may grow
const readValues = () => { if (info) values = floats(Module._mugTouchValues(), count * 2); };
const norm = id => values[at[id]], plain = id => values[count + at[id]];
const textOf = i => Module.UTF8ToString(Module._mugParamText(i));
const set = (i, v) => { Module._mugSetParam(i, v); readValues(); };
const call = (name, text) => Module.ccall(name, 'number', ['string'], [text]);

// ---------------------------------------------------------------------------------------------- the sections
// A control: its parameter's id, the label, options: t = teal (stereo), w = double width, o = shorter names for its choices
const c = (id, label, o = {}) => ({ id, label, ...o });
const T = { t: 1 };
let osc = 1, contour = 0, category = null, adding = null, asking = null;
const WAVES = ['Tri', 'Saw', 'Square', 'Pulse'];
const SECTIONS = [
  { id: 'osc', name: 'OSC', title: 'OSCILLATORS', tabs: ['OSC 1', 'OSC 2', 'OSC 3'], tab: () => osc - 1, choose: i => { osc = i + 1; },
    controls: (o = osc) => [c(`osc${o}Wave`, '', { o: WAVES }), c(`osc${o}Range`, 'RANGE'), c(`osc${o}Stack`, 'STACK'),
      o === 1 ? c('pitchEnv', 'ENV > PITCH') : c(`osc${o}Detune`, 'DETUNE'),
      plain(`osc${o}Wave`) === 3 ? c(`osc${o}Pw`, 'PULSE W.') : c(`osc${o}Morph`, 'MORPH'),
      c(`osc${o}Spread`, 'SPREAD'), c(`osc${o}Phase`, 'PHASE'), c(`osc${o}Fan`, 'FAN'), c(`osc${o}Stereo`, 'STEREO', T)],
    all: s => [1, 2, 3].flatMap(s.controls) },
  { id: 'mixer', name: 'MIXER', title: 'MIXER', faders: [['mixOsc1', 'OSC 1', 0], ['mixOsc2', 'OSC 2', 1], ['mixOsc3', 'OSC 3', 2], ['mixNoise', 'NOISE', 3], ['volume', 'VOLUME', 4]] },
  { id: 'filter', name: 'FILTER', title: 'FILTER', picture: 'curve',
    controls: () => [c('fSlope', '', { o: ['24 dB', '12 dB', 'Vintage'] }), c('cutoff', 'CUTOFF', { w: 1 }), c('emphasis', 'EMPHASIS'), c('contour', 'CONTOUR'),
      c('keyTrack', 'KBD TRACK'), c('drive', 'DRIVE'), c('hpCutoff', 'HI PASS', { w: 1 })] },
  { id: 'cont', name: 'CONTOURS', title: 'CONTOURS', tabs: ['FILTER', 'LOUDNESS'], tab: () => contour, choose: i => { contour = i; },
    picture: () => contour ? 'envA' : 'envF',
    controls: (k = contour) => ['Attack', 'Decay', 'Sustain', 'Release'].map(n => c('fa'[k] + n, n.toUpperCase())),
    all: s => [0, 1].flatMap(s.controls) },
  { id: 'lfo', name: 'LFO', title: 'LFO 1 AND 2', picture: 'lfo',
    controls: () => [c('lfoShape', 'LFO 1', { o: ['Tri', 'Sine', 'Sqr', 'Saw', 'S&H'] }), c('lfoRate', 'RATE'), c('lfoDelay', 'DELAY'), c('lfoPitch', '> PITCH'),
      c('lfoFilter', '> FILTER'), c('lfoAmp', '> LOUDNESS'), c('lfoPw', '> PULSE W.'), c('lfoSpread', '> SPREAD'), c('lfo2Rate', 'RATE 2'),
      c('lfo2Shape', 'LFO 2', { o: ['Sine', 'Tri', 'Sqr', 'Saw'] })] },
  { id: 'stereo', name: 'STEREO', title: 'STEREO FIELD',
    controls: () => [c('stLink', 'LINK L/R', T), c('stFreePhase', 'FREE PHASE', T), c('stDetune', 'DETUNE', T), c('stFilter', 'FILTER', T), c('stLfoPhase', 'LFO PHASE', T),
      c('stLfoRate', 'LFO RATE', T), c('stEnv', 'ENV OFFSET', T), c('stDrift', 'DRIFT', T), c('stPw', 'PW L/R', T), c('stPing', 'NOTE PING', T)] },
  { id: 'space', name: 'SPACE', title: 'SPACE',
    controls: () => [c('stWidth', 'WIDTH', { t: 1, w: 1 }), c('chorus', 'CHORUS', T), c('dlyTime', 'DELAY', T), c('dlyFeedback', 'FEEDBACK', T), c('dlyMix', 'DELAY MIX', { t: 1, w: 1 }),
      c('revTime', 'REVERB', T), c('revMix', 'REV. MIX', T)] },
  { id: 'touch', name: 'TOUCH', title: 'TOUCH',
    controls: () => [c('velAmp', 'VEL > LOUD'), c('velFilterEnv', 'VEL > CONT.'), c('velAttack', 'VEL > ATTACK'), c('atFilter', 'PRESS > FILT.'), c('atVibrato', 'PRESS > VIBR.'),
      c('atPitch', 'PRESS > PITCH'), c('atAmp', 'PRESS > LOUD'), c('atDrive', 'PRESS > DRIVE'), c('atSpread', 'PRESS > L/R'), c('atPw', 'PRESS > PW')] },
  { id: 'play', name: 'PLAYING', title: 'PLAYING', wheelNotes: true,
    controls: () => [c('voiceMode', 'VOICES', { o: ['Poly', 'Mono', 'Legato', 'Low M.'] }), c('glide', 'GLIDE', { w: 1 }), c('bendMode', 'WHEEL', { o: ['Smooth', 'Chrom.', 'Scale', 'Arp'] }),
      c('bendRange', 'BEND RANGE', { w: 1 }), c('envPw', 'CONTOUR > PULSE W.', { w: 1 })] },
  { id: 'matrix', name: 'MATRIX', title: 'MOD MATRIX' },
];
const LISTS = { presets: { id: 'presets', title: 'PRESETS' }, save: { id: 'save', title: 'SAVE' } };   // panels without a button of their own
const sectionOf = id => SECTIONS.find(s => s.id === id) || LISTS[id];
const paramsOf = s => (s.faders ? s.faders.map(f => f[0]) : s.controls ? (s.all ? s.all(s) : s.controls()).map(x => x.id) : []).map(id => at[id]);

// ---------------------------------------------------------------------------------------------- a section's panel
let open = null, routes = new Set(), drawn = {};   // drawn: what each control shows now (nothing is redrawn for no change)
const slider = x => `<div class="c ${x.t ? 't' : ''} ${x.w ? 'wide' : ''}" data-c="${at[x.id]}"><div class="f"></div><div class="m w"></div><div class="m a"></div><div class="cap"></div><span>${x.label}</span><em></em></div>`;
const buttons = (names, on, tag) => names.map((n, i) => `<button ${tag}="${i}" class="${i === on ? 'on' : ''}">${esc(n)}</button>`).join('');
const control = x => {
  const p = info.params[at[x.id]];
  return p.choices.length ? `<div class="sw wide ${x.t ? 't' : ''}" data-s="${at[x.id]}">${x.label ? `<i>${x.label}</i>` : ''}${buttons(x.o || p.choices, plain(x.id), 'data-i')}</div>` : slider(x);
};
const routeName = i => { for (let s = 0; s < info.cells.length; ++s) { const d = info.cells[s].indexOf(i); if (d >= 0) return esc(info.sources[s]) + ' &#9654; ' + esc(info.destinations[d]); } return ''; };
const findRoutes = () => { routes = new Set(info.cells.flat().filter(i => i >= 0 && Math.abs(values[count + i]) > 1e-4)); };
const userPresets = () => JSON.parse(Module.UTF8ToString(Module._mugUserPresets()));
const presetNow = () => { const t = Module.UTF8ToString(Module._mugPresetName()), i = t.indexOf(': '), star = t.endsWith(' *');
  return { category: t.slice(0, i), name: t.slice(i + 2, star ? -2 : undefined), changed: star }; };

const inside = {
  matrix() {
    if (adding)
      return `<p class="note">${adding.source === undefined ? 'What should move the sound?' : esc(info.sources[adding.source]) + ' moves:'}</p><div class="chips">`
        + (adding.source === undefined ? info.sources.map((n, i) => `<button data-src="${i}">${esc(n)}</button>`)
          : info.destinations.map((n, d) => info.cells[adding.source][d] >= 0 ? `<button data-dst="${d}">${esc(n)}</button>` : '')).join('') + '</div><button class="act" data-do="noAdd">Cancel</button>';
    return [...info.cells.flat()].filter(i => routes.has(i)).map(i => `<div class="c route" data-c="${i}"><div class="f"></div><div class="m w"></div><div class="m a"></div><div class="cap"></div><span>${routeName(i)}</span><em></em><button data-cut="${i}" aria-label="Remove this route">&times;</button></div>`).join('')
      + '<button class="act" data-do="add">+ Add a route</button><p class="note">How much each source does in all:</p>'
      + `<div class="grid">${info.depths.map((i, s) => slider({ id: info.params[i].id, label: esc(info.sources[s]) })).join('')}</div>`;
  },
  presets() {
    const now = presetNow(), names = [...info.presets.map(p => p.category), 'User'];
    if (!names.includes(category)) category = names.includes(now.category) ? now.category : names[0];
    const chips = `<div class="chips">${names.map(n => `<button data-cat="${esc(n)}" class="${n === category ? 'on' : ''}">${esc(n)}</button>`).join('')}</div>`;
    const on = n => now.category === category && now.name === n ? 'on' : '';
    if (category !== 'User')
      return chips + `<div class="items">${info.presets.find(p => p.category === category).items.map(([i, n]) => `<button class="item ${on(n)}" data-program="${i}">${esc(n)}</button>`).join('')}</div>`;
    const mine = userPresets();
    if (asking) return `<p class="note">Delete your preset \u201c${esc(asking)}\u201d? This can't be undone.</p><button class="act" data-do="remove">Delete it</button><button class="act" data-do="keep">Keep it</button>`;
    return chips + (mine.length ? `<div class="items">${mine.map(n => `<div class="mine"><button class="item ${on(n)}" data-user="${esc(n)}">${esc(n)}</button><button class="x" data-remove="${esc(n)}" aria-label="Delete ${esc(n)}">&times;</button></div>`).join('')}</div>`
      : '<p class="note">Your own presets come here: change a sound, then tap SAVE.</p>');
  },
  save() {
    const now = presetNow(), user = now.category === 'User';
    if (asking) return `<p class="note">You already have a preset called \u201c${esc(asking)}\u201d. Replace it?</p><button class="act" data-do="replace">Replace it</button><button class="act" data-do="keep">Go back</button>`;
    return (user && now.changed ? `<button class="act" data-do="overwrite">Save over \u201c${esc(now.name)}\u201d</button>` : '')
      + `<p class="note">Save this sound as a preset of your own, kept in this browser:</p><input id="name" maxlength="60" autocomplete="off" autocorrect="off" spellcheck="false" enterkeyhint="done" aria-label="Preset name" value="${esc(now.name)}"><button class="act" data-do="saveNew">Save</button>`;
  },
};
const body = $('#body');
const fill = () => {
  if (!open) return;
  const s = sectionOf(open), scroll = body.scrollTop;
  const picture = typeof s.picture === 'function' ? s.picture() : s.picture;
  $('.sh h2').textContent = s.title;
  $('#before').style.visibility = $('#after').style.visibility = open === 'save' ? 'hidden' : '';
  body.classList.toggle('side', !!(s.tabs || picture));
  body.innerHTML = inside[open] ? inside[open]()
    : (s.tabs ? `<div class="sw" data-tabs>${buttons(s.tabs, s.tab(), 'data-i')}</div>` : '')
      + (picture ? `<div class="well pic"><canvas data-d="${picture}"></canvas></div>` : '')
      + (s.faders ? `<div class="f4">${s.faders.map(([id, name, m]) => `<div class="v" data-c="${at[id]}" data-v><div class="f"></div><div class="m w"></div><div class="m a"></div><div class="cap"></div><div class="l" data-m="${m}"></div>${m === 4 ? '<div class="l" data-m="5"></div>' : ''}<span>${name}</span><em></em></div>`).join('')}</div>` : '')
      + (s.controls ? `<div class="grid">${s.controls().map(control).join('')}</div>` : '')
      + (s.wheelNotes ? '<p class="note" id="wheelNotes"></p>' : '');
  body.scrollTop = scroll;
  drawn = {};
  paint();
};
const show_ = id => {
  if (document.activeElement && document.activeElement.id === 'name') document.activeElement.blur();
  open = id; adding = asking = null;
  root.classList.toggle('op', !!id);
  $$('.tile').forEach(t => { t.classList.toggle('on', t.dataset.id === id); t.setAttribute('aria-expanded', t.dataset.id === id); });
  if (id === 'matrix') findRoutes();
  if (id === 'presets') category = null;
  if (id) { body.scrollTop = 0; fill(); }
};
const neighbour = d => {   // the panel's own arrows: the next section; in the preset list, the next category
  if (open === 'presets') { const n = [...info.presets.map(p => p.category), 'User']; category = n[(n.indexOf(category) + d + n.length) % n.length]; asking = null; body.scrollTop = 0; fill(); return; }
  if (open === 'save') return show_(null);
  show_(SECTIONS[(SECTIONS.findIndex(s => s.id === open) + d + SECTIONS.length) % SECTIONS.length].id);
};
$('#tiles').innerHTML = SECTIONS.map(s => `<button class="tile plate" data-id="${s.id}"><div class="p"><canvas data-d="i-${s.id}"></canvas></div><b>${s.name}</b></button>`).join('');
$$('.tile').forEach(t => { t.onclick = () => { if (info) show_(open === t.dataset.id ? null : t.dataset.id); }; });
$('#before').onclick = () => neighbour(-1);
$('#after').onclick = () => neighbour(1);
$('#shut').onclick = () => show_(null);
addEventListener('keydown', e => { if (e.key === 'Escape' && open && !document.getElementById('credits').classList.contains('open')) show_(null); });

// every control's look, from the synth's values and marks; only what changed
const place = (el, a, b, upright) => { const lo = Math.min(a, b) * 100 + '%', size = Math.abs(a - b) * 100 + '%';
  if (upright) { el.style.bottom = lo; el.style.height = size; } else { el.style.left = lo; el.style.width = size; } };
function paint() {
  if (!info) return;
  for (const e of $$('[data-c]', body)) {
    const i = +e.dataset.c, v = values[i], w = live[LIVE.marks + i], a = live[LIVE.marks + count + i];
    const key = v + '|' + w + '|' + a;
    if (drawn[i] === key) continue;
    const upright = 'v' in e.dataset, p = info.params[i], newText = (drawn[i] || '').split('|')[0] !== String(v);
    drawn[i] = key;
    place($('.f', e), p.both ? p.zero : 0, v, upright);
    if (upright) $('.cap', e).style.bottom = `calc(${v} * (100% - 5px))`; else $('.cap', e).style.left = `calc(${v} * (100% - 5px))`;
    place($('.m.w', e), v, w >= 0 ? w : v, upright);
    place($('.m.a', e), v, a >= 0 ? a : v, upright);
    if (newText) $('em', e).textContent = textOf(i);
  }
}
// the switches, changed here or by a preset
const paintSwitches = () => $$('[data-s]', body).forEach(w => $$('button', w).forEach((b, i) => b.classList.toggle('on', i === Math.round(values[count + +w.dataset.s]))));

const choosePreset = go => { go(); readValues(); refreshPreset(); if (open === 'matrix') findRoutes(); fill(); };
const saveAs = name => { if (!call('mugSaveUser', name)) { alert('Mug could not save \u201c' + name + '\u201d.'); return; }
  category = 'User'; refreshPreset(); keepHome(); open = 'presets'; asking = null; fill(); };
const keepHome = () => { try { FS.syncfs(false, () => {}); } catch (e) {} };   // User presets into the browser's store now
const actions = {
  add: () => { adding = {}; }, noAdd: () => { adding = null; }, keep: () => { asking = null; },
  overwrite: () => saveAs(presetNow().name),
  replace: () => saveAs(asking),
  remove: () => { call('mugDeleteUser', asking); asking = null; keepHome(); refreshPreset(); },
  saveNew: () => { const name = $('#name').value.trim(); if (!name) { $('#name').focus(); return false; }
    $('#name').blur();
    if (userPresets().some(n => n.toLowerCase() === name.toLowerCase())) asking = userPresets().find(n => n.toLowerCase() === name.toLowerCase()); else saveAs(name); },
};
body.addEventListener('click', e => {
  const b = e.target.closest('button');
  if (!b) return;
  const d = b.dataset, w = b.parentNode;
  if ('tabs' in w.dataset) { sectionOf(open).choose(+d.i); fill(); }
  else if (w.dataset.s !== undefined) { const i = +w.dataset.s, n = info.params[i].choices.length; set(i, +d.i / (n - 1)); if (info.params[i].id.endsWith('Wave')) fill(); else paintSwitches(); }
  else if (d.cat !== undefined) { category = d.cat; body.scrollTop = 0; fill(); }
  else if (d.program !== undefined) choosePreset(() => Module._mugChooseProgram(+d.program));
  else if (d.user !== undefined) choosePreset(() => call('mugLoadUser', d.user));
  else if (d.remove !== undefined) { asking = d.remove; fill(); }
  else if (d.cut !== undefined) { const p = info.params[+d.cut]; set(+d.cut, p.zero); routes.delete(+d.cut); fill(); }
  else if (d.src !== undefined) { adding.source = +d.src; fill(); }
  else if (d.dst !== undefined) { const i = info.cells[adding.source][+d.dst]; routes.add(i); adding = null; fill(); $(`[data-c="${i}"]`, body).scrollIntoView({ block: 'nearest' }); }
  else if (d.do) { if (actions[d.do]() !== false) fill(); }
});
body.addEventListener('keydown', e => { if (e.target.id === 'name') { e.stopPropagation(); if (e.key === 'Enter') { actions.saveNew(); fill(); } } });

// sliders: drag anywhere on one, from where it is (a fader up and down, the rest sideways); two quick taps = its default
const drags = new Map();
let tapped = { i: -1, t: 0 };
body.addEventListener('pointerdown', e => {
  const el = e.target.closest('[data-c]');
  if (!el || e.target.closest('button')) return;
  const i = +el.dataset.c, upright = 'v' in el.dataset;
  drags.set(e.pointerId, { i, upright, x: e.clientX, y: e.clientY, from: values[i], size: upright ? el.clientHeight : el.clientWidth, moved: false });
  try { el.setPointerCapture(e.pointerId); } catch (err) {}
});
body.addEventListener('pointermove', e => {
  const d = drags.get(e.pointerId);
  if (!d) return;
  const by = d.upright ? d.y - e.clientY : e.clientX - d.x;
  if (!d.moved && Math.abs(by) < 4) return;
  d.moved = true;
  set(d.i, clamp(d.from + by / d.size, 0, 1));
});
const endDrag = e => {
  const d = drags.get(e.pointerId);
  if (!drags.delete(e.pointerId) || d.moved || e.type !== 'pointerup') return;
  const now = performance.now();
  if (tapped.i === d.i && now - tapped.t < 350) { set(d.i, info.params[d.i].def); tapped = { i: -1, t: 0 }; }
  else tapped = { i: d.i, t: now };
};
body.addEventListener('pointerup', endDrag);
body.addEventListener('pointercancel', endDrag);

// ---------------------------------------------------------------------------------------------- presets, the title row
let shownPreset = '';
function refreshPreset() {
  const t = Module.UTF8ToString(Module._mugPresetName());
  if (t === shownPreset) return;
  shownPreset = t;
  const p = presetNow();
  $('#preset i').textContent = p.category; $('#preset b').textContent = p.name + (p.changed ? ' *' : '');
}
const step = d => { if (info) choosePreset(() => Module._mugStepPreset(d)); };
$('#prev').onclick = () => step(-1);
$('#next').onclick = () => step(1);
$('#preset').onclick = () => { if (info) show_(open === 'presets' ? null : 'presets'); };
$('#save').onclick = () => { if (info) show_(open === 'save' ? null : 'save'); };

// FULL PANEL (an iPad): Mug's own panel, 1096 x 628 points. A narrower screen is laid out wider for as long as it shows, so
// the browser fits the panel to it and its taps still land right (its pointer maths read page points: no CSS scale)
const viewport = document.querySelector('meta[name=viewport]'), pageView = viewport.content;
$('#full').onclick = () => {
  allOff();
  const wide = Math.ceil(Math.max(1116, innerWidth, innerWidth * 720 / innerHeight));
  if (wide > innerWidth) viewport.content = `width=${wide}, user-scalable=no`;
  Module._mugShowPanel(1);
  root.classList.add('fullpanel');
};
document.getElementById('settingsDone').onclick = () => {
  root.classList.remove('fullpanel');
  viewport.content = pageView;
  Module._mugShowPanel(0);   // hidden, it draws nothing: the page stays quick for the keys
  readValues(); if (open === 'matrix') findRoutes(); fill();
};

// ---------------------------------------------------------------------------------------------- the sound's start
if (navigator.audioSession) navigator.audioSession.type = 'playback';   // iPhone, iPad: play even with the silent switch on
const note = t => { if (window.__mugLog) window.__mugLog.push(t); };
const running = () => mugWeb.context && mugWeb.context.state === 'running';
// Safari starts sound only at the end of a touch (a touch's start doesn't count as permission)
const wake = () => { const x = mugWeb.context; if (x && x.state !== 'running') x.resume().then(() => note('resumed:' + x.state), e => note('resume failed: ' + e)); };
for (const t of ['touchend', 'pointerup', 'click']) addEventListener(t, wake, true);
// The loading screen lifts once the sound runs, and comes back with its play button whenever the browser stops the sound: a key
// touched while the sound is off would only queue its note and sound late (the owner heard that as a huge delay).
let ready = false;
const liftCover = () => {
  const t0 = performance.now();
  const wait = setInterval(() => {
    if (running()) { clearInterval(wait); note('lift'); cover.style.opacity = '0'; setTimeout(() => { cover.style.display = 'none'; cover.classList.remove('ready'); }, 400); }
    else if (performance.now() - t0 > 3000) clearInterval(wait);   // never came on: the button stays
  }, 20);
};
document.getElementById('playBtn').onclick = () => { note('play'); wake(); liftCover(); };
setInterval(() => {
  if (!ready || running() || root.classList.contains('fullpanel') || cover.style.display !== 'none') return;
  allOff(); show('Sound paused'); cover.classList.add('ready'); cover.style.display = ''; cover.style.opacity = '1';
}, 250);
// once Mug exists: its own panel hidden, and on a first visit (no sound kept yet) a preset that speaks quickly under a finger
// (the owner: Twin Horizons' 1 s swell felt like a delay on the touch keys)
const atStart = setInterval(() => {
  if (!Module._mugShowPanel || !Module._mugShowPanel(0)) return;
  clearInterval(atStart);
  if (!mugWeb.hadSession) call('mugChoosePreset', 'Super Android');
  info = JSON.parse(Module.UTF8ToString(Module._mugTouchInfo()));
  count = info.params.length;
  at = Object.fromEntries(info.params.map((p, i) => [p.id, i]));
  readValues(); refreshPreset();
  $('#full').classList.toggle('can', !!Module.preinitializedWebGPUDevice);   // Mug's panel is drawn with WebGPU: only when the browser really gave a device
  bar.style.width = '100%';
  setTimeout(() => { if (running()) liftCover(); else { show('Ready'); cover.classList.add('ready'); } }, 250);
  ready = true;
}, 50);

// ---------------------------------------------------------------------------------------------- the keyboard and wheels
const names = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'], blacks = [1, 3, 6, 8, 10];
const noteName = n => names[n % 12] + (Math.floor(n / 12) - 2);   // Mug's names: middle C (60) = C3
const keysEl = $('#keys');
let base = 60, whites = 0;
const send = (a, b, x) => { if (Module._mugMidi) { Module._mugMidi(a, b, x, 3); mugWeb.sent = (mugWeb.sent || 0) + 1; } };
const touches = new Map();   // pointerId -> { note, key, y, h, pressure }
const buildKeys = () => {
  let html = '', n = base;
  for (let w = 0; w < whites; ++n) {
    const black = blacks.includes(n % 12);
    html += `<div class="${black ? 'bk' : 'wk'}" data-n="${n}" style="left:${(black ? w - .3 : w) * 100 / whites}%;width:${(black ? 60 : 100) / whites}%"><div class="press"></div>${n % 12 ? '' : `<span>${noteName(n)}</span>`}</div>`;
    if (!black) ++w;
  }
  keysEl.innerHTML = html;
  $('#octName').textContent = noteName(base) + ' \u2013 ' + noteName(n - 1);
};
const layout = () => {   // an iPad's page where there is room for it (not in a narrow split view), and as many keys as fit a finger
  root.classList.toggle('pad', innerWidth >= 700 && innerHeight >= 640);
  const n = innerWidth >= 600 ? 15 : 8;
  if (n !== whites) { allOff(); whites = n; buildKeys(); }
};
keysEl.addEventListener('pointerdown', e => {
  e.preventDefault();
  const key = e.target.closest('[data-n]');
  if (!key || !running()) return;   // no sound yet: the play button is (or will be) shown
  try { keysEl.setPointerCapture(e.pointerId); } catch (err) {}
  const n = +key.dataset.n, r = key.getBoundingClientRect();
  for (const t of touches.values()) if (t.note === n) return;   // that key is already down
  touches.set(e.pointerId, { note: n, key, y: e.clientY, h: r.height, pressure: 0 });
  key.classList.add('on');
  // nearer the front (the bottom) = louder: 30 at the back .. 127 at the front
  send(0x90, n, clamp(Math.round(30 + 97 * (e.clientY - r.top) / r.height), 1, 127));
});
keysEl.addEventListener('pointermove', e => {
  const t = touches.get(e.pointerId);
  if (!t) return;
  // sliding up on a held key presses it harder (poly aftertouch): half the key's height = full pressure
  const p = clamp(Math.round(127 * (t.y - e.clientY) / (t.h * .5)), 0, 127);
  if (p !== t.pressure) { t.pressure = p; send(0xA0, t.note, p); $('.press', t.key).style.height = p / 127 * 60 + '%'; }
});
const lift = e => {
  const t = touches.get(e.pointerId);
  if (!t) return;
  touches.delete(e.pointerId);
  t.key.classList.remove('on'); $('.press', t.key).style.height = '0';
  if (t.pressure) send(0xA0, t.note, 0);
  send(0x80, t.note, 0);
};
keysEl.addEventListener('pointerup', lift);
keysEl.addEventListener('pointercancel', lift);
function allOff() { for (const id of [...touches.keys()]) lift({ pointerId: id }); }
addEventListener('blur', allOff);
document.addEventListener('visibilitychange', () => { if (document.hidden) allOff(); });
const shift = d => { allOff(); base = clamp(base + 12 * d, 24, 96); buildKeys(); };
$('#octDown').onclick = () => shift(-1);
$('#octUp').onclick = () => shift(1);
layout();
addEventListener('resize', () => { if (!root.classList.contains('fullpanel')) layout(); });

// the wheels are drawn where the synth has them, so a real keyboard's wheels move them too; the pitch wheel springs back
const bendTo = v => { const n = clamp(Math.round(8192 + v * 8192), 0, 16383); send(0xE0, n & 127, n >> 7); };
for (const w of $$('#wh div')) {
  const pitch = w.dataset.w === 'pitch';
  let finger = null;
  const move = e => { const r = w.getBoundingClientRect(), v = clamp(1 - (e.clientY - r.top - 12) / (r.height - 24), 0, 1); if (pitch) bendTo(v * 2 - 1); else send(0xB0, 1, Math.round(v * 127)); };
  w.addEventListener('pointerdown', e => { if (finger !== null) return; finger = e.pointerId; try { w.setPointerCapture(finger); } catch (err) {} move(e); });
  w.addEventListener('pointermove', e => { if (e.pointerId === finger) move(e); });
  for (const t of ['pointerup', 'pointercancel']) w.addEventListener(t, e => { if (e.pointerId === finger) { finger = null; if (pitch) bendTo(0); } });
}

// ---------------------------------------------------------------------------------------------- the pictures
const AMBER = '#f2a33a', TEAL = '#4cc9d8', CREAM = '#ece5d3', GREY = '#6a6f70';
const line = (g, n, f, colour, width = 1.6) => { g.beginPath(); for (let i = 0; i <= n; ++i) { const [x, y] = f(i / n); if (i) g.lineTo(x, y); else g.moveTo(x, y); }
  g.strokeStyle = colour; g.lineWidth = width; g.lineJoin = 'round'; g.stroke(); };
const WAVE = { tri: p => p < .5 ? 4 * p - 1 : 3 - 4 * p, saw: p => 1 - 2 * p, sine: p => Math.sin(p * 6.2832), square: p => p < .5 ? 1 : -1, steps: p => [.3, -.7, .9, -.2, .6, -1, .1, -.5][Math.floor(p * 8) % 8] };
const oscWave = o => { const w = plain(`osc${o}Wave`); return w === 3 ? p => p < plain(`osc${o}Pw`) / 100 ? 1 : -1 : [WAVE.tri, WAVE.saw, WAVE.square][w]; };
const lfoWave = n => n === 1 ? [WAVE.tri, WAVE.sine, WAVE.square, WAVE.saw, WAVE.steps][plain('lfoShape')] : [WAVE.sine, WAVE.tri, WAVE.square, WAVE.saw][plain('lfo2Shape')];

// a contour as the synth has it, with a dot where the newest note is
const envelope = (g, w, h, k, colour) => {
  const id = 'fa'[k], width = s => .35 + Math.log1p(s / .05) * .32, a = width(plain(id + 'Attack')), d = width(plain(id + 'Decay')), r = width(plain(id + 'Release')), s = plain(id + 'Sustain');
  const px = 7, py = h > 100 ? 34 : h > 50 ? 22 : 8, W = w - 2 * px, H = h - py - 6, total = a + d + .7 + r;
  const X = [0, a, a + d, a + d + .7, total].map(v => px + v / total * W), Y = [0, 1, s, s, 0].map(v => py + (1 - v) * H);
  g.beginPath(); X.forEach((x, i) => { if (i) g.lineTo(x, Y[i]); else g.moveTo(x, Y[i]); });
  g.fillStyle = colour + '33'; g.fill(); g.strokeStyle = colour; g.lineWidth = 1.8; g.lineJoin = 'round'; g.stroke();
  const stage = live[LIVE.stage + k];
  if (stage < 0) return;
  const x = X[stage] + (X[stage + 1] - X[stage]) * clamp(stage === 2 ? .5 : live[LIVE.progress + k], 0, 1);
  g.beginPath(); g.arc(x, py + (1 - clamp(live[LIVE.level + k], 0, 1)) * H, 4.5, 0, 7); g.fillStyle = '#fff'; g.fill();
};
// the filter's response: Mug's own filters without their saturation (Voice.h: ladder feedback 4 x emphasis; 12 dB damping 2 .. 0.15)
const response = (hz, cutoff) => {
  const q = plain('emphasis'), f = hz / cutoff, hp = hz / plain('hpCutoff');
  let gain;
  if (plain('fSlope') === 1) gain = 1 / Math.hypot(1 - f * f, (2 - 1.85 * q) * f);
  else { const k = 3.98 * q, a = 1 - f * f, b = 2 * f; gain = (1 + .35 * k) / Math.hypot(a * a - b * b + k, 2 * a * b); }   // |1 / ((1 + jf)^4 + k)|
  if (plain('hpCutoff') > 20.5) gain *= hp * hp / Math.hypot(1 - hp * hp, Math.SQRT2 * hp);
  return 20 * Math.log10(Math.max(gain, 1e-5));
};
const responseLine = (g, w, h, cutoff, colour, width) => line(g, 90, i => [i * w, clamp(h * (18 - response(20 * 1000 ** i, cutoff)) / 60, 2, h + 4)], colour, width);

let tap = null;   // Mug's output, tapped beside the speakers (WebMain.cpp hands the page its output node)
mugWeb.outputReady = node => {
  mugWeb.outputNodeSeen = true;
  const split = node.context.createChannelSplitter(2), side = i => { const a = node.context.createAnalyser(); a.fftSize = 1024; split.connect(a, i); return a; };
  node.connect(split);
  tap = { a: [side(0), side(1)], L: new Float32Array(1024), R: new Float32Array(1024), peak: .02 };
};
const PICTURES = {
  scope(g, w, h) {   // mono = an upright line, wide = a broad cloud
    const R = Math.min(w, h - 14) / 2 - 6, cx = w / 2, cy = h / 2 + 6, q = R * .7071;
    line(g, 1, i => [cx - q + 2 * q * i, cy - q + 2 * q * i], '#23424a', 1); line(g, 1, i => [cx + q - 2 * q * i, cy - q + 2 * q * i], '#23424a', 1); line(g, 1, i => [cx, cy - R + 2 * R * i], '#23424a', 1);
    if (!tap) return;
    tap.a[0].getFloatTimeDomainData(tap.L); tap.a[1].getFloatTimeDomainData(tap.R);
    let peak = 0;
    for (let i = 0; i < 1024; i += 2) peak = Math.max(peak, Math.abs(tap.L[i]), Math.abs(tap.R[i]));
    tap.peak = Math.max(peak, tap.peak * .97, .02);
    if (peak < 1e-4) return;
    const k = R / (tap.peak * 1.42) * .7071 * 1.3;
    g.fillStyle = TEAL;
    for (let i = 0; i < 1024; i += 2) g.fillRect(cx + (tap.R[i] - tap.L[i]) * k, cy - (tap.L[i] + tap.R[i]) * k, 1.5, 1.5);
  },
  envF: (g, w, h) => envelope(g, w, h, 0, AMBER),
  envA: (g, w, h) => envelope(g, w, h, 1, CREAM),
  meter(g, w, h) {
    const b = w * .26, H = h - 26;
    for (const i of [0, 1]) {
      const x = w / 2 - b - 1.5 + i * (b + 3), v = loud(live[LIVE.meters + 4 + i], -48);
      g.fillStyle = '#1b2124'; g.fillRect(x, 8, b, H);
      const fade = g.createLinearGradient(0, 8 + H, 0, 8); fade.addColorStop(0, TEAL); fade.addColorStop(.8, '#ffe9a0'); fade.addColorStop(1, '#ff5a2a');
      g.fillStyle = fade; g.fillRect(x, 8 + H * (1 - v), b, H * v);
      g.fillStyle = '#b3ab9b'; g.font = '600 10px sans-serif'; g.textAlign = 'center'; g.fillText('LR'[i], x + b / 2, h - 6);
    }
  },
  curve(g, w, h) {
    g.font = '10px sans-serif';
    for (const [f, t] of [[100, '100'], [1000, '1k'], [10000, '10k']]) { const x = Math.log(f / 20) / Math.log(1000) * w; g.fillStyle = '#30353a'; g.fillRect(x, 0, 1, h); g.fillStyle = '#b3ab9b'; g.fillText(t, x + 3, 10); }
    responseLine(g, w, h, plain('cutoff'), AMBER, 2);
    if (live[LIVE.cutoff] > 0) responseLine(g, w, h, live[LIVE.cutoff], '#fff', 1.3);   // where the newest note's filter is now
  },
  lfo(g, w, h) {
    [1, 2].forEach(n => { const f = lfoWave(n), y = h * (n === 1 ? .27 : .75), size = h * .18;
      line(g, 160, i => [22 + i * (w - 26), y - f((i * 2) % 1) * size], n === 1 ? AMBER : TEAL);
      if (live[LIVE.sounding]) { g.fillStyle = '#fff'; g.beginPath(); g.arc(11, y - live[n === 1 ? LIVE.lfo1 : LIVE.lfo2] * size, 4.5, 0, 7); g.fill(); } });
  },
  'i-osc'(g, w, h) { [1, 2, 3].forEach((o, i) => { const f = oscWave(o); line(g, 90, t => [4 + t * (w - 8), h * (.18 + i * .32) - f((t * 3) % 1) * h * .11], AMBER, 1.3); }); },
  'i-mixer'(g, w, h) { ['mixOsc1', 'mixOsc2', 'mixOsc3', 'mixNoise', 'volume'].forEach((id, i) => { const x = w * (i + .5) / 5; g.fillStyle = '#0b0d0f'; g.fillRect(x - 1.5, 3, 3, h - 6); g.fillStyle = CREAM; g.fillRect(x - 4.5, 3 + (1 - norm(id)) * (h - 11), 9, 5); }); },
  'i-filter'(g, w, h) { responseLine(g, w, h, plain('cutoff'), AMBER); },
  'i-cont'(g, w, h) { [0, 1].forEach(k => { const s = plain('fa'[k] + 'Sustain'), P = [[0, 0], [.25, 1], [.5, s], [.75, s], [1, 0]]; line(g, 4, t => { const [x, y] = P[Math.round(t * 4)]; return [k * w / 2 + 3 + x * (w / 2 - 6), h - 4 - y * (h - 9)]; }, k ? CREAM : AMBER, 1.5); }); },
  'i-lfo'(g, w, h) { const f = lfoWave(1); line(g, 80, i => [3 + i * (w - 6), h / 2 - f((i * 2) % 1) * h * .34], AMBER); },
  'i-stereo'(g, w, h) { const apart = plain('stLink') ? 0 : .1 + norm('stFilter') * .25 + norm('stDetune') * .25; for (const s of [-1, 1]) { g.beginPath(); g.arc(w / 2 + s * h * apart, h / 2, h * .34, 0, 7); g.strokeStyle = s < 0 ? TEAL : CREAM; g.lineWidth = 1.5; g.stroke(); } },
  'i-space'(g, w, h) { const echo = Math.max(norm('dlyMix'), norm('revMix')) > .001; for (let i = 0; i < 6; ++i) { const H = i && !echo ? 2 : (h - 6) * (norm('dlyFeedback') * .7 + .2) ** i; g.fillStyle = TEAL; g.fillRect(4 + i * (w - 8) / 6, h - 3 - H, (w - 8) / 6 - 3, H); } },
  'i-touch'(g, w, h) { const held = [...touches.values()]; for (let i = 0; i < 4; ++i) { const p = i === 2 ? Math.max(live[LIVE.pressure], .18) : .18, H = (h - 6) * p; g.fillStyle = i === 2 && p > .18 ? '#ff5a2a' : CREAM; g.fillRect(w * (i + .5) / 4 - 5, h - 3 - H, 10, H); } },
  'i-play'(g, w, h) { for (let i = 0; i < 8; ++i) { g.fillStyle = i < live[LIVE.sounding] ? AMBER : GREY; g.beginPath(); g.arc(w * (i % 4 + .5) / 4, h * (i < 4 ? .3 : .7), 3.6, 0, 7); g.fill(); } },
  'i-matrix'(g, w, h) { const cells = info.cells; for (let y = 0; y < 3; ++y) for (let x = 0; x < 6; ++x) {   // each square: 3 sources x 3 destinations of the real matrix
    let on = false; for (let s = 0; s < 3; ++s) for (let d = 0; d < 3; ++d) { const i = cells[y * 3 + s][x * 3 + d]; if (i >= 0 && Math.abs(values[count + i]) > 1e-4) on = true; }
    g.fillStyle = on ? AMBER : GREY; g.fillRect(w * (x + .5) / 6 - 3, h * (y + .5) / 3 - 3, 6, 6); } },
};
const loud = (level, lowest) => level > 1e-5 ? clamp((20 * Math.log10(level) - lowest) / 48, 0, 1) : 0;   // as the panel's meters

let sections = null, wheelText = '';
const wheelAt = (w, v) => { $(`[data-w=${w}] u`).style.top = `calc(12px + ${1 - v} * (100% - 24px))`; };
let frameCost = 0;   // ms, the last frame (?debug, tests)
const frame = () => {
  requestAnimationFrame(frame);
  if (!info || root.classList.contains('fullpanel') || (cover.style.display !== 'none' && cover.style.opacity !== '0')) return;
  const began = performance.now();
  live = floats(Module._mugTouchLive(), LIVE.marks + 2 * count);
  paint();
  for (const canvas of $$('canvas', page)) {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (!w || !h || (root.classList.contains('op') && !root.classList.contains('pad') && !body.contains(canvas))) continue;   // under a phone's open panel
    const r = Math.min(3, devicePixelRatio || 1), W = Math.round(w * r), H = Math.round(h * r);
    if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
    const g = canvas.getContext('2d');
    g.setTransform(r, 0, 0, r, 0, 0); g.clearRect(0, 0, w, h);
    PICTURES[canvas.dataset.d](g, w, h);
  }
  for (const l of $$('.v .l', body)) l.style.transform = `scaleY(${loud(live[LIVE.meters + +l.dataset.m], +l.dataset.m < 4 ? -33 : -48)})`;
  wheelAt('pitch', (live[LIVE.bend] + 1) / 2); wheelAt('mod', live[LIVE.wheel]);
  frameCost = performance.now() - began;
};
requestAnimationFrame(frame);
// slower things: the preset's name, values changed elsewhere, the buttons' dots, the wheel's notes
setInterval(() => {
  if (!info || root.classList.contains('fullpanel')) return;
  readValues(); refreshPreset();
  if (!sections) sections = $$('.tile').map(el => ({ el, s: sectionOf(el.dataset.id) }));
  for (const { el, s } of sections) {
    const p = s.controls || s.faders ? paramsOf(s) : [], moved = from => p.some(i => live[from + i] >= 0);
    el.classList.toggle('wheeled', moved(LIVE.marks)); el.classList.toggle('pressed', moved(LIVE.marks + count));
  }
  const notes = $('#wheelNotes');
  if (notes) {
    const mode = plain('bendMode'), t = mode < 1.5 ? '' : (mode < 2.5 ? 'The wheel plays the scale ' : 'The wheel plays the notes ') + Module.UTF8ToString(Module._mugWheelNotes()) + ', from the last chord you played (3 or more notes).';
    if (notes.textContent !== t) notes.textContent = t;
  }
}, 200);

window.mugTouch = { open: show_, get frameCost() { return frameCost; }, get values() { return values; }, get live() { return live; }, get info() { return info; } };   // for tests
}
