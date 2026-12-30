const find = selector => document.querySelector(selector);
function controls(selector, update) {
  const buttons = document.querySelectorAll(selector);
  for (const button of buttons) button.onclick = () => {
    for (const other of buttons) other.setAttribute('aria-pressed', String(button === other));
    update(button);
  };
}
const viewer = find('#viewer');
const slider = find('#viewer input');
const leftTag = find('#viewer .left');
const rightTag = find('#viewer .right');
const positions = {source:slider.value, clean:50};
let before = 'source';
function fitTags() {
  const split = viewer.clientWidth * slider.valueAsNumber / 100;
  leftTag.style.visibility = split < leftTag.offsetLeft + leftTag.offsetWidth ? 'hidden' : '';
  rightTag.style.visibility = split > rightTag.offsetLeft ? 'hidden' : '';
}
new ResizeObserver(fitTags).observe(viewer);
slider.oninput = () => {
  positions[before] = slider.value;
  viewer.style.setProperty('--x', slider.value + '%');
  slider.setAttribute('aria-valuetext',
    slider.value + '% ' + leftTag.textContent + ', ' + (100 - slider.value) + '% ' + rightTag.textContent);
  fitTags();
};
slider.oninput();
const names = {peregrine:'PEREGRINE', comet:'COMET MOTOR SERVICE', rook:'ROOK 12', radio:'COAST 88'};
controls('[data-key]', button => {
  const key = button.dataset.key;
  before = button.dataset.before || 'source';
  const clean = before === 'clean';
  find('#assetName').textContent = names[key];
  find('#source').src = key + '-' + before + '.png';
  find('#finished').src = key + '-finish.png';
  find('#source').alt = names[key] + (clean ? ' with clean enamel paint' : ' with plain source materials');
  find('#finished').alt = names[key] + (clean ? ' with rust, rain streaks and tire marks' : ' with Patina finish');
  leftTag.textContent = clean ? 'Clean' : 'Source';
  rightTag.textContent = clean ? 'Rust & dirt' : 'Patina';
  slider.setAttribute('aria-label', clean ? 'Compare clean paint with rust and dirt' : 'Source material coverage');
  slider.value = positions[before];
  slider.oninput();
  viewer.classList.toggle('tall', key !== 'peregrine');
  if (clean && location.hash !== '#comet') history.replaceState(null, '', '#comet');
  if (!clean && location.hash === '#comet') history.replaceState(null, '', '#studio');
});

const materialNotes = {
  chipped_enamel: find('#surfaceNote').textContent,
  oxidized_aluminum: 'Pale oxide scatters the light. Abrasion polishes the raised edges back to bright aluminum.',
  greased_steel: 'Oil collects in recesses. Look for dark, glossy patches next to the scuffed steel.',
  muddy_rubber: 'Damp earth clings to low surfaces and creases. Even the worn edges stay nonmetallic.'
};
function showMaterial() {
  const model = find('[data-model][aria-pressed=true]').dataset.model;
  const button = find('[data-preset][aria-pressed=true]');
  const preset = button.dataset.preset;
  const path = 'demos/' + model + '-' + preset;
  const part = model === 'rook' ? 'Rook 12’s front hatch' : 'Peregrine’s fuselage';
  find('#surface').src = path + '.webp';
  find('#surface').alt = button.textContent + ' on ' + part;
  find('#surfaceNote').textContent = materialNotes[preset];
  find('#surfaceName').textContent = button.textContent;
  find('#surfaceRecipe').href = path + '.json';
}
controls('[data-model]', showMaterial);
controls('[data-preset]', showMaterial);

// Each demo keeps its own controls and selection when the visitor switches away.
controls('.demo-menu button', button => {
  for (const demo of document.querySelectorAll('#demos figure')) {
    demo.hidden = demo.id !== button.getAttribute('aria-controls');
  }
});
for (const [id, subject] of [['materials', 'Coast 88 radio'], ['workshop', 'Comet workshop']]) {
  const photo = find('#' + id + ' img');
  const note = find('#' + id + ' p');
  const original = {alt:photo.alt, note:note.textContent};
  controls('#' + id + ' [data-frame]', button => {
    photo.src = 'demos/' + button.dataset.frame + '.webp';
    photo.alt = button.dataset.note ? subject + ' / ' + button.textContent : original.alt;
    note.textContent = button.dataset.note || original.note;
  });
}

const angle = find('#angle');
const hangar = find('#lighting img');
const lightFrame = degrees => 'demos/hangar-' + degrees % 360 + '.webp';
// Fetch the other angles only when someone opens this demo, so dragging stays responsive.
find('[aria-controls="lighting"]').addEventListener('click', () => {
  if (navigator.connection?.saveData) return;
  for (let degrees = 0; degrees < 360; degrees += Number(angle.step)) {
    const frame = new Image();
    frame.fetchPriority = 'low';
    frame.src = lightFrame(degrees);
  }
}, {once:true});
angle.oninput = () => {
  hangar.src = lightFrame(angle.valueAsNumber);
  hangar.alt = 'Peregrine cockpit reflecting the hangar lights at ' + angle.value + ' degrees';
  angle.setAttribute('aria-valuetext', angle.value + ' degrees');
  find('#lighting output').value = angle.value + '°';
};
angle.oninput();

const markings = find('.markings');
markings.onchange = () => {
  const enabled = [...markings.querySelectorAll(':checked')];
  const photo = find('#decals img');
  photo.src = 'demos/' + ['panel', ...enabled.map(input => input.value)].join('-') + '.webp';
  photo.alt = enabled.length ? 'Service panel with ' + enabled.map(input => input.labels[0].textContent).join(', ')
                            : 'Service panel without markings';
};
markings.onchange();

// The panel's UV island is rotated: +R faces up in this view, +G faces left.
// Decode RGB from [0,1] to [-1,1] and take the dot product with a moving light.
const light = find('#light');
const vent = find('.vent');
function relight() {
  const angle = light.valueAsNumber * Math.PI / 180;
  const x = Math.cos(angle) * Math.sqrt(.75);
  const y = -Math.sin(angle) * Math.sqrt(.75);
  const row = vent.classList.contains('flat') ? [0,0,0,0,.5] : [2*x,2*y,1,0,-x-y-.5];
  find('#diffuse').setAttribute('values', [...row, ...row, ...row, 0,0,0,1,0].join(' '));
  light.setAttribute('aria-valuetext', light.value + ' degrees clockwise from the top');
  find('#normals output').value = light.value + '°';
}
light.oninput = relight;
relight();
const normalViews = {
  lit: ['Mapped surface', find('#normalHint').textContent, find('.vent img+img').alt],
  flat: ['Flat surface', 'The whole panel faces the same direction. Only the printed markings and paint remain.', 'Flat enamel with a caution label and no visible vent'],
  raw: ['Tangent-space normals', 'Blue marks flat paint. Red and green show how the surface tilts along the slats and screws.', 'Blue normal map with multicolored edges around the vent and screws']
};
controls('[data-normal]', button => {
  const mode = button.dataset.normal;
  vent.classList.toggle('flat', mode === 'flat');
  vent.classList.toggle('raw', mode === 'raw');
  light.disabled = mode !== 'lit';
  const [title, hint, alt] = normalViews[mode];
  find('#normalTitle').textContent = title;
  find('#normalHint').textContent = hint;
  find('.vent img+img').alt = alt;
  relight();
});

const transferIntro = find('#transferNote').textContent;
const maskRecipe = find('#studyLink').href;
controls('[data-img]', button => {
  find('#mask').src = button.dataset.img + '.png';
  find('#mask').alt = button.textContent;
  find('#maskName').textContent = button.textContent;
  find('#transferNote').textContent = button.dataset.note || transferIntro;
  find('#studyLink').textContent = button.dataset.note ? 'Bake both meshes' : 'View recipe';
  find('#studyLink').href = button.dataset.note
    ? 'https://github.com/rfdickerson/patina/tree/HEAD/examples/rook-12#bake-a-lighter-rook'
    : maskRecipe;
});
const snippets = {
  agent:find('#snippet').textContent,
  linux:'./build/patina/patina bake examples/peregrine.glb --recipe examples/rescue.json --resolution 2048 --mesh-maps --dds --out out/rescue',
  windows:String.raw`.\build\patina\patina.exe bake examples\peregrine.glb --recipe examples\rescue.json --resolution 2048 --mesh-maps --dds --out out\rescue`,
  brief:'Use Patina MCP to inspect examples/peregrine.glb. Load examples/rescue.json at 2048 resolution. Compare the shaded preview with the source, then show the normal map on the ship. Check the issues view and report any warnings. Bake the 2K rescue finish into a fresh folder with mesh_maps and dds enabled. Tell me where to find the GLB and preview.'
};
controls('[data-code]', button => {
  find('#snippet').textContent = snippets[button.dataset.code];
  find('#hint').textContent = button.dataset.code === 'agent' ? 'PASTE INTO YOUR CODING AGENT' : button.dataset.code === 'brief' ? 'CONNECT PATINA MCP FIRST' : 'USE A FRESH OUTPUT PATH';
  find('#copy').textContent = 'Copy';
});
find('#copy').onclick = async () => {
  try {
    await navigator.clipboard.writeText(find('#snippet').textContent);
    find('#copy').textContent = 'Copied';
  } catch {
    window.getSelection().selectAllChildren(find('#snippet'));
    find('#copy').textContent = 'Selected';
  }
};

const descriptions = {
  industrial: find('#lookText').textContent,
  factory: 'Glossy white enamel and cobalt trim, with just a trace of wear along the edges.',
  field: 'A noise mask breaks up the matte olive panels with patches of dark green.',
  arctic: 'Pale blue panels and a bright dust layer catch the light on upward-facing surfaces.',
  salvage: 'Oxide brown replaces exposed steel. Dark deposits fill the joints and collect around the wheels.',
  retro: 'Turquoise enamel, cream panels and red accents sit against polished alloy.'
};
controls('[data-look]', button => {
  const key = button.dataset.look;
  find('#robot').src = 'rook-' + key + '.png';
  find('#robot').alt = button.textContent + ' Rook 12';
  find('#recipe').href = 'rook-' + key + '.txt';
  find('#lookTitle').textContent = button.textContent;
  find('#lookText').textContent = descriptions[key];
});
function revealExample() {
  if (location.hash === '#replay') find('#replay').open = true;
  if (location.hash === '#comet') find('[data-key="comet"]').click();
}
window.addEventListener('hashchange', revealExample);
revealExample();
