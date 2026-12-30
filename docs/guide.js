// All frames come from the same camera in scripts/render_demos.py.
const bake = comparison('#bakeViewer');
const bakeViews = {
  mapped: ['flat', 'after', 'Map off', 'Map on', find('#bakeNote').textContent],
  mesh: ['high-wire', 'game-wire', 'High poly', 'Game mesh',
    'Compare the triangles around the brass rim. Sculta uses fewer segments and removes the slots from the game mesh.'],
  shaded: ['high', 'game', 'High poly', 'Baked game mesh',
    'Both meshes use the same finish and lighting. Look along the curved rim for changes in the silhouette.'],
  normal: ['game', 'port-normal', 'Baked game mesh', 'Normal map',
    'The normal map combines the shape of the high-poly parts with rain and chipped paint from the finish recipe.'],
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
find('#highCount').textContent = fmt(keeperBake.high);
find('#gameCount').textContent = fmt(keeperBake.low);
find('#missCount').textContent = fmt(keeperBake.misses);
function setupJoint({readings}) {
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
  show();
}
setupJoint(keeperJoint);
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
      ' bake examples/peregrine.glb --recipe examples/rescue.json --resolution 2048 --mesh-maps --dds --out out/rescue']
  };
  find('#commandOptions').hidden = code === 'brief';
  const [hint, snippet] = snippets[code];
  find('#snippet').textContent = snippet;
  find('#hint').textContent = hint;
  find('#copy').textContent = 'Copy';
}
controls('[data-code]', showCommand);
find('#exportCommand').onclick = () => find('[data-code="bake"]').click();
find('#shell').onchange = showCommand;
find('#install').onchange = showCommand;
showCommand();
find('#copy').onclick = () => copyCode(find('#copy'), find('#snippet'));

function setupFieldNotes(recipes) {
  const stage = find('.field-stage');
  const source = find('#fieldSource');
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
  }
  show(find('[data-study][aria-pressed=true]'));
  controls('[data-study]', button => {
    show(button);
    history.replaceState(null, '', '#' + button.dataset.study);
  });
  copy.onclick = () => copyCode(copy, source);
  expand.onclick = () => dialog.showModal();
  find('#fieldClose').onclick = () => dialog.close();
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
  function select(key) {
    selected = studies[key];
    report = selected.report;
    folder = 'demos/uv-study/' + (key === 'linea' ? '' : key + '/');
    find('#uvName').textContent = selected.name;
    find('#uvMesh').textContent = number(report.smart.triangles) + ' triangles';
    const stages = find('.uv-strip').querySelectorAll('img');
    stages[0].src = folder + 'smart-checker.webp';
    stages[1].src = folder + 'smart-atlas.webp';
    stages[2].src = 'demos/field-notes/' + key + '-pbr.webp';
    ['Checker grid', 'Packed UV islands', 'Finished model'].forEach((label, i) => {
      stages[i].alt = selected.name + ' / ' + label;
    });
    show(find('[data-uv-view][aria-pressed=true]').dataset.uvView);
  }
  controls('[data-uv-view]', button => show(button.dataset.uvView));
  controls('[data-uv-study]', button => {
    select(button.dataset.uvStudy);
    if (location.hash !== '#' + button.id) history.replaceState(null, '', '#' + button.id);
  });
  select(find('[data-uv-study][aria-pressed=true]').dataset.uvStudy);
}
setupUV();
function revealExample() {
  const demo = document.getElementById(location.hash.slice(1));
  if (demo?.matches('[data-uv-study]')) {
    demo.click();
    find('#uv').scrollIntoView();
  }
  if (demo?.matches('.field-stage figure')) {
    find('[data-study="' + demo.id + '"]').click();
    find('#field-notes').scrollIntoView();
  }
}
window.addEventListener('hashchange', revealExample);
revealExample();
