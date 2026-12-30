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
const names = {peregrine:'01 / PEREGRINE', relay:'02 / NORTHLINE 04', rook:'03 / ROOK 12'};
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
  linux:find('#snippet').textContent,
  windows:String.raw`.\build\patina\patina.exe bake examples\relay.glb --recipe examples\relay.json --mesh-maps --dds --out out\relay`,
  agent:'Use Patina MCP to inspect examples/relay.glb. Load examples/relay.json and preview the exposed mask. Check the shaded model and lint. Bake into a fresh folder with mesh_maps and dds enabled. Report the GLB path and warnings.'
};
controls('[data-code]', button => {
  find('#snippet').textContent = snippets[button.dataset.code];
  find('#hint').textContent = button.dataset.code === 'agent' ? 'CONNECT PATINA MCP FIRST' : 'USE A FRESH OUTPUT PATH';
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
