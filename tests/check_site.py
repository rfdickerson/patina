"""Check the static website, dynamic asset paths and measured benchmark rows."""
from hashlib import sha256
from html.parser import HTMLParser
from itertools import combinations, product
import json
from pathlib import Path
from statistics import median
import struct
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from check_glb import Glb

docs = Path(__file__).resolve().parents[1] / 'docs'


class Site(HTMLParser):
    def __init__(self):
        super().__init__()
        self.files = set()
        self.targets = set()
        self.ids = set()
        self.markings = []
        self.normal_views = []
        self.comparisons = {}
        self.channels = []
        self.bake_views = []
        self.joint_views = []
        self.joint_positions = []
        self.rust_controls = {}
        self.steps = []
        self.sources = []
        self.workflows = []
        self.options = {}
        self.select = None
        self.downloads = set()
        self.models = []
        self.presets = []
        self.studies = []
        self.splits = set()
        self.uv_studies = []
        self.uv_views = []
        self.uv_grids = []
        self.rows = []
        self.cell = None

    def handle_starttag(self, tag, attrs):
        fields = dict(attrs)
        if 'id' in fields:
            assert fields['id'] not in self.ids
            self.ids.add(fields['id'])
        for attr in ('src', 'href'):
            url = fields.get(attr, '')
            if url.startswith('#'):
                self.targets.add(url[1:])
            elif url and not url.startswith('https://'):
                self.files.add(url)
        if 'data-key' in fields:
            baseline = fields.get('data-before', 'source')
            self.comparisons[fields['data-key']] = baseline
            for finish in (baseline, 'finish'):
                self.files.add(f"{fields['data-key']}-{finish}.png")
        if 'download' in fields:
            self.downloads.add(fields['href'])
        if 'data-model' in fields:
            self.models.append(fields['data-model'])
        if 'data-preset' in fields:
            assert tag == 'button'
            assert fields['aria-pressed'] == ('true' if fields['data-preset'] == 'chipped_enamel' else 'false')
            self.presets.append(fields['data-preset'])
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
        if 'aria-controls' in fields:
            self.targets.update(fields['aria-controls'].split())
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
        if 'data-file' in fields:
            self.sources.append(fields['data-file'])
        if 'data-code' in fields:
            assert tag == 'button'
            assert fields['aria-pressed'] == ('true' if fields['data-code'] == 'codex' else 'false')
            self.workflows.append(fields['data-code'])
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
        if 'data-normal' in fields:
            self.normal_views.append(fields['data-normal'])
        if tag == 'tr':
            self.rows.append([])
        if tag in ('td', 'th'):
            self.cell = ''

    def handle_data(self, data):
        if self.cell is not None:
            self.cell += data

    def handle_endtag(self, tag):
        if tag == 'select':
            self.select = None
        if tag in ('td', 'th'):
            self.rows[-1].append(self.cell.strip())
            self.cell = None


page = Site()
html = (docs / 'index.html').read_text(encoding='utf-8')
page.feed(html)
version = json.loads((docs.parent / 'vcpkg.json').read_bytes())['version']
assert f'V{version}' in html and f'CPU BENCHMARKS / Patina {version}' in html
assert (docs.parent / 'README.md').read_text(encoding='utf-8').startswith(f'# Patina {version}\n')
assert page.targets <= page.ids, page.targets - page.ids
for notice in ('LICENSE', 'ASSETS.md'):
    assert f'https://github.com/rfdickerson/patina/blob/HEAD/{notice}"' in html
    assert (docs.parent / notice).is_file()
assert {'start', 'snippet', 'copy', 'hint', 'commandOptions'} <= page.ids
assert page.workflows == ['codex', 'claude', 'brief', 'bake', 'agent']
assert page.options['shell'] == ['linux', 'windows']
assert page.options['install'] == ['build', 'zip']
script = (docs / 'patina.js').read_text(encoding='utf-8')
for client, add in [('codex', 'codex mcp add patina -- '),
                    ('claude', 'claude mcp add --transport stdio --scope local patina -- ')]:
    assert add in script and f'{client} mcp get patina' in script
assert 'mcp --root "$PWD"' in script
for example in ('examples/peregrine.glb', 'examples/materials/peregrine.json', 'examples/rescue.json'):
    assert example in script and (docs.parent / example).is_file(), example
assert set(page.comparisons) == {'peregrine', 'comet', 'rook', 'keeper'}
assert 'comet' in page.targets and page.comparisons['comet'] == 'clean'
assert 'presets' in page.targets and page.models == ['rook', 'peregrine']
assert set(page.presets) == {
    'chipped_enamel', 'salt_stained_paint', 'rusted_iron', 'aged_brass',
    'greased_steel', 'brushed_steel', 'oxidized_aluminum', 'heat_tinted_titanium',
    'weathered_wood', 'worn_leather', 'carbon_fiber', 'muddy_rubber',
}
assert {'surfaceEdit', 'copySurface', 'surfaceRecipe'} <= page.ids
assert 'demos/rook-chipped_enamel.json' in page.downloads
frames = set()
for model, preset in product(page.models, page.presets):
    stem = f'demos/{model}-{preset}'
    page.files.update([stem + '.webp', stem + '.json'])
    frames.add((docs / (stem + '.webp')).read_bytes())
    expected = json.loads((docs.parent / f'examples/materials/{model}.json').read_bytes())
    shell = next(layer for layer in expected['layers'] if layer['name'] == 'shell')
    if preset != 'chipped_enamel':
        shell.update(preset=preset)
        del shell['color']
    if preset == 'heat_tinted_titanium':
        shell['axis'] = 'y'
    assert json.loads((docs / (stem + '.json')).read_bytes()) == expected, stem
assert len(frames) == len(page.presets) * len(page.models)
assert 'demos/smart-materials.zip' in page.downloads
with ZipFile(docs / 'demos/smart-materials.zip') as archive:
    assert set(json.loads(archive.read('presets.json'))) == set(page.presets)
    for name in ('materials/README.md', 'rook-12/rook-12.sculta', 'peregrine.glb'):
        assert archive.read(Path(name).name) == (docs.parent / 'examples' / name).read_bytes()
    for model, preset in product(page.models, page.presets):
        name = f'{model}-{preset}.json'
        assert archive.read(name) == (docs / 'demos' / name).read_bytes()

# Field Notes pairs each greyscale mesh with its PBR render and the commands used for that bake.
assert 'field-notes' in page.targets and 'demos/field-notes/recipes.js' in page.files
data = (docs / 'demos/field-notes/recipes.js').read_text(encoding='utf-8')
recipes = json.loads(data.removeprefix('const fieldRecipes = ').strip().removesuffix(';'))
studies = {'vera': ('camera', 2048), 'linea': ('typewriter', 3072), 'lido': ('scooter', 4096)}
assert page.studies == list(studies) and recipes.keys() == studies.keys()
assert page.splits == {key + 'Split' for key in studies}
plates = set()
for key, (asset, resolution) in studies.items():
    stem = f'demos/field-notes/{key}'
    source = docs.parent / 'examples/field-notes' / asset
    for stage in ('clay', 'pbr'):
        path = f'{stem}-{stage}.webp'
        assert path in page.files, path
        plate = (docs / path).read_bytes()
        # The stripped, lossy WebPs store width and height in the VP8 keyframe header.
        assert plate[8:16] == b'WEBPVP8 ' and struct.unpack_from('<HH', plate, 26) == (1400, 1120), path
        plates.add(plate)
    assert {stem + '.zip', stem + '.glb'} <= page.downloads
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


assert 'uv' in page.targets and sorted(page.uv_studies) == sorted(studies)
assert 'demos/uv-study/linea-uv.zip' in page.downloads
assert sorted(page.uv_views) == ['atlas', 'checker', 'stretch']
assert sorted(page.uv_grids) == ['1024', '2048', '3072', '4096']
views = set()
for study in page.uv_studies:
    folder = 'demos/uv-study' if study == 'linea' else f'demos/uv-study/{study}'
    assert f'{folder}/results.js' in page.files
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
        assert uv[key]['missed'].keys() == set(page.uv_grids)
        assert all(0 <= count <= uv[key]['triangles'] for count in uv[key]['missed'].values())
        for view in page.uv_views:
            path = f'{folder}/{key}-{view}.webp'
            page.files.add(path)
            views.add(sha256((docs / path).read_bytes()).digest())
    download = f'{folder}/{study}-uv.zip'
    page.files.add(download)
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
assert len(views) == 2 * len(page.uv_views) * len(page.uv_studies)

assert {'demos/rook-high.png', 'demos/rook-low.png', 'demos/rook-issues.png'} <= page.files
assert len({(docs / f'demos/rook-{view}.png').read_bytes()[16:24]
            for view in ('high', 'low', 'issues')}) == 1
assert {'demos', 'harbor-keeper', 'lighting', 'decals', 'normals'} <= page.targets
assert page.channels == ['keeper-shaded', 'keeper-base', 'keeper-roughness', 'keeper-metallic', 'keeper-normal']
assert {'demos/harbor-keeper.glb', 'demos/harbor-keeper.normal.png'} <= page.downloads
assert {'bake', 'bakeRecipe'} <= page.targets
assert page.bake_views == ['result', 'mesh', 'transfer', 'shaded', 'normal', 'displacement']
assert page.sources == ['build', 'agent', 'pipeline', 'report', 'command', 'finish', 'low', 'model']
assert {'demos/harbor-keeper-recipe.zip', 'demos/harbor-keeper.displacement.png'} <= page.downloads
assert 'workflow' in page.targets and 'demos/keeper-session.js' in page.files
assert {'demos/hk-08.glb', 'demos/hk-08-recipe.zip'} <= page.downloads
assert page.steps == ['brief', 'edit', 'inspect', 'failure', 'repair', 'export']
assert 'joint' in page.targets and 'demos/keeper-joint.zip' in page.downloads
assert {'demos/keeper-joint.js', 'demos/joint-321-oil.png'} <= page.files
assert sorted(page.joint_views) == ['base', 'clean', 'mask', 'oil']
assert 'breakwater' in page.targets and 'demos/breakwater.js' in page.files
assert {'demos/breakwater.glb', 'demos/breakwater-recipe.zip'} <= page.downloads
assert page.rust_controls == {'rustAmount': (0, 60, 100), 'rustColor': (0, 50, 100)}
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
    page.files.add(name)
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
page.files.update(f'demos/keeper-{frame}.png' for frame in study_views)
assert page.normal_views == ['lit', 'flat', 'raw']
assert {'demos/vent-base.png', 'demos/vent-normal.png'} <= page.files
assert page.markings == ['badge', 'stripes', 'vent']
for count in range(len(page.markings) + 1):
    for enabled in combinations(page.markings, count):
        page.files.add('demos/' + '-'.join(('panel', *enabled)) + '.webp')
for name in page.files:
    assert (docs / name).stat().st_size > 0, name
    if name.endswith('.webp'):
        assert (docs / name).read_bytes()[8:12] == b'WEBP', name

# Channel previews share a camera. The downloadable normal map must match the GLB atlas.
channels = {(docs / f'demos/{frame}.png').read_bytes() for frame in page.channels}
assert len(channels) == len(page.channels) and len({png[16:24] for png in channels}) == 1
keeper = Glb(docs / 'demos/harbor-keeper.glb')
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
assert [r['mm'] for r in joint['readings']] == page.joint_positions == [261, 291, 321, 351, 381]
piston = 'Keeper/Lift/lift_piston'
digests = set()
for reading in joint['readings']:
    paint = reading['contact']
    assert paint['texels'] > 0 and paint['byPart'] == {piston: paint['texels']}
    assert paint['unreportedTexels'] == reading['misses'] == 0
    for view in page.joint_views:
        name = f"demos/joint-{reading['mm']}-{view}.png"
        frame = (docs / name).read_bytes()
        assert frame.startswith(b'\x89PNG\r\n\x1a\n') and struct.unpack_from('>II', frame, 16) == (800, 800), name
        digests.add(sha256(frame).digest())
        page.files.add(name)
assert len(digests) == len(joint['readings']) * len(page.joint_views)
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
assert list(dict.fromkeys(c['step'] for c in calls)) == page.steps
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
    page.files.add('demos/' + name)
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

# Both the comparison slider and the relighting filter need aligned images.
comparisons = [(key, value, 'finish') for key, value in page.comparisons.items()]
for model, baseline, result in comparisons + [('demos/vent', 'base', 'normal')]:
    before = (docs / f'{model}-{baseline}.png').read_bytes()
    after = (docs / f'{model}-{result}.png').read_bytes()
    assert before[16:24] == after[16:24] and before != after, model

report = json.loads((docs / 'benchmarks.json').read_text())
assert report['patina'] == f'Patina {version}'
assert report['resolution'] == 2048 and len(report['runs']) == 9
assert {row[0] for row in page.rows[1:]} == {r['asset'] for r in report['runs']}
for name, *values in page.rows[1:]:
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
print(f'Checked {len(page.files)} files, {len(page.targets)} anchors and 9 benchmark runs.')
