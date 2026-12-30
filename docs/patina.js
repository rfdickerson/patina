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
const fmt = n => n.toLocaleString('en-US');
async function copyCode(button, source) {
  try {
    await navigator.clipboard.writeText(source.textContent);
    button.textContent = 'Copied';
  } catch {
    window.getSelection().selectAllChildren(source);
    button.textContent = 'Selected';
  }
}
