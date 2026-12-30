const find = selector => document.querySelector(selector);
// Some browsers ignore download for local files. Keep the current demo and its controls intact.
if (location.protocol === 'file:') {
  for (const link of document.querySelectorAll('a[download][href]')) {
    if (!/\.(png|json|txt)$/i.test(link.pathname)) continue;
    link.target = '_blank';
    link.rel = 'noopener';
    link.title = 'If the file opens in a new tab, use Save As to keep a copy.';
  }
}
function controls(selector, update) {
  const buttons = document.querySelectorAll(selector);
  for (const button of buttons) button.onclick = () => {
    for (const other of buttons) other.setAttribute('aria-pressed', String(button === other));
    update(button);
  };
}
function comparison(id) {
  const viewer = find(id);
  const slider = viewer.querySelector('input');
  const leftTag = viewer.querySelector('.left');
  const rightTag = viewer.querySelector('.right');
  function fitTags() {
    const split = viewer.clientWidth * slider.valueAsNumber / 100;
    leftTag.style.visibility = split < leftTag.offsetLeft + leftTag.offsetWidth ? 'hidden' : '';
    rightTag.style.visibility = split > rightTag.offsetLeft ? 'hidden' : '';
  }
  function update() {
    viewer.style.setProperty('--x', slider.value + '%');
    slider.setAttribute('aria-valuetext',
      slider.value + '% ' + leftTag.textContent + ', ' + (100 - slider.value) + '% ' + rightTag.textContent);
    fitTags();
  }
  new ResizeObserver(fitTags).observe(viewer);
  slider.oninput = update;
  update();
  return {viewer, slider, leftTag, rightTag, update};
}
const {viewer, slider, leftTag, rightTag} = comparison('#viewer');
const positions = {source:slider.value, clean:50};
let before = 'source';
const names = {peregrine:'PEREGRINE', comet:'COMET MOTOR SERVICE', rook:'ROOK 12', keeper:'HARBOR KEEPER'};
controls('[data-key]', button => {
  positions[before] = slider.value;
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

// All frames come from the same camera in scripts/render_demos.py.
const bake = comparison('#bakeViewer');
const bakeViews = {
  result: ['high-wire', 'game', 'High poly', 'Baked game mesh', find('#bakeNote').textContent],
  mesh: ['high-wire', 'game-wire', 'High poly', 'Game mesh',
    'Compare the triangles around the brass rim. Sculta uses fewer segments and removes the slots from the game mesh.'],
  transfer: ['before', 'after', 'Before transfer', 'With transfer',
    'Both sides use the game mesh under neutral lighting. Slide across the screws to see the slots return through the normal map.'],
  shaded: ['high', 'game', 'High poly', 'Baked game mesh',
    'Both meshes use the same finish and lighting. Look along the curved rim for changes in the silhouette.'],
  normal: ['game', 'port-normal', 'Baked game mesh', 'Normal map',
    'The normal map combines the shape of the high-poly parts with rain and chipped paint from the finish recipe.'],
  displacement: ['game', 'displacement', 'Baked game mesh', 'Displacement',
    'Gray means no change. The dark screw slots recede and the light hose ribs rise. This map measures geometry only.']
};
controls('[data-bake]', button => {
  const [left, right, a, b, note] = bakeViews[button.dataset.bake];
  const [after, before] = bake.viewer.querySelectorAll('img');
  before.src = 'demos/keeper-' + left + '.png';
  after.src = 'demos/keeper-' + right + '.png';
  before.alt = 'Harbor Keeper lens / ' + a;
  after.alt = 'Harbor Keeper lens / ' + b;
  bake.leftTag.textContent = a;
  bake.rightTag.textContent = b;
  find('#bakeNote').textContent = note;
  bake.slider.setAttribute('aria-label', 'Compare ' + a + ' and ' + b);
  bake.update();
});
const fmt = n => n.toLocaleString('en-US');
find('#highCount').textContent = fmt(keeperBake.high);
find('#gameCount').textContent = fmt(keeperBake.low);
find('#missCount').textContent = fmt(keeperBake.misses);
find('#reduction').textContent = (100 * (1 - keeperBake.low / keeperBake.high)).toFixed(1) + '% fewer triangles.';
find('#bakeReport').textContent = 'With a ' + keeperBake.cage * 1000 + ' mm cage, ' +
  fmt(keeperBake.hits) + ' of ' + fmt(keeperBake.hits + keeperBake.misses) +
  ' rays hit the matching part. The transfer changed ' + fmt(keeperBake.changed) +
  ' normals. Each displacement code step represents ' +
  (keeperBake.displacement.metersPerCode * 1e6).toFixed(3) + ' µm.';
const bakeSource = find('#bakeSource');
const buildPrompt = `Use Patina MCP to check both targets in pipeline.json. Call build with {"pipeline_file":"pipeline.json","dry_run":true}. Report the triangle count, warnings and missed rays for each target.

If either fails, inspect the affected part and explain the failed check. Keep the limits in pipeline.json. If both pass, call build with {"pipeline_file":"pipeline.json","out":"builds"} and verify the GLB, normal and displacement maps for both robots against builds/build.json.`;
bakeSource.textContent = keeperBake.build;
controls('[data-file]', button => {
  const key = button.dataset.file;
  if (key === 'agent') bakeSource.textContent = buildPrompt;
  else if (key === 'low') bakeSource.textContent = keeperBake.model.replace('_low = 0', '_low = 1');
  else bakeSource.textContent = keeperBake[key];
  bakeSource.scrollTop = 0;
  find('#copyBake').textContent = 'Copy';
});

const materialNotes = {
  chipped_enamel: find('#surfaceNote').textContent,
  salt_stained_paint: 'Chalky salt deposits streak the blue paint. Worn edges reveal the metal underneath.',
  rusted_iron: 'Rough orange rust gathers in creases. Exposed iron catches the light along worn edges.',
  aged_brass: 'Green verdigris gathers in recesses, leaving a warm brass shine on raised edges.',
  oxidized_aluminum: 'Pale oxide scatters the light. Abrasion polishes the raised edges back to bright aluminum.',
  greased_steel: 'Oil collects in recesses. Look for dark, glossy patches next to the scuffed steel.',
  brushed_steel: 'Fine parallel lines break up the steel’s reflections. Look for the grain on broad panels.',
  heat_tinted_titanium: 'Heat changes the titanium from gold through violet to blue along the selected axis.',
  weathered_wood: 'Follow the wood grain across the panels. Worn edges expose lighter wood.',
  worn_leather: 'Fine creases break up the leather. Scuffs lighten the raised edges.',
  carbon_fiber: 'Alternating strands form a woven pattern. Watch the highlights change across the weave.',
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
  // Mirror shell_edit in render_demos.py so these edits work in any order.
  const tint = preset === 'chipped_enamel' ? '#FF7028' : 'null';
  const axis = preset === 'heat_tinted_titanium' ? 'y' : 'null';
  find('#surfaceEdit').textContent = 'set shell preset=' + preset + ' color=' + tint + ' axis=' + axis;
  find('#copySurface').textContent = 'Copy edit';
}
controls('[data-model]', showMaterial);
controls('[data-preset]', showMaterial);
find('#copySurface').onclick = () => copyCode(find('#copySurface'), find('#surfaceEdit'));

function setupJoint({code, readings}) {
  const position = find('#jointPosition');
  const image = find('#jointImage');
  const descriptions = {
    oil: 'Grease rings on the piston beside the orange cuff',
    clean: 'Bare steel piston with the grease layer removed',
    base: 'Piston and grease without reflections or shading',
    mask: 'White bands mark the grease mask on either side of the cuff'
  };
  const frame = (mm, view) => 'demos/joint-' + mm + '-' + view + '.png';
  function show() {
    const {mm, contact, misses} = readings.find(row => row.mm === position.valueAsNumber);
    const view = find('[data-joint][aria-pressed=true]').dataset.joint;
    image.src = frame(mm, view);
    image.alt = descriptions[view] + ' at ' + mm + ' mm';
    position.setAttribute('aria-valuetext', mm + ' mm');
    find('#jointValue').value = mm + ' mm';
    find('#jointCount').textContent = fmt(contact.texels) + ' texels';
    find('#jointSpill').textContent = Object.keys(contact.byPart).filter(path => path !== 'Keeper/Lift/lift_piston').length;
    find('#jointMisses').textContent = fmt(misses);
  }
  // Only warm up the selected channel, and only when the visitor starts exploring it.
  function preload() {
    const view = find('[data-joint][aria-pressed=true]').dataset.joint;
    for (const {mm} of readings) {
      if (mm !== position.valueAsNumber) new Image().src = frame(mm, view);
    }
  }
  controls('[data-joint]', () => { show(); preload(); });
  position.addEventListener('input', show);
  position.addEventListener('focus', preload);
  position.addEventListener('pointerenter', preload);
  find('#jointCode').textContent = code;
  find('#copyJoint').onclick = () => copyCode(find('#copyJoint'), find('#jointCode'));
  show();
}
setupJoint(keeperJoint);

function setupShield({recipe, shifts, tones}) {
  const amount = find('#rustAmount');
  const color = find('#rustColor');
  const zoom = find('#shieldZoom');
  const canvas = find('#breakwater canvas');
  const download = find('#shieldRecipe');
  download.download = 'breakwater.json';
  const ctx = canvas.getContext('2d');
  const frames = new Map();
  let redraw;
  function scheduleDraw() {
    if (!redraw) redraw = requestAnimationFrame(draw);
  }
  function frame(level, tone) {
    const name = 'demos/breakwater-' + level * 20 + '-' + (level ? tone : 1) + '.webp';
    if (!frames.has(name)) {
      const image = new Image();
      image.onload = scheduleDraw;
      image.src = name;
      frames.set(name, image);
    }
    return frames.get(name);
  }
  // Blend at most four aligned Patina renders. Never read pixels, even on file://.
  function stops(value) {
    const low = Math.floor(value);
    const part = value - low;
    return part ? [[low, 1 - part], [low + 1, part]] : [[low, 1]];
  }
  function draw() {
    redraw = null;
    const samples = [];
    for (const [level, a] of stops(amount.valueAsNumber / 20)) {
      for (const [tone, b] of stops(color.valueAsNumber / 50)) {
        samples.push([frame(level, tone), a * b]);
      }
    }
    // Keep the previous view until all the frames for the latest input are ready.
    if (samples.some(([image]) => !image.complete || !image.naturalWidth)) return;
    let weight = 0;
    for (const [image, contribution] of samples) {
      weight += contribution;
      ctx.globalAlpha = contribution / weight;
      ctx.drawImage(image, 0, 0);
    }
  }
  function update() {
    const levels = stops(amount.valueAsNumber / 20);
    const palette = stops(color.valueAsNumber / 50);
    const shift = levels.reduce((sum, [i, w]) => sum + shifts[i] * w, 0);
    function pigment(name) {
      const channel = start => {
        const n = palette.reduce((sum, [i, w]) =>
          sum + parseInt(tones[i][name].slice(start, start + 2), 16) * w, 0);
        return Math.round(n).toString(16).padStart(2, '0');
      };
      return '#' + [1, 3, 5].map(channel).join('').toUpperCase();
    }
    const tint = pigment('old');
    const hue = ['Dark umber', 'Burnt umber', 'Red oxide', 'Copper', 'Golden ochre'][Math.round(color.valueAsNumber / 25)];
    find('output[for=rustAmount]').value = amount.value + '%';
    find('output[for=rustColor]').value = tint;
    amount.style.setProperty('--fill', amount.value + '%');
    color.style.setProperty('--tint', tint);
    amount.setAttribute('aria-valuetext', amount.value + '%');
    color.setAttribute('aria-valuetext', hue + ', ' + tint);
    canvas.setAttribute('aria-label', amount.valueAsNumber
      ? 'Breakwater shield with ' + hue.toLowerCase() + ' rust set to ' + amount.value + '%'
      : 'Breakwater shield with bare iron over painted oak');
    scheduleDraw();

    // Apply the same mask shifts and pigments to a portable recipe for rebaking.
    const custom = structuredClone(recipe);
    for (const mask of custom.masks) {
      if (mask.name === 'rust' || mask.name === 'ember')
        mask.mask_range = mask.mask_range.map(n => Number((n + shift).toFixed(5)));
    }
    const isRust = layer => Object.hasOwn(tones[0], layer.name);
    if (amount.valueAsNumber === 0) custom.layers = custom.layers.filter(layer => !isRust(layer));
    for (const layer of custom.layers.filter(isRust)) layer.color = pigment(layer.name);
    download.href = 'data:application/json;charset=utf-8,' +
      encodeURIComponent(JSON.stringify(custom, null, 2) + '\n');
  }
  function preload() {
    if (navigator.connection?.saveData) return;
    shifts.forEach((_, level) => tones.forEach((_, tone) => frame(level, tone)));
  }
  const panel = find('.rust-controls');
  panel.addEventListener('pointerenter', preload, {once:true});
  panel.addEventListener('focusin', preload, {once:true});
  panel.oninput = update;
  find('#rustReset').onclick = () => {
    amount.value = amount.defaultValue;
    color.value = color.defaultValue;
    update();
  };
  zoom.onclick = () => {
    zoom.setAttribute('aria-pressed', String(canvas.classList.toggle('detail')));
  };
  update();
}
setupShield(breakwater);

// Each demo keeps its own controls and selection when the visitor switches away.
controls('.demo-menu button', button => {
  const id = button.getAttribute('aria-controls');
  for (const demo of document.querySelectorAll('#demos figure')) {
    demo.hidden = demo.id !== id;
  }
  if (location.hash !== '#' + id) history.replaceState(null, '', '#' + id);
});
const keeper = find('#harbor-keeper img');
const keeperNote = find('#harbor-keeper p');
const shaded = {alt:keeper.alt, note:keeperNote.textContent};
controls('#harbor-keeper [data-frame]', button => {
  keeper.src = 'demos/' + button.dataset.frame + '.png';
  keeper.alt = button.dataset.note ? 'Harbor Keeper / ' + button.textContent : shaded.alt;
  keeperNote.textContent = button.dataset.note || shaded.note;
});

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
function showCommand() {
  const code = find('[data-code][aria-pressed=true]').dataset.code;
  const windows = find('#shell').value === 'windows';
  const directory = find('#install').value === 'build' ? 'build/patina/' : '';
  const path = windows ? directory.replaceAll('/', '\\') + 'patina.exe' : directory + 'patina';
  const server = '"$PWD' + (windows ? '\\' : '/') + path + '" mcp --root "$PWD"';
  const snippets = {
    codex: ['CODEX / USER CONFIG', 'codex mcp add patina -- ' + server + '\ncodex mcp get patina'],
    claude: ['CLAUDE CODE / THIS PROJECT ONLY',
      'claude mcp add --transport stdio --scope local patina -- ' + server + '\nclaude mcp get patina'],
    brief: ['PASTE INTO YOUR CONNECTED AGENT',
      'Use Patina MCP to inspect examples/peregrine.glb. Load examples/materials/peregrine.json at 512 resolution and show an inline low-iso preview comparing the source and chipped enamel. Report warnings without writing files.'],
    bake: ['USE A FRESH OUTPUT PATH', (windows ? '.\\' : './') + path +
      ' bake examples/peregrine.glb --recipe examples/rescue.json --resolution 2048 --mesh-maps --dds --out out/rescue'],
    agent: ['PASTE INTO A NEW WORKSPACE',
      'Clone https://github.com/rfdickerson/patina into a new folder. Follow the README for my OS to build Patina and run its tests. With Python 3.11 or newer, run register_mcp.py --check. If it passes, run register_mcp.py --install --client codex for Codex or register_mcp.py --install --client claude for Claude Code. Use only the current client. Tell me how to start a new session.']
  };
  find('#commandOptions').hidden = code === 'brief' || code === 'agent';
  const [hint, snippet] = snippets[code];
  find('#snippet').textContent = snippet;
  find('#hint').textContent = hint;
  find('#copy').textContent = 'Copy';
}
controls('[data-code]', showCommand);
find('#shell').onchange = showCommand;
find('#install').onchange = showCommand;
showCommand();
async function copyCode(button, source) {
  try {
    await navigator.clipboard.writeText(source.textContent);
    button.textContent = 'Copied';
  } catch {
    window.getSelection().selectAllChildren(source);
    button.textContent = 'Selected';
  }
}
find('#copy').onclick = () => copyCode(find('#copy'), find('#snippet'));
find('#copyBake').onclick = () => copyCode(find('#copyBake'), bakeSource);
find('#copyBrief').onclick = () => copyCode(find('#copyBrief'), find('#rescueBrief'));

// Keep each split on its own range input, including when a study is hidden.
function setupFieldNotes(recipes) {
  const stage = find('.field-stage');
  const code = find('#fieldCode');
  const source = find('#fieldSource');
  const save = find('#fieldSave');
  const copy = find('#fieldCopy');
  const dialog = find('#fieldDialog');
  const expand = find('#fieldExpand');
  const figures = stage.querySelectorAll('figure');
  for (const figure of figures) comparison('#' + figure.id + 'Viewer');

  function show(button) {
    const key = button.dataset.study;
    for (const figure of figures) figure.hidden = figure.id !== key;
    const text = recipes[key];
    const lines = text.trimEnd().split('\n');
    find('#fieldName').textContent = button.querySelector('span').firstChild.textContent +
      ' · ' + lines.length + ' lines';
    // CSS supplies the line numbers so selection and Copy preserve the original commands.
    source.replaceChildren(...lines.map(line => {
      const row = document.createElement('code');
      const verb = document.createElement('b');
      verb.textContent = line.split(' ', 1)[0];
      row.append(verb);
      // Show the actual pigment beside its value, without changing the recipe text.
      for (const token of line.slice(verb.textContent.length).split(/(#[\da-f]{6}|"[^"]*")/i)) {
        if (token.startsWith('#') || token.startsWith('"')) {
          const literal = document.createElement('span');
          literal.textContent = token;
          literal.className = 'literal';
          if (token.startsWith('#')) {
            literal.classList.add('ink');
            literal.style.setProperty('--ink', token);
          }
          row.append(literal);
        } else row.append(token);
      }
      row.append('\n');
      return row;
    }));
    source.scrollTop = 0;
    copy.textContent = 'Copy';
    save.download = key + '-finish.txt';
    save.href = 'data:text/plain;charset=utf-8,' + encodeURIComponent(text);
  }
  show(find('[data-study][aria-pressed=true]'));
  controls('[data-study]', button => {
    show(button);
    history.replaceState(null, '', '#' + button.dataset.study);
  });
  copy.onclick = () => copyCode(copy, source);
  let collapsedScroll = 0;
  function collapse() {
    dialog.close();
    stage.append(code);
    expand.textContent = 'Expand';
    source.scrollTop = collapsedScroll;
    expand.focus({preventScroll:true});
  }
  dialog.oncancel = collapse;
  expand.onclick = () => {
    if (dialog.open) return collapse();
    collapsedScroll = source.scrollTop;
    const position = collapsedScroll / source.scrollHeight;
    dialog.append(code);
    expand.textContent = 'Close';
    dialog.showModal();
    source.scrollTop = position * source.scrollHeight;
  };
}
setupFieldNotes(fieldRecipes);

// Each comparison freezes both layouts on the geometry returned by Meshy.
function setupUV() {
  const studies = {
    vera: {
      name:'Vera 66', model:'camera', report:veraUV,
      stretch:'Patina reduces stretch on the nameplate and the front corners. The lens rings still show narrow bands of distortion.',
      checker:'Follow the squares around each lens and across the side of the camera.'
    },
    linea: {
      name:'Linea', model:'typewriter', report:lineaUV,
      stretch:'Look around the typebars. Most of the hood turns teal with Patina, while a strip along the front still stretches.',
      checker:'Compare the squares on the page, then follow the grid across the curved hood.'
    },
    lido: {
      name:'Lido 125', model:'scooter', report:lidoUV,
      stretch:'Meshy keeps the leg shield and rear cowl closer to their original proportions. Patina reduces stretch on parts of the front tire.',
      checker:'Compare the nearly square checks on Meshy’s leg shield with the angled checks around the Lido logo on Patina’s.'
    }
  };
  const number = n => Number(n).toLocaleString('en-US');
  const coverage = m => (100 * (m.uvArea - m.overlapArea)).toFixed(2) + '%';
  const commands = find('#uvCommands').textContent;
  const views = {
    stretch: {
      label:'UV stretch',
      value:m => m.stretchOver125Pct.toFixed(2) + '% above 1.25×',
      note:s => 'The percentages show how much surface stretches beyond 1.25×. ' + s.stretch
    },
    atlas: {
      label:'UV map',
      value:m => coverage(m) + ' used',
      note:s => 'Each colored island is a flattened piece of the ' + s.model +
        '. Dark gaps include padding. Red marks triangles stretched beyond 1.5×.'
    },
    checker: {
      label:'UV checker',
      value:() => '64 × 64 grid',
      note:s => s.checker + ' Smaller squares mean more texture pixels per centimeter.'
    }
  };
  let selected, report, folder;
  const pair = find('.uv-views');
  function show(view) {
    const current = views[view];
    pair.classList.toggle('maps', view === 'atlas');
    for (const [key, id, label] of [['meshy','#uvMeshy','Meshy'], ['smart','#uvSmart','Patina']]) {
      const figure = find(id);
      const image = figure.querySelector('img');
      const link = figure.querySelector('a');
      const url = folder + key + '-' + view + '.webp';
      if (image.getAttribute('src') !== url) image.src = url;
      image.alt = label + ' ' + current.label + ' on the ' + selected.name + ' ' + selected.model;
      link.setAttribute('aria-label', 'Open full-size ' + image.alt);
      link.href = url;
      figure.querySelector('strong').textContent = current.value(report[key]);
    }
    find('#uvLegend').hidden = view === 'checker';
    find('#uvNote').textContent = current.note(selected);
  }
  function sample(size) {
    const before = report.meshy.missed[size];
    const after = report.smart.missed[size];
    const side = number(size);
    find('#meshyMissed').textContent = number(before);
    find('#smartMissed').textContent = number(after);
    const difference = before === after ? 'The same number of missed triangles' :
      (before ? (100 * Math.abs(before - after) / before).toFixed(1) + '%' : number(after)) +
      (after < before ? ' fewer' : ' more') + ' missed triangles with Patina';
    find('#uvSummary').textContent = report.sampling === 'diagnostic' ?
      'Raster diagnostic at ' + side + ' × ' + side + '. Both layouts used unchanged UVs.' :
      difference + ' at ' + side + ' × ' + side + '.';
  }
  function select(key) {
    selected = studies[key];
    report = selected.report;
    folder = 'demos/uv-study/' + (key === 'linea' ? '' : key + '/');
    const {meshy, smart, originalTriangles, uploadedTriangles} = report;
    const reduced = originalTriangles !== uploadedTriangles;
    find('#uvName').textContent = selected.name;
    find('#uvMesh').textContent = number(smart.triangles) + ' matched triangles' +
      (reduced ? ' · reduced test mesh' : '');
    find('#uvInput').textContent = reduced ?
      'For ' + selected.name + ', we reduced curve detail from ' + number(originalTriangles) +
      ' to ' + number(uploadedTriangles) + ' triangles before uploading. The showcase model retains every detail.' :
      'We uploaded the original ' + number(uploadedTriangles) + '-triangle ' + selected.name + ' mesh.';
    find('#uvGeometry').textContent = 'Meshy returned ' + number(smart.triangles) +
      ' triangles. We kept its UVs for one layout and ran ' + report.patina +
      ' on the returned geometry for the other. All ' + number(3 * smart.triangles) +
      ' triangle corners match. Both meshes have ' + number(smart.nonManifoldEdges) + ' non-manifold edges.';
    find('#uvPercentile').textContent = 'At the 95th percentile, stretch was ' +
      meshy.stretchP95.toFixed(2) + '× for Meshy and ' + smart.stretchP95.toFixed(2) + '× for Patina.';
    const diagnostic = report.sampling === 'diagnostic';
    find('#uvDiagnostic').hidden = !diagnostic;
    find('#uvDiagnostic span').textContent = diagnostic ?
      'Meshy’s layout contains ' + meshy.overlapPairs + ' overlapping UV triangle pairs. Strict validation stops there, so we measured pixel ownership directly for both layouts.' : '';
    find('#uvValidation').textContent = diagnostic ?
      'The overlaps add ' + (100 * meshy.overlapArea).toFixed(6) + '% of the atlas in duplicate area. ' +
      'The ZIP includes a read-only probe that runs Patina’s rasterizer without baking. The Patina layout passed strict validation and its counts matched the probe at every resolution.' :
      'Both maps passed Patina’s overlap check. We measured texel ownership with strict validation enabled on both frozen layouts.';
    find('#uvCommands').textContent = diagnostic ? 'python3 uv_metrics.py meshy-uv.glb smart-uv.glb --audit\npython3 uv_probe.py' : commands;
    find('#uv .uv-method').textContent = 'Patina unfolded ' + number(report.stripCharts) +
      ' strips along shared edges to limit stretch. It gave ' + number(report.boostedCharts) +
      ' islands extra space and shifted ' + number(report.alignedCharts) + ' to catch more pixel centers. ' +
      'Patina used ' + coverage(smart) + ' of the texture across ' + number(smart.charts) +
      ' islands. Meshy used ' + coverage(meshy) + ' across ' + number(meshy.charts) + ' islands.';
    const download = find('#uvDownload');
    download.href = folder + key + '-uv.zip';
    download.textContent = selected.name + ' layouts, results and measurement script (ZIP)';
    find('#uvFinished').href = '#' + key;
    find('#uvFinished').textContent = 'See the finished ' + selected.model;
    show(find('[data-uv-view][aria-pressed=true]').dataset.uvView);
    sample(find('[data-uv-grid][aria-pressed=true]').dataset.uvGrid);
  }
  controls('[data-uv-view]', button => show(button.dataset.uvView));
  controls('[data-uv-grid]', button => sample(button.dataset.uvGrid));
  controls('[data-uv-study]', button => {
    select(button.dataset.uvStudy);
    if (location.hash !== '#' + button.id) history.replaceState(null, '', '#' + button.id);
  });
  select(find('[data-uv-study][aria-pressed=true]').dataset.uvStudy);
}
setupUV();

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
  if (location.hash === '#bakeRecipe') find('#bakeRecipe').open = true;
  if (location.hash === '#comet') find('[data-key="comet"]').click();
  const demo = document.getElementById(location.hash.slice(1));
  if (demo?.matches('[data-uv-study]')) {
    demo.click();
    find('#uv').scrollIntoView();
  }
  if (demo?.matches('.field-stage figure')) {
    find('[data-study="' + demo.id + '"]').click();
    find('#field-notes').scrollIntoView();
  }
  if (demo?.matches('#demos figure') && demo.hidden) {
    find('.demo-menu [aria-controls="' + demo.id + '"]').click();
    demo.scrollIntoView();
  }
}
window.addEventListener('hashchange', revealExample);
revealExample();

// The agent replay is local and read-only. Every step uses the same capture as session.json.
function setupSession({calls}) {
  const steps = [...document.querySelectorAll('[data-step]')];
  const forStep = step => calls.filter(call => call.step === step);
  const [source] = forStep('brief');
  const [edit] = forStep('edit');
  const fit = forStep('inspect').find(call => call.name === 'eval');
  const [rejected, issues] = forStep('failure');
  const [repair] = forStep('repair');
  const [baked] = forStep('export');
  const part = 'Keeper/Engine/feed';
  const failed = issues.result.atlas.projection;
  const corrected = repair.result.atlas.projection;
  const feed = failed.byPart[part];
  const short = rejected.arguments.cage_m * 1000;
  const fixed = repair.arguments.cage_m * 1000;
  const scenes = {
    brief: {
      title: 'The rescue brief',
      note: '“Make Harbor Keeper a rescue robot. Give HK-08 safety orange paint and grimier boots. Keep the brass. Export a 2K asset under 25,000 triangles.”',
      output: [source.arguments.source, fmt(source.result.parts) + ' named parts',
        fmt(source.result.triangles) + ' triangles'],
      views: ['original', '08']
    },
    edit: {
      title: 'Repaint the hull',
      note: 'Codex edits the enamel, the grime layer and both ID decals by name. The brass fittings and glass keep their original finish.',
      output: [edit.arguments.code],
      views: ['original', 'orange'], selected: 1
    },
    inspect: {
      title: 'Check the markings',
      note: 'The rear vent covers the top of the 08. Codex shrinks the decal and moves it down, then checks the front plate.',
      output: [fit.arguments.code],
      views: ['tight', 'fitted', 'plate'], selected: 1
    },
    failure: {
      title: 'Patina rejects the bake',
      note: 'Codex tests a deliberately narrow ' + short + ' mm cage. The rays miss the hose ribs, so Patina blocks the export. Codex opens the issues view to see the misses in magenta.',
      output: [part, fmt(feed.missedTexels) + ' misses on the hose (' +
        (feed.missFraction * 100).toFixed(1) + '%)', fmt(failed.missedTexels) + ' misses overall'],
      views: ['misses', 'clear']
    },
    repair: {
      title: 'Extend the projection distance',
      note: 'All part names match, so Codex retries with a ' + fixed +
        ' mm cage and the same zero-miss limit. The shaded view shows the ribs baked onto the smooth hose.',
      output: ['cage_m = ' + repair.arguments.cage_m, 'max_projection_miss = ' + repair.arguments.max_projection_miss,
        fmt(corrected.hitTexels) + ' hits  /  ' + fmt(corrected.missedTexels) + ' misses'],
      views: ['misses', 'clear', 'hose'], selected: 1
    },
    export: {
      title: 'HK-08 is ready for import',
      note: 'Codex exports a static GLB with a 2K normal map and Godot mip filtering. The separate 16-bit displacement map works with either finish.',
      output: [baked.result.out + '/model.glb', fmt(baked.result.triangles) + ' triangles',
        fmt(baked.result.atlas.projection.missedTexels) + ' misses  /  ' + baked.result.lint.length + ' warnings'],
      views: ['original', '08'], selected: 1
    }
  };
  const frames = {
    original: ['HK-07', 'Original teal Harbor Keeper on the game mesh'],
    orange: ['New enamel', 'Safety orange enamel on the hull, arms and boots before projection'],
    tight: ['First pass', 'Top of the rear number obscured by the lowest vent slat'],
    fitted: ['Adjusted', 'Smaller 08 with clearance below the slat'],
    plate: ['Front plate', 'Brass hatch plate engraved HK-08'],
    misses: [short + ' mm cage', 'Missed projections in magenta on the hose, lens and shoulder'],
    clear: [fixed + ' mm cage', 'Same view with no missed projections'],
    hose: ['Shaded', 'Light catching the baked ribs on the feed hose'],
    '08': ['HK-08', 'Finished orange HK-08 with projected hose ribs and screw slots']
  };

  const play = find('#playSession');
  const previous = find('#prevStep');
  const next = find('#nextStep');
  const views = find('#sessionViews');
  const image = find('#sessionImage');
  const dialog = find('#sessionDialog');
  let index = 0;
  let timer;
  let frame = 0;
  function pause() {
    clearTimeout(timer);
    timer = undefined;
    play.querySelector('path').setAttribute('d', 'M1 0v14l12-7z');
    play.querySelector('span').textContent = index === steps.length - 1 ? 'Replay' : 'Play session';
  }
  function selectView(key) {
    for (const button of views.children) {
      button.setAttribute('aria-pressed', String(button.dataset.view === key));
    }
    image.alt = frames[key][1];
    const src = 'demos/hk-' + key + '.png';
    if (image.getAttribute('src') !== src) image.src = src;
  }
  function show(i) {
    index = i;
    frame = 0;
    const step = steps[i].dataset.step;
    const scene = scenes[step];
    steps.forEach((button, n) => button.setAttribute('aria-pressed', String(n === i)));
    find('.session-player').dataset.current = step;
    find('#sessionTool').textContent = forStep(step).map(call => call.name)
      .filter((name, n, names) => name !== names[n - 1]).join(' → ');
    find('#sessionTitle').textContent = scene.title;
    find('#sessionNote').textContent = scene.note;
    find('#sessionOutput').textContent = scene.output.join('\n');
    previous.disabled = !i;
    next.firstChild.textContent = i === steps.length - 1 ? 'Restart ' : 'Next ';
    views.replaceChildren(...scene.views.map(key => {
      const button = document.createElement('button');
      button.textContent = frames[key][0];
      button.dataset.view = key;
      button.onclick = () => { pause(); frame = 0; selectView(key); };
      return button;
    }));
    selectView(scene.views[scene.selected || 0]);
    pause();
  }
  function advance() {
    if (index === steps.length - 1) return;
    play.querySelector('path').setAttribute('d', 'M1 0h4v14H1zM8 0h4v14H8z');
    play.querySelector('span').textContent = 'Pause';
    const step = steps[index].dataset.step;
    // During playback show both sides of the decal adjustment and the repaired hose.
    const sequence = {inspect:['tight', 'fitted', 'plate'], repair:['clear', 'hose']}[step];
    if (sequence) selectView(sequence[frame]);
    timer = setTimeout(() => {
      if (sequence && frame + 1 < sequence.length) frame++;
      else show(index + 1);
      advance();
    }, sequence ? 3500 : 6500);
  }
  steps.forEach((button, i) => { button.onclick = () => show(i); });
  previous.onclick = () => show(index - 1);
  next.onclick = () => show((index + 1) % steps.length);
  play.onclick = () => {
    if (timer !== undefined) return pause();
    if (index === steps.length - 1) show(0);
    advance();
  };
  // Leave the other images on disk until the visitor chooses to run the replay.
  play.addEventListener('click', () => {
    if (navigator.connection?.saveData) return;
    for (const key of Object.keys(frames)) {
      const preload = new Image();
      preload.fetchPriority = 'low';
      preload.src = 'demos/hk-' + key + '.png';
    }
  }, {once:true});
  document.addEventListener('visibilitychange', () => { if (document.hidden) pause(); });
  find('#tryKeeper').ontoggle = pause;
  find('#viewCalls').onclick = () => {
    pause();
    find('#callsTitle').textContent = 'Patina MCP / ' + steps[index].textContent.trim();
    const log = find('#sessionLog');
    log.textContent = JSON.stringify(forStep(steps[index].dataset.step), null, 2);
    dialog.showModal();
    log.scrollTop = 0;
  };
  show(0);
}
setupSession(keeperSession);
