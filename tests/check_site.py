"""Check the offline demo, its links, dynamic asset paths and measured benchmark rows."""
from hashlib import sha256
from html.parser import HTMLParser
from itertools import combinations, product
import json
from pathlib import Path
import re
from statistics import median
import struct
from tempfile import TemporaryDirectory
from urllib.parse import unquote, urlsplit
from zipfile import ZipFile

from check_glb import Glb

docs = Path(__file__).resolve().parents[1] / 'docs'


class Page(HTMLParser):
    def __init__(self, name):
        super().__init__()
        self.name = name
        self.html = (docs / name).read_text(encoding='utf-8')
        self.files = set()
        self.references = set()
        self.targets = set()
        self.ids = set()
        self.markings = []
        self.comparisons = {}
        self.channels = []
        self.bake_views = []
        self.joint_views = []
        self.joint_positions = []
        self.rust_controls = {}
        self.steps = []
        self.workflows = []
        self.snippets = {}
        self.snippet = None
        self.options = {}
        self.select = None
        self.downloads = set()
        self.studies = []
        self.splits = set()
        self.uv_studies = []
        self.uv_views = []
        self.rows = []
        self.cell = None
        self.feed(self.html)
        self.close()

    def handle_starttag(self, tag, attrs):
        fields = dict(attrs)
        if 'id' in fields:
            assert fields['id'] and fields['id'] not in self.ids, (self.name, fields['id'])
            self.ids.add(fields['id'])
        for attr in ('src', 'href'):
            if attr not in fields:
                continue
            url = urlsplit(fields[attr])
            if tag == 'a' and url.scheme == 'https' and url.netloc:
                continue
            # Opening the package from disk must not depend on a host or an absolute path.
            assert not url.scheme and not url.netloc, (self.name, fields[attr])
            path = Path(unquote(url.path)) if url.path else Path(self.name)
            assert not path.anchor and '..' not in path.parts, (self.name, fields[attr])
            if url.path:
                self.files.add(path.as_posix())
            if url.fragment:
                self.references.add((path.as_posix(), unquote(url.fragment)))
        # Controls and their labels must share a page, even when IDs recur.
        for attr in ('aria-controls', 'aria-labelledby', 'aria-describedby', 'for', 'data-copy'):
            if attr in fields:
                self.references.update((self.name, ref) for ref in fields[attr].split())
        if 'data-key' in fields:
            key = fields['data-key']
            pair = ('demos/field-notes/vera-clay.webp', 'demos/field-notes/vera-pbr.webp') if key == 'vera' else (
                f'{key}-source.png', f'{key}-finish.png')
            self.comparisons[key] = pair
            self.files.update(pair)
        if 'download' in fields:
            self.downloads.add(fields['href'])
        if tag == 'button' and 'data-study' in fields:
            assert {fields['data-study'], 'fieldCode'} <= set(fields['aria-controls'].split())
            self.studies.append(fields['data-study'])
        if tag == 'button' and 'data-uv-study' in fields:
            assert fields['id'] == 'uv-' + fields['data-uv-study']
            self.uv_studies.append(fields['data-uv-study'])
        if tag == 'button' and 'data-uv-view' in fields:
            self.uv_views.append(fields['data-uv-view'])
        if tag == 'button' and 'data-uv-grid' in fields:
            self.uv_grids.append(fields['data-uv-grid'])
        if tag == 'input' and fields.get('id', '').endswith('Split'):
            assert fields['type'] == 'range' and (fields['min'], fields['max']) == ('0', '100')
            assert 0 < int(fields['value']) < 100
            self.splits.add(fields['id'])
        if 'data-look' in fields:
            self.files.update('rook-' + fields['data-look'] + ext for ext in ('.png', '.txt'))
        if 'data-img' in fields:
            self.files.add(fields['data-img'] + '.png')
        if 'data-frame' in fields:
            self.channels.append(fields['data-frame'])
            self.files.add(f"demos/{fields['data-frame']}.png")
        if 'data-bake' in fields:
            self.bake_views.append(fields['data-bake'])
        if 'data-joint' in fields:
            self.joint_views.append(fields['data-joint'])
        if fields.get('id') == 'jointPosition':
            start, stop, step = (int(fields[key]) for key in ('min', 'max', 'step'))
            assert fields['type'] == 'range' and fields['value'] == '321'
            self.joint_positions = list(range(start, stop + 1, step))
        if tag == 'button' and 'data-step' in fields:
            self.steps.append(fields['data-step'])
        if 'data-code' in fields:
            assert tag == 'button'
            assert fields['aria-pressed'] == ('true' if fields['data-code'] == 'codex' else 'false')
            self.workflows.append(fields['data-code'])
        if fields.get('id') in ('installPrompt', 'relayPipeline'):
            self.snippet = fields['id'], tag
            self.snippets[fields['id']] = ''
        if tag == 'select':
            self.select = fields['id']
            self.options[self.select] = []
        if tag == 'option' and self.select:
            self.options[self.select].append(fields['value'])
        if fields.get('id') == 'angle':
            start, stop, step = (int(fields[key]) for key in ('min', 'max', 'step'))
            assert start == 0 and stop == 360 and stop % step == 0
            for angle in range(start, stop, step):
                self.files.add(f'demos/hangar-{angle}.webp')
        if fields.get('id') in ('rustAmount', 'rustColor'):
            assert fields['type'] == 'range'
            self.rust_controls[fields['id']] = tuple(int(fields[k]) for k in ('min', 'value', 'max'))
        if fields.get('name') == 'marking':
            self.markings.append(fields['value'])
        if tag == 'tr':
            self.rows.append([])
        if tag in ('td', 'th'):
            self.cell = ''

    def handle_data(self, data):
        if self.cell is not None:
            self.cell += data
        if self.snippet:
            self.snippets[self.snippet[0]] += data

    def handle_endtag(self, tag):
        if self.snippet and tag == self.snippet[1]:
            self.snippet = None
        if tag == 'select':
            self.select = None
        if tag in ('td', 'th'):
            self.rows[-1].append(self.cell.strip())
            self.cell = None


home = Page('index.html')
pages = {home.name: home}
for target, fragment in home.references:
    assert target == home.name and fragment in home.ids, f'{target}#{fragment}'
    home.targets.add(fragment)
assert {'patina.js', 'patina.css', 'showcase.js', 'showcase.css', 'guide.js', 'guide.css'} <= home.files
assert 'demoViewer' not in home.html and 'comet' not in home.html.lower()
assert {'studio', 'start', 'copyInstall', 'demos', 'finishes', 'cli', 'breakwater',
        'harbor-keeper', 'lighting', 'decals', 'bake', 'field-notes', 'uv', 'joint', 'normals',
        'masks', 'benchmarks'} <= home.ids
assert {'workflow', 'playSession', 'watch', 'run', 'presets', 'uvMethod', 'bakeRecipe', 'light'}.isdisjoint(home.ids)
assert re.findall(r'<section [^>]*?id="([^"]+)"', home.html)[:4] == ['studio', 'start', 'finishes', 'field-notes']
assert {'demos/falcon.png', 'demos/hatch.png', 'demos/keeper-flat.png'} <= home.files
assert home.downloads == {'rook-industrial.txt', 'demos/harbor-keeper.glb',
                          'demos/abyssal/expedition.json', 'demos/abyssal/helmet.sculta',
                          'demos/abyssal/helmet.glb'}
assert {'abyssal', 'brassStatus', 'brassReset', 'brassStage'} <= home.ids
looks = re.findall(r'data-look="([^"]+)"', home.html)
assert len(set(looks)) == 6
for look in looks:
    recipe = (docs / f'rook-{look}.txt').read_text(encoding='utf-8')
    assert 'resolution=4096' in recipe.splitlines()[0].split(), look
    with (docs / f'rook-{look}.png').open('rb') as preview:
        assert struct.unpack_from('>II', preview.read(24), 16) == (1800, 1800), look

assert re.findall(r'data-helmet="(.*?)"', home.html) == ['finish', 'seat', 'orbit']
helmet = docs / 'demos/abyssal'
for asset in ('three.js', 'model.js', 'spin.webp', 'seat.webp', 'finish.webp', 'studio.hdr', 'viewer.js'):
    assert (helmet / asset).stat().st_size > 0
assert (helmet / 'helmet.glb').read_bytes()[:4] == b'glTF'
recipe = json.loads((helmet / 'expedition.json').read_text())
assert recipe['layers'][0]['scoring'] > 0 and recipe['layers'][0]['hammer_m'] > 0
seat = next(m for m in recipe['masks'] if m['name'] == 'seat')
assert seat['op'] == 'proximity' and seat['near_fastener'] and not seat['select']['fastener']
assert seat['mask_range'] == [0.0105, 0.0006]
with ZipFile(docs / 'demos/service-panel.zip') as archive:
    for name in ('service-panel.glb', 'service-panel.json', 'falcon.png', 'hatch.png'):
        assert archive.read(name) == (docs.parent / 'examples' / name).read_bytes()
        if name.endswith('.png'):
            assert archive.read(name) == (docs / 'demos' / name).read_bytes()

# The packaged guides and examples link directly into individual demos.
for document in [*docs.parent.glob('*.md'), *(docs.parent / 'examples').rglob('*.md')]:
    markdown = document.read_text(encoding='utf-8')
    markdown = markdown.replace('](https://rfdickerson.github.io/patina/#', '](docs/index.html#')
    for link in re.findall(r'\]\(((?:\.\./)*docs/[^)#]+\.html#[^)]+)\)', markdown):
        path, fragment = link.split('#', 1)
        target = (document.parent / path).resolve().relative_to(docs).as_posix()
        assert target in pages and fragment in pages[target].ids, (document, link)

version = json.loads((docs.parent / 'vcpkg.json').read_bytes())['version']
assert all(f'V{version}' in page.html for page in pages.values())
assert (docs.parent / 'README.md').read_text(encoding='utf-8').startswith(f'# Patina {version}\n')
for notice in ('LICENSE', 'ASSETS.md'):
    assert f'https://github.com/rfdickerson/patina/blob/HEAD/{notice}"' in home.html
    assert (docs.parent / notice).is_file()
assert 'href="#field-notes">PBR</a>' in home.html
prompt = home.snippets['installPrompt'].strip()
assert prompt in (docs.parent / 'README.md').read_text(encoding='utf-8')
assert len(prompt.split()) <= 22 and 'docs/agent-setup.md' in prompt and 'rfdickerson/patina' in prompt
setup = (docs / 'agent-setup.md').read_text(encoding='utf-8')
assert 'https://raw.githubusercontent.com/rfdickerson/patina/main/docs/agent-setup.md' in prompt
assert 'https://github.com/rfdickerson/patina/releases/latest' in home.html
assert 'actions/runs/' not in setup and 'private repository' not in home.html.lower()
for term in ('repos/rfdickerson/patina/releases/latest', '-Linux-runtime.zip', '-win64-runtime.zip', 'SHA-256',
             'RUNTIME.md', '--check', '--install', '--root', '--client codex', '--client claude'):
    assert term in setup
assert (docs.parent / 'register_mcp.py').is_file()
assert {'start', 'snippet', 'copy', 'hint', 'commandOptions'} <= home.ids
assert home.workflows == ['codex', 'claude', 'brief', 'bake']
assert home.options['shell'] == ['linux', 'windows']
assert home.options['install'] == ['build', 'zip']
script = (docs / 'guide.js').read_text(encoding='utf-8')
for client, add in [('codex', 'codex mcp add patina -- '),
                    ('claude', 'claude mcp add --transport stdio --scope local patina -- ')]:
    assert add in script and f'{client} mcp get patina' in script
assert 'mcp --root "$PWD"' in script
for example in ('examples/peregrine.glb', 'examples/materials/peregrine.json', 'examples/rescue.json'):
    assert example in script and (docs.parent / example).is_file(), example
assert set(home.comparisons) == {'peregrine', 'rook', 'vera'}

# Keep checking the standalone material archive distributed with the examples.
models = ['rook', 'peregrine']
presets = {
    'chipped_enamel', 'salt_stained_paint', 'rusted_iron', 'aged_brass',
    'greased_steel', 'brushed_steel', 'oxidized_aluminum', 'heat_tinted_titanium',
    'weathered_wood', 'worn_leather', 'carbon_fiber', 'muddy_rubber',
}
frames = set()
for model, preset in product(models, presets):
    stem = f'demos/{model}-{preset}'
    home.files.update([stem + '.webp', stem + '.json'])
    frames.add((docs / (stem + '.webp')).read_bytes())
    expected = json.loads((docs.parent / f'examples/materials/{model}.json').read_bytes())
    shell = next(layer for layer in expected['layers'] if layer['name'] == 'shell')
    if preset != 'chipped_enamel':
        shell.update(preset=preset)
        del shell['color']
    if preset == 'heat_tinted_titanium':
        shell['axis'] = 'y'
    assert json.loads((docs / (stem + '.json')).read_bytes()) == expected, stem
assert len(frames) == len(presets) * len(models)
with ZipFile(docs / 'demos/smart-materials.zip') as archive:
    library = json.loads(archive.read('presets.json'))
    assert set(library) == set(presets)
    data = (docs / 'demos/shell-inputs.js').read_text()
    assert json.loads(data.removeprefix('const shellInputs = ').strip().removesuffix(';')) == {
        key: [p['roughness'], p['metallic']] for key, p in library.items()}
    for name in ('materials/README.md', 'rook-12/rook-12.sculta', 'peregrine.glb'):
        assert archive.read(Path(name).name) == (docs.parent / 'examples' / name).read_bytes()
    for model, preset in product(models, presets):
        name = f'{model}-{preset}.json'
        assert archive.read(name) == (docs / 'demos' / name).read_bytes()

# Field Notes pairs each greyscale mesh with its PBR render and the commands used for that bake.
assert 'demos/field-notes/recipes.js' in home.files
data = (docs / 'demos/field-notes/recipes.js').read_text(encoding='utf-8')
recipes = json.loads(data.removeprefix('const fieldRecipes = ').strip().removesuffix(';'))
studies = {'vera': ('camera', 2048), 'linea': ('typewriter', 3072), 'lido': ('scooter', 4096)}
assert home.studies == list(studies) and recipes.keys() == studies.keys()
assert home.splits == {key + 'Split' for key in studies}
plates = set()
for key, (asset, resolution) in studies.items():
    stem = f'demos/field-notes/{key}'
    source = docs.parent / 'examples/field-notes' / asset
    for stage in ('clay', 'pbr'):
        path = f'{stem}-{stage}.webp'
        assert path in home.files, path
        plate = (docs / path).read_bytes()
        # The stripped, lossy WebPs store width and height in the VP8 keyframe header.
        assert plate[8:16] == b'WEBPVP8 ' and struct.unpack_from('<HH', plate, 26) == (1400, 1120), path
        plates.add(plate)
    with ZipFile(docs / (stem + '.zip')) as archive:
        mesh = f'{key.capitalize()}-mesh.glb'
        assert archive.read(mesh)[:4] == b'glTF'
        assert archive.read(f'{asset}.sculta') == (source / f'{asset}.sculta').read_bytes()
        assert archive.read('finish.txt') == recipes[key].encode() == (source / 'finish.txt').read_bytes()
        assert json.loads(archive.read('finish.json'))['resolution'] == resolution
        assert archive.read('bake.txt').decode().strip() == f'patina bake {mesh} --recipe finish.json --out baked'
    model = Glb(docs / (stem + '.glb'))
    assert len(model.doc['images']) == 3
    for material in model.doc['materials']:
        pbr = material['pbrMetallicRoughness']
        maps = (pbr['baseColorTexture'], pbr['metallicRoughnessTexture'], material['normalTexture'])
        assert {model.doc['textures'][m['index']]['source'] for m in maps} == {0, 1, 2}
    for image in model.doc['images']:
        png = model.view(image['bufferView'])
        assert image['mimeType'] == 'image/png' and struct.unpack_from('>II', png, 16) == (2048, 2048)
assert len(plates) == 6

# Meshy may change the triangle count. Compare both layouts on its returned geometry.
def triangle_count(model):
    doc = model.doc
    return sum(doc['accessors'][p['indices']]['count'] // 3
               for node in doc['nodes'] if 'mesh' in node
               for p in doc['meshes'][node['mesh']]['primitives'])


assert 'uv' in home.targets and sorted(home.uv_studies) == sorted(studies)
assert sorted(home.uv_views) == ['atlas', 'checker', 'stretch']
grids = ['1024', '2048', '3072', '4096']
views = set()
for study in home.uv_studies:
    folder = 'demos/uv-study' if study == 'linea' else f'demos/uv-study/{study}'
    assert f'{folder}/results.js' in home.files
    data = (docs / folder / 'results.js').read_text(encoding='utf-8')
    uv = json.loads(data.removeprefix(f'const {study}UV = ').strip().removesuffix(';'))
    assert (uv['resolution'], uv['padding']) == (3072, 2)
    assert uv['sampling'] == ('diagnostic' if study == 'lido' else 'strict')
    for key in ('smart', 'meshy'):
        overlaps = study == 'lido' and key == 'meshy'
        assert uv[key]['overlapPairs'] == (30 if overlaps else 0)
        assert ('strictError' in uv[key]) == overlaps
        assert 0 <= uv[key]['overlapArea'] < uv[key]['uvArea'] <= 1
        assert (uv[key]['overlapArea'] > 0) == overlaps
        assert uv[key]['triangles'] == uv['meshy']['triangles'] and uv[key]['collapsed'] == 0
        assert uv[key]['missed'].keys() == set(grids)
        assert all(0 <= count <= uv[key]['triangles'] for count in uv[key]['missed'].values())
        for view in home.uv_views:
            path = f'{folder}/{key}-{view}.webp'
            home.files.add(path)
            views.add(sha256((docs / path).read_bytes()).digest())
    download = f'{folder}/{study}-uv.zip'
    home.files.add(download)
    with ZipFile(docs / download) as archive, TemporaryDirectory() as tmp:
        assert json.loads(archive.read('results.json')) == uv
        assert archive.read('README.md') == (docs.parent / 'examples/field-notes/uv-study.md').read_bytes()
        assert archive.read('uv_metrics.py') == (docs.parent / 'scripts/uv_metrics.py').read_bytes()
        if uv['sampling'] == 'diagnostic':
            for file in ('scripts/uv_probe.cpp', 'scripts/uv_probe.py', 'src/uv_raster.hpp', 'src/patina.hpp'):
                assert archive.read(Path(file).name) == (docs.parent / file).read_bytes()
        with ZipFile(docs / f'demos/field-notes/{study}.zip') as source:
            name = f'{study.capitalize()}-mesh.glb'
            assert sha256(source.read(name)).hexdigest() == uv['originalSha256']
            assert triangle_count(Glb(source.extract(name, tmp))) == uv['originalTriangles']
        upload = f'{study}-upload.glb'
        assert sha256(archive.read(upload)).hexdigest() == uv['uploadedSha256']
        assert triangle_count(Glb(archive.extract(upload, tmp))) == uv['uploadedTriangles'] <= 40000
        if study == 'linea':
            assert uv['uploadedSha256'] == uv['originalSha256']
            assert (uv['uploadedTriangles'], uv['meshy']['triangles']) == (31688, 31678)
        else:
            assert uv['uploadedTriangles'] < uv['originalTriangles']
            assert archive.read(f'{study}.sculta')
        assert sha256(archive.read(f'{study}-meshy.glb')).hexdigest() == uv['meshySha256']
        raw, meshy, smart = (Glb(archive.extract(name, tmp)) for name in
                             (f'{study}-meshy.glb', 'meshy-uv.glb', 'smart-uv.glb'))
        assert not meshy.doc.get('images') and not smart.doc.get('images')
        assert raw.doc['nodes'] == meshy.doc['nodes'] == smart.doc['nodes']
        (a,), (b,), (c,) = (model.doc['meshes'][0]['primitives'] for model in (raw, meshy, smart))
        xyz = raw.corners(a, 'POSITION')
        assert len(xyz) == 3 * uv['meshy']['triangles']
        assert xyz == meshy.corners(b, 'POSITION') == smart.corners(c, 'POSITION')
        assert raw.corners(a, 'NORMAL') == meshy.corners(b, 'NORMAL') == smart.corners(c, 'NORMAL')
        original = raw.corners(a, 'TEXCOORD_0')
        assert original == meshy.corners(b, 'TEXCOORD_0') == smart.corners(c, 'TEXCOORD_1')
        assert original != smart.corners(c, 'TEXCOORD_0')
assert len(views) == 2 * len(home.uv_views) * len(home.uv_studies)

assert {'demos/rook-high.png', 'demos/rook-low.png', 'demos/rook-issues.png'} <= home.files
assert len({(docs / f'demos/rook-{view}.png').read_bytes()[16:24]
            for view in ('high', 'low', 'issues')}) == 1
assert {'finishes', 'field-notes', 'uv', 'decals'} <= home.targets
assert {'normals', 'harbor-keeper', 'cli'} <= home.targets
assert home.channels == ['keeper-shaded', 'keeper-base', 'keeper-roughness', 'keeper-metallic',
                         'keeper-normal', 'keeper-ao']
assert home.bake_views == ['mapped', 'normal', 'mesh', 'shaded']
assert 'demos/keeper-session.js' not in home.files
assert not home.steps
assert 'data-client=' not in home.html and 'data-os=' not in home.html
assert (docs / 'demos/keeper-joint.zip').is_file()
assert {'demos/keeper-joint.js', 'demos/joint-321-oil.png'} <= home.files
assert sorted(home.joint_views) == ['base', 'clean', 'mask', 'oil']
assert 'demos/breakwater.js' in home.files
assert home.rust_controls == {'rustAmount': (0, 60, 100), 'rustColor': (0, 50, 100)}
data = (docs / 'demos/breakwater.js').read_text(encoding='utf-8')
shield = json.loads(data.removeprefix('const breakwater = ').strip().removesuffix(';'))
offsets = shield['shifts']
assert len(offsets) == 6 and offsets[3] == 0 and all(a > b for a, b in zip(offsets, offsets[1:]))
assert len(shield['tones']) == 3
renders = set()
for amount, tone in product(range(0, 101, 20), range(3)):
    if amount == 0 and tone != 1:
        continue
    name = f'demos/breakwater-{amount}-{tone}.webp'
    home.files.add(name)
    renders.add(sha256((docs / name).read_bytes()).digest())
assert len(renders) == 16
with ZipFile(docs / 'demos/breakwater-recipe.zip') as archive:
    assert archive.read('shield.glb')[:4] == b'glTF'
    finish = json.loads(archive.read('finish.json'))
    assert finish == shield['recipe'] and finish['resolution'] == 2048
    assert all(archive.read(d['image']).startswith(b'\x89PNG') for d in finish['decals'] if 'image' in d)
    iron = {layer['name']: layer['color'] for layer in finish['layers']
            if layer['name'] in ('tarnish', 'old', 'new') and layer['select'] == {'material': 'Iron'}}
    assert shield['tones'][1] == iron
    assert all(iron.keys() == tone.keys() for tone in shield['tones'])
    assert {'rust', 'ember'} <= {m['name'] for m in finish['masks'] if 'mask_range' in m}
model = Glb(docs / 'demos/breakwater.glb')
for mesh in model.doc['meshes']:
    for primitive in mesh['primitives']:
        model.check_tangents(primitive)
study_views = ['high-wire', 'game-wire', 'high', 'game', 'before', 'after', 'port-normal', 'displacement']
home.files.update(f'demos/keeper-{frame}.png' for frame in study_views)
flat, mapped = [(docs / f'demos/keeper-{view}.png').read_bytes() for view in ['flat', 'after']]
assert flat != mapped and flat[16:24] == mapped[16:24] == struct.pack('>II', 1024, 1024)
assert re.findall(r'data-print="(.*?)"', home.html) == ['badge', 'id', 'vent']
for detail in ('badge', 'id', 'vent'):
    pair = [f'demos/print-{detail}-{finish}.webp' for finish in ('fresh', 'aged')]
    assert len({(docs / frame).read_bytes() for frame in pair}) == 2
    home.files.update(pair)
assert re.findall(r'data-vent="(.*?)"', home.html) == ['shadow', 'map', 'wear']
assert 'demos/print-vent-ao.webp' in home.files
home.files.add('demos/print-vent-no-ao.webp')
assert len({(docs / f'demos/print-vent-{name}.webp').read_bytes()
            for name in ('aged', 'no-ao', 'ao')}) == 3
assert home.markings == ['badge', 'stripes', 'vent']
for count in range(len(home.markings) + 1):
    for enabled in combinations(home.markings, count):
        home.files.add('demos/' + '-'.join(('panel', *enabled)) + '.webp')

# Channel previews share a camera. The downloadable normal map must match the GLB atlas.
channels = {(docs / f'demos/{frame}.png').read_bytes() for frame in home.channels}
assert len(channels) == len(home.channels) and len({png[16:24] for png in channels}) == 1
keeper = Glb(docs / 'demos/harbor-keeper.glb')
pbr = keeper.doc['materials'][0]['pbrMetallicRoughness']
for slot, channel in [('baseColorTexture', 'baseColor'), ('metallicRoughnessTexture', 'orm')]:
    path = f'demos/harbor-keeper.{channel}.png'
    assert path in home.files and keeper.check_image(pbr[slot], docs / path) == 2048
normal = keeper.doc['materials'][0]['normalTexture']
assert all(material['normalTexture'] == normal for material in keeper.doc['materials'])
assert keeper.check_image(normal, docs / 'demos/harbor-keeper.normal.png') == 2048
game_triangles = 0
for mesh in keeper.doc['meshes']:
    for primitive in mesh['primitives']:
        keeper.check_tangents(primitive)
        game_triangles += keeper.doc['accessors'][primitive['indices']]['count'] // 3

# Offline source viewer, portable recipe and measured bake must agree.
gallery = docs / 'demos'
for download in gallery.rglob('*.zip'):
    with ZipFile(download) as archive:
        assert archive.read('ASSETS.md') == (docs.parent / 'ASSETS.md').read_bytes(), download
        if any(Path(name).suffix in {'.cpp', '.hpp', '.py'} for name in archive.namelist()):
            assert archive.read('LICENSE') == (docs.parent / 'LICENSE').read_bytes(), download
source = docs.parent / 'examples/harbor-keeper'
data = (gallery / 'keeper-bake.js').read_text(encoding='utf-8')
study = json.loads(data.removeprefix('const keeperBake = ').strip().removesuffix(';'))
assert study['high'] > study['low'] == game_triangles
assert study['hits'] >= study['changed'] > 0 and study['misses'] == 0
offset = study['displacement']
assert offset['zeroCode'] == 32768 and offset['min_m'] < 0 < offset['max_m']
assert abs(offset['metersPerCode'] * 32767 - study['cage']) < 1e-8
raw = (gallery / 'harbor-keeper.displacement.png').read_bytes()
assert raw.startswith(b'\x89PNG\r\n\x1a\n') and struct.unpack_from('>IIBB', raw, 16) == (2048, 2048, 16, 0)
frames = [(gallery / f'keeper-{name}.png').read_bytes() for name in study_views]
assert len(set(frames)) == len(study_views) and len({png[16:24] for png in frames}) == 1
with ZipFile(gallery / 'harbor-keeper-recipe.zip') as archive:
    assert archive.read('keeper.sculta').decode() == study['model'] == (source / 'keeper.sculta').read_text()
    assert archive.read('game.sculta').decode() == study['model'].replace('_low = 0', '_low = 1')
    assert archive.read('bake.txt').decode().strip() == study['command']
    assert archive.read('recipe.json').decode() == study['finish']
    assert archive.read('build.txt').decode().strip() == study['build'] == 'patina build pipeline.json --out builds'
    assert archive.read('pipeline.json').decode() == study['pipeline']
    pipeline = json.loads(study['pipeline'])
    assert pipeline['version'] == 1 and pipeline['recipe_file'] == 'recipe.json'
    assert pipeline['source'] == 'game.sculta' and pipeline['high_source'] == 'keeper.sculta'
    assert pipeline['bake'] == dict(godot=True, match_parts=True, cage_m=study['cage'], max_projection_miss=0)
    assert pipeline['checks'] == dict(max_triangles=24000, max_warnings=0,
                                      require_normal=True, require_displacement=True)
    assert game_triangles <= pipeline['checks']['max_triangles']
    built = json.loads(study['report'])
    assert built['out'] == 'builds' and built['pipeline_file'] == 'pipeline.json' and not built['dry_run']
    assert [t['name'] for t in built['targets']] == ['harbor', 'rescue']
    for target in built['targets']:
        assert target['checks'] == pipeline['checks'] and target['bake'] == pipeline['bake']
        assert target['triangles'] == game_triangles and target['resolution'] == 2048 and not target['lint']
        assert target['projection']['missedTexels'] == 0 and target['projection']['hitTexels'] == study['hits']
        assert target['normalMap'] and target['displacementMap'] and target['displacement'] == offset
        assert {'model.glb', 'normal.png', 'displacement.png', 'manifest.json'} <= set(target['files'])
    recipe = json.loads(study['finish'])
    assert recipe['resolution'] == 2048
    art = {archive.read(d['image']) for d in recipe['decals'] if 'image' in d}
    assert art == {(source / name).read_bytes() for name in ('spray.png', 'spall.png')}

# Every cuff position must have four different views, a clean projection and grease on the piston alone.
data = (gallery / 'keeper-joint.js').read_text(encoding='utf-8')
joint = json.loads(data.removeprefix('const keeperJoint = ').strip().removesuffix(';'))
assert [r['mm'] for r in joint['readings']] == home.joint_positions == [261, 291, 321, 351, 381]
piston = 'Keeper/Lift/lift_piston'
digests = set()
for reading in joint['readings']:
    paint = reading['contact']
    assert paint['texels'] > 0 and paint['byPart'] == {piston: paint['texels']}
    assert paint['unreportedTexels'] == reading['misses'] == 0
    for view in home.joint_views:
        name = f"demos/joint-{reading['mm']}-{view}.png"
        frame = (docs / name).read_bytes()
        assert frame.startswith(b'\x89PNG\r\n\x1a\n') and struct.unpack_from('>II', frame, 16) == (800, 800), name
        digests.add(sha256(frame).digest())
        home.files.add(name)
assert len(digests) == len(joint['readings']) * len(home.joint_views)
with ZipFile(gallery / 'keeper-joint.zip') as archive:
    assert archive.read('joint.txt').decode().strip() == joint['code'] == (source / 'joint.txt').read_text().strip()
    extended = study['model'].replace('_extension_mm = 0', '_extension_mm = 140')
    assert '_extension_mm = 140' in extended and '_cuff_mm = 321' in extended
    assert archive.read('keeper.sculta').decode() == extended
    assert archive.read('game.sculta').decode() == extended.replace('_low = 0', '_low = 1')
    assert archive.read('bake.txt').decode().strip() == study['command']
    finish = json.loads(archive.read('recipe.json'))
    assert {archive.read(d['image']) for d in finish['decals'] if 'image' in d} == art
    assert finish['resolution'] == recipe['resolution']
    assert finish['masks'][:-1] == recipe['masks'] and finish['layers'][:-2] == recipe['layers']
    contact = finish['masks'][-1]
    collar, oil = finish['layers'][-2:]
    assert contact['op'] == 'proximity' and contact['select'] == {'path': piston}
    assert contact['near_path'] == collar['select']['path'] == 'Keeper/Lift/lift_cuff'
    assert oil['use_mask'] == contact['name'] == 'contact' and oil['preset'] == 'greased_steel'

# The replay records a real rejected bake followed by a successful export.
data = (gallery / 'keeper-session.js').read_text(encoding='utf-8')
session = json.loads(data.removeprefix('const keeperSession = ').strip().removesuffix(';'))
calls = session['calls']
assert list(dict.fromkeys(c['step'] for c in calls)) == ['brief', 'edit', 'inspect', 'failure', 'repair', 'export']
failed, exported = [c for c in calls if c['name'] == 'bake']
feed = 'Keeper/Engine/feed'
assert failed['step'] == 'failure' and feed in failed['result']['error']
assert failed['result']['stateUnchanged']
assert failed['arguments']['cage_m'] == .001 and failed['arguments']['max_projection_miss'] == 0
assert exported['step'] == 'export' and exported['result']['triangles'] == game_triangles < 25000
assert exported['arguments']['cage_m'] == study['cage'] and exported['arguments']['max_projection_miss'] == 0
assert not exported['result']['lint']
assert {'model.glb', 'normal.png', 'displacement.png'} <= set(exported['result']['files'])
projection = exported['result']['atlas']['projection']
assert projection['missedTexels'] == 0 and projection['hitTexels'] == study['hits']
previews = [c for c in calls if c['name'] == 'preview']
frames = {'hk-08.png': exported['arguments']['size']}
frames.update({c['arguments']['out']: c['arguments']['size'] for c in previews})
digests = set()
for name, size in frames.items():
    frame = (gallery / name).read_bytes()
    assert frame.startswith(b'\x89PNG\r\n\x1a\n') and struct.unpack_from('>II', frame, 16) == (size, size), name
    digests.add(sha256(frame).digest())
    home.files.add('demos/' + name)
assert len(digests) == len(previews) + 1
issues = {c['step']: c for c in previews if c['arguments'].get('channel') == 'issues'}
missed = issues['failure']['result']['atlas']['projection']['byPart'][feed]
assert missed['missedTexels'] > 0 and 0 < missed['missFraction'] <= 1
assert issues['repair']['arguments']['cage_m'] == study['cage']
assert issues['repair']['result']['atlas']['projection']['missedTexels'] == 0

with ZipFile(gallery / 'hk-08-recipe.zip') as archive:
    assert json.loads(archive.read('session.json')) == session
    assert json.loads(archive.read('original.json')) == recipe
    assert archive.read('keeper.sculta').decode() == study['model']
    assert archive.read('game.sculta').decode() == study['model'].replace('_low = 0', '_low = 1')
    assert archive.read('bake.txt').decode().strip() == study['command']
    edits = archive.read('rescue.txt').decode().strip()
    assert edits == (source / 'rescue.txt').read_text().strip()
    assert pipeline['targets'] == [dict(name='harbor'), dict(name='rescue', code=archive.read('rescue.txt').decode())]
    assert '\n\n'.join(c['arguments']['code'].strip() for c in calls if c['name'] == 'eval') == edits
    for skybox in {c['arguments']['skybox'] for c in calls if 'skybox' in c['arguments']}:
        assert archive.read(skybox) == (docs.parent / 'examples' / Path(skybox).name).read_bytes()
    rescue = json.loads(archive.read('recipe.json'))
    assert {archive.read(d['image']) for d in rescue['decals'] if 'image' in d} == art
    assert rescue['resolution'] == 2048 and rescue['masks'] == recipe['masks']
    original = {item['name']: item for item in recipe['layers'] + recipe['decals']}
    updated = {item['name']: item for item in rescue['layers'] + rescue['decals']}
    assert original.keys() == updated.keys()
    assert {k for k in original if original[k] != updated[k]} == {'enamel', 'tide', 'plate', 'id'}
    assert updated['enamel']['color'] == '#F56B28' and updated['tide']['opacity'] == .82
    assert updated['plate']['text'] == 'HK-08' and updated['id']['text'] == '08'
    assert updated['id']['size_m'][1] < original['id']['size_m'][1]
    assert updated['id']['center'][1] > original['id']['center'][1]

variant = gallery / 'hk-08.glb'
checksums = session['sha256']
assert sha256(variant.read_bytes()).hexdigest() == checksums['model.glb']
assert sha256(raw).hexdigest() == checksums['displacement.png']
robot = Glb(variant)
assert robot.doc['meshes'] == keeper.doc['meshes']
normal = robot.doc['materials'][0]['normalTexture']
assert all(m['normalTexture'] == normal for m in robot.doc['materials'])
texture = robot.doc['textures'][normal['index']]
image = robot.doc['images'][texture['source']]
embedded = robot.view(image['bufferView'])
assert sha256(embedded).hexdigest() == checksums['normal.png']
assert struct.unpack_from('>IIBB', embedded, 16) == (2048, 2048, 8, 2)

# A wipe needs aligned source and finish frames.
for model, pair in home.comparisons.items():
    before, after = [(docs / path).read_bytes() for path in pair]
    dimensions = slice(26, 30) if model == 'vera' else slice(16, 24)
    assert before[dimensions] == after[dimensions] and before != after, model

report = json.loads((docs / 'benchmarks.json').read_text())
# Benchmarks describe the measured build, which can predate this release.
assert re.fullmatch(r"Patina \d+\.\d+\.\d+", report["patina"])
assert f"CPU BENCHMARKS / {report['patina']}" in home.html
assert report['resolution'] == 2048 and len(report['runs']) == 9
assert {row[0] for row in home.rows[1:]} == {r['asset'] for r in report['runs']}
for name, *values in home.rows[1:]:
    trials = [r for r in report['runs'] if r['asset'] == name]
    assert [r['trial'] for r in trials] == [1, 2, 3]
    assert len({r['glbBytes'] for r in trials}) == 1
    expected = [
        f"{trials[0]['triangles']:,}", str(trials[0]['layers']),
        f"{median(r['seconds'] for r in trials):.2f} s",
        f"{max(r['peakKiB'] for r in trials) / 1024:.0f} MiB",
        f"{trials[0]['glbBytes'] / 1048576:.1f} MiB",
    ]
    assert values == expected, (name, values, expected)

files = home.files
for name in files:
    assert (docs / name).is_file() and (docs / name).stat().st_size > 0, name
    if name.endswith('.webp'):
        assert (docs / name).read_bytes()[8:12] == b'WEBP', name
anchors = len(home.targets)
print(f'Checked {len(files)} files, {anchors} anchors on one page and 9 benchmark runs.')
