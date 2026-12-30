const find = selector => document.querySelector(selector);
function controls(selector, update) {
  const buttons = document.querySelectorAll(selector);
  for (const button of buttons) button.onclick = () => {
    for (const other of buttons) other.setAttribute('aria-pressed', String(button === other));
    update(button);
  };
}
const slider = find('#viewer input');
slider.oninput = () => {
  find('#viewer').style.setProperty('--x', slider.value + '%');
  slider.setAttribute('aria-valuetext', slider.value + '% source');
};
slider.oninput();
const names = {peregrine:'PEREGRINE', relay:'NORTHLINE 04', rook:'ROOK 12'};
controls('[data-key]', button => {
  const key = button.dataset.key;
  find('#assetName').textContent = names[key];
  for (const [id, type] of [['source','source'],['finished','finish']]) {
    const image = find('#'+id);
    image.src = key + '-' + type + '.png';
    image.alt = names[key] + ' ' + type;
  }
  find('#viewer').classList.toggle('tall', key !== 'peregrine');
});
controls('[data-img]', button => {
  find('#mask').src = button.dataset.img + '.png';
  find('#mask').alt = button.textContent;
  find('#maskName').textContent = button.textContent;
});
const snippets = {
  agent:find('#snippet').textContent,
  linux:'./build/patina/patina bake examples/relay.glb --recipe examples/relay.json --mesh-maps --dds --out out/relay',
  windows:String.raw`.\build\patina\patina.exe bake examples\relay.glb --recipe examples\relay.json --mesh-maps --dds --out out\relay`,
  brief:'Use Patina MCP to inspect examples/relay.glb. Load examples/relay.json and preview the exposed mask. Checkpoint the finish. Change the orange panels to teal (#18D3CD) and raise the dirt line (ground mask_range=[3,0.22]). Keep the lettering. Compare the shaded previews, then check lint. Bake into a fresh folder with mesh_maps and dds enabled. Report the GLB path and warnings.'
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

const stages = {
  source: ['Source model', 'Start with the bare station. The agent inspects its parts and finds the shell, safety panels and sign.'],
  exposed: ['Exposed steel', 'The agent previews the exposed mask. Bright specks mark where chipped paint will reveal steel on the shell.'],
  finish: ['First finish', find('#stageText').textContent],
  revised: ['Revised finish', '“Switch the safety panels to teal. Take the dirt higher up the walls. Keep the lettering.” The agent changes two recipe entries and bakes a new GLB.']
};
const steps = [...document.querySelectorAll('[data-step]')];
const play = find('#play');
let timer;
function stopPlayback() {
  clearTimeout(timer);
  timer = null;
  play.textContent = 'Play walkthrough';
}
function showStep(button) {
  const key = button.dataset.step;
  for (const step of steps) step.setAttribute('aria-pressed', String(step === button));
  find('#stage').src = 'relay-' + key + '.png';
  find('#stage').alt = 'Northline 04 / ' + stages[key][0];
  find('#stageTitle').textContent = stages[key][0];
  find('#stageText').textContent = stages[key][1];
}
for (const step of steps) step.onclick = () => {
  stopPlayback();
  showStep(step);
};
play.onclick = () => {
  if (timer) return stopPlayback();
  play.textContent = 'Stop walkthrough';
  let index = 0;
  function advance() {
    showStep(steps[index++]);
    if (index === steps.length) stopPlayback();
    else timer = setTimeout(advance, 4200);
  }
  advance();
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
function revealRecipe() {
  if (location.hash === '#replay') find('#replay').open = true;
}
window.addEventListener('hashchange', revealRecipe);
revealRecipe();
