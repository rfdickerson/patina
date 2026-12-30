(() => {
  const stage = document.querySelector('#brassStage');
  const poster = stage.querySelector('img');
  const status = document.querySelector('#brassStatus');
  const caption = status.textContent;
  const reset = document.querySelector('#brassReset');
  const root = new URL('.', document.currentScript.src);
  let active = 'finish', pending;

  // Local files cannot use module imports or fetch adjacent GLBs. Load the
  // classic Three.js bundle and compressed preview only when requested.
  function script(file) {
    return new Promise((resolve, reject) => {
      const tag = document.createElement('script');
      tag.src = new URL(file, root);
      tag.onload = resolve;
      tag.onerror = () => reject(new Error('Could not load ' + file));
      document.head.append(tag);
    });
  }

  async function unpack(encoded) {
    const bytes = Uint8Array.from(atob(encoded), c => c.charCodeAt(0));
    const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'));
    return new Response(stream).arrayBuffer();
  }

  // Six columns of four rows, captured at 15° intervals from the same scene.
  async function turntable() {
    const sheet = new Image();
    sheet.src = new URL('spin.webp', root);
    await sheet.decode();
    const view = document.createElement('div');
    view.className = 'turntable';
    view.style.backgroundImage = `url("${sheet.src}")`;
    view.tabIndex = 0;
    view.setAttribute('role', 'slider');
    view.setAttribute('aria-label', 'Helmet rotation');
    view.setAttribute('aria-valuemin', '0');
    view.setAttribute('aria-valuemax', '345');
    let frame;
    function rotate(index) {
      frame = (index % 24 + 24) % 24;
      view.style.backgroundPosition = `${frame % 6 * 20}% ${Math.floor(frame / 6) * 100 / 3}%`;
      view.setAttribute('aria-valuenow', frame * 15);
      view.setAttribute('aria-valuetext', frame * 15 + ' degrees');
    }
    view.onpointerdown = event => {
      if (!event.isPrimary || event.button !== 0) return;
      view.setPointerCapture(event.pointerId);
      const start = frame;
      view.onpointermove = move => {
        if (move.pointerId === event.pointerId)
          rotate(start + Math.round((event.clientX - move.clientX) * 24 / view.clientWidth));
      };
    };
    view.onlostpointercapture = () => { view.onpointermove = null; };
    view.onkeydown = event => {
      const keys = {ArrowLeft:frame-1, ArrowRight:frame+1, ArrowDown:frame-1, ArrowUp:frame+1, Home:0, End:23};
      if (Object.hasOwn(keys, event.key)) {
        event.preventDefault();
        rotate(keys[event.key]);
      }
    };
    reset.onclick = () => rotate(0);
    rotate(0);
    return view;
  }

  async function load() {
    const canvas = document.createElement('canvas');
    const context = canvas.getContext('webgl2', {antialias:true, alpha:true});
    if (!context || !window.DecompressionStream) throw new Error('WebGL2 or gzip decoding unavailable');
    await Promise.all([script('three.js'), script('model.js')]);
    const T = window.BrassThree;
    const [mesh, lighting] = await Promise.all(window.brassAssets.map(unpack));
    delete window.brassAssets;
    const {scene: model} = await new T.GLTFLoader().parseAsync(mesh, '');
    const url = URL.createObjectURL(new Blob([lighting]));
    let studio;
    try {
      studio = await new T.HDRLoader().loadAsync(url);
    } finally {
      URL.revokeObjectURL(url);
    }
    const renderer = new T.WebGLRenderer({canvas, context, antialias:true, alpha:true});
    renderer.toneMapping = T.ACESFilmicToneMapping;
    const bounds = new T.Box3().setFromObject(model);
    const scene = new T.Scene();
    scene.add(model);
    model.position.sub(bounds.getCenter(new T.Vector3()));
    const size = bounds.getSize(new T.Vector3()).length();
    const camera = new T.PerspectiveCamera(33, 1, size / 100, size * 10);
    camera.position.set(-.72, .26, -1.12).multiplyScalar(size);
    const pmrem = new T.PMREMGenerator(renderer);
    scene.environment = pmrem.fromEquirectangular(studio).texture;
    pmrem.dispose();
    studio.dispose();
    const orbit = new T.OrbitControls(camera, canvas);
    orbit.minDistance = size * .45;
    orbit.maxDistance = size * 2;
    orbit.enablePan = false;
    orbit.saveState();
    reset.onclick = () => orbit.reset();
    const draw = () => renderer.render(scene, camera);
    orbit.addEventListener('change', draw);
    const resize = () => {
      const px = Math.min(1600, Math.round(stage.clientWidth * devicePixelRatio));
      if (px) {
        renderer.setSize(px, px, false);
        draw();
      }
    };
    resize();
    new ResizeObserver(resize).observe(stage);
    canvas.setAttribute('aria-label', 'Interactive brass diving helmet');
    return canvas;
  }

  controls('[data-helmet]', async button => {
    active = button.dataset.helmet;
    reset.hidden = true;
    stage.classList.toggle('mask', active === 'seat');
    if (active !== 'orbit') {
      stage.replaceChildren(poster);
      status.textContent = active === 'seat' ?
        'Orange marks the brass within 10.5 mm of a fastener. The mask fades with distance.' : caption;
      return;
    }
    status.textContent = 'Loading the 3D helmet…';
    try {
      const view = await (pending ??= load().catch(error => {
        console.warn('Switching to the rendered turntable.', error);
        return turntable();
      }));
      if (active !== 'orbit') return;
      stage.replaceChildren(view);
      reset.hidden = false;
      status.textContent = view.tagName === 'CANVAS' ?
        'Drag to turn. Scroll or pinch to zoom.' :
        'Rendered turntable. Drag or use the arrow keys to rotate.';
    } catch (error) {
      pending = null;
      if (active === 'orbit') {
        document.querySelector('[data-helmet="finish"]').click();
        status.textContent = 'Could not load the interactive preview. Try again or download the helmet GLB.';
      }
      console.error(error);
    }
  });
})();
