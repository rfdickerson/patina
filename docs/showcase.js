const {viewer} = comparison('#viewer');
controls('[data-key]', button => {
  const key = button.dataset.key;
  const name = button.textContent.trim();
  const camera = key === 'vera';
  find('#assetName').textContent = name;
  find('#source').src = camera ? 'demos/field-notes/vera-clay.webp' : key + '-source.png';
  find('#finished').src = camera ? 'demos/field-notes/vera-pbr.webp' : key + '-finish.png';
  find('#source').alt = name + ' with source materials';
  find('#finished').alt = name + ' with Patina finish';
  viewer.classList.toggle('tall', key === 'rook');
  viewer.classList.toggle('camera', camera);
});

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
const keeper = find('#harbor-keeper .sample img');
const keeperNote = find('#harbor-keeper figcaption p');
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
function preloadLighting() {
  if (navigator.connection?.saveData) return;
  for (let degrees = 0; degrees < 360; degrees += Number(angle.step)) {
    const frame = new Image();
    frame.fetchPriority = 'low';
    frame.src = lightFrame(degrees);
  }
}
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
  const photo = find('#decals .sample img');
  photo.src = 'demos/' + ['panel', ...enabled.map(input => input.value)].join('-') + '.webp';
  photo.alt = enabled.length ? 'Service panel with ' + enabled.map(input => input.labels[0].textContent).join(', ')
                            : 'Service panel without markings';
};
markings.onchange();
const printStudy = comparison('#printViewer');
function showPrint() {
  const detail = find('[data-print][aria-pressed=true]').dataset.print;
  const mode = detail === 'vent' ? find('[data-vent][aria-pressed=true]').dataset.vent : 'wear';
  find('#ventModes').hidden = detail !== 'vent';
  find('#ventAO').hidden = mode !== 'map';
  printStudy.viewer.hidden = mode === 'map';
  if (mode === 'map') return;
  const shadow = mode === 'shadow';
  const label = {badge: 'Peregrine badge', id: 'Number 07 stencil', vent: 'Raised vent'}[detail];
  const [right, left] = printStudy.viewer.querySelectorAll('img');
  right.src = 'demos/print-' + detail + '-aged.webp';
  left.src = 'demos/print-' + detail + (shadow ? '-no-ao.webp' : '-fresh.webp');
  right.alt = label + (shadow ? ' with relief occlusion' : ' with chipped paint and dirt streaks');
  left.alt = label + (shadow ? ' without relief occlusion' : ' before weathering');
  printStudy.leftTag.textContent = shadow ? 'AO off' : 'Fresh';
  printStudy.rightTag.textContent = shadow ? 'AO on' : 'Weathered';
  printStudy.slider.setAttribute('aria-label', shadow ? 'Compare vent relief with and without ambient occlusion'
                                                      : 'Compare fresh and weathered finishes');
  printStudy.update();
}
controls('[data-print]', showPrint);
controls('[data-vent]', showPrint);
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
find('#copyInstall').onclick = () => copyCode(find('#copyInstall span'), find('#installPrompt'));

angle.addEventListener('focus', preloadLighting, {once:true});
const shieldObserver = new IntersectionObserver(entries => {
  if (entries.some(entry => entry.isIntersecting)) {
    setupShield(breakwater);
    shieldObserver.disconnect();
  }
}, {rootMargin:'350px'});
shieldObserver.observe(find('#breakwater'));
